// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Engine/StaticMesh.h"
#include "Containers/UnrealString.h"
#include "Math/Color.h"
#include "Math/Vector.h"
#include "Misc/AutomationTest.h"
#include "Misc/Crc.h"
#include "Rendering/PositionVertexBuffer.h"
#include "RuntimeVertexPaintTypes.h"
#include "StaticMeshResources.h"
#include "Tests/VertexPaintTestGeometry.h"
#include "UObject/UObjectGlobals.h"
#include "VertexPaintMeshAccess.h"
#include "VertexPaintSnapshot.h"

namespace UE::VertexPaint::Tests
{
// RVPS v1 has a 12-byte file header followed by a 22-byte header per LOD.
constexpr int32 StorageOffset = 12 + 4 + 4 + 8 + 1;
constexpr int32 PayloadOffset = 12 + 22;

struct FSnapshotFixture
{
	FMeshView View;
	FLODImage Image;

	FSnapshotFixture()
	{
		View.Mesh = NewObject<UStaticMesh>();
		FLODView& Level = View.Levels.AddDefaulted_GetRef();
		Level.Index = 0;
		Level.Resource = new FStaticMeshLODResources(false);
		TArray<FVector3f> Points;
		for (int32 Index = 0; Index < 16; ++Index)
		{
			Points.Emplace(Index, 0, 0);
		}
		InitLOD(*Level.Resource, Points);
		Image.Index = 0;
		Image.Fingerprint = Fingerprint(*Level.Resource);
	}
};

static void RefreshCRC(TArray<uint8>& Bytes)
{
	const int32 End = Bytes.Num() - 4;
	const uint32 CRC = FCrc::MemCrc32(Bytes.GetData(), End);
	for (int32 I = 0; I < 4; ++I)
	{
		Bytes[End + I] = uint8(CRC >> (8 * I));
	}
}
} // namespace UE::VertexPaint::Tests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRVPSnapshotStorageModes, "RuntimeVertexPaint.Snapshot.StorageModes",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::ServerContext | EAutomationTestFlags::ProductFilter)

bool FRVPSnapshotStorageModes::RunTest(const FString& Parameters)
{
	using namespace UE::VertexPaint;
	Tests::FSnapshotFixture Fixture;
	auto& Colors = Fixture.Image.Colors;
	auto RoundTrip = [&](const TCHAR* Label, int32 Mode)
	{
		FVertexPaintSnapshot Encoded;
		if (!TestTrue(Label, EncodeSnapshot(Fixture.View, {Fixture.Image}, Encoded) == EVertexPaintResult::Success) ||
		    !TestTrue(TEXT("Complete header"), Encoded.Data.Num() >= Tests::PayloadOffset + 4))
		{
			return;
		}
		TestEqual(Label, int32(Encoded.Data[Tests::StorageOffset]), Mode);
		TArray<FLODImage> Decoded;
		if (TestTrue(Label, DecodeSnapshot(Fixture.View, Encoded, Decoded) == EVertexPaintResult::Success) &&
		    TestEqual(TEXT("One LOD"), Decoded.Num(), 1))
		{
			TestEqual(TEXT("LOD index"), Decoded[0].Index, Fixture.Image.Index);
			TestTrue(TEXT("Fingerprint"), Decoded[0].Fingerprint == Fixture.Image.Fingerprint);
			TestTrue(Label, Decoded[0].Colors == Colors);
		}
	};
	RoundTrip(TEXT("Empty"), 0);
	Colors.Init(FColor(20, 30, 40, 50), 16);
	RoundTrip(TEXT("Uniform"), 1);
	for (int32 I = 0; I < Colors.Num(); ++I)
	{
		Colors[I] = FColor(uint8(I), 20, 200, uint8(255 - I));
	}
	RoundTrip(TEXT("Raw"), 2);
	for (int32 I = 0; I < Colors.Num(); ++I)
	{
		Colors[I] = I < 7 ? FColor::Red : FColor::Blue;
	}
	RoundTrip(TEXT("RLE"), 3);
	Colors.Init(FColor::White, 16);
	Colors[8] = FColor::Transparent;
	RoundTrip(TEXT("SparseDelta"), 4);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRVPSnapshotCorruption, "RuntimeVertexPaint.Snapshot.Corruption",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::ServerContext | EAutomationTestFlags::ProductFilter)

bool FRVPSnapshotCorruption::RunTest(const FString& Parameters)
{
	using namespace UE::VertexPaint;
	using EResult = EVertexPaintResult;
	Tests::FSnapshotFixture Fixture;
	Fixture.Image.Colors.Init(FColor::Green, 16);
	Fixture.Image.Colors[0] = FColor::Blue;
	FVertexPaintSnapshot Good;
	if (!TestTrue(TEXT("Encode two runs"), EncodeSnapshot(Fixture.View, {Fixture.Image}, Good) == EResult::Success) ||
	    !TestEqual(TEXT("RLE size"), Good.Data.Num(), Tests::PayloadOffset + 16 + 4))
	{
		return false;
	}
	auto Reject = [&](const TCHAR* Label, FVertexPaintSnapshot Input, EResult Expected, bool bRepairCRC = true)
	{
		if (bRepairCRC)
		{
			Tests::RefreshCRC(Input.Data);
		}
		TArray<FLODImage> Out;
		TestTrue(Label, DecodeSnapshot(Fixture.View, Input, Out) == Expected);
	};
	auto Bad = Good;
	Bad.Data[0] ^= 1;
	Reject(TEXT("Magic"), Bad, EResult::InvalidSnapshot);
	Bad = Good;
	Bad.Data[4] = 2;
	Reject(TEXT("Wire version"), Bad, EResult::SnapshotIncompatible);
	Bad = Good;
	Bad.FormatVersion = 2;
	Reject(TEXT("Outer version"), Bad, EResult::SnapshotIncompatible);
	Bad = Good;
	Bad.Data[Tests::PayloadOffset + 4] ^= 1;
	Reject(TEXT("CRC detects valid-looking color change"), Bad, EResult::InvalidSnapshot, false);
	Bad = Good;
	Bad.Data.RemoveAt(Tests::PayloadOffset);
	Reject(TEXT("Truncated payload"), Bad, EResult::InvalidSnapshot);
	for (int32 Offset : {8, 16, 30, Tests::PayloadOffset})
	{
		Bad = Good;
		Bad.Data[Offset + 3] = 0xff;
		Reject(*FString::Printf(TEXT("Oversize field at offset %d"), Offset), Bad, EResult::InvalidSnapshot);
	}
	Fixture.View.Levels[0].Resource->VertexBuffers.PositionVertexBuffer.VertexPosition(0).X += 1.f;
	Reject(TEXT("Same vertex count, changed positions"), Good, EResult::GeometryChanged);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
