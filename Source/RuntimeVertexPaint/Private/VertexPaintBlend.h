// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#pragma once

#include "RuntimeVertexPaintTypes.h"

namespace UE::VertexPaint
{
EVertexPaintResult ValidateSettings(const FVertexPaintSettings& Settings);
float EvaluateFalloff(EVertexPaintFalloff Falloff, float NormalizedDist, float InnerRadiusRatio, float Exponent);
FColor Blend(const FColor& Source, const FVertexPaintSettings& Settings, float Weight);
}
