#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Data/MwCellDoc.h"
#include "Data/MwContent.h"
#include "Data/MwDataFiles.h"
#include "Data/MwEnvironment.h"
#include "Data/MwOneWorld.h"
#include "Data/MwScene.h"
#include "Engine/GameInstance.h"
#include "UObject/ObjectKey.h"
#include "MwGameInstance.generated.h"

inline constexpr const TCHAR* MwInteriorMap = TEXT("/Game/World/Interior");
inline constexpr const TCHAR* MwExteriorMap = TEXT("/Game/World/Exterior");

// Where the player goes: an interior by its index file or an island cell; position (Morrowind units) and rotation
// (degrees) of the pawn in the target, or none for the centre of the cell.
struct FMwTravelTarget
{
	EMwCellKind Kind = EMwCellKind::None;
	FString Name;
	FString File;
	FIntPoint Grid = FIntPoint::ZeroValue;
	TOptional<FVector> PosMw;
	TOptional<FVector> RotDeg;
	// Runtime step 44: transient flag, set by UMwGameInstance::Travel for a travel through a door to a target with a
	// position; never saved or configured, overwritten on every ordinary travel.
	bool bDoorArrival = false;
};

// A target by name or grid ("x,y", "x y"); Kind None if the scene has no such cell.
FMwTravelTarget MwTravelTargetFor(const FMwCellIndex& Index, const FString& NameOrGrid);
// The value of -MWStart=<...> (quoted for names with spaces or commas); false without the switch.
bool MwStartArg(const TCHAR* CommandLine, FString& Out);
// The map that holds the target; empty for Kind None.
FString MwTravelMap(const FMwTravelTarget& Target);
// The pawn in an interior without a position: the centre of the bounds of the cell's objects.
FVector MwPawnStartInterior(const FBox& CellBounds);
// Where the pawn stands at a Morrowind position: at eye height above it, cm.
// The fly camera above the feet at a destination, cm.
inline constexpr double MwPawnEyeCm = 120.0;
FVector MwPawnAt(const FVector& PosMw);
// Where a door leads: its interior or the island cell of its destination point, with the door's position and
// rotation; Kind None if the index does not know the interior or the scene has no such island cell.
FMwTravelTarget MwTravelFromDoor(const FMwDoorDesc& Door, const FMwCellIndex& Index);
// The HUD label of a door: the interior's name, the name of the island cell of the destination point, else "x,y";
// "unknown cell" where MwTravelFromDoor finds no destination.
FString MwDoorLabel(const FMwDoorDesc& Door, const FMwCellIndex& Index);
// The pawn on the island without a position: the cell centre, 300 cm above its highest land point, 2000 cm without land.
FVector MwPawnStartExterior(FIntPoint Grid, TOptional<double> LandTopCm);

// State of mw.walk across the map loads of its travels (World/MwDevCommands.cpp).
struct FMwWalkState
{
	// The step of the route being walked (an index into the route table of MwDevCommands.cpp).
	int32 Step = -1;
	bool bQuit = false;
	bool bFailed = false;
	// The map a travel left (null when none is in flight).
	FObjectKey FromWorld;
	// When the step started; the last point the pawn moved from by more than the stuck distance, and when.
	double StepStarted = 0.0;
	FVector ProgressAt = FVector::ZeroVector;
	double ProgressTime = 0.0;
};

// State of mw.door_test across the map loads of its travels (World/MwDevCommands.cpp).
struct FMwDoorTestState
{
	// To the office door on the island, looking at it, through it, looking at the way out, back to the island.
	enum class EStage : uint8 { ToOffice, LookOffice, Entering, LookExit, Leaving };
	EStage Stage = EStage::ToOffice;
	bool bQuit = false;
	bool bFailed = false;
	// The map a travel left (null when none is in flight), when, where the pawn should stand, where it leads.
	FObjectKey FromWorld;
	double Started = 0.0;
	FVector Expected = FVector::ZeroVector;
	FString Label;
	// The door being looked at and the frames spent looking.
	FObjectKey Door;
	int32 Frames = 0;
	double StageStarted = 0.0;
};

// State of mw.crawl across the map loads of its travels (World/MwDevCommands.cpp).
struct FMwCrawlState
{
	// The interiors of the index by original name, alphabetical; the crawl visits Names[Next .. End).
	TArray<FString> Names;
	// The travel target of each name, found at the start (the map a step lands on may have no scene to look it up in).
	TArray<FMwTravelTarget> Targets;
	int32 Next = 0;
	int32 End = 0;
	bool bQuit = false;
	// mw.travel_stress: the same machine over a random list of interiors and island cells, without the cell and
	// floor checks (runtime step 10).
	bool bStress = false;
	// mw.travel_stress delay_ms: leave the new map this long after it opened, ready or not; negative waits for ready.
	double StressDelayMs = -1.0;
	double ArrivedAt = 0.0;
	// mw.travel_stress stall_ms: the render thread sleeps this long right before each travel (the map change must
	// survive a render thread that is slow to release resources).
	double StressStallMs = 0.0;
	// The interior being travelled to; the map the travel left (null while none is in flight) and when it started.
	bool bTravelling = false;
	FString File;
	FObjectKey FromWorld;
	double Started = 0.0;
	// Results of the visited interiors: ms from Travel to ready, cells with failed > 0.
	TArray<double> TimesMs;
	int32 Failed = 0;
	// "<name>: <reason>" of each failed interior.
	TArray<FString> FailedList;
	// Set by the game mode of the map when it cannot build the scene (while a crawl runs it does not exit).
	FString BuildError;
	// The interior is ready and the walking pawn is settling on its floor (the floor check of the crawl).
	bool bSettling = false;
	double SettleStarted = 0.0;
	// The lowest Z (cm) of the interior cell's components
	double CellMinZ = 0.0;
	// The results of the interior, logged when the check ends.
	double PendingMs = 0.0;
	int32 PendingLights = 0;
	int32 PendingDoors = 0;
};

// Lives across map loads: carries the target of a travel to the game mode of the next map.
UCLASS()
class UMwGameInstance : public UGameInstance
{
	GENERATED_BODY()

public:
	virtual void Init() override;
	virtual void Shutdown() override;

	// Set by Travel, taken by the game mode of the map that opens.
	TOptional<FMwTravelTarget> Pending;
	// The game has started once: -MWStart applies to the first map only.
	bool bStarted = false;
	// mw.door_test in progress.
	TOptional<FMwDoorTestState> DoorTest;
	// mw.crawl in progress.
	TOptional<FMwCrawlState> Crawl;
	// mw.walk in progress.
	TOptional<FMwWalkState> Walk;
	// Content built once per process.
	TSharedPtr<const FMwContent> Content;
	FString ContentError;

	// Stores the target and opens its map; a target of Kind None is ignored.
	void Travel(UWorld* World, const FMwTravelTarget& Target, bool bThroughDoor = false, bool bCarryFollowers = false);
	// Build content on first use; returns true if built or already built.
	bool EnsureContent(const TArray<FString>& Files);
	// Data Files and their archives, indexed once per process (textures from Data Files, runtime step 7).
	TSharedPtr<const FMwDataFiles> DataFiles;
	FString DataFilesError;
	bool EnsureDataFiles(const TArray<FString>& DataDirs, const TArray<FString>& Archives);
	// The scene of -MWSceneSource=data, built once per process from the scene file and the content (runtime step 9).
	TSharedPtr<const FMwSceneDesc> SceneData;
	FString SceneError;
	bool EnsureScene(const FString& SceneFile);
	// Game time and weather (runtime step 11), set up once per process from the settings file and the content;
	// time passes every frame on any map.
	FMwEnvironment Environment;
	/* Roadmap stage 9 portion S3 (spec 6.2 point 3): a load travels to the cell the save was made in, and the time
	   and the scripts stand until the cells of that cell are built - the same wait the loading screen of a travel
	   is. BeginLoadPause is called by MwSaveGame::LoadSlot with the world the load was asked in; TickEnvironment
	   clears the flag when the map of the travel says it is ready. */
	void BeginLoadPause(UWorld* World);
	bool LoadPaused() const { return bLoadPause; }
	bool SuppressScriptCellChangeAfterLoad(bool bSceneReady);
	/* Roadmap stage 9 portion S5 (spec 6.4 and 9 point 7): the main menu of the game holds the world still while it
	 is open - the clock, the weather and the scripts do not move. The flag sits next to the one of a load and is
	 cleared when the menu window leaves the stack of the interface (UI/MwUiSubsystem.cpp). The sound of the world
	 needs no flag of its own: every sound the world makes comes out of a script or a step of the player, and both
	 are stopped by the same pause. */
	void BeginMenuPause();
	void EndMenuPause();
	bool MenuPaused() const { return bMenuPause; }
	/* Runtime step 40: the start screen the game shows when a player launches it (UI/MwStartScreen.h). The flag is
	 the question the sound subsystem asks every frame - while the screen is open the title music plays and the
	 world makes no sound of its own - and the question the pawns ask about Esc, which does nothing on the screen.
	 bStartScreenShown is set once per process: a travel to a new game or to a loaded slot opens a fresh game mode
	 on the same map, and that mode must not put the screen back up. */
	bool StartScreenOpen() const { return bStartScreen; }
	void BeginStartScreen() { bStartScreen = true; bScriptPlayerControlsLocked = false; bPendingLoadedScriptCell = false; }
	void EndStartScreen() { bStartScreen = false; }
	bool StartScreenShown() const { return bStartScreenShown; }
	void MarkStartScreenShown() { bStartScreenShown = true; }
	/* A script-controlled temporary lock of the player's own input, for cinematics: while it is set the walking
	   pawn ignores Move, Look, Jump, swim, activate and strike, but the world keeps running - time, weather and
	   scripts are not paused. The flag is transient (never saved) and is cleared on BeginLoadPause and
	   BeginStartScreen; the menu, load and diagnostic console stay usable as a way out. */
	bool ScriptPlayerControlsLocked() const { return bScriptPlayerControlsLocked; }
	void SetScriptPlayerControlsLocked(bool bLocked) { bScriptPlayerControlsLocked = bLocked; }
	/* The one question TickEnvironment and World/MwWorldSubsystem.cpp ask before they move the world this frame. */
	bool WorldStanding() const { return bLoadPause || bMenuPause; }
	/* The ticker of the world clock: the time of the game, the weather and the clock of the journal. Public because
	 the test of the menu pause (Tests/MwMenuTest.cpp) runs it with the flag set and reads the hour back. */
	bool TickEnvironment(float DeltaSeconds);
	// The settings the environment was set up from (the defaults with the owner's Morrowind.ini on top).
	FMwFallback EnvironmentSettings;
	FString EnvironmentError;
	bool EnsureEnvironment(const FString& FallbackFile, const FString& DataDir);

	/* Runtime step 44: the time of a transition through a door, by phase (Data/MwOneWorld.h). Travel starts it, the
	   map that opens marks the end of OpenLevel, the first load summary of the new scene the end of the build, and
	   the loading screen going off the end of the transition; then one "door timing" line is logged and the run is
	   kept for mw.door_timing. */
	FMwDoorTiming DoorTiming;
	bool bDoorTimingActive = false;
	double DoorT0 = 0.0;
	double DoorTMap = 0.0;
	double DoorTBuilt = 0.0;
	TArray<FMwDoorTiming> DoorRuns;
	void DoorTimingBuilt(double WallMs, double GameThreadMs);
	void DoorTimingShown();

private:
	FDelegateHandle PreLoadMapHandle;
	FDelegateHandle PostLoadMapHandle;
	FTSTicker::FDelegateHandle EnvironmentTicker;
	bool bLoadPause = false;
	bool bPendingLoadedScriptCell = false;
	FObjectKey LoadPauseWorld;
	bool bMenuPause = false;
	bool bStartScreen = false;
	bool bStartScreenShown = false;
	bool bScriptPlayerControlsLocked = false;
};
