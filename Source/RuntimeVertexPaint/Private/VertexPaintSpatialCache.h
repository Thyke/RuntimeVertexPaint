// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Delegates/Delegate.h"
#include "Math/Box.h"
#include "Math/Vector.h"
#include "Templates/SharedPointer.h"
#include "UObject/ObjectKey.h"
#include "UObject/WeakObjectPtr.h"

class UStaticMesh;
class FStaticMeshRenderData;
struct FStaticMeshLODResources;

/** Published read-only after construction. All distances and coordinates are in mesh space. */
struct FVertexPaintGeometry
{
	struct FNode
	{
		FBox3f Bounds{ForceInit};
		int32 First = 0;
		int32 Count = 0;
		int32 Right = INDEX_NONE;
	};

	TArray<FVector3f> Positions;
	TArray<FVector3f> Normals;
	TArray<int32> VertexIndices;
	TArray<FNode> Nodes;
	FBox3f LocalBounds{ForceInit};
	uint64 GeometryFingerprint = 0;
	int64 MemoryBytes = 0;

	explicit FVertexPaintGeometry(const FStaticMeshLODResources& Resource);
	void QueryLocalBox(const FBox3f& LocalBox, TArray<int32>& OutCandidates) const;
	void QueryLocalSphere(const FVector3f& Center, float Radius, TArray<int32>& OutCandidates) const;
	int32 FindNearestVertex(const FVector3f& Center, float Radius) const;

  private:
	int32 BuildNode(int32 First, int32 Count);
};

/** World-local LRU. Eviction releases the cache reference independently of active brush readers. */
class FVertexPaintSpatialCache
{
  public:
	~FVertexPaintSpatialCache();
	TSharedRef<const FVertexPaintGeometry> Acquire(UStaticMesh& Mesh, const FStaticMeshRenderData& Data, int32 Index,
	                                               const FStaticMeshLODResources& Resource);
	void Invalidate(UStaticMesh& Mesh);
	void Clear();
	void Maintain();

  private:
	using FKey = TPair<FObjectKey, int32>;
	struct FEntry
	{
		TWeakObjectPtr<UStaticMesh> Mesh;
		const FStaticMeshRenderData* Data = nullptr;
		const void* Positions = nullptr;
		const void* Tangents = nullptr;
		TSharedPtr<const FVertexPaintGeometry> Geometry;
		double AccessTime = 0.0;
#if WITH_EDITOR
		FDelegateHandle Changed;
#endif
	};
	void Remove(FKey Key);
	TMap<FKey, FEntry> Entries;
	int64 TotalBytes = 0;
};
