// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "CoreTypes.h"
#include "Math/Color.h"
#include "UObject/ObjectKey.h"

namespace UE::VertexPaint
{
struct FVertexDelta
{
	int32 Index;
	FColor Before;
	FColor After;
};

struct FLODDelta
{
	int32 Index = INDEX_NONE;
	int32 Count = 0;
	uint64 Fingerprint = 0;
	bool bBefore = false;
	bool bAfter = false;
	TArray<FVertexDelta> Changes;

	void Merge(FLODDelta&& Later);
};

struct FPaintStep
{
	FObjectKey Component;
	FObjectKey Mesh;
	TArray<FLODDelta> Levels;
	int64 Bytes() const;
};

// Each stack spans the world. The most recent matching component entry is its stack top.
class FPaintHistory
{
public:
	bool IsEnabled() const
	{
		return bEnabled;
	}
	void SetEnabled(bool bValue);
	void SetBudget(int64 Bytes);
	bool Begin(FObjectKey Component, FObjectKey Mesh);
	bool End(FObjectKey Component);
	void Commit(FPaintStep&& Step);
	const FPaintStep* Peek(FObjectKey Component, bool bRedo) const;
	void Advance(FObjectKey Component, bool bRedo);
	void Clear(FObjectKey Component);
	void Maintain();

private:
	void Trim();
	void Push(FPaintStep&& Step);
	void Discard(TArray<FPaintStep>& Stack, FObjectKey Component);
	bool bEnabled = true;
	int64 Budget = 16 * 1024 * 1024;
	int64 Used = 0;
	TArray<FPaintStep> Undo;
	TArray<FPaintStep> Redo;
	TMap<FObjectKey, FPaintStep> Open;
};
}
