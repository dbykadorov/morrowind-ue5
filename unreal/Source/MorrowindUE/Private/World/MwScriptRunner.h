// Copyright (c) Morrowind Contributors. See LICENSE.

#pragma once

#include "Data/MwStats.h"
#include "CoreMinimal.h"

#include "Data/MwScript.h"
#include "Misc/Char.h"

/* The runner of MWScript: the tree Data/MwScript.cpp builds, walked against a world (roadmap step 24,
   decision 1 of docs/design/2026-10-22-runtime-step24-scripts-design.md: a tree walker, no bytecode). The
   reference is tools/tes3tool/mwinterp.py, and the OpenMW sources it cites are the ones that file names.

   The values carry their type, as the union of Interpreter::Value in interp_runtime.cpp does with
   mInteger and mFloat: short and long are the integer, float is the float, and the opcode decides which
   member is read (interp_localopcodes.hpp, interp_mathopcodes.hpp). Arithmetic is integer arithmetic
   unless one operand is float; integer '/' is C++ division, truncating toward zero; the test of an if or a
   while is converted to int first, because OpSkipZero and OpSkipNonZero read mInteger
   (interp_controlopcodes.hpp). `return` is OpReturn -> setPC(-1): the rest of the script is not run, which
   a tree walker does by unwinding every block (interp_interpreter.cpp).

   The world is an interface, so the tests can hand a fake one as MwDialogueFake does; UMwWorldState comes
   in portion 3. Every instruction mwinterp.py supports is run; anything else is recorded as unsupported -
   the name counted, its arguments still evaluated, and the script goes on, exactly as the Python does. */

namespace MwScriptFrame
{
	// The world of the frame model of step 25 (World/MwScriptFrame.h): the references, the global scripts,
	// the sounds, the clock and the roll. A result-script run has none of it and leaves the pointer null.
	class IFrameWorld;
	struct FFrameRef;
}

namespace MwScriptRunner
{
	// The step limit of a run: DEFAULT_MAX_STEPS of mwinterp.py. OpenMW has none and would hang on a `while 1`.
	const int32 DefaultMaxSteps = 200000;

	// --------------------------------------------------------------------------- the value

	/* One value of the interpreter. Two things travel with it, exactly as they do in the ("i" | "f", value)
	   tuple of mwinterp.py:
	   - the tag, Type_Integer or Type_Float of interp_types.hpp, which decides the arithmetic and which member
	     of the union of interp_runtime.cpp an opcode reads;
	   - the value itself, an integer or a float.
	   They are not the same thing: a short or long GLOB is tagged integer, and the file holds its value as a
	   float (Morrowind.esm writes Month as the float 7.0 and ThreadsWebspinner as the denormal 1.81e-38).
	   OpenMW turns that float into an integer once, when it loads the record - a VT_Short and VT_Long Variant
	   holds an int (components/esm/variant.cpp:73-85 and 221-249, variant.hpp:18 "stored as a float, kinda") -
	   so UMwWorldState does the same at its seed and the value handed here is already an integer in a double.
	   Keeping the tag apart from the member is what makes `set f to <short global>` store the float of that
	   integer and `set s to <short global>` keep it whole.
	   short and long locals are the integer, float locals the float (interp_localopcodes.hpp); the generator
	   inserts IntToFloat/FloatToInt on a store, so storing a float into a short truncates (interp_mathopcodes).
	   */
	struct FValue
	{
		// The tag: false for Type_Integer (short and long), true for Type_Float.
		bool bFloat = false;
		// The value: an int64 when bIntValue, a double otherwise.
		bool bIntValue = true;
		int64 Int = 0;
		double Float = 0.0;

		FValue() = default;
		// An integer value, tagged integer.
		FValue(int64 Value) : Int(Value) {}
		// A float value, tagged float.
		FValue(double Value) : bFloat(true), bIntValue(false), Float(Value) {}
		// A value read from a short or long global: tagged integer, its float already truncated at the load.
		static FValue GlobalInteger(double Value)
		{
			FValue Out;
			Out.bIntValue = false;
			Out.Float = Value;
			return Out;
		}

		// The FloatToInt the generator inserts: C++ truncates toward zero.
		int64 AsInt() const { return bIntValue ? Int : static_cast<int64>(Float); }
		double AsFloat() const { return bIntValue ? static_cast<double>(Int) : Float; }

		// The canonical text of the action log: the value as it is, an integer as digits or a float as
		// Python's repr writes it - not the tag, which is what mwinterp.py logs.
		FString Text() const;
	};

	// One GLOB record: the type character of GLOB's FNAM ('s', 'l' or 'f') and its value. A short or long
	// global carries the integer its record's float stood for, truncated when the world loaded the record.
	struct FGlobal
	{
		TCHAR Type = TEXT('s');
		double Value = 0.0;
	};

	// --------------------------------------------------------------------------- the world

	/* What a script can do to the world: the methods of World in mwinterp.py, which are the instructions of
	   mwscript_dialogueextensions.cpp, mwscript_containerextensions.cpp and mwscript_statsextensions.cpp
	   over the state of the game. The real implementation wraps UMwWorldState (portion 3); the tests use a
	   fake that mirrors mwinterp.World and records the same action log.

	   Every method that changes the world writes its own entry to the action log through Note, so the log of
	   a run is the same text on both sides of the comparison. */
	class IWorld
	{
	public:
		virtual ~IWorld() = default;

		/* One entry of the action log: its kind and its fields, each already rendered as "key=value" by the
		   Field helpers below. The order of the fields is the order note() of mwinterp.py writes them. */
		virtual void Note(const TCHAR* Kind, const TArray<FString>& Fields) = 0;


		// -- the globals (ScriptManager's global variables)

		virtual bool HasGlobal(const FString& Name) const = 0;
		virtual bool GetGlobal(const FString& Name, FGlobal& OutGlobal) const = 0;
		// Writes the global and notes "set_global"; false when the world has no such global.
		virtual bool SetGlobal(const FString& Name, const FValue& Value) = 0;

		// -- the containers (ContainerStore of the reference)

		virtual void AddItem(const FString& Ref, const FString& Item, int64 Count) = 0;
		virtual void RemoveItem(const FString& Ref, const FString& Item, int64 Count) = 0;
		virtual int64 CountItem(const FString& Ref, const FString& Item) const = 0;

		// -- the disposition (NpcStats::mDisposition; only an NPC has one)

		virtual int32 GetDisposition(const FString& Ref) const = 0;
		virtual void ModDisposition(const FString& Ref, int64 Value) = 0;
		virtual void SetDisposition(const FString& Ref, int64 Value) = 0;

		// -- the dead count (GetDeadCount and the `dead >= <name>` filters; UMwWorldState::NpcDeadCount).
		// Zero for a world that keeps no death table: an id nobody died under counts zero deaths.
		virtual int32 NpcDeadCount(const FString& NpcId) const { return 0; }

		/* -- the stats of an actor (runtime step 41): GetHealth, ModCurrentFatigue, SetStrength, ModDestruction,
		   GetLevel and the rest of MWScript::Stats, as MwStats::ScriptStat rules them. The defaults answer false,
		   so a world without stats (a test world) still counts the function as unsupported, as before. */
		virtual bool GetActorStat(const FString& Ref, const FString& Stat, EMwStatOp Op, float& Out) { return false; }
		virtual bool ChangeActorStat(const FString& Ref, const FString& Stat, EMwStatOp Op, float Value) { return false; }
		/* Runtime step 42: ShowRestMenu of a bed opens the rest window with sleeping allowed, GetPCSleep answers
		   whether the player sleeps (mwscript_guiextensions.cpp, mwscript_miscextensions.cpp). False: not
		   supported by this world, the name is counted as unsupported. */
		virtual bool ShowRestMenu() { return false; }
		virtual bool GetPcSleep(bool& bOut) const { return false; }
		/* Runtime step 45: DisablePlayerControls / EnablePlayerControls lock the real player input for the
		   duration of a menu or dialogue. False: not supported by this world, the name is counted as
		   unsupported, as before. */
		virtual bool SetPlayerControlsLocked(bool bLocked) { return false; }
		virtual bool BeginPlayerFollow(const FString& Ref, const FString& Destination, const FVector& PositionMw) { return false; }
		/* PositionCell: a reference into a cell at a Morrowind position and yaw (the parser's "ffffczz":
		   x, y, z, yaw, then the cell id). The player travels there as a deferred travel; an already-loaded
		   actor (person or creature) is placed in place when its own cell is the target. False: not supported
		   by this world, the name is counted as unsupported, as before. */
		virtual bool PositionReferenceInCell(const FString& Ref, const FString& Cell, const FVector& PositionMw,
											 double YawMw) { return false; }

		/* Runtime step 45: AddSpell, RemoveSpell and GetSpell (mwscript_statsextensions.cpp). The defaults
		   answer false, so a world without spells (a test world) still counts the names as unsupported, as
		   before. */
		virtual bool ChangeKnownSpell(const FString& Ref, const FString& SpellId, bool bAdd) { return false; }
		virtual bool GetKnownSpell(const FString& Ref, const FString& SpellId, bool& bOut) const { return false; }
		/* Cast (shrine_stopmoon_sp and friends): a spell of the load order cast at a target. The narrow slice:
		   only the supported Levitation dose (one effect id 10, a valid range 0..2, a positive duration and a
		   positive ordered magnitude) at the explicit Player target. False: not supported by this world, the
		   name is counted as unsupported, as before. */
		virtual bool CastSpell(const FString& SpellId, const FString& Target) { return false; }

		/* Runtime combat (the script slice of the generic runtime combat): SetFight, ModFight, StartCombat
		   and StopCombat over the script combat overrides of one placed reference (OpenMW mFight/mCombat).
		   `Op` is "setfight", "modfight", "startcombat" or "stopcombat"; `Amount` is the fight percentage
		   for the first two and unused for the last two. False: not supported by this world (a test world,
		   no game instance, an unknown or unloaded reference), and the name is counted as unsupported. */
		virtual bool CommandActorCombat(const FString& Ref, const FString& Op, int32 Amount) { return false; }

		// -- the reputation (NpcStats::mReputation; OpModReputation of mwscript_dialogueextensions.cpp:160-171)

		virtual int32 GetReputation(const FString& Ref) const = 0;
		virtual void ModReputation(const FString& Ref, int64 Value) = 0;

		/* -- the factions of the player (NpcStats::mFactionRank and mFactionReputation)

		   The three instructions of mwscript_statsextensions.cpp that change what the player is in: the faction
		   they work on is their own argument or, when it is left out, the faction of the actor of the dialogue
		   (`getDialogueActorFaction`, the same helper the filter uses). The runner asks ActorFaction for that and
		   hands the world the faction it resolved, empty when neither is known; the world writes the entry that
		   says so, so both sides of the comparison log the same text. */
		virtual bool ActorFaction(const FString& Ref, FString& OutFaction) const = 0;
		virtual void PcJoinFaction(const FString& Ref, const FString& Faction) = 0;
		virtual void PcRaiseRank(const FString& Ref, const FString& Faction) = 0;
		virtual void ModPcFactionRep(const FString& Ref, const FString& Faction, int64 Value) = 0;

		/* -- the reference of the script: Enable and Disable

		   `World::enable` and `World::disable` of mwworld_worldimp.cpp:830-895 set RefData::mEnabled; both return
		   early when the reference already stands as the instruction would leave it, which the world logs as a
		   no-op. The flag is kept per reference id, and a cell built later honours it. */
		virtual bool IsDisabled(const FString& Ref) const = 0;
		virtual void SetDisabled(const FString& Ref, bool bDisabled) = 0;

		// -- the journal (Journal::addEntry and setJournalIndex)

		virtual int32 JournalIndex(const FString& Topic) const = 0;
		// True when the journal knew that index and added the entry, false when it only moved the index up.
		virtual bool AddJournalEntry(const FString& Topic, int32 Index, const FString& Actor) = 0;

		// -- the dialogue: the topics the player knows, the choices a script offers, the goodbye, the box

		virtual void AddTopic(const FString& Topic) = 0;
		virtual void AddChoice(const FString& Text, int64 Choice) = 0;
		virtual void Goodbye(const FString& Ref) = 0;
		virtual void ShowMessageBox(const FString& Message, const TArray<FString>& Buttons) = 0;

		// A name that is neither a local nor a global: OpenMW pushes 0.0 (exprparser.cpp), the world counts it.
		virtual void NoteUnknownName(const FString& Name) = 0;

		/* Portion 4 of step 25: is the action log of this world read? The frame tests and the result-script
		   comparison read every line, so it stays on for them. The game's frame world writes lines no one reads -
		   a hundred entries a frame, each built out of quoted texts and printed numbers - and answers false here,
		   which asks the caller not to build the fields either. */
		virtual bool WantsNotes() const { return true; }
	};

	// --------------------------------------------------------------------------- the action log as text

	/* One field of an action log entry. The value is rendered the way _fmt_value of mwinterp.py renders it:
	   an integer as digits, a float as the shortest text that reads back as the same double, and any text
	   in double quotes with its quotes and backslashes escaped. */
	FString Field(const TCHAR* Key, int64 Value);
	FString Field(const TCHAR* Key, const FValue& Value);
	FString Field(const TCHAR* Key, const FString& Value);
	// A list field - the buttons of a messagebox: [ "a", "b" ].
	FString Field(const TCHAR* Key, const TArray<FString>& Values);

	// The text of one entry: its kind, then its fields.
	FString EntryText(const TCHAR* Kind, const TArray<FString>& Fields);

	// The inventory key of an item id: lower-cased, and the gold ids ContainerStore folds into one
	// (mwscript_containerextensions.cpp).
	FString GoldId(const FString& Item);

	/* The names of decision 4 of the step 25 design - the AI packages, the menus and the screen, the player
	   controls, the controller - whose `unsupported` line a frame world writes once and not every frame. The
	   table is UNSUPPORTED_ONCE of mwinterp.py and lives in World/MwScriptFrame.cpp. */
	const TSet<FString>& UnsupportedOnceNames();

	// --------------------------------------------------------------------------- the instance

	/* The locals of one running script: ESM::PagedLocals of the reference data of a reference. A result
	   script gets the locals of the script of its actor (DialogueManager::compile of
	   mwscript_dialogueextensions.cpp, "grab local variables from actor's script, if available"), which is
	   why Fargoth's reply can `set state to -1`. The names are lower-cased, as Locals::declare does. */
	class FScriptInstance
	{
	public:
		FScriptInstance() = default;
		explicit FScriptInstance(const FString& InName) : Name(InName) {}

		// The locals the script of the actor declares, 's', 'l' or 'f'; the ones it names are short.
		void AddDeclared(const TMap<FString, TCHAR>& Types);
		void Declare(TCHAR Type, const FString& VarName);
		bool Has(const FString& VarName) const { return Types.Contains(VarName.ToLower()); }
		FValue Get(const FString& VarName) const;
		void Set(const FString& VarName, const FValue& Value);

		const FString& GetName() const { return Name; }
		const TMap<FString, FValue>& GetValues() const { return Values; }
		/* Portion 4: did anything write a value here? The frame writes the locals of every running reference
		   back to the state of the world after every frame; a script that only reads has nothing to write, and
		   the state already holds what MakeInstance read. */
		bool IsDirty() const { return bDirty; }
		void ClearDirty() const { bDirty = false; }

	private:
		FString Name;
		TMap<FString, TCHAR> Types;
		TMap<FString, FValue> Values;
		mutable bool bDirty = false;
	};

	// --------------------------------------------------------------------------- the report

	// One argument of an instruction or a function: a string, id or discarded token kept as the text the
	// scanner read, an expression evaluated to a value. mwinterp.py's _arg hands back one or the other, and
	// _int_arg / _text_arg read whichever it is.
	struct FArg
	{
		bool bText = false;
		FString Text;
		FValue Value;

		// int(value) of Python: a text argument is read as a number, which is what the real files do.
		int64 AsInt() const { return bText ? FCString::Atoi64(*Text) : Value.AsInt(); }
		FString AsText() const { return bText ? Text : Value.Text(); }
	};

	// What one run did: the numbers the comparison with the Python reference reads.
	struct FReport
	{
		bool bCompleted = false;
		// OpReturn was reached.
		bool bReturned = false;
		int32 Steps = 0;
		// The instruction, function and member names that are not supported, with their counts. The map of UE
		// compares keys without regard to case, which is why the survey counts the distinct names in an array.
		TMap<FString, int32> Unsupported;
		// The causes that ended the script: "division_by_zero", "step_limit", ...
		TArray<FString> Errors;
	};

	// --------------------------------------------------------------------------- the runner

	/* The tree walker: the statements of mwscript.py against an IWorld. One instance runs one script; the
	   world and its action log live outside. */
	class FInterpreter
	{
	public:
		FInterpreter(IWorld& InWorld, const FString& InSelfRef, FScriptInstance& InInstance,
					 int32 InMaxSteps = 200000)
			: World(InWorld), SelfRef(InSelfRef), Instance(InInstance), MaxSteps(InMaxSteps)
		{
		}

		/* The frame world of step 25 (World/MwScriptFrame.h). Set, the instructions and functions of decision 5
		   of docs/design/2026-10-23-runtime-step25-object-scripts-design.md are installed too, the names of the
		   systems the model does not have are written once per world (decision 4), and the action log carries the
		   frame number. Left null, the runner is exactly the one of step 24: the frame names stay unsupported,
		   which is what keeps the result-script comparison frozen. */
		void SetFrameWorld(MwScriptFrame::IFrameWorld* InFrameWorld,
						  const MwScriptFrame::FFrameRef* InFrameRef = nullptr)
		{
			FrameWorld = InFrameWorld;
			FrameRef = InFrameRef;
		}

		/* The frame world of the global scripts, for runs that have no frame world of their own (a dialogue
		   result script): `StartScript` and `StopScript` dispatch to it, and only to it - the other frame
		   instructions stay installed on FrameWorld alone. Left null, the two names stay unsupported, as before. */
		void SetGlobalScriptWorld(MwScriptFrame::IFrameWorld* InGlobalScriptWorld)
		{
			GlobalScriptWorld = InGlobalScriptWorld;
		}

		/* Run one script body. `Completed` is "no error happened", as in mwinterp.py: an unsupported name
		   does not stop a script, a division by zero or the step limit does. */
		FReport Run(const TArray<TSharedPtr<MwScript::FNode>>& Body);

		const FScriptInstance& GetInstance() const { return Instance; }

	private:
		// The three ways a walk stops early; OpReturn and the errors of mwinterp.py's exceptions.
		enum class EStatus : uint8 { Ok, Return, Stopped };

		void Block(const TArray<TSharedPtr<MwScript::FNode>>& Body);
		void Statement(const TSharedPtr<MwScript::FNode>& Node);
		void Set(const TSharedPtr<MwScript::FNode>& Node);
		void MessageBox(const TSharedPtr<MwScript::FNode>& Node);
		void Call(const TSharedPtr<MwScript::FNode>& Node);
		bool Test(const TSharedPtr<MwScript::FNode>& Node);
		FValue Expr(const TSharedPtr<MwScript::FNode>& Node);
		FValue Variable(const FString& Name, int32 Line);
		FValue Binary(const TSharedPtr<MwScript::FNode>& Node, int32 Line);
		FValue CallFunction(const TSharedPtr<MwScript::FNode>& Node, const FString& Ref);
		// One argument: a string, id or discarded token stays text, an expression is evaluated.
		FArg Arg(const TSharedPtr<MwScript::FNode>& Node);

		void Step();
		void Stop(const TCHAR* Cause, int32 Line);
		// `unsupported <name>`: counted in the report, logged, and the script goes on.
		void Unsupported(const TSharedPtr<MwScript::FNode>& Node, const FString& Name, const TCHAR* Where);
		// The same entry in the log without the count: a statement or expression kind, an operator.
		void NoteUnsupported(const FString& Name, int32 Line, const TCHAR* Where);
		const FString& SelfOf(const TSharedPtr<MwScript::FNode>& Node) const;

		// The instructions mwinterp.py supports.
		void DoJournal(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args, const FString& Ref);
		void DoAddItem(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args, const FString& Ref);
		void DoRemoveItem(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args, const FString& Ref);
		void DoAddTopic(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args, const FString& Ref);
		void DoModDisposition(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args, const FString& Ref);
		void DoSetDisposition(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args, const FString& Ref);
		void DoModReputation(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args, const FString& Ref);
		void DoPcJoinFaction(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args, const FString& Ref);
		void DoPcRaiseRank(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args, const FString& Ref);
		void DoModPcFactionRep(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args, const FString& Ref);
		void DoEnableDisable(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args, bool bDisable);
		void DoGoodbye(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args, const FString& Ref);
		void DoChoice(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args, const FString& Ref);

		/* The instructions and functions of the frame model, in World/MwScriptFrame.cpp. True when the name is
		   one of them; a name that is not is left to `unsupported`. */
		bool FrameInstruction(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args,
							  const FString& Ref);
		bool FrameFunction(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args,
						   const FString& Ref, FValue& OutValue);
		// The reference of an instruction whose first argument is not a reference (Rotate, GetSoundPlaying).
		const FString& OwnRefOf(const TSharedPtr<MwScript::FNode>& Node, const FString& Ref) const;
		// The reference a sound plays on: the explicit one, the optional 'x' argument, else the script's own.
		FString SoundRefOf(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args,
						   const FString& Ref) const;
		// The reference Enable, Disable, Activate and Unlock work on.
		FString NamedRefOf(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args,
						   const FString& Ref) const;

		/* Runtime combat: the stat of one placed reference through the frame world, when there is one. The
		   implicit reference of the run takes its own frame reference (the local script of a placed actor);
		   an explicit reference is looked up with FindRef. False - no frame world, no such reference, or the
		   world has no per-reference stats for it - and the caller keeps the World-level GetActorStat /
		   ChangeActorStat path, which is also the canonical one for the player. `bExplicit` says whether the
		   node named a reference of its own (`id->gethealth`), which is what tells the implicit self apart. */
		bool PlacedStat(const TSharedPtr<MwScript::FNode>& Node, const FString& Ref, bool bExplicit,
						const FString& Stat, EMwStatOp Op, float Input, float& Out);

		IWorld& World;
		MwScriptFrame::IFrameWorld* FrameWorld = nullptr;
		/* The frame reference the script runs on, when the run is a local script of a reference: `OnDeath`
		   reads the pending combat death of that very reference. Null for a global script. */
		const MwScriptFrame::FFrameRef* FrameRef = nullptr;
		/* The frame world of the global scripts StartScript / StopScript dispatch to when FrameWorld is null. */
		MwScriptFrame::IFrameWorld* GlobalScriptWorld = nullptr;
		FString SelfRef;
		/* Portion 4: the locals are not copied in and out of every run - the interpreter works on the instance of
		   the reference or of the global script itself, which is what the run wrote back to it anyway. A frame runs
		   a hundred scripts and two map copies each were part of the frame. */
		FScriptInstance& Instance;
		int32 MaxSteps;
		int32 Steps = 0;
		EStatus Status = EStatus::Ok;
		FReport Report;
	};

	/* Parse and run one script source over `World`: the shortcut of mwinterp.run_source. `Locals` are the
	   locals of the script of the actor the player is talking to, which is what DialogueManager::compile
	   hands to the parser of a result script and to its interpreter; `SelfRef` is that actor, the implicit
	   reference of every instruction the script does not name one for. */
	FReport RunSource(IWorld& World, const FString& Source, const FString& Name,
					  const TMap<FString, TCHAR>* Locals, const FString& SelfRef,
					  int32 MaxSteps = 200000, MwScript::FParseResult* OutParse = nullptr,
					  FScriptInstance* OutInstance = nullptr);
}
