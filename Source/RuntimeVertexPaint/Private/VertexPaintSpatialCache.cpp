// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#include "VertexPaintSpatialCache.h"

#include "Engine/StaticMesh.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Math/NumericLimits.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector4.h"
#include "Rendering/PositionVertexBuffer.h"
#include "Rendering/StaticMeshVertexBuffer.h"
#include "RuntimeVertexPaintStats.h"
#include "StaticMeshResources.h"
#include "VertexPaintMeshAccess.h"
#include <algorithm>

namespace
{
TAutoConsoleVariable<int32> CVarRVPCacheMiB(TEXT("rvp.CacheMiB"), 128, TEXT("Geometry budget per world in MiB."));
TAutoConsoleVariable<float> CVarRVPIdle(TEXT("rvp.CacheIdleSeconds"), 60.f,
                                        TEXT("Idle seconds before eviction. Zero disables idle eviction."));

template <typename TestBox, typename VisitPoint>
void VisitVertices(const FVertexPaintGeometry& Geometry, TestBox Intersects, VisitPoint Visit)
{
	if (Geometry.Nodes.IsEmpty())
	{
		for (int32 I = 0; I < Geometry.Positions.Num(); ++I)
		{
			Visit(I);
		}
		return;
	}
	// Median splits bound stack depth to fewer than 32 levels for int32 vertex indices.
	int32 Stack[32] = {};
	int32 Depth = 1;
	while (Depth)
	{
		const int32 Index = Stack[--Depth];
		const auto& Node = Geometry.Nodes[Index];
		if (!Intersects(Node.Bounds))
		{
			continue;
		}
		if (Node.Right != INDEX_NONE)
		{
			Stack[Depth++] = Node.Right;
			Stack[Depth++] = Index + 1;
			continue;
		}
		for (int32 I = Node.First; I < Node.First + Node.Count; ++I)
		{
			Visit(Geometry.VertexIndices[I]);
		}
	}
}
}

FVertexPaintGeometry::FVertexPaintGeometry(const FStaticMeshLODResources& Resource)
{
	SCOPE_CYCLE_COUNTER(STAT_RVPBuild);
	const auto& Buffers = Resource.VertexBuffers;
	const int32 Count = Resource.GetNumVertices();
	GeometryFingerprint = UE::VertexPaint::Fingerprint(Resource);
	Positions.Reserve(Count);
	Normals.Reserve(Count);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const FVector3f P = Buffers.PositionVertexBuffer.VertexPosition(Index);
		LocalBounds += P;
		Positions.Add(P);
		Normals.Add(FVector3f(Buffers.StaticMeshVertexBuffer.VertexTangentZ(Index)).GetSafeNormal());
	}
	if (Count >= 4096)
	{
		VertexIndices.SetNumUninitialized(Count);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			VertexIndices[Index] = Index;
		}
		BuildNode(0, Count);
	}
	MemoryBytes = sizeof(*this) + Positions.GetAllocatedSize() + Normals.GetAllocatedSize() +
	              VertexIndices.GetAllocatedSize() + Nodes.GetAllocatedSize();
}

int32 FVertexPaintGeometry::BuildNode(int32 First, int32 Count)
{
	const int32 Index = Nodes.AddDefaulted();
	auto& Node = Nodes[Index];
	Node.First = First;
	Node.Count = Count;
	for (int32 I = First; I < First + Count; ++I)
	{
		Node.Bounds += Positions[VertexIndices[I]];
	}
	if (Count > 32)
	{
		const FVector3f Size = Node.Bounds.GetSize();
		int32 Axis = Size.X >= Size.Y ? 0 : 1;
		if (Size.Z > Size[Axis])
		{
			Axis = 2;
		}
		auto* Start = VertexIndices.GetData() + First;
		const int32 Half = Count / 2;
		std::nth_element(Start, Start + Half, Start + Count,
		                 [this, Axis](int32 A, int32 B)
		                 {
			                 const float X = Positions[A][Axis];
			                 const float Y = Positions[B][Axis];
			                 return X == Y ? A < B : X < Y;
		                 });
		BuildNode(First, Half);
		const int32 Right = BuildNode(First + Half, Count - Half);
		Nodes[Index].Right = Right;
	}
	return Index;
}

void FVertexPaintGeometry::QueryLocalBox(const FBox3f& LocalBox, TArray<int32>& OutCandidates) const
{
	OutCandidates.Reset();
	VisitVertices(
	    *this, [&](const FBox3f& Bounds) { return LocalBox.Intersect(Bounds); },
	    [&](int32 Index)
	    {
		    if (LocalBox.IsInsideOrOn(Positions[Index]))
		    {
			    OutCandidates.Add(Index);
		    }
	    });
}

void FVertexPaintGeometry::QueryLocalSphere(const FVector3f& Center, float Radius, TArray<int32>& OutCandidates) const
{
	OutCandidates.Reset();
	if (Radius < 0)
	{
		return;
	}
	const float Limit = Radius * Radius;
	VisitVertices(
	    *this, [&](const FBox3f& Bounds) { return Bounds.ComputeSquaredDistanceToPoint(Center) <= Limit; },
	    [&](int32 Index)
	    {
		    if ((Positions[Index] - Center).SizeSquared() <= Limit)
		    {
			    OutCandidates.Add(Index);
		    }
	    });
}

int32 FVertexPaintGeometry::FindNearestVertex(const FVector3f& Center, float Radius) const
{
	if (Radius < 0)
	{
		return INDEX_NONE;
	}
	float Best = Radius * Radius;
	int32 Found = INDEX_NONE;
	VisitVertices(
	    *this, [&](const FBox3f& Bounds) { return Bounds.ComputeSquaredDistanceToPoint(Center) <= Best; },
	    [&](int32 Index)
	    {
		    const float Distance = (Positions[Index] - Center).SizeSquared();
		    if (Distance < Best || (Distance == Best && (Found == INDEX_NONE || Index < Found)))
		    {
			    Best = Distance;
			    Found = Index;
		    }
	    });
	return Found;
}

FVertexPaintSpatialCache::~FVertexPaintSpatialCache()
{
	Clear();
}

TSharedRef<const FVertexPaintGeometry> FVertexPaintSpatialCache::Acquire(UStaticMesh& Mesh,
                                                                         const FStaticMeshRenderData& Data, int32 Index,
                                                                         const FStaticMeshLODResources& Resource)
{
	const FKey Key(FObjectKey(&Mesh), Index);
	const auto& Buffers = Resource.VertexBuffers;
	const void* Positions = Buffers.PositionVertexBuffer.GetVertexData();
	const void* Tangents = Buffers.StaticMeshVertexBuffer.GetTangentData();
	const double Now = FPlatformTime::Seconds();
	if (auto* Existing = Entries.Find(Key))
	{
		if (Existing->Data == &Data && Existing->Positions == Positions && Existing->Tangents == Tangents &&
		    Existing->Geometry->Positions.Num() == Resource.GetNumVertices())
		{
			Existing->AccessTime = Now;
			return Existing->Geometry.ToSharedRef();
		}
		Remove(Key);
	}

	TSharedRef<const FVertexPaintGeometry> Geometry = MakeShared<FVertexPaintGeometry>(Resource);
	auto& Entry = Entries.Add(Key);
	Entry.Mesh = &Mesh;
	Entry.Data = &Data;
	Entry.Positions = Positions;
	Entry.Tangents = Tangents;
	Entry.Geometry = Geometry;
	Entry.AccessTime = Now;
#if WITH_EDITOR
	Entry.Changed = Mesh.GetOnMeshChanged().AddRaw(this, &FVertexPaintSpatialCache::Remove, Key);
#endif
	TotalBytes += Geometry->MemoryBytes;
	INC_MEMORY_STAT_BY(STAT_RVPCacheBytes, Geometry->MemoryBytes);
	Maintain();
	return Geometry;
}

void FVertexPaintSpatialCache::Remove(FKey Key)
{
	auto* Entry = Entries.Find(Key);
	if (!Entry)
	{
		return;
	}
#if WITH_EDITOR
	if (auto* Mesh = Entry->Mesh.Get())
	{
		Mesh->GetOnMeshChanged().Remove(Entry->Changed);
	}
#endif
	TotalBytes -= Entry->Geometry->MemoryBytes;
	DEC_MEMORY_STAT_BY(STAT_RVPCacheBytes, Entry->Geometry->MemoryBytes);
	Entries.Remove(Key);
}

void FVertexPaintSpatialCache::Invalidate(UStaticMesh& Mesh)
{
	TArray<FKey> Keys;
	Entries.GenerateKeyArray(Keys);
	for (const auto& Key : Keys)
	{
		if (Key.Key == FObjectKey(&Mesh))
		{
			Remove(Key);
		}
	}
}

void FVertexPaintSpatialCache::Clear()
{
	TArray<FKey> Keys;
	Entries.GenerateKeyArray(Keys);
	for (const auto& Key : Keys)
	{
		Remove(Key);
	}
}

void FVertexPaintSpatialCache::Maintain()
{
	const int64 Budget = int64(FMath::Max(0, CVarRVPCacheMiB.GetValueOnGameThread())) * 1024 * 1024;
	const double Now = FPlatformTime::Seconds();
	const float Idle = CVarRVPIdle.GetValueOnGameThread();
	TArray<FKey> Expired;
	for (const auto& Pair : Entries)
	{
		if (!Pair.Value.Mesh.IsValid() || (Idle > 0 && Now - Pair.Value.AccessTime > Idle))
		{
			Expired.Add(Pair.Key);
		}
	}
	for (const auto& Key : Expired)
	{
		Remove(Key);
	}
	while (TotalBytes > Budget && !Entries.IsEmpty())
	{
		FKey Oldest;
		double Earliest = MAX_dbl;
		for (const auto& Pair : Entries)
		{
			if (Pair.Value.AccessTime < Earliest)
			{
				Earliest = Pair.Value.AccessTime;
				Oldest = Pair.Key;
			}
		}
		Remove(Oldest);
	}
}
