// Copyright (c) Morrowind Contributors. See LICENSE.

#pragma once

#include "CoreMinimal.h"
#include "Math/Vector.h"
#include "World/MwScriptRunner.h"

/* The frame model of step 25: the object scripts and the global scripts run frame by frame, the way
   `World::update` of mwworld_worldimp.cpp runs `GlobalScripts::run` (mwscript_globalscripts.cpp:185-196) and
   the local scripts of the references of the active cells. The reference is the frame model of
   tools/tes3tool/mwinterp.py (section 4 of docs/design/2026-10-23-runtime-step25-object-scripts-design.md),
   and the names of decision 5 are run by World/MwScriptFrame.cpp through MwScriptRunner::FInterpreter.

   Nothing here knows about UObjects or about a game: the world is the interface below, and the tests hand a
   fake one (Tests/MwScriptFakeWorld.h) that mirrors mwinterp.World and writes the same action log with
   `frame=<n>` after the kind. The real world - the references of the active cells of the loaded game - comes
   in portion 3 of the step.

   The frame names are installed only when the interpreter is given a frame world
   (`FInterpreter::SetFrameWorld`), exactly as mwinterp.py installs them only on a `World` with
   `frame_model=True`: the result-script comparison of step 24 is frozen, and 83 result scripts of
   Morrowind.esm call `StartScript`. */

namespace MwScriptFrame
{
	// --------------------------------------------------------------------------- the references

	/* One reference of a frame world: MWWorld::Ptr with its RefData. The position and the angles are the units
	   and the degrees of ESM::Position, as the DATA subrecord of the reference holds them. */
	struct FFrameRef
	{
		FString BaseId;
		// The name the log and the explicit references use: the base id when not given (World::searchPtr).
		FString RefId;
		FString Cell;
		// The SCPT of the reference (CellRef::mScript).
		FString Script;
		FVector Pos = FVector::ZeroVector;
		FVector Rot = FVector::ZeroVector;
		// The position and angles of the cell record: GetStartingPos, GetStartingAngle.
		FVector StartPos = FVector::ZeroVector;
		FVector StartRot = FVector::ZeroVector;
		// RefData::mEnabled, turned over by Disable / Enable.
		bool bDisabled = false;
		/* The three flags of RefData (mwworld_refdata.cpp:15-19): the activation the player gave and the
		   script has not read, the suppression of the default action, and the buffered activation. */
		bool bOnActivate = false;
		bool bActivateSuppressed = false;
		bool bActivationBuffered = false;
		// The locals of its script (RefData::mLocals), made once and kept between the frames.
		MwScriptRunner::FScriptInstance Instance;
		/* The combat death of the reference (runtime combat): the number the loader gave the reference in its
		   cell and the key of that cell, which UMwWorldState::ConsumeActorCombatDeath keys its pending death
		   notification by. The cell key is the interior file inside (AMwCell::CellKey), not the interior name:
		   the colliders and the state record are keyed by the file. */
		uint32 CombatRefNum = 0;
		FString CombatCellKey;

		// RefData::activate (266-277): with suppression on the activation goes to the script.
		bool Activate();
		// RefData::onActivate (279-284): the flag, read once; reading it suppresses the default action.
		bool ReadOnActivate();
		// RefData::activateByScript (259-264): the activation the script asked for with Activate.
		bool ActivateByScript();
	};

	/* One global script: MWScript::GlobalScriptDesc of mwscript_globalscripts.hpp. The locals live here, not
	   on a reference, and `bRunning` is what `StopScript` clears: the description and its locals stay
	   (mwscript_globalscripts.cpp:167-173), so `StartScript` starts the same locals up again. */
	struct FGlobalScriptDesc
	{
		FString Name;
		// The reference StartScript was called on; "" is the player.
		FString Target;
		bool bRunning = true;
		MwScriptRunner::FScriptInstance Instance;
	};

	// --------------------------------------------------------------------------- the world

	/* What the frame model adds to MwScriptRunner::IWorld: the clock and the events of the frame, the
	   references with their script instances, the sounds of a reference, the global scripts, the SCPT records
	   of the world, and the deterministic roll of `Random`. */
	class IFrameWorld : public MwScriptRunner::IWorld
	{
	public:
		// -- the frame

		// The frame being run; -1 before the first one.
		virtual int32 FrameNumber() const = 0;
		// GetSecondsPassed: the duration of the frame in seconds (getFrameDuration).
		virtual double FrameDuration() const = 0;
		// MenuMode: an interface window is open (WindowManager::isGuiMode).
		virtual bool MenuMode() const = 0;
		// CellChanged: the player changed cell during this frame (World::hasCellChanged).
		virtual bool CellChanged() const = 0;
		virtual const TOptional<FString>& GetPCCellName() const = 0;

		// -- the references

		/* The references whose scripts run this frame, in the order they were added to the world, limited to
		   the active cells (World::getActiveCells; the model cannot see OpenMW's own order). */
		virtual void ActiveRefs(TArray<FFrameRef*>& OutRefs) = 0;
		// A reference by its own name, else by its base id; null when the world has no such thing.
		virtual FFrameRef* FindRef(const FString& Name) = 0;
		/* The angle a script gave the reference (`Rotate` / `SetAngle`, Transformation namespace, extensions0.cpp:
		   550, 562). The model of portion 2 keeps the three degrees of ESM::Position::rot and adds the number the
		   script wrote, which is what mwinterp.py does and what the comparisons of portion 2 are frozen on; a game
		   world multiplies the argument of `Rotate` by the frame time - OpenMW's OpRotate turns the reference by
		   `value * duration` degrees, degrees per second - and moves the built component with it. */
		virtual void ApplyRotate(FFrameRef& Ref, int32 Axis, double Angle) { Ref.Rot[Axis] += Angle; }
		virtual void ApplySetAngle(FFrameRef& Ref, int32 Axis, double Angle) { Ref.Rot[Axis] = Angle; }
		/* The distance of two references, the player for "player" (OpGetDistance). False when the world does
		   not know one of them - the caller writes `unknown_reference`. */
		virtual bool DistanceFrom(const FString& Ref, const FString& Other, double& OutDistance, const FFrameRef* PlacedRef) const = 0;

		// -- the sounds of a reference (step 12's system, seen from a script)

		// SoundManager::getSoundPlaying (soundmanagerimp.cpp:705-715).
		virtual bool SoundPlaying(const FString& Ref, const FString& Sound) const = 0;
		// Writes `sound_play`; a loop sound becomes one the reference is playing.
		virtual void PlaySound(const FString& Ref, const FString& Sound, bool bLoop,
							   double Volume, double Pitch) = 0;
		virtual void StopSound(const FString& Ref, const FString& Sound) = 0;

		/* `Say <file>, <text>` (Sound namespace, extensions0.cpp:365): the model only writes the entry, which is
		   what the sound system and the dialogue window are given; a world that has both plays the voice file at the
		   actor (SoundManager::say, soundmanagerimp.cpp:359-377) and shows the text. */
		virtual void SayAt(const FString& Ref, const FString& File, const FString& Text) {}

		/* `SayDone` (soundmanagerimp.cpp:406-416): true when the actor is not saying any more. The model has nothing
		   saying and answers the neutral 1 of decision 4; a world that plays the voice answers from what plays. */
		virtual bool WantsSayDone(const FString& Ref) const { return false; }
		virtual int32 SayDone(const FString& Ref) const { return 1; }

		/* The default action a script asked for with `Activate` (OpActivate, mwscript_miscextensions.cpp:276-288:
		   `if (ptr.getRefData().activateByScript() || ptr.getContainerStore()) context.executeActivation(...)`,
		   which runs `getClass().activate(ptr, player)`). The `activate_default` entry is written either way; a
		   world that can really open the door or take the item overrides this and runs the action of its own
		   activation code. The frame tests and the model of portion 2 leave it empty. */
		virtual void ActivateRequested(const FString& Ref) {}

		/* `ForceGreeting` (OpForceGreeting, mwscript_aiextensions.cpp): the actor the script runs on greets the
		   player. The model has no AI packages and no greeting of its own, so the default does nothing; the game
		   world queues the reference and the loader opens the greeting after the frame. */
		virtual void ForceGreetingRequested(const FString& Ref) {}

		/* `OnDeath` (OpOnDeath, mwscript_statsextensions.cpp): the pending combat death of the reference, read
		   and cleared - true exactly once per killing hit, false afterwards. The game world forwards this to
		   UMwWorldState::ConsumeActorCombatDeath; a world without combat deaths leaves it false. */
		virtual bool ConsumeActorDeath(const FFrameRef& Ref) { return false; }
		virtual bool PlayActorGroup(const FString& Ref, const FString& Group) { return false; }

		/* `aiwander` (OpAiWander, mwscript_aiextensions.cpp): clears the current AI package of the reference.
		   The model has no packages, so the default does nothing; the game world clears the follow package
		   and returns true. */
		virtual bool ClearFollowPackage(const FString& Ref) { return false; }
		/* `GetAiPackageDone` / `GetActivePackage` (mwscript_aiextensions.cpp): whether the reference has a
		   current AI package and whether it is done. The model has no packages; the game world answers from
		   the follow package and returns true. */
		virtual bool FollowPackageDone(const FString& Ref, bool& bDone) { return false; }

		/* `HitOnMe` (OpHitOnMe, mwscript_statsextensions.cpp): true exactly once per hit of the weapon named in
		   the argument - the last-hit item of the reference, read and cleared. The game world forwards this to
		   UMwWorldState::ConsumeActorCombatHit; a world without combat leaves it false. */
		virtual bool ConsumeActorHit(const FFrameRef& Ref, const FString& WeaponId) { return false; }

		/* The stat of one placed reference (runtime combat): GetHealth, SetStrength, ModCurrentFatigue... over
		   the stats the combat of the game keeps for that very reference - the cell key, the reference number
		   and the base id of `Ref` - so a local script of a hit actor reads and changes what the hit changed.
		   The game world forwards this to UMwWorldState::ScriptPlacedActorStat; a world without per-reference
		   stats answers false and the interpreter falls back to the World-level GetActorStat / ChangeActorStat. */
		virtual bool PlacedActorStat(const FFrameRef& Ref, const FString& Stat, EMwStatOp Op, float Input,
									 float& Out) { return false; }

		// -- the global scripts (MWScript::GlobalScripts)

		virtual bool HasScriptRecord(const FString& Name) const = 0;
		// GlobalScripts::addScript (138-165); writes `start_script` with known=0 for a name with no record.
		virtual void StartScript(const FString& Name, const FString& Target) = 0;
		// GlobalScripts::removeScript (167-173); writes `stop_script`.
		virtual void StopScript(const FString& Name) = 0;
		// GlobalScripts::isRunning (175-183).
		virtual bool ScriptRunning(const FString& Name) const = 0;
		/* The scripts in the order `GlobalScripts::run` walks them: the byte order of the lower-cased name,
		   which is the order of its std::map (mwscript_globalscripts.hpp:53) - not the order they started in. */
		virtual void GlobalScriptList(TArray<FGlobalScriptDesc*>& OutDescs) = 0;

		// -- the SCPT records of the world

		/* The parsed body of one script, parsed once and kept (ScriptManager::compile). False when the world
		   has no such record; OutParseError is the cause the reference reports for it. */
		virtual bool ScriptTree(const FString& Name, TArray<TSharedPtr<MwScript::FNode>>& OutBody,
								FString& OutParseError) = 0;
		// The locals of a fresh instance of that script (GlobalScriptDesc::mLocals.configure).
		virtual MwScriptRunner::FScriptInstance NewInstance(const FString& Name) = 0;

		// -- Random (OpRandom, mwscript_miscextensions.cpp:103-119)

		virtual int64 Roll(int64 Limit) = 0;

		/* The "once" rule of decision 4: true the first time a name is asked for, false afterwards. The
		   counter of the report still counts every use. */
		virtual bool NoteUnsupportedOnce(const FString& Name) = 0;
	};

	// --------------------------------------------------------------------------- the frame

	// What one instance of one script did in one frame.
	struct FScriptRun
	{
		FString Script;
		FString Self;
		bool bParsed = false;
		bool bCompleted = false;
		bool bReturned = false;
		int32 Steps = 0;
		TMap<FString, int32> Unsupported;
		TArray<FString> Errors;
	};

	// What one frame did: the global scripts, then the local ones.
	struct FFrameReport
	{
		int32 Frame = 0;
		TArray<FScriptRun> Global;
		TArray<FScriptRun> Local;
		int32 Steps = 0;
		TMap<FString, int32> Unsupported;
		TArray<FString> Errors;
	};

	/* One instance for one frame: from the start of the body to its end or to `return`. `Instance` is the
	   locals of the reference or of the global script; it is filled in when it has not been made yet, and the
	   values the script wrote stay in it. */
	/* `SelfFrameRef` is the frame reference the script runs on, when the run is a local script of a reference:
	   `OnDeath` reads the pending combat death of that very reference, not of whatever name resolves to. Null
	   for a global script and for the result-script runs, which have no frame reference. */
	FScriptRun RunScript(IFrameWorld& World, const FString& Name, MwScriptRunner::FScriptInstance& Instance,
						 const FString& SelfRef, int32 MaxSteps = MwScriptRunner::DefaultMaxSteps,
						 const FFrameRef* SelfFrameRef = nullptr);

	/* The scripts of one frame: the global scripts in the order of OpenMW's map, then the local scripts of
	   the references of the active cells. A global script whose run fails is not run again - ScriptManager::run
	   returns false and GlobalScripts::run clears mRunning. */
	FFrameReport RunFrame(IFrameWorld& World, int32 MaxSteps = MwScriptRunner::DefaultMaxSteps);

	/* The deterministic roll of `World.roll` of mwinterp.py: a 64-bit linear congruential step (Knuth's
	   multiplier) and the high bits of the new state modulo the limit. OpenMW draws from its own PRNG, whose
	   state no two runs agree on, so the reference fixes one and the C++ copies the constants. */
	int64 RollNext(uint64& State, int64 Limit);

	// The state `World.rng_state` starts at.
	uint64 RollSeed();

	// The neutral answers of decision 4: SayDone 1, GetAiPackageDone 1, Xbox 0 (as OpenMW itself pushes it).
	const TMap<FString, int32>& NeutralAnswers();
}
