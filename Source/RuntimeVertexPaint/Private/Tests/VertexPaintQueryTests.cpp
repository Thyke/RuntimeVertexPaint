// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Math/Color.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Misc/AutomationTest.h"
#include "RuntimeVertexPaintLibrary.h"
#include "RuntimeVertexPaintTypes.h"
#include "StaticMeshResources.h"
#include "Tests/VertexPaintTestGeometry.h"
#include "Tests/VertexPaintTestWorld.h"
#include "VertexPaintQueries.h"
#include "VertexPaintSpatialCache.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRVPQueriesSampling, "RuntimeVertexPaint.Queries.Sampling",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::ServerContext | EAutomationTestFlags::ProductFilter)

bool FRVPQueriesSampling::RunTest(const FString& Parameters)
{
	using namespace UE::VertexPaint;
	using EMode = EVertexPaintSampleMode;
	FStaticMeshLODResources LOD(false);
	Tests::InitLOD(LOD, {FVector3f(0, 0, 0), FVector3f(2, 0, 0), FVector3f(4, 0, 0)});
	const FVertexPaintGeometry Geometry(LOD);
	const TArray<FColor> Colors{FColor::Red, FColor::Green, FColor::Blue};
	const FColorSource Source{&Colors, nullptr, Colors.Num(), Geometry.GeometryFingerprint};
	auto Query = [&](double X, float Radius, EMode Mode)
	{
		return Sample(Source, Geometry, FTransform::Identity, FVector(X, 0, 0), Radius, Mode,
		              EVertexPaintEncoding::Linear);
	};
	const auto Nearest = Query(1, 3, EMode::NearestVertex);
	TestTrue(TEXT("Nearest found"), Nearest.Result == EVertexPaintResult::Success);
	TestEqual(TEXT("Lowest index wins tie"), Nearest.VertexIndex, 0);
	TestEqual(TEXT("Nearest bytes"), Nearest.RawColor, FColor::Red);
	TestEqual(TEXT("Distance"), Nearest.Distance, 1.f);
	TestEqual(TEXT("Single sample"), Nearest.SampleCount, 1);
	const auto Uniform = Query(0, 4, EMode::UniformAverage);
	TestEqual(TEXT("Inclusive boundary"), Uniform.SampleCount, 3);
	TestTrue(TEXT("Uniform average"), Uniform.Color.Equals(FLinearColor(1.f / 3, 1.f / 3, 1.f / 3, 1.f)));
	const auto Weighted = Query(0, 4, EMode::DistanceWeightedAverage);
	TestEqual(TEXT("Zero-weight boundary excluded"), Weighted.SampleCount, 2);
	TestTrue(TEXT("Weights 1, 1/2 and 0"), Weighted.Color.Equals(FLinearColor(2.f / 3, 1.f / 3, 0, 1)));
	const auto Exact = Query(2, 0, EMode::DistanceWeightedAverage);
	TestEqual(TEXT("Zero radius exact hit"), Exact.RawColor, FColor::Green);
	TestEqual(TEXT("Exact distance"), Exact.Distance, 0.f);
	TestEqual(TEXT("All weights zero fall back to nearest"), Query(1, 1, EMode::DistanceWeightedAverage).RawColor,
	          FColor::Red);
	for (auto Mode : {EMode::NearestVertex, EMode::UniformAverage, EMode::DistanceWeightedAverage})
	{
		TestTrue(TEXT("Miss"), Query(10, 1, Mode).Result == EVertexPaintResult::NoVerticesFound);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRVPQueriesChannelCoverage, "RuntimeVertexPaint.Queries.ChannelCoverage",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::ServerContext | EAutomationTestFlags::ProductFilter)

bool FRVPQueriesChannelCoverage::RunTest(const FString& Parameters)
{
	using FLibrary = URuntimeVertexPaintLibrary;
	using EChannel = EVertexPaintChannels;
	UE::VertexPaint::Tests::FPaintWorld Fixture;
	if (!TestTrue(TEXT("Create paint world"), Fixture.Init()))
	{
		return false;
	}
	FVertexPaintRequest Request;
	Request.Brush = FLibrary::MakePointBrush(FVector::ZeroVector, 1.f);
	Request.Settings.Color = FLinearColor::Black;
	Request.Settings.WriteMask = int32(EChannel::R);
	TestEqual(TEXT("Edit one red byte"), FLibrary::PaintVertexColors(Fixture.Target, Request).ChangedVertices, 1);
	const auto Red = FLibrary::GetChannelCoverage(Fixture.Target, 0, EChannel::R, 1.f);
	TestTrue(TEXT("Read deferred colors"), Red.Result == EVertexPaintResult::Success);
	TestEqual(TEXT("Count"), Red.TotalVertices, 3);
	TestEqual(TEXT("At or above threshold"), Red.MatchingVertices, 2);
	TestEqual(TEXT("Coverage"), Red.Fraction, 2.f / 3);
	TestEqual(TEXT("Mean over all vertices"), Red.AverageValue, 2.f / 3);
	TestEqual(TEXT("Other channel unchanged"),
	          FLibrary::GetChannelCoverage(Fixture.Target, 0, EChannel::G).MatchingVertices, 3);
	for (auto Mask : {EChannel::None, EChannel::R | EChannel::G})
	{
		TestTrue(TEXT("Requires exactly one channel"), FLibrary::GetChannelCoverage(Fixture.Target, 0, Mask).Result ==
		                                                   EVertexPaintResult::InvalidChannelMask);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
