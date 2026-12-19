// Copyright (c) Morrowind Contributors. See LICENSE.

#include "World/MwScriptFrame.h"

#include "Data/MwScript.h"
#include "World/MwScriptProfile.h"

/* The frame model of mwinterp.py in C++: the instructions and functions of decision 5 of
   docs/design/2026-10-23-runtime-step25-object-scripts-design.md, the "once" rule of decision 4, and the two
   lists of a frame - the global scripts and the local scripts of the active cells. The OpenMW sources the
   Python cites are cited here too. */

namespace MwScriptFrame
{
	namespace
	{
		/* FRAME_INSTRUCTIONS of mwinterp.py: the instructions a frame world runs. They stay unsupported for a
		   result script, which is what keeps the comparison of step 24 frozen. */
		const TSet<FString>& FrameInstructions()
		{
			static const TSet<FString> Names = {
				TEXT("activate"), TEXT("unlock"), TEXT("startscript"), TEXT("stopscript"), TEXT("say"),
				TEXT("rotate"), TEXT("setangle"), TEXT("playsound3d"), TEXT("playsound3dvp"),
				TEXT("playloopsound3d"), TEXT("playloopsound3dvp"), TEXT("stopsound"), TEXT("playgroup"),
				TEXT("forcegreeting"),
			};
			return Names;
		}

		// FRAME_FUNCTIONS of mwinterp.py.
		const TSet<FString>& FrameFunctions()
		{
			static const TSet<FString> Names = {
				TEXT("menumode"), TEXT("onactivate"), TEXT("getdistance"), TEXT("getsecondspassed"),
				TEXT("getdisabled"), TEXT("cellchanged"), TEXT("getpccell"), TEXT("scriptrunning"), TEXT("random"),
				TEXT("unlock"), TEXT("getstandingpc"), TEXT("getangle"), TEXT("getstartingangle"),
				TEXT("saydone"), TEXT("getsoundplaying"), TEXT("ondeath"), TEXT("hitonme"),
			};
			return Names;
		}

		// The axes of ESM::Position::rot: AXES of mwinterp.py.
		const TCHAR* const Axes[3] = { TEXT("x"), TEXT("y"), TEXT("z") };

		// A text argument read as a number, the _to_float of mwinterp.py.
		double ArgFloat(const MwScriptRunner::FArg& Arg)
		{
			return Arg.bText ? FCString::Atof(*Arg.Text) : Arg.Value.AsFloat();
		}

		/* The axis argument of Rotate / SetAngle / GetAngle / GetStartingAngle.

		   The argument is a 'c' (id) argument - extensions0.cpp:550 `registerInstruction("setangle","cf")`,
		   :562 `("rotate","cf")`, :548 `registerFunction("getangle",'f',"c")`, :567 `("getstartingangle",'f',"c")`
		   - and ExprParser::parseArguments reads a 'c' argument as a name (exprparser.cpp:632-642:
		   `stringParser.smashCase()`, `scanner.enableExpectName()`, `scanner.scan(stringParser)`), so
		   `Rotate, y, 2` reaches the runner as the text `y` and not as the number 0. The runner maps the three
		   letters to the three angles; a script that writes a number still gets that number. */
		bool AxisOf(const TArray<MwScriptRunner::FArg>& Args, int32& OutAxis)
		{
			OutAxis = -1;
			if (Args.IsEmpty())
			{
				return false;
			}
			const MwScriptRunner::FArg& Arg = Args[0];
			FString Text = Arg.bText ? Arg.Text : Arg.Value.Text();
			Text = Text.TrimStartAndEnd().ToLower();
			for (int32 i = 0; i < 3; ++i)
			{
				if (Text == Axes[i])
				{
					OutAxis = i;
					return true;
				}
			}
			bool bDigit = false;
			for (int32 i = 0; i < Text.Len(); ++i)
			{
				bDigit |= (Text[i] >= TEXT('0') && Text[i] <= TEXT('9'));
			}
			if (!bDigit)
			{
				return false;
			}
			const int32 Value = static_cast<int32>(FCString::Atof(*Text));
			if (Value < 0 || Value >= 3)
			{
				return false;
			}
			OutAxis = Value;
			return true;
		}

		// The axis of a `rotate_bad` / `setangle_bad` entry: the text as a number, 0 when it is not one.
		int64 AxisAsNumber(const TArray<MwScriptRunner::FArg>& Args)
		{
			if (Args.IsEmpty())
			{
				return 0;
			}
			return Args[0].bText ? static_cast<int64>(FCString::Atof(*Args[0].Text)) : Args[0].Value.AsInt();
		}
	}

	// --------------------------------------------------------------------------- the references

	bool FFrameRef::Activate()
	{
		// RefData::activate (mwworld_refdata.cpp:266-277).
		if (bActivateSuppressed)
		{
			bOnActivate = true;
			bActivationBuffered = true;
			return false;
		}
		return true;
	}

	bool FFrameRef::ReadOnActivate()
	{
		// RefData::onActivate (279-284): the script reads the flag once, and reading it switches the
		// reference to script activation.
		const bool bGot = bOnActivate;
		bActivateSuppressed = true;
		bOnActivate = false;
		return bGot;
	}

	bool FFrameRef::ActivateByScript()
	{
		// RefData::activateByScript (259-264).
		const bool bGot = bActivationBuffered;
		bActivateSuppressed = false;
		bOnActivate = false;
		return bGot;
	}

	// --------------------------------------------------------------------------- the tables

	const TMap<FString, int32>& NeutralAnswers()
	{
		// NEUTRAL_ANSWERS of mwinterp.py. SayDone is 1 because nothing is saying (SoundManager::sayDone,
		// soundmanagerimp.cpp:406-416), GetAiPackageDone because there is no package to wait for, and Xbox is
		// 0 exactly as OpenMW pushes it (mwscript_miscextensions.cpp:252-260).
		static const TMap<FString, int32> Answers = {
			{ TEXT("saydone"), 1 }, { TEXT("getaipackagedone"), 1 }, { TEXT("xbox"), 0 },
		};
		return Answers;
	}

	// --------------------------------------------------------------------------- the roll

	uint64 RollSeed()
	{
		return 0x1234567890ABCDEFull;
	}

	int64 RollNext(uint64& State, int64 Limit)
	{
		// The same step as World.roll of mwinterp.py: Knuth's multiplier and increment, 64 bit wrap.
		State = 6364136223846793005ull * State + 1442695040888963407ull;
		return static_cast<int64>((State >> 33) % static_cast<uint64>(Limit));
	}

	// --------------------------------------------------------------------------- the frame

	using MwScriptRunner::FArg;
	using MwScriptRunner::FValue;
	using MwScriptRunner::FInterpreter;

	FScriptRun RunScript(IFrameWorld& World, const FString& Name, MwScriptRunner::FScriptInstance& Instance,
						 const FString& SelfRef, int32 MaxSteps, const FFrameRef* SelfFrameRef)
	{
		MwScriptProfile::FScope Scope(MwScriptProfile::Slot_RunScript);
		FScriptRun Run;
		Run.Script = Name.ToLower();
		Run.Self = SelfRef.ToLower();
		TArray<TSharedPtr<MwScript::FNode>> Body;
		FString ParseError;
		bool bParsed = false;
		{
			MwScriptProfile::FScope TreeScope(MwScriptProfile::Slot_ScriptTree);
			bParsed = World.ScriptTree(Name, Body, ParseError);
		}
		if (!bParsed)
		{
			Run.Errors.Add(ParseError.IsEmpty() ? FString(TEXT("no_script_record")) : ParseError);
			return Run;
		}
		Run.bParsed = true;
		if (Instance.GetName().IsEmpty())
		{
			Instance = World.NewInstance(Name);
		}
		FInterpreter Interpreter(World, Run.Self, Instance, MaxSteps);
		Interpreter.SetFrameWorld(&World, SelfFrameRef);
		MwScriptRunner::FReport Report;
		{
			MwScriptProfile::FScope RunScope(MwScriptProfile::Slot_InterpRun);
			Report = Interpreter.Run(Body);
		}
		// The locals stay in the instance of the reference or of the global script: the interpreter wrote there.
		Run.bCompleted = Report.bCompleted;
		Run.bReturned = Report.bReturned;
		Run.Steps = Report.Steps;
		Run.Unsupported = Report.Unsupported;
		Run.Errors = Report.Errors;
		return Run;
	}

	FFrameReport RunFrame(IFrameWorld& World, int32 MaxSteps)
	{
		FFrameReport Report;
		Report.Frame = World.FrameNumber();

		/* The global scripts, in the order of OpenMW's std::map (mwscript_globalscripts.hpp:53, run at
		   185-196): the byte order of the lower-cased name, not the order they were started in. The list is the
		   one of the start of the frame, as `list(world.global_scripts)` in the reference: a script that
		   StartScripts another one does not run it until the next frame. */
		TArray<FGlobalScriptDesc*> Descs;
		World.GlobalScriptList(Descs);
		for (FGlobalScriptDesc* Desc : Descs)
		{
			if (!Desc->bRunning)
			{
				continue;
			}
			FScriptRun Run = RunScript(World, Desc->Name, Desc->Instance,
				Desc->Target.IsEmpty() ? FString(TEXT("player")) : Desc->Target, MaxSteps);
			if (!Run.bCompleted)
			{
				// ScriptManager::run false -> GlobalScripts::run clears mRunning: not run again.
				Desc->bRunning = false;
			}
			Report.Global.Add(Run);
		}

		// The local scripts, in the order the references were added to the world.
		TArray<FFrameRef*> Refs;
		World.ActiveRefs(Refs);
		for (FFrameRef* Ref : Refs)
		{
			if (Ref->Script.IsEmpty())
			{
				continue;
			}
			Report.Local.Add(RunScript(World, Ref->Script, Ref->Instance, Ref->RefId, MaxSteps, Ref));
		}

		for (const FScriptRun& Run : Report.Global)
		{
			Report.Steps += Run.Steps;
			for (const TPair<FString, int32>& Pair : Run.Unsupported)
			{
				Report.Unsupported.FindOrAdd(Pair.Key) += Pair.Value;
			}
			for (const FString& Cause : Run.Errors)
			{
				Report.Errors.Add(Cause);
			}
		}
		for (const FScriptRun& Run : Report.Local)
		{
			Report.Steps += Run.Steps;
			for (const TPair<FString, int32>& Pair : Run.Unsupported)
			{
				Report.Unsupported.FindOrAdd(Pair.Key) += Pair.Value;
			}
			for (const FString& Cause : Run.Errors)
			{
				Report.Errors.Add(Cause);
			}
		}
		return Report;
	}
} // namespace MwScriptFrame

/* The frame names are run by the interpreter of step 24, so its members are defined in its own namespace.
   The tables and the helpers above stay in MwScriptFrame and are pulled in here. */
namespace MwScriptRunner
{
	using namespace MwScriptFrame;
	using MwScriptFrame::FrameInstructions;
	using MwScriptFrame::FrameFunctions;
	using MwScriptFrame::AxisOf;
	using MwScriptFrame::AxisAsNumber;
	using MwScriptFrame::ArgFloat;

	const TSet<FString>& UnsupportedOnceNames()
	{
		/* UNSUPPORTED_ONCE of mwinterp.py: the systems stage 5 does not have - the AI packages
		   (MWScript::Ai, extensions0.cpp:30-75), the menus and the screen (MWScript::Gui, :203-238), the
		   player controls and the camera (MWScript::Control, :131-174), the controller - plus the two neutral
		   answers of decision 4 that belong to a system the model does not have. */
		static const TSet<FString> Names = {
			TEXT("aiescort"), TEXT("aifollow"), TEXT("aitravel"), TEXT("aiwander"),
			TEXT("forcesneak"), TEXT("clearforcesneak"), TEXT("getattacked"), TEXT("getcurrentaipackage"),
			TEXT("getflee"), TEXT("gethello"), TEXT("setfight"), TEXT("setflee"), TEXT("sethello"),
			TEXT("startcombat"), TEXT("stopcombat"), TEXT("hurtstandingactor"),
			TEXT("enablebirthmenu"), TEXT("enableclassmenu"), TEXT("enableinventorymenu"),
			TEXT("enablemagicmenu"), TEXT("enablemapmenu"), TEXT("enablenamemenu"), TEXT("enableracemenu"),
			TEXT("enablerest"), TEXT("enablestatreviewmenu"), TEXT("enablestatsmenu"), TEXT("showmap"),
			TEXT("showrestmenu"), TEXT("getbuttonpressed"), TEXT("getpcsleep"), TEXT("wakeuppc"),
			TEXT("fadein"), TEXT("fadeout"), TEXT("playbink"), TEXT("streammusic"),
			TEXT("disableplayercontrols"), TEXT("disableplayerfighting"), TEXT("disableplayerjumping"),
			TEXT("disableplayermagic"), TEXT("disableplayerviewswitch"), TEXT("enableplayercontrols"),
			TEXT("enableplayerfighting"), TEXT("enableplayerjumping"), TEXT("enableplayermagic"),
			TEXT("enableplayerviewswitch"), TEXT("disableteleporting"), TEXT("enableteleporting"),
			TEXT("disablevanitymode"), TEXT("enablevanitymode"),
			TEXT("xbox"),
			TEXT("saydone"), TEXT("getaipackagedone"),
		};
		return Names;
	}

	// --------------------------------------------------------------------------- the references of a name

	const FString& FInterpreter::OwnRefOf(const TSharedPtr<MwScript::FNode>& Node, const FString& Ref) const
	{
		// The reference of an instruction whose first argument is not a reference: Rotate, SetAngle, GetAngle,
		// GetStartingAngle, GetSoundPlaying (the Transformation and Sound namespaces, extensions0.cpp:547-567,
		// 368-381). Their reference is the one written in front of the name, else the one of the script. Only a
		// frame world runs these, and there the script's own reference is already lower-cased (the id of its
		// record), so the second case is the text as it stands and the first is the node's cached lower case.
		return Node->Id.IsEmpty() ? Ref : SelfOf(Node);
	}

	FString FInterpreter::SoundRefOf(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args,
									 const FString& Ref) const
	{
		// `id->PlaySound3D "sound"`, else the optional reference "playsound3d \"cXX\"" may name, else the
		// reference of the script.
		if (!Node->Id.IsEmpty())
		{
			return SelfOf(Node);
		}
		if (Args.Num() > 1 && Args[1].bText)
		{
			const FString Named = Args[1].AsText().TrimStartAndEnd();
			if (!Named.IsEmpty())
			{
				return Named.ToLower();
			}
		}
		return Ref.ToLower();
	}

	FString FInterpreter::NamedRefOf(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args,
									 const FString& Ref) const
	{
		// Enable, Disable, Activate and Unlock: the explicit reference, else the id the instruction names,
		// else the implicit reference of the script.
		if (!Node->Id.IsEmpty())
		{
			return SelfOf(Node);
		}
		if (!Args.IsEmpty())
		{
			const FString Named = Args[0].AsText().TrimStartAndEnd();
			if (!Named.IsEmpty())
			{
				return Named.ToLower();
			}
		}
		return Ref.ToLower();
	}

	// --------------------------------------------------------------------------- the instructions

	bool FInterpreter::FrameInstruction(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args,
										const FString& Ref)
	{
		const FString& Name = Node->Name;
		if (Name == TEXT("aiwander"))
		{
			/* `aiwander` clears the current AI package of the reference (OpAiWander). The model has no
			   packages; the game world clears the follow package and answers true. */
			if (FrameWorld->ClearFollowPackage(OwnRefOf(Node, Ref)))
			{
				return true;
			}
		}
		if (!FrameInstructions().Contains(Name))
		{
			return false;
		}
		if (Name == TEXT("activate"))
		{
			/* OpenMW gates the default action on `RefData::activateByScript() || getContainerStore()`
			   (mwscript_miscextensions.cpp:276-290) and then runs `getClass().activate(ptr, player)`
			   (interpretercontext.cpp:419-429). The model has no doors, containers or activators yet - the real
			   action is portion 3 of the step - so `activate_default` is the whole of it, and the buffered flag
			   is cleared the way activateByScript clears it. */
			FString Key = NamedRefOf(Node, Args, Ref);
			FFrameRef* Target = FrameWorld->FindRef(Key);
			if (Target != nullptr)
			{
				Target->ActivateByScript();
				Key = Target->RefId.ToLower();
			}
			FrameWorld->Note(TEXT("activate_default"), { MwScriptRunner::Field(TEXT("ref"), Key) });
			FrameWorld->ActivateRequested(Key);
			return true;
		}
		if (Name == TEXT("forcegreeting"))
		{
			/* OpForceGreeting (mwscript_aiextensions.cpp): the actor the script runs on greets the player when
			   the player comes near. The reference is the one the instruction ran on - OwnRefOf, the same rule as
			   Rotate and SetAngle - and the world decides what a greeting does; the model and the frame tests
			   leave it empty. */
			FrameWorld->ForceGreetingRequested(OwnRefOf(Node, Ref));
			return true;
		}
		if (Name == TEXT("playgroup"))
		{
			if (Args.IsEmpty() || !FrameWorld->PlayActorGroup(OwnRefOf(Node, Ref), Args[0].AsText()))
			{
				Unsupported(Node, Name, *Node->Kind);
			}
			return true;
		}
		if (Name == TEXT("unlock"))
		{
			// CellRef::unlock (mwscript_miscextensions.cpp:324-331). No lock system: the entry.
			const FString Key = NamedRefOf(Node, Args, Ref);
			FFrameRef* Target = FrameWorld->FindRef(Key);
			FrameWorld->Note(TEXT("unlock"), { MwScriptRunner::Field(TEXT("ref"),
				Target != nullptr ? Target->RefId.ToLower() : Key),
				MwScriptRunner::Field(TEXT("known"), static_cast<int64>(Target != nullptr ? 1 : 0)) });
			return true;
		}
		/* StartScript and StopScript are no longer handled here: FInterpreter::Call dispatches the two to the
		   lifecycle world (FrameWorld, else GlobalScriptWorld) once, for every run. */
		if (Name == TEXT("say"))
		{
			/* DialogueManager::say (dialoguemanagerimp.cpp:633-667): OpenMW looks the topic up among the
			   dialogue of the actor, plays its sound, shows its response and runs its result script. The model
			   has no such topic here, so the entry is what the sound system of step 12 and the dialogue window
			   are given. */
			TArray<FString> Flags;
			for (int32 i = 1; i < Args.Num(); ++i)
			{
				Flags.Add(Args[i].AsText());
			}
			const FString Text = Args.IsEmpty() ? FString() : Args[0].AsText();
			FrameWorld->Note(TEXT("say"), { MwScriptRunner::Field(TEXT("ref"), Ref.ToLower()),
				MwScriptRunner::Field(TEXT("text"), Text),
				MwScriptRunner::Field(TEXT("flags"), Flags) });
			/* The first string of `Say` is the file of the voice and the second the text: OpenMW looks the first one
			   up as a dialogue topic and plays the sound of the INFO it finds (dialoguemanagerimp.cpp:633-667 over
			   SoundManager::say, soundmanagerimp.cpp:359-377); the scripts of the town write a voice file, so the
			   world plays that file at the actor and logs the text (no subtitle window yet). */
			FrameWorld->SayAt(Ref.ToLower(), Text, Args.Num() > 1 ? Args[1].AsText() : FString());
			return true;
		}
		if (Name == TEXT("rotate") || Name == TEXT("setangle"))
		{
			/* The implementation of the Transformation extensions is not in the OpenMW copy (its file is a 404), but
			   `SignRotate` swings `+2`, then `-2`, then `+2` and puts the reference back with `SetAngle, y,
			   GetStartingAngle, y`: Rotate is relative, SetAngle absolute, and the swing of the sign is a couple of
			   degrees wide, not 2 degrees a frame - so the argument of Rotate is degrees a second, which is what
			   OpenMW's OpRotate multiplies by the frame time (`value * duration`). The model of portion 2 keeps the
			   number as it stands; the world says what it does with it (ApplyRotate / ApplySetAngle). */
			const FString Key = OwnRefOf(Node, Ref);
			FFrameRef* Target = FrameWorld->FindRef(Key);
			int32 Axis = -1;
			const bool bAxis = AxisOf(Args, Axis);
			const double Angle = Args.Num() > 1 ? ArgFloat(Args[1]) : 0.0;
			if (Target == nullptr || !bAxis)
			{
				FrameWorld->Note(Name == TEXT("rotate") ? TEXT("rotate_bad") : TEXT("setangle_bad"), {
					MwScriptRunner::Field(TEXT("ref"), Key),
					MwScriptRunner::Field(TEXT("axis"), AxisAsNumber(Args)),
					MwScriptRunner::Field(TEXT("angle"), FValue(Angle)),
					MwScriptRunner::Field(TEXT("known"), static_cast<int64>(0)) });
				return true;
			}
			if (Name == TEXT("rotate"))
			{
				// The world decides: the model adds the number, the game turns by degrees per second (OpRotate).
				FrameWorld->ApplyRotate(*Target, Axis, Angle);
			}
			else
			{
				FrameWorld->ApplySetAngle(*Target, Axis, Angle);
			}
			FrameWorld->Note(Name == TEXT("rotate") ? TEXT("rotate") : TEXT("setangle"), {
				MwScriptRunner::Field(TEXT("ref"), Target->RefId),
				MwScriptRunner::Field(TEXT("axis"), static_cast<int64>(Axis)),
				MwScriptRunner::Field(TEXT("angle"), FValue(Angle)) });
			return true;
		}
		if (Name == TEXT("playsound3d") || Name == TEXT("playsound3dvp")
			|| Name == TEXT("playloopsound3d") || Name == TEXT("playloopsound3dvp"))
		{
			// extensions0.cpp:368-381: the sound id, then the volume and pitch when the VP form gives them.
			const bool bLoop = Name.StartsWith(TEXT("playloopsound"));
			const FString Sound = Args.IsEmpty() ? FString() : Args[0].AsText();
			const double Volume = Args.Num() > 1 ? ArgFloat(Args[1]) : 1.0;
			const double Pitch = Args.Num() > 2 ? ArgFloat(Args[2]) : 1.0;
			const FString Key = SoundRefOf(Node, Args, Ref);
			FFrameRef* Target = FrameWorld->FindRef(Key);
			FrameWorld->PlaySound(Target != nullptr ? Target->RefId : Key, Sound, bLoop, Volume, Pitch);
			return true;
		}
		if (Name == TEXT("stopsound"))
		{
			const FString Key = SoundRefOf(Node, Args, Ref);
			FFrameRef* Target = FrameWorld->FindRef(Key);
			FrameWorld->StopSound(Target != nullptr ? Target->RefId : Key,
				Args.IsEmpty() ? FString() : Args[0].AsText());
			return true;
		}
		return false;
	}

	// --------------------------------------------------------------------------- the functions

	bool FInterpreter::FrameFunction(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args,
									 const FString& Ref, FValue& OutValue)
	{
		const FString& Name = Node->Name;
		if (Name == TEXT("getcurrentaipackage") || Name == TEXT("getaipackagedone"))
		{
			/* The two package queries (OpGetActivePackage / OpGetAiPackageDone). The model has no
			   packages; the game world answers from the follow package. */
			bool bDone = false;
			if (FrameWorld->FollowPackageDone(OwnRefOf(Node, Ref), bDone))
			{
				OutValue = FValue(static_cast<int64>(Name == TEXT("getcurrentaipackage")
					? 3 : (bDone ? 1 : 0)));
				return true;
			}
		}
		const int32* Neutral = NeutralAnswers().Find(Name);
		if (!FrameFunctions().Contains(Name) && Neutral == nullptr)
		{
			return false;
		}
		const int32 Line = Node->Line;
		if (Neutral != nullptr)
		{
			/* Decision 4: the name is counted and written once, and the answer is neutral - unless the world has the
			   system behind the name. `SayDone` is the one of them the game has: SoundManager::sayDone answers from
			   the voice that plays at the reference (soundmanagerimp.cpp:406-416). */
			if (Name == TEXT("saydone"))
			{
				const FString Key = OwnRefOf(Node, Ref);
				if (FrameWorld->WantsSayDone(Key))
				{
					OutValue = FValue(static_cast<int64>(FrameWorld->SayDone(Key)));
					return true;
				}
			}
			// Decision 4: the name is counted and written once, and the answer is neutral.
			Unsupported(Node, Name, TEXT("call"));
			OutValue = FValue(static_cast<int64>(*Neutral));
			return true;
		}
		if (Name == TEXT("menumode"))
		{
			// OpMenuMode: WindowManager::isGuiMode (mwscript_miscextensions.cpp:93-100).
			OutValue = FValue(static_cast<int64>(FrameWorld->MenuMode() ? 1 : 0));
			return true;
		}
		if (Name == TEXT("cellchanged"))
		{
			// World::hasCellChanged (mwworld_worldimp.cpp:630-633): the flag of this frame.
			OutValue = FValue(static_cast<int64>(FrameWorld->CellChanged() ? 1 : 0));
			return true;
		}
		if (Name == TEXT("getpccell"))
		{
			const TOptional<FString>& CellName = FrameWorld->GetPCCellName();
			if (!CellName.IsSet())
			{
				return false;
			}
			bool bMatch = false;
			if (!CellName->IsEmpty() && !Args.IsEmpty())
			{
				const FString Prefix = Args[0].AsText();
				bMatch = Prefix.IsEmpty() || CellName->StartsWith(Prefix, ESearchCase::IgnoreCase);
			}
			OutValue = FValue(static_cast<int64>(bMatch));
			return true;
		}
		if (Name == TEXT("getsecondspassed"))
		{
			// OpGetSecondsPassed: getFrameDuration (mwscript_miscextensions.cpp:159-166).
			OutValue = FValue(FrameWorld->FrameDuration());
			return true;
		}
		if (Name == TEXT("onactivate"))
		{
			// OpOnActivate: RefData::onActivate, the flag read once.
			const FString Key = NamedRefOf(Node, Args, Ref);
			FFrameRef* Target = FrameWorld->FindRef(Key);
			if (Target == nullptr)
			{
				FrameWorld->Note(TEXT("unknown_reference"), { MwScriptRunner::Field(TEXT("name"), Key),
					MwScriptRunner::Field(TEXT("line"), static_cast<int64>(Line)) });
				OutValue = FValue(static_cast<int64>(0));
				return true;
			}
			OutValue = FValue(static_cast<int64>(Target->ReadOnActivate() ? 1 : 0));
			return true;
		}
		if (Name == TEXT("ondeath"))
		{
			/* OpOnDeath (mwscript_statsextensions.cpp): the pending combat death of the reference, read and
			   cleared - 1 exactly once per killing hit, 0 afterwards. The implicit reference of a local script is
			   the frame reference the run was given, so the flag is read from that very reference and not from
			   whatever name resolves to; an explicit target and a global script go through the name lookup. */
			const FFrameRef* Target = (Node->Id.IsEmpty() && Args.IsEmpty()) ? FrameRef : nullptr;
			FString Key;
			if (Target == nullptr)
			{
				Key = NamedRefOf(Node, Args, Ref);
				Target = FrameWorld->FindRef(Key);
			}
			if (Target == nullptr)
			{
				FrameWorld->Note(TEXT("unknown_reference"), { MwScriptRunner::Field(TEXT("name"), Key),
					MwScriptRunner::Field(TEXT("line"), static_cast<int64>(Line)) });
				OutValue = FValue(static_cast<int64>(0));
				return true;
			}
			OutValue = FValue(static_cast<int64>(FrameWorld->ConsumeActorDeath(*Target) ? 1 : 0));
			return true;
		}
		if (Name == TEXT("hitonme"))
		{
			/* OpHitOnMe (mwscript_statsextensions.cpp): the last-hit item of the reference, read and cleared -
			   1 exactly once per hit of the weapon named in the argument, 0 afterwards. The implicit reference
			   of a local script is the frame reference the run was given; an explicit target goes through the
			   name lookup of the reference the instruction names. */
			const FFrameRef* Target = Node->Id.IsEmpty() ? FrameRef : nullptr;
			if (Target == nullptr)
			{
				Target = FrameWorld->FindRef(OwnRefOf(Node, Ref));
			}
			OutValue = FValue(static_cast<int64>(Target != nullptr && !Args.IsEmpty()
				&& FrameWorld->ConsumeActorHit(*Target, Args[0].AsText()) ? 1 : 0));
			return true;
		}
		if (Name == TEXT("getdisabled"))
		{
			// OpGetDisabled: !RefData::isEnabled.
			const FString Key = NamedRefOf(Node, Args, Ref);
			FFrameRef* Target = FrameWorld->FindRef(Key);
			OutValue = FValue(static_cast<int64>(Target != nullptr ? (Target->bDisabled ? 1 : 0)
				: (World.IsDisabled(Key) ? 1 : 0)));
			return true;
		}
		if (Name == TEXT("getdistance"))
		{
			/* OpGetDistance (the implementation is not in the OpenMW copy): the distance of the script's
			   reference and the one named, the player for "player". OpenMW subtracts the half extents of the
			   two collision boxes; the model has none. */
			const FString Target = Args.IsEmpty() ? FString() : Args[0].AsText();
			double Distance = 0.0;
			const FFrameRef* PlacedRef = Node->Id.IsEmpty() ? FrameRef : nullptr;
			if (!FrameWorld->DistanceFrom(OwnRefOf(Node, Ref), Target, Distance, PlacedRef))
			{
				FrameWorld->Note(TEXT("unknown_reference"), { MwScriptRunner::Field(TEXT("name"), Target),
					MwScriptRunner::Field(TEXT("line"), static_cast<int64>(Line)) });
				/* A missing target has no position, so its distance is undefined. Reporting the largest
				   finite float instead of 0 keeps proximity checks (distance comparisons against a
				   threshold) from wrongly firing as if the target were right next to the reference;
				   no real distance can reach float max. */
				OutValue = FValue(static_cast<double>(TNumericLimits<float>::Max()));
				return true;
			}
			OutValue = FValue(Distance);
			return true;
		}
		if (Name == TEXT("scriptrunning"))
		{
			// OpScriptRunning: GlobalScripts::isRunning.
			OutValue = FValue(static_cast<int64>(
				FrameWorld->ScriptRunning(Args.IsEmpty() ? FString() : Args[0].AsText()) ? 1 : 0));
			return true;
		}
		if (Name == TEXT("random"))
		{
			// OpRandom: a float in [0, limit); a negative limit ends the script.
			const int64 Limit = Args.IsEmpty() ? 0 : Args[0].AsInt();
			if (Limit < 0)
			{
				Stop(TEXT("random_argument_out_of_range"), Line);
				OutValue = FValue(static_cast<int64>(0));
				return true;
			}
			OutValue = FValue(static_cast<double>(FrameWorld->Roll(Limit)));
			return true;
		}
		if (Name == TEXT("getstandingpc"))
		{
			// OpGetStandingPc: how many player instances stand on the reference (world->getPlayerStandingOn).
			OutValue = FValue(static_cast<int64>(0));
			return true;
		}
		if (Name == TEXT("getangle") || Name == TEXT("getstartingangle"))
		{
			const FString Key = OwnRefOf(Node, Ref);
			FFrameRef* Target = FrameWorld->FindRef(Key);
			int32 Axis = -1;
			const bool bAxis = AxisOf(Args, Axis);
			if (Target == nullptr || !bAxis)
			{
				FrameWorld->Note(TEXT("unknown_reference"), { MwScriptRunner::Field(TEXT("name"), Key),
					MwScriptRunner::Field(TEXT("line"), static_cast<int64>(Line)) });
				OutValue = FValue(static_cast<int64>(0));
				return true;
			}
			const FVector& Rot = Name == TEXT("getstartingangle") ? Target->StartRot : Target->Rot;
			OutValue = FValue(Rot[Axis]);
			return true;
		}
		if (Name == TEXT("getsoundplaying"))
		{
			// SoundManager::getSoundPlaying (soundmanagerimp.cpp:705-715).
			const FString Key = OwnRefOf(Node, Ref);
			FFrameRef* Target = FrameWorld->FindRef(Key);
			OutValue = FValue(static_cast<int64>(FrameWorld->SoundPlaying(
				Target != nullptr ? Target->RefId : Key,
				Args.IsEmpty() ? FString() : Args[0].AsText()) ? 1 : 0));
			return true;
		}
		if (Name == TEXT("unlock"))
		{
			// `Unlock` used as a name: the instruction has no value, and OpenMW pushes nothing.
			FrameInstruction(Node, Args, Ref);
			OutValue = FValue(static_cast<int64>(0));
			return true;
		}
		return false;
	}
} // namespace MwScriptRunner
