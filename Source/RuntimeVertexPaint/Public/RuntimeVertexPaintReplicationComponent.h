// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#pragma once

#include "Components/ActorComponent.h"
#include "Containers/Map.h"
#include "Engine/NetSerialization.h"
#include "Net/Serialization/FastArraySerializer.h"
#include "RuntimeVertexPaintTypes.h"
#include "UObject/WeakObjectPtr.h"
#include "RuntimeVertexPaintReplicationComponent.generated.h"

class UStaticMeshComponent;
class URuntimeVertexPaintReplicationComponent;
class URuntimeVertexPaintSubsystem;

USTRUCT()
struct RUNTIMEVERTEXPAINT_API FVertexPaintReplicatedOpItem : public FFastArraySerializerItem
{
	GENERATED_BODY()

	UPROPERTY()
	uint32 SequenceId = 0;
	UPROPERTY()
	uint32 SnapshotRevision = 0;
	UPROPERTY()
	FName ComponentName;
	UPROPERTY()
	uint8 OpType = 0;
	UPROPERTY()
	uint8 ShapeFalloff = 0;
	UPROPERTY()
	uint8 BlendMask = 0;
	UPROPERTY()
	uint8 Flags = 0;
	UPROPERTY()
	int32 LODIndex = 0;
	UPROPERTY()
	FVector_NetQuantize10 Center = FVector::ZeroVector;
	UPROPERTY()
	FRotator Rotation = FRotator::ZeroRotator;
	UPROPERTY()
	float Radius = 0;
	UPROPERTY()
	float HalfHeight = 0;
	UPROPERTY()
	FVector_NetQuantize10 HalfExtents = FVector::ZeroVector;
	UPROPERTY()
	FVector3f MeshScale = FVector3f::OneVector;
	UPROPERTY()
	FLinearColor Color = FLinearColor::White;
	UPROPERTY()
	float Strength = 1;
	UPROPERTY()
	float InnerRadiusRatio = 0;
	UPROPERTY()
	float Exponent = 2;
	UPROPERTY()
	FVector_NetQuantizeNormal ReferenceNormalWorld = FVector::UpVector;
	UPROPERTY()
	float MaxNormalAngleDegrees = 90;
};

// Serialize the snapshot as one bounded byte stream, avoiding replicated array element handles.
USTRUCT()
struct RUNTIMEVERTEXPAINT_API FVertexPaintReplicatedPayload
{
	GENERATED_BODY()

	UPROPERTY()
	FVertexPaintSnapshot Snapshot;

	bool NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess);
};

template <>
struct TStructOpsTypeTraits<FVertexPaintReplicatedPayload> : TStructOpsTypeTraitsBase2<FVertexPaintReplicatedPayload>
{
	enum
	{
		WithNetSerializer = true
	};
};

USTRUCT()
struct RUNTIMEVERTEXPAINT_API FVertexPaintReplicatedSnapshotItem : public FFastArraySerializerItem
{
	GENERATED_BODY()

	UPROPERTY()
	FName ComponentName;
	UPROPERTY()
	uint32 SnapshotRevision = 0;
	UPROPERTY()
	bool bAdoptExistingOverride = false;
	UPROPERTY()
	FVertexPaintReplicatedPayload Payload;
};

USTRUCT()
struct RUNTIMEVERTEXPAINT_API FVertexPaintReplicatedOpList : public FFastArraySerializer
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FVertexPaintReplicatedOpItem> Items;

	TWeakObjectPtr<URuntimeVertexPaintReplicationComponent> Owner;

	bool NetDeltaSerialize(FNetDeltaSerializeInfo& Params)
	{
		return FastArrayDeltaSerialize<FVertexPaintReplicatedOpItem, FVertexPaintReplicatedOpList>(Items, Params,
		                                                                                           *this);
	}

	void PostReplicatedReceive(const FFastArraySerializer::FPostReplicatedReceiveParameters& Params);
};

template <>
struct TStructOpsTypeTraits<FVertexPaintReplicatedOpList> : TStructOpsTypeTraitsBase2<FVertexPaintReplicatedOpList>
{
	enum
	{
		WithNetDeltaSerializer = true
	};
};

USTRUCT()
struct RUNTIMEVERTEXPAINT_API FVertexPaintReplicatedSnapshotList : public FFastArraySerializer
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FVertexPaintReplicatedSnapshotItem> Items;

	TWeakObjectPtr<URuntimeVertexPaintReplicationComponent> Owner;

	bool NetDeltaSerialize(FNetDeltaSerializeInfo& Params)
	{
		return FastArrayDeltaSerialize<FVertexPaintReplicatedSnapshotItem, FVertexPaintReplicatedSnapshotList>(
		    Items, Params, *this);
	}

	void PostReplicatedReceive(const FFastArraySerializer::FPostReplicatedReceiveParameters& Params);
};

template <>
struct TStructOpsTypeTraits<FVertexPaintReplicatedSnapshotList>
    : TStructOpsTypeTraitsBase2<FVertexPaintReplicatedSnapshotList>
{
	enum
	{
		WithNetDeltaSerializer = true
	};
};

/** Attach to a replicated actor. Use the same stable mesh component names and assets on all peers.
 * A null target selects the first valid static mesh component. Owning clients can request edits when enabled.
 * Client requests return NoChange until authoritative state arrives, with no local prediction.
 */
UCLASS(ClassGroup = (Rendering), meta = (BlueprintSpawnableComponent))
class RUNTIMEVERTEXPAINT_API URuntimeVertexPaintReplicationComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	URuntimeVertexPaintReplicationComponent();
	virtual void OnRegister() override;
	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
	                           FActorComponentTickFunction* ThisTickFunction) override;

	/** Zero disables automatic compaction. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runtime Vertex Paint|Network", meta = (ClampMin = "0"))
	int32 MaxOpsBeforeCompaction = 64;

	/** Also limited by the engine bunch budget shared with other targets. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runtime Vertex Paint|Network", meta = (ClampMin = "0"))
	int32 MaxReplicatedSnapshotBytes = 262144;

	/** Only enable on actors whose owning client is trusted to edit their meshes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "Runtime Vertex Paint|Network")
	bool bAllowClientPaintRequests = false;

	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint|Network")
	FVertexPaintReport PaintReplicated(UStaticMeshComponent* TargetComponent, const FVertexPaintRequest& Request);

	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint|Network")
	FVertexPaintReport FillReplicated(UStaticMeshComponent* TargetComponent, const FVertexPaintSettings& Settings,
	                                  const FVertexPaintLODSelection& LODSelection);

	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint|Network")
	FVertexPaintReport ClearReplicated(UStaticMeshComponent* TargetComponent,
	                                   const FVertexPaintLODSelection& LODSelection);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Runtime Vertex Paint|Network")
	EVertexPaintResult ApplySnapshotReplicated(UStaticMeshComponent* TargetComponent,
	                                           const FVertexPaintSnapshot& Snapshot,
	                                           bool bAdoptExistingOverride = false);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Runtime Vertex Paint|Network")
	EVertexPaintResult CompactReplicatedState(UStaticMeshComponent* TargetComponent);

	UFUNCTION(Server, Reliable)
	void ServerRequestPaint(FName ComponentName, const FVertexPaintRequest& Request);
	UFUNCTION(Server, Reliable)
	void ServerRequestFill(FName ComponentName, const FVertexPaintSettings& Settings,
	                       const FVertexPaintLODSelection& LODSelection);
	UFUNCTION(Server, Reliable)
	void ServerRequestClear(FName ComponentName, const FVertexPaintLODSelection& LODSelection);

private:
	friend struct FVertexPaintReplicatedOpList;
	friend struct FVertexPaintReplicatedSnapshotList;

	UPROPERTY(Replicated)
	FVertexPaintReplicatedOpList OpList;
	UPROPERTY(Replicated)
	FVertexPaintReplicatedSnapshotList SnapshotList;

	struct FCursor
	{
		uint32 Revision = 0;
		uint32 Sequence = 0;
		TWeakObjectPtr<UStaticMeshComponent> Target;
	};
	TMap<FName, FCursor> Applied;
	uint32 NextSequence = 1;

	UStaticMeshComponent* ResolveTarget(UStaticMeshComponent* Target, FName Name = NAME_None) const;
	FVertexPaintReport Dispatch(UStaticMeshComponent* Target, uint8 Type, const FVertexPaintRequest& Request);
	FVertexPaintReport Execute(URuntimeVertexPaintSubsystem& System, UStaticMeshComponent* Target,
	                           const FVertexPaintReplicatedOpItem& Op, const FVertexPaintLODSelection& Selection,
	                           EVertexPaintUploadMode Mode);
	bool FitsBudget(FName Name, const FVertexPaintSnapshot* Replacement, int32 NewOps,
	                const TArray<int32>& Pruned) const;
	EVertexPaintResult Publish(UStaticMeshComponent* Target, const FVertexPaintSnapshot& Snapshot, bool bApply,
	                           bool bAdopt);
	void QueueSync();
	bool Sync(FName Name);
};
