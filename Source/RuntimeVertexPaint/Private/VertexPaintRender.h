// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#pragma once

#include "Containers/Array.h"
#include "VertexPaintState.h"

namespace UE::VertexPaint
{
bool CanSubmitToGPU();
void PollUpload(FVertexPaintLODState& Level);
void AttachInitialOverrideBuffer(UStaticMeshComponent& Component, FVertexPaintComponentState& State,
                                 const TArray<int32>& Indices);
bool EnqueuePartialUpload(FVertexPaintLODState& Level);
void RetireOverrideBuffers(UStaticMeshComponent& Component, FVertexPaintComponentState& State,
                           const TArray<int32>& Indices);
}
