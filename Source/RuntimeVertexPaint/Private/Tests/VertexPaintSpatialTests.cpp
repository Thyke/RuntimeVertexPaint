// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Math/Color.h"
#include "Math/Rotator.h"
#include "Math/Transform.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "Misc/AutomationTest.h"
#include "RuntimeVertexPaintLibrary.h"
#include "RuntimeVertexPaintTypes.h"
#include "StaticMeshResources.h"
#include "Tests/VertexPaintTestGeometry.h"
#include "VertexPaintBrush.h"
#include "VertexPaintSpatialCache.h"

namespace UE::VertexPaint::Tests
{
static TArray<FVector3f> Grid(int32 HalfSize)
{
	TArray<FVector3f> Points;
	for (int32 X = -HalfSize; X < HalfSize; ++X)
	{
		for (int32 Y = -HalfSize; Y < HalfSize; ++Y)
		{
			for (int32 Z = -HalfSize; Z < HalfSize; ++Z)
			{
				Points.Emplace(X, Y, Z);
			}
		}
	}
	return Points;
}

// Test world-space membership directly, without the BVH, its bounding box or the production distance code.
static TArray<FColor> BruteForce(const TArray<FVector3f>& Points, const FTransform& Transform,
                                 const FVertexPaintBrush& Brush)
{
	TArray<FColor> Colors;
	Colors.Init(FColor::Black, Points.Num());
	int32 Nearest = INDEX_NONE;
	double Best = Brush.Radius * Brush.Radius;
	for (int32 I = 0; I < Points.Num(); ++I)
	{
		const FVector Offset = Transform.TransformPosition(FVector(Points[I])) - Brush.Center;
		const FVector P = Brush.Rotation.UnrotateVector(Offset);
		const double RadialSquared = P.X * P.X + P.Y * P.Y;
		const double Segment = Brush.HalfHeight - Brush.Radius;
		const double Cap = FMath::Max(0.0, FMath::Abs(P.Z) - Segment);
		bool bInside = false;
		switch (Brush.Shape)
		{
		case EVertexPaintBrushShape::Sphere:
			bInside = Offset.SizeSquared() <= Best;
			break;
		case EVertexPaintBrushShape::Box:
			bInside = FMath::Abs(P.X) <= Brush.HalfExtents.X && FMath::Abs(P.Y) <= Brush.HalfExtents.Y &&
			          FMath::Abs(P.Z) <= Brush.HalfExtents.Z;
			break;
		case EVertexPaintBrushShape::Cylinder:
			bInside = RadialSquared <= Best && FMath::Abs(P.Z) <= Brush.HalfHeight;
			break;
		case EVertexPaintBrushShape::Capsule:
			bInside = RadialSquared + Cap * Cap <= Best;
			break;
		case EVertexPaintBrushShape::Point:
			if (Offset.SizeSquared() < Best || (Nearest == INDEX_NONE && Offset.SizeSquared() == Best))
			{
				Nearest = I;
				Best = Offset.SizeSquared();
			}
			break;
		}
		if (bInside)
		{
			Colors[I] = FColor::White;
		}
	}
	if (Nearest != INDEX_NONE)
	{
		Colors[Nearest] = FColor::White;
	}
	return Colors;
}
} // namespace UE::VertexPaint::Tests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRVPSpatialBVHAgainstFullScan, "RuntimeVertexPaint.Spatial.BVHAgainstFullScan",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::ServerContext | EAutomationTestFlags::ProductFilter)

bool FRVPSpatialBVHAgainstFullScan::RunTest(const FString& Parameters)
{
	using namespace UE::VertexPaint;
	using FLibrary = URuntimeVertexPaintLibrary;
	FStaticMeshLODResources LOD(false);
	Tests::InitLOD(LOD, Tests::Grid(10));
	const FVertexPaintGeometry Geometry(LOD);
	TestTrue(TEXT("BVH built for 8000 vertices"), Geometry.Nodes.Num() > 1 && Geometry.Positions.Num() == 8000);
	const FTransform Transform(FRotator::ZeroRotator, FVector(20, 5, 1), FVector(-2, 0.5, 1));
	const FVector Center(21.125, 5.125, 1.125);
	const FRotator Rotation(0, 90, 0);
	for (auto Brush :
	     {FLibrary::MakeSphereBrush(Center, 4.f), FLibrary::MakeBoxBrush(Center, FVector(3, 5, 4), Rotation),
	      FLibrary::MakeCylinderBrush(Center, 3.f, 6.f, Rotation),
	      FLibrary::MakeCapsuleBrush(Center, 3.f, 6.f, FRotator(90, 0, 0)), FLibrary::MakePointBrush(Center, 3.f)})
	{
		Brush.Falloff = EVertexPaintFalloff::Hard;
		TArray<FColor> Colors;
		Colors.Init(FColor::Black, Geometry.Positions.Num());
		const auto Result = EvaluateBrush(Geometry, Transform, &Brush, FVertexPaintSettings{}, Colors);
		TestTrue(TEXT("Nonempty, culled query"), Result.Changed > 0 && Result.Candidates < Colors.Num());
		TestTrue(FString::Printf(TEXT("Full scan agrees for shape %d"), int32(Brush.Shape)),
		         Colors == Tests::BruteForce(Geometry.Positions, Transform, Brush));
	}
	TArray<int32> Sphere;
	Geometry.QueryLocalSphere(FVector3f::ZeroVector, 1.f, Sphere);
	TestEqual(TEXT("Center plus six boundary neighbors"), Sphere.Num(), 7);
	TestEqual(TEXT("Nearest at zero range"), Geometry.FindNearestVertex(FVector3f::ZeroVector, 0.f), 4210);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRVPSpatialParallelDeterminism, "RuntimeVertexPaint.Spatial.ParallelDeterminism",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::ServerContext | EAutomationTestFlags::ProductFilter)

bool FRVPSpatialParallelDeterminism::RunTest(const FString& Parameters)
{
	using namespace UE::VertexPaint;
	FStaticMeshLODResources LOD(false);
	Tests::InitLOD(LOD, Tests::Grid(15));
	const FVertexPaintGeometry Geometry(LOD);
	const auto Brush = URuntimeVertexPaintLibrary::MakeSphereBrush(FVector::ZeroVector, 14.5f);
	FVertexPaintSettings Settings;
	Settings.Color = FLinearColor(0.1f, 0.8f, 0.3f, 0.5f);
	Settings.Strength = 0.75f;
	TArray<FColor> Serial;
	Serial.Init(FColor::Black, Geometry.Positions.Num());
	TArray<FColor> Parallel = Serial;
	const auto A = EvaluateBrush(Geometry, FTransform::Identity, &Brush, Settings, Serial, true);
	const auto B = EvaluateBrush(Geometry, FTransform::Identity, &Brush, Settings, Parallel, false);
	TestTrue(TEXT("Above ParallelFor threshold"), B.Candidates > 20000);
	TestTrue(TEXT("Nontrivial dirty interval"), A.Changed > 0 && A.Dirty.Begin > 0 && A.Dirty.End < Serial.Num());
	TestTrue(TEXT("Byte-identical colors"), Serial == Parallel);
	TestEqual(TEXT("Candidate count"), B.Candidates, A.Candidates);
	TestEqual(TEXT("Changed count"), B.Changed, A.Changed);
	TestEqual(TEXT("Eligible count"), B.Eligible, A.Eligible);
	TestEqual(TEXT("First dirty vertex"), B.Dirty.Begin, A.Dirty.Begin);
	TestEqual(TEXT("Past last dirty vertex"), B.Dirty.End, A.Dirty.End);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
