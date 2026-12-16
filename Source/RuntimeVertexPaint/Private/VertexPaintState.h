// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#pragma once

#include "CoreTypes.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Math/Color.h"
#include "Math/NumericLimits.h"
#include "Math/UnrealMathUtility.h"
#include "RenderCommandFence.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "UObject/WeakObjectPtr.h"
#include <atomic>

class FColorVertexBuffer;
class UStaticMesh;
class UStaticMeshComponent;

/** Half-open interval in vertex units. */
struct FVertexPaintDirtySpan
{
	int32 Begin = MAX_int32;
	int32 End = 0;

	bool IsEmpty() const
	{
		return Begin >= End;
	}
	void Include(int32 First, int32 PastLast)
	{
		Begin = FMath::Min(Begin, First);
		End = FMath::Max(End, PastLast);
	}
};

enum class EVertexPaintUploadStatus : uint8
{
	Pending,
	Complete,
	Failed
};

/** Only the status crosses threads after publication. The command owns its payload. */
struct FVertexPaintUploadToken
{
	std::atomic<EVertexPaintUploadStatus> Status{EVertexPaintUploadStatus::Pending};
	FVertexPaintDirtySpan Span;
};

/** Game-thread authority. Buffer identities are checked against component-owned memory. */
struct FVertexPaintLODState
{
	TArray<FColor> Colors;
	uint64 GeometryFingerprint = 0;
	FColorVertexBuffer* ExpectedOverride = nullptr;
	FColorVertexBuffer* PendingAdoption = nullptr;
	FVertexPaintDirtySpan Dirty;
	TUniquePtr<FRenderCommandFence> InitFence;
	TSharedPtr<FVertexPaintUploadToken> Upload;
};

/** State is discarded when the component dies or switches mesh. */
struct FVertexPaintComponentState
{
	TWeakObjectPtr<UStaticMeshComponent> Component;
	TWeakObjectPtr<UStaticMesh> Mesh;
	TMap<int32, FVertexPaintLODState> LODs;
	int64 Revision = 0;
};
