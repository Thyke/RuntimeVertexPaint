// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#include "VertexPaintBrush.h"

#include "Async/ParallelFor.h"
#include "Math/Matrix.h"
#include "Math/NumericLimits.h"
#include "Math/Vector4.h"
#include "Math/UnrealMathUtility.h"
#include "VertexPaintBlend.h"
#include "VertexPaintHistory.h"
#include "VertexPaintSpatialCache.h"

namespace UE::VertexPaint
{
bool ValidateBrush(const FVertexPaintBrush& Brush, const FTransform& MeshToWorld)
{
	if (!MeshToWorld.IsValid() || MeshToWorld.GetScale3D().GetAbsMin() <= UE_SMALL_NUMBER ||
	    Brush.Shape > EVertexPaintBrushShape::Point || Brush.Center.ContainsNaN() || Brush.Rotation.ContainsNaN() ||
	    Brush.Falloff > EVertexPaintFalloff::Exponential || !FMath::IsFinite(Brush.InnerRadiusRatio) ||
	    Brush.InnerRadiusRatio < 0 || Brush.InnerRadiusRatio > 1 ||
	    (Brush.Falloff == EVertexPaintFalloff::Exponential &&
	     (!FMath::IsFinite(Brush.Exponent) || Brush.Exponent <= 0)))
	{
		return false;
	}
	if (Brush.bUseNormalFilter &&
	    (Brush.ReferenceNormalWorld.ContainsNaN() || Brush.ReferenceNormalWorld.IsNearlyZero() ||
	     !FMath::IsFinite(Brush.MaxNormalAngleDegrees) || Brush.MaxNormalAngleDegrees < 0 ||
	     Brush.MaxNormalAngleDegrees > 180))
	{
		return false;
	}
	if (Brush.Shape == EVertexPaintBrushShape::Box)
	{
		return !Brush.HalfExtents.ContainsNaN() && Brush.HalfExtents.GetMin() > UE_SMALL_NUMBER &&
		       Brush.HalfExtents.GetMax() <= MAX_flt;
	}
	if (!FMath::IsFinite(Brush.Radius) || Brush.Radius <= UE_SMALL_NUMBER)
	{
		return false;
	}
	if (Brush.Shape == EVertexPaintBrushShape::Cylinder || Brush.Shape == EVertexPaintBrushShape::Capsule)
	{
		return FMath::IsFinite(Brush.HalfHeight) && Brush.HalfHeight > UE_SMALL_NUMBER &&
		       (Brush.Shape != EVertexPaintBrushShape::Capsule || Brush.HalfHeight >= Brush.Radius);
	}
	return true;
}

FBox WorldBrushBounds(const FVertexPaintBrush& Brush)
{
	if (Brush.Shape == EVertexPaintBrushShape::Sphere || Brush.Shape == EVertexPaintBrushShape::Point)
	{
		return FBox::BuildAABB(Brush.Center, FVector(Brush.Radius));
	}
	const FVector Extent = Brush.Shape == EVertexPaintBrushShape::Box
	                           ? Brush.HalfExtents
	                           : FVector(Brush.Radius, Brush.Radius, Brush.HalfHeight);
	return FBox(-Extent, Extent).TransformBy(FTransform(Brush.Rotation, Brush.Center));
}

static float NormalizedDistance(const FVertexPaintBrush& Brush, FVector3f P)
{
	switch (Brush.Shape)
	{
	case EVertexPaintBrushShape::Box:
		return (P / FVector3f(Brush.HalfExtents)).GetAbsMax();
	case EVertexPaintBrushShape::Cylinder:
		return FMath::Max(P.Size2D() / Brush.Radius, FMath::Abs(P.Z) / Brush.HalfHeight);
	case EVertexPaintBrushShape::Capsule:
		P.Z = FMath::Max(0.f, FMath::Abs(P.Z) - (Brush.HalfHeight - Brush.Radius));
		break;
	default:
		break;
	}
	return P.Size() / Brush.Radius;
}

FBrushResult EvaluateBrush(const FVertexPaintGeometry& Geometry, const FTransform& MeshToWorld,
                           const FVertexPaintBrush* Brush, const FVertexPaintSettings& Settings, TArray<FColor>& Colors,
                           bool bForceSerial, TArray<FVertexDelta>* Changes)
{
	FBrushResult Result;
	TArray<int32> Candidates;
	FMatrix44f ToBrush = FMatrix44f::Identity;
	FMatrix44f NormalMatrix = FMatrix44f::Identity;
	FVector3f Reference = FVector3f::ZeroVector;
	float MinDot = -1.f;
	const bool bPoint = Brush && Brush->Shape == EVertexPaintBrushShape::Point;
	const bool bFilter = Brush && Brush->bUseNormalFilter;
	if (Brush)
	{
		const FMatrix WorldToMesh = MeshToWorld.ToInverseMatrixWithScale();
		const FBox Bounds = WorldBrushBounds(*Brush);
		FBox Local(ForceInit);
		for (int32 I = 0; I < 8; ++I)
		{
			const FVector Corner((I & 1) ? Bounds.Max.X : Bounds.Min.X, (I & 2) ? Bounds.Max.Y : Bounds.Min.Y,
			                     (I & 4) ? Bounds.Max.Z : Bounds.Min.Z);
			Local += FVector(WorldToMesh.TransformPosition(Corner));
		}
		const double Pad = FMath::Max(1.0, Local.GetExtent().GetAbsMax() + Local.GetCenter().GetAbsMax()) * 1.e-6;
		Geometry.QueryLocalBox(FBox3f(Local.ExpandBy(Pad)), Candidates);
		// A sphere and a point are rotation invariant. Avoid perturbing tie distances by rotating them.
		const FRotator Rotation =
		    (bPoint || Brush->Shape == EVertexPaintBrushShape::Sphere) ? FRotator::ZeroRotator : Brush->Rotation;
		const FMatrix WorldToBrush = FTransform(Rotation, Brush->Center).ToInverseMatrixWithScale();
		ToBrush = FMatrix44f(MeshToWorld.ToMatrixWithScale() * WorldToBrush);
		if (bFilter)
		{
			NormalMatrix = FMatrix44f(WorldToMesh.GetTransposed());
			Reference = FVector3f(Brush->ReferenceNormalWorld.GetSafeNormal());
			MinDot = FMath::Cos(FMath::DegreesToRadians(Brush->MaxNormalAngleDegrees));
		}
	}
	Result.Candidates = Brush ? Candidates.Num() : Colors.Num();
	auto PassesFilter = [&](int32 Index)
	{
		if (!bFilter)
		{
			return true;
		}
		const FVector3f N = FVector3f(NormalMatrix.TransformVector(Geometry.Normals[Index]))
		                        .GetSafeNormal(UE_SMALL_NUMBER * UE_SMALL_NUMBER);
		return !N.IsNearlyZero() && FVector3f::DotProduct(N, Reference) + 1.e-6f >= MinDot;
	};
	struct FChunk
	{
		FVertexPaintDirtySpan Dirty;
		TArray<FVertexDelta> Deltas;
		int32 Eligible = 0;
		int32 Changed = 0;
		int32 Nearest = INDEX_NONE;
		float Best = MAX_flt;

		void Consider(int32 Index, float Distance)
		{
			if (Distance < Best || (Distance == Best && (Nearest == INDEX_NONE || Index < Nearest)))
			{
				Best = Distance;
				Nearest = Index;
			}
		}
	};
	auto Apply = [&](FChunk& Chunk, int32 Index, float Weight)
	{
		++Chunk.Eligible;
		const FColor NewColor = Blend(Colors[Index], Settings, Weight);
		if (NewColor != Colors[Index])
		{
			if (Changes)
			{
				Chunk.Deltas.Add(FVertexDelta{Index, Colors[Index], NewColor});
			}
			Colors[Index] = NewColor;
			++Chunk.Changed;
			Chunk.Dirty.Include(Index, Index + 1);
		}
	};

	constexpr int32 ChunkSize = 2048;
	const int32 Count = Result.Candidates;
	TArray<FChunk> Chunks;
	Chunks.SetNum(FMath::DivideAndRoundUp(Count, ChunkSize));
	auto Process = [&](int32 ChunkIndex)
	{
		FChunk& Chunk = Chunks[ChunkIndex];
		const int32 First = ChunkIndex * ChunkSize;
		const int32 End = First + FMath::Min(ChunkSize, Count - First);
		for (int32 I = First; I < End; ++I)
		{
			if (!Brush)
			{
				Apply(Chunk, I, 1.f);
				continue;
			}
			const int32 Index = Candidates[I];
			if (!PassesFilter(Index))
			{
				continue;
			}
			const FVector3f P(ToBrush.TransformPosition(Geometry.Positions[Index]));
			if (bPoint)
			{
				const float D2 = P.SizeSquared();
				if (D2 <= Brush->Radius * Brush->Radius)
				{
					Chunk.Consider(Index, D2);
				}
				continue;
			}
			const float D = NormalizedDistance(*Brush, P);
			if (D <= 1.f)
			{
				Apply(Chunk, Index, EvaluateFalloff(Brush->Falloff, D, Brush->InnerRadiusRatio, Brush->Exponent));
			}
		}
	};
	if (!bForceSerial && Count >= 16384)
	{
		ParallelFor(Chunks.Num(), Process, EParallelForFlags::None);
	}
	else
	{
		for (int32 I = 0; I < Chunks.Num(); ++I)
		{
			Process(I);
		}
	}

	FChunk Combined;
	for (const FChunk& Chunk : Chunks)
	{
		if (Chunk.Nearest != INDEX_NONE)
		{
			Combined.Consider(Chunk.Nearest, Chunk.Best);
		}
		if (Changes)
		{
			Changes->Append(Chunk.Deltas);
		}
		Combined.Changed += Chunk.Changed;
		Combined.Eligible += Chunk.Eligible;
		Combined.Dirty.Include(Chunk.Dirty.Begin, Chunk.Dirty.End);
	}
	if (Combined.Nearest != INDEX_NONE)
	{
		Apply(Combined, Combined.Nearest, 1.f);
	}
	if (Changes)
	{
		Changes->Append(Combined.Deltas);
		if (Brush)
		{
			Changes->Sort([](const FVertexDelta& A, const FVertexDelta& B) { return A.Index < B.Index; });
		}
	}
	Result.Changed = Combined.Changed;
	Result.Eligible = Combined.Eligible;
	Result.Dirty = Combined.Dirty;
	return Result;
}
}
