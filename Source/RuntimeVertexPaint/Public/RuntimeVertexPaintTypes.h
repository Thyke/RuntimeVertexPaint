// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#pragma once

#include "CoreTypes.h"
#include "Containers/Array.h"
#include "Math/Color.h"
#include "Math/Rotator.h"
#include "Math/Vector.h"
#include "Misc/EnumClassFlags.h"
#include "UObject/ObjectMacros.h"
#include "UObject/SoftObjectPath.h"
#include "RuntimeVertexPaintTypes.generated.h"

/** Outcome of a synchronous CPU operation or submission request. */
UENUM(BlueprintType)
enum class EVertexPaintResult : uint8
{
	/** Operation accepted. */
	Success,
	/** No bytes changed or no work was pending. */
	NoChange,
	/** Component is missing or belongs to another world. */
	InvalidComponent,
	/** Static mesh is missing. */
	InvalidMesh,
	/** Instanced or deformed components require different geometry. */
	UnsupportedComponent,
	/** The asset contains Nanite geometry. */
	NaniteUnsupported,
	/** Component disallows vertex painting. */
	MeshPaintingDisabled,
	/** Required vertex streams are unavailable on the CPU. */
	CPUAccessRequired,
	/** Mesh is compiling, streaming or missing render data. */
	MeshNotReady,
	/** LOD selection is outside this mesh. */
	InvalidLOD,
	/** Selected geometry is currently unavailable. */
	LODNotResident,
	/** Brush geometry, transform or settings are invalid. */
	InvalidBrush,
	/** Select at least one RGBA channel and no other bits. */
	InvalidChannelMask,
	/** No eligible vertices were found. */
	NoVerticesFound,
	/** Another owner controls the override. */
	OverrideConflict,
	/** Saved colors no longer match this geometry. */
	GeometryChanged,
	/** Snapshot format or target differs. */
	SnapshotIncompatible,
	/** Payload failed validation. */
	InvalidSnapshot,
	/** Operation requires an available rendering device. */
	RenderingUnavailable,
	/** Authority is required or client requests are disabled. */
	AuthorityRequired,
	/** The operation would exceed the replicated state budget. */
	ReplicationLimitExceeded
};

/** Brush dimensions are in world centimeters. */
UENUM(BlueprintType)
enum class EVertexPaintBrushShape : uint8
{
	/** Radial volume. */
	Sphere,
	/** Oriented box. */
	Box,
	/** Flat caps along brush Z. */
	Cylinder,
	/** Rounded ends along brush Z. */
	Capsule,
	/** Nearest eligible vertex within the radius. */
	Point
};

/** Channel operations in linear color space. */
UENUM(BlueprintType)
enum class EVertexPaintBlendMode : uint8
{
	/** Interpolate toward the target. */
	Lerp,
	/** Write the target at any positive weight. */
	Replace,
	/** Add weighted color. */
	Add,
	/** Subtract weighted color. */
	Subtract,
	/** Interpolate toward the channel product. */
	Multiply,
	/** Interpolate toward the lesser value. */
	Min,
	/** Interpolate toward the greater value. */
	Max
};

/** Weight from the inner boundary to the outer edge. */
UENUM(BlueprintType)
enum class EVertexPaintFalloff : uint8
{
	/** Full weight throughout. */
	Hard,
	/** Constant slope. */
	Linear,
	/** Zero slope at both ends. */
	SmoothStep,
	/** Power of the remaining linear weight. */
	Exponential
};

/** Independent channel bits. */
UENUM(BlueprintType, meta = (Bitflags, UseEnumValuesAsMaskValuesInEditor = "true"))
enum class EVertexPaintChannels : uint8
{
	/** Empty mask. */
	None = 0 UMETA(Hidden),
	/** Red. */
	R = 1,
	/** Green. */
	G = 2,
	/** Blue. */
	B = 4,
	/** Alpha. */
	A = 8
};
ENUM_CLASS_FLAGS(EVertexPaintChannels)

/** RGB byte interpretation. Alpha is always linear. */
UENUM(BlueprintType)
enum class EVertexPaintEncoding : uint8
{
	/** Direct normalized values. */
	Linear,
	/** Apply the sRGB transfer curve. */
	SRGB
};

/** Policy for streamed geometry. */
UENUM(BlueprintType)
enum class EVertexPaintLODMode : uint8
{
	/** One explicit index. */
	SingleLOD,
	/** Skip unavailable levels. */
	AllResidentLODs,
	/** Reject the entire edit if any level is unavailable. */
	AllLODsRequired
};

/** When to attempt asynchronous GPU submission. */
UENUM(BlueprintType)
enum class EVertexPaintUploadMode : uint8
{
	/** Coalesce edits until world tick end. */
	Deferred,
	/** Try now and retry after outstanding work completes. */
	Immediate
};

/** How to combine nearby vertex values. */
UENUM(BlueprintType)
enum class EVertexPaintSampleMode : uint8
{
	/** Closest point, breaking ties by lowest index. */
	NearestVertex,
	/** Equal weight per vertex. */
	UniformAverage,
	/** Favor nearby vertices. */
	DistanceWeightedAverage
};

/** World-space brush and optional surface orientation constraint. */
USTRUCT(BlueprintType)
struct RUNTIMEVERTEXPAINT_API FVertexPaintBrush
{
	GENERATED_BODY()

	/** Volume to evaluate. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vertex Paint|Brush")
	EVertexPaintBrushShape Shape = EVertexPaintBrushShape::Sphere;

	/** World center in centimeters. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vertex Paint|Brush")
	FVector Center = FVector::ZeroVector;

	/** Orientation of local axes in degrees. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vertex Paint|Brush", meta = (EditCondition = "Shape != EVertexPaintBrushShape::Sphere && Shape != EVertexPaintBrushShape::Point"))
	FRotator Rotation = FRotator::ZeroRotator;

	/** Positive radius or point search distance in centimeters. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vertex Paint|Brush", meta = (ClampMin = "0.001", EditCondition = "Shape != EVertexPaintBrushShape::Box"))
	float Radius = 100.0f;

	/** Center to end in centimeters, including capsule caps. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vertex Paint|Brush", meta = (ClampMin = "0.001", EditCondition = "Shape == EVertexPaintBrushShape::Cylinder || Shape == EVertexPaintBrushShape::Capsule"))
	float HalfHeight = 100.0f;

	/** Positive box half sizes in centimeters. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vertex Paint|Brush", meta = (EditCondition = "Shape == EVertexPaintBrushShape::Box"))
	FVector HalfExtents = FVector(100.0);

	/** Weight profile inside the volume. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vertex Paint|Brush")
	EVertexPaintFalloff Falloff = EVertexPaintFalloff::Linear;

	/** Fraction of the brush at full weight. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vertex Paint|Brush", meta = (ClampMin = "0", ClampMax = "1", EditCondition = "Falloff != EVertexPaintFalloff::Hard"))
	float InnerRadiusRatio = 0.0f;

	/** Positive power applied to linear weight. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vertex Paint|Brush", meta = (ClampMin = "0.001", EditCondition = "Falloff == EVertexPaintFalloff::Exponential"))
	float Exponent = 2.0f;

	/** Restrict edits by surface orientation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vertex Paint|Brush")
	bool bUseNormalFilter = false;

	/** Nonzero world-space reference direction. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vertex Paint|Brush", meta = (EditCondition = "bUseNormalFilter"))
	FVector ReferenceNormalWorld = FVector::UpVector;

	/** Largest accepted angle in degrees. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vertex Paint|Brush", meta = (ClampMin = "0", ClampMax = "180", EditCondition = "bUseNormalFilter"))
	float MaxNormalAngleDegrees = 90.0f;
};

/** Color operation applied to each eligible vertex. */
USTRUCT(BlueprintType)
struct RUNTIMEVERTEXPAINT_API FVertexPaintSettings
{
	GENERATED_BODY()

	/** Linear target color. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vertex Paint|Settings")
	FLinearColor Color = FLinearColor::White;

	/** Multiplier for the brush weight. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vertex Paint|Settings", meta = (ClampMin = "0", ClampMax = "1"))
	float Strength = 1.0f;

	/** Channel operation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vertex Paint|Settings")
	EVertexPaintBlendMode BlendMode = EVertexPaintBlendMode::Lerp;

	/** Writable RGBA bits. Other bytes remain unchanged. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vertex Paint|Settings", meta = (Bitmask, BitmaskEnum = "/Script/RuntimeVertexPaint.EVertexPaintChannels"))
	int32 WriteMask = 15;

	/** Encoding of stored RGB bytes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vertex Paint|Settings")
	EVertexPaintEncoding Encoding = EVertexPaintEncoding::Linear;

	/** Allow taking ownership of a readable existing component override. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vertex Paint|Settings")
	bool bAdoptExistingOverride = false;
};

/** Levels of detail affected by one operation. */
USTRUCT(BlueprintType)
struct RUNTIMEVERTEXPAINT_API FVertexPaintLODSelection
{
	GENERATED_BODY()

	/** Residency policy. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vertex Paint|LODSelection")
	EVertexPaintLODMode Mode = EVertexPaintLODMode::SingleLOD;

	/** Zero-based mesh LOD. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vertex Paint|LODSelection", meta = (ClampMin = "0", EditCondition = "Mode == EVertexPaintLODMode::SingleLOD"))
	int32 LODIndex = 0;
};

/** Complete parameters for one stroke. */
USTRUCT(BlueprintType)
struct RUNTIMEVERTEXPAINT_API FVertexPaintRequest
{
	GENERATED_BODY()

	/** Spatial influence. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vertex Paint|Request")
	FVertexPaintBrush Brush;

	/** Color and channel settings. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vertex Paint|Request")
	FVertexPaintSettings Settings;

	/** Levels to process. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vertex Paint|Request")
	FVertexPaintLODSelection LODSelection;

	/** GPU submission policy. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vertex Paint|Request")
	EVertexPaintUploadMode UploadMode = EVertexPaintUploadMode::Deferred;
};

/** Aggregate CPU edit statistics across selected levels. */
USTRUCT(BlueprintType)
struct RUNTIMEVERTEXPAINT_API FVertexPaintReport
{
	GENERATED_BODY()

	/** Outcome of this operation. */
	UPROPERTY(BlueprintReadOnly, Category = "Vertex Paint")
	EVertexPaintResult Result = EVertexPaintResult::NoChange;

	/** Vertices tested after broad phase. */
	UPROPERTY(BlueprintReadOnly, Category = "Vertex Paint")
	int32 CandidateVertices = 0;

	/** Vertices with changed bytes, or removed colors on clear. */
	UPROPERTY(BlueprintReadOnly, Category = "Vertex Paint")
	int32 ChangedVertices = 0;

	/** Number of levels modified. */
	UPROPERTY(BlueprintReadOnly, Category = "Vertex Paint")
	int32 AffectedLODs = 0;

	/** Accepted CPU revision. Zero means no edit. GPU completion is asynchronous. */
	UPROPERTY(BlueprintReadOnly, Category = "Vertex Paint")
	int64 SubmittedRevision = 0;
};

/** Color and location returned by a spatial query. */
USTRUCT(BlueprintType)
struct RUNTIMEVERTEXPAINT_API FVertexPaintSample
{
	GENERATED_BODY()

	/** Outcome of this operation. */
	UPROPERTY(BlueprintReadOnly, Category = "Vertex Paint")
	EVertexPaintResult Result = EVertexPaintResult::NoChange;

	/** Decoded color. */
	UPROPERTY(BlueprintReadOnly, Category = "Vertex Paint")
	FLinearColor Color = FLinearColor::Black;

	/** Encoded color. */
	UPROPERTY(BlueprintReadOnly, Category = "Vertex Paint")
	FColor RawColor = FColor::Black;

	/** Representative vertex index if available. */
	UPROPERTY(BlueprintReadOnly, Category = "Vertex Paint")
	int32 VertexIndex = INDEX_NONE;

	/** Sample location in world centimeters. */
	UPROPERTY(BlueprintReadOnly, Category = "Vertex Paint")
	FVector WorldPosition = FVector::ZeroVector;

	/** Distance from the query center in centimeters. */
	UPROPERTY(BlueprintReadOnly, Category = "Vertex Paint")
	float Distance = 0.0f;

	/** Number of contributing vertices. */
	UPROPERTY(BlueprintReadOnly, Category = "Vertex Paint")
	int32 SampleCount = 0;
};

/** Threshold statistics for one channel. */
USTRUCT(BlueprintType)
struct RUNTIMEVERTEXPAINT_API FVertexPaintCoverage
{
	GENERATED_BODY()

	/** Outcome of this operation. */
	UPROPERTY(BlueprintReadOnly, Category = "Vertex Paint")
	EVertexPaintResult Result = EVertexPaintResult::NoChange;

	/** Vertices satisfying the threshold. */
	UPROPERTY(BlueprintReadOnly, Category = "Vertex Paint")
	int32 MatchingVertices = 0;

	/** Vertices tested. */
	UPROPERTY(BlueprintReadOnly, Category = "Vertex Paint")
	int32 TotalVertices = 0;

	/** Normalized proportion matching. */
	UPROPERTY(BlueprintReadOnly, Category = "Vertex Paint")
	float Fraction = 0.0f;

	/** Mean normalized channel value. */
	UPROPERTY(BlueprintReadOnly, Category = "Vertex Paint")
	float AverageValue = 0.0f;
};

/** Serializable paint payload for a particular mesh. */
USTRUCT(BlueprintType)
struct RUNTIMEVERTEXPAINT_API FVertexPaintSnapshot
{
	GENERATED_BODY()

	/** Binary format version. */
	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Vertex Paint")
	int32 FormatVersion = 1;

	/** Source mesh asset path. */
	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Vertex Paint")
	FSoftObjectPath MeshPath;

	/** Encoded per-LOD data. */
	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Vertex Paint")
	TArray<uint8> Data;
};

/** Non-mutating assessment of the requested level. */
USTRUCT(BlueprintType)
struct RUNTIMEVERTEXPAINT_API FVertexPaintDiagnostics
{
	GENERATED_BODY()

	/** A default edit can acquire this level. */
	UPROPERTY(BlueprintReadOnly, Category = "Vertex Paint")
	bool bCanPaint = false;

	/** Outcome of this operation. */
	UPROPERTY(BlueprintReadOnly, Category = "Vertex Paint")
	EVertexPaintResult Result = EVertexPaintResult::NoChange;

	/** Vertex count at this level. */
	UPROPERTY(BlueprintReadOnly, Category = "Vertex Paint")
	int32 VertexCount = 0;

	/** Available levels on this mesh. */
	UPROPERTY(BlueprintReadOnly, Category = "Vertex Paint")
	int32 ResidentLODCount = 0;

	/** All necessary CPU streams are readable. */
	UPROPERTY(BlueprintReadOnly, Category = "Vertex Paint")
	bool bHasCPUAccess = false;

	/** Component has an override buffer. */
	UPROPERTY(BlueprintReadOnly, Category = "Vertex Paint")
	bool bHasOverride = false;

	/** Override identity matches this subsystem. */
	UPROPERTY(BlueprintReadOnly, Category = "Vertex Paint")
	bool bIsPluginOwnedOverride = false;
};
