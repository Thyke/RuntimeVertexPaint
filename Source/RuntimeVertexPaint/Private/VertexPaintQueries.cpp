// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#include "VertexPaintQueries.h"

#include "Math/Box.h"
#include "Math/UnrealMathUtility.h"
#include "Rendering/ColorVertexBuffer.h"
#include "VertexPaintSpatialCache.h"

namespace UE::VertexPaint
{
FColor FColorSource::operator[](int32 Index) const
{
	return CPU ? (*CPU)[Index] : Buffer ? Buffer->VertexColor(Index) : FColor::White;
}

void FColorSource::CopyTo(TArray<FColor>& Out) const
{
	if (CPU)
	{
		Out = *CPU;
		return;
	}
	Out.SetNumUninitialized(Count);
	for (int32 I = 0; I < Count; ++I)
	{
		Out[I] = (*this)[I];
	}
}

static FLinearColor Decode(FColor Value, EVertexPaintEncoding Encoding)
{
	return Encoding == EVertexPaintEncoding::SRGB ? FLinearColor::FromSRGBColor(Value) : Value.ReinterpretAsLinear();
}

FVertexPaintSample Sample(const FColorSource& Colors, const FVertexPaintGeometry& Geometry, const FTransform& Transform,
                          FVector Center, float Radius, EVertexPaintSampleMode Mode, EVertexPaintEncoding Encoding)
{
	FVertexPaintSample Out;
	if (Center.ContainsNaN() || !FMath::IsFinite(Radius) || Radius < 0 || !Transform.IsValid() ||
	    Transform.GetScale3D().GetAbsMin() <= UE_SMALL_NUMBER ||
	    Mode > EVertexPaintSampleMode::DistanceWeightedAverage || Encoding > EVertexPaintEncoding::SRGB)
	{
		Out.Result = EVertexPaintResult::InvalidBrush;
		return Out;
	}
	const FVector Local = Transform.InverseTransformPosition(Center);
	const FVector Extent = FVector(Radius) / Transform.GetScale3D().GetAbs();
	const double Pad = 1.e-6 * FMath::Max(1.0, Local.GetAbsMax() + Extent.GetAbsMax());
	TArray<int32> Candidates;
	Geometry.QueryLocalBox(FBox3f(FBox::BuildAABB(Local, Extent).ExpandBy(Pad)), Candidates);

	const double Limit = double(Radius) * Radius;
	double Best = Limit;
	double Sum[4] = {};
	double WeightSum = 0;
	for (int32 I : Candidates)
	{
		const FVector Position = Transform.TransformPosition(FVector(Geometry.Positions[I]));
		const double D2 = FVector::DistSquared(Center, Position);
		if (D2 > Limit)
		{
			continue;
		}
		if (Out.VertexIndex == INDEX_NONE || D2 < Best || (D2 == Best && I < Out.VertexIndex))
		{
			Best = D2;
			Out.VertexIndex = I;
			Out.WorldPosition = Position;
		}
		if (Mode != EVertexPaintSampleMode::NearestVertex)
		{
			const double Weight = Mode == EVertexPaintSampleMode::UniformAverage || Radius == 0
			                          ? 1.0
			                          : FMath::Max(0.0, 1.0 - FMath::Sqrt(D2) / Radius);
			const FLinearColor C = Decode(Colors[I], Encoding);
			Sum[0] += Weight * C.R;
			Sum[1] += Weight * C.G;
			Sum[2] += Weight * C.B;
			Sum[3] += Weight * C.A;
			WeightSum += Weight;
			Out.SampleCount += Weight > 0;
		}
	}
	if (Out.VertexIndex == INDEX_NONE)
	{
		Out.Result = EVertexPaintResult::NoVerticesFound;
		return Out;
	}
	Out.Result = EVertexPaintResult::Success;
	Out.Distance = float(FMath::Sqrt(Best));
	// Nearest also defines the result when every weight is zero on the search boundary.
	if (WeightSum == 0)
	{
		Out.RawColor = Colors[Out.VertexIndex];
		Out.Color = Decode(Out.RawColor, Encoding);
		Out.SampleCount = 1;
	}
	else
	{
		Out.Color = FLinearColor(float(Sum[0] / WeightSum), float(Sum[1] / WeightSum), float(Sum[2] / WeightSum),
		                         float(Sum[3] / WeightSum));
		Out.RawColor = Out.Color.ToFColor(Encoding == EVertexPaintEncoding::SRGB);
	}
	return Out;
}

FVertexPaintCoverage Coverage(const FColorSource& Colors, EVertexPaintChannels Channel, float Threshold,
                              EVertexPaintEncoding Encoding)
{
	FVertexPaintCoverage Out;
	const uint8 Mask = uint8(Channel);
	if (!Mask || Mask > 8 || (Mask & (Mask - 1)))
	{
		Out.Result = EVertexPaintResult::InvalidChannelMask;
		return Out;
	}
	if (!FMath::IsFinite(Threshold) || Encoding > EVertexPaintEncoding::SRGB)
	{
		Out.Result = EVertexPaintResult::InvalidBrush;
		return Out;
	}
	double Sum = 0;
	for (int32 I = 0; I < Colors.Count; ++I)
	{
		const FLinearColor C = Decode(Colors[I], Encoding);
		const float Value = Mask == 1 ? C.R : Mask == 2 ? C.G : Mask == 4 ? C.B : C.A;
		Out.MatchingVertices += Value >= Threshold;
		Sum += Value;
	}
	Out.TotalVertices = Colors.Count;
	Out.AverageValue = float(Sum / Colors.Count);
	Out.Fraction = float(Out.MatchingVertices) / Colors.Count;
	Out.Result = EVertexPaintResult::Success;
	return Out;
}
}
