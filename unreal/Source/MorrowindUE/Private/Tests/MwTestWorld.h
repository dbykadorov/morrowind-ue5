#pragma once

#include "Async/TaskGraphInterfaces.h"
#include "Engine/Engine.h"
#include "Engine/World.h"

// What the engine loop does between frames and a test loop does not: game-thread tasks run, among them the end of an
// asynchronous collision cook (UBodySetup::CreatePhysicsMeshesAsync).
inline void MwProcessGameThreadTasks()
{
	FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
}

// A game world for a test: Chaos cooks collision at runtime only for meshes of a game world.
struct FMwTestWorld
{
	UWorld* World = nullptr;

	FMwTestWorld()
	{
		World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("MwTestWorld"));
		FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
		Context.SetCurrentWorld(World);
		World->InitializeActorsForPlay(FURL());
		World->BeginPlay();
	}

	~FMwTestWorld()
	{
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	}
};
