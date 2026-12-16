// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/UnrealString.h"
#include "Math/Color.h"
#include "Misc/AutomationTest.h"
#include "RuntimeVertexPaintTypes.h"
#include "VertexPaintBlend.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRVPBlendModes, "RuntimeVertexPaint.Blend.Modes",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::ServerContext | EAutomationTestFlags::ProductFilter)

bool FRVPBlendModes::RunTest(const FString& Parameters)
{
	using namespace UE::VertexPaint;
	using EMode = EVertexPaintBlendMode;
	const FColor Source(64, 192, 64, 192);
	FVertexPaintSettings Settings;
	Settings.Color = FColor(128, 64, 128, 64).ReinterpretAsLinear();
	Settings.Strength = 0.5f;

	// Weight and strength combine to 1/4. Replace only checks for a positive weight.
	struct FCase
	{
		EMode Mode;
		FColor Expected;
	};

	const FCase Cases[] = {{EMode::Lerp, FColor(80, 160, 80, 160)},     {EMode::Replace, FColor(128, 64, 128, 64)},
	                       {EMode::Add, FColor(96, 208, 96, 208)},      {EMode::Subtract, FColor(32, 176, 32, 176)},
	                       {EMode::Multiply, FColor(56, 156, 56, 156)}, {EMode::Min, FColor(64, 160, 64, 160)},
	                       {EMode::Max, FColor(80, 192, 80, 192)}};
	for (const FCase& Case : Cases)
	{
		Settings.BlendMode = Case.Mode;
		TestEqual(FString::Printf(TEXT("Mode %d"), int32(Case.Mode)), Blend(Source, Settings, 0.5f), Case.Expected);
		TestEqual(TEXT("Zero weight"), Blend(Source, Settings, 0.f), Source);
	}
	Settings.Strength = 1.f;
	Settings.BlendMode = EMode::Add;
	TestEqual(TEXT("Saturate addition"), Blend(FColor::White, Settings, 1.f), FColor::White);
	Settings.BlendMode = EMode::Subtract;
	TestEqual(TEXT("Clamp subtraction"), Blend(FColor::Transparent, Settings, 1.f), FColor::Transparent);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRVPBlendEncodingAndMasks, "RuntimeVertexPaint.Blend.EncodingAndMasks",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::ServerContext | EAutomationTestFlags::ProductFilter)

bool FRVPBlendEncodingAndMasks::RunTest(const FString& Parameters)
{
	using namespace UE::VertexPaint;
	const FColor Source(3, 27, 141, 239);
	FVertexPaintSettings Settings;
	for (const auto Encoding : {EVertexPaintEncoding::Linear, EVertexPaintEncoding::SRGB})
	{
		const bool bSRGB = Encoding == EVertexPaintEncoding::SRGB;
		Settings.Encoding = Encoding;
		Settings.WriteMask = 15;
		Settings.Color = bSRGB ? FLinearColor::FromSRGBColor(Source) : Source.ReinterpretAsLinear();
		TestEqual(TEXT("Round trip"), Blend(Source, Settings, 1.f), Source);
		Settings.Color = FLinearColor(0.25f, 0.5f, 0.75f, 0.25f);
		const FColor Full = Settings.Color.ToFColor(bSRGB);
		TestEqual(TEXT("Quarter red"), int32(Full.R), bSRGB ? 137 : 64);
		TestEqual(TEXT("Linear alpha"), int32(Full.A), 64);
		for (int32 Mask = 1; Mask <= 15; ++Mask)
		{
			Settings.WriteMask = Mask;
			const FColor Expected((Mask & 1) ? Full.R : Source.R, (Mask & 2) ? Full.G : Source.G,
			                      (Mask & 4) ? Full.B : Source.B, (Mask & 8) ? Full.A : Source.A);
			TestEqual(FString::Printf(TEXT("Encoding %d, mask %d"), int32(Encoding), Mask),
			          Blend(Source, Settings, 1.f), Expected);
		}
	}
	for (int32 Mask : {0, 16, -1})
	{
		Settings.WriteMask = Mask;
		TestTrue(TEXT("Reject invalid mask"), ValidateSettings(Settings) == EVertexPaintResult::InvalidChannelMask);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRVPBlendFalloff, "RuntimeVertexPaint.Blend.Falloff",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::ServerContext | EAutomationTestFlags::ProductFilter)

bool FRVPBlendFalloff::RunTest(const FString& Parameters)
{
	using UE::VertexPaint::EvaluateFalloff;
	using ECurve = EVertexPaintFalloff;
	for (const auto Curve : {ECurve::Hard, ECurve::Linear, ECurve::SmoothStep, ECurve::Exponential})
	{
		TestEqual(TEXT("Center"), EvaluateFalloff(Curve, 0.f, 0.f, 2.f), 1.f);
		TestEqual(TEXT("Inner edge"), EvaluateFalloff(Curve, 0.5f, 0.5f, 2.f), 1.f);
		TestEqual(TEXT("Boundary"), EvaluateFalloff(Curve, 1.f, 0.f, 2.f), Curve == ECurve::Hard ? 1.f : 0.f);
		TestEqual(TEXT("Full inner radius"), EvaluateFalloff(Curve, 1.f, 1.f, 2.f), 1.f);
		TestEqual(TEXT("Outside"), EvaluateFalloff(Curve, 1.01f, 1.f, 2.f), 0.f);
	}
	TestEqual(TEXT("Hard"), EvaluateFalloff(ECurve::Hard, 0.875f, 0.5f, 2.f), 1.f);
	TestEqual(TEXT("Linear"), EvaluateFalloff(ECurve::Linear, 0.875f, 0.5f, 2.f), 0.25f);
	TestEqual(TEXT("Smooth"), EvaluateFalloff(ECurve::SmoothStep, 0.875f, 0.5f, 2.f), 0.15625f);
	TestEqual(TEXT("Power"), EvaluateFalloff(ECurve::Exponential, 0.875f, 0.5f, 3.f), 0.015625f);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
