#pragma once

#include "CoreMinimal.h"
#include "Game/MwDoorLook.h"

class UWorld;

/* Who asked for the activation. `Player` is the Space/E key and mw.activate: the default action goes through
   RefData::activate (mwworld_refdata.cpp:266-277) first, and a reference whose script reads OnActivate keeps the
   action for its own `Activate` (World::activate, mwworld_worldimp.cpp:3831-3841). `Script` is the `Activate` of
   a script: the gate already ran there (OpActivate, mwscript_miscextensions.cpp:287), so the action runs. */
enum class EMwActivateSource : uint8
{
	Player,
	Script,
};

/* Space activates (spec 3 of runtime step 22): the same code for the key of the pawn and for mw.activate.
   - an item: UMwWorldState::Take, which marks the reference taken and puts the item in the inventory of the
     player, and the component goes; the HUD says what OpenMW says (the GMST sNotifyMessage60/61);
   - a container: a locked one answers the lock line of the records as a HUD message; an unlocked one is opened in
     the state of the world and its contents are logged - the window of the container is portion 3;
   - an activator: nothing yet, its OnActivate script is stage 5;
   - a door: what E did until now (MwUseDoor);
   - a person or a creature: nothing yet, dialogue is stage 4.

   Returns true when something was activated. `OutMessage` is the line for the message stack of the HUD, empty
   when there is nothing to say. */
bool MwActivate(UWorld* World, const FMwLookTarget& Target, FString& OutMessage,
				EMwActivateSource Source = EMwActivateSource::Player);
