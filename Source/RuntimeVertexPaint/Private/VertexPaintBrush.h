// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#pragma once

#include "Math/Box.h"
#include "Math/Transform.h"
#include "RuntimeVertexPaintTypes.h"
#include "VertexPaintState.h"

struct FVertexPaintGeometry;

namespace UE::VertexPaint
{
struct FBrushResult
{
	FVertexPaintDirtySpan Dirty;
	int32 Candidates = 0;
	int32 Eligible = 0;
	int32 Changed = 0;
};

struct FVertexDelta;

bool ValidateBrush(const FVertexPaintBrush& Brush, const FTransform& MeshToWorld);
FBox WorldBrushBounds(const FVertexPaintBrush& Brush);

/** Operates on unique vertex indices with no UObject access. A null brush fills the entire level. */
FBrushResult EvaluateBrush(const FVertexPaintGeometry& Geometry, const FTransform& MeshToWorld,
                           const FVertexPaintBrush* Brush, const FVertexPaintSettings& Settings, TArray<FColor>& Colors,
                           bool bForceSerial = false, TArray<FVertexDelta>* Changes = nullptr);
}
