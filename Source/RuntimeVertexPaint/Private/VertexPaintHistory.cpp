// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#include "VertexPaintHistory.h"

#include "Math/UnrealMathUtility.h"
#include "Templates/UnrealTemplate.h"

namespace UE::VertexPaint
{
void FLODDelta::Merge(FLODDelta&& Later)
{
	// Merge sorted runs, dropping vertices that returned to their initial value.
	TArray<FVertexDelta> Combined;
	int32 I = 0;
	int32 J = 0;
	while (I < Changes.Num() || J < Later.Changes.Num())
	{
		if (J == Later.Changes.Num() || (I < Changes.Num() && Changes[I].Index < Later.Changes[J].Index))
		{
			Combined.Add(Changes[I++]);
		}
		else if (I == Changes.Num() || Later.Changes[J].Index < Changes[I].Index)
		{
			Combined.Add(Later.Changes[J++]);
		}
		else
		{
			FVertexDelta Delta = Changes[I++];
			Delta.After = Later.Changes[J++].After;
			if (Delta.Before != Delta.After)
			{
				Combined.Add(Delta);
			}
		}
	}
	Changes = MoveTemp(Combined);
	bAfter = Later.bAfter;
}

int64 FPaintStep::Bytes() const
{
	int64 Total = sizeof(FPaintStep) + Levels.GetAllocatedSize();
	for (const auto& Level : Levels)
	{
		Total += Level.Changes.GetAllocatedSize();
	}
	return Total;
}

void FPaintHistory::SetEnabled(bool bValue)
{
	bEnabled = bValue;
	if (!bValue)
	{
		Undo.Empty();
		Redo.Empty();
		Open.Empty();
		Used = 0;
	}
}

void FPaintHistory::SetBudget(int64 Bytes)
{
	Budget = FMath::Max<int64>(0, Bytes);
	Trim();
}

void FPaintHistory::Trim()
{
	while (Used > Budget && (!Undo.IsEmpty() || !Redo.IsEmpty()))
	{
		// Removing the bottom of either stack preserves a contiguous reversible chain.
		auto& Stack = Undo.IsEmpty() ? Redo : Undo;
		Used -= Stack[0].Bytes();
		Stack.RemoveAt(0);
	}
}

bool FPaintHistory::Begin(FObjectKey Component, FObjectKey Mesh)
{
	if (!bEnabled || Open.Contains(Component))
	{
		return false;
	}
	Open.Add(Component, FPaintStep{Component, Mesh, {}});
	return true;
}

bool FPaintHistory::End(FObjectKey Component)
{
	FPaintStep Step;
	if (!Open.RemoveAndCopyValue(Component, Step))
	{
		return false;
	}
	Step.Levels.RemoveAll([](const FLODDelta& Level)
	                      { return Level.bBefore == Level.bAfter && Level.Changes.IsEmpty(); });
	Push(MoveTemp(Step));
	return true;
}

void FPaintHistory::Push(FPaintStep&& Step)
{
	if (Step.Levels.IsEmpty())
	{
		return;
	}
	for (auto& Level : Step.Levels)
	{
		Level.Changes.Shrink();
	}
	Step.Levels.Shrink();
	Used += Step.Bytes();
	Undo.Add(MoveTemp(Step));
	Trim();
}

void FPaintHistory::Discard(TArray<FPaintStep>& Stack, FObjectKey Component)
{
	Stack.RemoveAll(
	    [&](const FPaintStep& Step)
	    {
		    if (Step.Component != Component)
		    {
			    return false;
		    }
		    Used -= Step.Bytes();
		    return true;
	    });
}

void FPaintHistory::Commit(FPaintStep&& Step)
{
	if (!bEnabled || Step.Levels.IsEmpty())
	{
		return;
	}
	Discard(Redo, Step.Component);
	auto* Transaction = Open.Find(Step.Component);
	if (!Transaction)
	{
		Push(MoveTemp(Step));
		return;
	}
	if (Transaction->Mesh != Step.Mesh)
	{
		Clear(Step.Component);
		Push(MoveTemp(Step));
		return;
	}
	for (auto& Level : Step.Levels)
	{
		auto* Prior = Transaction->Levels.FindByPredicate([&](const FLODDelta& D) { return D.Index == Level.Index; });
		if (!Prior)
		{
			Transaction->Levels.Add(MoveTemp(Level));
		}
		else if (Prior->Count == Level.Count && Prior->Fingerprint == Level.Fingerprint)
		{
			Prior->Merge(MoveTemp(Level));
		}
		else
		{
			Clear(Step.Component);
			return;
		}
	}
}

const FPaintStep* FPaintHistory::Peek(FObjectKey Component, bool bRedo) const
{
	if (Open.Contains(Component))
	{
		return nullptr;
	}
	const auto& Stack = bRedo ? Redo : Undo;
	const int32 Index = Stack.FindLastByPredicate([&](const FPaintStep& Step) { return Step.Component == Component; });
	return Index == INDEX_NONE ? nullptr : &Stack[Index];
}

void FPaintHistory::Advance(FObjectKey Component, bool bRedo)
{
	auto& From = bRedo ? Redo : Undo;
	auto& To = bRedo ? Undo : Redo;
	const int32 Index = From.FindLastByPredicate([&](const FPaintStep& Step) { return Step.Component == Component; });
	To.Add(MoveTemp(From[Index]));
	From.RemoveAt(Index);
}

void FPaintHistory::Clear(FObjectKey Component)
{
	Open.Remove(Component);
	Discard(Undo, Component);
	Discard(Redo, Component);
}

void FPaintHistory::Maintain()
{
	for (auto It = Open.CreateIterator(); It; ++It)
	{
		if (!It.Key().ResolveObjectPtr())
		{
			It.RemoveCurrent();
		}
	}
	auto Expired = [this](const FPaintStep& Step)
	{
		if (Step.Component.ResolveObjectPtr())
		{
			return false;
		}
		Used -= Step.Bytes();
		return true;
	};
	Undo.RemoveAll(Expired);
	Redo.RemoveAll(Expired);
}
}
