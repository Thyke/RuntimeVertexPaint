// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#include "VertexPaintSnapshot.h"

#include "Engine/StaticMesh.h"
#include "Misc/Crc.h"
#include "Rendering/ColorVertexBuffer.h"
#include "Templates/UnrealTemplate.h"
#include "VertexPaintMeshAccess.h"

namespace UE::VertexPaint
{
namespace Snapshot
{
constexpr uint32 Magic = 0x53505652; // RVPS
constexpr uint16 Version = 1;
enum class EStorage : uint8
{
	Empty,
	Uniform,
	Raw,
	RLE,
	Sparse
};

static void Write(TArray<uint8>& Bytes, uint64 Value, int32 Width)
{
	for (int32 I = 0; I < Width; ++I)
	{
		Bytes.Add(uint8(Value >> (8 * I)));
	}
}

static void WriteColor(TArray<uint8>& Bytes, FColor C)
{
	Bytes.Add(C.R);
	Bytes.Add(C.G);
	Bytes.Add(C.B);
	Bytes.Add(C.A);
}

// Callers check each fixed-size header or payload before reading its fields.
struct FReader
{
	const uint8* Ptr;
	uint64 Read(int32 Width)
	{
		uint64 Value = 0;
		for (int32 I = 0; I < Width; ++I)
		{
			Value |= uint64(*Ptr++) << (8 * I);
		}
		return Value;
	}
	FColor Color()
	{
		const uint8* P = Ptr;
		Ptr += 4;
		return FColor(P[0], P[1], P[2], P[3]);
	}
};

static FColor Baseline(const FLODView& Source, int32 Index)
{
	const auto& Buffer = Source.Resource->VertexBuffers.ColorVertexBuffer;
	return Buffer.GetNumVertices() ? Buffer.VertexColor(Index) : FColor::White;
}

static bool EncodeLOD(TArray<uint8>& Bytes, const FLODView& Source, const FLODImage& Image)
{
	const auto& Colors = Image.Colors;
	int64 Runs = 0;
	int64 Changes = 0;
	for (int32 I = 0; I < Colors.Num(); ++I)
	{
		Runs += !I || Colors[I] != Colors[I - 1];
		Changes += Colors[I] != Baseline(Source, I);
	}
	EStorage Mode = Colors.IsEmpty() ? EStorage::Empty : EStorage::Raw;
	int64 Size = int64(Colors.Num()) * 4;
	if (Runs == 1)
	{
		Mode = EStorage::Uniform;
		Size = 4;
	}
	if (Runs * 8 < Size)
	{
		Mode = EStorage::RLE;
		Size = Runs * 8;
	}
	if (Changes * 8 < Size)
	{
		Mode = EStorage::Sparse;
		Size = Changes * 8;
	}
	if (Bytes.Num() + Size + 22 + 4 > MAX_int32)
	{
		return false;
	}
	Write(Bytes, Source.Index, 4);
	Write(Bytes, Source.Resource->GetNumVertices(), 4);
	Write(Bytes, Image.Fingerprint, 8);
	Bytes.Add(!Colors.IsEmpty());
	Bytes.Add(uint8(Mode));
	Write(Bytes, Size, 4);
	if (Mode == EStorage::Uniform)
	{
		WriteColor(Bytes, Colors[0]);
		return true;
	}
	for (int32 I = 0; I < Colors.Num();)
	{
		const FColor C = Colors[I];
		if (Mode == EStorage::RLE)
		{
			const int32 First = I++;
			while (I < Colors.Num() && Colors[I] == C)
			{
				++I;
			}
			Write(Bytes, I - First, 4);
		}
		else
		{
			const int32 Index = I++;
			if (Mode == EStorage::Sparse)
			{
				if (Baseline(Source, Index) == C)
				{
					continue;
				}
				Write(Bytes, Index, 4);
			}
		}
		WriteColor(Bytes, C);
	}
	return true;
}

static bool ReadPayload(FReader& Reader, const FLODView& Source, EStorage Mode, int32 Size, TArray<FColor>& Colors)
{
	const int32 Count = Source.Resource->GetNumVertices();
	switch (Mode)
	{
	case EStorage::Empty:
		return Size == 0;
	case EStorage::Uniform:
		if (Size != 4)
		{
			return false;
		}
		Colors.Init(Reader.Color(), Count);
		return true;
	case EStorage::Raw:
		if (Size != int64(Count) * 4)
		{
			return false;
		}
		Colors.SetNumUninitialized(Count);
		for (FColor& C : Colors)
		{
			C = Reader.Color();
		}
		return true;
	case EStorage::RLE:
	case EStorage::Sparse:
		break;
	default:
		return false;
	}
	if (Size % 8 || Size / 8 > Count)
	{
		return false;
	}
	Colors.SetNumUninitialized(Count);
	int32 Next = 0;
	for (int32 I = 0; I < Size / 8; ++I)
	{
		const uint32 Field = uint32(Reader.Read(4));
		const FColor C = Reader.Color();
		if (Mode == EStorage::RLE)
		{
			if (!Field || Field > uint32(Count - Next))
			{
				return false;
			}
			const int32 End = Next + int32(Field);
			while (Next < End)
			{
				Colors[Next++] = C;
			}
		}
		else
		{
			if (Field < uint32(Next) || Field >= uint32(Count))
			{
				return false;
			}
			while (Next < int32(Field))
			{
				Colors[Next] = Baseline(Source, Next);
				++Next;
			}
			Colors[Next++] = C;
		}
	}
	if (Mode == EStorage::RLE)
	{
		return Next == Count;
	}
	for (; Next < Count; ++Next)
	{
		Colors[Next] = Baseline(Source, Next);
	}
	return true;
}
}

EVertexPaintResult EncodeSnapshot(const FMeshView& View, const TArray<FLODImage>& Images, FVertexPaintSnapshot& Out)
{
	using namespace Snapshot;
	FVertexPaintSnapshot Result;
	Result.MeshPath = FSoftObjectPath(View.Mesh);
	auto& Bytes = Result.Data;
	Write(Bytes, Magic, 4);
	Write(Bytes, Version, 2);
	Write(Bytes, 0, 2);
	Write(Bytes, Images.Num(), 4);
	for (int32 I = 0; I < Images.Num(); ++I)
	{
		if (!EncodeLOD(Bytes, View.Levels[I], Images[I]))
		{
			return EVertexPaintResult::InvalidSnapshot;
		}
	}
	Write(Bytes, FCrc::MemCrc32(Bytes.GetData(), Bytes.Num()), 4);
	Out = MoveTemp(Result);
	return EVertexPaintResult::Success;
}

EVertexPaintResult DecodeSnapshot(const FMeshView& View, const FVertexPaintSnapshot& Input, TArray<FLODImage>& Out)
{
	using namespace Snapshot;
	const auto& Bytes = Input.Data;
	if (Bytes.Num() < 16)
	{
		return EVertexPaintResult::InvalidSnapshot;
	}
	const uint8* End = Bytes.GetData() + Bytes.Num() - 4;
	FReader Reader{Bytes.GetData()};
	FReader Trailer{End};
	if (Reader.Read(4) != Magic || Trailer.Read(4) != FCrc::MemCrc32(Bytes.GetData(), Bytes.Num() - 4))
	{
		return EVertexPaintResult::InvalidSnapshot;
	}
	if (Input.FormatVersion != Version || Reader.Read(2) != Version || Reader.Read(2) != 0 ||
	    Input.MeshPath != FSoftObjectPath(View.Mesh))
	{
		return EVertexPaintResult::SnapshotIncompatible;
	}
	const uint32 Records = uint32(Reader.Read(4));
	if (!Records || Records > uint32((End - Reader.Ptr) / 22))
	{
		return EVertexPaintResult::InvalidSnapshot;
	}
	if (Records != uint32(View.Levels.Num()))
	{
		return EVertexPaintResult::SnapshotIncompatible;
	}
	// Version 1 is a complete image, ordered by ascending LOD index.
	for (const FLODView& Source : View.Levels)
	{
		if (End - Reader.Ptr < 22 || Reader.Read(4) != uint32(Source.Index))
		{
			return EVertexPaintResult::InvalidSnapshot;
		}
		const uint32 Count = uint32(Reader.Read(4));
		const uint64 Hash = Reader.Read(8);
		const uint8 Present = uint8(Reader.Read(1));
		const EStorage Mode = EStorage(Reader.Read(1));
		const uint32 Size = uint32(Reader.Read(4));
		if (!Count || Count > uint32(MAX_int32) || Present != uint8(Mode != EStorage::Empty) ||
		    Size > uint32(End - Reader.Ptr))
		{
			return EVertexPaintResult::InvalidSnapshot;
		}
		if (Count != uint32(Source.Resource->GetNumVertices()) || Hash != Fingerprint(*Source.Resource))
		{
			return EVertexPaintResult::GeometryChanged;
		}
		auto& Image = Out.AddDefaulted_GetRef();
		Image.Index = Source.Index;
		Image.Fingerprint = Hash;
		if (!ReadPayload(Reader, Source, Mode, int32(Size), Image.Colors))
		{
			return EVertexPaintResult::InvalidSnapshot;
		}
	}
	return Reader.Ptr == End ? EVertexPaintResult::Success : EVertexPaintResult::InvalidSnapshot;
}
}
