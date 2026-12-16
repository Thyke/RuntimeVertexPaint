// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#include "RuntimeVertexPaintSubsystem.h"

#include "Components/StaticMeshComponent.h"
#include "CoreGlobals.h"
#include "Delegates/Delegate.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Math/BoxSphereBounds.h"
#include "Math/Quat.h"
#include "Math/Transform.h"
#include "Misc/AssertionMacros.h"
#include "Rendering/ColorVertexBuffer.h"
#include "RuntimeVertexPaintStats.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/ObjectKey.h"
#include "UObject/Object.h"
#include "VertexPaintBlend.h"
#include "VertexPaintBrush.h"
#include "VertexPaintHistory.h"
#include "VertexPaintMeshAccess.h"
#include "VertexPaintQueries.h"
#include "VertexPaintSnapshot.h"
#include "VertexPaintRender.h"
#include "VertexPaintSpatialCache.h"
#include "VertexPaintState.h"

namespace
{
FVertexPaintLODSelection SelectLevel(int32 Index)
{
	FVertexPaintLODSelection Selection;
	Selection.LODIndex = Index;
	return Selection;
}

bool MatchesOverride(const FVertexPaintLODState& State, const FColorVertexBuffer* Actual)
{
	return Actual == (State.ExpectedOverride ? State.ExpectedOverride : State.PendingAdoption);
}

void RetireAll(FVertexPaintComponentState& State)
{
	if (auto* Component = State.Component.Get())
	{
		TArray<int32> Indices;
		State.LODs.GenerateKeyArray(Indices);
		UE::VertexPaint::RetireOverrideBuffers(*Component, State, Indices);
	}
}
}

struct URuntimeVertexPaintSubsystem::FImpl
{
	using FView = UE::VertexPaint::FMeshView;
	using FLevel = UE::VertexPaint::FLODView;

	struct FPrepared
	{
		TSharedPtr<const FVertexPaintGeometry> Geometry;
		FVertexPaintLODState Initial;
	};

	FVertexPaintSpatialCache Cache;
	UE::VertexPaint::FPaintHistory History;
	TMap<FObjectKey, FVertexPaintComponentState> Components;
	FDelegateHandle TickEnd;
	int64 Revision = 0;
	uint32 MaintenanceFrame = 0;

	EVertexPaintResult AcquireLODState(const FView& View, const FLevel& Level, const FVertexPaintLODState* Existing,
	                                   bool bAdopt, FPrepared& Prepared)
	{
		if (Existing && !MatchesOverride(*Existing, Level.Override))
		{
			return EVertexPaintResult::OverrideConflict;
		}
		if (!Existing && Level.Override && !bAdopt)
		{
			return EVertexPaintResult::OverrideConflict;
		}

		Prepared.Geometry = Cache.Acquire(*View.Mesh, *View.Data, Level.Index, *Level.Resource);
		if (Existing)
		{
			return Existing->GeometryFingerprint == Prepared.Geometry->GeometryFingerprint &&
			               Existing->Colors.Num() == Prepared.Geometry->Positions.Num()
			           ? EVertexPaintResult::Success
			           : EVertexPaintResult::GeometryChanged;
		}
		Prepared.Initial.GeometryFingerprint = Prepared.Geometry->GeometryFingerprint;
		Prepared.Initial.PendingAdoption = Level.Override;
		return UE::VertexPaint::ReadInitialColors(Level, bAdopt, Prepared.Initial.Colors);
	}

	void MarkDirtyAndSchedule(FVertexPaintLODState& Level, const FVertexPaintDirtySpan& Span)
	{
		if (UE::VertexPaint::CanSubmitToGPU())
		{
			Level.Dirty.Include(Span.Begin, Span.End);
		}
	}

	using FImage = UE::VertexPaint::FLODImage;
	using FSource = UE::VertexPaint::FColorSource;
	using FStep = UE::VertexPaint::FPaintStep;

	EVertexPaintResult Read(UStaticMeshComponent* Component, const FView& View, const FLevel& Source, FSource& Out)
	{
		Out.Count = Source.Resource->GetNumVertices();
		const auto* State = Components.Find(FObjectKey(Component));
		if (State && State->Mesh.Get() != View.Mesh)
		{
			return EVertexPaintResult::GeometryChanged;
		}
		if (const auto* Level = State ? State->LODs.Find(Source.Index) : nullptr)
		{
			if (!MatchesOverride(*Level, Source.Override))
			{
				return EVertexPaintResult::OverrideConflict;
			}
			const auto Geometry = Cache.Acquire(*View.Mesh, *View.Data, Source.Index, *Source.Resource);
			if (Level->GeometryFingerprint != Geometry->GeometryFingerprint || Out.Count != Level->Colors.Num())
			{
				return EVertexPaintResult::GeometryChanged;
			}
			Out.CPU = &Level->Colors;
			Out.Fingerprint = Level->GeometryFingerprint;
		}
		else
		{
			const auto& Asset = Source.Resource->VertexBuffers.ColorVertexBuffer;
			if (Source.Override && UE::VertexPaint::CanReadColors(*Source.Override, Out.Count))
			{
				Out.Buffer = Source.Override;
			}
			else if (UE::VertexPaint::CanReadColors(Asset, Out.Count))
			{
				Out.Buffer = &Asset;
			}
		}
		return EVertexPaintResult::Success;
	}

	EVertexPaintResult ReadLevel(UWorld* World, UStaticMeshComponent* Component, int32 Index, FView& View, FSource& Out,
	                             bool bQueryOnly = true)
	{
		const auto Status = UE::VertexPaint::Resolve(World, Component, SelectLevel(Index), View, nullptr, bQueryOnly);
		return Status == EVertexPaintResult::Success ? Read(Component, View, View.Levels[0], Out) : Status;
	}

	// Both snapshot and history restores preflight every level before touching the component or its render resources.
	FVertexPaintReport Restore(UWorld* World, UStaticMeshComponent* Component, const FView& View,
	                           TArray<FImage>& Images, EVertexPaintUploadMode Mode, bool bAdopt, bool bRecord,
	                           bool bExplicitClear = false)
	{
		FVertexPaintReport Report;
		const FObjectKey Key(Component);
		auto* State = Components.Find(Key);
		FStep Step{Key, FObjectKey(View.Mesh), {}};
		TArray<int32> Remove;
		TArray<int32> Replace;
		for (int32 I = 0; I < Images.Num(); ++I)
		{
			const auto& Source = View.Levels[I];
			const auto& Image = Images[I];
			FSource Current;
			Report.Result = Read(Component, View, Source, Current);
			if (Report.Result != EVertexPaintResult::Success)
			{
				return Report;
			}
			const bool bSet = !Image.Colors.IsEmpty();
			if (!Current.CPU && Source.Override && (bExplicitClear || (bSet && !bAdopt)))
			{
				Report.Result = EVertexPaintResult::OverrideConflict;
				return Report;
			}
			if (!bSet && !Current.CPU)
			{
				continue;
			}
			if ((Current.CPU && Current.Fingerprint != Image.Fingerprint) ||
			    (bSet && Image.Colors.Num() != Current.Count))
			{
				Report.Result = EVertexPaintResult::GeometryChanged;
				return Report;
			}
			if (bSet && Current.CPU && *Current.CPU == Image.Colors)
			{
				continue;
			}
			if (bSet)
			{
				Replace.Add(I);
			}
			else
			{
				Remove.Add(Source.Index);
			}
			if (bRecord && History.IsEnabled())
			{
				auto& Delta = Step.Levels.AddDefaulted_GetRef();
				Delta.Index = Source.Index;
				Delta.Fingerprint = Image.Fingerprint;
				Delta.Count = Current.Count;
				Delta.bBefore = Current.CPU || Source.Override;
				Delta.bAfter = bSet;
				FSource Asset;
				Asset.Count = Current.Count;
				const auto& Buffer = Source.Resource->VertexBuffers.ColorVertexBuffer;
				Asset.Buffer = Buffer.GetNumVertices() ? &Buffer : nullptr;
				for (int32 V = 0; V < Current.Count; ++V)
				{
					const FColor Before = Current[V];
					const FColor After = bSet ? Image.Colors[V] : Asset[V];
					if (Before != After)
					{
						Delta.Changes.Add(UE::VertexPaint::FVertexDelta{V, Before, After});
					}
				}
			}
		}
		if (Remove.IsEmpty() && Replace.IsEmpty())
		{
			Report.Result = EVertexPaintResult::NoChange;
			return Report;
		}
		if (!State)
		{
			State = &Components.Add(Key);
			State->Component = Component;
			State->Mesh = View.Mesh;
		}
		if (!Remove.IsEmpty())
		{
			// A clear can arrive before the first deferred upload has replaced an explicitly adopted buffer.
			if (UE::VertexPaint::CanSubmitToGPU())
			{
				for (int32 Index : Remove)
				{
					auto& Level = State->LODs.FindChecked(Index);
					if (Level.PendingAdoption)
					{
						Level.ExpectedOverride = Level.PendingAdoption;
						Level.PendingAdoption = nullptr;
					}
				}
			}
			UE::VertexPaint::RetireOverrideBuffers(*Component, *State, Remove);
			for (int32 Index : Remove)
			{
				Report.ChangedVertices += State->LODs.FindChecked(Index).Colors.Num();
				State->LODs.Remove(Index);
			}
		}
		Report.CandidateVertices = Report.ChangedVertices;
		for (int32 I : Replace)
		{
			auto& Image = Images[I];
			auto& Level = State->LODs.FindOrAdd(Image.Index);
			const bool bNew = Level.Colors.IsEmpty();
			if (bNew)
			{
				Level.PendingAdoption = View.Levels[I].Override;
			}
			FVertexPaintDirtySpan Span;
			for (int32 V = 0; V < Image.Colors.Num(); ++V)
			{
				if (bNew || Level.Colors[V] != Image.Colors[V])
				{
					Span.Include(V, V + 1);
					++Report.ChangedVertices;
				}
			}
			Report.CandidateVertices += Image.Colors.Num();
			Level.GeometryFingerprint = Image.Fingerprint;
			Level.Colors = MoveTemp(Image.Colors);
			MarkDirtyAndSchedule(Level, Span);
		}
		Report.AffectedLODs = Remove.Num() + Replace.Num();
		Report.Result = EVertexPaintResult::Success;
		Report.SubmittedRevision = State->Revision = ++Revision;
		if (bRecord)
		{
			History.Commit(MoveTemp(Step));
		}
		if (State->LODs.IsEmpty())
		{
			Components.Remove(Key);
		}
		else if (Mode == EVertexPaintUploadMode::Immediate)
		{
			Submit(World, *State);
		}
		return Report;
	}

	FVertexPaintReport Replay(UWorld* World, UStaticMeshComponent* Component, bool bRedo, EVertexPaintUploadMode Mode)
	{
		FVertexPaintReport Report;
		if (!IsValid(Component) || Component->GetWorld() != World)
		{
			Report.Result = EVertexPaintResult::InvalidComponent;
			return Report;
		}
		const FObjectKey Key(Component);
		const auto* Step = History.Peek(Key, bRedo);
		if (!Step)
		{
			return Report;
		}
		if (Step->Mesh != FObjectKey(Component->GetStaticMesh().Get()))
		{
			Report.Result = EVertexPaintResult::GeometryChanged;
			return Report;
		}
		FView View;
		TArray<FImage> Images;
		for (const auto& Delta : Step->Levels)
		{
			FView Single;
			FSource Current;
			Report.Result = ReadLevel(World, Component, Delta.Index, Single, Current, false);
			if (Report.Result == EVertexPaintResult::InvalidLOD)
			{
				Report.Result = EVertexPaintResult::GeometryChanged;
			}
			if (Report.Result != EVertexPaintResult::Success)
			{
				return Report;
			}
			const auto& Source = Single.Levels[0];
			if (Delta.Count != Current.Count || Delta.Fingerprint != UE::VertexPaint::Fingerprint(*Source.Resource))
			{
				Report.Result = EVertexPaintResult::GeometryChanged;
				return Report;
			}
			if (bool(Current.CPU) != (bRedo ? Delta.bBefore : Delta.bAfter) || (!Current.CPU && Source.Override))
			{
				Report.Result = EVertexPaintResult::OverrideConflict;
				return Report;
			}
			View.Mesh = Single.Mesh;
			View.Data = Single.Data;
			View.Levels.Add(Source);
			auto& Image = Images.AddDefaulted_GetRef();
			Image.Index = Delta.Index;
			Image.Fingerprint = Delta.Fingerprint;
			if (bRedo ? Delta.bAfter : Delta.bBefore)
			{
				Current.CopyTo(Image.Colors);
				for (const auto& Change : Delta.Changes)
				{
					Image.Colors[Change.Index] = bRedo ? Change.After : Change.Before;
				}
			}
		}
		Report = Restore(World, Component, View, Images, Mode, false, false);
		if (Report.Result == EVertexPaintResult::Success || Report.Result == EVertexPaintResult::NoChange)
		{
			History.Advance(Key, bRedo);
		}
		return Report;
	}

	EVertexPaintResult Submit(UWorld* World, FVertexPaintComponentState& State)
	{
		SCOPE_CYCLE_COUNTER(STAT_RVPSubmit);
		if (!UE::VertexPaint::CanSubmitToGPU())
		{
			return EVertexPaintResult::NoChange;
		}
		auto* Component = State.Component.Get();
		if (!Component || Component->GetWorld() != World)
		{
			return EVertexPaintResult::InvalidComponent;
		}
		if (Component->GetStaticMesh().Get() != State.Mesh.Get())
		{
			return EVertexPaintResult::GeometryChanged;
		}

		TArray<int32> Attach;
		EVertexPaintResult Result = EVertexPaintResult::NoChange;
		EVertexPaintResult Failure = EVertexPaintResult::Success;
		for (auto& Pair : State.LODs)
		{
			auto& Level = Pair.Value;
			UE::VertexPaint::PollUpload(Level);
			if (Level.Dirty.IsEmpty() || Level.InitFence || Level.Upload)
			{
				continue;
			}

			// Streaming, mesh recompilation or another owner may intervene between edit and tick end.
			FView View;
			const auto Status = UE::VertexPaint::Resolve(World, Component, SelectLevel(Pair.Key), View);
			if (Status != EVertexPaintResult::Success)
			{
				Failure = Status;
				continue;
			}
			const auto& Source = View.Levels[0];
			if (!MatchesOverride(Level, Source.Override))
			{
				Failure = EVertexPaintResult::OverrideConflict;
				continue;
			}
			if (Cache.Acquire(*View.Mesh, *View.Data, Pair.Key, *Source.Resource)->GeometryFingerprint !=
			    Level.GeometryFingerprint)
			{
				Failure = EVertexPaintResult::GeometryChanged;
				continue;
			}
			if (!Level.ExpectedOverride)
			{
				Attach.Add(Pair.Key);
			}
			else if (UE::VertexPaint::EnqueuePartialUpload(Level))
			{
				Result = EVertexPaintResult::Success;
			}
		}
		if (!Attach.IsEmpty())
		{
			UE::VertexPaint::AttachInitialOverrideBuffer(*Component, State, Attach);
			Result = EVertexPaintResult::Success;
		}
		return Failure == EVertexPaintResult::Success ? Result : Failure;
	}

	FVertexPaintReport Apply(UWorld* World, UStaticMeshComponent* Component, const FVertexPaintBrush* Brush,
	                         const FVertexPaintSettings& Settings, const FVertexPaintLODSelection& Selection,
	                         EVertexPaintUploadMode Mode, const FTransform* ReplayTransform = nullptr)
	{
		SCOPE_CYCLE_COUNTER(STAT_RVPApply);
		FVertexPaintReport Report;
		Report.Result = UE::VertexPaint::ValidateSettings(Settings);
		if (Report.Result != EVertexPaintResult::Success)
		{
			return Report;
		}
		FView View;
		Report.Result = UE::VertexPaint::Resolve(World, Component, Selection, View);
		if (Report.Result != EVertexPaintResult::Success)
		{
			return Report;
		}
		const FTransform Transform = ReplayTransform ? *ReplayTransform : Component->GetComponentTransform();
		if (Brush)
		{
			if (!UE::VertexPaint::ValidateBrush(*Brush, Transform))
			{
				Report.Result = EVertexPaintResult::InvalidBrush;
				return Report;
			}
			if (!ReplayTransform && Component->IsRegistered() &&
			    !Component->Bounds.GetBox().Intersect(UE::VertexPaint::WorldBrushBounds(*Brush)))
			{
				Report.Result = EVertexPaintResult::NoVerticesFound;
				return Report;
			}
		}

		const FObjectKey Key(Component);
		auto* State = Components.Find(Key);
		if (State && State->Mesh.Get() != View.Mesh)
		{
			RetireAll(*State);
			Components.Remove(Key);
			Report.Result = EVertexPaintResult::GeometryChanged;
			return Report;
		}

		// Check all LODs before touching authoritative bytes. No pointers into a growing map survive insertion.
		TArray<FPrepared> Prepared;
		Prepared.SetNum(View.Levels.Num());
		for (int32 I = 0; I < View.Levels.Num(); ++I)
		{
			const auto& Source = View.Levels[I];
			Report.Result = AcquireLODState(View, Source, State ? State->LODs.Find(Source.Index) : nullptr,
			                                Settings.bAdoptExistingOverride, Prepared[I]);
			if (Report.Result != EVertexPaintResult::Success)
			{
				return Report;
			}
		}

		FStep Step{Key, FObjectKey(View.Mesh), {}};
		int32 Eligible = 0;
		for (int32 I = 0; I < View.Levels.Num(); ++I)
		{
			const int32 Index = View.Levels[I].Index;
			auto* Existing = State ? State->LODs.Find(Index) : nullptr;
			auto& Level = Existing ? *Existing : Prepared[I].Initial;
			UE::VertexPaint::FLODDelta Delta;
			const auto Edit =
			    UE::VertexPaint::EvaluateBrush(*Prepared[I].Geometry, Transform, Brush, Settings, Level.Colors, false,
			                                   History.IsEnabled() ? &Delta.Changes : nullptr);
			Report.CandidateVertices += Edit.Candidates;
			Eligible += Edit.Eligible;
			if (!Edit.Changed)
			{
				continue;
			}
			if (!State)
			{
				State = &Components.Add(Key);
				State->Component = Component;
				State->Mesh = View.Mesh;
			}
			if (History.IsEnabled())
			{
				Delta.Index = Index;
				Delta.Count = Level.Colors.Num();
				Delta.Fingerprint = Level.GeometryFingerprint;
				Delta.bBefore = Existing || View.Levels[I].Override;
				Delta.bAfter = true;
				Step.Levels.Add(MoveTemp(Delta));
			}
			MarkDirtyAndSchedule(Level, Edit.Dirty);
			if (!Existing)
			{
				State->LODs.Add(Index, MoveTemp(Level));
			}
			Report.ChangedVertices += Edit.Changed;
			++Report.AffectedLODs;
		}
		if (!Report.ChangedVertices)
		{
			Report.Result = Eligible ? EVertexPaintResult::NoChange : EVertexPaintResult::NoVerticesFound;
			return Report;
		}
		History.Commit(MoveTemp(Step));
		INC_DWORD_STAT_BY(STAT_RVPChanged, Report.ChangedVertices);
		State->Revision = ++Revision;
		Report.SubmittedRevision = State->Revision;
		if (Mode == EVertexPaintUploadMode::Immediate)
		{
			Submit(World, *State);
		}
		return Report;
	}
};

bool URuntimeVertexPaintSubsystem::DoesSupportWorldType(EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE || WorldType == EWorldType::GamePreview;
}

void URuntimeVertexPaintSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Impl = MakePimpl<FImpl>();
	Impl->TickEnd = FWorldDelegates::OnWorldTickEnd.AddWeakLambda(this,
	                                                              [this](UWorld* World, ELevelTick, float)
	                                                              {
		                                                              if (World == GetWorld())
		                                                              {
			                                                              FlushAllPendingPaint();
		                                                              }
	                                                              });
}

void URuntimeVertexPaintSubsystem::Deinitialize()
{
	if (Impl)
	{
		FWorldDelegates::OnWorldTickEnd.Remove(Impl->TickEnd);
		for (auto& Pair : Impl->Components)
		{
			RetireAll(Pair.Value);
		}
		Impl = nullptr;
	}
	Super::Deinitialize();
}

TStatId URuntimeVertexPaintSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(URuntimeVertexPaintSubsystem, STATGROUP_Tickables);
}

void URuntimeVertexPaintSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	check(IsInGameThread());
	Impl->Cache.Maintain();
	if ((Impl->MaintenanceFrame++ % 120) == 0)
	{
		Impl->History.Maintain();
	}
	for (auto It = Impl->Components.CreateIterator(); It; ++It)
	{
		auto& State = It.Value();
		auto* Component = State.Component.Get();
		if (!Component || !State.Mesh.IsValid() || Component->GetStaticMesh().Get() != State.Mesh.Get() ||
		    Component->GetWorld() != GetWorld())
		{
			RetireAll(State);
			It.RemoveCurrent();
			continue;
		}
		for (auto Level = State.LODs.CreateIterator(); Level; ++Level)
		{
			if (!MatchesOverride(Level.Value(), UE::VertexPaint::GetOverride(*Component, Level.Key())))
			{
				// The component or a foreign owner already detached our resource.
				Level.RemoveCurrent();
				continue;
			}
			UE::VertexPaint::PollUpload(Level.Value());
		}
		if (State.LODs.IsEmpty())
		{
			It.RemoveCurrent();
		}
	}
}

FVertexPaintReport URuntimeVertexPaintSubsystem::Paint(UStaticMeshComponent* Component,
                                                       const FVertexPaintRequest& Request)
{
	check(IsInGameThread());
	if (!Impl)
	{
		return {};
	}
	return Impl->Apply(GetWorld(), Component, &Request.Brush, Request.Settings, Request.LODSelection,
	                   Request.UploadMode);
}

FVertexPaintReport URuntimeVertexPaintSubsystem::FillVertexColors(UStaticMeshComponent* Component,
                                                                  const FVertexPaintSettings& Settings,
                                                                  const FVertexPaintLODSelection& LODSelection,
                                                                  EVertexPaintUploadMode UploadMode)
{
	check(IsInGameThread());
	if (!Impl)
	{
		return {};
	}
	return Impl->Apply(GetWorld(), Component, nullptr, Settings, LODSelection, UploadMode);
}

FVertexPaintReport URuntimeVertexPaintSubsystem::ClearVertexColors(UStaticMeshComponent* Component,
                                                                   const FVertexPaintLODSelection& LODSelection)
{
	check(IsInGameThread());
	FVertexPaintReport Report;
	if (!Impl)
	{
		return Report;
	}
	UE::VertexPaint::FMeshView View;
	Report.Result = UE::VertexPaint::Resolve(GetWorld(), Component, LODSelection, View);
	if (Report.Result != EVertexPaintResult::Success)
	{
		return Report;
	}
	const FObjectKey Key(Component);
	auto* State = Impl->Components.Find(Key);
	if (State && State->Mesh.Get() != View.Mesh)
	{
		RetireAll(*State);
		Impl->Components.Remove(Key);
		Report.Result = EVertexPaintResult::GeometryChanged;
		return Report;
	}
	TArray<UE::VertexPaint::FLODImage> Images;
	for (const auto& Source : View.Levels)
	{
		auto& Image = Images.AddDefaulted_GetRef();
		Image.Index = Source.Index;
		if (const auto* Level = State ? State->LODs.Find(Source.Index) : nullptr)
		{
			Image.Fingerprint = Level->GeometryFingerprint;
		}
	}
	return Impl->Restore(GetWorld(), Component, View, Images, EVertexPaintUploadMode::Deferred, false, true, true);
}

EVertexPaintResult URuntimeVertexPaintSubsystem::FlushPendingPaint(UStaticMeshComponent* Component)
{
	check(IsInGameThread());
	if (!Impl || !IsValid(Component) || Component->GetWorld() != GetWorld())
	{
		return EVertexPaintResult::InvalidComponent;
	}
	auto* State = Impl->Components.Find(FObjectKey(Component));
	return State ? Impl->Submit(GetWorld(), *State) : EVertexPaintResult::NoChange;
}

void URuntimeVertexPaintSubsystem::FlushAllPendingPaint()
{
	check(IsInGameThread());
	if (!Impl || !UE::VertexPaint::CanSubmitToGPU())
	{
		return;
	}
	for (auto& Pair : Impl->Components)
	{
		Impl->Submit(GetWorld(), Pair.Value);
	}
}

EVertexPaintResult URuntimeVertexPaintSubsystem::GetVertexColorByIndex(UStaticMeshComponent* Component,
                                                                       int32 VertexIndex, int32 LODIndex,
                                                                       FColor& OutColor)
{
	check(IsInGameThread());
	OutColor = FColor::White;
	if (!Impl)
	{
		return EVertexPaintResult::InvalidComponent;
	}
	UE::VertexPaint::FMeshView View;
	UE::VertexPaint::FColorSource Source;
	const auto Status = Impl->ReadLevel(GetWorld(), Component, LODIndex, View, Source);
	if (Status != EVertexPaintResult::Success)
	{
		return Status;
	}
	if (VertexIndex < 0 || VertexIndex >= Source.Count)
	{
		return EVertexPaintResult::NoVerticesFound;
	}
	OutColor = Source[VertexIndex];
	return EVertexPaintResult::Success;
}

FVertexPaintDiagnostics URuntimeVertexPaintSubsystem::GetPaintability(UStaticMeshComponent* Component, int32 LODIndex)
{
	check(IsInGameThread());
	FVertexPaintDiagnostics Diagnostics;
	if (!Impl)
	{
		return Diagnostics;
	}
	UE::VertexPaint::FMeshView View;
	Diagnostics.Result = UE::VertexPaint::Resolve(GetWorld(), Component, SelectLevel(LODIndex), View, &Diagnostics);
	if (Diagnostics.Result != EVertexPaintResult::Success)
	{
		return Diagnostics;
	}
	const auto& Source = View.Levels[0];
	const auto* State = Impl->Components.Find(FObjectKey(Component));
	const auto* Level = State ? State->LODs.Find(LODIndex) : nullptr;
	Diagnostics.bIsPluginOwnedOverride = Level && Source.Override && Level->ExpectedOverride == Source.Override;
	if (State && State->Mesh.Get() != View.Mesh)
	{
		Diagnostics.Result = EVertexPaintResult::GeometryChanged;
	}
	else if (Level ? !MatchesOverride(*Level, Source.Override) : Source.Override != nullptr)
	{
		Diagnostics.Result = EVertexPaintResult::OverrideConflict;
	}
	else if (Level && UE::VertexPaint::Fingerprint(*Source.Resource) != Level->GeometryFingerprint)
	{
		Diagnostics.Result = EVertexPaintResult::GeometryChanged;
	}
	Diagnostics.bCanPaint = Diagnostics.Result == EVertexPaintResult::Success;
	return Diagnostics;
}

void URuntimeVertexPaintSubsystem::InvalidateMeshCache(UStaticMesh* Mesh)
{
	check(IsInGameThread());
	if (Impl && IsValid(Mesh))
	{
		Impl->Cache.Invalidate(*Mesh);
	}
}

void URuntimeVertexPaintSubsystem::ClearSpatialCache()
{
	check(IsInGameThread());
	if (Impl)
	{
		Impl->Cache.Clear();
	}
}

FVertexPaintSample URuntimeVertexPaintSubsystem::SampleVertexColor(UStaticMeshComponent* Component,
                                                                   FVector WorldLocation, float SearchRadius,
                                                                   int32 LODIndex, EVertexPaintSampleMode SampleMode,
                                                                   EVertexPaintEncoding Encoding)
{
	check(IsInGameThread());
	UE::VertexPaint::FMeshView View;
	UE::VertexPaint::FColorSource Source;
	FVertexPaintSample Out;
	Out.Result =
	    Impl ? Impl->ReadLevel(GetWorld(), Component, LODIndex, View, Source) : EVertexPaintResult::InvalidComponent;
	if (Out.Result != EVertexPaintResult::Success)
	{
		return Out;
	}
	const auto Geometry = Impl->Cache.Acquire(*View.Mesh, *View.Data, LODIndex, *View.Levels[0].Resource);
	return UE::VertexPaint::Sample(Source, *Geometry, Component->GetComponentTransform(), WorldLocation, SearchRadius,
	                               SampleMode, Encoding);
}

FVertexPaintCoverage URuntimeVertexPaintSubsystem::GetChannelCoverage(UStaticMeshComponent* Component, int32 LODIndex,
                                                                      EVertexPaintChannels Channel, float Threshold,
                                                                      EVertexPaintEncoding Encoding)
{
	check(IsInGameThread());
	UE::VertexPaint::FMeshView View;
	UE::VertexPaint::FColorSource Source;
	FVertexPaintCoverage Out;
	Out.Result =
	    Impl ? Impl->ReadLevel(GetWorld(), Component, LODIndex, View, Source) : EVertexPaintResult::InvalidComponent;
	if (Out.Result != EVertexPaintResult::Success)
	{
		return Out;
	}
	return UE::VertexPaint::Coverage(Source, Channel, Threshold, Encoding);
}

EVertexPaintResult URuntimeVertexPaintSubsystem::GetAllVertexColors(UStaticMeshComponent* Component, int32 LODIndex,
                                                                    TArray<FColor>& OutColors)
{
	check(IsInGameThread());
	OutColors.Reset();
	UE::VertexPaint::FMeshView View;
	UE::VertexPaint::FColorSource Source;
	const auto Result =
	    Impl ? Impl->ReadLevel(GetWorld(), Component, LODIndex, View, Source) : EVertexPaintResult::InvalidComponent;
	if (Result == EVertexPaintResult::Success)
	{
		Source.CopyTo(OutColors);
	}
	return Result;
}

EVertexPaintResult URuntimeVertexPaintSubsystem::CaptureSnapshot(UStaticMeshComponent* Component,
                                                                 FVertexPaintSnapshot& OutSnapshot)
{
	check(IsInGameThread());
	if (!Impl)
	{
		return EVertexPaintResult::InvalidComponent;
	}
	UE::VertexPaint::FMeshView View;
	FVertexPaintLODSelection Selection;
	Selection.Mode = EVertexPaintLODMode::AllLODsRequired;
	auto Result = UE::VertexPaint::Resolve(GetWorld(), Component, Selection, View);
	if (Result != EVertexPaintResult::Success)
	{
		return Result;
	}
	TArray<UE::VertexPaint::FLODImage> Images;
	for (const auto& Source : View.Levels)
	{
		UE::VertexPaint::FColorSource Current;
		Result = Impl->Read(Component, View, Source, Current);
		if (Result != EVertexPaintResult::Success)
		{
			return Result;
		}
		auto& Image = Images.AddDefaulted_GetRef();
		Image.Index = Source.Index;
		Image.Fingerprint = UE::VertexPaint::Fingerprint(*Source.Resource);
		if (Current.CPU && Current.Fingerprint != Image.Fingerprint)
		{
			return EVertexPaintResult::GeometryChanged;
		}
		if (Current.CPU || Source.Override)
		{
			Current.CopyTo(Image.Colors);
		}
	}
	return UE::VertexPaint::EncodeSnapshot(View, Images, OutSnapshot);
}

EVertexPaintResult URuntimeVertexPaintSubsystem::ApplySnapshot(UStaticMeshComponent* Component,
                                                               const FVertexPaintSnapshot& Snapshot,
                                                               EVertexPaintUploadMode UploadMode,
                                                               bool bAdoptExistingOverride)
{
	check(IsInGameThread());
	if (!Impl)
	{
		return EVertexPaintResult::InvalidComponent;
	}
	UE::VertexPaint::FMeshView View;
	FVertexPaintLODSelection Selection;
	Selection.Mode = EVertexPaintLODMode::AllLODsRequired;
	auto Result = UE::VertexPaint::Resolve(GetWorld(), Component, Selection, View);
	if (Result != EVertexPaintResult::Success)
	{
		return Result;
	}
	TArray<UE::VertexPaint::FLODImage> Images;
	Result = UE::VertexPaint::DecodeSnapshot(View, Snapshot, Images);
	if (Result != EVertexPaintResult::Success)
	{
		return Result;
	}
	return Impl->Restore(GetWorld(), Component, View, Images, UploadMode, bAdoptExistingOverride, true).Result;
}

bool URuntimeVertexPaintSubsystem::BeginPaintTransaction(UStaticMeshComponent* Component)
{
	check(IsInGameThread());
	return Impl && IsValid(Component) && Component->GetWorld() == GetWorld() &&
	       IsValid(Component->GetStaticMesh().Get()) &&
	       Impl->History.Begin(FObjectKey(Component), FObjectKey(Component->GetStaticMesh().Get()));
}

bool URuntimeVertexPaintSubsystem::EndPaintTransaction(UStaticMeshComponent* Component)
{
	check(IsInGameThread());
	return Impl && IsValid(Component) && Impl->History.End(FObjectKey(Component));
}

FVertexPaintReport URuntimeVertexPaintSubsystem::UndoPaint(UStaticMeshComponent* Component,
                                                           EVertexPaintUploadMode UploadMode)
{
	check(IsInGameThread());
	return Impl ? Impl->Replay(GetWorld(), Component, false, UploadMode) : FVertexPaintReport{};
}

FVertexPaintReport URuntimeVertexPaintSubsystem::RedoPaint(UStaticMeshComponent* Component,
                                                           EVertexPaintUploadMode UploadMode)
{
	check(IsInGameThread());
	return Impl ? Impl->Replay(GetWorld(), Component, true, UploadMode) : FVertexPaintReport{};
}

bool URuntimeVertexPaintSubsystem::CanUndoPaint(UStaticMeshComponent* Component) const
{
	check(IsInGameThread());
	return Impl && IsValid(Component) && Component->GetWorld() == GetWorld() &&
	       Impl->History.Peek(FObjectKey(Component), false);
}

bool URuntimeVertexPaintSubsystem::CanRedoPaint(UStaticMeshComponent* Component) const
{
	check(IsInGameThread());
	return Impl && IsValid(Component) && Component->GetWorld() == GetWorld() &&
	       Impl->History.Peek(FObjectKey(Component), true);
}

void URuntimeVertexPaintSubsystem::ClearUndoHistory(UStaticMeshComponent* Component)
{
	check(IsInGameThread());
	if (Impl && IsValid(Component))
	{
		Impl->History.Clear(FObjectKey(Component));
	}
}

void URuntimeVertexPaintSubsystem::SetUndoHistoryEnabled(bool bEnabled)
{
	check(IsInGameThread());
	if (Impl)
	{
		Impl->History.SetEnabled(bEnabled);
	}
}

bool URuntimeVertexPaintSubsystem::IsUndoHistoryEnabled() const
{
	check(IsInGameThread());
	return Impl && Impl->History.IsEnabled();
}

void URuntimeVertexPaintSubsystem::SetUndoMemoryBudgetBytes(int64 Bytes)
{
	check(IsInGameThread());
	if (Impl)
	{
		Impl->History.SetBudget(Bytes);
	}
}

FVertexPaintReport URuntimeVertexPaintSubsystem::PaintRelative(UStaticMeshComponent* Component,
                                                               const FVertexPaintRequest& Request, FVector Scale)
{
	check(IsInGameThread());
	if (!Impl)
	{
		return {};
	}
	const FTransform Transform(FQuat::Identity, FVector::ZeroVector, Scale);
	return Impl->Apply(GetWorld(), Component, &Request.Brush, Request.Settings, Request.LODSelection,
	                   Request.UploadMode, &Transform);
}
