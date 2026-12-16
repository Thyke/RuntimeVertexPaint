// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Math/Color.h"
#include "Math/Rotator.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Misc/AutomationTest.h"
#include "RuntimeVertexPaintLibrary.h"
#include "RuntimeVertexPaintTypes.h"
#include "StaticMeshResources.h"
#include "Tests/VertexPaintTestGeometry.h"
#include "VertexPaintBrush.h"
#include "VertexPaintSpatialCache.h"
#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRVPBrushShapesAndTransforms, "RuntimeVertexPaint.Brush.ShapesAndTransforms",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::ServerContext | EAutomationTestFlags::ProductFilter)

bool FRVPBrushShapesAndTransforms::RunTest(const FString& Parameters)
{
	using namespace UE::VertexPaint;
	using FLibrary = URuntimeVertexPaintLibrary;
	FStaticMeshLODResources LOD(false);
	Tests::InitLOD(LOD, {FVector3f(1, 0, 0), FVector3f(-1, 0, 0), FVector3f(0, 2, 0), FVector3f(0, 0, 3),
	                     FVector3f(1, 0, 3), FVector3f(0, 0, 5)});
	const FVertexPaintGeometry Geometry(LOD);
	auto Check = [&](FVertexPaintBrush Brush, const FVector& Scale, const TArray<int32>& Expected)
	{
		Brush.Falloff = EVertexPaintFalloff::Hard;
		const FTransform Transform(FRotator::ZeroRotator, FVector::ZeroVector, Scale);
		TestTrue(TEXT("Valid brush"), ValidateBrush(Brush, Transform));
		TArray<FColor> Colors;
		Colors.Init(FColor::Black, Geometry.Positions.Num());
		const auto Result = EvaluateBrush(Geometry, Transform, &Brush, FVertexPaintSettings{}, Colors);
		TestEqual(TEXT("Changed count"), Result.Changed, Expected.Num());
		for (int32 Index = 0; Index < Colors.Num(); ++Index)
		{
			TestEqual(FString::Printf(TEXT("Shape %d, vertex %d"), int32(Brush.Shape), Index), Colors[Index],
			          Expected.Contains(Index) ? FColor::White : FColor::Black);
		}
	};
	const FVector Origin = FVector::ZeroVector;
	const FVector Unit = FVector::OneVector;
	Check(FLibrary::MakeSphereBrush(Origin, 1.f), Unit, {0, 1});
	Check(FLibrary::MakePointBrush(Origin, 4.f), Unit, {0});
	Check(FLibrary::MakeBoxBrush(Origin, FVector(2.5, 0.5, 0.5), FRotator(0, 90, 0)), Unit, {2});
	Check(FLibrary::MakeCylinderBrush(Origin, 1.f, 3.f, FRotator::ZeroRotator), Unit, {0, 1, 3, 4});
	Check(FLibrary::MakeCapsuleBrush(Origin, 1.f, 3.f, FRotator::ZeroRotator), Unit, {0, 1, 3});
	Check(FLibrary::MakeCapsuleBrush(Origin, 0.5f, 3.f, FRotator(90, 0, 0)), Unit, {0, 1});
	Check(FLibrary::MakeSphereBrush(Origin, 1.5f), FVector(3, 0.5, 2), {2});
	Check(FLibrary::MakeSphereBrush(FVector(-2, 0, 0), 0.5f), FVector(-2, 1, 1), {0});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRVPBrushNormalFilter, "RuntimeVertexPaint.Brush.NormalFilter",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::ServerContext | EAutomationTestFlags::ProductFilter)

bool FRVPBrushNormalFilter::RunTest(const FString& Parameters)
{
	using namespace UE::VertexPaint;
	FStaticMeshLODResources LOD(false);
	Tests::InitLOD(LOD, {FVector3f::ZeroVector, FVector3f::ZeroVector});
	LOD.VertexBuffers.StaticMeshVertexBuffer.SetVertexTangents(1, FVector3f(1, 0, 0), FVector3f(0, -1, 0),
	                                                           FVector3f(0, 0, -1));
	const FVertexPaintGeometry Geometry(LOD);
	FVertexPaintBrush Brush;
	Brush.bUseNormalFilter = true;
	Brush.ReferenceNormalWorld = FVector::UpVector;
	Brush.MaxNormalAngleDegrees = 30.f;
	TArray<FColor> Colors{FColor::Black, FColor::Black};
	const auto Result = EvaluateBrush(Geometry, FTransform::Identity, &Brush, FVertexPaintSettings{}, Colors);
	TestEqual(TEXT("Eligible"), Result.Eligible, 1);
	TestEqual(TEXT("Front"), Colors[0], FColor::White);
	TestEqual(TEXT("Back"), Colors[1], FColor::Black);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRVPBrushInvalidInput, "RuntimeVertexPaint.Brush.InvalidInput",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::ServerContext | EAutomationTestFlags::ProductFilter)

bool FRVPBrushInvalidInput::RunTest(const FString& Parameters)
{
	using UE::VertexPaint::ValidateBrush;
	FVertexPaintBrush Brush;
	for (float Radius : {0.f, -1.f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()})
	{
		Brush.Radius = Radius;
		TestFalse(TEXT("Invalid radius"), ValidateBrush(Brush, FTransform::Identity));
	}
	Brush = URuntimeVertexPaintLibrary::MakeCapsuleBrush(FVector::ZeroVector, 3.f, 2.f, FRotator::ZeroRotator);
	TestFalse(TEXT("Short capsule"), ValidateBrush(Brush, FTransform::Identity));
	Brush.HalfHeight = 3.f;
	TestTrue(TEXT("Spherical capsule"), ValidateBrush(Brush, FTransform::Identity));
	Brush.bUseNormalFilter = true;
	Brush.ReferenceNormalWorld = FVector::ZeroVector;
	TestFalse(TEXT("Missing normal"), ValidateBrush(Brush, FTransform::Identity));
	Brush = URuntimeVertexPaintLibrary::MakeBoxBrush(FVector::ZeroVector, FVector(1, 0, 1), FRotator::ZeroRotator);
	TestFalse(TEXT("Flat box"), ValidateBrush(Brush, FTransform::Identity));
	FTransform Singular = FTransform::Identity;
	Singular.SetScale3D(FVector(1, 1, 0));
	TestFalse(TEXT("Singular transform"), ValidateBrush(FVertexPaintBrush{}, Singular));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
