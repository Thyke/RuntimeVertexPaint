// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#include "RuntimeVertexPaintLibrary.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "RuntimeVertexPaintReplicationComponent.h"
#include "RuntimeVertexPaintSubsystem.h"
#include "UObject/Object.h"

namespace
{
URuntimeVertexPaintSubsystem* GetPaintSystem(UObject* Context)
{
	UWorld* World = IsValid(Context) ? Context->GetWorld() : nullptr;
	return World ? World->GetSubsystem<URuntimeVertexPaintSubsystem>() : nullptr;
}

URuntimeVertexPaintReplicationComponent* FindReplication(UStaticMeshComponent* Component)
{
	AActor* Owner = IsValid(Component) ? Component->GetOwner() : nullptr;
	return IsValid(Owner) ? Owner->FindComponentByClass<URuntimeVertexPaintReplicationComponent>() : nullptr;
}
}

FVertexPaintBrush URuntimeVertexPaintLibrary::MakeSphereBrush(FVector Center, float Radius)
{
	FVertexPaintBrush Brush;
	Brush.Shape = EVertexPaintBrushShape::Sphere;
	Brush.Center = Center;
	Brush.Radius = Radius;
	return Brush;
}

FVertexPaintBrush URuntimeVertexPaintLibrary::MakeBoxBrush(FVector Center, FVector HalfExtents, FRotator Rotation)
{
	FVertexPaintBrush Brush;
	Brush.Shape = EVertexPaintBrushShape::Box;
	Brush.Center = Center;
	Brush.HalfExtents = HalfExtents;
	Brush.Rotation = Rotation;
	return Brush;
}

FVertexPaintBrush URuntimeVertexPaintLibrary::MakeCylinderBrush(FVector Center, float Radius, float HalfHeight,
                                                                FRotator Rotation)
{
	FVertexPaintBrush Brush;
	Brush.Shape = EVertexPaintBrushShape::Cylinder;
	Brush.Center = Center;
	Brush.Radius = Radius;
	Brush.HalfHeight = HalfHeight;
	Brush.Rotation = Rotation;
	return Brush;
}

FVertexPaintBrush URuntimeVertexPaintLibrary::MakeCapsuleBrush(FVector Center, float Radius, float HalfHeight,
                                                               FRotator Rotation)
{
	FVertexPaintBrush Brush;
	Brush.Shape = EVertexPaintBrushShape::Capsule;
	Brush.Center = Center;
	Brush.Radius = Radius;
	Brush.HalfHeight = HalfHeight;
	Brush.Rotation = Rotation;
	return Brush;
}

FVertexPaintBrush URuntimeVertexPaintLibrary::MakePointBrush(FVector Center, float SearchRadius)
{
	FVertexPaintBrush Brush;
	Brush.Shape = EVertexPaintBrushShape::Point;
	Brush.Center = Center;
	Brush.Radius = SearchRadius;
	return Brush;
}

FVertexPaintReport URuntimeVertexPaintLibrary::PaintVertexColors(UStaticMeshComponent* Component,
                                                                 const FVertexPaintRequest& Request)
{
	if (auto* Service = GetPaintSystem(Component))
	{
		return Service->Paint(Component, Request);
	}
	FVertexPaintReport Out;
	Out.Result = EVertexPaintResult::InvalidComponent;
	return Out;
}

FVertexPaintReport URuntimeVertexPaintLibrary::FillVertexColors(UStaticMeshComponent* Component,
                                                                const FVertexPaintSettings& Settings,
                                                                const FVertexPaintLODSelection& LODSelection,
                                                                EVertexPaintUploadMode UploadMode)
{
	if (auto* Service = GetPaintSystem(Component))
	{
		return Service->FillVertexColors(Component, Settings, LODSelection, UploadMode);
	}
	FVertexPaintReport Out;
	Out.Result = EVertexPaintResult::InvalidComponent;
	return Out;
}

FVertexPaintReport URuntimeVertexPaintLibrary::ClearVertexColors(UStaticMeshComponent* Component,
                                                                 const FVertexPaintLODSelection& LODSelection)
{
	if (auto* Service = GetPaintSystem(Component))
	{
		return Service->ClearVertexColors(Component, LODSelection);
	}
	FVertexPaintReport Out;
	Out.Result = EVertexPaintResult::InvalidComponent;
	return Out;
}

EVertexPaintResult URuntimeVertexPaintLibrary::FlushPendingPaint(UStaticMeshComponent* Component)
{
	if (auto* Service = GetPaintSystem(Component))
	{
		return Service->FlushPendingPaint(Component);
	}
	return EVertexPaintResult::InvalidComponent;
}

EVertexPaintResult URuntimeVertexPaintLibrary::GetVertexColorByIndex(UStaticMeshComponent* Component, int32 VertexIndex,
                                                                     int32 LODIndex, FColor& OutColor)
{
	if (auto* Service = GetPaintSystem(Component))
	{
		return Service->GetVertexColorByIndex(Component, VertexIndex, LODIndex, OutColor);
	}
	OutColor = FColor::White;
	return EVertexPaintResult::InvalidComponent;
}

FVertexPaintDiagnostics URuntimeVertexPaintLibrary::GetPaintability(UStaticMeshComponent* Component, int32 LODIndex)
{
	if (auto* Service = GetPaintSystem(Component))
	{
		return Service->GetPaintability(Component, LODIndex);
	}
	FVertexPaintDiagnostics Out;
	Out.Result = EVertexPaintResult::InvalidComponent;
	return Out;
}

FVertexPaintSample URuntimeVertexPaintLibrary::SampleVertexColor(UStaticMeshComponent* Component, FVector WorldLocation,
                                                                 float SearchRadius, int32 LODIndex,
                                                                 EVertexPaintSampleMode SampleMode,
                                                                 EVertexPaintEncoding Encoding)
{
	if (auto* Service = GetPaintSystem(Component))
	{
		return Service->SampleVertexColor(Component, WorldLocation, SearchRadius, LODIndex, SampleMode, Encoding);
	}
	FVertexPaintSample Out;
	Out.Result = EVertexPaintResult::InvalidComponent;
	return Out;
}

FVertexPaintCoverage URuntimeVertexPaintLibrary::GetChannelCoverage(UStaticMeshComponent* Component, int32 LODIndex,
                                                                    EVertexPaintChannels Channel, float Threshold,
                                                                    EVertexPaintEncoding Encoding)
{
	if (auto* Service = GetPaintSystem(Component))
	{
		return Service->GetChannelCoverage(Component, LODIndex, Channel, Threshold, Encoding);
	}
	FVertexPaintCoverage Out;
	Out.Result = EVertexPaintResult::InvalidComponent;
	return Out;
}

EVertexPaintResult URuntimeVertexPaintLibrary::GetAllVertexColors(UStaticMeshComponent* Component, int32 LODIndex,
                                                                  TArray<FColor>& OutColors)
{
	if (auto* Service = GetPaintSystem(Component))
	{
		return Service->GetAllVertexColors(Component, LODIndex, OutColors);
	}
	OutColors.Reset();
	return EVertexPaintResult::InvalidComponent;
}

EVertexPaintResult URuntimeVertexPaintLibrary::CaptureVertexPaintSnapshot(UStaticMeshComponent* Component,
                                                                          FVertexPaintSnapshot& OutSnapshot)
{
	if (auto* Service = GetPaintSystem(Component))
	{
		return Service->CaptureSnapshot(Component, OutSnapshot);
	}
	OutSnapshot = FVertexPaintSnapshot{};
	return EVertexPaintResult::InvalidComponent;
}

EVertexPaintResult URuntimeVertexPaintLibrary::ApplyVertexPaintSnapshot(UStaticMeshComponent* Component,
                                                                        const FVertexPaintSnapshot& Snapshot,
                                                                        EVertexPaintUploadMode UploadMode,
                                                                        bool bAdoptExistingOverride)
{
	if (auto* Service = GetPaintSystem(Component))
	{
		return Service->ApplySnapshot(Component, Snapshot, UploadMode, bAdoptExistingOverride);
	}
	return EVertexPaintResult::InvalidComponent;
}

bool URuntimeVertexPaintLibrary::BeginPaintTransaction(UStaticMeshComponent* Component)
{
	if (auto* Service = GetPaintSystem(Component))
	{
		return Service->BeginPaintTransaction(Component);
	}
	return false;
}

bool URuntimeVertexPaintLibrary::EndPaintTransaction(UStaticMeshComponent* Component)
{
	if (auto* Service = GetPaintSystem(Component))
	{
		return Service->EndPaintTransaction(Component);
	}
	return false;
}

FVertexPaintReport URuntimeVertexPaintLibrary::UndoPaint(UStaticMeshComponent* Component,
                                                         EVertexPaintUploadMode UploadMode)
{
	if (auto* Service = GetPaintSystem(Component))
	{
		return Service->UndoPaint(Component, UploadMode);
	}
	FVertexPaintReport Out;
	Out.Result = EVertexPaintResult::InvalidComponent;
	return Out;
}

FVertexPaintReport URuntimeVertexPaintLibrary::RedoPaint(UStaticMeshComponent* Component,
                                                         EVertexPaintUploadMode UploadMode)
{
	if (auto* Service = GetPaintSystem(Component))
	{
		return Service->RedoPaint(Component, UploadMode);
	}
	FVertexPaintReport Out;
	Out.Result = EVertexPaintResult::InvalidComponent;
	return Out;
}

bool URuntimeVertexPaintLibrary::CanUndoPaint(UStaticMeshComponent* Component)
{
	if (auto* Service = GetPaintSystem(Component))
	{
		return Service->CanUndoPaint(Component);
	}
	return false;
}

bool URuntimeVertexPaintLibrary::CanRedoPaint(UStaticMeshComponent* Component)
{
	if (auto* Service = GetPaintSystem(Component))
	{
		return Service->CanRedoPaint(Component);
	}
	return false;
}

void URuntimeVertexPaintLibrary::ClearUndoHistory(UStaticMeshComponent* Component)
{
	if (auto* Service = GetPaintSystem(Component))
	{
		Service->ClearUndoHistory(Component);
	}
}

void URuntimeVertexPaintLibrary::InvalidateMeshCache(UObject* WorldContextObject, UStaticMesh* Mesh)
{
	if (auto* Service = GetPaintSystem(WorldContextObject))
	{
		Service->InvalidateMeshCache(Mesh);
	}
}

void URuntimeVertexPaintLibrary::ClearSpatialCache(UObject* WorldContextObject)
{
	if (auto* Service = GetPaintSystem(WorldContextObject))
	{
		Service->ClearSpatialCache();
	}
}

FVertexPaintReport URuntimeVertexPaintLibrary::PaintVertexColorsReplicated(UStaticMeshComponent* Component,
                                                                           const FVertexPaintRequest& Request)
{
	if (auto* Service = FindReplication(Component))
	{
		return Service->PaintReplicated(Component, Request);
	}
	FVertexPaintReport Out;
	Out.Result = EVertexPaintResult::InvalidComponent;
	return Out;
}

FVertexPaintReport URuntimeVertexPaintLibrary::FillVertexColorsReplicated(UStaticMeshComponent* Component,
                                                                          const FVertexPaintSettings& Settings,
                                                                          const FVertexPaintLODSelection& LODSelection)
{
	if (auto* Service = FindReplication(Component))
	{
		return Service->FillReplicated(Component, Settings, LODSelection);
	}
	FVertexPaintReport Out;
	Out.Result = EVertexPaintResult::InvalidComponent;
	return Out;
}

FVertexPaintReport URuntimeVertexPaintLibrary::ClearVertexColorsReplicated(UStaticMeshComponent* Component,
                                                                           const FVertexPaintLODSelection& LODSelection)
{
	if (auto* Service = FindReplication(Component))
	{
		return Service->ClearReplicated(Component, LODSelection);
	}
	FVertexPaintReport Out;
	Out.Result = EVertexPaintResult::InvalidComponent;
	return Out;
}
