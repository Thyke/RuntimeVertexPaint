// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#include "RuntimeVertexPaintReplicationComponent.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "Math/Transform.h"
#include "Math/UnrealMathUtility.h"
#include "Net/UnrealNetwork.h"
#include "RuntimeVertexPaintLog.h"
#include "RuntimeVertexPaintSubsystem.h"
#include "Serialization/Archive.h"
#include "UObject/Object.h"
#include "VertexPaintBlend.h"
#include "VertexPaintBrush.h"
#include "VertexPaintMeshAccess.h"

namespace
{
using FOp = FVertexPaintReplicatedOpItem;
using FBaseline = FVertexPaintReplicatedSnapshotItem;
using EResult = EVertexPaintResult;
constexpr uint8 StrokeOp = 0;
constexpr uint8 FillOp = 1;
constexpr uint8 ClearOp = 2;
constexpr uint8 FilterFlag = 1;
constexpr uint8 AdoptFlag = 2;
constexpr uint8 SRGBFlag = 4;
constexpr uint32 MaxPayload = 16 * 1024 * 1024;

FVertexPaintReport PaintStatus(EResult Status)
{
	FVertexPaintReport Report;
	Report.Result = Status;
	return Report;
}

bool Accepted(EResult Result)
{
	return Result == EResult::Success || Result == EResult::NoChange;
}

bool RetryPaint(EResult Result, FName Name)
{
	if (Result == EResult::InvalidMesh || Result == EResult::MeshNotReady || Result == EResult::LODNotResident ||
	    Result == EResult::InvalidComponent)
	{
		return true;
	}
	UE_LOG(LogRuntimeVertexPaint, Warning, TEXT("Cannot replay paint on %s (result %d)"), *Name.ToString(),
	       int32(Result));
	return false;
}

FVector QuantizePaintVector(FVector V, double Scale)
{
	return FVector(FMath::RoundToDouble(V.X * Scale), FMath::RoundToDouble(V.Y * Scale),
	               FMath::RoundToDouble(V.Z * Scale)) /
	       Scale;
}

FOp MakePaintOp(UStaticMeshComponent& Target, uint8 Type, const FVertexPaintRequest& Request)
{
	FOp Op;
	Op.OpType = Type;
	Op.ComponentName = Target.GetFName();
	const auto& Settings = Request.Settings;
	Op.Color = Settings.Color;
	Op.Strength = Settings.Strength;
	Op.BlendMask = uint8((uint8(Settings.BlendMode) << 4) | Settings.WriteMask);
	Op.Flags = (Settings.bAdoptExistingOverride ? AdoptFlag : 0) |
	           (Settings.Encoding == EVertexPaintEncoding::SRGB ? SRGBFlag : 0);
	if (Type != StrokeOp)
	{
		return Op;
	}

	// Strip translation and rotation at authoring time. Preserve scale so replay does not depend on later motion.
	const auto& Transform = Target.GetComponentTransform();
	const auto& Brush = Request.Brush;
	Op.MeshScale = FVector3f(Transform.GetScale3D());
	Op.ShapeFalloff = uint8((uint8(Brush.Shape) << 4) | uint8(Brush.Falloff));
	Op.Center = FVector_NetQuantize10(QuantizePaintVector(Transform.InverseTransformPositionNoScale(Brush.Center), 10));
	if (Brush.Shape != EVertexPaintBrushShape::Sphere && Brush.Shape != EVertexPaintBrushShape::Point)
	{
		const auto Relative = (Transform.GetRotation().Inverse() * Brush.Rotation.Quaternion()).Rotator();
		auto Axis = [](double Angle)
		{ return FRotator::DecompressAxisFromShort(FRotator::CompressAxisToShort(Angle)); };
		Op.Rotation = FRotator(Axis(Relative.Pitch), Axis(Relative.Yaw), Axis(Relative.Roll));
	}
	if (Brush.Shape == EVertexPaintBrushShape::Box)
	{
		Op.HalfExtents = FVector_NetQuantize10(QuantizePaintVector(Brush.HalfExtents, 10));
	}
	else
	{
		Op.Radius = Brush.Radius;
	}
	if (Brush.Shape == EVertexPaintBrushShape::Capsule || Brush.Shape == EVertexPaintBrushShape::Cylinder)
	{
		Op.HalfHeight = Brush.HalfHeight;
	}
	Op.InnerRadiusRatio = Brush.InnerRadiusRatio;
	if (Brush.Falloff == EVertexPaintFalloff::Exponential)
	{
		Op.Exponent = Brush.Exponent;
	}
	if (Brush.bUseNormalFilter)
	{
		Op.Flags |= FilterFlag;
		const FVector Relative = Transform.InverseTransformVectorNoScale(Brush.ReferenceNormalWorld.GetSafeNormal());
		Op.ReferenceNormalWorld = FVector_NetQuantizeNormal(QuantizePaintVector(Relative, 32767));
		Op.MaxNormalAngleDegrees = Brush.MaxNormalAngleDegrees;
	}
	return Op;
}
}

bool FVertexPaintReplicatedPayload::NetSerialize(FArchive& Ar, UPackageMap*, bool& bOutSuccess)
{
	FString Path;
	uint32 Size = 0;
	if (Ar.IsSaving())
	{
		Path = Snapshot.MeshPath.ToString();
		Size = uint32(Snapshot.Data.Num());
	}
	Ar << Snapshot.FormatVersion << Path;
	Ar.SerializeIntPacked(Size);
	if (Ar.IsError() || Size > MaxPayload || Size < 16)
	{
		Ar.SetError();
		bOutSuccess = false;
		return false;
	}
	if (Ar.IsLoading())
	{
		Snapshot.MeshPath = FSoftObjectPath(Path);
		Snapshot.Data.SetNumUninitialized(int32(Size));
	}
	Ar.Serialize(Snapshot.Data.GetData(), Size);
	bOutSuccess = !Ar.IsError();
	return bOutSuccess;
}

void FVertexPaintReplicatedOpList::PostReplicatedReceive(const FFastArraySerializer::FPostReplicatedReceiveParameters&)
{
	if (Owner.IsValid())
	{
		Owner->QueueSync();
	}
}

void FVertexPaintReplicatedSnapshotList::PostReplicatedReceive(
    const FFastArraySerializer::FPostReplicatedReceiveParameters&)
{
	if (Owner.IsValid())
	{
		Owner->QueueSync();
	}
}

URuntimeVertexPaintReplicationComponent::URuntimeVertexPaintReplicationComponent()
{
	SetIsReplicatedByDefault(true);
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

void URuntimeVertexPaintReplicationComponent::OnRegister()
{
	Super::OnRegister();
	OpList.Owner = this;
	SnapshotList.Owner = this;
	if (!OpList.Items.IsEmpty() || !SnapshotList.Items.IsEmpty())
	{
		QueueSync();
	}
}

void URuntimeVertexPaintReplicationComponent::BeginPlay()
{
	Super::BeginPlay();
	// Initial replication may have finished before the tick function was registered.
	if (!OpList.Items.IsEmpty() || !SnapshotList.Items.IsEmpty())
	{
		QueueSync();
	}
}

void URuntimeVertexPaintReplicationComponent::GetLifetimeReplicatedProps(
    TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(URuntimeVertexPaintReplicationComponent, bAllowClientPaintRequests);
	DOREPLIFETIME(URuntimeVertexPaintReplicationComponent, OpList);
	DOREPLIFETIME(URuntimeVertexPaintReplicationComponent, SnapshotList);
}

UStaticMeshComponent* URuntimeVertexPaintReplicationComponent::ResolveTarget(UStaticMeshComponent* Target,
                                                                             FName Name) const
{
	AActor* Actor = GetOwner();
	if (!IsValid(Actor))
	{
		return nullptr;
	}
	if (Target)
	{
		return IsValid(Target) && Target->GetOwner() == Actor ? Target : nullptr;
	}
	TArray<UStaticMeshComponent*> Meshes;
	Actor->GetComponents(Meshes);
	for (auto* Mesh : Meshes)
	{
		if (IsValid(Mesh) && (Name.IsNone() || Mesh->GetFName() == Name))
		{
			return Mesh;
		}
	}
	return nullptr;
}

FVertexPaintReport URuntimeVertexPaintReplicationComponent::Execute(URuntimeVertexPaintSubsystem& System,
                                                                    UStaticMeshComponent* Target, const FOp& Op,
                                                                    const FVertexPaintLODSelection& Selection,
                                                                    EVertexPaintUploadMode Mode)
{
	if (Op.OpType == ClearOp)
	{
		return System.ClearVertexColors(Target, Selection);
	}
	FVertexPaintRequest Request;
	Request.LODSelection = Selection;
	Request.UploadMode = Mode;
	auto& Settings = Request.Settings;
	Settings.Color = Op.Color;
	Settings.Strength = Op.Strength;
	Settings.BlendMode = EVertexPaintBlendMode(Op.BlendMask >> 4);
	Settings.WriteMask = Op.BlendMask & 15;
	Settings.Encoding = (Op.Flags & SRGBFlag) ? EVertexPaintEncoding::SRGB : EVertexPaintEncoding::Linear;
	Settings.bAdoptExistingOverride = (Op.Flags & AdoptFlag) != 0;
	if (Op.OpType == FillOp)
	{
		return System.FillVertexColors(Target, Settings, Selection, Mode);
	}
	auto& Brush = Request.Brush;
	Brush.Shape = EVertexPaintBrushShape(Op.ShapeFalloff >> 4);
	Brush.Falloff = EVertexPaintFalloff(Op.ShapeFalloff & 15);
	Brush.Center = Op.Center;
	Brush.Rotation = Op.Rotation;
	Brush.Radius = Op.Radius;
	Brush.HalfHeight = Op.HalfHeight;
	Brush.HalfExtents = Op.HalfExtents;
	Brush.InnerRadiusRatio = Op.InnerRadiusRatio;
	Brush.Exponent = Op.Exponent;
	Brush.bUseNormalFilter = (Op.Flags & FilterFlag) != 0;
	Brush.ReferenceNormalWorld = Op.ReferenceNormalWorld;
	Brush.MaxNormalAngleDegrees = Op.MaxNormalAngleDegrees;
	return System.PaintRelative(Target, Request, FVector(Op.MeshScale));
}

bool URuntimeVertexPaintReplicationComponent::FitsBudget(FName Name, const FVertexPaintSnapshot* Replacement,
                                                         int32 NewOps, const TArray<int32>& Pruned) const
{
	// Bound the initial bunch too. Leave headroom for actor properties and FastArray headers/deletions.
	static const auto* Limit =
	    IConsoleManager::Get().FindConsoleVariable(TEXT("net.MaxConstructedPartialBunchSizeBytes"));
	const int64 Budget = (Limit ? int64(Limit->GetInt()) : 65536) * 3 / 4;
	auto OpCost = [](FName Key) { return 256LL + 2LL * Key.ToString().Len(); };
	auto BaselineCost = [](FName Key, const FVertexPaintSnapshot& Snapshot)
	{ return 128LL + Snapshot.Data.Num() + 2LL * (Key.ToString().Len() + Snapshot.MeshPath.ToString().Len()); };
	int32 JournalCount = NewOps;
	int32 BaselineCount = Replacement ? 1 : 0;
	int64 Total = NewOps * OpCost(Name);
	if (Replacement)
	{
		if (Replacement->Data.Num() > MaxReplicatedSnapshotBytes || uint32(Replacement->Data.Num()) > MaxPayload)
		{
			return false;
		}
		Total += BaselineCost(Name, *Replacement);
	}
	for (const auto& Item : SnapshotList.Items)
	{
		if (!Replacement || Item.ComponentName != Name)
		{
			++BaselineCount;
			Total += BaselineCost(Item.ComponentName, Item.Payload.Snapshot);
		}
	}
	for (const auto& Item : OpList.Items)
	{
		if (Item.ComponentName != Name || (!Replacement && !Pruned.Contains(Item.LODIndex)))
		{
			++JournalCount;
			Total += OpCost(Item.ComponentName);
		}
	}
	const int32 Changes = FFastArraySerializer::GetMaxNumberOfAllowedChangesPerUpdate();
	return Total <= Budget && BaselineCount <= Changes && JournalCount <= Changes &&
	       JournalCount <= FFastArraySerializer::GetMaxNumberOfAllowedDeletionsPerUpdate();
}

FVertexPaintReport URuntimeVertexPaintReplicationComponent::Dispatch(UStaticMeshComponent* Target, uint8 Type,
                                                                     const FVertexPaintRequest& Request)
{
	Target = ResolveTarget(Target);
	if (!Target || !GetWorld())
	{
		return PaintStatus(EResult::InvalidComponent);
	}
	const auto& Settings = Request.Settings;
	const auto& Selection = Request.LODSelection;
	const auto Status = UE::VertexPaint::ValidateSettings(Settings);
	if (Status != EResult::Success)
	{
		return PaintStatus(Status);
	}
	if (Type == StrokeOp && (!UE::VertexPaint::ValidateBrush(Request.Brush, Target->GetComponentTransform()) ||
	                         Request.UploadMode > EVertexPaintUploadMode::Immediate))
	{
		return PaintStatus(EResult::InvalidBrush);
	}

	const FName Name = Target->GetFName();
	if (!GetOwner()->HasAuthority())
	{
		if (!bAllowClientPaintRequests || Settings.bAdoptExistingOverride || !GetOwner()->HasLocalNetOwner())
		{
			return PaintStatus(EResult::AuthorityRequired);
		}
		if (Type == StrokeOp)
		{
			ServerRequestPaint(Name, Request);
		}
		else if (Type == FillOp)
		{
			ServerRequestFill(Name, Settings, Selection);
		}
		else
		{
			ServerRequestClear(Name, Selection);
		}
		return PaintStatus(EResult::NoChange);
	}
	auto* System = GetWorld()->GetSubsystem<URuntimeVertexPaintSubsystem>();
	if (!System)
	{
		return PaintStatus(EResult::InvalidComponent);
	}
	UE::VertexPaint::FMeshView View;
	const auto Resolution = UE::VertexPaint::Resolve(GetWorld(), Target, Selection, View);
	if (Resolution != EResult::Success)
	{
		return PaintStatus(Resolution);
	}
	// Freeze the server's resident set. Each journal item supersedes only its own level.
	TArray<int32> Pruned;
	if (Type == ClearOp || (Type == FillOp && Settings.WriteMask == 15 &&
	                        ((Settings.BlendMode == EVertexPaintBlendMode::Replace && Settings.Strength > 0) ||
	                         (Settings.BlendMode == EVertexPaintBlendMode::Lerp && Settings.Strength == 1))))
	{
		for (const auto& Level : View.Levels)
		{
			Pruned.Add(Level.Index);
		}
	}
	if (!FitsBudget(Name, nullptr, View.Levels.Num(), Pruned))
	{
		UE_LOG(LogRuntimeVertexPaint, Warning, TEXT("Paint journal full on %s. Edit rejected before mutation."),
		       *Name.ToString());
		return PaintStatus(EResult::ReplicationLimitExceeded);
	}
	FOp Op = MakePaintOp(*Target, Type, Request);
	const auto Report = Execute(*System, Target, Op, Selection, Request.UploadMode);
	if (Report.Result != EResult::Success)
	{
		return Report;
	}

	GetOwner()->FlushNetDormancy();
	if (!Pruned.IsEmpty() &&
	    OpList.Items.RemoveAll([&](const FOp& Old)
	                           { return Old.ComponentName == Name && Pruned.Contains(Old.LODIndex); }))
	{
		OpList.MarkArrayDirty();
	}
	const auto* Baseline =
	    SnapshotList.Items.FindByPredicate([&](const FBaseline& Item) { return Item.ComponentName == Name; });
	Op.SnapshotRevision = Baseline ? Baseline->SnapshotRevision : 0;
	for (const auto& Level : View.Levels)
	{
		Op.SequenceId = NextSequence++;
		Op.LODIndex = Level.Index;
		const int32 Added = OpList.Items.Add(Op);
		OpList.MarkItemDirty(OpList.Items[Added]);
	}
	GetOwner()->ForceNetUpdate();
	if (MaxOpsBeforeCompaction > 0)
	{
		int32 Count = 0;
		for (const auto& Item : OpList.Items)
		{
			Count += Item.ComponentName == Name;
		}
		if (Count > MaxOpsBeforeCompaction)
		{
			CompactReplicatedState(Target);
		}
	}
	return Report;
}

FVertexPaintReport URuntimeVertexPaintReplicationComponent::PaintReplicated(UStaticMeshComponent* TargetComponent,
                                                                            const FVertexPaintRequest& Request)
{
	return Dispatch(TargetComponent, StrokeOp, Request);
}

FVertexPaintReport URuntimeVertexPaintReplicationComponent::FillReplicated(UStaticMeshComponent* TargetComponent,
                                                                           const FVertexPaintSettings& Settings,
                                                                           const FVertexPaintLODSelection& LODSelection)
{
	FVertexPaintRequest Request;
	Request.Settings = Settings;
	Request.LODSelection = LODSelection;
	return Dispatch(TargetComponent, FillOp, Request);
}

FVertexPaintReport URuntimeVertexPaintReplicationComponent::ClearReplicated(
    UStaticMeshComponent* TargetComponent, const FVertexPaintLODSelection& LODSelection)
{
	FVertexPaintRequest Request;
	Request.LODSelection = LODSelection;
	return Dispatch(TargetComponent, ClearOp, Request);
}

void URuntimeVertexPaintReplicationComponent::ServerRequestPaint_Implementation(FName ComponentName,
                                                                                const FVertexPaintRequest& Request)
{
	if (!bAllowClientPaintRequests || ComponentName.IsNone() || Request.Settings.bAdoptExistingOverride)
	{
		return;
	}
	if (auto* Target = ResolveTarget(nullptr, ComponentName))
	{
		PaintReplicated(Target, Request);
	}
}

void URuntimeVertexPaintReplicationComponent::ServerRequestFill_Implementation(
    FName ComponentName, const FVertexPaintSettings& Settings, const FVertexPaintLODSelection& LODSelection)
{
	if (!bAllowClientPaintRequests || ComponentName.IsNone() || Settings.bAdoptExistingOverride)
	{
		return;
	}
	if (auto* Target = ResolveTarget(nullptr, ComponentName))
	{
		FillReplicated(Target, Settings, LODSelection);
	}
}

void URuntimeVertexPaintReplicationComponent::ServerRequestClear_Implementation(
    FName ComponentName, const FVertexPaintLODSelection& LODSelection)
{
	if (!bAllowClientPaintRequests || ComponentName.IsNone())
	{
		return;
	}
	if (auto* Target = ResolveTarget(nullptr, ComponentName))
	{
		ClearReplicated(Target, LODSelection);
	}
}

EResult URuntimeVertexPaintReplicationComponent::Publish(UStaticMeshComponent* Target,
                                                         const FVertexPaintSnapshot& Snapshot, bool bApply, bool bAdopt)
{
	const FName Name = Target->GetFName();
	if (!FitsBudget(Name, &Snapshot, 0, {}))
	{
		UE_LOG(LogRuntimeVertexPaint, Warning,
		       TEXT("Snapshot for %s (%d bytes) exceeds the replication budget. Keeping journal."), *Name.ToString(),
		       Snapshot.Data.Num());
		return EResult::ReplicationLimitExceeded;
	}
	if (bApply)
	{
		auto* System = GetWorld()->GetSubsystem<URuntimeVertexPaintSubsystem>();
		if (!System)
		{
			return EResult::InvalidComponent;
		}
		const auto Status = System->ApplySnapshot(Target, Snapshot, EVertexPaintUploadMode::Deferred, bAdopt);
		if (!Accepted(Status))
		{
			return Status;
		}
	}
	GetOwner()->FlushNetDormancy();
	auto* Item =
	    SnapshotList.Items.FindByPredicate([&](const FBaseline& Entry) { return Entry.ComponentName == Name; });
	if (!Item)
	{
		Item = &SnapshotList.Items.AddDefaulted_GetRef();
		Item->ComponentName = Name;
	}
	++Item->SnapshotRevision;
	Item->Payload.Snapshot = Snapshot;
	Item->bAdoptExistingOverride = bAdopt;
	SnapshotList.MarkItemDirty(*Item);
	if (OpList.Items.RemoveAll([&](const FOp& Op) { return Op.ComponentName == Name; }))
	{
		OpList.MarkArrayDirty();
	}
	GetOwner()->ForceNetUpdate();
	return EResult::Success;
}

EVertexPaintResult URuntimeVertexPaintReplicationComponent::ApplySnapshotReplicated(
    UStaticMeshComponent* TargetComponent, const FVertexPaintSnapshot& Snapshot, bool bAdoptExistingOverride)
{
	auto* Target = ResolveTarget(TargetComponent);
	if (!Target || !GetWorld())
	{
		return EResult::InvalidComponent;
	}
	if (!GetOwner()->HasAuthority())
	{
		return EResult::AuthorityRequired;
	}
	return Publish(Target, Snapshot, true, bAdoptExistingOverride);
}

EVertexPaintResult URuntimeVertexPaintReplicationComponent::CompactReplicatedState(
    UStaticMeshComponent* TargetComponent)
{
	auto* Target = ResolveTarget(TargetComponent);
	if (!Target || !GetWorld())
	{
		return EResult::InvalidComponent;
	}
	if (!GetOwner()->HasAuthority())
	{
		return EResult::AuthorityRequired;
	}
	auto* System = GetWorld()->GetSubsystem<URuntimeVertexPaintSubsystem>();
	if (!System)
	{
		return EResult::InvalidComponent;
	}
	FVertexPaintSnapshot Snapshot;
	const auto Status = System->CaptureSnapshot(Target, Snapshot);
	if (Status != EResult::Success)
	{
		return Status;
	}
	const FName Name = Target->GetFName();
	const bool bAdopt =
	    SnapshotList.Items.ContainsByPredicate([&](const FBaseline& Item)
	                                           { return Item.ComponentName == Name && Item.bAdoptExistingOverride; }) ||
	    OpList.Items.ContainsByPredicate([&](const FOp& Item)
	                                     { return Item.ComponentName == Name && (Item.Flags & AdoptFlag); });
	return Publish(Target, Snapshot, false, bAdopt);
}

void URuntimeVertexPaintReplicationComponent::QueueSync()
{
	if (GetOwner() && !GetOwner()->HasAuthority())
	{
		SetComponentTickEnabled(true);
	}
}

bool URuntimeVertexPaintReplicationComponent::Sync(FName Name)
{
	auto* Target = ResolveTarget(nullptr, Name);
	if (!Target || !GetWorld())
	{
		return true;
	}
	auto* System = GetWorld()->GetSubsystem<URuntimeVertexPaintSubsystem>();
	if (!System)
	{
		return true;
	}
	auto& Cursor = Applied.FindOrAdd(Name);
	if (Cursor.Target.Get() != Target)
	{
		Cursor = FCursor{};
		Cursor.Target = Target;
	}
	const auto* Baseline =
	    SnapshotList.Items.FindByPredicate([&](const FBaseline& Item) { return Item.ComponentName == Name; });
	if (Baseline && Baseline->SnapshotRevision > Cursor.Revision)
	{
		const auto Status = System->ApplySnapshot(Target, Baseline->Payload.Snapshot, EVertexPaintUploadMode::Deferred,
		                                          Baseline->bAdoptExistingOverride);
		if (!Accepted(Status))
		{
			return RetryPaint(Status, Name);
		}
		Cursor.Revision = Baseline->SnapshotRevision;
		Cursor.Sequence = 0;
	}
	bool bWaiting = false;
	TArray<const FOp*> Pending;
	for (const auto& Op : OpList.Items)
	{
		if (Op.ComponentName != Name)
		{
			continue;
		}
		if (Op.SnapshotRevision > Cursor.Revision)
		{
			bWaiting = true;
		}
		if (Op.SnapshotRevision == Cursor.Revision && Op.SequenceId > Cursor.Sequence)
		{
			Pending.Add(&Op);
		}
	}
	Pending.Sort([](const FOp& A, const FOp& B) { return A.SequenceId < B.SequenceId; });
	for (const FOp* Op : Pending)
	{
		FVertexPaintLODSelection Selection;
		Selection.LODIndex = Op->LODIndex;
		const auto Report = Execute(*System, Target, *Op, Selection, EVertexPaintUploadMode::Deferred);
		if (!Accepted(Report.Result) && Report.Result != EResult::NoVerticesFound)
		{
			return RetryPaint(Report.Result, Name);
		}
		Cursor.Sequence = Op->SequenceId;
	}
	return bWaiting;
}

void URuntimeVertexPaintReplicationComponent::TickComponent(float DeltaTime, ELevelTick TickType,
                                                            FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	TArray<FName> Names;
	for (const auto& Item : SnapshotList.Items)
	{
		Names.AddUnique(Item.ComponentName);
	}
	for (const auto& Op : OpList.Items)
	{
		Names.AddUnique(Op.ComponentName);
	}
	bool bWaiting = false;
	for (FName Name : Names)
	{
		bWaiting |= Sync(Name);
	}
	SetComponentTickEnabled(bWaiting);
}
