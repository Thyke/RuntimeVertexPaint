// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#include "VertexPaintMeshAccess.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SplineMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "HAL/UnrealMemory.h"
#include "Rendering/ColorVertexBuffer.h"
#include "Rendering/PositionVertexBuffer.h"
#include "Rendering/StaticMeshVertexBuffer.h"
#include "StaticMeshComponentLODInfo.h"
#include "UObject/Object.h"
#include "VertexPaintRender.h"

namespace UE::VertexPaint
{
FColorVertexBuffer* GetOverride(const UStaticMeshComponent& Component, int32 Index)
{
	return Component.LODData.IsValidIndex(Index) ? Component.LODData[Index].OverrideVertexColors : nullptr;
}

bool CanReadColors(const FColorVertexBuffer& Buffer, uint32 Count)
{
	return Buffer.GetNumVertices() == Count && Buffer.GetAllowCPUAccess() && Buffer.GetVertexData() != nullptr;
}

static bool HasCPUData(const FLODView& View, bool bQueryOnly)
{
	const FStaticMeshVertexBuffers& Buffers = View.Resource->VertexBuffers;
	const auto& Positions = Buffers.PositionVertexBuffer;
	const auto& Tangents = Buffers.StaticMeshVertexBuffer;
	const auto& Colors = Buffers.ColorVertexBuffer;
	const uint32 Count = Positions.GetNumVertices();
	return Count > 0 && Count <= MAX_int32 && Positions.GetAllowCPUAccess() && Positions.GetVertexData() &&
	       Tangents.GetNumVertices() == Count && Tangents.GetAllowCPUAccess() && Tangents.GetTangentData() &&
	       (bQueryOnly || !Colors.GetNumVertices() || CanReadColors(Colors, Count)) &&
	       (bQueryOnly || !View.Override || CanReadColors(*View.Override, Count));
}

EVertexPaintResult Resolve(UWorld* World, UStaticMeshComponent* Component, const FVertexPaintLODSelection& Selection,
                           FMeshView& Out, FVertexPaintDiagnostics* Diagnostics, bool bQueryOnly)
{
	if (!IsValid(Component) || !World || Component->GetWorld() != World)
	{
		return EVertexPaintResult::InvalidComponent;
	}
	if (Component->IsA<UInstancedStaticMeshComponent>() || Component->IsA<USplineMeshComponent>())
	{
		return EVertexPaintResult::UnsupportedComponent;
	}
	UStaticMesh* Mesh = Component->GetStaticMesh();
	if (!IsValid(Mesh))
	{
		return EVertexPaintResult::InvalidMesh;
	}
	if (Mesh->IsCompiling() || Mesh->HasPendingInitOrStreaming())
	{
		return EVertexPaintResult::MeshNotReady;
	}
	Out.Mesh = Mesh;
	Out.Data = Mesh->GetRenderData();
	if (!Out.Data || !Out.Data->LODResources.Num())
	{
		return EVertexPaintResult::MeshNotReady;
	}
	if (Mesh->HasValidNaniteData())
	{
		return EVertexPaintResult::NaniteUnsupported;
	}
	if (!Component->CanMeshPaintVertexColors())
	{
		return EVertexPaintResult::MeshPaintingDisabled;
	}

	auto& Resources = Out.Data->LODResources;
	const bool bSingle = Selection.Mode == EVertexPaintLODMode::SingleLOD;
	if ((bSingle && !Resources.IsValidIndex(Selection.LODIndex)) ||
	    Selection.Mode > EVertexPaintLODMode::AllLODsRequired)
	{
		return EVertexPaintResult::InvalidLOD;
	}
	int32 First = Out.Data->GetCurrentFirstLODIdx(0);
	// A CPU-only mesh may have no serialized GPU buffer size, which the renderer uses to reject LODs.
	if (!CanSubmitToGPU())
	{
		First = Out.Data->CurrentFirstLODIdx;
	}
	for (int32 Index = 0; Index < Resources.Num(); ++Index)
	{
		const bool bSelected = !bSingle || Index == Selection.LODIndex;
		if (!bSelected && !Diagnostics)
		{
			continue;
		}
		if (First == INDEX_NONE || Index < First)
		{
			if (bSelected && !Diagnostics && Selection.Mode != EVertexPaintLODMode::AllResidentLODs)
			{
				return EVertexPaintResult::LODNotResident;
			}
			continue;
		}
		TRefCountPtr<FStaticMeshLODResources> Guard(&Resources[Index]);
		const bool bResident = Guard->GetNumVertices() > 0;
		if (!bResident)
		{
			if (bSelected && !Diagnostics && Selection.Mode != EVertexPaintLODMode::AllResidentLODs)
			{
				return EVertexPaintResult::LODNotResident;
			}
			continue;
		}
		if (Diagnostics)
		{
			++Diagnostics->ResidentLODCount;
		}
		if (bSelected)
		{
			FLODView& Level = Out.Levels.AddDefaulted_GetRef();
			Level.Index = Index;
			Level.Resource = Guard;
			Level.Override = GetOverride(*Component, Index);
		}
	}
	if (Out.Levels.IsEmpty())
	{
		return EVertexPaintResult::LODNotResident;
	}
	for (const FLODView& Level : Out.Levels)
	{
		const bool bAccessible = HasCPUData(Level, bQueryOnly);
		if (Diagnostics)
		{
			Diagnostics->VertexCount = Level.Resource->GetNumVertices();
			Diagnostics->bHasCPUAccess = bAccessible;
			Diagnostics->bHasOverride = Level.Override != nullptr;
		}
		if (!bAccessible)
		{
			return EVertexPaintResult::CPUAccessRequired;
		}
	}
	return EVertexPaintResult::Success;
}

EVertexPaintResult ReadInitialColors(const FLODView& View, bool bAdopt, TArray<FColor>& Out)
{
	if (View.Override && !bAdopt)
	{
		return EVertexPaintResult::OverrideConflict;
	}
	const int32 Count = View.Resource->GetNumVertices();
	const auto& Buffer = View.Override ? *View.Override : View.Resource->VertexBuffers.ColorVertexBuffer;
	if (!Buffer.GetNumVertices())
	{
		Out.Init(FColor::White, Count);
	}
	else
	{
		if (!CanReadColors(Buffer, Count))
		{
			return EVertexPaintResult::CPUAccessRequired;
		}
		Out.SetNumUninitialized(Count);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Out[Index] = Buffer.VertexColor(Index);
		}
	}
	return EVertexPaintResult::Success;
}

uint64 Fingerprint(const FStaticMeshLODResources& Resource)
{
	const auto& Buffer = Resource.VertexBuffers.PositionVertexBuffer;
	uint64 Hash = 14695981039346656037ull;
	// Hash canonical little-endian scalar bits, independent of native vector layout.
	auto Consume = [&Hash](uint32 Bits)
	{
		for (int32 Shift = 0; Shift < 32; Shift += 8)
		{
			Hash = (Hash ^ uint8(Bits >> Shift)) * 1099511628211ull;
		}
	};
	const uint32 Count = Buffer.GetNumVertices();
	Consume(Count);
	for (uint32 Index = 0; Index < Count; ++Index)
	{
		const FVector3f P = Buffer.VertexPosition(Index);
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			uint32 Bits;
			const float Value = P[Axis];
			FMemory::Memcpy(&Bits, &Value, sizeof(Bits));
			Consume(Bits);
		}
	}
	return Hash;
}
}
