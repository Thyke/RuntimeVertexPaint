// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#include "VertexPaintRender.h"

#include "Components/StaticMeshComponent.h"
#include "ComponentRecreateRenderStateContext.h"
#include "HAL/UnrealMemory.h"
#include "Misc/App.h"
#include "Misc/CoreMisc.h"
#include "RenderResource.h"
#include "Rendering/ColorVertexBuffer.h"
#include "RenderingThread.h"
#include "RHICommandList.h"
#include "RHIDefinitions.h"
#include "RHIGlobals.h"
#include "RHIResources.h"
#include "RuntimeVertexPaintLog.h"
#include "StaticMeshComponentLODInfo.h"
#include "Templates/UnrealTemplate.h"
#include "VertexPaintMeshAccess.h"

namespace UE::VertexPaint
{
bool CanSubmitToGPU()
{
	return FApp::CanEverRender() && !IsRunningDedicatedServer() && !GUsingNullRHI;
}

void PollUpload(FVertexPaintLODState& Level)
{
	if (Level.InitFence && Level.InitFence->IsFenceComplete())
	{
		Level.InitFence.Reset();
	}
	if (!Level.Upload)
	{
		return;
	}
	const EVertexPaintUploadStatus Status = Level.Upload->Status.load();
	if (Status == EVertexPaintUploadStatus::Pending)
	{
		return;
	}
	if (Status == EVertexPaintUploadStatus::Failed)
	{
		// Rebuild the payload from the newest CPU state, including intervening strokes.
		Level.Dirty.Include(Level.Upload->Span.Begin, Level.Upload->Span.End);
		UE_LOG(LogRuntimeVertexPaint, Verbose, TEXT("Retrying vertex color upload"));
	}
	Level.Upload.Reset();
}

static void ReleaseDetached(FColorVertexBuffer* Retired)
{
	ENQUEUE_RENDER_COMMAND(RVPRetireColors)(
	    [Retired](FRHICommandListImmediate&)
	    {
		    Retired->ReleaseResource();
		    delete Retired;
	    });
}

void AttachInitialOverrideBuffer(UStaticMeshComponent& Component, FVertexPaintComponentState& State,
                                 const TArray<int32>& Indices)
{
	if (!CanSubmitToGPU() || Indices.IsEmpty())
	{
		return;
	}
	int32 Required = Component.LODData.Num();
	for (int32 Index : Indices)
	{
		Required = FMath::Max(Required, Index + 1);
	}

	FComponentRecreateRenderStateContext Context(&Component);
	if (Component.LODData.Num() < Required)
	{
		Component.SetLODDataCount(Required, Required);
	}
	for (int32 Index : Indices)
	{
		auto& Level = State.LODs.FindChecked(Index);
		auto& Info = Component.LODData[Index];
		if (Level.ExpectedOverride || Info.OverrideVertexColors != Level.PendingAdoption)
		{
			continue;
		}

		// Only an explicitly adopted buffer may be replaced. Its colors were copied during preflight.
		if (Level.PendingAdoption)
		{
			Info.OverrideVertexColors = nullptr;
			ReleaseDetached(Level.PendingAdoption);
			Level.PendingAdoption = nullptr;
		}
		auto* Buffer = new FColorVertexBuffer();
		Buffer->InitFromColorArray(Level.Colors.GetData(), Level.Colors.Num(), sizeof(FColor), true);
		Info.OverrideVertexColors = Buffer;
		Level.ExpectedOverride = Buffer;
		BeginInitResource(Buffer);
		Level.InitFence = MakeUnique<FRenderCommandFence>();
		Level.InitFence->BeginFence(FRenderCommandFence::ESyncDepth::RHIThread);
		Level.Dirty = {};
	}
}

bool EnqueuePartialUpload(FVertexPaintLODState& Level)
{
	if (!CanSubmitToGPU() || !Level.ExpectedOverride || Level.InitFence || Level.Upload || Level.Dirty.IsEmpty())
	{
		return false;
	}
	const FVertexPaintDirtySpan Span = Level.Dirty;
	auto& Buffer = *Level.ExpectedOverride;
	if (Span.Begin < 0 || Span.End > Level.Colors.Num() || Buffer.GetNumVertices() != uint32(Level.Colors.Num()) ||
	    Buffer.GetStride() != sizeof(FColor) || !Buffer.GetAllowCPUAccess() || !Buffer.GetVertexData())
	{
		return false;
	}

	const uint64 Offset = uint64(Span.Begin) * sizeof(FColor);
	const uint64 Bytes = uint64(Span.End - Span.Begin) * sizeof(FColor);
	if (Offset + Bytes > MAX_uint32)
	{
		return false;
	}

	// Init no longer reads this mirror. Capture a strong RHI reference so a subsequent clear is safe.
	const FBufferRHIRef RHI = Buffer.GetRHI();
	if (!RHI)
	{
		return false;
	}
	TArray<FColor> Payload;
	Payload.Append(Level.Colors.GetData() + Span.Begin, Span.End - Span.Begin);
	FMemory::Memcpy(&Buffer.VertexColor(Span.Begin), Payload.GetData(), Bytes);

	auto Token = MakeShared<FVertexPaintUploadToken>();
	Token->Span = Span;
	Level.Upload = Token;
	Level.Dirty = {};
	ENQUEUE_RENDER_COMMAND(RVPUploadColors)(
	    [RHI, Offset, Bytes, Token, Payload = MoveTemp(Payload)](FRHICommandListImmediate& RHICmdList)
	    {
		    if (Offset + Bytes <= RHI->GetSize())
		    {
			    if (void* Dest = RHICmdList.LockBuffer(RHI, uint32(Offset), uint32(Bytes), RLM_WriteOnly))
			    {
				    FMemory::Memcpy(Dest, Payload.GetData(), Bytes);
				    RHICmdList.UnlockBuffer(RHI);
				    Token->Status.store(EVertexPaintUploadStatus::Complete);
				    return;
			    }
		    }
		    Token->Status.store(EVertexPaintUploadStatus::Failed);
	    });
	return true;
}

void RetireOverrideBuffers(UStaticMeshComponent& Component, FVertexPaintComponentState& State,
                           const TArray<int32>& Indices)
{
	if (!CanSubmitToGPU())
	{
		return;
	}
	TUniquePtr<FComponentRecreateRenderStateContext> Context;
	for (int32 Index : Indices)
	{
		auto* Level = State.LODs.Find(Index);
		if (!Level || !Level->ExpectedOverride || Level->ExpectedOverride != GetOverride(Component, Index))
		{
			continue;
		}
		if (!Context)
		{
			Context = MakeUnique<FComponentRecreateRenderStateContext>(&Component);
		}
		auto& Info = Component.LODData[Index];
		if (Level->ExpectedOverride == Info.OverrideVertexColors)
		{
			Info.OverrideVertexColors = nullptr;
			ReleaseDetached(Level->ExpectedOverride);
			Level->ExpectedOverride = nullptr;
		}
	}
}
}
