// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#pragma once

#include "RuntimeVertexPaintTypes.h"
#include "StaticMeshResources.h"
#include "Templates/RefCounting.h"

class UStaticMesh;
class UStaticMeshComponent;
class UWorld;
class FColorVertexBuffer;

namespace UE::VertexPaint
{
/** Holds the streamed resource until all CPU reads have finished. */
struct FLODView
{
	int32 Index = INDEX_NONE;
	TRefCountPtr<FStaticMeshLODResources> Resource;
	FColorVertexBuffer* Override = nullptr;
};

/** Stack-local view. Never store resource references across ticks. */
struct FMeshView
{
	UStaticMesh* Mesh = nullptr;
	FStaticMeshRenderData* Data = nullptr;
	TArray<FLODView> Levels;
};

EVertexPaintResult Resolve(UWorld* World, UStaticMeshComponent* Component, const FVertexPaintLODSelection& Selection,
                           FMeshView& Out, FVertexPaintDiagnostics* Diagnostics = nullptr, bool bQueryOnly = false);
bool CanReadColors(const FColorVertexBuffer& Buffer, uint32 Count);
FColorVertexBuffer* GetOverride(const UStaticMeshComponent& Component, int32 Index);
EVertexPaintResult ReadInitialColors(const FLODView& View, bool bAdopt, TArray<FColor>& Out);
uint64 Fingerprint(const FStaticMeshLODResources& Resource);
}
