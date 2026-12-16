// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "RuntimeVertexPaintTypes.h"
#include "RuntimeVertexPaintLibrary.generated.h"

class UStaticMesh;
class UStaticMeshComponent;

/** World-aware Blueprint access to runtime mesh painting. */
UCLASS()
class RUNTIMEVERTEXPAINT_API URuntimeVertexPaintLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "Runtime Vertex Paint|Brush")
	static FVertexPaintBrush MakeSphereBrush(FVector Center, float Radius);

	UFUNCTION(BlueprintPure, Category = "Runtime Vertex Paint|Brush")
	static FVertexPaintBrush MakeBoxBrush(FVector Center, FVector HalfExtents, FRotator Rotation);

	UFUNCTION(BlueprintPure, Category = "Runtime Vertex Paint|Brush")
	static FVertexPaintBrush MakeCylinderBrush(FVector Center, float Radius, float HalfHeight, FRotator Rotation);

	UFUNCTION(BlueprintPure, Category = "Runtime Vertex Paint|Brush")
	static FVertexPaintBrush MakeCapsuleBrush(FVector Center, float Radius, float HalfHeight, FRotator Rotation);

	UFUNCTION(BlueprintPure, Category = "Runtime Vertex Paint|Brush")
	static FVertexPaintBrush MakePointBrush(FVector Center, float SearchRadius);

	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	static FVertexPaintReport PaintVertexColors(UStaticMeshComponent* Component, const FVertexPaintRequest& Request);

	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	static FVertexPaintReport FillVertexColors(UStaticMeshComponent* Component, const FVertexPaintSettings& Settings,
	                                           const FVertexPaintLODSelection& LODSelection,
	                                           EVertexPaintUploadMode UploadMode = EVertexPaintUploadMode::Deferred);

	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	static FVertexPaintReport ClearVertexColors(UStaticMeshComponent* Component,
	                                            const FVertexPaintLODSelection& LODSelection);

	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	static EVertexPaintResult FlushPendingPaint(UStaticMeshComponent* Component);

	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	static EVertexPaintResult GetVertexColorByIndex(UStaticMeshComponent* Component, int32 VertexIndex, int32 LODIndex,
	                                                FColor& OutColor);

	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	static FVertexPaintDiagnostics GetPaintability(UStaticMeshComponent* Component, int32 LODIndex = 0);

	/** Samples current CPU colors in world space, including deferred edits. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	static FVertexPaintSample SampleVertexColor(
	    UStaticMeshComponent* Component, FVector WorldLocation, float SearchRadius, int32 LODIndex = 0,
	    EVertexPaintSampleMode SampleMode = EVertexPaintSampleMode::NearestVertex,
	    EVertexPaintEncoding Encoding = EVertexPaintEncoding::Linear);

	/** Counts vertices at or above the threshold in one channel. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	static FVertexPaintCoverage GetChannelCoverage(UStaticMeshComponent* Component, int32 LODIndex,
	                                               EVertexPaintChannels Channel, float Threshold = 0.5f,
	                                               EVertexPaintEncoding Encoding = EVertexPaintEncoding::Linear);

	/** Copies authoritative colors without creating an override. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	static EVertexPaintResult GetAllVertexColors(UStaticMeshComponent* Component, int32 LODIndex,
	                                             TArray<FColor>& OutColors);

	/** Captures all LODs. Every level must be resident and CPU-readable. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	static EVertexPaintResult CaptureVertexPaintSnapshot(UStaticMeshComponent* Component,
	                                                     FVertexPaintSnapshot& OutSnapshot);

	/** Validates the complete mesh image before applying any changes. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	static EVertexPaintResult ApplyVertexPaintSnapshot(
	    UStaticMeshComponent* Component, const FVertexPaintSnapshot& Snapshot,
	    EVertexPaintUploadMode UploadMode = EVertexPaintUploadMode::Deferred, bool bAdoptExistingOverride = false);

	/** Groups subsequent edits on this component into one undo step. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	static bool BeginPaintTransaction(UStaticMeshComponent* Component);

	/** Commits the current group of edits. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	static bool EndPaintTransaction(UStaticMeshComponent* Component);

	/** Restores the previous edit on this component. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	static FVertexPaintReport UndoPaint(UStaticMeshComponent* Component,
	                                    EVertexPaintUploadMode UploadMode = EVertexPaintUploadMode::Deferred);

	/** Reapplies the last undone edit. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	static FVertexPaintReport RedoPaint(UStaticMeshComponent* Component,
	                                    EVertexPaintUploadMode UploadMode = EVertexPaintUploadMode::Deferred);

	/** Checks for an available undo step. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	static bool CanUndoPaint(UStaticMeshComponent* Component);

	/** Checks for an available redo step. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	static bool CanRedoPaint(UStaticMeshComponent* Component);

	/** Discards open transactions and saved steps for this component. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint")
	static void ClearUndoHistory(UStaticMeshComponent* Component);

	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint", meta = (WorldContext = "WorldContextObject"))
	static void InvalidateMeshCache(UObject* WorldContextObject, UStaticMesh* Mesh);

	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint", meta = (WorldContext = "WorldContextObject"))
	static void ClearSpatialCache(UObject* WorldContextObject);

	/** Requires a Runtime Vertex Paint Replication Component on the owner. Missing components return InvalidComponent.
	 * No local fallback. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint|Network")
	static FVertexPaintReport PaintVertexColorsReplicated(UStaticMeshComponent* Component,
	                                                      const FVertexPaintRequest& Request);

	/** Requires a Runtime Vertex Paint Replication Component on the owner. Missing components return InvalidComponent.
	 * No local fallback. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint|Network")
	static FVertexPaintReport FillVertexColorsReplicated(UStaticMeshComponent* Component,
	                                                     const FVertexPaintSettings& Settings,
	                                                     const FVertexPaintLODSelection& LODSelection);

	/** Requires a Runtime Vertex Paint Replication Component on the owner. Missing components return InvalidComponent.
	 * No local fallback. */
	UFUNCTION(BlueprintCallable, Category = "Runtime Vertex Paint|Network")
	static FVertexPaintReport ClearVertexColorsReplicated(UStaticMeshComponent* Component,
	                                                      const FVertexPaintLODSelection& LODSelection);
};
