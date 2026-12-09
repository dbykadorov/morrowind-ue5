#pragma once

#include "CoreMinimal.h"
#include "Data/MwCachePaths.h"
#include "Data/MwScene.h"
#include "Game/MwGameInstance.h"
#include "GameFramework/GameModeBase.h"
#include "World/MwSuspendedActor.h"
#include "MwGameMode.generated.h"

class AMwHUD;
class AMwWalkPawn;
class APostProcessVolume;

// One game mode for both maps. Reads the scene of the cache and picks the start: the travel target of the game
// instance, else -MWStart, else the scene's player start. The island map loads the ring of cells around it, the
// interior map one interior; a target of the other map opens that map. Starts the flight when the cells are built.
UCLASS()
class AMwGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AMwGameMode();

	virtual void StartPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	/* Runtime step 40: the New Game button of the start screen calls this. The screen never built a cell, so the
	 world starts the way it starts when no screen is shown at all. */
	void StartWorld();
	bool IsSceneReady() const { return bSceneReady; }
	bool IsOneWorldEnabled() const;
	bool BeginOneWorldInterior(const FMwTravelTarget& Destination);
	bool IsEnteringOneWorldInterior() const { return OneWorldEntry.IsSet() || OneWorldRevealAt > 0.0 || bOneWorldLanding; }
	bool IsOneWorldInterior() const { return bOneWorldInterior; }
	// False until StartPlay has read the scene; GetScene() is empty until then.
	bool HasScene() const { return Scene.Cells.Num() > 0; }
	const FMwSceneDesc& GetScene() const { return Scene; }
	// Runtime step 43: the cell this map was opened for (the travel window asks whether it is an interior).
	const FMwTravelTarget& CellTarget() const { return Target; }
	void SetFlying(bool bFly);
	bool IsFlying() const;
	static TOptional<double> MwWaterLevelZ(bool bInterior, TOptional<double> InteriorWaterZ);


private:
	// The start target: what the game instance carries, -MWStart on the first map, or the scene's player start.
	FMwTravelTarget PickTarget();
	// The scene description of the run, read before the screen and before the cells; false with the reason in Fail.
	bool ReadScene(const FMwCachePaths& Paths);
	// The cells around the start are resolved, built or failed: start the flight, or show the error if none was built.
	void Finish();
	void FinishExterior();
	void FinishInterior();
	void PlacePawn(const FVector& Location, double Yaw);
	// The pawn at the target's position and rotation (a travel through a door, the scene start); false without one.
	bool PlaceAtTargetPosition(FVector WorldOffset = FVector::ZeroVector);
	/* Runtime step 44: the grounding of a door arrival with its diagnostics. Grounds the walking pawn (the pawn's
	   own bounded rules) and, with -MWDoorGroundProbe on, logs the floor before and after under ProbeLabel. */
	void GroundDoorArrival(const TCHAR* ProbeLabel, AMwWalkPawn* Walk);
	void Fail(const FString& Text);
	AMwHUD* Hud() const;

	FMwSceneDesc Scene;
	FMwTravelTarget Target;
	TOptional<FMwTravelTarget> OneWorldEntry;
	double OneWorldRevealAt = 0.0;
	// A OneWorld interior or exterior placement waits one tick of MOVE_None before the grounding.
	bool bOneWorldLanding = false;
	bool bOneWorldInterior = false;
	void TickOneWorldEntry();
	bool bOneWorldBuildPending = false;
	FMwInteriorCache OneWorldInteriorCache;
	TOptional<FVector> FreeOneWorldInteriorOffset() const;
	void RememberOneWorldInterior(const FString& File);
	void TrimOneWorldInteriorCacheForPressure();
	void SuspendExteriorEnvironment();
	void RestoreExteriorEnvironment();
	// The exterior actors suspended by SuspendExteriorEnvironment, restored by RestoreExteriorEnvironment.
	TArray<FMwSuspendedActor> SuspendedExteriorActors;
	// The post process volumes of the exterior and their bEnabled, restored by RestoreExteriorEnvironment.
	TArray<TPair<TWeakObjectPtr<APostProcessVolume>, bool>> SuspendedExteriorVolumes;
	// The sun and the fog of the exterior, restored by RestoreExteriorEnvironment.
	TOptional<bool> ExteriorSunShadows;
	TOptional<float> ExteriorFogEnd;
	TOptional<bool> ExteriorVolumetricFog;
	FString CacheRoot;
	// Height of the water of the interior, cm: the tick turns the underwater look on and off.
	TOptional<double> WaterZ;
	bool bUnderwater = false;
	bool bWaiting = false;
	// The frames the loading screen is still held after the cells are ready (mw.UI.LoadingHoldFrames).
	int32 HoldFramesLeft = 0;
	bool bSceneReady = false;
};
