#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "MwCellStreamer.generated.h"

// Keeps the cells around the player loaded: the ring of mw.Ring.Radius is requested nearest first,
// cells beyond mw.Ring.KeepRadius are unloaded. Counts frames longer than mw.HitchMs.
UCLASS()
class UMwCellStreamer : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	// Starts the ring around StartCell; the ring follows the player's pawn after SetFollowPawn(true).
	void Start(const TArray<FIntPoint>& SceneCells, FIntPoint StartCell);
	void SetFollowPawn(bool bFollow);
	// Moves the ring now (also used by tests and mw.fly).
	void SetCenter(FIntPoint Cell);
	FIntPoint GetCenter() const { return Center; }
	// Frames longer than mw.HitchMs (50 ms) since SetFollowPawn(true).
	int32 GetHitches() const { return Hitches; }

	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

private:
	TSet<FIntPoint> SceneCells;
	FIntPoint Center = FIntPoint::ZeroValue;
	bool bStarted = false;
	bool bFollow = false;
	double LastTick = 0.0;
	int32 Hitches = 0;
	// The collector's delegates of this world (the hitch line says what it did in the frame).
	FDelegateHandle GcPreHandle, GcPostHandle;
};
