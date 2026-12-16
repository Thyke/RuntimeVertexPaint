// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/StaticMeshComponent.h"
#include "Containers/Array.h"
#include "Engine/StaticMesh.h"
#include "Math/Color.h"
#include "Math/Vector.h"
#include "Misc/AutomationTest.h"
#include "Rendering/PositionVertexBuffer.h"
#include "RuntimeVertexPaintLibrary.h"
#include "RuntimeVertexPaintSubsystem.h"
#include "RuntimeVertexPaintTypes.h"
#include "StaticMeshResources.h"
#include "Tests/VertexPaintTestWorld.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRVPHistoryStrokesAndTransactions, "RuntimeVertexPaint.History.StrokesAndTransactions",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::ServerContext | EAutomationTestFlags::ProductFilter)

bool FRVPHistoryStrokesAndTransactions::RunTest(const FString& Parameters)
{
	using FLibrary = URuntimeVertexPaintLibrary;
	using EResult = EVertexPaintResult;
	UE::VertexPaint::Tests::FPaintWorld Fixture;
	if (!TestTrue(TEXT("Create paint world"), Fixture.Init()))
	{
		return false;
	}
	auto* Target = Fixture.Target;
	auto Stroke = [&](FVector Center, FLinearColor Color)
	{
		FVertexPaintRequest Request;
		Request.Brush = FLibrary::MakePointBrush(Center, 1.f);
		Request.Settings.Color = Color;
		TestEqual(TEXT("Point stroke"), FLibrary::PaintVertexColors(Target, Request).ChangedVertices, 1);
	};
	auto CheckColors = [&](FColor First, FColor Second)
	{
		TArray<FColor> Colors;
		TestTrue(TEXT("Read CPU colors"), FLibrary::GetAllVertexColors(Target, 0, Colors) == EResult::Success);
		TestTrue(TEXT("Expected image"), Colors == TArray<FColor>{First, Second, FColor::White});
	};
	const FVector Origin = FVector::ZeroVector;
	Stroke(Origin, FLinearColor::Red);
	TestTrue(TEXT("Undo first stroke"), FLibrary::UndoPaint(Target).Result == EResult::Success);
	CheckColors(FColor::White, FColor::White);
	TestTrue(TEXT("Redo first stroke"), FLibrary::RedoPaint(Target).Result == EResult::Success);
	CheckColors(FColor::Red, FColor::White);

	TestTrue(TEXT("Begin"), FLibrary::BeginPaintTransaction(Target));
	TestFalse(TEXT("No nested transaction"), FLibrary::BeginPaintTransaction(Target));
	Stroke(Origin, FLinearColor::Green);
	Stroke(FVector(10, 0, 0), FLinearColor::Red);
	Stroke(Origin, FLinearColor::Blue);
	TestFalse(TEXT("No undo while open"), FLibrary::CanUndoPaint(Target));
	TestTrue(TEXT("End"), FLibrary::EndPaintTransaction(Target));
	CheckColors(FColor::Blue, FColor::Red);
	TestTrue(TEXT("Undo group"), FLibrary::UndoPaint(Target).Result == EResult::Success);
	CheckColors(FColor::Red, FColor::White);
	TestTrue(TEXT("Redo group"), FLibrary::RedoPaint(Target).Result == EResult::Success);
	CheckColors(FColor::Blue, FColor::Red);
	TestTrue(TEXT("Undo before branching"), FLibrary::UndoPaint(Target).Result == EResult::Success);
	TestTrue(TEXT("Redo available"), FLibrary::CanRedoPaint(Target));
	Stroke(Origin, FLinearColor::Black);
	TestFalse(TEXT("New edit discards redo"), FLibrary::CanRedoPaint(Target));
	CheckColors(FColor::Black, FColor::White);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRVPHistoryBudgetAndGeometry, "RuntimeVertexPaint.History.BudgetAndGeometry",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::ServerContext | EAutomationTestFlags::ProductFilter)

bool FRVPHistoryBudgetAndGeometry::RunTest(const FString& Parameters)
{
	using EResult = EVertexPaintResult;
	UE::VertexPaint::Tests::FPaintWorld Fixture;
	if (!TestTrue(TEXT("Create paint world"), Fixture.Init()))
	{
		return false;
	}
	auto* System = Fixture.System;
	auto* Target = Fixture.Target;
	FVertexPaintRequest Request;
	Request.Settings.Color = FLinearColor::Red;
	Request.Brush.Falloff = EVertexPaintFalloff::Hard;
	TestEqual(TEXT("First stroke"), System->Paint(Target, Request).ChangedVertices, 3);
	TestTrue(TEXT("Undo saved"), System->CanUndoPaint(Target));
	System->SetUndoMemoryBudgetBytes(0);
	TestFalse(TEXT("Evicted"), System->CanUndoPaint(Target));
	System->SetUndoMemoryBudgetBytes(1024 * 1024);
	Request.Settings.Color = FLinearColor::Blue;
	TestEqual(TEXT("Second stroke"), System->Paint(Target, Request).ChangedVertices, 3);
	auto& Positions = Fixture.Mesh->GetRenderData()->LODResources[0].VertexBuffers.PositionVertexBuffer;
	Positions.VertexPosition(0).X = 1.f;
	TestTrue(TEXT("Same count, new positions"), System->UndoPaint(Target).Result == EResult::GeometryChanged);
	TestTrue(TEXT("Failed undo retained"), System->CanUndoPaint(Target));
	TestFalse(TEXT("Failed undo did not advance"), System->CanRedoPaint(Target));
	Positions.VertexPosition(0).X = 0.f;
	TestTrue(TEXT("Restore geometry, retry"), System->UndoPaint(Target).Result == EResult::Success);
	TestFalse(TEXT("Older step still evicted"), System->CanUndoPaint(Target));
	TestTrue(TEXT("Redo retained"), System->CanRedoPaint(Target));
	System->SetUndoMemoryBudgetBytes(0);
	TestFalse(TEXT("Redo also evicted"), System->CanRedoPaint(Target));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
