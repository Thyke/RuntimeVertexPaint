// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#pragma once

#include "Engine/EngineTypes.h"
#include "RuntimeVertexPaintTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "Templates/PimplPtr.h"
#include "RuntimeVertexPaintSubsystem.generated.h"

class UStaticMesh;
class UStaticMeshComponent;

/** Game-thread vertex colors for one world. CPU edits are synchronous even on headless servers. */
UCLASS()
class RUNTIMEVERTEXPAINT_API URuntimeVertexPaintSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** Applies one world-space stroke after validating every selected level. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	FVertexPaintReport Paint(UStaticMeshComponent* Component, const FVertexPaintRequest& Request);

	/** Applies the requested blend to all vertices at full brush weight. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	FVertexPaintReport FillVertexColors(UStaticMeshComponent* Component, const FVertexPaintSettings& Settings,
	                                    const FVertexPaintLODSelection& LODSelection,
	                                    EVertexPaintUploadMode UploadMode);

	/** Discards CPU edits and asynchronously retires owned overrides on the selected levels. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	FVertexPaintReport ClearVertexColors(UStaticMeshComponent* Component, const FVertexPaintLODSelection& LODSelection);

	/** Attempts GPU submission without waiting. Busy levels remain queued for a later tick. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	EVertexPaintResult FlushPendingPaint(UStaticMeshComponent* Component);

	/** Attempts submission for every painted component in this world. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	void FlushAllPendingPaint();

	/** Reads authoritative RGBA bytes, falling back to the component, mesh or opaque white. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	EVertexPaintResult GetVertexColorByIndex(UStaticMeshComponent* Component, int32 VertexIndex, int32 LODIndex,
	                                         FColor& OutColor);

	/** Tests a default edit without adopting overrides, changing component state or allocating buffers. */
	UFUNCTION(BlueprintPure, Category = "Runtime Vertex Paint")
	FVertexPaintDiagnostics GetPaintability(UStaticMeshComponent* Component, int32 LODIndex);

	/** Samples current CPU colors in world space, including deferred edits. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	FVertexPaintSample SampleVertexColor(UStaticMeshComponent* Component, FVector WorldLocation, float SearchRadius,
	                                     int32 LODIndex = 0,
	                                     EVertexPaintSampleMode SampleMode = EVertexPaintSampleMode::NearestVertex,
	                                     EVertexPaintEncoding Encoding = EVertexPaintEncoding::Linear);

	/** Counts vertices at or above the threshold in one channel. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	FVertexPaintCoverage GetChannelCoverage(UStaticMeshComponent* Component, int32 LODIndex,
	                                        EVertexPaintChannels Channel, float Threshold = 0.5f,
	                                        EVertexPaintEncoding Encoding = EVertexPaintEncoding::Linear);

	/** Copies authoritative colors without creating an override. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	EVertexPaintResult GetAllVertexColors(UStaticMeshComponent* Component, int32 LODIndex, TArray<FColor>& OutColors);

	/** Captures all LODs. Every level must be resident and CPU-readable. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	EVertexPaintResult CaptureSnapshot(UStaticMeshComponent* Component, FVertexPaintSnapshot& OutSnapshot);

	/** Validates the complete mesh image before applying any changes. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	EVertexPaintResult ApplySnapshot(UStaticMeshComponent* Component, const FVertexPaintSnapshot& Snapshot,
	                                 EVertexPaintUploadMode UploadMode = EVertexPaintUploadMode::Deferred,
	                                 bool bAdoptExistingOverride = false);

	/** Groups subsequent edits on this component into one undo step. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	bool BeginPaintTransaction(UStaticMeshComponent* Component);

	/** Commits the current group of edits. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	bool EndPaintTransaction(UStaticMeshComponent* Component);

	/** Restores the previous edit on this component. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	FVertexPaintReport UndoPaint(UStaticMeshComponent* Component,
	                             EVertexPaintUploadMode UploadMode = EVertexPaintUploadMode::Deferred);

	/** Reapplies the last undone edit. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	FVertexPaintReport RedoPaint(UStaticMeshComponent* Component,
	                             EVertexPaintUploadMode UploadMode = EVertexPaintUploadMode::Deferred);

	/** Checks for an available undo step. */
	UFUNCTION(BlueprintPure, Category = "Runtime Vertex Paint")
	bool CanUndoPaint(UStaticMeshComponent* Component) const;

	/** Checks for an available redo step. */
	UFUNCTION(BlueprintPure, Category = "Runtime Vertex Paint")
	bool CanRedoPaint(UStaticMeshComponent* Component) const;

	/** Discards open transactions and saved steps for this component. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	void ClearUndoHistory(UStaticMeshComponent* Component);

	/** Disabling history discards all steps and open transactions. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	void SetUndoHistoryEnabled(bool bEnabled);

	/** Checks whether edits are recorded. */
	UFUNCTION(BlueprintPure, Category = "Runtime Vertex Paint")
	bool IsUndoHistoryEnabled() const;

	/** Limits saved steps across the world. Defaults to 16 MiB. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	void SetUndoMemoryBudgetBytes(int64 Bytes);

	/** Call after in-place modifications to a runtime mesh's vertex streams. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	void InvalidateMeshCache(UStaticMesh* Mesh);

	/** Drops spatial acceleration data while preserving CPU colors. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	void ClearSpatialCache();

protected:
	virtual bool DoesSupportWorldType(EWorldType::Type WorldType) const override;

private:
	friend class URuntimeVertexPaintReplicationComponent;
	FVertexPaintReport PaintRelative(UStaticMeshComponent* Component, const FVertexPaintRequest& Request,
	                                 FVector Scale);
	struct FImpl;
	TPimplPtr<FImpl> Impl;
};
