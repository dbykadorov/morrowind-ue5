#include "World/MwSuspendedActor.h"

#include "GameFramework/Actor.h"
#include "Components/ActorComponent.h"
#include "Components/SceneComponent.h"

void FMwSuspendedActor::Suspend(AActor& InActor, bool bHideSceneComponents)
{
	// Already recorded: a second Suspend changes nothing.
	if (bHasSnapshot)
	{
		return;
	}
	if (!IsValid(&InActor))
	{
		return;
	}
	Actor = &InActor;
	bOriginalHidden = InActor.IsHidden();
	bOriginalCollision = InActor.GetActorEnableCollision();
	bOriginalTick = InActor.IsActorTickEnabled();
	TickComponents.Reset();
	SceneComponents.Reset();
	for (UActorComponent* Component : InActor.GetComponents())
	{
		if (!IsValid(Component))
		{
			continue;
		}
		if (Component->IsComponentTickEnabled())
		{
			TickComponents.Add(Component);
		}
		if (bHideSceneComponents)
		{
			if (USceneComponent* Scene = Cast<USceneComponent>(Component))
			{
				SceneComponents.Add({ Scene, Scene->IsVisible() });
			}
		}
	}
	bHasSnapshot = true;
	InActor.SetActorHiddenInGame(true);
	InActor.SetActorEnableCollision(false);
	InActor.SetActorTickEnabled(false);
	for (const TWeakObjectPtr<UActorComponent>& Component : TickComponents)
	{
		if (IsValid(Component.Get()))
		{
			Component->SetComponentTickEnabled(false);
		}
	}
	if (bHideSceneComponents)
	{
		for (const FSceneComponentVisibility& Entry : SceneComponents)
		{
			if (IsValid(Entry.Component.Get()))
			{
				Entry.Component->SetVisibility(false, false);
			}
		}
	}
}

void FMwSuspendedActor::Restore()
{
	if (!bHasSnapshot)
	{
		return;
	}
	AActor* ActorPtr = Actor.Get();
	const bool bOriginalHiddenValue = bOriginalHidden;
	const bool bOriginalCollisionValue = bOriginalCollision;
	const bool bOriginalTickValue = bOriginalTick;
	TArray<TWeakObjectPtr<UActorComponent>> Tick = TickComponents;
	TArray<FSceneComponentVisibility> Scenes = SceneComponents;
	// Reset the snapshot first: a destroyed actor or a failure below leaves nothing behind.
	Actor.Reset();
	bHasSnapshot = false;
	bOriginalHidden = false;
	bOriginalCollision = true;
	bOriginalTick = false;
	TickComponents.Reset();
	SceneComponents.Reset();
	if (!IsValid(ActorPtr))
	{
		return;
	}
	ActorPtr->SetActorHiddenInGame(bOriginalHiddenValue);
	ActorPtr->SetActorEnableCollision(bOriginalCollisionValue);
	ActorPtr->SetActorTickEnabled(bOriginalTickValue);
	for (const TWeakObjectPtr<UActorComponent>& Component : Tick)
	{
		if (IsValid(Component.Get()))
		{
			Component->SetComponentTickEnabled(true);
		}
	}
	for (const FSceneComponentVisibility& Entry : Scenes)
	{
		if (IsValid(Entry.Component.Get()))
		{
			Entry.Component->SetVisibility(Entry.bVisible, false);
		}
	}
}
