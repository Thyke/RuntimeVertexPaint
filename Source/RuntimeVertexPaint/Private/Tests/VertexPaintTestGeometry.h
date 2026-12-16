// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#if WITH_DEV_AUTOMATION_TESTS

#pragma once

#include "Containers/Array.h"
#include "Math/Vector.h"
#include "Rendering/PositionVertexBuffer.h"
#include "Rendering/StaticMeshVertexBuffer.h"
#include "StaticMeshResources.h"

namespace UE::VertexPaint::Tests
{
/** Populate CPU streams without registering a render resource or loading a mesh asset. */
inline void InitLOD(FStaticMeshLODResources& LOD, const TArray<FVector3f>& Positions)
{
	LOD.VertexBuffers.PositionVertexBuffer.Init(Positions, true);
	auto& Tangents = LOD.VertexBuffers.StaticMeshVertexBuffer;
	Tangents.Init(Positions.Num(), 1, true);
	for (int32 Index = 0; Index < Positions.Num(); ++Index)
	{
		Tangents.SetVertexTangents(Index, FVector3f(1, 0, 0), FVector3f(0, 1, 0), FVector3f(0, 0, 1));
	}
	// Render-capable worlds skip levels with a zero serialized buffer size.
	LOD.BuffersSize = uint32(Positions.Num()) * uint32(sizeof(FVector3f));
}
} // namespace UE::VertexPaint::Tests

#endif // WITH_DEV_AUTOMATION_TESTS
