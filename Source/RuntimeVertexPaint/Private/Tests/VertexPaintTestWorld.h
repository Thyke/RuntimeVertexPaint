// Copyright (c) 2025-2026 Faruk Yildirim (Thyke). Licensed under the MIT License.

#if WITH_DEV_AUTOMATION_TESTS

#pragma once

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Engine/WorldInitializationValues.h"
#include "GameFramework/Actor.h"
#include "Math/Vector.h"
#include "RHIFeatureLevel.h"
#include "RuntimeVertexPaintSubsystem.h"
#include "StaticMeshResources.h"
#include "Templates/UniquePtr.h"
#include "Tests/VertexPaintTestGeometry.h"
#include "UObject/UObjectGlobals.h"

namespace UE::VertexPaint::Tests
{
/** A game world with a real paint subsystem. Never tick or register the synthetic mesh for rendering. */
struct FPaintWorld
{
	UWorld* World = nullptr;
	AActor* Owner = nullptr;
	UStaticMeshComponent* Target = nullptr;
	UStaticMesh* Mesh = nullptr;
	URuntimeVertexPaintSubsystem* System = nullptr;

	bool Init()
	{
		UWorld::InitializationValues Options;
		Options.AllowAudioPlayback(false)
		    .CreatePhysicsScene(false)
		    .CreateNavigation(false)
		    .CreateAISystem(false)
		    .ShouldSimulatePhysics(false)
		    .SetTransactional(false)
		    .CreateFXSystem(false);
		World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Options);
		if (!World)
		{
			return false;
		}
		System = World->GetSubsystem<URuntimeVertexPaintSubsystem>();
		Owner = World->SpawnActor<AActor>();
		if (!System || !Owner)
		{
			return false;
		}
		Mesh = NewObject<UStaticMesh>();
		Mesh->SetRenderData(MakeUnique<FStaticMeshRenderData>());
		Mesh->GetRenderData()->AllocateLODResources(1);
		InitLOD(Mesh->GetRenderData()->LODResources[0], {FVector3f(0, 0, 0), FVector3f(10, 0, 0), FVector3f(0, 10, 0)});
		Target = NewObject<UStaticMeshComponent>(Owner);
		return Target->SetStaticMesh(Mesh) && Target->GetWorld() == World;
	}

	~FPaintWorld()
	{
		if (World)
		{
			World->DestroyWorld(false);
		}
	}
};
} // namespace UE::VertexPaint::Tests

#endif // WITH_DEV_AUTOMATION_TESTS
