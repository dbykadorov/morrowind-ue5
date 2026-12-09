#pragma once

#include "CoreMinimal.h"

class AActor;
class UActorComponent;
class USceneComponent;

// A snapshot of one actor: what it was before it was suspended, and what was done to it.
struct FMwSuspendedActor
{
	void Suspend(AActor& InActor, bool bHideSceneComponents = false);
	void Restore();

private:
	struct FSceneComponentVisibility
	{
		TWeakObjectPtr<USceneComponent> Component;
		bool bVisible = true;
	};

	TWeakObjectPtr<AActor> Actor;
	bool bHasSnapshot = false;
	bool bOriginalHidden = false;
	bool bOriginalCollision = true;
	bool bOriginalTick = false;
	// The components that ticked when the actor was suspended.
	TArray<TWeakObjectPtr<UActorComponent>> TickComponents;
	// The scene components and their visibility when the actor was suspended.
	TArray<FSceneComponentVisibility> SceneComponents;
};
