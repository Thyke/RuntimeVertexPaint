// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/StaticMeshComponent.h"
#include "Containers/Array.h"
#include "Engine/EngineBaseTypes.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "Logging/LogVerbosity.h"
#include "Math/Color.h"
#include "Math/Vector.h"
#include "Misc/AutomationTest.h"
#include "RuntimeVertexPaintLibrary.h"
#include "RuntimeVertexPaintReplicationComponent.h"
#include "RuntimeVertexPaintTypes.h"
#include "Tests/VertexPaintTestWorld.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

namespace UE::VertexPaint::Tests
{
// Inspect the actual replicated properties without exposing test hooks in the runtime component.
template <typename T> static T* FindList(URuntimeVertexPaintReplicationComponent* Component, const TCHAR* Name)
{
	const auto* Property = FindFProperty<FStructProperty>(Component->GetClass(), Name);
	return Property && Property->Struct == T::StaticStruct() ? Property->ContainerPtrToValuePtr<T>(Component) : nullptr;
}
} // namespace UE::VertexPaint::Tests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRVPReplicationJournalAndReplay, "RuntimeVertexPaint.Replication.JournalAndReplay",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::ServerContext | EAutomationTestFlags::ProductFilter)

bool FRVPReplicationJournalAndReplay::RunTest(const FString& Parameters)
{
	using namespace UE::VertexPaint::Tests;
	using FLibrary = URuntimeVertexPaintLibrary;
	using EResult = EVertexPaintResult;
	FPaintWorld Fixture;
	if (!TestTrue(TEXT("Create paint world"), Fixture.Init()))
	{
		return false;
	}
	auto* Target = Fixture.Target;
	auto* Net = NewObject<URuntimeVertexPaintReplicationComponent>(Fixture.Owner);
	Net->RegisterComponent();
	auto* Journal = FindList<FVertexPaintReplicatedOpList>(Net, TEXT("OpList"));
	if (!TestNotNull(TEXT("Journal"), Journal) || !TestTrue(TEXT("Registered for replay"), Net->IsRegistered()))
	{
		return false;
	}
	auto& Ops = Journal->Items;
	FVertexPaintRequest Stroke;
	Stroke.Brush = FLibrary::MakePointBrush(FVector::ZeroVector, 1.f);
	Stroke.Settings.Color = FLinearColor::Red;
	TestTrue(TEXT("First stroke"), Net->PaintReplicated(Target, Stroke).Result == EResult::Success);
	Stroke.Settings.Color = FLinearColor::Green;
	TestTrue(TEXT("Second stroke"), Net->PaintReplicated(Target, Stroke).Result == EResult::Success);
	if (!TestEqual(TEXT("Journal length"), Ops.Num(), 2))
	{
		return false;
	}
	const uint32 Second = Ops[1].SequenceId;
	TestTrue(TEXT("Increasing sequence"), Ops[0].SequenceId > 0 && Ops[0].SequenceId < Second);

	// Simulate out-of-order array delivery. Replay must use sequence numbers, even for overlapping writes.
	TestTrue(TEXT("Reset local image"), FLibrary::ClearVertexColors(Target, {}).Result == EResult::Success);
	Ops.Swap(0, 1);
	Net->TickComponent(0.f, LEVELTICK_All, nullptr);
	FColor Color = FColor::White;
	TestTrue(TEXT("Read replay"), FLibrary::GetVertexColorByIndex(Target, 0, 0, Color) == EResult::Success);
	TestEqual(TEXT("Newest stroke wins"), Color, FColor::Green);
	TestTrue(TEXT("Clear"), Net->ClearReplicated(Target, {}).Result == EResult::Success);
	if (!TestEqual(TEXT("Clear prunes strokes"), Ops.Num(), 1))
	{
		return false;
	}
	TestTrue(TEXT("Clear supersedes both"), Ops[0].OpType == 2 && Ops[0].SequenceId > Second);
	TestTrue(TEXT("Post-clear stroke"), Net->PaintReplicated(Target, Stroke).Result == EResult::Success);
	FVertexPaintSettings Fill;
	Fill.Color = FLinearColor::Blue;
	Fill.BlendMode = EVertexPaintBlendMode::Replace;
	TestTrue(TEXT("Replace"), Net->FillReplicated(Target, Fill, {}).Result == EResult::Success);
	if (!TestEqual(TEXT("Full replace prunes clear and stroke"), Ops.Num(), 1))
	{
		return false;
	}
	TestTrue(TEXT("Only fill remains"), Ops[0].OpType == 1 && Ops[0].Color == FLinearColor::Blue);
	Fill.WriteMask = int32(EVertexPaintChannels::R);
	Fill.Color = FLinearColor::Red;
	TestTrue(TEXT("Masked fill"), Net->FillReplicated(Target, Fill, {}).Result == EResult::Success);
	TestEqual(TEXT("Partial overwrite retains history"), Ops.Num(), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRVPReplicationCompactionAndLimits,
                                 "RuntimeVertexPaint.Replication.CompactionAndLimits",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext |
                                     EAutomationTestFlags::ServerContext | EAutomationTestFlags::ProductFilter)

bool FRVPReplicationCompactionAndLimits::RunTest(const FString& Parameters)
{
	using namespace UE::VertexPaint::Tests;
	using EResult = EVertexPaintResult;
	FPaintWorld Fixture;
	if (!TestTrue(TEXT("Create paint world"), Fixture.Init()))
	{
		return false;
	}
	auto* Target = Fixture.Target;
	auto* Net = NewObject<URuntimeVertexPaintReplicationComponent>(Fixture.Owner);
	auto* Journal = FindList<FVertexPaintReplicatedOpList>(Net, TEXT("OpList"));
	auto* Baselines = FindList<FVertexPaintReplicatedSnapshotList>(Net, TEXT("SnapshotList"));
	if (!TestNotNull(TEXT("Journal"), Journal) || !TestNotNull(TEXT("Baselines"), Baselines))
	{
		return false;
	}
	Net->MaxOpsBeforeCompaction = 1;
	FVertexPaintRequest Stroke;
	Stroke.Brush = URuntimeVertexPaintLibrary::MakePointBrush(FVector::ZeroVector, 1.f);
	Stroke.Settings.Color = FLinearColor::Red;
	TestTrue(TEXT("Before threshold"), Net->PaintReplicated(Target, Stroke).Result == EResult::Success);
	TestEqual(TEXT("One operation"), Journal->Items.Num(), 1);
	Stroke.Settings.Color = FLinearColor::Green;
	TestTrue(TEXT("Cross threshold"), Net->PaintReplicated(Target, Stroke).Result == EResult::Success);
	TestEqual(TEXT("Compacted journal"), Journal->Items.Num(), 0);
	if (!TestEqual(TEXT("One baseline"), Baselines->Items.Num(), 1))
	{
		return false;
	}
	FVertexPaintSnapshot Expected;
	TestTrue(TEXT("Capture reference"),
	         URuntimeVertexPaintLibrary::CaptureVertexPaintSnapshot(Target, Expected) == EResult::Success);
	TestTrue(TEXT("Exact compacted bytes"), Baselines->Items[0].Payload.Snapshot.Data == Expected.Data);
	TestTrue(TEXT("First revision"), Baselines->Items[0].SnapshotRevision == 1);
	Stroke.Settings.Color = FLinearColor::Blue;
	TestTrue(TEXT("After baseline"), Net->PaintReplicated(Target, Stroke).Result == EResult::Success);
	if (!TestEqual(TEXT("New journal"), Journal->Items.Num(), 1))
	{
		return false;
	}
	TestTrue(TEXT("References current baseline"), Journal->Items[0].SnapshotRevision == 1);
	Net->MaxReplicatedSnapshotBytes = 1;
	const auto* Limit = IConsoleManager::Get().FindConsoleVariable(TEXT("net.MaxConstructedPartialBunchSizeBytes"));
	const int32 BunchBytes = Limit ? Limit->GetInt() : 65536;
	constexpr int32 PayloadLimit = 16 * 1024 * 1024;
	const bool bTestBunch = BunchBytes > 0 && BunchBytes <= PayloadLimit;
	AddExpectedMessage(TEXT("exceeds the replication budget"), ELogVerbosity::Warning,
	                   EAutomationExpectedMessageFlags::Contains, bTestBunch ? 2 : 1);
	TestTrue(TEXT("Snapshot byte limit"), Net->CompactReplicatedState(Target) == EResult::ReplicationLimitExceeded);

	Net->MaxReplicatedSnapshotBytes = PayloadLimit;
	if (bTestBunch)
	{
		FVertexPaintSnapshot Oversized = Expected;
		Oversized.Data.SetNumZeroed(BunchBytes);
		TestTrue(TEXT("Bunch cap checked before decoding"),
		         Net->ApplySnapshotReplicated(Target, Oversized) == EResult::ReplicationLimitExceeded);
	}
	TestEqual(TEXT("Rejected snapshots preserve journal"), Journal->Items.Num(), 1);
	TestTrue(TEXT("Rejected snapshots preserve baseline"),
	         Baselines->Items.Num() == 1 && Baselines->Items[0].SnapshotRevision == 1 &&
	             Baselines->Items[0].Payload.Snapshot.Data == Expected.Data);
	TestTrue(TEXT("Retry with restored limit"), Net->CompactReplicatedState(Target) == EResult::Success);
	TestTrue(TEXT("Replaces baseline"), Baselines->Items.Num() == 1 && Baselines->Items[0].SnapshotRevision == 2);
	TestEqual(TEXT("Retry consumed journal"), Journal->Items.Num(), 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
