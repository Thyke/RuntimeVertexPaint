// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#pragma once

#include "Math/Transform.h"
#include "RuntimeVertexPaintTypes.h"

class FColorVertexBuffer;
struct FVertexPaintGeometry;

namespace UE::VertexPaint
{
// Borrowed only while the resolved mesh view is alive. Null sources mean opaque white.
struct FColorSource
{
	const TArray<FColor>* CPU = nullptr;
	const FColorVertexBuffer* Buffer = nullptr;
	int32 Count = 0;
	uint64 Fingerprint = 0;
	FColor operator[](int32 Index) const;
	void CopyTo(TArray<FColor>& Out) const;
};

FVertexPaintSample Sample(const FColorSource& Colors, const FVertexPaintGeometry& Geometry, const FTransform& Transform,
                          FVector Center, float Radius, EVertexPaintSampleMode Mode, EVertexPaintEncoding Encoding);
FVertexPaintCoverage Coverage(const FColorSource& Colors, EVertexPaintChannels Channel, float Threshold,
                              EVertexPaintEncoding Encoding);
}
