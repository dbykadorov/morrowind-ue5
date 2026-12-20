// Copyright (c) Morrowind Contributors. See LICENSE.

#include "World/MwScriptRunner.h"

#include "World/MwScriptFrame.h"
#include "World/MwScriptProfile.h"

/* The port of tools/tes3tool/mwinterp.py: the tree of Data/MwScript.cpp walked against an IWorld. The
   OpenMW sources the Python cites are cited here too, so a rule can be looked up on both sides.

   Nothing in this file knows about UObjects or about a game: the world is the interface of the header, and
   the tests hand a fake one (Tests/MwScriptRunnerTest.cpp), the way MwDialogueFake does for the dialogue. */

namespace MwScriptRunner
{
	namespace
	{
		/* The instructions and functions this interpreter runs - SUPPORTED_INSTRUCTIONS of mwinterp.py.
		   Anything else is recorded as unsupported and the script goes on. */
		const TSet<FString>& SupportedInstructions()
		{
			static const TSet<FString> Names = {
				TEXT("journal"), TEXT("getjournalindex"), TEXT("additem"), TEXT("removeitem"),
				TEXT("getitemcount"), TEXT("addtopic"), TEXT("moddisposition"), TEXT("getdisposition"),
				TEXT("goodbye"), TEXT("choice"),
				// Step 24 portion 4, decision 6: the rest of the dialogue instructions of the ring quest.
				TEXT("setdisposition"), TEXT("modreputation"), TEXT("pcraiserank"), TEXT("pcjoinfaction"),
				TEXT("modpcfacrep"), TEXT("enable"), TEXT("disable"),
			};
			return Names;
		}

		/* Runtime step 41: the name of a stat function of MWScript::Stats - getX, setX, modX, modcurrentX and
		   getXgetratio - split into the stat and what is done with it. False for any other name; whether X is a
		   stat at all is MwStats::ScriptStat's business. */
		bool StatCall(const FString& Name, FString& OutStat, EMwStatOp& OutOp)
		{
			const FString Lower = Name.ToLower();
			if (Lower.StartsWith(TEXT("modcurrent")))
			{
				OutStat = Lower.Mid(10);
				OutOp = EMwStatOp::ModCurrent;
			}
			else if (Lower.StartsWith(TEXT("get")) && Lower.EndsWith(TEXT("getratio")) && Lower.Len() > 11)
			{
				OutStat = Lower.Mid(3, Lower.Len() - 11);
				OutOp = EMwStatOp::GetRatio;
			}
			else if (Lower.StartsWith(TEXT("get")))
			{
				OutStat = Lower.Mid(3);
				OutOp = EMwStatOp::Get;
			}
			else if (Lower.StartsWith(TEXT("set")))
			{
				OutStat = Lower.Mid(3);
				OutOp = EMwStatOp::Set;
			}
			else if (Lower.StartsWith(TEXT("mod")))
			{
				OutStat = Lower.Mid(3);
				OutOp = EMwStatOp::Mod;
			}
			else
			{
				return false;
			}
			return OutStat == TEXT("level") || OutStat == TEXT("health") || OutStat == TEXT("magicka")
				|| OutStat == TEXT("fatigue") || MwStats::AttributeIndex(OutStat) >= 0 || MwStats::SkillIndex(OutStat) >= 0;
		}

		// SUPPORTED_STATEMENTS of mwinterp.py: the statement kinds of the subset.
		const TSet<FString>& SupportedStatements()
		{
			static const TSet<FString> Kinds = {
				TEXT("declare"), TEXT("set"), TEXT("if"), TEXT("while"), TEXT("return"),
				TEXT("messagebox"), TEXT("expr"), TEXT("instruction"), TEXT("call"),
			};
			return Kinds;
		}

		// The type character of a declaration: "short", "long" or "float" as 's', 'l' or 'f'.
		TCHAR TypeChar(const FString& Type)
		{
			if (Type == TEXT("float")) { return TEXT('f'); }
			if (Type == TEXT("long")) { return TEXT('l'); }
			return TEXT('s');
		}

		// A text value of the action log, quoted the way _fmt_value of mwinterp.py quotes it.
		FString Quoted(const FString& Value)
		{
			FString Out = TEXT("\"");
			for (int32 i = 0; i < Value.Len(); ++i)
			{
				if (Value[i] == TEXT('\\') || Value[i] == TEXT('"'))
				{
					Out += TEXT("\\");
				}
				Out += Value[i];
			}
			return Out + TEXT("\"");
		}
	}

	// --------------------------------------------------------------------------- the value

	FString FValue::Text() const
	{
		/* The tag decides the shape, not the member: a short or long global carries its value in the float
		   member (GlobalInteger) and is an integer for every opcode, for the store and for the log. */
		return bFloat ? MwScript::FormatFloat(AsFloat()) : FString::Printf(TEXT("%lld"), AsInt());
	}

	// --------------------------------------------------------------------------- the action log as text

	FString Field(const TCHAR* Key, int64 Value)
	{
		return FString(Key) + TEXT("=") + FString::Printf(TEXT("%lld"), Value);
	}

	FString Field(const TCHAR* Key, const FValue& Value)
	{
		return FString(Key) + TEXT("=") + Value.Text();
	}

	FString Field(const TCHAR* Key, const FString& Value)
	{
		return FString(Key) + TEXT("=") + Quoted(Value);
	}

	FString Field(const TCHAR* Key, const TArray<FString>& Values)
	{
		TArray<FString> Parts;
		for (const FString& One : Values)
		{
			Parts.Add(Quoted(One));
		}
		return FString(Key) + TEXT("=[") + FString::Join(Parts, TEXT(", ")) + TEXT("]");
	}

	FString EntryText(const TCHAR* Kind, const TArray<FString>& Fields)
	{
		FString Line(Kind);
		for (const FString& One : Fields)
		{
			Line += TEXT(" ") + One;
		}
		return Line;
	}

	FString GoldId(const FString& Item)
	{
		// The inventory key of an item id, as _gold of mwinterp.py: lower-cased, since ContainerStore compares
		// ids with Misc::StringUtils::ciEqual, then the gold_005/010/025/100 folding of OpAddItem, OpRemoveItem
		// and OpGetItemCount (mwscript_containerextensions.cpp).
		const FString Lower = Item.ToLower();
		if (Lower == TEXT("gold_005") || Lower == TEXT("gold_010") || Lower == TEXT("gold_025")
			|| Lower == TEXT("gold_100"))
		{
			return TEXT("gold_001");
		}
		return Lower;
	}

	// --------------------------------------------------------------------------- the instance

	void FScriptInstance::AddDeclared(const TMap<FString, TCHAR>& InTypes)
	{
		for (const TPair<FString, TCHAR>& Pair : InTypes)
		{
			Declare(Pair.Value, Pair.Key);
		}
	}

	void FScriptInstance::Declare(TCHAR Type, const FString& VarName)
	{
		const FString Key = VarName.ToLower();
		Types.Add(Key, Type);
		// The value of a name that is already there is kept: declare only sets the type (Locals::declare).
		Values.FindOrAdd(Key, Type == TEXT('f') ? FValue(0.0) : FValue(static_cast<int64>(0)));
		bDirty = true;
	}

	FValue FScriptInstance::Get(const FString& VarName) const
	{
		const FString Key = VarName.ToLower();
		const TCHAR* Type = Types.Find(Key);
		const FValue* Found = Values.Find(Key);
		if (Type != nullptr && *Type == TEXT('f'))
		{
			return FValue(Found != nullptr ? Found->AsFloat() : 0.0);
		}
		return FValue(Found != nullptr ? Found->AsInt() : static_cast<int64>(0));
	}

	void FScriptInstance::Set(const FString& VarName, const FValue& Value)
	{
		const FString Key = VarName.ToLower();
		const TCHAR* Declared = Types.Find(Key);
		const TCHAR Type = Declared != nullptr ? *Declared : TEXT('s');
		Values.Add(Key, Type == TEXT('f') ? FValue(Value.AsFloat()) : FValue(Value.AsInt()));
		if (Declared == nullptr)
		{
			Types.Add(Key, TEXT('s'));
		}
		bDirty = true;
	}

	// --------------------------------------------------------------------------- the runner

	FReport FInterpreter::Run(const TArray<TSharedPtr<MwScript::FNode>>& Body)
	{
		Block(Body);
		Report.bCompleted = Report.Errors.IsEmpty();
		Report.Steps = Steps;
		return Report;
	}

	void FInterpreter::Block(const TArray<TSharedPtr<MwScript::FNode>>& Body)
	{
		for (const TSharedPtr<MwScript::FNode>& Node : Body)
		{
			Statement(Node);
			if (Status != EStatus::Ok)
			{
				return;
			}
		}
	}

	void FInterpreter::Statement(const TSharedPtr<MwScript::FNode>& Node)
	{
		if (!Node.IsValid() || Status != EStatus::Ok)
		{
			return;
		}
		const FString& Kind = Node->Kind;
		Step();
		if (Status != EStatus::Ok)
		{
			return;
		}
		if (!SupportedStatements().Contains(Kind))
		{
			// A statement kind that is not one of the statements of the subset.
			NoteUnsupported(TEXT("statement ") + Kind, Node->Line, TEXT(""));
			return;
		}
		if (Kind == TEXT("declare"))
		{
			Instance.Declare(TypeChar(Node->Type), Node->Name);
			return;
		}
		if (Kind == TEXT("set"))
		{
			Set(Node);
			return;
		}
		if (Kind == TEXT("if"))
		{
			for (const MwScript::FClause& Clause : Node->Clauses)
			{
				if (Test(Clause.Test))
				{
					Block(Clause.Body);
					return;
				}
				if (Status != EStatus::Ok)
				{
					return;
				}
			}
			if (Node->Else.IsValid())
			{
				Block(*Node->Else);
			}
			return;
		}
		if (Kind == TEXT("while"))
		{
			while (Status == EStatus::Ok)
			{
				if (!Test(Node->Test))
				{
					break;
				}
				if (Status != EStatus::Ok)
				{
					break;
				}
				Step();
				if (Status != EStatus::Ok)
				{
					break;
				}
				Block(Node->Body);
			}
			return;
		}
		if (Kind == TEXT("return"))
		{
			// OpReturn: setPC(-1), so the rest of the script is not run.
			Status = EStatus::Return;
			Report.bReturned = true;
			return;
		}
		if (Kind == TEXT("messagebox"))
		{
			MessageBox(Node);
			return;
		}
		if (Kind == TEXT("instruction") || Kind == TEXT("call"))
		{
			Call(Node);
			return;
		}
		if (Kind == TEXT("expr"))
		{
			Expr(Node->Expr);
		}
	}

	void FInterpreter::Set(const TSharedPtr<MwScript::FNode>& Node)
	{
		const TSharedPtr<MwScript::FNode> Target = Node->Target;
		const FValue Value = Expr(Node->Value);
		if (Status != EStatus::Ok || !Target.IsValid())
		{
			return;
		}
		if (Target->Kind == TEXT("member"))
		{
			// The members of extensions0.cpp: the world model has no such fields.
			Unsupported(Node, TEXT("member ") + Target->Id + TEXT(".") + Target->Member, TEXT("set"));
			return;
		}
		const FString& Name = Target->Name;
		if (Instance.Has(Name))
		{
			Instance.Set(Name, Value);
			if (World.WantsNotes())
			{
				World.Note(TEXT("set_local"), { Field(TEXT("script"), Instance.GetName()),
					Field(TEXT("name"), Name), Field(TEXT("value"), Value) });
			}
			return;
		}
		if (World.HasGlobal(Name))
		{
			World.SetGlobal(Name, Value);
			return;
		}
		// LineParser: "Unknown variable", and the line is skipped.
		World.Note(TEXT("unknown_variable"), { Field(TEXT("name"), Name), Field(TEXT("line"), static_cast<int64>(Node->Line)) });
	}

	void FInterpreter::MessageBox(const TSharedPtr<MwScript::FNode>& Node)
	{
		// lineparser.cpp: the message and up to N buttons, all names.
		World.ShowMessageBox(Node->Message, Node->Buttons);
	}

	FArg FInterpreter::Arg(const TSharedPtr<MwScript::FNode>& Node)
	{
		FArg Out;
		if (!Node.IsValid())
		{
			return Out;
		}
		if (Node->Kind == TEXT("string") || Node->Kind == TEXT("id") || Node->Kind == TEXT("discarded"))
		{
			Out.bText = true;
			Out.Text = Node->Text;
			return Out;
		}
		Out.Value = Expr(Node);
		return Out;
	}

	const FString& FInterpreter::SelfOf(const TSharedPtr<MwScript::FNode>& Node) const
	{
		// The explicit reference of `id->method`, the actor of the dialogue otherwise
		// (InterpreterContext(&actor.getRefData().getLocals(), actor) of dialoguemanagerimp.cpp). Portion 4: the
		// lower-cased id of a node is kept in the node, which belongs to a tree parsed once, so an instruction
		// that runs every frame does not make a lower-cased copy of the name again every frame.
		if (Node->Id.IsEmpty())
		{
			return SelfRef;
		}
		if (Node->LowerId.IsEmpty())
		{
			Node->LowerId = Node->Id.ToLower();
		}
		return Node->LowerId;
	}

	/* Runtime combat: the stat of one placed reference through the frame world. The implicit reference of the
	   run takes its own frame reference - the local script of a placed actor reads and changes the stats of
	   that very reference, not of whatever name resolves to; an explicit reference is looked up with FindRef.
	   False - no frame world, no such reference, or the world has no per-reference stats for it - and the
	   caller keeps the World-level GetActorStat / ChangeActorStat path, which stays the canonical one for the
	   player. */
	bool FInterpreter::PlacedStat(const TSharedPtr<MwScript::FNode>& Node, const FString& Ref, bool bExplicit,
								  const FString& Stat, EMwStatOp Op, float Input, float& Out)
	{
		if (FrameWorld == nullptr)
		{
			return false;
		}
		const MwScriptFrame::FFrameRef* Target = bExplicit ? FrameWorld->FindRef(Ref) : FrameRef;
		if (Target == nullptr)
		{
			return false;
		}
		return FrameWorld->PlacedActorStat(*Target, Stat, Op, Input, Out);
	}

	void FInterpreter::Call(const TSharedPtr<MwScript::FNode>& Node)
	{
		MwScriptProfile::FScope Scope(MwScriptProfile::Slot_Call);
		const FString& Name = Node->Name;
		const FString Ref = SelfOf(Node);
		// The arguments are evaluated before the name is looked at, so an unknown instruction still runs the
		// functions its arguments call.
		TArray<FArg> Args;
		for (const TSharedPtr<MwScript::FNode>& One : Node->Args)
		{
			Args.Add(Arg(One));
			if (Status != EStatus::Ok)
			{
				return;
			}
		}
		/* The lifecycle dispatch: StartScript and StopScript go to the frame world of the run, or to the frame
		   world of the global scripts when the run has none of its own (a dialogue result script). Handled here
		   once, with the same reference and arguments the frame instruction used; with no world at all the two
		   names stay unsupported, as before. */
		MwScriptFrame::IFrameWorld* Lifecycle = FrameWorld != nullptr ? FrameWorld : GlobalScriptWorld;
		if (Lifecycle != nullptr)
		{
			if (Name == TEXT("startscript"))
			{
				// GlobalScripts::addScript of the reference the instruction ran on.
				Lifecycle->StartScript(Args.IsEmpty() ? FString() : Args[0].AsText(), Ref);
				return;
			}
			if (Name == TEXT("stopscript"))
			{
				Lifecycle->StopScript(Args.IsEmpty() ? FString() : Args[0].AsText());
				return;
			}
		}
		if (FrameWorld != nullptr && FrameInstruction(Node, Args, Ref))
		{
			// The instructions of decision 5 of the step 25 design, installed only on a frame world.
			return;
		}
		if (Name == TEXT("aifollowcell"))
		{
			if (Args.Num() >= 6 && Args[0].AsText().Equals(TEXT("player"), ESearchCase::IgnoreCase)
				&& Args[2].AsInt() == 0)
			{
				const auto ArgNumber = [&Args](int32 Index)
				{
					return Args[Index].bText ? FCString::Atod(*Args[Index].Text) : Args[Index].Value.AsFloat();
				};
				if (World.BeginPlayerFollow(Ref, Args[1].AsText(), FVector(ArgNumber(3), ArgNumber(4), ArgNumber(5))))
				{
					return;
				}
			}
			Unsupported(Node, Name, *Node->Kind);
			return;
		}
		if (Name == TEXT("aifollow"))
		{
			/* AiFollow Player 0 0 0 0 with an optional trailing reset 0: the general, indefinite follow of the
			   player. The numbers are read the way aifollowcell reads them - a text argument as a number, an
			   expression as its float - and every one of them (the destination and the duration slots alike)
			   has to be zero, so a call that asks for a destination, a duration, or anything else is left
			   unsupported. The world records the follow with an empty destination and follows the player for as
			   long as the record lives. */
			if (Args.Num() == 5 || Args.Num() == 6)
			{
				const auto ArgNumber = [&Args](int32 Index)
				{
					return Args[Index].bText ? FCString::Atod(*Args[Index].Text) : Args[Index].Value.AsFloat();
				};
				if (Args[0].AsText().Equals(TEXT("player"), ESearchCase::IgnoreCase)
					&& ArgNumber(1) == 0. && ArgNumber(2) == 0. && ArgNumber(3) == 0. && ArgNumber(4) == 0.
					&& (Args.Num() == 5 || ArgNumber(5) == 0.))
				{
					if (World.BeginPlayerFollow(Ref, FString(), FVector::ZeroVector))
					{
						return;
					}
				}
			}
			Unsupported(Node, Name, *Node->Kind);
			return;
		}
		if (Name.Equals(TEXT("disableplayercontrols"), ESearchCase::IgnoreCase)
			|| Name.Equals(TEXT("enableplayercontrols"), ESearchCase::IgnoreCase))
		{
			// Runtime step 45: the real player input lock, as the menus and dialogues of the vanilla scripts use it.
			const bool bDisable = Name.Equals(TEXT("disableplayercontrols"), ESearchCase::IgnoreCase);
			if (!World.SetPlayerControlsLocked(bDisable))
			{
				Unsupported(Node, Name, *Node->Kind);
			}
			return;
		}
		if (Name.Equals(TEXT("showrestmenu"), ESearchCase::IgnoreCase))
		{
			// Runtime step 42: the bed scripts (Bed_Standard): the rest window, sleeping allowed.
			if (!World.ShowRestMenu())
			{
				Unsupported(Node, Name, *Node->Kind);
			}
			return;
		}
		if (Name.Equals(TEXT("addspell"), ESearchCase::IgnoreCase)
			|| Name.Equals(TEXT("removespell"), ESearchCase::IgnoreCase))
		{
			// Runtime step 45: AddSpell / RemoveSpell over the known spells of the reference.
			const bool bAdd = Name.Equals(TEXT("addspell"), ESearchCase::IgnoreCase);
			const FString SpellId = Args.Num() > 0 ? Args[0].AsText() : FString();
			if (!World.ChangeKnownSpell(Ref, SpellId, bAdd))
			{
				Unsupported(Node, Name, *Node->Kind);
			}
			return;
		}
		if (Name.Equals(TEXT("cast"), ESearchCase::IgnoreCase))
		{
			/* Cast "spell" "target" (shrine_stopmoon_sp: `Cast shrine_stopmoon_sp Player` after the potion is
			   consumed). The world decides what a spell can carry - the narrow Levitation slice at the explicit
			   player target - and a world that cannot leaves the name unsupported, as before. */
			const FString SpellId = Args.Num() > 0 ? Args[0].AsText() : FString();
			const FString Target = Args.Num() > 1 ? Args[1].AsText() : FString();
			if (!World.CastSpell(SpellId, Target))
			{
				Unsupported(Node, Name, *Node->Kind);
			}
			return;
		}
		if (Name.Equals(TEXT("positioncell"), ESearchCase::IgnoreCase))
		{
			/* PositionCell x y z yaw "cell" - the parser's "ffffczz": the four floats, the cell id, and the
			   two discarded tokens the real files sometimes carry, so five arguments at least. The numbers
			   are read the way aifollowcell reads them: a text argument as a number, an expression as its
			   float. The world moves the reference - the player as a deferred travel, an already-loaded actor
			   in place; a world that cannot (a test world, no game instance) leaves the name unsupported,
			   as before. */
			if (Args.Num() >= 5)
			{
				const auto ArgNumber = [&Args](int32 Index)
				{
					return Args[Index].bText ? FCString::Atod(*Args[Index].Text) : Args[Index].Value.AsFloat();
				};
				const FVector PositionMw(ArgNumber(0), ArgNumber(1), ArgNumber(2));
				if (World.PositionReferenceInCell(Ref, Args[4].AsText(), PositionMw, ArgNumber(3)))
				{
					return;
				}
			}
			Unsupported(Node, Name, *Node->Kind);
			return;
		}
		FString Stat;
		EMwStatOp StatOp = EMwStatOp::Get;
		if (StatCall(Name, Stat, StatOp) && StatOp != EMwStatOp::Get && StatOp != EMwStatOp::GetRatio)
		{
			// Runtime step 41: SetHealth, ModStrength, ModCurrentFatigue... on the actor of the reference.
			const float Value = Args.Num() > 0 ? static_cast<float>(Args[0].bText ? FCString::Atod(*Args[0].Text)
																				   : Args[0].Value.AsFloat()) : 0.f;
			float Unused = 0.f;
			if (PlacedStat(Node, Ref, Node->Id.IsEmpty(), Stat, StatOp, Value, Unused)
				|| World.ChangeActorStat(Ref, Stat, StatOp, Value))
			{
				return;
			}
			Unsupported(Node, Name, *Node->Kind);
			return;
		}
		if (Name.Equals(TEXT("setfight"), ESearchCase::IgnoreCase)
			|| Name.Equals(TEXT("modfight"), ESearchCase::IgnoreCase)
			|| Name.Equals(TEXT("startcombat"), ESearchCase::IgnoreCase)
			|| Name.Equals(TEXT("stopcombat"), ESearchCase::IgnoreCase))
		{
			/* Runtime combat: SetFight / ModFight take the fight percentage as the first argument
			   (extensions0.cpp registers them with an 's' argument); StartCombat takes only the literal
			   "player" - the player-versus-actor start - and StopCombat takes no argument. The world writes
			   the override of the placed reference; a world that cannot (a test world, no game instance,
			   an unknown or unloaded reference) leaves the name unsupported, as before. */
			const FString Lower = Name.ToLower();
			if (Lower == TEXT("setfight") || Lower == TEXT("modfight"))
			{
				const int32 Amount = Args.Num() > 0 ? static_cast<int32>(Args[0].AsInt()) : 0;
				if (World.CommandActorCombat(Ref, Lower, Amount))
				{
					return;
				}
			}
			else if (Lower == TEXT("startcombat"))
			{
				if (Args.Num() > 0 && Args[0].AsText().Equals(TEXT("player"), ESearchCase::IgnoreCase)
					&& World.CommandActorCombat(Ref, Lower, 0))
				{
					return;
				}
			}
			else if (Args.IsEmpty() && World.CommandActorCombat(Ref, Lower, 0))
			{
				return;
			}
			Unsupported(Node, Name, *Node->Kind);
			return;
		}
		if (!SupportedInstructions().Contains(Name))
		{
			Unsupported(Node, Name, *Node->Kind);
			return;
		}
		if (Name == TEXT("journal")) { DoJournal(Node, Args, Ref); }
		else if (Name == TEXT("additem")) { DoAddItem(Node, Args, Ref); }
		else if (Name == TEXT("removeitem")) { DoRemoveItem(Node, Args, Ref); }
		else if (Name == TEXT("addtopic")) { DoAddTopic(Node, Args, Ref); }
		else if (Name == TEXT("moddisposition")) { DoModDisposition(Node, Args, Ref); }
		else if (Name == TEXT("setdisposition")) { DoSetDisposition(Node, Args, Ref); }
		else if (Name == TEXT("modreputation")) { DoModReputation(Node, Args, Ref); }
		else if (Name == TEXT("pcjoinfaction")) { DoPcJoinFaction(Node, Args, Ref); }
		else if (Name == TEXT("pcraiserank")) { DoPcRaiseRank(Node, Args, Ref); }
		else if (Name == TEXT("modpcfacrep")) { DoModPcFactionRep(Node, Args, Ref); }
		else if (Name == TEXT("enable")) { DoEnableDisable(Node, Args, false); }
		else if (Name == TEXT("disable")) { DoEnableDisable(Node, Args, true); }
		else if (Name == TEXT("goodbye")) { DoGoodbye(Node, Args, Ref); }
		else if (Name == TEXT("choice")) { DoChoice(Node, Args, Ref); }
		// GetJournalIndex, GetItemCount and GetDisposition as statements push nothing: their value is read
		// where an expression uses them (the empty handlers of mwinterp.py).
	}

	void FInterpreter::DoJournal(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args,
		const FString& Ref)
	{
		const FString Topic = Args.Num() > 0 ? Args[0].AsText() : FString();
		const int32 Index = Args.Num() > 1 ? static_cast<int32>(Args[1].AsInt()) : 0;
		// mwscript_dialogueextensions.cpp: the actor of the explicit reference, the player when there is none.
		const FString Actor = Ref.IsEmpty() ? FString(TEXT("player")) : Ref;
		if (!World.AddJournalEntry(Topic, Index, Actor))
		{
			World.Note(TEXT("journal_unknown_entry"), { Field(TEXT("topic"), Topic),
				Field(TEXT("index"), static_cast<int64>(Index)), Field(TEXT("actor"), Actor) });
		}
	}

	void FInterpreter::DoAddItem(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args,
		const FString& Ref)
	{
		const FString Item = Args.Num() > 0 ? Args[0].AsText() : FString();
		int64 Count = Args.Num() > 1 ? Args[1].AsInt() : 0;
		if (Count < 0)
		{
			Count = Count & 0xFFFF;  // static_cast<uint16_t> of OpAddItem
		}
		if (Count == 0)
		{
			World.Note(TEXT("additem_noop"), { Field(TEXT("ref"), Ref), Field(TEXT("item"), GoldId(Item)),
				Field(TEXT("count"), static_cast<int64>(0)) });
			return;
		}
		World.AddItem(Ref, Item, Count);
	}

	void FInterpreter::DoRemoveItem(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args,
		const FString& Ref)
	{
		const FString Item = Args.Num() > 0 ? Args[0].AsText() : FString();
		int64 Count = Args.Num() > 1 ? Args[1].AsInt() : 0;
		if (Count < 0)
		{
			Count = Count & 0xFFFF;
		}
		if (Count == 0)
		{
			World.Note(TEXT("removeitem_noop"), { Field(TEXT("ref"), Ref), Field(TEXT("item"), GoldId(Item)),
				Field(TEXT("count"), static_cast<int64>(0)) });
			return;
		}
		World.RemoveItem(Ref, Item, Count);
	}

	void FInterpreter::DoAddTopic(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args,
		const FString& Ref)
	{
		World.AddTopic(Args.Num() > 0 ? Args[0].AsText() : FString());
	}

	void FInterpreter::DoModDisposition(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args,
		const FString& Ref)
	{
		World.ModDisposition(Ref, Args.Num() > 0 ? Args[0].AsInt() : 0);
	}

	void FInterpreter::DoSetDisposition(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args,
		const FString& Ref)
	{
		// OpSetDisposition of mwscript_statsextensions.cpp:719-733: setBaseDisposition, for an NPC only.
		World.SetDisposition(Ref, Args.Num() > 0 ? Args[0].AsInt() : 0);
	}

	void FInterpreter::DoModReputation(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args,
		const FString& Ref)
	{
		// OpModReputation of mwscript_dialogueextensions.cpp:160-171: reputation + value, not clamped.
		World.ModReputation(Ref, Args.Num() > 0 ? Args[0].AsInt() : 0);
	}

	// The faction of PCRaiseRank, PCJoinFaction and ModPCFacRep: their own argument, else the faction of
	// the actor of the dialogue (getDialogueActorFaction of mwscript_dialogueextensions.cpp). The empty
	// string is the empty faction of OpenMW, which the world logs and does nothing for.
	static FString FactionArg(const TArray<FArg>& Args, int32 Index, const FString& Ref, IWorld& World)
	{
		if (Args.Num() > Index)
		{
			return Args[Index].AsText().ToLower();
		}
		FString Faction;
		return World.ActorFaction(Ref, Faction) ? Faction.ToLower() : FString();
	}

	void FInterpreter::DoPcJoinFaction(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args,
		const FString& Ref)
	{
		// "pcjoinfaction": ("i", "", "/S", False) of mwscript.py: the faction may be left out.
		World.PcJoinFaction(Ref, FactionArg(Args, 0, Ref, World));
	}

	void FInterpreter::DoPcRaiseRank(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args,
		const FString& Ref)
	{
		World.PcRaiseRank(Ref, FactionArg(Args, 0, Ref, World));
	}

	void FInterpreter::DoModPcFactionRep(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args,
		const FString& Ref)
	{
		// "modpcfacrep": ("i", "", "l/c", False): the value first, then the faction as an id.
		const int64 Value = Args.Num() > 0 ? Args[0].AsInt() : 0;
		World.ModPcFactionRep(Ref, FactionArg(Args, 1, Ref, World), Value);
	}

	void FInterpreter::DoEnableDisable(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args,
		bool bDisable)
	{
		/* The reference the instruction works on: `id->Enable` (the explicit reference), else the optional
		   string of "enable": ("i", "", "x", False) - `Enable "id"` - else the implicit reference of the
		   result script, the actor of the dialogue. */
		FString Ref = SelfOf(Node);
		if (Node->Id.IsEmpty() && Args.Num() > 0)
		{
			const FString Named = Args[0].AsText().TrimStartAndEnd();
			if (!Named.IsEmpty())
			{
				Ref = Named.ToLower();
			}
		}
		World.SetDisabled(Ref, bDisable);
	}

	void FInterpreter::DoGoodbye(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args,
		const FString& Ref)
	{
		World.Goodbye(Ref);
	}

	void FInterpreter::DoChoice(const TSharedPtr<MwScript::FNode>& Node, const TArray<FArg>& Args,
		const FString& Ref)
	{
		// OpChoice: pairs of (text, index); a trailing text without an index gets index 1.
		for (int32 i = 0; i < Args.Num(); i += 2)
		{
			const FString Text = Args[i].AsText();
			const int64 Choice = (i + 1 < Args.Num()) ? Args[i + 1].AsInt() : 1;
			World.AddChoice(Text, Choice);
		}
	}

	FValue FInterpreter::CallFunction(const TSharedPtr<MwScript::FNode>& Node, const FString& Ref)
	{
		MwScriptProfile::FScope Scope(MwScriptProfile::Slot_Call);
		const FString& Name = Node->Name;
		TArray<FArg> Args;
		for (const TSharedPtr<MwScript::FNode>& One : Node->Args)
		{
			Args.Add(Arg(One));
			if (Status != EStatus::Ok)
			{
				return FValue(static_cast<int64>(0));
			}
		}
		if (Name == TEXT("getjournalindex"))
		{
			// getJournalIndex is 0 for a quest never heard of (journalimp.cpp).
			return FValue(static_cast<int64>(World.JournalIndex(Args.Num() > 0 ? Args[0].AsText() : FString())));
		}
		if (Name == TEXT("getitemcount"))
		{
			return FValue(World.CountItem(Ref, Args.Num() > 0 ? Args[0].AsText() : FString()));
		}
		if (Name == TEXT("getdisposition"))
		{
			return FValue(static_cast<int64>(World.GetDisposition(Ref)));
		}
		if (Name == TEXT("getdeadcount"))
		{
			// GetDeadCount answers the number of deaths under the id (MechanicsManager::countDeaths).
			return FValue(static_cast<int64>(World.NpcDeadCount(Args.Num() > 0 ? Args[0].AsText() : FString())));
		}
		FValue FrameValue;
		if (FrameWorld != nullptr && FrameFunction(Node, Args, Ref, FrameValue))
		{
			return FrameValue;
		}
		bool bSleeping = false;
		if (Name.Equals(TEXT("getpcsleep"), ESearchCase::IgnoreCase) && World.GetPcSleep(bSleeping))
		{
			return FValue(static_cast<int64>(bSleeping ? 1 : 0));
		}
		if (Name.Equals(TEXT("getspell"), ESearchCase::IgnoreCase))
		{
			// Runtime step 45: GetSpell answers 1 when the reference knows the spell, 0 when it does not.
			bool bKnown = false;
			if (World.GetKnownSpell(Ref, Args.Num() > 0 ? Args[0].AsText() : FString(), bKnown))
			{
				return FValue(static_cast<int64>(bKnown ? 1 : 0));
			}
		}
		FString Stat;
		EMwStatOp StatOp = EMwStatOp::Get;
		float StatValue = 0.f;
		if (StatCall(Name, Stat, StatOp) && (StatOp == EMwStatOp::Get || StatOp == EMwStatOp::GetRatio)
			&& (PlacedStat(Node, Ref, Node->Id.IsEmpty(), Stat, StatOp, 0.f, StatValue)
				|| World.GetActorStat(Ref, Stat, StatOp, StatValue)))
		{
			// Runtime step 41: GetHealth, GetStrength, GetHealthGetRatio, GetLevel... are floats in OpenMW.
			return FValue(static_cast<double>(StatValue));
		}
		Unsupported(Node, Name, TEXT("call"));
		return FValue(static_cast<int64>(0));
	}

	bool FInterpreter::Test(const TSharedPtr<MwScript::FNode>& Node)
	{
		// OpSkipZero reads mInteger of the test, so a float test of 0.5 is true (interp_controlopcodes.hpp).
		const FValue Value = Expr(Node);
		if (Status != EStatus::Ok)
		{
			return false;
		}
		return Value.AsInt() != 0;
	}

	FValue FInterpreter::Expr(const TSharedPtr<MwScript::FNode>& Node)
	{
		if (!Node.IsValid())
		{
			return FValue(static_cast<int64>(0));
		}
		const FString& Kind = Node->Kind;
		const int32 Line = Node->Line;
		if (Kind == TEXT("int"))
		{
			return FValue(Node->IntValue);
		}
		if (Kind == TEXT("float"))
		{
			return FValue(Node->NumberValue);
		}
		if (Kind == TEXT("group"))
		{
			return Expr(Node->Expr);
		}
		if (Kind == TEXT("neg"))
		{
			const FValue Value = Expr(Node->Expr);
			if (Status != EStatus::Ok)
			{
				return FValue(static_cast<int64>(0));
			}
			// The tag decides: an integer test is negated as an integer, a float one keeps its value's kind.
			if (!Value.bFloat)
			{
				return FValue(-Value.AsInt());
			}
			FValue Negated = Value;
			if (Negated.bIntValue) { Negated.Int = -Negated.Int; } else { Negated.Float = -Negated.Float; }
			return Negated;
		}
		if (Kind == TEXT("variable"))
		{
			return Variable(Node->Name, Line);
		}
		if (Kind == TEXT("member"))
		{
			Unsupported(Node, TEXT("member ") + Node->Id + TEXT(".") + Node->Member, TEXT("expr"));
			return FValue(static_cast<int64>(0));
		}
		if (Kind == TEXT("call") || Kind == TEXT("instruction"))
		{
			const FString Ref = SelfOf(Node);
			if (Kind == TEXT("instruction"))
			{
				// An instruction used as a name: the parser already warned.
				Unsupported(Node, Node->Name, TEXT("expr"));
				return FValue(static_cast<int64>(0));
			}
			return CallFunction(Node, Ref);
		}
		if (Kind == TEXT("binary"))
		{
			return Binary(Node, Line);
		}
		NoteUnsupported(TEXT("expression ") + Kind, Line, TEXT(""));
		return FValue(static_cast<int64>(0));
	}

	FValue FInterpreter::Variable(const FString& Name, int32 Line)
	{
		MwScriptProfile::FScope Scope(MwScriptProfile::Slot_Variable);
		if (Instance.Has(Name))
		{
			return Instance.Get(Name);
		}
		FGlobal Global;
		if (World.HasGlobal(Name) && World.GetGlobal(Name, Global))
		{
			// GlobalVariables::fill: the file's FLTV is a float, and a short or long global is tagged integer
			// with that float as its value; only an 'f' global is a float value as well.
			return Global.Type == TEXT('f') ? FValue(Global.Value) : FValue::GlobalInteger(Global.Value);
		}
		// ExprParser: "Parsing a non-variable string as a number" - OpenMW pushes 0.0.
		World.NoteUnknownName(Name);
		World.Note(TEXT("unknown_name_as_number"), { Field(TEXT("name"), Name),
			Field(TEXT("line"), static_cast<int64>(Line)) });
		return FValue(static_cast<int64>(0));
	}

	FValue FInterpreter::Binary(const TSharedPtr<MwScript::FNode>& Node, int32 Line)
	{
		MwScriptProfile::FScope Scope(MwScriptProfile::Slot_Binary);
		const FString& Op = Node->Name;
		const FValue Left = Expr(Node->Left);
		if (Status != EStatus::Ok)
		{
			return FValue(static_cast<int64>(0));
		}
		const FValue Right = Expr(Node->Right);
		if (Status != EStatus::Ok)
		{
			return FValue(static_cast<int64>(0));
		}
		const bool bEitherFloat = Left.bFloat || Right.bFloat;
		if (Op == TEXT("cmp_eq") || Op == TEXT("cmp_ne") || Op == TEXT("cmp_lt") || Op == TEXT("cmp_le")
			|| Op == TEXT("cmp_gt") || Op == TEXT("cmp_ge"))
		{
			bool bOk = false;
			if (bEitherFloat)
			{
				const double L = Left.AsFloat();
				const double R = Right.AsFloat();
				bOk = Op == TEXT("cmp_eq") ? L == R : Op == TEXT("cmp_ne") ? L != R
					: Op == TEXT("cmp_lt") ? L < R : Op == TEXT("cmp_le") ? L <= R
					: Op == TEXT("cmp_gt") ? L > R : L >= R;
			}
			else
			{
				const int64 L = Left.AsInt();
				const int64 R = Right.AsInt();
				bOk = Op == TEXT("cmp_eq") ? L == R : Op == TEXT("cmp_ne") ? L != R
					: Op == TEXT("cmp_lt") ? L < R : Op == TEXT("cmp_le") ? L <= R
					: Op == TEXT("cmp_gt") ? L > R : L >= R;
			}
			return FValue(static_cast<int64>(bOk ? 1 : 0));
		}
		// interp_mathopcodes.hpp: integer arithmetic unless one operand is float.
		if (bEitherFloat)
		{
			const double L = Left.AsFloat();
			const double R = Right.AsFloat();
			if (Op == TEXT("plus")) { return FValue(L + R); }
			if (Op == TEXT("minus")) { return FValue(L - R); }
			if (Op == TEXT("mult")) { return FValue(L * R); }
			if (Op == TEXT("div"))
			{
				if (R == 0.0)
				{
					Stop(TEXT("division_by_zero"), Line);
					return FValue(static_cast<int64>(0));
				}
				return FValue(L / R);
			}
		}
		else
		{
			const int64 L = Left.AsInt();
			const int64 R = Right.AsInt();
			if (Op == TEXT("plus")) { return FValue(L + R); }
			if (Op == TEXT("minus")) { return FValue(L - R); }
			if (Op == TEXT("mult")) { return FValue(L * R); }
			if (Op == TEXT("div"))
			{
				if (R == 0)
				{
					// Integer division by zero ends the script; in C++ it is undefined behaviour and OpenMW
					// does not check, so the reference made it an error and so do we.
					Stop(TEXT("division_by_zero"), Line);
					return FValue(static_cast<int64>(0));
				}
				// C++ integer division truncates toward zero.
				return FValue(L / R);
			}
		}
		NoteUnsupported(TEXT("operator ") + Op, Line, TEXT(""));
		return FValue(static_cast<int64>(0));
	}

	void FInterpreter::Step()
	{
		++Steps;
		if (Steps > MaxSteps)
		{
			// The bounded while loop of the reference; OpenMW would hang.
			Stop(TEXT("step_limit"), 0);
		}
	}

	void FInterpreter::Stop(const TCHAR* Cause, int32 Line)
	{
		if (Status == EStatus::Stopped)
		{
			return;
		}
		Status = EStatus::Stopped;
		Report.Errors.Add(Cause);
	}

	void FInterpreter::Unsupported(const TSharedPtr<MwScript::FNode>& Node, const FString& Name,
		const TCHAR* Where)
	{
		/* Decision 4 of the step 25 design: on a frame world the names of the systems the model does not have
		   (the AI packages, the menus, the player controls, the controller) are written to the log the first
		   time only, because the same script runs every frame. The count keeps every use. */
		const bool bOnce = FrameWorld != nullptr && UnsupportedOnceNames().Contains(Name);
		if (!bOnce || FrameWorld->NoteUnsupportedOnce(Name))
		{
			NoteUnsupported(Name, Node->Line, Where);
		}
		++Report.Unsupported.FindOrAdd(Name);
	}

	void FInterpreter::NoteUnsupported(const FString& Name, int32 Line, const TCHAR* Where)
	{
		World.Note(TEXT("unsupported"), { Field(TEXT("name"), Name), Field(TEXT("line"), static_cast<int64>(Line)),
			Field(TEXT("where"), FString(Where)) });
	}

	// --------------------------------------------------------------------------- one script

	FReport RunSource(IWorld& World, const FString& Source, const FString& Name,
		const TMap<FString, TCHAR>* Locals, const FString& SelfRef, int32 MaxSteps,
		MwScript::FParseResult* OutParse, FScriptInstance* OutInstance)
	{
		const MwScript::FContext Context;
		MwScript::FParseResult Parsed = MwScript::Parse(Source, Name, Context, false, Locals);
		if (OutParse != nullptr)
		{
			*OutParse = Parsed;
		}
		FReport Failed;
		if (!Parsed.Ok())
		{
			// The report of mwinterp.run_source for a script that does not parse: nothing ran.
			Failed.bCompleted = false;
			Failed.Errors.Add(Parsed.Errors.Num() > 0 ? Parsed.Errors[0].Cause : FString(TEXT("parse_error")));
			return Failed;
		}
		FScriptInstance Instance(Name);
		if (Locals != nullptr)
		{
			Instance.AddDeclared(*Locals);
		}
		FInterpreter Interpreter(World, SelfRef.IsEmpty() ? FString(TEXT("player")) : SelfRef, Instance, MaxSteps);
		const FReport Result = Interpreter.Run(Parsed.Body);
		if (OutInstance != nullptr)
		{
			*OutInstance = Interpreter.GetInstance();
		}
		return Result;
	}
}
