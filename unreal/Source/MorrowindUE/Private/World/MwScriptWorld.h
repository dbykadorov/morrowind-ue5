// Copyright (c) Morrowind Contributors. See LICENSE.

#pragma once

#include "CoreMinimal.h"
#include "Data/MwDialogue.h"
#include "Data/MwSaveFormat.h"
#include "Game/MwGameInstance.h"
#include "World/MwScriptFrame.h"
#include "World/MwScriptRunner.h"

class UMwWorldState;
struct FMwContent;
struct FMwActorFollow;
class UPrimitiveComponent;
class UInstancedStaticMeshComponent;
class UMwSoundSubsystem;

/* Roadmap stage 9 portion S2 (docs/design/2026-11-17-runtime-step39-save-design.md 6.1 scripts): one running
   global script as the save writes it. GlobalScripts::mScripts lives in the frame world, which is not a cell:
   it survives a change of cell, but not a restart of the process, so the file carries the name, the target
   StartScript named and the values the script left in its locals. */
struct FMwGlobalScriptSave
{
	FString Name;
	// The reference StartScript was called on, lower-cased; "" is the player.
	FString Target;
	// The locals of the script, sorted by name, so two captures of one state are the same text.
	TArray<TPair<FString, double>> Locals;
};

/* One built reference of the game that has a script (runtime step 25 portion 3: what UMwWorldSubsystem
   collects from the components of the cells it holds, for FMwScriptWorld::BeginFrame. The position is in
   Morrowind units and the angles in degrees - the loader turns the component's transform back with
   MwCoords::ToMwPosition and MwCoords::ToMwRotation - because that is the space ESM::Position and the
   scripts' GetDistance / GetAngle live in.

   The script is the SCRI subrecord of the base record (FMwContent::Scripts), or the SCRI of the reference
   itself when a plugin wrote one (FMwEsmRef::Script): OpenMW takes it from the base record
   (`Class::getScript` -> `ref->mBase->mScript`). */
struct FMwScriptRefDesc
{
	// The key of the cell the component stands in ("x,y" outside, the interior name inside).
	FString CellKey;	// The record the reference points at, lower-cased; also its name for a script (World::searchPtr).
	FString BaseId;
	// The reference number of the cell, kept apart from the id so two references of one record stay two.
	uint32 RefNum = 0;
	// The SCPT it runs, lower-cased; empty when the reference has no script and is not listed at all.
	FString Script;
	FVector PosMw = FVector::ZeroVector;
	FVector RotMw = FVector::ZeroVector;
	// Where the cell record put it: GetStartingPos and GetStartingAngle.
	FVector StartPosMw = FVector::ZeroVector;
	FVector StartRotMw = FVector::ZeroVector;
	bool bHasStart = false;
	/* Portion 4: the number the loader gave this reference when it built the list of its cell. It is unique and
	   stays the same while the cell is loaded, so the frame world can keep its frame reference under it instead
	   of building a "cell|refnum" text every frame. */
	uint32 StableId = 0;
	/* Portion 4: the component the cell built for this reference, when it built one - an item, a person, a
	   creature, a door. The loader keeps it, so the frame does not walk the components of the cell again to ask
	   where the reference stands; a component that is gone leaves the place the record wrote. */
	TWeakObjectPtr<UPrimitiveComponent> Live;
	/* Portion 4c: the actor the reference stands on - the cell that built it. The sound system ends a placed sound
	   with its owner (UMwSoundSubsystem::UpdatePlaying), which is what stops the loop of a boat when its cell
	   unloads (SoundManager::stopSound(cell), soundmanagerimp.cpp:664-686). */
	TWeakObjectPtr<AActor> Owner;
	/* Portion 4c: for a reference of shared geometry - a sign, a rock: no component of its own, one instance of a
	   mesh group - the group and the index of that instance, which is what a script's Rotate turns. Found by the
	   record and the place the cell record wrote (AMwCell::FindInstanceAt). */
	TWeakObjectPtr<UInstancedStaticMeshComponent> Group;
	int32 InstanceIndex = INDEX_NONE;
};

/* The clock and the events of one frame, and which cells are active: the loader reads them from the game
   (the pawn, the ring of cells around it, the stack of the interface) and hands them over with the frame. */
struct FMwFrameClock
{
	int32 Frame = 0;
	// GetSecondsPassed: the seconds of this frame.
	double DeltaSeconds = 0.0;
	// MenuMode: a window of the interface stack is open (WindowManager::isGuiMode).
	bool bMenuMode = false;
	// CellChanged: the frame the player's cell changed (World::hasCellChanged).
	bool bCellChanged = false;
	FVector PlayerPosMw = FVector::ZeroVector;
	FString PlayerCell;
	TOptional<FString> PlayerCellName;
	/* The cells whose references run their scripts: the player's cell and its eight neighbours outside, the
	   interior the player is in (World::isCellActive, mwworld_worldimp.cpp:595-598, and the set the same file
	   walks at :709, :794, :1122, :2727). */
	TSet<FString> ActiveCells;
};

/* The world a result script runs against in the game: MwScriptRunner::IWorld over UMwWorldState and the
   content of the load order (roadmap step 24 portion 3). The fake of Tests/MwScriptRunnerTest.cpp mirrors
   mwinterp.World field by field; this one writes the same things the instructions of OpenMW write:

   - the globals are the GLOB records of the load order as UMwWorldState holds them, with the type character
     of the record deciding whether a store truncates (World/MwWorldState.cpp, GlobalVariables::fill);
   - AddItem, RemoveItem and GetItemCount go to the store of the reference: the inventory of the player for
     `player`, and for a person the stacks of UMwWorldState, seeded from the NPCO lines of its NPC_ record.
     A line that names a leveled list is left out and its id is logged, because the lists are not rolled for
     a person yet. What the script changes is the store, never the body: Data/MwEquipment.h dresses the
     person from the record, and no instruction here writes that;
   - an explicit reference the world does not know - neither the player nor an NPC_ record - is logged and
     the instruction does nothing, which is what the reference interpreter does for a name it has no store
     for. The script goes on;
   - ModDisposition and SetDisposition change the **base** disposition of the person and do not clamp it
     (mwmechanics_npcstats.cpp:31-39, mwscript_statsextensions.cpp:699-733);
   - Journal writes an entry only when an INFO of that journal topic holds the index (Journal::addEntry of
     apps/openmw/mwworld/journalimp.cpp:80-115), and then says so the way OpenMW does: the GMST
     sJournalEntry;
   - an item that goes to or comes from the player is announced with the GMST of OpenMW, sNotifyMessage60
     and 61 for an add and 62 and 63 for a removal (mwscript_containerextensions.cpp:158-174, 271-289) -
     the same two pairs the take of runtime step 22 used (Game/MwActivate.cpp).

   The dialogue part - Choice, Goodbye, MessageBox, AddTopic - is what the conversation reads back after the
   run: the buttons, the goodbye, the box and the topic the player now knows.

   Runtime step 25 portion 3: the same class is the **frame world** of the game - the IFrameWorld of
   World/MwScriptFrame.h over the references the loader has built. One instance lives in UMwWorldState for the
   whole run of the game (`UMwWorldState::ScriptFrameWorld`); the loader hands it the clock of the frame and the
   references with a script of the cells it holds, and `MwScriptFrame::RunFrame` runs the global scripts and the
   local scripts of the active cells over it. The dialogue session still makes its own, short-lived instance for
   a result script and never gives it to the interpreter as a frame world, which is what keeps the result-script
   comparison of step 24 frozen. */
class FMwScriptWorld : public MwScriptFrame::IFrameWorld
{
public:
	FMwScriptWorld(UMwWorldState& InState, const FMwContent& InContent, const MwDialogue::FStore* InStore);

	// ------------------------------------------------------------------ IWorld

	void Note(const TCHAR* Kind, const TArray<FString>& Fields) override;
	// The same entry, from a reader that only counts what it saw: the log is mutable, the interface method is not.
	void NoteTo(const TCHAR* Kind, const TArray<FString>& Fields) const;

	bool HasGlobal(const FString& Name) const override;
	bool GetGlobal(const FString& Name, MwScriptRunner::FGlobal& OutGlobal) const override;
	bool SetGlobal(const FString& Name, const MwScriptRunner::FValue& Value) override;

	void AddItem(const FString& Ref, const FString& Item, int64 Count) override;
	void RemoveItem(const FString& Ref, const FString& Item, int64 Count) override;
	int64 CountItem(const FString& Ref, const FString& Item) const override;

	int32 GetDisposition(const FString& Ref) const override;
	// Runtime step 41: the stats of the player (UMwWorldState::MutablePlayerStats) or of an actor
	// (UMwWorldState::ActorStats, and SetActorStats after a change), ruled by MwStats::ScriptStat.
	bool GetActorStat(const FString& Ref, const FString& Stat, EMwStatOp Op, float& Out) override;
	bool ChangeActorStat(const FString& Ref, const FString& Stat, EMwStatOp Op, float Value) override;
	/* Runtime combat: the stat of one placed reference, over the stats UMwWorldState::ScriptPlacedActorStat
	   keeps per cell key, reference number and base id - the very numbers the combat hit wrote. */
	bool PlacedActorStat(const MwScriptFrame::FFrameRef& Ref, const FString& Stat, EMwStatOp Op, float Input,
						 float& Out) override;
	// Runtime step 42: through the interface of the game instance of the state; false without one (tests).
	bool ShowRestMenu() override;
	bool GetPcSleep(bool& bOut) const override;
	// Runtime step 45: the real player input lock through the game instance; false without one (tests).
	bool SetPlayerControlsLocked(bool bLocked) override;
	bool BeginPlayerFollow(const FString& Ref, const FString& Destination, const FVector& PositionMw) override;
	bool FollowPackageDone(const FString& Ref, bool& bDone) override;
	bool ClearFollowPackage(const FString& Ref) override;
	/* PositionCell: the player into a cell, as a travel the ticker of the next frame carries out; an
	   already-loaded actor (person or creature) placed in place when the target is its own cell. */
	bool PositionReferenceInCell(const FString& Ref, const FString& Cell, const FVector& PositionMw, double YawMw) override;
	// Runtime step 45: AddSpell, RemoveSpell and GetSpell over the known spells of the reference.
	bool ChangeKnownSpell(const FString& Ref, const FString& SpellId, bool bAdd) override;
	bool GetKnownSpell(const FString& Ref, const FString& SpellId, bool& bOut) const override;
	/* Cast (shrine_stopmoon_sp): the narrow Levitation slice at the explicit player target - one effect id 10,
	   a range 0..2, a positive duration and a positive ordered magnitude; false for any other spell or target. */
	bool CastSpell(const FString& SpellId, const FString& Target) override;
	/* Runtime combat: SetFight, ModFight, StartCombat and StopCombat over the script combat overrides of
	   one placed reference (UMwWorldState::SetPlacedActorCombatAi). Gated on -MWCombatPilot; false for an
	   unknown or unloaded reference, which leaves the name unsupported. */
	bool CommandActorCombat(const FString& Ref, const FString& Op, int32 Amount) override;
	void ModDisposition(const FString& Ref, int64 Value) override;
	void SetDisposition(const FString& Ref, int64 Value) override;
	// GetDeadCount over UMwWorldState::NpcDeadCount (the DeadNpcs table CommitActorDeath writes).
	int32 NpcDeadCount(const FString& NpcId) const override;

	int32 GetReputation(const FString& Ref) const override;
	void ModReputation(const FString& Ref, int64 Value) override;

	bool ActorFaction(const FString& Ref, FString& OutFaction) const override;
	void PcJoinFaction(const FString& Ref, const FString& Faction) override;
	void PcRaiseRank(const FString& Ref, const FString& Faction) override;
	void ModPcFactionRep(const FString& Ref, const FString& Faction, int64 Value) override;

	bool IsDisabled(const FString& Ref) const override;
	void SetDisabled(const FString& Ref, bool bDisabled) override;

	int32 JournalIndex(const FString& Topic) const override;
	bool AddJournalEntry(const FString& Topic, int32 Index, const FString& Actor) override;

	void AddTopic(const FString& Topic) override;
	void AddChoice(const FString& Text, int64 Choice) override;
	void Goodbye(const FString& Ref) override;
	void ShowMessageBox(const FString& Message, const TArray<FString>& Buttons) override;

	void NoteUnknownName(const FString& Name) override;

	// ------------------------------------------------------------------ what the conversation reads back

	// The action log of the run, one canonical line per entry: the text of mwinterp.action_text.
	const TArray<FString>& ActionLog() const { return Log; }	// The lines for the message stack of the HUD: the pickup of an item, a new journal entry, a MessageBox.
	const TArray<FString>& Messages() const { return Messages_; }
	// The Choice buttons of the last run, in the order the script wrote them.
	const TArray<TPair<FString, int32>>& Choices() const { return Choices_; }
	// The script said Goodbye.
	bool GoodbyeRequested() const { return bGoodbye; }
	// The MessageBox calls of the last run: the message and its buttons.
	const TArray<TPair<FString, TArray<FString>>>& Boxes() const { return Boxes_; }
	TArray<TPair<FString, TArray<FString>>> TakeFrameBoxes()
	{
		Messages_.Reset();
		return MoveTemp(Boxes_);
	}
	// How often a reference the world does not know was used, by lower-cased id.
	const TMap<FString, int32>& UnknownRefs() const { return UnknownRefs_; }
	// How often a name that is neither a local nor a global was read.
	const TMap<FString, int32>& UnknownNames() const { return UnknownNames_; }

	// The state of the game this world writes to, and the content it reads the records from.
	UMwWorldState* GetState() const { return &State; }
	const FMwContent& GetContent() const { return Content; }

	// The store of one reference, as the instructions see it: the stacks of the player or of a person.
	int64 ItemCount(const FString& Ref, const FString& Item) const;
	/* The scripted disease membership of the player for the dialogue filter (Function_PcCommonDisease,
	   Function_PcBlightDisease and Function_PcCorprus of filter.cpp): the effective known spell list of the
	   player - the base spells of the records, the cached GrantedSpells appended, and RemovedSpells honored -
	   walked over the SPEL records of the load order. Common disease is membership of a spell of type 3
	   (ST_Disease), blight of one of type 2 (ST_Blight); Corprus is the magic effect 132
	   (ESM::MagicEffect::Corprus) in a constant spell of one of the four passive types 1 (ST_Ability), 2,
	   3 or 4 (ST_Curse). No active timed or cast spell mechanics yet, and no spell id is hardcoded. */
	void FillPlayerDiseases(MwDialogue::FPlayer& Out) const;
	/* A reference the world can build or has built: any id of the load order, not only a person. Enable and
	   Disable work on those, and the flag they leave is what the loader of a cell asks. Returns how many built
	   components the change touched (step 25: the line that counts what a Disable took away). */
	int32 ApplyDisabled(const FString& Ref);
	// The id of a reference the world can hold a store for, lower-cased: `player` stays `player`.
	static FString RefKey(const FString& Ref);

	// ------------------------------------------------------------------ the frame world (step 25 portion 3)

	/* The clock of the frame and the references with a script of the cells the loader holds. A reference that
	   was not there keeps its FFrameRef - and with it the instance of its script and the three activation
	   flags of RefData - as long as its cell stays loaded; a reference that is gone had its locals written back
	   to UMwWorldState, where they stay (ESM::PagedLocals of the reference data). */
	void BeginFrame(const FMwFrameClock& Clock, const TArray<FMwScriptRefDesc>& Refs);
	/* The scripts of one frame: the global scripts in the order of OpenMW's map, then the local scripts of the
	   active cells (MwScriptFrame::RunFrame). The locals of every reference that ran are written back to the
	   state of the world, which is what a conversation and a later save read. */
	MwScriptFrame::FFrameReport RunFrame(int32 MaxSteps = MwScriptRunner::DefaultMaxSteps);
	/* The equipment scripts of the player's owned gear (runtime step 45, -MWCombatPilot): the ids the player
	   possesses after the frame, each looked up in FMwContent::Scripts, and the SCPT whose declarations hold
	   `onpcequip` is run once over the player. The instance keeps the locals the state already holds for that
	   id, and what the run writes goes back to the state; the steps, errors and unsupported counts join the
	   report of the frame. No record id is hardcoded: the gear scripts are found through the load order. */
	void RunPlayerEquipmentScripts(MwScriptFrame::FFrameReport& Report);
	/* GlobalScripts::addStartup (mwscript_globalscripts.cpp:200-215): `main`, and every SSCR record - the
	   Morrowind load order has none (design section 2). Called once, when the game starts. */
	void AddStartup();
	/* Roadmap stage 9 portion S3 (spec 6.2 point 3): the global scripts of a new game. A load runs
	   ResetToWorldStart before it applies the file, and a script that a conversation or a quest started after the
	   save is not part of a new game: its description, its target and the values its locals hold have to go, or the
	   loaded world keeps a script the moment it saved never had. This empties GlobalScripts::mScripts; AddStartup
	   then starts Main and the SSCR records with fresh locals, exactly as a new game does. The parsed SCPT trees
	   and the declared locals stay: they are content, not state. */
	void ResetGlobalScripts();
	// How many global scripts are running (the line of the script time summary).
	int32 RunningGlobalScripts() const;
	/* The running global scripts for the save, in the order GlobalScripts::run walks them (the byte order of the
	   name). A script whose description exists but that StopScript stopped is not in the list: OpenMW keeps the
	   description and its locals, and StartScript starts those same locals up again, so only what runs is state. */
	void RunningGlobalScriptsSnapshot(TArray<FMwGlobalScriptSave>& Out) const;
	void CaptureRefRotations(TArray<MwSave::FScriptRefState>& Out) const;
	void RestoreRefRotations(const TArray<MwSave::FScriptRefState>& In);
	/* Put one script of the file back: start it if the startup did not, and write its locals. A script AddStartup
	   already started (Main and the SSCR records) is not started a second time and its locals are not reset.
	   False when the load order has no SCPT record of that name: the script cannot run, and the caller says so. */
	bool HasGlobalScript(const FString& Name) const;
	bool RestoreGlobalScript(const FString& Name, const FString& Target,
										const TArray<TPair<FString, double>>& Locals, FString& Error);
	// `ScriptRunning <name>` for a reader outside the interpreter (mw.script_test asks it of `Main`).
	bool IsGlobalScriptRunning(const FString& Name) const;

	/* The activation the player gave: RefData::activate (mwworld_refdata.cpp:266-277). True means "do the
	   default action"; false means the reference has switched to script activation, the flag is set, and the
	   action belongs to the script's `Activate` (World::activate, mwworld_worldimp.cpp:3831-3841). */
	bool PressActivate(const FString& RefName);
	/* The activation a script asked for with `Activate`: RefData::activateByScript (259-264), which is what
	   OpActivate gates on (mwscript_miscextensions.cpp:287). True means the default action runs now. */
	bool ActivateByScript(const FString& RefName);
	/* The references whose script asked for the default action since the last frame, in the order the scripts
	   ran it (OpActivate). The loader takes them after the frame and runs the action of Game/MwActivate.cpp. */
	TArray<FString> TakePendingActivations();
	/* The references whose script asked for `ForceGreeting` since the last frame, in the order the scripts ran
	   it (OpForceGreeting). The loader takes them after the frame and opens the greeting through the same
	   dialogue the player's activation opens. */
	TArray<FString> TakePendingForceGreetings();
	/* Puts references back into the pending force greetings: the loader keeps the requests it could not open
	   (a busy UI, or a greeting already open this frame) for a later frame. */
	void RequeueForceGreetings(const TArray<FString>& Refs);
	// The frame reference of that name, null when the world has none: the look of the activation asks.
	MwScriptFrame::FFrameRef* FindFrameRef(const FString& RefName) { return FindRef(RefName); }

	/* The locals of one running script: the declarations of the SCPT record the NPC_ record names, and the
	   values the reference wrote before (ESM::PagedLocals). DialogueManager::compile of
	   mwscript_dialogueextensions.cpp grabs the locals of the script of the actor for a result script, which
	   is why Fargoth's reply can `set state to -1` and why the next conversation reads it back. */
	/* `InstanceName` is what the action log calls the script the locals belong to; the reference names it by
	   the INFO it ran, and a run that does not care leaves it empty and takes the id of the reference. */
	MwScriptRunner::FScriptInstance MakeInstance(const FString& RefId, const TMap<FString, TCHAR>* Declared,
												 const FString& InstanceName = FString()) const;
	/* The values UMwWorldState holds for that reference, into the instance of its running script: the state is the
	   truth, and a result script of a conversation writes it outside the frame. */
	void SyncLocals(MwScriptFrame::FFrameRef& Ref) const;
	// What the run wrote, back to the reference.
	// `bFromFrame` is the frame's own write-back, which leaves the values where they are; a write from outside
	// the frame - a conversation running a result script - marks the reference, so the next frame takes the
	// values over again (portion 4: SyncLocals is not run for every reference every frame any more).
	void CommitLocals(const FString& RefId, const MwScriptRunner::FScriptInstance& Instance,
					  bool bFromFrame = false);

	/* The map UMwWorldState owns for that reference - the very one CommitLocals writes and ScriptLocals reads.
	   A reader that has to see a write the moment it happens (the filter of a conversation, which reads the
	   locals of the actor for Function_Local) takes this instead of a copy of its own, so there is one map per
	   reference and one key: the id the scripts name the reference by (step 25 portion 4d). */
	TSharedPtr<TMap<FString, double>> MutableLocals(const FString& RefId) const;

	// The frame world of the game: the action log of a frame is for the tests, not for the player. The loader
	// turns it off (WantsNotes), which keeps the text of a hundred entries a frame out of the frame time.
	void SetLogNotes(bool bOn) { bLogNotes = bOn; }
	bool WantsNotes() const override { return bLogNotes; }

	// The state of a conversation: the buttons, the goodbye and the box start empty for every INFO.
	void ResetDialogue();

	/* The people whose NPCO inventory the frame world has already rolled (spec 9 point 2 of the save design). The
	   save writes this set and a load puts it back, so the inventories of the people are not rolled again. */
	const TSet<FString>& SeededNpcIds() const { return SeededNpcs; }
	void MarkNpcSeeded(const FString& Ref) const { SeededNpcs.Add(Ref.ToLower()); }

private:
	/* The follow record of one placed reference: the loaded actor the reference resolves to (the same
	   -MWCombatPilot guard and LookTargetOfBase lookup as BeginPlayerFollow), matched against the records
	   UMwWorldState holds by base id, reference number and current cell. Inactive records that are not a
	   package travel (not following and no destination cell) are skipped. Null when there is none. */
	FMwActorFollow* FindFollowPackage(const FString& Ref);
	// `player` and nothing else: the reference of the player in a script.
	static bool IsPlayer(const FString& Ref);
	// A reference the world can hold a store for: the player or an NPC_ record of the load order.
	bool IsKnown(const FString& Ref) const;
	// The NPC_ record of that id as the filter reads it; an empty brief when there is none.
	MwDialogue::FNpcBrief BriefOf(const FString& NpcId) const;
	// The journal topic of that name in the store, and whether one of its INFOs holds the index.
	const MwDialogue::FDialogue* JournalTopic(const FString& Topic) const;
	bool HasJournalIndex(const MwDialogue::FDialogue* Topic, int32 Index) const;
	// The name of an item id for the message of OpenMW: the name of its record, the id without it.
	FString ItemName(const FString& Item) const;
	// The store of a person, seeded from its NPC_ record the first time it is asked for.
	void EnsureNpcStore(const FString& Ref) const;
	/* The spells the records give by default (runtime step 45): the player's race and birthsign, a person's
	   race and its own spells, a creature's own spells. The ids as the records write them. */
	void BaseSpells(const FString& Ref, TArray<FString>& Out) const;

	UMwWorldState& State;
	const FMwContent& Content;
	const MwDialogue::FStore* Store;

	mutable TArray<FString> Log;
	bool bLogNotes = true;
	TArray<FString> Messages_;
	TArray<TPair<FString, int32>> Choices_;
	TArray<TPair<FString, TArray<FString>>> Boxes_;
	// Counting happens in the const readers too, so the two counters and the log are mutable.
	mutable TMap<FString, int32> UnknownRefs_;
	mutable TMap<FString, int32> UnknownNames_;
	bool bGoodbye = false;
	// The NPC_ records parsed for the disposition, and the people whose store was seeded already.
	mutable TMap<FString, MwDialogue::FNpcBrief> Briefs;
	mutable TSet<FString> SeededNpcs;

	// ------------------------------------------------------------------ the frame world

	/* The frame model of World/MwScriptFrame.h over the game: the clock, the references of the loaded cells,
	   the global scripts, the parsed SCPT trees and the roll. Implemented in World/MwScriptGameWorld.cpp. */
	int32 FrameNumber() const override { return FrameNo; }
	double FrameDuration() const override { return FrameSecs; }
	bool MenuMode() const override { return bMenuMode; }
	bool CellChanged() const override { return bCellChanged; }
	const TOptional<FString>& GetPCCellName() const override { return PlayerCellName; }

	void ActiveRefs(TArray<MwScriptFrame::FFrameRef*>& OutRefs) override;
	MwScriptFrame::FFrameRef* FindRef(const FString& Name) override;
	bool DistanceFrom(const FString& Ref, const FString& Other, double& OutDistance, const MwScriptFrame::FFrameRef* PlacedRef) const override;

	bool SoundPlaying(const FString& Ref, const FString& Sound) const override;
	void PlaySound(const FString& Ref, const FString& Sound, bool bLoop, double Volume, double Pitch) override;
	void StopSound(const FString& Ref, const FString& Sound) override;
	// `Say`: the voice file at the actor, the text to the log (no subtitle window yet).
	void SayAt(const FString& Ref, const FString& File, const FString& Text) override;
	bool WantsSayDone(const FString& Ref) const override;
	int32 SayDone(const FString& Ref) const override;
	// Rotate / SetAngle over the built component or the built instance of the reference.
	void ApplyRotate(MwScriptFrame::FFrameRef& Ref, int32 Axis, double Angle) override;
	void ApplySetAngle(MwScriptFrame::FFrameRef& Ref, int32 Axis, double Angle) override;

	bool HasScriptRecord(const FString& Name) const override;
	void StartScript(const FString& Name, const FString& Target) override;
	void StopScript(const FString& Name) override;
	bool ScriptRunning(const FString& Name) const override;
	void GlobalScriptList(TArray<MwScriptFrame::FGlobalScriptDesc*>& OutDescs) override;

	bool ScriptTree(const FString& Name, TArray<TSharedPtr<MwScript::FNode>>& OutBody,
					FString& OutParseError) override;
	MwScriptRunner::FScriptInstance NewInstance(const FString& Name) override;

	int64 Roll(int64 Limit) override;
	bool NoteUnsupportedOnce(const FString& Name) override;
	// The `Activate` of a script: the reference is remembered, the loader runs the action after the frame.
	void ActivateRequested(const FString& Ref) override;
	// `ForceGreeting` (OpForceGreeting): the reference is remembered, the loader opens the greeting after the frame.
	void ForceGreetingRequested(const FString& Ref) override;
	// `OnDeath` (OpOnDeath): the pending combat death of the reference, read and cleared once.
	bool ConsumeActorDeath(const MwScriptFrame::FFrameRef& Ref) override;
	bool PlayActorGroup(const FString& Ref, const FString& Group) override;
	// `HitOnMe` (OpHitOnMe): the last-hit item of the reference, read and cleared once per matching weapon.
	bool ConsumeActorHit(const MwScriptFrame::FFrameRef& Ref, const FString& WeaponId) override;

	bool ActiveCellsContain(const FString& Cell) const { return ActiveCells.Contains(Cell.ToLower()); }
	// Where a name is: the player, or one of the frame references (OpGetDistance).
	bool PositionOf(const FString& Name, FVector& OutPos) const;
	/* The slot of that name in the reference index: the same walk FindRef does, with the number of the loader that
	   the sounds and the rotation of a reference are kept under. False when the world has no such reference. */
	bool SlotOf(const FString& Name, int32& OutSlot) const;
	// The sound system of step 12 (decision 4 of the design): the sounds of a script play through it.
	UMwSoundSubsystem* Sounds() const;
	// Stops every sound a script started at that reference (it left the active cells, or its cell went).
	void StopRefSounds(uint32 StableId);

	// The frame being run; -1 before the first one.
	int32 FrameNo = -1;
	double FrameSecs = 0.0;
	bool bMenuMode = false;
	bool bCellChanged = false;
	FVector PlayerPosMw = FVector::ZeroVector;
	FString PlayerCell;
	TOptional<FString> PlayerCellName;
	TSet<FString> ActiveCells;

	/* The references with a script, keyed by the stable number of the loader, and the order they were first seen
	   in - the order `ActiveRefs` walks, which is the order of the cell (mwinterp.py:547-558 says the model
	   cannot see OpenMW's own order). */
	TMap<uint32, TUniquePtr<MwScriptFrame::FFrameRef>> FrameRefs;
	TArray<uint32> FrameRefOrder;
	/* Portion 4: the frame references as a flat array in that order, each with its cell lower-cased and its
	   "active this frame" flag, and the same array indexed by the lower-cased id of the reference. A script asks
	   for a reference by name on almost every instruction (GetDistance, GetDisabled, Activate, Rotate), and
	   walking every reference and lower-casing its id twice per lookup was the biggest part of the frame. */
	struct FRefSlot
	{
		MwScriptFrame::FFrameRef* Ref = nullptr;
		FString CellLower;
		bool bActive = false;
		// Portion 4c: what the loader numbered this reference, and what of the cell shows it.
		uint32 StableId = 0;
		TWeakObjectPtr<AActor> Owner;
		TWeakObjectPtr<UPrimitiveComponent> Comp;
		TWeakObjectPtr<UInstancedStaticMeshComponent> Group;
		int32 InstanceIndex = INDEX_NONE;
	};
	mutable TArray<FRefSlot> RefSlots;
	mutable TMap<FString, TArray<int32>> RefById;
	// Portion 4c: the slot of a frame reference, for the rotation of a reference the interpreter found by name.
	mutable TMap<const MwScriptFrame::FFrameRef*, int32> SlotByRef;
	mutable bool bRefSlotsDirty = true;
	/* Portion 4c: what of the cell shows this reference - the actor its sound stands on, the component or the
	   instance of shared geometry its angle turns. Kept beside the frame reference, which knows no UObjects. */
	struct FRefExtra
	{
		TWeakObjectPtr<AActor> Owner;
		TWeakObjectPtr<UPrimitiveComponent> Comp;
		TWeakObjectPtr<UInstancedStaticMeshComponent> Group;
		int32 InstanceIndex = INDEX_NONE;
	};
	TMap<uint32, FRefExtra> RefExtra;
	TMap<FString, TMap<uint32, MwSave::FScriptRefState>> StoredRefRotations;
	// The flat array and the id index, made again when a reference came or went.
	void RebuildRefSlots() const;
	// GlobalScripts::mScripts: the lower-cased name -> the description.
	TMap<FString, TUniquePtr<MwScriptFrame::FGlobalScriptDesc>> GlobalDescs;
	// The SCPT trees, parsed once (ScriptManager::compile).
	struct FTree
	{
		TArray<TSharedPtr<MwScript::FNode>> Body;
		FString Error;
	};
	TMap<FString, FTree> Trees;
	/* Portion 4c: what the scripts of one reference started, by the number the loader gave it and the lower-cased
	   sound id: the handle of the sound system, which is what GetSoundPlaying asks (SoundManager::getSoundPlaying
	   looks the sound buffer of the reference up among the sounds that really play, soundmanagerimp.cpp:705-715),
	   and what StopSound and the leaving of the active cells stops. */
	struct FScriptSound
	{
		int32 Handle = 0;
		bool bLoop = false;
	};
	TMap<uint32, TMap<FString, FScriptSound>> ScriptSounds;
	// The voice a script said last, per reference (SoundManager::mActiveSaySounds).
	TMap<uint32, int32> SaySounds;
	/* The pending PositionCell travel: the target the ticker of the next frame carries, and the world it was
	   scheduled in. A second PositionCell for the same world while one is pending overwrites the target -
	   the commands coalesce into the one travel - and the ticker fires exactly once. The ticker holds the
	   state by shared pointer, so it outlives this world and skips when the world or the game instance is
	   gone or has changed. */
	struct FPendingPositionCell
	{
		FMwTravelTarget Target;
		TWeakObjectPtr<UWorld> World;
		bool bFired = false;
	};
	TSharedPtr<FPendingPositionCell> PendingPositionCell;
	// The references whose script ran `Activate` this frame (OpActivate -> ActivateRequested).
	TArray<FString> PendingActivate;
	// The references whose script ran `ForceGreeting` this frame (OpForceGreeting -> ForceGreetingRequested).
	TArray<FString> PendingForceGreetings;
	// The state of the deterministic roll of `Random` (mwinterp.World.rng_state).
	uint64 RngState = MwScriptFrame::RollSeed();
	// The names the "once" rule of decision 4 has already written.
	TSet<FString> OnceLogged;
	// The locals of a script record, parsed from its source once (Compiler::DeclarationParser).
	mutable TMap<FString, TMap<FString, TCHAR>> DeclaredLocals;

	// The declarations of that SCPT record; null when the load order has no such record.
	const TMap<FString, TCHAR>* DeclaredFor(const FString& ScriptId) const;
};
