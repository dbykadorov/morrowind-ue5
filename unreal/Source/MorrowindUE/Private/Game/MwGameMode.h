#pragma once

#include "CoreMinimal.h"
#include "Data/MwCachePaths.h"
#include "Data/MwScene.h"
#include "Game/MwGameInstance.h"
#include "GameFramework/GameModeBase.h"
#include "MwGameMode.generated.h"

class AMwHUD;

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
	bool PlaceAtTargetPosition();
	void Fail(const FString& Text);
	AMwHUD* Hud() const;

	FMwSceneDesc Scene;
	FMwTravelTarget Target;
	FString CacheRoot;
	// Height of the water of the interior, cm: the tick turns the underwater look on and off.
	TOptional<double> WaterZ;
	bool bUnderwater = false;
	bool bWaiting = false;
	// The frames the loading screen is still held after the cells are ready (mw.UI.LoadingHoldFrames).
	int32 HoldFramesLeft = 0;
	bool bSceneReady = false;
};
