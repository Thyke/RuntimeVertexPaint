// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#include "VertexPaintBlend.h"

#include "Math/UnrealMathUtility.h"

namespace UE::VertexPaint
{
EVertexPaintResult ValidateSettings(const FVertexPaintSettings& Settings)
{
	if (!Settings.WriteMask || (Settings.WriteMask & ~15))
	{
		return EVertexPaintResult::InvalidChannelMask;
	}
	const FLinearColor& C = Settings.Color;
	if (!FMath::IsFinite(C.R) || !FMath::IsFinite(C.G) || !FMath::IsFinite(C.B) || !FMath::IsFinite(C.A) ||
	    !FMath::IsFinite(Settings.Strength) || Settings.Strength < 0 || Settings.Strength > 1 ||
	    Settings.BlendMode > EVertexPaintBlendMode::Max || Settings.Encoding > EVertexPaintEncoding::SRGB)
	{
		return EVertexPaintResult::InvalidBrush;
	}
	return EVertexPaintResult::Success;
}

float EvaluateFalloff(EVertexPaintFalloff Falloff, float NormalizedDist, float InnerRadiusRatio, float Exponent)
{
	if (NormalizedDist > 1.f)
	{
		return 0.f;
	}
	if (NormalizedDist <= InnerRadiusRatio || Falloff == EVertexPaintFalloff::Hard)
	{
		return 1.f;
	}
	const float T = (1.f - NormalizedDist) / (1.f - InnerRadiusRatio);
	switch (Falloff)
	{
	case EVertexPaintFalloff::SmoothStep:
		return T * T * (3.f - 2.f * T);
	case EVertexPaintFalloff::Exponential:
		return FMath::Pow(T, Exponent);
	default:
		return T;
	}
}

FColor Blend(const FColor& Source, const FVertexPaintSettings& Settings, float Weight)
{
	const float Alpha = FMath::Clamp(Weight * Settings.Strength, 0.f, 1.f);
	if (Alpha <= 0.f)
	{
		return Source;
	}

	const bool bSRGB = Settings.Encoding == EVertexPaintEncoding::SRGB;
	const FLinearColor From = bSRGB ? FLinearColor::FromSRGBColor(Source) : Source.ReinterpretAsLinear();
	const FLinearColor& Target = Settings.Color;
	FLinearColor Result;
	switch (Settings.BlendMode)
	{
	case EVertexPaintBlendMode::Replace:
		Result = Target;
		break;
	case EVertexPaintBlendMode::Add:
		Result = From + Target * Alpha;
		break;
	case EVertexPaintBlendMode::Subtract:
		Result = From - Target * Alpha;
		break;
	case EVertexPaintBlendMode::Multiply:
		Result = From + (From * Target - From) * Alpha;
		break;
	case EVertexPaintBlendMode::Min:
	case EVertexPaintBlendMode::Max:
	{
		const bool bMin = Settings.BlendMode == EVertexPaintBlendMode::Min;
		auto Select = [bMin](float A, float B) { return bMin ? FMath::Min(A, B) : FMath::Max(A, B); };
		const FLinearColor Limit(Select(From.R, Target.R), Select(From.G, Target.G), Select(From.B, Target.B),
		                         Select(From.A, Target.A));
		Result = From + (Limit - From) * Alpha;
		break;
	}
	default:
		Result = From + (Target - From) * Alpha;
		break;
	}
	const FColor Encoded = Result.ToFColor(bSRGB);
	const int32 Mask = Settings.WriteMask;
	return FColor((Mask & 1) ? Encoded.R : Source.R, (Mask & 2) ? Encoded.G : Source.G,
	              (Mask & 4) ? Encoded.B : Source.B, (Mask & 8) ? Encoded.A : Source.A);
}
}
