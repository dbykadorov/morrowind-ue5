// The DIAL and INFO records of an ESM and the speaker/player part of the dialogue filter: the port of
// tools/tes3tool/dialogue.py, which follows loaddial.cpp, loadinfo.cpp, filter.cpp and selectwrapper.cpp of
// OpenMW 0.48 (vendor/OpenMW-src).
#include "Data/MwDialogue.h"
#include "Algo/StableSort.h"
#include "Data/MwContent.h"
#include "Misc/Paths.h"

namespace MwDialogue
{
	namespace
	{
		// The bytes of a subrecord; null and size 0 when it holds nothing.
		const uint8* MwDialoguePayload(const TArray<uint8>& Data, const FMwEsmSub& Sub, int32& OutSize)
		{
			OutSize = Sub.Size;
			if (Sub.Offset < 0 || Sub.Offset >= Data.Num() || Sub.Size <= 0)
			{
				OutSize = 0;
				return nullptr;
			}
			return Data.GetData() + Sub.Offset;
		}

		// A subrecord as a string: NUL terminated and stripped of the white space at both ends, which is what
		// the _string of dialogue.py does.
		FString MwDialogueString(const TArray<uint8>& Data, const FMwEsmSub& Sub)
		{
			return MwEsmString(Data, Sub).TrimStartAndEnd();
		}

		int32 MwDialogueInt(const uint8* P, int32 Size, int32 At)
		{
			if (!P || At < 0 || At + 4 > Size)
			{
				return 0;
			}
			uint32 Raw = 0;
			memcpy(&Raw, P + At, 4);
			return static_cast<int32>(Raw);
		}

		uint32 MwDialogueUInt(const uint8* P, int32 Size, int32 At)
		{
			if (!P || At < 0 || At + 4 > Size)
			{
				return 0;
			}
			uint32 Raw = 0;
			memcpy(&Raw, P + At, 4);
			return Raw;
		}

		float MwDialogueFloat(const uint8* P, int32 Size, int32 At)
		{
			if (!P || At < 0 || At + 4 > Size)
			{
				return 0.f;
			}
			float Value = 0.f;
			memcpy(&Value, P + At, 4);
			return Value;
		}

		int32 MwDialogueInt16(const uint8* P, int32 Size, int32 At)
		{
			if (!P || At < 0 || At + 2 > Size)
			{
				return 0;
			}
			uint16 Raw = 0;
			memcpy(&Raw, P + At, 2);
			return static_cast<int16>(Raw);
		}

		int32 MwDialogueByte(const uint8* P, int32 Size, int32 At)
		{
			if (!P || At < 0 || At >= Size)
			{
				return 0;
			}
			return static_cast<int32>(P[At]);
		}

		// Misc::StringUtils::ciEqual.
		bool MwDialogueCiEqual(const FString& Left, const FString& Right)
		{
			return Left.Equals(Right, ESearchCase::IgnoreCase);
		}

		// The compare character of an SCVR rule (selectCompareImp).
		const TMap<TCHAR, FString>& MwDialogueCompares()
		{
			static const TMap<TCHAR, FString> Map = {
				{ TEXT('0'), TEXT("==") }, { TEXT('1'), TEXT("!=") }, { TEXT('2'), TEXT(">") },
				{ TEXT('3'), TEXT(">=") }, { TEXT('4'), TEXT("<") },  { TEXT('5'), TEXT("<=") },
			};
			return Map;
		}

		// SelectWrapper::getFunction: the type character of a rule that names a function directly.
		const TMap<FString, FString>& MwDialogueTypeFunctions()
		{
			static const TMap<FString, FString> Map = {
				{ TEXT("2"), TEXT("Function_Global") },      { TEXT("3"), TEXT("Function_Local") },
				{ TEXT("4"), TEXT("Function_Journal") },     { TEXT("5"), TEXT("Function_Item") },
				{ TEXT("6"), TEXT("Function_Dead") },        { TEXT("7"), TEXT("Function_NotId") },
				{ TEXT("8"), TEXT("Function_NotFaction") },  { TEXT("9"), TEXT("Function_NotClass") },
				{ TEXT("A"), TEXT("Function_NotRace") },     { TEXT("B"), TEXT("Function_NotCell") },
				{ TEXT("C"), TEXT("Function_NotLocal") },
			};
			return Map;
		}

		// decodeFunction: the function index of a type "1" rule.
		const TMap<int32, FString>& MwDialogueFunctions()
		{
			static const TMap<int32, FString> Map = {
				{ 0, TEXT("Function_RankLow") },
				{ 1, TEXT("Function_RankHigh") },
				{ 2, TEXT("Function_RankRequirement") },
				{ 3, TEXT("Function_Reputation") },
				{ 4, TEXT("Function_HealthPercent") },
				{ 5, TEXT("Function_PCReputation") },
				{ 6, TEXT("Function_PcLevel") },
				{ 7, TEXT("Function_PcHealthPercent") },
				{ 8, TEXT("Function_PcDynamicStat") },
				{ 9, TEXT("Function_PcDynamicStat") },
				{ 10, TEXT("Function_PcAttribute") },
				{ 38, TEXT("Function_PcGender") },
				{ 39, TEXT("Function_PcExpelled") },
				{ 40, TEXT("Function_PcCommonDisease") },
				{ 41, TEXT("Function_PcBlightDisease") },
				{ 42, TEXT("Function_PcClothingModifier") },
				{ 43, TEXT("Function_PcCrimeLevel") },
				{ 44, TEXT("Function_SameGender") },
				{ 45, TEXT("Function_SameRace") },
				{ 46, TEXT("Function_SameFaction") },
				{ 47, TEXT("Function_FactionRankDiff") },
				{ 48, TEXT("Function_Detected") },
				{ 49, TEXT("Function_Alarmed") },
				{ 50, TEXT("Function_Choice") },
				{ 58, TEXT("Function_PcCorprus") },
				{ 59, TEXT("Function_Weather") },
				{ 60, TEXT("Function_PcVampire") },
				{ 61, TEXT("Function_Level") },
				{ 62, TEXT("Function_Attacked") },
				{ 63, TEXT("Function_TalkedToPc") },
				{ 64, TEXT("Function_PcDynamicStat") },
				{ 65, TEXT("Function_CreatureTargetted") },
				{ 66, TEXT("Function_FriendlyHit") },
				{ 71, TEXT("Function_ShouldAttack") },
				{ 72, TEXT("Function_Werewolf") },
				{ 73, TEXT("Function_WerewolfKills") },
			};
			return Map;
		}

		// The index of a skill: 11..37 stand for skills 0..26.
		bool MwDialogueIsSkillIndex(int32 Index) { return Index >= 11 && Index <= 37; }

		// getArgument: the attribute, dynamic stat and AI setting an index stands for.
		int32 MwDialogueAttributeArgument(int32 Index)
		{
			switch (Index)
			{
			case 10: return 0;
			case 51: return 1;
			case 52: return 2;
			case 53: return 3;
			case 54: return 4;
			case 55: return 5;
			case 56: return 6;
			case 57: return 7;
			default: return INDEX_NONE;
			}
		}

		int32 MwDialogueDynamicStatArgument(int32 Index)
		{
			switch (Index)
			{
			case 8: return 1;
			case 9: return 2;
			case 64: return 0;
			default: return INDEX_NONE;
			}
		}

		int32 MwDialogueAiSettingArgument(int32 Index)
		{
			switch (Index)
			{
			case 67: return 1;
			case 68: return 0;
			case 69: return 3;
			case 70: return 2;
			default: return INDEX_NONE;
			}
		}

		// getType: the group a function belongs to.
		const TSet<FString>& MwDialogueIntegerFunctions()
		{
			static const TSet<FString> Set = {
				TEXT("Function_Journal"), TEXT("Function_Item"), TEXT("Function_Dead"), TEXT("Function_Choice"),
				TEXT("Function_AiSetting"), TEXT("Function_PcAttribute"), TEXT("Function_PcSkill"),
				TEXT("Function_FriendlyHit"), TEXT("Function_PcLevel"), TEXT("Function_PcGender"),
				TEXT("Function_PcClothingModifier"), TEXT("Function_PcCrimeLevel"), TEXT("Function_RankRequirement"),
				TEXT("Function_Level"), TEXT("Function_PCReputation"), TEXT("Function_Weather"),
				TEXT("Function_Reputation"), TEXT("Function_FactionRankDiff"), TEXT("Function_WerewolfKills"),
				TEXT("Function_RankLow"), TEXT("Function_RankHigh"), TEXT("Function_CreatureTargetted"),
			};
			return Set;
		}

		const TSet<FString>& MwDialogueNumericFunctions()
		{
			static const TSet<FString> Set = {
				TEXT("Function_Global"), TEXT("Function_Local"), TEXT("Function_NotLocal"),
				TEXT("Function_PcDynamicStat"), TEXT("Function_PcHealthPercent"), TEXT("Function_HealthPercent"),
			};
			return Set;
		}

		const TSet<FString>& MwDialogueBooleanFunctions()
		{
			static const TSet<FString> Set = {
				TEXT("Function_False"), TEXT("Function_SameGender"), TEXT("Function_SameRace"),
				TEXT("Function_SameFaction"), TEXT("Function_PcCommonDisease"), TEXT("Function_PcBlightDisease"),
				TEXT("Function_PcCorprus"), TEXT("Function_PcExpelled"), TEXT("Function_PcVampire"),
				TEXT("Function_TalkedToPc"), TEXT("Function_Alarmed"), TEXT("Function_Detected"),
				TEXT("Function_Attacked"), TEXT("Function_ShouldAttack"), TEXT("Function_Werewolf"),
			};
			return Set;
		}

		const TSet<FString>& MwDialogueInvertedFunctions()
		{
			static const TSet<FString> Set = {
				TEXT("Function_NotId"), TEXT("Function_NotFaction"), TEXT("Function_NotClass"),
				TEXT("Function_NotRace"), TEXT("Function_NotCell"),
			};
			return Set;
		}

		// The conditions this filter can answer without a script. Everything else passes and is reported.
		// The three script conditions are answered since runtime step 23 portion 3: the globals of the load
		// order and the locals of the script of the actor are in FState (Data/MwDialogue.h), which is what
		// testSelectStructNumeric and testFunctionLocal of filter.cpp read.
		const TSet<FString>& MwDialogueUnsupportedFunctions()
		{
			static const TSet<FString> Set = { TEXT("Function_False") };
			return Set;
		}

		// SelectWrapper::isNpcOnly: filter.cpp lets a creature pass every condition that only makes sense for
		// an NPC.
		const TSet<FString>& MwDialogueNpcOnlyFunctions()
		{
			static const TSet<FString> Set = {
				TEXT("Function_NotFaction"), TEXT("Function_NotClass"), TEXT("Function_NotRace"),
				TEXT("Function_SameGender"), TEXT("Function_SameRace"), TEXT("Function_SameFaction"),
				TEXT("Function_RankRequirement"), TEXT("Function_Reputation"), TEXT("Function_FactionRankDiff"),
				TEXT("Function_Werewolf"), TEXT("Function_WerewolfKills"), TEXT("Function_RankLow"),
				TEXT("Function_RankHigh"),
			};
			return Set;
		}

		// The two characters behind the type character of a type "1" rule are a decimal function index. The
		// int() of Python takes white space and a sign and nothing else; dialogue.py falls back to
		// Function_False when the tag is not a number, so the same rule is kept here.
		TOptional<int32> MwDialogueParseIndex(const FString& Tag)
		{
			FString Text = Tag.TrimStartAndEnd();
			int32 At = 0;
			int32 Sign = 1;
			if (At < Text.Len() && (Text[At] == TEXT('+') || Text[At] == TEXT('-')))
			{
				if (Text[At] == TEXT('-'))
				{
					Sign = -1;
				}
				++At;
			}
			if (At >= Text.Len())
			{
				return TOptional<int32>();
			}
			int32 Value = 0;
			for (; At < Text.Len(); ++At)
			{
				if (Text[At] < TEXT('0') || Text[At] > TEXT('9'))
				{
					return TOptional<int32>();
				}
				Value = Value * 10 + (Text[At] - TEXT('0'));
			}
			return Sign * Value;
		}

		// The index of the INFO of a topic that carries that id, case insensitively; INDEX_NONE without it.
		int32 MwDialogueInfoIndex(const TArray<FInfo>& Infos, const FString& Id)
		{
			if (Id.IsEmpty())
			{
				return INDEX_NONE;
			}
			for (int32 i = 0; i < Infos.Num(); ++i)
			{
				if (MwDialogueCiEqual(Infos[i].Id, Id))
				{
					return i;
				}
			}
			return INDEX_NONE;
		}

		int32 MwDialogueCount(TMap<FString, int32>& Counts, const FString& Key)
		{
			int32& At = Counts.FindOrAdd(Key);
			return ++At;
		}
	}

	const TCHAR* TopicTypeName(int32 Type)
	{
		switch (Type)
		{
		case TypeTopic: return TEXT("topic");
		case TypeVoice: return TEXT("voice");
		case TypeGreeting: return TEXT("greeting");
		case TypePersuasion: return TEXT("persuasion");
		case TypeJournal: return TEXT("journal");
		default: return TEXT("unknown");
		}
	}

	int32 TopicTypeOfName(const FString& Name)
	{
		if (Name == TEXT("topic")) return TypeTopic;
		if (Name == TEXT("voice")) return TypeVoice;
		if (Name == TEXT("greeting")) return TypeGreeting;
		if (Name == TEXT("persuasion")) return TypePersuasion;
		if (Name == TEXT("journal")) return TypeJournal;
		return TypeUnknown;
	}

	FString CompareName(TCHAR Compare)
	{
		if (Compare == TEXT('\0'))
		{
			return FString();
		}
		if (const FString* Name = MwDialogueCompares().Find(Compare))
		{
			return *Name;
		}
		return FString(1, &Compare);
	}

	FString FunctionName(int32 Index)
	{
		if (const FString* Found = MwDialogueFunctions().Find(Index))
		{
			return *Found;
		}
		if (MwDialogueIsSkillIndex(Index))
		{
			return TEXT("Function_PcSkill");
		}
		if (MwDialogueAttributeArgument(Index) != INDEX_NONE)
		{
			return TEXT("Function_PcAttribute");
		}
		if (MwDialogueDynamicStatArgument(Index) != INDEX_NONE)
		{
			return TEXT("Function_PcDynamicStat");
		}
		if (MwDialogueAiSettingArgument(Index) != INDEX_NONE)
		{
			return TEXT("Function_AiSetting");
		}
		return TEXT("Function_False");
	}

	int32 FunctionArgument(int32 Index)
	{
		if (const int32 Ai = MwDialogueAiSettingArgument(Index); Ai != INDEX_NONE)
		{
			return Ai;
		}
		if (const int32 Attribute = MwDialogueAttributeArgument(Index); Attribute != INDEX_NONE)
		{
			return Attribute;
		}
		if (MwDialogueIsSkillIndex(Index))
		{
			return Index - 11;
		}
		if (const int32 Stat = MwDialogueDynamicStatArgument(Index); Stat != INDEX_NONE)
		{
			return Stat;
		}
		return 0;
	}

	FString SelectType(const FString& Function)
	{
		if (MwDialogueIntegerFunctions().Contains(Function))
		{
			return TEXT("integer");
		}
		if (MwDialogueNumericFunctions().Contains(Function))
		{
			return TEXT("numeric");
		}
		if (MwDialogueBooleanFunctions().Contains(Function))
		{
			return TEXT("boolean");
		}
		if (MwDialogueInvertedFunctions().Contains(Function))
		{
			return TEXT("inverted");
		}
		return TEXT("none");
	}

	FCondition ParseSelectRule(const FString& Rule)
	{
		FCondition Condition;
		Condition.Rule = Rule;
		Condition.Unknown = Rule.Mid(0, 1);
		Condition.Type = Rule.Mid(1, 1);
		Condition.Tag = Rule.Mid(2, 2);
		Condition.Compare = CompareName(Rule.Len() > 4 ? Rule[4] : TEXT('\0'));
		Condition.Name = Rule.Mid(5);
		if (Condition.Type == TEXT("1"))
		{
			const TOptional<int32> Index = MwDialogueParseIndex(Condition.Tag);
			if (Index.IsSet())
			{
				Condition.Index = Index;
				Condition.Function = FunctionName(Index.GetValue());
			}
			else
			{
				// istringstream leaves 0; decodeFunction has no case for a name, so Function_False.
				Condition.Function = TEXT("Function_False");
			}
		}
		else
		{
			const FString* Found = MwDialogueTypeFunctions().Find(Condition.Type);
			Condition.Function = Found ? *Found : TEXT("Function_None");
		}
		Condition.Argument = Condition.Index.IsSet() ? FunctionArgument(Condition.Index.GetValue()) : 0;
		Condition.SelectType = SelectType(Condition.Function);
		return Condition;
	}

	FInfo ParseInfo(const FMwEsmRecord& Rec)
	{
		FInfo Info;
		const TArray<FMwEsmSub> Subs = MwEsmSubrecords(Rec.Data);
		TOptional<FCondition> Pending;
		for (const FMwEsmSub& Sub : Subs)
		{
			int32 Size = 0;
			const uint8* P = MwDialoguePayload(Rec.Data, Sub, Size);
			if (Sub.Type == TEXT("INAM"))
			{
				Info.Id = MwDialogueString(Rec.Data, Sub);
			}
			else if (Sub.Type == TEXT("PNAM"))
			{
				Info.Prev = MwDialogueString(Rec.Data, Sub);
			}
			else if (Sub.Type == TEXT("NNAM"))
			{
				Info.Next = MwDialogueString(Rec.Data, Sub);
			}
			else if (Sub.Type == TEXT("DATA") && Size >= InfoDataSize)
			{
				// int unknown, int disposition-or-journal-index, and rank, gender, PC rank and an unknown byte,
				// all signed (loadinfo.cpp).
				Info.Unknown1 = MwDialogueInt(P, Size, 0);
				const int32 Value = MwDialogueInt(P, Size, 4);
				Info.Disposition = Value;
				Info.JournalIndex = Value;
				Info.Rank = static_cast<int8>(MwDialogueByte(P, Size, 8));
				Info.Gender = static_cast<int8>(MwDialogueByte(P, Size, 9));
				Info.PcRank = static_cast<int8>(MwDialogueByte(P, Size, 10));
				Info.Unknown2 = static_cast<int8>(MwDialogueByte(P, Size, 11));
			}
			else if (Sub.Type == TEXT("ONAM"))
			{
				Info.Actor = MwDialogueString(Rec.Data, Sub);
			}
			else if (Sub.Type == TEXT("RNAM"))
			{
				Info.Race = MwDialogueString(Rec.Data, Sub);
			}
			else if (Sub.Type == TEXT("CNAM"))
			{
				Info.Class = MwDialogueString(Rec.Data, Sub);
			}
			else if (Sub.Type == TEXT("FNAM"))
			{
				Info.Faction = MwDialogueString(Rec.Data, Sub);
				Info.bFactionLess = Info.Faction == FactionlessId;
			}
			else if (Sub.Type == TEXT("ANAM"))
			{
				Info.Cell = MwDialogueString(Rec.Data, Sub);
			}
			else if (Sub.Type == TEXT("DNAM"))
			{
				Info.PcFaction = MwDialogueString(Rec.Data, Sub);
			}
			else if (Sub.Type == TEXT("SNAM"))
			{
				Info.Sound = MwDialogueString(Rec.Data, Sub);
			}
			else if (Sub.Type == TEXT("NAME"))
			{
				Info.Text = MwDialogueString(Rec.Data, Sub);
			}
			else if (Sub.Type == TEXT("SCVR"))
			{
				Pending = ParseSelectRule(MwDialogueString(Rec.Data, Sub));
			}
			else if ((Sub.Type == TEXT("INTV") || Sub.Type == TEXT("FLTV")) && Pending.IsSet())
			{
				// Variant::read with Format_Info: the value of a condition is the INTV or the FLTV behind it.
				FCondition Condition = Pending.GetValue();
				Condition.ValueType = Sub.Type == TEXT("INTV") ? TEXT("int") : TEXT("float");
				Condition.Value = Sub.Type == TEXT("INTV") ? static_cast<double>(MwDialogueInt(P, Size, 0))
														   : static_cast<double>(MwDialogueFloat(P, Size, 0));
				Info.Conditions.Add(MoveTemp(Condition));
				Pending.Reset();
			}
			else if (Sub.Type == TEXT("BNAM"))
			{
				Info.ResultScript = MwDialogueString(Rec.Data, Sub);
			}
			else if (Sub.Type == TEXT("QSTN"))
			{
				Info.QuestStatus = TEXT("name");
			}
			else if (Sub.Type == TEXT("QSTF"))
			{
				Info.QuestStatus = TEXT("finished");
			}
			else if (Sub.Type == TEXT("QSTR"))
			{
				Info.QuestStatus = TEXT("restart");
			}
			else if (Sub.Type == TEXT("DELE"))
			{
				Info.bDeleted = true;
			}
		}
		return Info;
	}

	FDialogue ParseDialogue(const FMwEsmRecord& Rec)
	{
		FDialogue Dialogue;
		const TArray<FMwEsmSub> Subs = MwEsmSubrecords(Rec.Data);
		for (const FMwEsmSub& Sub : Subs)
		{
			int32 Size = 0;
			const uint8* P = MwDialoguePayload(Rec.Data, Sub, Size);
			if (Sub.Type == TEXT("NAME") && Dialogue.Id.IsEmpty())
			{
				Dialogue.Id = MwDialogueString(Rec.Data, Sub);
			}
			else if (Sub.Type == TEXT("DATA") && Size > 0)
			{
				Dialogue.Type = Size == 1 ? MwDialogueByte(P, Size, 0) : TypeUnknown;
			}
			else if (Sub.Type == TEXT("DELE"))
			{
				Dialogue.bDeleted = true;
				Dialogue.Type = TypeUnknown;
			}
		}
		Dialogue.TypeName = TopicTypeName(Dialogue.Type);
		return Dialogue;
	}

	FNpcBrief ParseNpcBrief(const FMwEsmRecord& Rec)
	{
		FNpcBrief Npc;
		const TArray<FMwEsmSub> Subs = MwEsmSubrecords(Rec.Data);
		for (const FMwEsmSub& Sub : Subs)
		{
			int32 Size = 0;
			const uint8* P = MwDialoguePayload(Rec.Data, Sub, Size);
			if (Sub.Type == TEXT("NAME") && Npc.Id.IsEmpty())
			{
				Npc.Id = MwDialogueString(Rec.Data, Sub);
			}
			else if (Sub.Type == TEXT("FNAM"))
			{
				Npc.Name = MwDialogueString(Rec.Data, Sub);
			}
			else if (Sub.Type == TEXT("RNAM"))
			{
				Npc.Race = MwDialogueString(Rec.Data, Sub);
			}
			else if (Sub.Type == TEXT("CNAM"))
			{
				Npc.Class = MwDialogueString(Rec.Data, Sub);
			}
			else if (Sub.Type == TEXT("ANAM"))
			{
				Npc.Faction = MwDialogueString(Rec.Data, Sub);
			}
			else if (Sub.Type == TEXT("SCRI"))
			{
				Npc.Script = MwDialogueString(Rec.Data, Sub);
			}
			else if (Sub.Type == TEXT("FLAG") && Size >= 4)
			{
				Npc.bFemale = (MwDialogueUInt(P, Size, 0) & 0x0001u) != 0u;
			}
			else if (Sub.Type == TEXT("NPDT") && (Size == 12 || Size == 52))
			{
				// loadnpc.cpp: 12 bytes for an NPC with auto-calculated stats (level, disposition, reputation,
				// rank, gold), 52 with the attributes and the skills in front.
				if (Size == 12)
				{
					Npc.Level = MwDialogueInt16(P, Size, 0);
					Npc.Disposition = MwDialogueByte(P, Size, 2);
					Npc.Reputation = MwDialogueByte(P, Size, 3);
					Npc.Rank = MwDialogueByte(P, Size, 4);
					Npc.Gold = MwDialogueInt(P, Size, 8);
				}
				else
				{
					Npc.Level = MwDialogueInt16(P, Size, 0);
					Npc.Disposition = MwDialogueByte(P, Size, 44);
					Npc.Reputation = MwDialogueByte(P, Size, 45);
					Npc.Rank = MwDialogueByte(P, Size, 46);
					Npc.Gold = MwDialogueInt(P, Size, 48);
				}
			}
		}
		return Npc;
	}

	FSpeaker SpeakerFromNpc(const FNpcBrief& Npc, const FString& Cell, int32 Disposition)
	{
		FSpeaker Speaker;
		Speaker.Id = Npc.Id;
		Speaker.Name = Npc.Name;
		Speaker.Race = Npc.Race;
		Speaker.Class = Npc.Class;
		Speaker.Faction = Npc.Faction;
		// NPC::getFactionRank of loadnpc.cpp: no faction, no rank.
		Speaker.Rank = Npc.Faction.IsEmpty() ? -1 : Npc.Rank;
		Speaker.bFemale = Npc.bFemale;
		Speaker.Cell = Cell;
		Speaker.Disposition = Disposition < 0 ? Npc.Disposition : Disposition;
		Speaker.Level = Npc.Level;
		Speaker.Reputation = Npc.Reputation;
		Speaker.Script = Npc.Script;
		Speaker.bIsNpc = true;
		return Speaker;
	}

	FSpeaker SpeakerFromCreature(const FMwEsmCreature& Creature, const FString& Cell)
	{
		FSpeaker Speaker;
		Speaker.Id = Creature.Id;
		// The FNAM of the record; Creature::getName (creature.cpp:214-220) falls back to the id when it is empty.
		Speaker.Name = Creature.Name.IsEmpty() ? Creature.Id : Creature.Name;
		// A creature has no race, no class, no faction and no rank: filter.cpp does not ask for them, and the
		// %variables of a reply that name them have no value (see FMwDialogueSession::MakeVariables).
		Speaker.Rank = -1;
		Speaker.bFemale = false;
		Speaker.Cell = Cell;
		// No disposition: testDisposition of filter.cpp:161-167 passes every disposition rule for a creature.
		Speaker.Disposition = 0;
		Speaker.Level = Creature.Level;
		Speaker.Reputation = 0;
		Speaker.Script = Creature.Script;
		Speaker.bIsNpc = false;
		return Speaker;
	}

	int32 FPlayer::RankIn(const FString& Faction) const
	{
		// Filter::getFactionRank and Filter::testPlayer: the rank of the player in a faction is the value in the
		// map of the factions it joined, and a faction it never joined is not in that map at all. FindRef would
		// answer 0, which is the rank of a recruit; the answer of the reference is -1, "no rank here".
		const int32* Found = FactionRanks.Find(Faction.ToLower());
		return Found ? *Found : -1;
	}

	int32 FPlayer::CountItem(const FString& ItemId) const
	{
		return Items.FindRef(ItemId.ToLower());
	}

	bool SelectCompare(const FString& Compare, double Value, double Wanted)
	{
		if (Compare == TEXT("==")) return Value == Wanted;
		if (Compare == TEXT("!=")) return Value != Wanted;
		if (Compare == TEXT(">")) return Value > Wanted;
		if (Compare == TEXT(">=")) return Value >= Wanted;
		if (Compare == TEXT("<")) return Value < Wanted;
		if (Compare == TEXT("<=")) return Value <= Wanted;
		// dialogue.py raises here; a filter that reads a record must not stop on one bad rule.
		return false;
	}

	bool CellMatches(const FString& Cell, const FString& Wanted)
	{
		return Cell.Len() >= Wanted.Len() && Cell.Left(Wanted.Len()).Equals(Wanted, ESearchCase::IgnoreCase);
	}

	bool TestActor(const FInfo& Info, const FSpeaker& Speaker)
	{
		const bool bNpc = Speaker.bIsNpc;

		bool bActorOk;
		if (bNpc)
			bActorOk = Info.Actor.IsEmpty() || MwDialogueCiEqual(Info.Actor, Speaker.Id);
		else
			bActorOk = !Info.Actor.IsEmpty() && MwDialogueCiEqual(Info.Actor, Speaker.Id);

		const bool bRaceOk = !bNpc || Info.Race.IsEmpty() || MwDialogueCiEqual(Info.Race, Speaker.Race);
		const bool bClassOk = !bNpc || Info.Class.IsEmpty() || MwDialogueCiEqual(Info.Class, Speaker.Class);

		bool bFactionOk = true;
		bool bRankOk = true;
		if (bNpc)
		{
			if (Info.bFactionLess)
			{
				bFactionOk = Speaker.Faction.IsEmpty();
				bRankOk = true;
			}
			else
			{
				bFactionOk = Info.Faction.IsEmpty() || MwDialogueCiEqual(Info.Faction, Speaker.Faction);
				const bool bRankCheck = !Info.Faction.IsEmpty() || Info.Rank != -1;
				bRankOk = !bRankCheck || Speaker.Rank >= Info.Rank;
			}
		}

		bool bGenderOk = true;
		if (bNpc)
		{
			if (Info.Gender == 0)
				bGenderOk = !Speaker.bFemale;
			else if (Info.Gender == 1)
				bGenderOk = Speaker.bFemale;
		}

		return bActorOk && bRaceOk && bClassOk && bFactionOk && bRankOk && bGenderOk;
	}

	bool TestPlayer(const FInfo& Info, const FPlayer& Player, const FSpeaker& Speaker)
	{
		bool bMembershipOk = true;
		if (!Info.PcFaction.IsEmpty() || Info.PcRank != -1)
		{
			const FString& Faction = !Info.PcFaction.IsEmpty() ? Info.PcFaction : Speaker.Faction;
			const int32 Rank = Faction.IsEmpty() ? -1 : Player.RankIn(Faction);
			bMembershipOk = Rank >= 0 && Rank >= Info.PcRank;
		}

		const bool bCellOk = Info.Cell.IsEmpty() || CellMatches(Player.Cell, Info.Cell);

		return bMembershipOk && bCellOk;
	}

	bool TestDisposition(const FInfo& Info, const FSpeaker& Speaker, bool Invert)
	{
		if (!Speaker.bIsNpc)
			return true;

		if (Invert)
			return Info.Disposition == 0 || Speaker.Disposition < Info.Disposition;

		return Speaker.Disposition >= Info.Disposition;
	}

	bool TestCondition(const FCondition& Condition, const FSpeaker& Speaker, const FPlayer& Player,
					   const FState& State, bool bStrict, FString& OutUnsupported)
	{
		OutUnsupported.Empty();
		const FString& Function = Condition.Function;
		const double Wanted = Condition.Value;
		const FString& Name = Condition.Name;

		if (MwDialogueUnsupportedFunctions().Contains(Function))
		{
			OutUnsupported = Function;
			return !bStrict;
		}
		if (MwDialogueNpcOnlyFunctions().Contains(Function) && !Speaker.bIsNpc)
		{
			// "If the actor is a creature, we pass all conditions only applicable to NPCs."
			return true;
		}

		if (Function == TEXT("Function_Journal"))
		{
			return SelectCompare(Condition.Compare, Player.Journal.FindRef(Name.ToLower()), Wanted);
		}
		if (Function == TEXT("Function_Item"))
		{
			return SelectCompare(Condition.Compare, static_cast<double>(Player.CountItem(Name)), Wanted);
		}
		if (Function == TEXT("Function_Dead"))
		{
			return SelectCompare(Condition.Compare, static_cast<double>(Player.Deaths.FindRef(Name.ToLower())),
								 Wanted);
		}
		if (Function == TEXT("Function_Choice"))
		{
			if (State.Choice == -1)
			{
				// "If not currently in a choice, we reject all conditions that test against choices."
				return false;
			}
			return SelectCompare(Condition.Compare, static_cast<double>(State.Choice), Wanted);
		}
		if (Function == TEXT("Function_Global"))
		{
			if (!State.bGlobalsKnown)
			{
				OutUnsupported = Function;
				return !bStrict;
			}
			// testSelectStructNumeric: "internally all globals are float :(". A name the world does not know is 0.
			return SelectCompare(Condition.Compare, State.Globals.FindRef(Name.ToLower()), Wanted);
		}
		if (Function == TEXT("Function_Local") || Function == TEXT("Function_NotLocal"))
		{
			/* testFunctionLocal (filter.cpp 174-206) answers the local conditions for every actor: one that names
			   no script has no locals, so Function_Local fails and Function_NotLocal passes even when this run read
			   no SCPT record. The locals are unknown only for a scripted actor whose script this run did not read. */
			if (!State.bLocalsKnown && !Speaker.Script.IsEmpty())
			{
				OutUnsupported = Function;
				return !bStrict;
			}
			if (Function == TEXT("Function_Local"))
			{
				return TestFunctionLocal(Condition, Speaker, State);
			}
			// "case SelectWrapper::Function_NotLocal: return !testFunctionLocal (select);"
			return !TestFunctionLocal(Condition, Speaker, State);
		}
		if (Function == TEXT("Function_PcLevel"))
		{
			return SelectCompare(Condition.Compare, static_cast<double>(Player.Level), Wanted);
		}
		if (Function == TEXT("Function_PcGender"))
		{
			return SelectCompare(Condition.Compare, Player.bFemale ? 1.0 : 0.0, Wanted);
		}
		if (Function == TEXT("Function_PcAttribute"))
		{
			return SelectCompare(Condition.Compare, static_cast<double>(Player.Attributes.FindRef(Condition.Argument)),
								 Wanted);
		}
		if (Function == TEXT("Function_PcSkill"))
		{
			return SelectCompare(Condition.Compare, static_cast<double>(Player.Skills.FindRef(Condition.Argument)),
								 Wanted);
		}
		if (Function == TEXT("Function_PCReputation"))
		{
			return SelectCompare(Condition.Compare, static_cast<double>(Player.Reputation), Wanted);
		}
		if (Function == TEXT("Function_PcCrimeLevel"))
		{
			return SelectCompare(Condition.Compare, static_cast<double>(Player.CrimeLevel), Wanted);
		}
		if (Function == TEXT("Function_SameGender"))
		{
			return SelectCompare(Condition.Compare, Player.bFemale == Speaker.bFemale ? 1.0 : 0.0, Wanted);
		}
		if (Function == TEXT("Function_SameRace"))
		{
			return SelectCompare(Condition.Compare, MwDialogueCiEqual(Speaker.Race, Player.Race) ? 1.0 : 0.0, Wanted);
		}
		if (Function == TEXT("Function_SameFaction"))
		{
			const bool bSame = !Speaker.Faction.IsEmpty() && Player.RankIn(Speaker.Faction) >= 0;
			return SelectCompare(Condition.Compare, bSame ? 1.0 : 0.0, Wanted);
		}
		if (Function == TEXT("Function_NotId"))
		{
			return SelectCompare(Condition.Compare, MwDialogueCiEqual(Speaker.Id, Name) ? 0.0 : 1.0, Wanted);
		}
		if (Function == TEXT("Function_NotFaction"))
		{
			return SelectCompare(Condition.Compare, MwDialogueCiEqual(Speaker.Faction, Name) ? 0.0 : 1.0, Wanted);
		}
		if (Function == TEXT("Function_NotClass"))
		{
			return SelectCompare(Condition.Compare, MwDialogueCiEqual(Speaker.Class, Name) ? 0.0 : 1.0, Wanted);
		}
		if (Function == TEXT("Function_NotRace"))
		{
			return SelectCompare(Condition.Compare, MwDialogueCiEqual(Speaker.Race, Name) ? 0.0 : 1.0, Wanted);
		}
		if (Function == TEXT("Function_NotCell"))
		{
			return SelectCompare(Condition.Compare, CellMatches(Speaker.Cell, Name) ? 0.0 : 1.0, Wanted);
		}
		if (Function == TEXT("Function_TalkedToPc"))
		{
			return SelectCompare(Condition.Compare, State.bTalkedToPc ? 1.0 : 0.0, Wanted);
		}
		if (Function == TEXT("Function_Level"))
		{
			return SelectCompare(Condition.Compare, static_cast<double>(Speaker.Level), Wanted);
		}
		if (Function == TEXT("Function_Reputation"))
		{
			return SelectCompare(Condition.Compare, static_cast<double>(Speaker.Reputation), Wanted);
		}
		if (Function == TEXT("Function_FactionRankDiff"))
		{
			const int32 Rank = Speaker.Faction.IsEmpty() ? -1 : Player.RankIn(Speaker.Faction);
			const double Value = Speaker.Faction.IsEmpty() ? 0.0 : static_cast<double>(Rank - Speaker.Rank);
			return SelectCompare(Condition.Compare, Value, Wanted);
		}
		if (Function == TEXT("Function_PcCommonDisease"))
		{
			if (!Player.bCommonDisease.IsSet())
			{
				// No world filled the membership: the condition stays unsupported, as before.
				OutUnsupported = Function;
				return !bStrict;
			}
			return SelectCompare(Condition.Compare, Player.bCommonDisease.GetValue() ? 1.0 : 0.0, Wanted);
		}
		if (Function == TEXT("Function_PcBlightDisease"))
		{
			if (!Player.bBlightDisease.IsSet())
			{
				OutUnsupported = Function;
				return !bStrict;
			}
			return SelectCompare(Condition.Compare, Player.bBlightDisease.GetValue() ? 1.0 : 0.0, Wanted);
		}
		if (Function == TEXT("Function_PcCorprus"))
		{
			if (!Player.bCorprus.IsSet())
			{
				OutUnsupported = Function;
				return !bStrict;
			}
			return SelectCompare(Condition.Compare, Player.bCorprus.GetValue() ? 1.0 : 0.0, Wanted);
		}
		if (Function == TEXT("Function_Weather"))
		{
			if (!State.bExterior)
			{
				return false;
			}
			return SelectCompare(Condition.Compare, static_cast<double>(State.Weather), Wanted);
		}

		// Rank, AI, clothing, combat and werewolf conditions: a later stage answers them.
		OutUnsupported = Function;
		return !bStrict;
	}

	bool TestFunctionLocal(const FCondition& Condition, const FSpeaker& Speaker, const FState& State)
	{
		// Filter::testFunctionLocal, line by line.
		if (Speaker.Script.IsEmpty())
		{
			return false; // no script
		}
		const FString Key = Condition.Name.ToLower();
		if (State.LocalTypes.Find(Key) == nullptr)
		{
			return false; // script does not have a variable of this name
		}
		// The paged locals of the reference: `if (locals.isEmpty()) return select.selectCompare (0);`, and a
		// declared name the script never wrote holds the 0 the locals were declared with.
		const double Value = State.Locals != nullptr ? State.Locals->FindRef(Key) : 0.0;
		return SelectCompare(Condition.Compare, Value, Condition.Value);
	}

	TMap<FString, TCHAR> ParseScriptLocals(const FString& Source)
	{
		// Compiler::DeclarationParser: State_Begin waits for the keyword short, long or float, State_Name takes
		// the next word as the name, and anything else on that line is "extra text after local variable
		// declaration". The scanner of scanner.l ends a line at ';' as well as at a newline.
		TMap<FString, TCHAR> Out;
		TArray<FString> Lines;
		Source.ParseIntoArrayLines(Lines, /*CullEmpty=*/ false);
		for (FString Line : Lines)
		{
			const int32 Comment = Line.Find(TEXT(";"), ESearchCase::CaseSensitive);
			if (Comment != INDEX_NONE)
			{
				Line = Line.Left(Comment);
			}
			TArray<FString> Words;
			Line.ParseIntoArrayWS(Words);
			if (Words.Num() < 2)
			{
				continue;
			}
			const FString Kind = Words[0].ToLower();
			TCHAR Type = 0;
			if (Kind == TEXT("short"))
			{
				Type = TEXT('s');
			}
			else if (Kind == TEXT("long"))
			{
				Type = TEXT('l');
			}
			else if (Kind == TEXT("float"))
			{
				Type = TEXT('f');
			}
			if (Type == 0)
			{
				continue;
			}
			const FString Name = Words[1].ToLower();
			if (Name.IsEmpty())
			{
				continue;
			}
			// Locals::declare keeps the first type of a name; a re-declaration is a warning (declarationparser.cpp).
			Out.FindOrAdd(Name, Type);
		}
		return Out;
	}

	bool TestConditions(const FInfo& Info, const FSpeaker& Speaker, const FPlayer& Player, const FState& State,
						bool bStrict, TArray<FString>& Unsupported)
	{
		for (const FCondition& Condition : Info.Conditions)
		{
			FString Why;
			const bool bOk = TestCondition(Condition, Speaker, Player, State, bStrict, Why);
			if (!Why.IsEmpty())
			{
				Unsupported.Add(Why);
			}
			if (!bOk)
			{
				return false;
			}
		}
		return true;
	}

	void AddInfo(FDialogue& Topic, FInfo&& Info, bool bMerge)
	{
		if (bMerge)
		{
			const int32 ExistingIndex = MwDialogueInfoIndex(Topic.Infos, Info.Id);
			if (ExistingIndex != INDEX_NONE)
			{
				if (Topic.Infos[ExistingIndex].Prev == Info.Prev)
				{
					Topic.Infos[ExistingIndex] = MoveTemp(Info);
					return;
				}
				Topic.Infos.RemoveAt(ExistingIndex, 1, EAllowShrinking::No);
			}
		}

		int32 Position = Topic.Infos.Num();
		if (bMerge)
		{
			if (Info.Prev.IsEmpty())
			{
				Position = 0;
			}
			else
			{
				const int32 PrevIndex = MwDialogueInfoIndex(Topic.Infos, Info.Prev);
				if (PrevIndex != INDEX_NONE)
				{
					Position = PrevIndex + 1;
				}
			}
		}

		Topic.Infos.Insert(MoveTemp(Info), Position);
	}

	const FDialogue* FStore::Topic(const FString& Id) const
	{
		return Topics.Find(Id.ToLower());
	}

	TArray<const FDialogue*> FStore::TopicsOfType(const FString& Type) const
	{
		TArray<const FDialogue*> Found;
		for (const FString& Key : Order)
		{
			const FDialogue* Topic = Topics.Find(Key);
			if (Topic && Topic->TypeName == Type && !Topic->bDeleted)
			{
				Found.Add(Topic);
			}
		}
		// Store<ESM::Dialogue>::setUp sorts the topics by their id with a plain string compare, so the case of
		// the id matters: "Greeting 0" .. "Greeting 9" in that order.
		Algo::StableSort(Found, [](const FDialogue* A, const FDialogue* B) { return FCString::Strcmp(*A->Id, *B->Id) < 0; });
		return Found;
	}

	TArray<const FInfo*> FStore::InfosOf(const FString& TopicId) const
	{
		TArray<const FInfo*> Infos;
		if (const FDialogue* Found = Topic(TopicId))
		{
			for (const FInfo& Info : Found->Infos)
			{
				Infos.Add(&Info);
			}
		}
		return Infos;
	}

	const TMap<FString, TCHAR>* FStore::ScriptLocalsFor(const FString& ScriptId) const
	{
		// ScriptManager::getLocals: the locals of the script of that id, the first file of the load order that
		// has it winning is not OpenMW's rule here - a later SCPT record with the same id replaces the earlier
		// one, as it does for every record of ESMStore.
		return ScriptLocals.Find(ScriptId.ToLower());
	}

	bool AddEsm(FStore& Store, const FString& Path, FString& Error, bool bMerge)
	{
		// The topic the INFOs belong to, by its key: a TMap moves its elements as it grows, so the reader keeps
		// the key and looks the topic up again for every record.
		FString CurrentKey;
		bool bHaveCurrent = false;

		return MwForEachEsmRecord(Path, [&](const FMwEsmRecord& Rec) -> bool
		{
			if (Rec.Type == TEXT("DIAL"))
			{
				FDialogue Dialogue = ParseDialogue(Rec);
				MwDialogueCount(Store.Counts, TEXT("dial"));
				MwDialogueCount(Store.Counts, FString(TEXT("dial_")) + TopicTypeName(Dialogue.Type));
				if (Dialogue.bDeleted)
				{
					MwDialogueCount(Store.Counts, TEXT("dial_deleted"));
				}
				const FString Key = Dialogue.Id.ToLower();
				if (FDialogue* Existing = Store.Topics.Find(Key))
				{
					// A topic a later file names again keeps the id and the type of the first record; a DELE
					// leaves it with no INFO at all.
					if (Dialogue.bDeleted)
					{
						Existing->Infos.Reset();
					}
				}
				else
				{
					Dialogue.File = FPaths::GetCleanFilename(Path);
					Store.Topics.Add(Key, MoveTemp(Dialogue));
					Store.Order.Add(Key);
				}
				CurrentKey = Key;
				bHaveCurrent = true;
			}
			else if (Rec.Type == TEXT("INFO") && bHaveCurrent)
			{
				FDialogue* Topic = Store.Topics.Find(CurrentKey);
				if (Topic != nullptr)
				{
					FInfo Info = ParseInfo(Rec);
					MwDialogueCount(Store.Counts, TEXT("info"));
					if (Info.bDeleted)
					{
						MwDialogueCount(Store.Counts, TEXT("info_deleted"));
					}
					if (!Info.Conditions.IsEmpty())
					{
						MwDialogueCount(Store.Counts, TEXT("info_with_conditions"));
					}
					AddInfo(*Topic, MoveTemp(Info), bMerge);
				}
			}
			else if (Rec.Type == TEXT("SCPT"))
			{
				/* The locals one script declares. The dialogue filter asks for those of the script of the actor
				   (filter.cpp: ScriptManager::getLocals (scriptName)), and the SCPT record is the only place they
				   are written: SCHD names the script, SCTX holds its source (loadscpt.cpp). Like every record that
				   is neither DIAL nor INFO, this one turns the topic the INFOs belong to off. */
				FString Id;
				FString Text;
				for (const FMwEsmSub& Sub : MwEsmSubrecords(Rec.Data))
				{
					if (Sub.Type == TEXT("SCHD") && Id.IsEmpty())
					{
						// SCHD: the 32 byte id of the script, then five ints.
						Id = MwDialogueString(Rec.Data, Sub);
					}
					else if (Sub.Type == TEXT("SCTX"))
					{
						// The source keeps its line breaks: the declarations are one per line.
						Text = MwEsmString(Rec.Data, Sub);
					}
				}
				if (!Id.IsEmpty())
				{
					MwDialogueCount(Store.Counts, TEXT("script"));
					Store.ScriptLocals.Add(Id.ToLower(), ParseScriptLocals(Text));
				}
				bHaveCurrent = false;
			}
			else
			{
				bHaveCurrent = false;
			}
			return true;
		}, Error);
	}

	bool AddEsms(FStore& Store, TConstArrayView<FString> Paths, FString& Error)
	{
		// esmstore.cpp:176 gives readInfo `esm.getIndex() != 0`: only the first file of the load order appends
		// its INFOs in the order of the file, every later file merges into what the earlier ones made.
		int32 Index = 0;
		for (const FString& Path : Paths)
		{
			if (!AddEsm(Store, Path, Error, Index != 0))
			{
				return false;
			}
			++Index;
		}
		return true;
	}

	bool AddContent(FStore& Store, const FMwContent& Content, FString& Error)
	{
		// The load order of the game is the order MwLoadContent read the files of the content.
		return AddEsms(Store, Content.Files, Error);
	}

	TArray<const FInfo*> ListInfos(const FDialogue& Topic, const FSpeaker& Speaker, const FPlayer& Player,
								   const FState& State, TMap<FString, int32>& Unsupported, bool bSearchAll,
								   bool bInvertDisposition, bool bStrict)
	{
		TArray<const FInfo*> Infos;
		for (const FInfo& Info : Topic.Infos)
		{
			if (Info.bDeleted)
			{
				continue;
			}
			if (!TestActor(Info, Speaker) || !TestPlayer(Info, Player, Speaker))
			{
				continue;
			}
			TArray<FString> Skipped;
			if (!TestConditions(Info, Speaker, Player, State, bStrict, Skipped))
			{
				// filter.cpp moves on without counting what it could not answer for an INFO that failed.
				continue;
			}
			for (const FString& Why : Skipped)
			{
				++Unsupported.FindOrAdd(Why);
			}
			if (!TestDisposition(Info, Speaker, bInvertDisposition))
			{
				continue;
			}
			Infos.Add(&Info);
			if (!bSearchAll)
			{
				break;
			}
		}
		return Infos;
	}

	const FInfo* Search(const FDialogue& Topic, const FSpeaker& Speaker, const FPlayer& Player, const FState& State,
						bool bStrict)
	{
		TMap<FString, int32> Unsupported;
		const TArray<const FInfo*> Infos = ListInfos(Topic, Speaker, Player, State, Unsupported, false, false, bStrict);
		return Infos.IsEmpty() ? nullptr : Infos[0];
	}

	TArray<FGreeting> Greetings(const FStore& Store, const FSpeaker& Speaker, const FPlayer& Player,
								const FState& State, TMap<FString, int32>& Unsupported, bool bSearchAll, bool bStrict)
	{
		TArray<FGreeting> Found;
		for (const FDialogue* Topic : Store.TopicsOfType(TEXT("greeting")))
		{
			const TArray<const FInfo*> Infos =
				ListInfos(*Topic, Speaker, Player, State, Unsupported, bSearchAll, false, bStrict);
			for (const FInfo* Info : Infos)
			{
				FGreeting Greeting;
				Greeting.Topic = Topic->Id;
				Greeting.Info = Info;
				Found.Add(Greeting);
			}
			if (!Found.IsEmpty() && !bSearchAll)
			{
				break;
			}
		}
		return Found;
	}
}
