/* The logic of one conversation: the port of MWDialogue::DialogueManager (dialoguemanagerimp.cpp) of
   OpenMW 0.48 that roadmap stage 4 needs, on top of the filter of Data/MwDialogue.h, the text of
   Data/MwHypertext.h and - since runtime step 24 portion 3 - the runner of World/MwScriptRunner.cpp over the
   world of World/MwScriptWorld.cpp. Tests/MwDialogueSessionTest.cpp compares it with the rows
   tools/tes3tool/dialogue.py and hypertext.py give for the same records. */
#include "World/MwDialogueSession.h"

#include "Algo/StableSort.h"
#include "MwLog.h"
#include "Data/MwContent.h"
#include "Data/MwScript.h"
#include "Data/MwTrade.h"
#include "Data/MwGrowth.h"
#include "World/MwWorldState.h"

namespace
{
	/* Show what a result script could not do in the history as well as in the log. The line is the same text
	   the log writes - `unsupported <name>` - so a player reporting a conversation and a log line say the
	   same thing. Off by default: the notices of a development build are not the words of the game. */
	TAutoConsoleVariable<int32> GMwDialogueDebug(
		TEXT("mw.dialogue_debug"), 0,
		TEXT("Show the instructions a result script could not do in the history of the dialogue, as the log says "
			 "them (0: only in the log)."),
		ECVF_Default);
}

// ------------------------------------------------------------------ the session

MwHypertext::FTextVariables FMwDialogueSession::MakeVariables(const FMwPlayer& Character,
															  const MwDialogue::FNpcBrief& Npc, const FString& Cell)
{
	MwHypertext::FTextVariables Values;
	// Every name of the if-chain is present and answers nothing until it gets a value: an unset value is the
	// getter that throws, whose name is consumed and replaced by nothing.
	for (const FString& Name : MwHypertext::VariableNames())
	{
		Values.Values.Add(Name, TOptional<FString>());
	}
	Values.Values.Add(TEXT("pcname"), TOptional<FString>(Character.Name));
	Values.Values.Add(TEXT("pcrace"), TOptional<FString>(Character.Race));
	Values.Values.Add(TEXT("pcclass"), TOptional<FString>(Character.Class));
	Values.Values.Add(TEXT("pccrimelevel"), TOptional<FString>(FString::FromInt(0)));
	Values.Values.Add(TEXT("cell"), TOptional<FString>(Cell));
	Values.Values.Add(TEXT("name"), TOptional<FString>(Npc.Name));
	Values.Values.Add(TEXT("race"), TOptional<FString>(Npc.Race));
	Values.Values.Add(TEXT("class"), TOptional<FString>(Npc.Class));
	// %Faction and %Rank: the faction of the NPC_ record, and nothing when it has none.
	if (!Npc.Faction.IsEmpty())
	{
		Values.Values.Add(TEXT("faction"), TOptional<FString>(Npc.Faction));
		Values.Values.Add(TEXT("rank"), TOptional<FString>(FString::FromInt(Npc.Rank)));
	}
	// %PCRank and the two spellings of the next rank: the first faction of the player.
	const FString PcFaction = Character.FirstFaction();
	if (!PcFaction.IsEmpty())
	{
		const FString Rank = FString::FromInt(Character.RankIn(PcFaction));
		Values.Values.Add(TEXT("pcrank"), TOptional<FString>(Rank));
	}
	return Values;
}

FString FMwDialogueSession::CellNameOf(const FMwContent& Content, const FString& CellKey)
{
	return CellNameOf(Content, CellKey, TMap<FString, FString>());
}

FString FMwDialogueSession::CellNameOf(const FMwContent& Content, const FString& CellKey, const TMap<FString, FString>& InteriorFiles)
{
	/* Runtime step 28 portion 8: the key of an interior of the scene is the FILE of its cell, not its name. The
	   file of the cell is the key the actors, the activatables and the locals are found by, and it is the key the
	   dialogue context gets; the ANAM cell of an INFO (filter.cpp:137-146) is a name. The table of the world
	   subsystem turns the file into the name of the cell record, and the rule below then reads that name the way
	   World::getCellName does. A file the table does not know is left as it is: a cell built from the cache has no
	   record of the load order, and its key is its name. */
	const FString InteriorName = InteriorFiles.FindRef(CellKey.ToLower());
	if (!InteriorName.IsEmpty() && InteriorName.ToLower() != CellKey.ToLower())
	{
		return CellNameOf(Content, InteriorName, InteriorFiles);
	}
	/* World::getCellName of mwworld_worldimp.cpp:680-691: the name of the cell record when the cell is an
	   interior or an exterior that carries one, the name of its region for an exterior without a name, and the
	   GMST sDefaultCellname when neither the cell nor the region is in the load order. */
	/* The key of an island cell is "x,y"; the key of an interior is its name, which can hold a comma
	   ("Seyda Neen, Census Office"). Only a key whose two sides are numbers is a grid. */
	const int32 Comma = CellKey.Find(TEXT(","));
	bool bGrid = Comma != INDEX_NONE;
	if (bGrid)
	{
		for (const FString& Part : { CellKey.Left(Comma), CellKey.Mid(Comma + 1) })
		{
			if (Part.IsEmpty())
			{
				bGrid = false;
				break;
			}
			for (int32 i = 0; i < Part.Len(); ++i)
			{
				if (!FChar::IsDigit(Part[i]) && Part[i] != TEXT('-'))
				{
					bGrid = false;
					break;
				}
			}
			if (!bGrid)
			{
				break;
			}
		}
	}
	if (bGrid)
	{
		const FIntPoint Grid(FCString::Atoi(*CellKey.Left(Comma)), FCString::Atoi(*CellKey.Mid(Comma + 1)));
		const FMwContentCell* Cell = Content.Exteriors.Find(Grid);
		if (Cell != nullptr && !Cell->Name.IsEmpty())
		{
			return Cell->Name;
		}
		const FString RegionId = Content.RegionOf(Grid);
		const FMwEsmRegion* Region = RegionId.IsEmpty() ? nullptr : Content.Regions.Find(RegionId);
		if (Region != nullptr && !Region->Name.IsEmpty())
		{
			return Region->Name;
		}
		return Content.GmstText(TEXT("sDefaultCellname"), TEXT("Unknown Cell"));
	}
	/* An interior: the key is its lower-cased name, and the record of the load order holds the name the game
	   shows. A cell built from the cache and not from the load order has no record, and its key is its name. */
	const FMwContentCell* Cell = Content.Interiors.Find(CellKey.ToLower());
	return (Cell != nullptr && !Cell->Name.IsEmpty()) ? Cell->Name : CellKey;
}

bool FMwDialogueSession::Start(const FString& NpcRefId, const MwDialogue::FNpcBrief& Npc, const FContext& Context)
{
	return StartWithSpeaker(NpcRefId, MwDialogue::SpeakerFromNpc(Npc, FString(), Context.Disposition), Npc, Context);
}

/* Runtime step 28 portion 10: the same startDialogue with a creature. Creature::activate of
   vendor/OpenMW-src/mwclass_creature.cpp:459-462 hands out ActionTalk when the creature is neither in combat nor
   knocked down, so the conversation runs with a speaker whose bIsNpc is false. Only the fields a CREA record has
   - the id, the FNAM name, the SCRI script and the NPDT level - go into the brief the window and the journal
   read; a creature has no race, class, faction, rank, sex or disposition (loadcrea.cpp), so those stay empty and
   filter.cpp never asks for them. */
bool FMwDialogueSession::Start(const FString& ActorRefId, const FMwEsmCreature& Creature, const FContext& Context)
{
	MwDialogue::FNpcBrief Brief;
	Brief.Id = Creature.Id;
	Brief.Name = Creature.Name;
	Brief.Script = Creature.Script;
	Brief.Level = Creature.Level;
	return StartWithSpeaker(ActorRefId, MwDialogue::SpeakerFromCreature(Creature, FString()), Brief, Context);
}

bool FMwDialogueSession::StartWithSpeaker(const FString& ActorRefId, const MwDialogue::FSpeaker& Speaker,
																			 const MwDialogue::FNpcBrief& Brief, const FContext& Context)
{
	View_ = FMwDialogueView();
	BribeSessionOffset_ = 0;
	Unsupported_.Reset();
	ActorKnownTopics_.Reset();
	ActorOrder_.Reset();
	AllTopicIds_.Clear();
	LastTopic_.Reset();
	bStarted = false;
	World_ = nullptr;
	Content_ = nullptr;
	Store_ = Context.Store;
	if (Store_ == nullptr)
	{
		UE_LOG(LogMw, Warning, TEXT("dialogue: no store: no conversation with %s"), *ActorRefId);
		return false;
	}

	ActorBrief_ = Brief;
	Known_ = Context.KnownTopics != nullptr ? Context.KnownTopics : &OwnKnown_;
	/* Runtime step 28 portion 6b: the cell the filter of Data/MwDialogue.h compares an ANAM cell or a
	   Function_NotCell name with is the NAME of the cell, not its key (World::getCellName, above). Without the
	   content of the load order the key stands for the name, which is what a test that builds no content wants. */
	const FString CellName = Context.Content != nullptr ? CellNameOf(*Context.Content, Context.Cell) : Context.Cell;
	Speaker_ = Speaker;
	Speaker_.Cell = CellName;
	if (!ActorRefId.IsEmpty())
	{
		// The id the filter names the actor by: testActor compares an ONAM to getCellRef().getRefId(), which for
		// a placed person is the id of its NPC_ record. A caller that has no id of its own leaves it empty and
		// the id of the record stands.
		Speaker_.Id = ActorRefId;
	}
	Player_ = Context.Player;
	Player_.Cell = Context.PlayerCellOverride.Get(CellName);
	if (Context.PlayerCellOverride.IsSet())
	{
		UE_LOG(LogMw, Display, TEXT("one world dialogue context: speaker_cell=%s player_cell=%s"), *Speaker_.Cell, *Player_.Cell);
	}
	State_ = Context.State;
	State_.Choice = -1;
	State_.bTalkedToPc = Context.bTalkedToPc;
	/* The three script conditions of the filter (runtime step 23 portion 3): the globals of the load order, and
	   the locals the script of this actor declares - the SCPT record its NPC_ record names, which the store read
	   with the DIAL and INFO records - together with the values its reference has written. An actor whose script
	   the store does not know has no locals, as in filter.cpp. */
	if (Context.Globals != nullptr)
	{
		State_.Globals = *Context.Globals;
		State_.bGlobalsKnown = true;
	}
	// The script locals are known in a conversation of the game: the store read every SCPT record.
	State_.bLocalsKnown = true;
	if (const TMap<FString, TCHAR>* Declared = Store_->ScriptLocalsFor(Brief.Script))
	{
		State_.LocalTypes = *Declared;
	}
	ActorLocals_ = Context.ActorLocals;
	ArmActorLocals();
	Variables_ = MakeVariables(Context.Character, Brief, CellName);

	/* Runtime step 24 portion 3: the world the result scripts of this conversation run against. The actor they
	   name implicitly is the person the player is talking to, and the locals they read are the ones its script
	   declares and its reference wrote (DialogueManager::compile). */
	Script_.Reset();
	ActorId_ = Speaker_.Id;
	LocalTypes_ = State_.LocalTypes;
	World_ = Context.World;
	Content_ = Context.Content;
	if (Context.World != nullptr && Context.Content != nullptr)
	{
		Script_ = MakeShared<FMwScriptWorld>(*Context.World, *Context.Content, Store_);
		/* The locals of the actor are the ones of its reference, and the reference is named by the id its
		   scripts name it by - the id the result script writes them under, the id the frame world writes them
		   under, the id every reader reads them under (step 25 portion 4d). Taking the map from the script world
		   rather than from the caller is what keeps the filter and the result script on one map: a caller that
		   named the reference by its reference number would otherwise hand over a second, empty map, and
		   `set state to -1` in the answer of Fargoth would never be read back. */
		ActorLocals_ = Script_->MutableLocals(ActorId_);
		ArmActorLocals();
		// The topics AddTopic makes known go to the memory of the player, which is the state of the world.
		if (Context.KnownTopics == nullptr)
		{
			Known_ = &Context.World->MutableKnownTopics();
		}
		// The filter asks the player for its journal and its pack: both come from the state now.
		RefreshPlayerFromWorld();
	}

	View_.NpcName = Brief.Name.IsEmpty() ? Brief.Id : Brief.Name;
	View_.Disposition = Speaker_.Disposition;
	/* The services of the actor above the topics (DialogueWindow::updateTopics): Barter (runtime step 43) when the
	   AIDT services name any goods, Travel when the record has destinations, Training (step 42). A creature has
	   the same AIDT and DODT. */
	View_.NpcId = Speaker_.Id;
	View_.Services.Reset();
	View_.ServiceKinds.Reset();
	if (Context.Content != nullptr)
	{
		const FMwContent& C = *Context.Content;
		int32 ServiceFlags = 0;
		int32 Destinations = 0;
		if (const FMwEsmNpc* Npc = C.Npcs.Find(Speaker_.Id.ToLower()))
		{
			ServiceFlags = Npc->Services;
			Destinations = Npc->Destinations.Num();
		}
		else if (const FMwEsmCreature* Creature = C.Creatures.Find(Speaker_.Id.ToLower()))
		{
			ServiceFlags = Creature->Services;
			Destinations = Creature->Destinations.Num();
		}
		if (MwTrade::OffersBarter(ServiceFlags))
		{
			View_.Services.Add(C.GmstText(TEXT("sBarter"), TEXT("Barter")));
			View_.ServiceKinds.Add(1);
			// DialogueWindow::setPtr calls restock when the conversation opens.
			if (World_ != nullptr)
			{
				World_->RestockMerchant(C, Speaker_.Id);
			}
		}
		if (Destinations > 0)
		{
			View_.Services.Add(C.GmstText(TEXT("sTravel"), TEXT("Travel")));
			View_.ServiceKinds.Add(5);
		}
		if (MwGrowth::OffersTraining(C, Speaker_.Id))
		{
			View_.Services.Add(C.GmstText(TEXT("sServiceTrainingTitle"), TEXT("Training")));
			View_.ServiceKinds.Add(4);
		}
	}

	// The keyword search of parseTopicIdsFromText: every dialogue id of the store, lower-cased, sorted.
	TArray<FString> Ids;
	for (const FString& Key : Store_->Order)
	{
		if (const MwDialogue::FDialogue* Topic = Store_->Topics.Find(Key))
		{
			Ids.Add(Topic->Id.ToLower());
		}
	}
	Ids.Sort();
	AllTopicIds_.SeedAll(Ids);

	UpdateActorKnownTopics();

	return OpenGreeting();
}

bool FMwDialogueSession::OpenGreeting()
{
	TArray<MwDialogue::FGreeting> Greetings = MwDialogue::Greetings(*Store_, Speaker_, Player_, State_, Unsupported_, false, true);
	if (Greetings.Num() == 0)
	{
		UE_LOG(LogMw, Warning, TEXT("dialogue: %s has no greeting for this player"), *Speaker_.Id);
		return false;
	}

	const MwDialogue::FGreeting& Greeting = Greetings[0];
	if (Greeting.Info == nullptr)
	{
		UE_LOG(LogMw, Warning, TEXT("OpenGreeting: first greeting has no info"));
		return false;
	}

	LastTopic_ = Greeting.Topic;
	PublishReply(FMwDialogueEntry::EKind::Greeting, *Greeting.Info, nullptr);
	bStarted = true;
	UE_LOG(LogMw, Display, TEXT("dialogue: %s greets with %s (%s)"), *Speaker_.Id, *LastTopic_, *Greeting.Info->Id);
	return true;
}

void FMwDialogueSession::UpdateActorKnownTopics()
{
	// updateActorKnownTopics: every topic of type topic this actor has an answer for.
	for (const MwDialogue::FDialogue* Topic : Store_->TopicsOfType(TEXT("topic")))
	{
		ArmActorLocals();
		if (MwDialogue::Search(*Topic, Speaker_, Player_, State_, /*bStrict*/ true) == nullptr)
		{
			continue;
		}
		const FString Key = Topic->Id.ToLower();
		if (!ActorKnownTopics_.Contains(Key))
		{
			ActorKnownTopics_.Add(Key, Topic->Id);
			ActorOrder_.Add(Key);
		}
	}
}

TArray<FString> FMwDialogueSession::ActorTopics() const
{
	TArray<FString> Found;
	for (const FString& Key : ActorOrder_)
	{
		Found.Add(ActorKnownTopics_.FindRef(Key));
	}
	return Found;
}

TArray<FString> FMwDialogueSession::AvailableTopics() const
{
	// getAvailableTopics: what this actor answers and the player knows, sorted again with ciLess.
	TArray<FString> Found;
	for (const FString& Key : ActorOrder_)
	{
		if (Known_ != nullptr && Known_->Contains(Key))
		{
			Found.Add(ActorKnownTopics_.FindRef(Key));
		}
	}
	Algo::StableSort(Found, [](const FString& Left, const FString& Right) { return MwHypertext::CiLess(Left, Right); });
	return Found;
}

TArray<FString> FMwDialogueSession::TopicIdsFromText(const FString& Text) const
{
	// HyperTextParser::parseHyperText: the explicit @...# spans and, between them, the matches of every
	// dialogue id. parseTopicIdsFromText lower-cases every token; an explicit link loses its trailing pseudo
	// asterisks and gains that many `*`, and topicStandardForm is the identity while no translation is loaded.
	TArray<FString> Ids;
	auto Keywords = [this, &Ids, &Text](int32 Begin, int32 End)
	{
		for (const MwHypertext::FMatch& Match : AllTopicIds_.Highlight(Text.Mid(Begin, End - Begin)))
		{
			Ids.Add(MwHypertext::LowerCase(Text.Mid(Begin + Match.Begin, Match.End - Match.Begin)));
		}
	};

	int32 Position = 0;
	while (true)
	{
		const int32 Begin = Text.Find(TEXT("@"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Position);
		int32 End = INDEX_NONE;
		if (Begin != INDEX_NONE)
		{
			End = Text.Find(TEXT("#"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Begin + 1);
		}
		if (Begin != INDEX_NONE && End != INDEX_NONE)
		{
			if (Begin != Position)
			{
				Keywords(Position, Begin);
			}
			FString Link = MwHypertext::LowerCase(Text.Mid(Begin + 1, End - Begin - 1));
			int32 Stars = 0;
			while (!Link.IsEmpty() && Link[Link.Len() - 1] == MwHypertext::PseudoAsterisk)
			{
				Link = Link.Left(Link.Len() - 1);
				++Stars;
			}
			for (int32 I = 0; I < Stars; ++I)
			{
				Link += TEXT('*');
			}
			Ids.Add(Link);
			Position = End + 1;
			continue;
		}
		if (Position != Text.Len())
		{
			Keywords(Position, Text.Len());
		}
		return Ids;
	}
}

TArray<FString> FMwDialogueSession::AddTopicsFromText(const FString& Text)
{
	// addTopicsFromText: only the topics this actor answers become known.
	TArray<FString> Learnt;
	for (const FString& Id : TopicIdsFromText(Text))
	{
		const FString* TopicId = ActorKnownTopics_.Find(Id);
		if (TopicId == nullptr || Known_ == nullptr || Known_->Contains(Id))
		{
			continue;
		}
		Known_->Add(Id);
		Learnt.Add(*TopicId);
	}
	return Learnt;
}

void FMwDialogueSession::ApplyScript(const MwDialogue::FInfo& Info)
{
	/* Runtime step 24 portion 3: the result script of an INFO is run by the runner of World/MwScriptRunner.cpp
	   over the world of World/MwScriptWorld.cpp, which is what DialogueManager::compile and
	   Interpreter::runScript do - the locals of the script of the actor, the actor as the implicit reference,
	   and every instruction of OpenMW's dialogue, container and stats extensions writing to the state of the
	   game. What the step 23 reader did by hand is gone: the buttons, the goodbye and the known topics come
	   from the same run, and so does the journal, the pack, the disposition and the local of the person. */
	View_.Choices.Reset();
	ScriptMessages_.Reset();
	if (Script_.IsValid())
	{
		Script_->ResetDialogue();
		MwScriptRunner::FScriptInstance Instance = Script_->MakeInstance(ActorId_, &LocalTypes_, Info.Id);
		const MwScript::FContext Syntax;
		MwScript::FParseResult Parsed = MwScript::Parse(Info.ResultScript, Info.Id, Syntax, false, &LocalTypes_);
		if (Parsed.Ok())
		{
			MwScriptRunner::FInterpreter Interpreter(*Script_, ActorId_, Instance);
			/* The lifecycle world for StartScript / StopScript: the persisted frame world of the ready world,
			   not the per-conversation Script_ world of this interpreter. */
			Interpreter.SetGlobalScriptWorld(World_ != nullptr ? World_->GetScriptFrameWorld() : nullptr);
			const MwScriptRunner::FReport Report = Interpreter.Run(Parsed.Body);
			Script_->CommitLocals(ActorId_, Interpreter.GetInstance());
			/* What the run wrote is in the map of the world state from that moment on, and the filter of the next
			   reply of this conversation reads that same map: `set state to -1` in the answer of Fargoth makes the
			   INFO whose condition is Function_Local state == -1 the one that answers (step 25 portion 4d). */
			ActorLocals_ = Script_->MutableLocals(ActorId_);
			ArmActorLocals();
			for (const TPair<FString, int32>& Pair : Report.Unsupported)
			{
				ScriptUnsupported_.FindOrAdd(Pair.Key) += Pair.Value;
			}
			for (const FString& Cause : Report.Errors)
			{
				UE_LOG(LogMw, Warning, TEXT("dialogue: the script of %s stopped: %s"), *Info.Id, *Cause);
			}
		}
		else
		{
			const FString Cause = Parsed.Errors.Num() > 0 ? Parsed.Errors[0].Cause : FString(TEXT("parse_error"));
			UE_LOG(LogMw, Warning, TEXT("dialogue: the script of %s does not parse: %s"), *Info.Id, *Cause);
		}

		// The buttons the Choice lines offered, in the order the script wrote them (OpChoice).
		for (const TPair<FString, int32>& Choice : Script_->Choices())
		{
			FMwDialogueChoice Button;
			Button.Text = Choice.Key;
			Button.Number = Choice.Value;
			View_.Choices.Add(MoveTemp(Button));
		}
		if (Script_->GoodbyeRequested())
		{
			// DialogueManager::goodbye: no choice waits any more, and only "Goodbye" answers.
			View_.Choices.Reset();
			View_.bGoodbyeOnly = true;
		}
		// What the run asked the game to say, and the disposition the bar of the window shows.
		ScriptMessages_ = Script_->Messages();
		for (const FString& Message : ScriptMessages_)
		{
			UE_LOG(LogMw, Display, TEXT("dialogue: %s"), *Message);
		}
		View_.Disposition = Script_->GetDisposition(ActorId_);
		Speaker_.Disposition = View_.Disposition;
		// The filter asks the player for the journal and the pack: both may have just changed.
		RefreshPlayerFromWorld();
	}
}

void FMwDialogueSession::ArmActorLocals()
{
	// The filter reads the locals of the actor from the map the world state owns, every time it is asked.
	State_.Locals = ActorLocals_.Get();
}

void FMwDialogueSession::RefreshPlayerFromWorld()
{
	if (Script_ == nullptr)
	{
		return;
	}
	UMwWorldState* State = Script_->GetState();
	if (State == nullptr)
	{
		return;
	}
	// Function_Journal and Function_Item of filter.cpp: the index of every journal topic of the store and the
	// count of every id the pack holds, both from the state of the world.
	for (const FString& Key : Store_->Order)
	{
		const MwDialogue::FDialogue* Topic = Store_->Topics.Find(Key);
		if (Topic != nullptr && Topic->TypeName == TEXT("journal"))
		{
			Player_.Journal.Add(Key, State->JournalIndex(Topic->Id));
		}
	}
	Player_.Items.Reset();
	for (const UMwWorldState::FSlot& Slot : State->Slots())
	{
		Player_.Items.Add(Slot.Id.ToLower(), Slot.Count);
	}
	/* Filter::testDisposition asks the actor for its disposition, and a route hands one over between two steps of
		one conversation (runtime step 28 portion 2). The person who was given a gift before the next question is
		friendlier, so the number the filter reads has to come from the state of the world as well. */
	/* Filter::testDisposition of filter.cpp:161-167 asks the actor for its disposition only for a person: every
	   disposition rule passes for a creature, so a creature conversation never reads one. */
	if (Speaker_.bIsNpc)
	{
		/* The bribe of this session moves the disposition only for as long as the window is open: the
		   offset rides on the raw base of the world, clamped to the 0..100 the bar of the window shows.
		   The gold the window offers for a bribe is the plain count of the pack, with no limit of its own. */
		Speaker_.Disposition = FMath::Clamp(State->NpcDisposition(Speaker_.Id, ActorBrief_) + BribeSessionOffset_, 0, 100);
		View_.Disposition = Speaker_.Disposition;
		View_.AvailableBribeGold = State->Count(TEXT("Gold_001"));
	}
	else
	{
		View_.AvailableBribeGold = -1;
	}
	/* Filter::testPlayer of filter.cpp:107-134 asks the faction ranks of the player from the stats of the
		character every time the filter runs. A route hands a rank over between two steps of one conversation
		(runtime step 28 portion 3b: the Temple quests seed faction_rank Temple 9 and then ask an INFO with
		pc_rank 9), so the ranks of the next reply have to come from the state of the world too. */
	Player_.FactionRanks.Reset();
	for (const TPair<FString, int32>& Pair : State->PlayerFactionRanks())
	{
		Player_.FactionRanks.Add(Pair.Key, Pair.Value);
	}
	Player_.Reputation = State->Reputation(TEXT("player"));
	/* Function_Dead of filter.cpp:301-303 asks the mechanics manager how many references of that name the world
		holds as dead; the route hands one over as a seed (runtime step 28 portion 2). */
	Player_.Deaths = State->DeadReferences();
	/* Function_PcCommonDisease, Function_PcBlightDisease and Function_PcCorprus of filter.cpp:129-141 ask the
		mechanics manager for the disease membership of the player. The world reads it from the known spells of
		the player, so a script that granted or removed a spell before the greeting or between two replies is
		seen by the filter of the next one. */
	Script_->FillPlayerDiseases(Player_);
}

void FMwDialogueSession::SayUnsupported()
{
	// The names the runner of the last reply counted. The log always has them - the world wrote one entry per
	// use - and a development build says them in the history too, in the same words.
	for (const TPair<FString, int32>& Pair : ScriptUnsupported_)
	{
		UE_LOG(LogMw, Warning, TEXT("dialogue: unsupported %s x%d"), *Pair.Key, Pair.Value);
	}
	if (GMwDialogueDebug.GetValueOnGameThread() == 0)
	{
		return;
	}
	TArray<FString> Names;
	for (const TPair<FString, int32>& Pair : ScriptUnsupported_)
	{
		Names.Add(FString::Printf(TEXT("unsupported %s x%d"), *Pair.Key, Pair.Value));
	}
	Names.Sort();
	for (const FString& Name : Names)
	{
		AddNotice(Name);
	}
}

void FMwDialogueSession::AddEntry(FMwDialogueEntry::EKind Kind, const FString& Text)
{
	// The text of a reply is laid out over the topics of the list (DialogueManager::getAvailableTopics seeds
	// the keyword search of the window), after the variables were replaced.
	FMwDialogueEntry Entry;
	Entry.Kind = Kind;
	for (const MwHypertext::FRun& Run : MwHypertext::DialogueRuns(
			 MwHypertext::FixDefines(Text, Variables_, /*bDialogue*/ true), View_.Topics))
	{
		FMwDialogueRun Out;
		Out.Text = Run.Text;
		Out.Topic = Run.Topic;
		Entry.Runs.Add(MoveTemp(Out));
	}
	View_.History.Add(MoveTemp(Entry));
}

void FMwDialogueSession::AddTopicJournalEntry(const MwDialogue::FDialogue& Topic, const MwDialogue::FInfo& Info)
{
	if (World_ && Store_ && Topic.Type == MwDialogue::TypeTopic && Topic.Infos.ContainsByPredicate([&Info](const MwDialogue::FInfo& I) { return I.Id == Info.Id; }))
	{
		World_->AddTopicEntry(*Store_, Topic.Id, Info.Id, ActorBrief_.Name, &Variables_);
	}
}

void FMwDialogueSession::AddNotice(const FString& Text)
{
	FMwDialogueEntry Entry;
	Entry.Kind = FMwDialogueEntry::EKind::Notice;
	FMwDialogueRun Run;
	Run.Text = Text;
	Entry.Runs.Add(MoveTemp(Run));
	View_.History.Add(MoveTemp(Entry));
}

void FMwDialogueSession::PublishReply(FMwDialogueEntry::EKind Kind, const MwDialogue::FInfo& Info, const MwDialogue::FDialogue* JournalTopic)
{
	TArray<FString> LearntTopics;
	const bool bCollectBeforeScript = (Kind == FMwDialogueEntry::EKind::Choice);

	if (bCollectBeforeScript)
	{
		LearntTopics = AddTopicsFromText(Info.Text);
	}

	ApplyScript(Info);

	if (!bCollectBeforeScript)
	{
		LearntTopics = AddTopicsFromText(Info.Text);
	}

	View_.Topics = AvailableTopics();

	AddEntry(Kind, Info.Text);

	if (JournalTopic != nullptr)
	{
		AddTopicJournalEntry(*JournalTopic, Info);
	}

	SayUnsupported();

	for (const FString& Topic : LearntTopics)
	{
		AddNotice(FString::Printf(TEXT("known topic: %s"), *Topic));
	}
}

void FMwDialogueSession::AskTopic(const FString& Topic)
{
	if (View_.bEnded || View_.bGoodbyeOnly || !bStarted || View_.Choices.Num() > 0)
	{
		return;
	}

	const MwDialogue::FDialogue* Found = Store_ != nullptr ? Store_->Topic(Topic) : nullptr;
	if (!Found || Found->Type != MwDialogue::TypeTopic)
	{
		return;
	}

	LastTopic_ = Found->Id;

	FMwDialogueEntry Heading;
	Heading.Kind = FMwDialogueEntry::EKind::Topic;
	Heading.Runs.AddDefaulted_GetRef().Text = Found->Id;
	View_.History.Add(MoveTemp(Heading));

	ArmActorLocals();

	const MwDialogue::FInfo* Info = MwDialogue::Search(*Found, Speaker_, Player_, State_, true);
	if (Info)
	{
		PublishReply(FMwDialogueEntry::EKind::Answer, *Info, Found);
	}
}

bool FMwDialogueSession::CheckServiceRefused(int32 Service)
{
	if (!bStarted || View_.bEnded || Store_ == nullptr)
	{
		return false;
	}
	// dialoguemanagerimp.cpp checkServiceRefused: a Filter whose choice is the service, Filter::list with the
	// disposition inverted, the first INFO that passes.
	const MwDialogue::FDialogue* Found = Store_->Topic(TEXT("Service Refusal"));
	if (Found == nullptr)
	{
		return false;
	}
	State_.Choice = Service;
	ArmActorLocals();
	const TArray<const MwDialogue::FInfo*> Infos =
		MwDialogue::ListInfos(*Found, Speaker_, Player_, State_, Unsupported_, /*bSearchAll*/ false,
			/*bInvertDisposition*/ true, /*bStrict*/ true);
	State_.Choice = -1;
	if (Infos.IsEmpty() || Infos[0] == nullptr)
	{
		return false;
	}
	const MwDialogue::FInfo& Info = *Infos[0];
	// addTopicsFromText, then the answer under the title sServiceRefusal, then the result script.
	const TArray<FString> Learnt = AddTopicsFromText(Info.Text);
	FMwDialogueEntry Heading;
	Heading.Kind = FMwDialogueEntry::EKind::Topic;
	FMwDialogueRun Title;
	Title.Text = Content_ != nullptr ? Content_->GmstText(TEXT("sServiceRefusal"), TEXT("Service Refusal")) : FString(TEXT("Service Refusal"));
	Heading.Runs.Add(MoveTemp(Title));
	View_.History.Add(MoveTemp(Heading));
	AddEntry(FMwDialogueEntry::EKind::Answer, Info.Text);
	ApplyScript(Info);
	View_.Topics = AvailableTopics();
	for (const FString& Topic : Learnt)
	{
		AddNotice(FString::Printf(TEXT("known topic: %s"), *Topic));
	}
	UE_LOG(LogMw, Display, TEXT("mw dialogue: service %d refused by %s"), Service, *Speaker_.Id);
	return true;
}

void FMwDialogueSession::Choose(int32 Number)
{
	if (!bStarted || View_.bEnded)
	{
		return;
	}

	if (View_.bGoodbyeOnly)
	{
		Goodbye();
		return;
	}

	const MwDialogue::FDialogue* Found = nullptr;
	if (Store_)
	{
		const MwDialogue::FDialogue* Topic = Store_->Topic(LastTopic_);
		if (Topic && (Topic->Type == MwDialogue::TypeTopic ||
					Topic->Type == MwDialogue::TypeGreeting))
		{
			Found = Topic;
		}
	}

	if (!Found)
	{
		return;
	}

	State_.Choice = Number;
	ArmActorLocals();
	const MwDialogue::FInfo* Info = MwDialogue::Search(*Found, Speaker_, Player_, State_, true);
	State_.Choice = -1;
	View_.Choices.Reset();

	if (Info)
	{
		PublishReply(FMwDialogueEntry::EKind::Choice, *Info, Found);
	}
}

bool FMwDialogueSession::Bribe(int32 Gold)
{
	// DialogueManager::bribe: only a real NPC, an open window without a choice or a goodbye, a valid
	// denomination the pack can pay.
	if (!bStarted || View_.bEnded || View_.bGoodbyeOnly || !View_.Choices.IsEmpty() || !Speaker_.bIsNpc)
	{
		return false;
	}
	// DialogueManager::bribe pays in one exact denomination: 10, 100 or 1000 gold, nothing else.
	if (Gold != 10 && Gold != 100 && Gold != 1000)
	{
		return false;
	}
	if (Content_ == nullptr || Script_ == nullptr)
	{
		return false;
	}
	UMwWorldState* State = Script_->GetState();
	if (State == nullptr)
	{
		return false;
	}
	// The pack must hold the exact amount before any roll is made.
	if (!State->Has(TEXT("Gold_001"), Gold))
	{
		return false;
	}
	const FMwActorStats Pc = State->PlayerStats(Content_);
	FMwActorStats NpcStats;
	// The stats of the NPC are part of the roll: without them there is no bribe to make.
	if (!State->ActorStats(*Content_, Speaker_.Id, NpcStats))
	{
		return false;
	}
	const double fPersonalityMod = FMath::Max(Content_->GmstNumber(TEXT("fPersonalityMod"), 5.0), 0.0001);
	const double fLuckMod = FMath::Max(Content_->GmstNumber(TEXT("fLuckMod"), 10.0), 0.0001);
	const double fReputationMod = Content_->GmstNumber(TEXT("fReputationMod"), 1.0);
	const double fBribeMod = Content_->GmstNumber(Gold == 10 ? TEXT("fBribe10Mod")
														: (Gold == 100 ? TEXT("fBribe100Mod") : TEXT("fBribe1000Mod")),
			Gold == 10 ? 35.0 : (Gold == 100 ? 75.0 : 150.0));
	const double iPerMinChance = Content_->GmstNumber(TEXT("iPerMinChance"), 5.0);
	const double iPerMinChange = Content_->GmstNumber(TEXT("iPerMinChange"), 10.0);
	const double fPerDieRollMult = Content_->GmstNumber(TEXT("fPerDieRollMult"), 0.3);
	const double fPerTempMult = FMath::Max(Content_->GmstNumber(TEXT("fPerTempMult"), 1.0), 0.0001);
	// One walk of the gmst table for both ratings of the roll.
	const MwWalkRules::Gmsts WalkGmsts = MwGrowth::WalkGmsts(*Content_);
	const double PcRating = (Pc.Skills[24].Value() + Pc.Attributes[6].Value() / fPersonalityMod
		+ Pc.Attributes[7].Value() / fLuckMod) * MwWalkRules::FatigueTerm(WalkGmsts, Pc.Fatigue.Current,
		Pc.Fatigue.Base);
	/* The reputation of the NPC joins the rating before the fatigue term, as the formula of the bribe reads
	   it: the whole sum is tired together. */
	const double NpcRating = (NpcStats.Skills[24].Value() + NpcStats.Attributes[6].Value() / fPersonalityMod
		+ NpcStats.Attributes[7].Value() / fLuckMod + State->Reputation(Speaker_.Id) * fReputationMod)
		* MwWalkRules::FatigueTerm(WalkGmsts, NpcStats.Fatigue.Current, NpcStats.Fatigue.Base);
	const int32 CurrentDisp = Speaker_.Disposition;
	const double Target = FMath::Max(iPerMinChance,
		(1.0 - 0.02 * FMath::Abs(CurrentDisp - 50)) * (PcRating - NpcRating + 50) + fBribeMod);
	const int32 Roll = FMath::RandRange(0, 99);
	const bool bSuccess = Roll <= static_cast<int32>(Target);
	const double C = (Target - Roll) * fPerDieRollMult;
	const int32 TempDelta = FMath::Clamp(static_cast<int32>((bSuccess ? FMath::Max(iPerMinChange, C) : C) * fPerTempMult),
		-CurrentDisp, 100 - CurrentDisp);
	const int32 Permanent = static_cast<int32>(static_cast<double>(TempDelta) / fPerTempMult);
	// The permanent write goes to the raw base of the world, not to the effective disposition the window shows.
	const int32 BaseDisp = State->NpcDisposition(Speaker_.Id, ActorBrief_);
	if (bSuccess)
	{
		// The base stock of the NPC is seeded before the gold lands, so the bribe cannot erase or mask it.
		TArray<FString> LeveledIds;
		State->SeedNpcInventory(Speaker_.Id, *Content_, LeveledIds);
		State->Remove(TEXT("Gold_001"), Gold);
		if (!State->NpcGive(Speaker_.Id, TEXT("Gold_001"), Gold))
		{
			// The NPC could not take the gold: refund the player, no disposition moves, no bribe was made.
			State->Give(TEXT("Gold_001"), Gold);
			return false;
		}
		State->SetNpcDisposition(Speaker_.Id, BaseDisp + Permanent);
		BribeSessionOffset_ += TempDelta - Permanent;
	}
	else
	{
		// A failed roll costs no gold; the disposition still moves by its small change.
		State->SetNpcDisposition(Speaker_.Id, BaseDisp + Permanent);
		BribeSessionOffset_ += TempDelta - Permanent;
	}
	// The response of the store when it holds one, and the English notice of the engine when it does not.
	const MwDialogue::FDialogue* Response = Store_ != nullptr
		? Store_->Topic(bSuccess ? TEXT("Bribe Success") : TEXT("Bribe Fail"))
		: nullptr;
	const MwDialogue::FInfo* ResponseInfo = Response != nullptr
		? (ArmActorLocals(), MwDialogue::Search(*Response, Speaker_, Player_, State_, /*bStrict*/ true))
		: nullptr;
	if (ResponseInfo != nullptr)
	{
		AddEntry(FMwDialogueEntry::EKind::Answer, ResponseInfo->Text);
	}
	else
	{
		AddNotice(FString::Printf(TEXT("Bribe of %d gold %s."), Gold,
			bSuccess ? TEXT("worked") : TEXT("failed")));
	}
	RefreshPlayerFromWorld();
	View_.Topics = AvailableTopics();
	// Any genuine attempted roll is a bribe the window made, failure included.
	return true;
}

void FMwDialogueSession::Goodbye()
{
	if (!bStarted)
	{
		return;
	}
	// goodbyeSelected and exitDialog: the window closes; the permanent disposition change of stage 5 is not
	// applied here.
	View_.Topics = AvailableTopics();
	View_.bEnded = true;
	UE_LOG(LogMw, Display, TEXT("dialogue: goodbye to %s"), *Speaker_.Id);
}
