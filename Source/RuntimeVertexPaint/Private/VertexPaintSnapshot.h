// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#pragma once

#include "RuntimeVertexPaintTypes.h"

namespace UE::VertexPaint
{
struct FMeshView;

// Empty colors represent absence of an override. No valid LOD has zero vertices.
struct FLODImage
{
	int32 Index = INDEX_NONE;
	uint64 Fingerprint = 0;
	TArray<FColor> Colors;
};

EVertexPaintResult EncodeSnapshot(const FMeshView& View, const TArray<FLODImage>& Images, FVertexPaintSnapshot& Out);
EVertexPaintResult DecodeSnapshot(const FMeshView& View, const FVertexPaintSnapshot& Snapshot, TArray<FLODImage>& Out);
}
