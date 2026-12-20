// Copyright (c) Morrowind Contributors. See LICENSE.

#include "Data/MwSaveFormat.h"

#include "Algo/Sort.h"
#include "Data/MwContent.h"
#include "Data/MwDialogue.h"
#include "Data/MwEquipment.h"
#include "Data/MwItems.h"
#include "Data/MwLeveled.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Math/NumericLimits.h"
#include "MwLog.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "World/MwScriptWorld.h"
#include "World/MwWorldState.h"

#include <cmath>

namespace MwSave
{
namespace
{
	// ------------------------------------------------------------------ the writer

	FString Indent(int32 Depth)
	{
		FString Out;
		for (int32 I = 0; I < Depth; ++I)
		{
			Out += TEXT("  ");
		}
		return Out;
	}

	/* The shortest decimal that reads back to the same double: 0.1 stays 0.1, 1e-9 stays 1e-09, 123456.789 stays
	   123456.789. A -0 keeps its sign, which is what the round-trip test asks for. */
	FString NumberText(double Value)
	{
		if (!std::isfinite(Value))
		{
			return TEXT("0.0");
		}
		if (Value == 0.0)
		{
			return std::signbit(Value) ? TEXT("-0.0") : TEXT("0.0");
		}
		for (int32 Precision = 1; Precision <= 17; ++Precision)
		{
			const FString Text = FString::Printf(TEXT("%.*g"), Precision, Value);
			if (FCString::Atod(*Text) == Value)
			{
				return Text;
			}
		}
		return FString::Printf(TEXT("%.17g"), Value);
	}

	FString Quote(const FString& Text)
	{
		FString Out = TEXT("\"");
		for (const TCHAR C : Text)
		{
			if (C == TEXT('"'))
			{
				Out += TEXT("\\\"");
			}
			else if (C == TEXT('\\'))
			{
				Out += TEXT("\\\\");
			}
			else if (C == TEXT('\n'))
			{
				Out += TEXT("\\n");
			}
			else if (C == TEXT('\r'))
			{
				Out += TEXT("\\r");
			}
			else if (C == TEXT('\t'))
			{
				Out += TEXT("\\t");
			}
			else if (C < 32)
			{
				Out += FString::Printf(TEXT("\\u%04x"), static_cast<int32>(C));
			}
			else
			{
				Out += C;
			}
		}
		return Out + TEXT("\"");
	}

	FString Object(const TArray<FString>& Fields, int32 Depth)
	{
		if (Fields.IsEmpty())
		{
			return TEXT("{}");
		}
		FString Out = TEXT("{");
		for (int32 I = 0; I < Fields.Num(); ++I)
		{
			Out += (I > 0 ? TEXT(",") : TEXT(""));
			Out += TEXT("\n") + Indent(Depth + 1) + Fields[I];
		}
		return Out + TEXT("\n") + Indent(Depth) + TEXT("}");
	}

	FString Array(const TArray<FString>& Items, int32 Depth)
	{
		if (Items.IsEmpty())
		{
			return TEXT("[]");
		}
		FString Out = TEXT("[");
		for (int32 I = 0; I < Items.Num(); ++I)
		{
			Out += (I > 0 ? TEXT(",") : TEXT(""));
			Out += TEXT("\n") + Indent(Depth + 1) + Items[I];
		}
		return Out + TEXT("\n") + Indent(Depth) + TEXT("]");
	}

	FString Field(const TCHAR* Key, const FString& Value)
	{
		return FString::Printf(TEXT("\"%s\": %s"), Key, *Value);
	}
	FString StrField(const TCHAR* Key, const FString& Value) { return Field(Key, Quote(Value)); }
	FString NumField(const TCHAR* Key, double Value) { return Field(Key, NumberText(Value)); }
	FString IntField(const TCHAR* Key, int64 Value) { return Field(Key, FString::Printf(TEXT("%lld"), Value)); }
	FString BoolField(const TCHAR* Key, bool Value) { return Field(Key, Value ? TEXT("true") : TEXT("false")); }

	FString GameTimeObject(const FMwGameTime& Time, int32 Depth)
	{
		return Object({ NumField(TEXT("hour"), Time.Hour), IntField(TEXT("day"), Time.Day),
					   IntField(TEXT("month"), Time.Month), IntField(TEXT("year"), Time.Year),
					   IntField(TEXT("days_passed"), Time.DaysPassed) }, Depth + 1);
	}

	// The keys of a map, ascending: two snapshots of one state are the same text.
	TArray<FString> SortedKeys(const TMap<FString, int32>& Table)
	{
		TArray<FString> Keys;
		for (const TPair<FString, int32>& Pair : Table)
		{
			Keys.Add(Pair.Key);
		}
		Algo::Sort(Keys, [](const FString& A, const FString& B) { return A.Compare(B) < 0; });
		return Keys;
	}

	TArray<FIntPair> SortedPairs(const TMap<FString, int32>& Table)
	{
		TArray<FIntPair> Out;
		for (const FString& Key : SortedKeys(Table))
		{
			FIntPair Pair;
			Pair.Key = Key;
			Pair.Value = Table[Key];
			Out.Add(Pair);
		}
		return Out;
	}

	TArray<FDoublePair> SortedDoublePairs(const TMap<FString, double>& Table)
	{
		TArray<FDoublePair> Out;
		TArray<FString> Keys;
		for (const TPair<FString, double>& Pair : Table)
		{
			Keys.Add(Pair.Key);
		}
		Algo::Sort(Keys, [](const FString& A, const FString& B) { return A.Compare(B) < 0; });
		for (const FString& Key : Keys)
		{
			FDoublePair Pair;
			Pair.Key = Key;
			Pair.Value = Table[Key];
			Out.Add(Pair);
		}
		return Out;
	}

	FString IntPairsArray(const TArray<FIntPair>& Pairs, const TCHAR* KeyName, int32 Depth)
	{
		TArray<FString> Items;
		for (const FIntPair& Pair : Pairs)
		{
			Items.Add(Object({ StrField(KeyName, Pair.Key), IntField(TEXT("value"), Pair.Value) }, Depth + 1));
		}
		return Array(Items, Depth);
	}

	FString DoublePairsArray(const TArray<FDoublePair>& Pairs, const TCHAR* KeyName, int32 Depth)
	{
		TArray<FString> Items;
		for (const FDoublePair& Pair : Pairs)
		{
			Items.Add(Object({ StrField(KeyName, Pair.Key), NumField(TEXT("value"), Pair.Value) }, Depth + 1));
		}
		return Array(Items, Depth);
	}

	FString StringArray(const TArray<FString>& Values, int32 Depth)
	{
		TArray<FString> Items;
		for (const FString& Value : Values)
		{
			Items.Add(Quote(Value));
		}
		return Array(Items, Depth);
	}

	FString VectorArray(const FVector& Value, int32 Depth)
	{
		return Array({ NumberText(Value.X), NumberText(Value.Y), NumberText(Value.Z) }, Depth + 1);
	}

	FString SlotsArray(const TArray<FSlot>& Slots, int32 Depth)
	{
		TArray<FString> Items;
		for (const FSlot& Slot : Slots)
		{
			Items.Add(Object({ StrField(TEXT("id"), Slot.Id), IntField(TEXT("count"), Slot.Count) }, Depth + 1));
		}
		return Array(Items, Depth);
	}

	FString KindText(MwLeveled::EKind Kind)
	{
		switch (Kind)
		{
		case MwLeveled::EKind::Creature: return TEXT("creature");
		case MwLeveled::EKind::Npc: return TEXT("npc");
		case MwLeveled::EKind::Item: return TEXT("item");
		case MwLeveled::EKind::None: return TEXT("none");
		case MwLeveled::EKind::Fail: return TEXT("fail");
		}
		return TEXT("none");
	}

	FString EntryObject(const FEntry& Entry, int32 Depth)
	{
		return Object({ StrField(TEXT("topic"), Entry.Topic), StrField(TEXT("info_id"), Entry.InfoId),
					   StrField(TEXT("text"), Entry.Text), StrField(TEXT("actor"), Entry.Actor) }, Depth + 1);
	}

	// Runtime step 41: one actor's stats, the same object for the player and for a changed actor.
	FString StatsObject(const FMwActorStats& Stats, int32 Depth)
	{
		auto Pairs = [Depth](const FMwStat* Values, int32 Count)
		{
			TArray<FString> Items;
			for (int32 I = 0; I < Count; ++I)
			{
				Items.Add(FString::Printf(TEXT("[%d, %d]"), Values[I].Base, Values[I].Modifier));
			}
			return Array(Items, Depth + 1);
		};
		auto Dynamic = [](const FMwDynamicStat& Value)
		{
			return FString::Printf(TEXT("[%s, %s]"), *NumberText(Value.Base), *NumberText(Value.Current));
		};
		TArray<FString> Fields = { IntField(TEXT("level"), Stats.Level),
					   Field(TEXT("attributes"), Pairs(Stats.Attributes, 8)),
					   Field(TEXT("skills"), Pairs(Stats.Skills, 27)),
					   Field(TEXT("health"), Dynamic(Stats.Health)),
					   Field(TEXT("magicka"), Dynamic(Stats.Magicka)),
					   Field(TEXT("fatigue"), Dynamic(Stats.Fatigue)),
					   NumField(TEXT("fortify_max_magicka"), Stats.FortifyMaxMagicka),
					   Field(TEXT("abilities"), StringArray(Stats.Abilities, Depth + 1)) };
		// The optional pending death notification of a per-ref combat record: written only when true, so the
		// object of every other record stays as it was and no format version bump is needed.
		if (Stats.bCombatDeathPending)
		{
			Fields.Add(BoolField(TEXT("combat_death_pending"), true));
		}
		// The optional script combat overrides of a per-ref record: written only when nondefault, so the
		// object of every other record stays as it was and no format version bump is needed.
		if (Stats.ScriptFight != -1)
		{
			Fields.Add(IntField(TEXT("script_fight"), Stats.ScriptFight));
		}
		if (Stats.ScriptCombat != 0)
		{
			Fields.Add(IntField(TEXT("script_combat"), Stats.ScriptCombat));
		}
		// The optional spellbook overrides: written only when nonempty, so the object of every other record
		// stays as it was.
		if (!Stats.GrantedSpells.IsEmpty())
		{
			Fields.Add(Field(TEXT("granted_spells"), StringArray(Stats.GrantedSpells, Depth + 1)));
		}
		if (!Stats.RemovedSpells.IsEmpty())
		{
			Fields.Add(Field(TEXT("removed_spells"), StringArray(Stats.RemovedSpells, Depth + 1)));
		}
		// The optional last-hit item of a per-ref combat record (OpenMW HitOnMe): written only when nonempty,
		// so the object of every other record stays as it was and no format version bump is needed.
		if (!Stats.CombatLastHitItem.IsEmpty())
		{
			Fields.Add(StrField(TEXT("combat_last_hit_item"), Stats.CombatLastHitItem));
		}
		// The optional active levitation dose: written only when both fields are positive, so the object of
		// every other record stays as it was and no format version bump is needed.
		if (Stats.LevitationSeconds > 0.f && Stats.LevitationMagnitude > 0.f)
		{
			Fields.Add(NumField(TEXT("levitation_seconds"), Stats.LevitationSeconds));
			Fields.Add(NumField(TEXT("levitation_magnitude"), Stats.LevitationMagnitude));
		}
		// The optional active Restore Health dose: written only when both fields are positive, so the object of
		// every other record stays as it was and no format version bump is needed.
		if (Stats.RestoreHealthSeconds > 0.f && Stats.RestoreHealthMagnitude > 0.f)
		{
			Fields.Add(NumField(TEXT("restore_health_seconds"), Stats.RestoreHealthSeconds));
			Fields.Add(NumField(TEXT("restore_health_magnitude"), Stats.RestoreHealthMagnitude));
		}
		return Object(Fields, Depth + 1);
	}

	FString ProgressObject(const FMwLevelProgress& Progress, int32 Depth)
	{
		auto Ints = [](const int32* Values, int32 Count)
		{
			TArray<FString> Items;
			for (int32 I = 0; I < Count; ++I)
			{
				Items.Add(FString::Printf(TEXT("%d"), Values[I]));
			}
			return TEXT("[") + FString::Join(Items, TEXT(", ")) + TEXT("]");
		};
		TArray<FString> SkillProgress;
		for (int32 I = 0; I < 27; ++I)
		{
			SkillProgress.Add(NumberText(Progress.SkillProgress[I]));
		}
		return Object({ IntField(TEXT("progress"), Progress.Progress),
					   Field(TEXT("skill_increases"), Ints(Progress.SkillIncreases, 8)),
					   Field(TEXT("spec_increases"), Ints(Progress.SpecIncreases, 3)),
					   Field(TEXT("skill_progress"), TEXT("[") + FString::Join(SkillProgress, TEXT(", ")) + TEXT("]")) },
					  Depth + 1);
	}

	FString WorldObject(const FWorldSection& World, int32 Depth)
	{
		TArray<FString> Taken;
		for (const FTakenRef& Ref : World.Taken)
		{
			Taken.Add(Object({ StrField(TEXT("cell"), Ref.Cell), IntField(TEXT("ref"), Ref.RefNum),
							 StrField(TEXT("id"), Ref.Id), IntField(TEXT("count"), Ref.Count) }, Depth + 3));
		}

		TArray<FString> Containers;
		for (const FContainer& Container : World.Containers)
		{
			TArray<FString> Rolls;
			for (const FRoll& Roll : Container.Rolls)
			{
				Rolls.Add(Object({ StrField(TEXT("id"), Roll.Id), IntField(TEXT("count"), Roll.Count),
								  StrField(TEXT("kind"), Roll.Kind), StrField(TEXT("why"), Roll.Why),
								  IntField(TEXT("depth"), Roll.Depth), StrField(TEXT("list"), Roll.List) },
								 Depth + 3));
			}
			Containers.Add(Object({ StrField(TEXT("cell"), Container.Cell), IntField(TEXT("ref"), Container.RefNum),
								   Field(TEXT("items"), SlotsArray(Container.Items, Depth + 3)),
								   Field(TEXT("rolls"), Array(Rolls, Depth + 3)),
								   StrField(TEXT("seed"), FString::Printf(TEXT("%llu"), Container.Seed)),
								   StrField(TEXT("state"), FString::Printf(TEXT("%llu"), Container.State)) },
								 Depth + 3));
		}

		TArray<FString> Factions;
		for (const FPlayerFaction& Faction : World.Player.Factions)
		{
			Factions.Add(Object({ StrField(TEXT("id"), Faction.Id), IntField(TEXT("rank"), Faction.Rank) }, Depth + 3));
		}
		const FString Player = Object({ StrField(TEXT("name"), World.Player.Name),
									   StrField(TEXT("race"), World.Player.Race),
									   BoolField(TEXT("female"), World.Player.bFemale),
									   StrField(TEXT("class"), World.Player.Class),
									   StrField(TEXT("birthsign"), World.Player.Birthsign),
									   IntField(TEXT("level"), World.Player.Level),
									   Field(TEXT("factions"), Array(Factions, Depth + 3)) }, Depth + 3);

		TArray<FString> Entries;
		for (const FJournalEntry& Entry : World.JournalEntries)
		{
			Entries.Add(Object({ StrField(TEXT("topic"), Entry.Topic), StrField(TEXT("info_id"), Entry.InfoId),
								StrField(TEXT("text"), Entry.Text), StrField(TEXT("actor"), Entry.Actor),
								IntField(TEXT("day"), Entry.Day), IntField(TEXT("month"), Entry.Month),
								IntField(TEXT("day_of_month"), Entry.DayOfMonth) }, Depth + 3));
		}

		TArray<FString> Quests;
		for (const FQuest& Quest : World.Quests)
		{
			Quests.Add(Object({ StrField(TEXT("key"), Quest.Key), StrField(TEXT("topic"), Quest.Topic),
							   IntField(TEXT("index"), Quest.Index), BoolField(TEXT("finished"), Quest.bFinished) },
							 Depth + 3));
		}

		TArray<FString> Topics;
		for (const FTopic& Topic : World.JournalTopics)
		{
			TArray<FString> TopicEntries;
			for (const FEntry& Entry : Topic.Entries)
			{
				TopicEntries.Add(EntryObject(Entry, Depth + 3));
			}
			Topics.Add(Object({ StrField(TEXT("key"), Topic.Key), StrField(TEXT("topic"), Topic.Topic),
							   Field(TEXT("entries"), Array(TopicEntries, Depth + 3)) }, Depth + 3));
		}

		TArray<FString> NpcInventories;
		for (const FNpcInventory& Npc : World.NpcInventories)
		{
			NpcInventories.Add(Object({ StrField(TEXT("id"), Npc.Id), Field(TEXT("slots"), SlotsArray(Npc.Slots, Depth + 3)) },
									  Depth + 3));
		}

		TArray<FString> Locals;
		for (const FLocals& Local : World.Locals)
		{
		 Locals.Add(Object({ StrField(TEXT("ref"), Local.Ref),
							 Field(TEXT("values"), DoublePairsArray(Local.Values, TEXT("name"), Depth + 3)) },
						 Depth + 3));
		}

		TArray<FString> ActorStats;
		for (const TPair<FString, FMwActorStats>& Actor : World.ActorStats)
		{
			ActorStats.Add(Object({ StrField(TEXT("id"), Actor.Key), Field(TEXT("stats"), StatsObject(Actor.Value, Depth + 3)) },
								  Depth + 3));
		}
		TArray<FString> Stats;
		if (World.bHasPlayerStats)
		{
			Stats.Add(Field(TEXT("player_stats"), StatsObject(World.PlayerStats, Depth)));
		}
		Stats.Add(Field(TEXT("level_progress"), ProgressObject(World.Progress, Depth)));
		Stats.Add(Field(TEXT("actor_stats"), Array(ActorStats, Depth)));
		// Format 3 (runtime step 42).
		Stats.Add(Field(TEXT("read_books"), StringArray(World.ReadBooks, Depth)));
		Stats.Add(Field(TEXT("move_counters"), Object({ Field(TEXT("running"), NumberText(World.SecondsRunning)),
													   Field(TEXT("swimming"), NumberText(World.SecondsSwimming)) },
													 Depth + 1)));

		TArray<FString> Fields({ Field(TEXT("taken"), Array(Taken, Depth)),
					   Field(TEXT("containers"), Array(Containers, Depth)),
					   Field(TEXT("inventory"), SlotsArray(World.Inventory, Depth)),
					   Field(TEXT("player"), Player),
					   Field(TEXT("known_topics"), StringArray(World.KnownTopics, Depth)),
					   Field(TEXT("dispositions"), IntPairsArray(World.Dispositions, TEXT("id"), Depth)),
					   Field(TEXT("dead"), IntPairsArray(World.Dead, TEXT("id"), Depth)),
					   Field(TEXT("reputation"), IntPairsArray(World.Reputation, TEXT("id"), Depth)),
					   Field(TEXT("faction_ranks"), IntPairsArray(World.FactionRanks, TEXT("id"), Depth)),
					   Field(TEXT("faction_reputation"), IntPairsArray(World.FactionReputation, TEXT("id"), Depth)),
					   BoolField(TEXT("player_factions_seeded"), World.bPlayerFactionsSeeded),
					   Field(TEXT("disabled"), StringArray(World.Disabled, Depth)),
					   Field(TEXT("journal"),
							 Object({ Field(TEXT("entries"), Array(Entries, Depth + 3)),
									  Field(TEXT("quests"), Array(Quests, Depth + 3)),
									  Field(TEXT("topics"), Array(Topics, Depth + 3)) }, Depth + 3)),
					   Field(TEXT("clock"), GameTimeObject(World.Clock, Depth)),
					   Field(TEXT("npc_inventories"), Array(NpcInventories, Depth)),
					   Field(TEXT("seeded_npcs"), StringArray(World.SeededNpcs, Depth)),
					   Field(TEXT("globals"), DoublePairsArray(World.Globals, TEXT("id"), Depth)),
					   Field(TEXT("locals"), Array(Locals, Depth)) });
		Fields.Append(Stats);
		// Format 4 (runtime step 43).
		TArray<FString> Merchants;
		for (const FWorldSection::FMerchantRow& Row : World.Merchants)
		{
			Merchants.Add(Object({ StrField(TEXT("id"), Row.Id), Field(TEXT("gold"), FString::FromInt(Row.Gold)),
								   Field(TEXT("last_restock"), NumberText(Row.LastRestockHours)) }, Depth + 3));
		}
		Fields.Add(Field(TEXT("merchants"), Array(Merchants, Depth)));
		// Format 4 (runtime step 45): the follow records of the actors that follow the player.
		TArray<FString> ActorFollows;
		for (const FMwActorFollow& Follow : World.ActorFollows)
		{
			ActorFollows.Add(Object({ StrField(TEXT("origin_cell"), Follow.OriginCell),
									 IntField(TEXT("refnum"), Follow.RefNum),
									 StrField(TEXT("base_id"), Follow.BaseId),
									 StrField(TEXT("current_cell"), Follow.CurrentCell),
									 Field(TEXT("current_pos"), VectorArray(Follow.CurrentPosMw, Depth + 3)),
									 StrField(TEXT("destination_cell"), Follow.DestinationCell),
									 Field(TEXT("destination_pos"), VectorArray(Follow.DestinationPosMw, Depth + 3)),
									 Field(TEXT("scale"), NumberText(Follow.RefScale)),
									 Field(TEXT("yaw"), NumberText(Follow.CurrentYawMw)),
									 BoolField(TEXT("following"), Follow.bFollowing),
									 BoolField(TEXT("indefinite"), Follow.bIndefinite) }, Depth + 3));
		}
		Fields.Add(Field(TEXT("actor_follows"), Array(ActorFollows, Depth)));
		// Format 4 (runtime step 45): the equipment rows of the player, always written.
		TArray<FString> EquipRows;
		for (const FPlayerEquipRow& Row : World.PlayerEquipment)
		{
			EquipRows.Add(Object({ StrField(TEXT("slot"), Row.Slot), StrField(TEXT("item_id"), Row.ItemId) },
								  Depth + 3));
		}
		Fields.Add(Field(TEXT("player_equipment"), Array(EquipRows, Depth)));
		return Object(Fields, Depth + 1);
	}

	FString EnvironmentObject(const FEnvironmentSection& Env, int32 Depth)
	{
		TArray<FString> Regions;
		for (const FIntPair& Pair : Env.RegionWeather)
		{
			Regions.Add(Object({ StrField(TEXT("region"), Pair.Key), IntField(TEXT("weather"), Pair.Value) }, Depth + 3));
		}
		return Object({ Field(TEXT("time"), GameTimeObject(Env.Time, Depth)),
					   NumField(TEXT("timescale"), Env.Timescale),
					   Field(TEXT("weather"), Object({ IntField(TEXT("current"), Env.WeatherCurrent),
													  IntField(TEXT("next"), Env.WeatherNext),
													  IntField(TEXT("queued"), Env.WeatherQueued),
													  NumField(TEXT("factor"), Env.WeatherFactor) }, Depth + 3)),
					   StrField(TEXT("region"), Env.Region),
					   Field(TEXT("region_weather"), Array(Regions, Depth)),
					   NumField(TEXT("hours_to_weather_change"), Env.HoursToWeatherChange),
					   Field(TEXT("wind"), Object({ NumField(TEXT("speed"), Env.WindSpeed),
												   NumField(TEXT("current"), Env.CurrentWindSpeed),
												   NumField(TEXT("next"), Env.NextWindSpeed) }, Depth + 3)),
					   Field(TEXT("random"), Object({ IntField(TEXT("seed"), Env.RandomSeed),
													IntField(TEXT("initial_seed"), Env.RandomInitialSeed) }, Depth + 3)) },
					 Depth);
	}

	FString PlayerObject(const FPlayerSection& Player, int32 Depth)
	{
		return Object({ StrField(TEXT("cell"), Player.CellKey), Field(TEXT("pos"), VectorArray(Player.Pos, Depth)),
					   Field(TEXT("rot"), VectorArray(Player.Rot, Depth)), StrField(TEXT("mode"), Player.Mode) },
					 Depth);
	}

	/* The scripts section of spec 6.1: the global scripts that run, and the references whose place a script
	   changed. The locals are written like the locals of a reference in the world section: sorted by name. */
	FString ScriptsObject(const FScriptSection& Scripts, int32 Depth)
	{
		TArray<FString> Globals;
		for (const FScriptGlobal& Script : Scripts.Globals)
		{
			Globals.Add(Object({ StrField(TEXT("name"), Script.Name), StrField(TEXT("target"), Script.Target),
									   Field(TEXT("locals"), DoublePairsArray(Script.Locals, TEXT("name"), Depth + 2)) },
									   Depth + 1));
		}
		TArray<FString> Refs;
		for (const FScriptRefState& Ref : Scripts.Refs)
		{
			Refs.Add(Object({ StrField(TEXT("cell"), Ref.Cell), IntField(TEXT("ref"), Ref.RefNum),
								   StrField(TEXT("id"), Ref.Id), Field(TEXT("pos"), VectorArray(Ref.Pos, Depth + 2)),
								   Field(TEXT("rot"), VectorArray(Ref.Rot, Depth + 2)) }, Depth + 1));
		}
		return Object({ Field(TEXT("globals"), Array(Globals, Depth + 1)),
						   Field(TEXT("refs"), Array(Refs, Depth + 1)) }, Depth);
	}

	// ------------------------------------------------------------------ the reader

	void NoteUnknown(const FJsonObject& In, const TArray<FString>& Known, const FString& Where,
					TArray<FString>& Warnings)
	{
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : In.Values)
		{
			if (!Known.Contains(Pair.Key))
			{
				Warnings.Add(FString::Printf(TEXT("%s: unknown key \"%s\", left for a later version"), *Where, *Pair.Key));
			}
		}
	}

	bool ReadString(const FJsonObject& In, const TCHAR* Key, FString& Out, const FString& Where, FString& Error,
				   TArray<FString>& Warnings)
	{
		const TSharedPtr<FJsonValue> Value = In.TryGetField(Key);
		if (!Value.IsValid())
		{
			Warnings.Add(FString::Printf(TEXT("%s: no \"%s\": the value of a new game"), *Where, Key));
			Out = FString();
			return true;
		}
		if (Value->Type != EJson::String)
		{
			Error = FString::Printf(TEXT("%s: \"%s\" is not a string"), *Where, Key);
			return false;
		}
		Out = Value->AsString();
		return true;
	}

	bool ReadNumber(const FJsonObject& In, const TCHAR* Key, double& Out, const FString& Where, FString& Error,
				   TArray<FString>& Warnings)
	{
		const TSharedPtr<FJsonValue> Value = In.TryGetField(Key);
		if (!Value.IsValid())
		{
			Warnings.Add(FString::Printf(TEXT("%s: no \"%s\": the value of a new game"), *Where, Key));
			Out = 0.0;
			return true;
		}
		if (Value->Type != EJson::Number)
		{
			Error = FString::Printf(TEXT("%s: \"%s\" is not a number"), *Where, Key);
			return false;
		}
		Out = Value->AsNumber();
		return true;
	}

	template <typename T>
	bool ReadInt(const FJsonObject& In, const TCHAR* Key, T& Out, const FString& Where, FString& Error,
				TArray<FString>& Warnings)
	{
		double Value = 0.0;
		if (!ReadNumber(In, Key, Value, Where, Error, Warnings))
		{
			return false;
		}
		Out = static_cast<int64>(Value);
		return true;
	}

	bool ReadBool(const FJsonObject& In, const TCHAR* Key, bool& Out, const FString& Where, FString& Error,
				 TArray<FString>& Warnings)
	{
		const TSharedPtr<FJsonValue> Value = In.TryGetField(Key);
		if (!Value.IsValid())
		{
			Warnings.Add(FString::Printf(TEXT("%s: no \"%s\": the value of a new game"), *Where, Key));
			Out = false;
			return true;
		}
		if (Value->Type != EJson::Boolean)
		{
			Error = FString::Printf(TEXT("%s: \"%s\" is not true or false"), *Where, Key);
			return false;
		}
		Out = Value->AsBool();
		return true;
	}

	bool ReadArray(const FJsonObject& In, const TCHAR* Key, TArray<TSharedPtr<FJsonValue>>& Out, const FString& Where,
				  FString& Error, TArray<FString>& Warnings)
	{
		const TSharedPtr<FJsonValue> Value = In.TryGetField(Key);
		Out.Reset();
		if (!Value.IsValid())
		{
			Warnings.Add(FString::Printf(TEXT("%s: no \"%s\": nothing in it"), *Where, Key));
			return true;
		}
		if (Value->Type != EJson::Array)
		{
			Error = FString::Printf(TEXT("%s: \"%s\" is not a list"), *Where, Key);
			return false;
		}
		Out = Value->AsArray();
		return true;
	}

	bool ReadObject(const FJsonObject& In, const TCHAR* Key, TSharedPtr<FJsonObject>& Out, const FString& Where,
				   FString& Error, TArray<FString>& Warnings)
	{
		const TSharedPtr<FJsonValue> Value = In.TryGetField(Key);
		Out = nullptr;
		if (!Value.IsValid())
		{
			Warnings.Add(FString::Printf(TEXT("%s: no \"%s\": the value of a new game"), *Where, Key));
			return true;
		}
		if (Value->Type != EJson::Object)
		{
			Error = FString::Printf(TEXT("%s: \"%s\" is not an object"), *Where, Key);
			return false;
		}
		Out = Value->AsObject();
		return true;
	}

	bool RowOf(const TArray<TSharedPtr<FJsonValue>>& Rows, int32 Index, const FJsonObject*& Out, const FString& Where,
			   FString& Error)
	{
		if (Rows[Index]->Type != EJson::Object)
		{
			Error = FString::Printf(TEXT("%s: row %d is not an object"), *Where, Index);
			return false;
		}
		Out = Rows[Index]->AsObject().Get();
		return true;
	}

	// Runtime step 41: a list of numbers of a known length (the pairs of the stats, the progress).
	bool ReadNumbers(const FJsonObject& In, const TCHAR* Key, int32 Count, TArray<double>& Out, const FString& Where,
					 FString& Error)
	{
		Out.Reset();
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!In.TryGetArrayField(Key, Values) || Values == nullptr || Values->Num() != Count)
		{
			Error = FString::Printf(TEXT("%s: \"%s\" is not a list of %d numbers"), *Where, Key, Count);
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Value : *Values)
		{
			if (!Value.IsValid() || Value->Type != EJson::Number)
			{
				Error = FString::Printf(TEXT("%s: \"%s\" holds a value that is not a number"), *Where, Key);
				return false;
			}
			Out.Add(Value->AsNumber());
		}
		return true;
	}

	bool ReadStats(const FJsonObject& In, FMwActorStats& Out, const FString& Where, FString& Error, TArray<FString>& Warnings)
	{
		NoteUnknown(In, { TEXT("level"), TEXT("attributes"), TEXT("skills"), TEXT("health"), TEXT("magicka"),
						 TEXT("fatigue"), TEXT("fortify_max_magicka"), TEXT("abilities"),
						 TEXT("combat_death_pending"), TEXT("granted_spells"), TEXT("removed_spells"),
						 TEXT("combat_last_hit_item"), TEXT("script_fight"), TEXT("script_combat"),
						 TEXT("levitation_seconds"), TEXT("levitation_magnitude"),
						 TEXT("restore_health_seconds"), TEXT("restore_health_magnitude") },
					Where, Warnings);
		Out = FMwActorStats();
		double Fortify = 0.0;
		if (!ReadInt(In, TEXT("level"), Out.Level, Where, Error, Warnings)
			|| !ReadNumber(In, TEXT("fortify_max_magicka"), Fortify, Where, Error, Warnings))
		{
			return false;
		}
		Out.FortifyMaxMagicka = static_cast<float>(Fortify);
		auto Pairs = [&](const TCHAR* Key, FMwStat* Values, int32 Count)
		{
			const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
			if (!In.TryGetArrayField(Key, Rows) || Rows == nullptr || Rows->Num() != Count)
			{
				Error = FString::Printf(TEXT("%s: \"%s\" is not a list of %d pairs"), *Where, Key, Count);
				return false;
			}
			for (int32 I = 0; I < Count; ++I)
			{
				const TArray<TSharedPtr<FJsonValue>>* Pair = nullptr;
				if (!(*Rows)[I]->TryGetArray(Pair) || Pair == nullptr || Pair->Num() != 2)
				{
					Error = FString::Printf(TEXT("%s: \"%s\" row %d is not a pair"), *Where, Key, I);
					return false;
				}
				Values[I].Base = static_cast<int32>((*Pair)[0]->AsNumber());
				Values[I].Modifier = static_cast<int32>((*Pair)[1]->AsNumber());
			}
			return true;
		};
		auto Dynamic = [&](const TCHAR* Key, FMwDynamicStat& Value)
		{
			TArray<double> Numbers;
			if (!ReadNumbers(In, Key, 2, Numbers, Where, Error))
			{
				return false;
			}
			Value.Base = static_cast<float>(Numbers[0]);
			Value.Current = static_cast<float>(Numbers[1]);
			return true;
		};
		if (!Pairs(TEXT("attributes"), Out.Attributes, 8) || !Pairs(TEXT("skills"), Out.Skills, 27)
			|| !Dynamic(TEXT("health"), Out.Health) || !Dynamic(TEXT("magicka"), Out.Magicka)
			|| !Dynamic(TEXT("fatigue"), Out.Fatigue))
		{
			return false;
		}
		TArray<TSharedPtr<FJsonValue>> Abilities;
		if (!ReadArray(In, TEXT("abilities"), Abilities, Where, Error, Warnings))
		{
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Ability : Abilities)
		{
			Out.Abilities.Add(Ability->AsString());
		}
		// The optional pending death notification: read only when present, so an older save gets no warning.
		if (In.TryGetField(TEXT("combat_death_pending")).IsValid())
		{
			if (!ReadBool(In, TEXT("combat_death_pending"), Out.bCombatDeathPending, Where, Error, Warnings))
			{
				return false;
			}
		}
		// The optional spellbook overrides: read only when present, so an older save gets no warning.
		auto ReadSpellIds = [&](const TCHAR* Key, TArray<FString>& Target)
		{
			if (!In.TryGetField(Key).IsValid())
			{
				return true;
			}
			TArray<TSharedPtr<FJsonValue>> Values;
			if (!ReadArray(In, Key, Values, Where, Error, Warnings))
			{
				return false;
			}
			for (const TSharedPtr<FJsonValue>& Value : Values)
			{
				if (Value->Type != EJson::String)
				{
					Error = FString::Printf(TEXT("%s: every %s is a string"), *Where, Key);
					return false;
				}
				Target.Add(Value->AsString());
			}
			return true;
		};
		if (!ReadSpellIds(TEXT("granted_spells"), Out.GrantedSpells)
			|| !ReadSpellIds(TEXT("removed_spells"), Out.RemovedSpells))
		{
			return false;
		}
		// The optional last-hit item: read only when present, so an older save gets no warning.
		if (In.TryGetField(TEXT("combat_last_hit_item")).IsValid())
		{
			const TSharedPtr<FJsonValue> Value = In.TryGetField(TEXT("combat_last_hit_item"));
			if (Value->Type != EJson::String)
			{
				Error = FString::Printf(TEXT("%s: \"combat_last_hit_item\" is not a string"), *Where);
				return false;
			}
			Out.CombatLastHitItem = Value->AsString();
		}
		// The optional script combat overrides: read only when present, so an older save gets no warning.
		auto ReadScriptInt = [&](const TCHAR* Key, int8& Target, int8 Min, int8 Max)
		{
			if (!In.TryGetField(Key).IsValid())
			{
				return true;
			}
			int64 Value = 0;
			if (!ReadInt(In, Key, Value, Where, Error, Warnings))
			{
				return false;
			}
			if (Value < Min || Value > Max)
			{
				Error = FString::Printf(TEXT("%s: \"%s\" is out of range"), *Where, Key);
				return false;
			}
			Target = static_cast<int8>(Value);
			return true;
		};
		if (!ReadScriptInt(TEXT("script_fight"), Out.ScriptFight, -1, 100)
			|| !ReadScriptInt(TEXT("script_combat"), Out.ScriptCombat, -1, 1))
		{
			return false;
		}
		// The optional levitation dose: read only when present, so an older save gets no warning. Each field
		// must be a finite number; a negative one clamps to zero, and an inconsistent pair (one positive,
		// one not) clamps the whole dose back to inactive.
		auto ReadLevitation = [&](const TCHAR* Key, float& Target)
		{
			const TSharedPtr<FJsonValue> Value = In.TryGetField(Key);
			if (!Value.IsValid())
			{
				return true;
			}
			if (Value->Type != EJson::Number || !FMath::IsFinite(Value->AsNumber())
				|| Value->AsNumber() > static_cast<double>(TNumericLimits<float>::Max()))
			{
				Error = FString::Printf(TEXT("%s: \"%s\" is not a finite number"), *Where, Key);
				return false;
			}
			Target = static_cast<float>(FMath::Max(0.0, Value->AsNumber()));
			return true;
		};
		if (!ReadLevitation(TEXT("levitation_seconds"), Out.LevitationSeconds)
			|| !ReadLevitation(TEXT("levitation_magnitude"), Out.LevitationMagnitude))
		{
			return false;
		}
		if (Out.LevitationSeconds <= 0.f || Out.LevitationMagnitude <= 0.f)
		{
			Out.LevitationSeconds = 0.f;
			Out.LevitationMagnitude = 0.f;
		}
		// The optional Restore Health dose: read only when present, so an older save gets no warning. Each
		// field must be a finite number; a negative one clamps to zero, and an inconsistent pair (one positive,
		// one not) clamps the whole dose back to inactive.
		auto ReadRestoreHealth = [&](const TCHAR* Key, float& Target)
		{
			const TSharedPtr<FJsonValue> Value = In.TryGetField(Key);
			if (!Value.IsValid())
			{
				return true;
			}
			if (Value->Type != EJson::Number || !FMath::IsFinite(Value->AsNumber())
				|| Value->AsNumber() > static_cast<double>(TNumericLimits<float>::Max()))
			{
				Error = FString::Printf(TEXT("%s: \"%s\" is not a finite number"), *Where, Key);
				return false;
			}
			Target = static_cast<float>(FMath::Max(0.0, Value->AsNumber()));
			return true;
		};
		if (!ReadRestoreHealth(TEXT("restore_health_seconds"), Out.RestoreHealthSeconds)
			|| !ReadRestoreHealth(TEXT("restore_health_magnitude"), Out.RestoreHealthMagnitude))
		{
			return false;
		}
		if (Out.RestoreHealthSeconds <= 0.f || Out.RestoreHealthMagnitude <= 0.f)
		{
			Out.RestoreHealthSeconds = 0.f;
			Out.RestoreHealthMagnitude = 0.f;
		}
		return true;
	}

	// Format 2: the stats of the player, the level progress and the changed actors. A format 1 file has none of
	// them and gets no warning for it: the stats are then built from the character.
	bool ParseStats(const FJsonObject& O, FWorldSection& World, FString& Error, TArray<FString>& Warnings)
	{
		if (O.HasField(TEXT("player_stats")))
		{
			TSharedPtr<FJsonObject> Player;
			if (!ReadObject(O, TEXT("player_stats"), Player, TEXT("world"), Error, Warnings) || !Player.IsValid()
				|| !ReadStats(*Player, World.PlayerStats, TEXT("world.player_stats"), Error, Warnings))
			{
				return false;
			}
			World.bHasPlayerStats = true;
		}
		if (O.HasField(TEXT("level_progress")))
		{
			TSharedPtr<FJsonObject> Progress;
			if (!ReadObject(O, TEXT("level_progress"), Progress, TEXT("world"), Error, Warnings) || !Progress.IsValid())
			{
				return false;
			}
			const FString Where = TEXT("world.level_progress");
			NoteUnknown(*Progress, { TEXT("progress"), TEXT("skill_increases"), TEXT("spec_increases"), TEXT("skill_progress") },
						Where, Warnings);
			TArray<double> Increases, Spec, SkillProgress;
			if (!ReadInt(*Progress, TEXT("progress"), World.Progress.Progress, Where, Error, Warnings)
				|| !ReadNumbers(*Progress, TEXT("skill_increases"), 8, Increases, Where, Error)
				|| !ReadNumbers(*Progress, TEXT("spec_increases"), 3, Spec, Where, Error)
				|| !ReadNumbers(*Progress, TEXT("skill_progress"), 27, SkillProgress, Where, Error))
			{
				return false;
			}
			for (int32 I = 0; I < 8; ++I) { World.Progress.SkillIncreases[I] = static_cast<int32>(Increases[I]); }
			for (int32 I = 0; I < 3; ++I) { World.Progress.SpecIncreases[I] = static_cast<int32>(Spec[I]); }
			for (int32 I = 0; I < 27; ++I) { World.Progress.SkillProgress[I] = static_cast<float>(SkillProgress[I]); }
		}
		if (O.HasField(TEXT("actor_stats")))
		{
			TArray<TSharedPtr<FJsonValue>> Rows;
			if (!ReadArray(O, TEXT("actor_stats"), Rows, TEXT("world"), Error, Warnings))
			{
				return false;
			}
			for (int32 I = 0; I < Rows.Num(); ++I)
			{
				const FJsonObject* Row = nullptr;
				TSharedPtr<FJsonObject> Stats;
				TPair<FString, FMwActorStats> Actor;
				if (!RowOf(Rows, I, Row, TEXT("world.actor_stats"), Error)
					|| !ReadString(*Row, TEXT("id"), Actor.Key, TEXT("world.actor_stats"), Error, Warnings)
					|| !ReadObject(*Row, TEXT("stats"), Stats, TEXT("world.actor_stats"), Error, Warnings) || !Stats.IsValid()
					|| !ReadStats(*Stats, Actor.Value, TEXT("world.actor_stats.stats"), Error, Warnings))
				{
					return false;
				}
				World.ActorStats.Add(Actor);
			}
		}
		// Format 3 (runtime step 42): both optional, an older file has neither.
		if (O.HasField(TEXT("read_books")))
		{
			TArray<TSharedPtr<FJsonValue>> Books;
			if (!ReadArray(O, TEXT("read_books"), Books, TEXT("world"), Error, Warnings))
			{
				return false;
			}
			for (const TSharedPtr<FJsonValue>& Value : Books)
			{
				if (Value->Type != EJson::String)
				{
					Error = TEXT("world.read_books: every book is a string");
					return false;
				}
				World.ReadBooks.Add(Value->AsString());
			}
		}
		if (O.HasField(TEXT("move_counters")))
		{
			TSharedPtr<FJsonObject> Counters;
			double Running = 0.0;
			double Swimming = 0.0;
			if (!ReadObject(O, TEXT("move_counters"), Counters, TEXT("world"), Error, Warnings) || !Counters.IsValid()
				|| !ReadNumber(*Counters, TEXT("running"), Running, TEXT("world.move_counters"), Error, Warnings)
				|| !ReadNumber(*Counters, TEXT("swimming"), Swimming, TEXT("world.move_counters"), Error, Warnings))
			{
				return false;
			}
			World.SecondsRunning = static_cast<float>(Running);
			World.SecondsSwimming = static_cast<float>(Swimming);
		}
		// Format 4 (runtime step 43): optional, an older file has no merchants.
		if (O.HasField(TEXT("merchants")))
		{
			TArray<TSharedPtr<FJsonValue>> Rows;
			if (!ReadArray(O, TEXT("merchants"), Rows, TEXT("world"), Error, Warnings))
			{
				return false;
			}
			for (const TSharedPtr<FJsonValue>& Value : Rows)
			{
				const TSharedPtr<FJsonObject>* Row = nullptr;
				FWorldSection::FMerchantRow Out;
				if (!Value->TryGetObject(Row) || Row == nullptr
					|| !ReadString(**Row, TEXT("id"), Out.Id, TEXT("world.merchants"), Error, Warnings)
					|| !ReadInt(**Row, TEXT("gold"), Out.Gold, TEXT("world.merchants"), Error, Warnings)
					|| !ReadNumber(**Row, TEXT("last_restock"), Out.LastRestockHours, TEXT("world.merchants"), Error, Warnings))
				{
					if (Error.IsEmpty())
					{
						Error = TEXT("world.merchants: every merchant is an object");
					}
					return false;
				}
				World.Merchants.Add(MoveTemp(Out));
			}
		}
		return true;
	}

	bool ParseWorld(const FJsonObject& Root, FWorldSection& World, FString& Error, TArray<FString>& Warnings)
	{
		TSharedPtr<FJsonObject> Section;
		if (!ReadObject(Root, TEXT("world"), Section, TEXT("file"), Error, Warnings) || !Section.IsValid())
		{
			return true;
		}
	 const FJsonObject& O = *Section;
		NoteUnknown(O, { TEXT("taken"), TEXT("containers"), TEXT("inventory"), TEXT("player"), TEXT("known_topics"),
						TEXT("dispositions"), TEXT("dead"), TEXT("reputation"), TEXT("faction_ranks"),
						TEXT("faction_reputation"), TEXT("player_factions_seeded"), TEXT("disabled"), TEXT("journal"),
						TEXT("clock"), TEXT("npc_inventories"), TEXT("seeded_npcs"), TEXT("globals"), TEXT("locals"),
						TEXT("player_stats"), TEXT("level_progress"), TEXT("actor_stats"), TEXT("read_books"),
						TEXT("move_counters"), TEXT("merchants"), TEXT("actor_follows"), TEXT("player_equipment") },
					TEXT("world"), Warnings);

		TArray<TSharedPtr<FJsonValue>> Rows;
		if (!ReadArray(O, TEXT("taken"), Rows, TEXT("world"), Error, Warnings))
		{
			return false;
		}
		for (int32 I = 0; I < Rows.Num(); ++I)
		{
			const FJsonObject* Row = nullptr;
			if (!RowOf(Rows, I, Row, TEXT("world.taken"), Error))
			{
				return false;
			}
			FTakenRef Ref;
			if (!ReadString(*Row, TEXT("cell"), Ref.Cell, TEXT("world.taken"), Error, Warnings)
				|| !ReadInt(*Row, TEXT("ref"), Ref.RefNum, TEXT("world.taken"), Error, Warnings)
				|| !ReadString(*Row, TEXT("id"), Ref.Id, TEXT("world.taken"), Error, Warnings)
				|| !ReadInt(*Row, TEXT("count"), Ref.Count, TEXT("world.taken"), Error, Warnings))
			{
				return false;
			}
			World.Taken.Add(Ref);
		}

		if (!ReadArray(O, TEXT("containers"), Rows, TEXT("world"), Error, Warnings))
		{
			return false;
		}
		for (int32 I = 0; I < Rows.Num(); ++I)
		{
			const FJsonObject* Row = nullptr;
			if (!RowOf(Rows, I, Row, TEXT("world.containers"), Error))
			{
				return false;
			}
			FContainer Container;
			if (!ReadString(*Row, TEXT("cell"), Container.Cell, TEXT("world.containers"), Error, Warnings)
				|| !ReadInt(*Row, TEXT("ref"), Container.RefNum, TEXT("world.containers"), Error, Warnings))
			{
				return false;
			}
			FString SeedText;
			if (!ReadString(*Row, TEXT("seed"), SeedText, TEXT("world.containers"), Error, Warnings))
			{
				return false;
			}
			Container.Seed = static_cast<uint64>(std::strtoull(TCHAR_TO_UTF8(*SeedText), nullptr, 10));
			FString StateText;
			if (!ReadString(*Row, TEXT("state"), StateText, TEXT("world.containers"), Error, Warnings))
			{
				return false;
			}
			Container.State = static_cast<uint64>(std::strtoull(TCHAR_TO_UTF8(*StateText), nullptr, 10));

			TArray<TSharedPtr<FJsonValue>> Items;
			if (!ReadArray(*Row, TEXT("items"), Items, TEXT("world.containers"), Error, Warnings))
			{
				return false;
			}
			for (int32 J = 0; J < Items.Num(); ++J)
			{
				const FJsonObject* Item = nullptr;
				if (!RowOf(Items, J, Item, TEXT("world.containers.items"), Error))
				{
					return false;
				}
				FSlot Slot;
				if (!ReadString(*Item, TEXT("id"), Slot.Id, TEXT("world.containers.items"), Error, Warnings)
					|| !ReadInt(*Item, TEXT("count"), Slot.Count, TEXT("world.containers.items"), Error, Warnings))
				{
					return false;
				}
				Container.Items.Add(Slot);
			}

			TArray<TSharedPtr<FJsonValue>> Rolls;
			if (!ReadArray(*Row, TEXT("rolls"), Rolls, TEXT("world.containers"), Error, Warnings))
			{
				return false;
			}
			for (int32 J = 0; J < Rolls.Num(); ++J)
			{
				const FJsonObject* RollRow = nullptr;
				if (!RowOf(Rolls, J, RollRow, TEXT("world.containers.rolls"), Error))
				{
					return false;
				}
				FRoll Roll;
				if (!ReadString(*RollRow, TEXT("id"), Roll.Id, TEXT("world.containers.rolls"), Error, Warnings)
					|| !ReadInt(*RollRow, TEXT("count"), Roll.Count, TEXT("world.containers.rolls"), Error, Warnings)
					|| !ReadString(*RollRow, TEXT("kind"), Roll.Kind, TEXT("world.containers.rolls"), Error, Warnings)
					|| !ReadString(*RollRow, TEXT("why"), Roll.Why, TEXT("world.containers.rolls"), Error, Warnings)
					|| !ReadInt(*RollRow, TEXT("depth"), Roll.Depth, TEXT("world.containers.rolls"), Error, Warnings)
					|| !ReadString(*RollRow, TEXT("list"), Roll.List, TEXT("world.containers.rolls"), Error, Warnings))
				{
					return false;
				}
				Container.Rolls.Add(Roll);
			}
			World.Containers.Add(Container);
		}

		if (!ReadArray(O, TEXT("inventory"), Rows, TEXT("world"), Error, Warnings))
		{
			return false;
		}
		for (int32 I = 0; I < Rows.Num(); ++I)
		{
			const FJsonObject* Row = nullptr;
			if (!RowOf(Rows, I, Row, TEXT("world.inventory"), Error))
			{
				return false;
			}
			FSlot Slot;
			if (!ReadString(*Row, TEXT("id"), Slot.Id, TEXT("world.inventory"), Error, Warnings)
				|| !ReadInt(*Row, TEXT("count"), Slot.Count, TEXT("world.inventory"), Error, Warnings))
			{
				return false;
			}
			World.Inventory.Add(Slot);
		}

		TSharedPtr<FJsonObject> Player;
		if (ReadObject(O, TEXT("player"), Player, TEXT("world"), Error, Warnings) && Player.IsValid())
		{
			NoteUnknown(*Player, { TEXT("name"), TEXT("race"), TEXT("female"), TEXT("class"), TEXT("birthsign"),
								  TEXT("level"), TEXT("factions") }, TEXT("world.player"), Warnings);
			// Format 2: the birthsign. A format 1 file has none and says nothing about it: its character gets the
			// birthsign of the default character.
			if (!Player->HasField(TEXT("birthsign")))
			{
				World.Player.Birthsign = FMwPlayer::Default().Birthsign;
			}
			else if (!ReadString(*Player, TEXT("birthsign"), World.Player.Birthsign, TEXT("world.player"), Error, Warnings))
			{
				return false;
			}
			if (!ReadString(*Player, TEXT("name"), World.Player.Name, TEXT("world.player"), Error, Warnings)
				|| !ReadString(*Player, TEXT("race"), World.Player.Race, TEXT("world.player"), Error, Warnings)
				|| !ReadBool(*Player, TEXT("female"), World.Player.bFemale, TEXT("world.player"), Error, Warnings)
				|| !ReadString(*Player, TEXT("class"), World.Player.Class, TEXT("world.player"), Error, Warnings)
				|| !ReadInt(*Player, TEXT("level"), World.Player.Level, TEXT("world.player"), Error, Warnings))
			{
				return false;
			}
			TArray<TSharedPtr<FJsonValue>> Factions;
			if (!ReadArray(*Player, TEXT("factions"), Factions, TEXT("world.player"), Error, Warnings))
			{
				return false;
			}
			for (int32 I = 0; I < Factions.Num(); ++I)
			{
				const FJsonObject* Row = nullptr;
				if (!RowOf(Factions, I, Row, TEXT("world.player.factions"), Error))
				{
					return false;
				}
				FPlayerFaction Faction;
				if (!ReadString(*Row, TEXT("id"), Faction.Id, TEXT("world.player.factions"), Error, Warnings)
					|| !ReadInt(*Row, TEXT("rank"), Faction.Rank, TEXT("world.player.factions"), Error, Warnings))
				{
					return false;
				}
				World.Player.Factions.Add(Faction);
			}
		}

		auto ReadPairs = [&](const TCHAR* Key, TArray<FIntPair>& Out) -> bool
		{
			TArray<TSharedPtr<FJsonValue>> Pairs;
			if (!ReadArray(O, Key, Pairs, TEXT("world"), Error, Warnings))
			{
				return false;
			}
			const FString Where = FString::Printf(TEXT("world.%s"), Key);
			for (int32 I = 0; I < Pairs.Num(); ++I)
			{
				const FJsonObject* Row = nullptr;
				if (!RowOf(Pairs, I, Row, Where, Error))
				{
					return false;
				}
				FIntPair Pair;
				if (!ReadString(*Row, TEXT("id"), Pair.Key, Where, Error, Warnings)
					|| !ReadInt(*Row, TEXT("value"), Pair.Value, Where, Error, Warnings))
				{
					return false;
				}
				Out.Add(Pair);
			}
			return true;
		};

		if (!ReadArray(O, TEXT("known_topics"), Rows, TEXT("world"), Error, Warnings))
		{
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Value : Rows)
		{
			if (Value->Type != EJson::String)
			{
				Error = TEXT("world.known_topics: every topic is a string");
				return false;
			}
			World.KnownTopics.Add(Value->AsString());
		}

		if (!ReadPairs(TEXT("dispositions"), World.Dispositions)
			|| !ReadPairs(TEXT("dead"), World.Dead)
			|| !ReadPairs(TEXT("reputation"), World.Reputation)
			|| !ReadPairs(TEXT("faction_ranks"), World.FactionRanks)
			|| !ReadPairs(TEXT("faction_reputation"), World.FactionReputation))
		{
			return false;
		}

		if (!ReadBool(O, TEXT("player_factions_seeded"), World.bPlayerFactionsSeeded, TEXT("world"), Error, Warnings))
		{
			return false;
		}

		if (!ReadArray(O, TEXT("disabled"), Rows, TEXT("world"), Error, Warnings))
		{
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Value : Rows)
		{
			if (Value->Type != EJson::String)
			{
				Error = TEXT("world.disabled: every reference is a string");
				return false;
			}
			World.Disabled.Add(Value->AsString());
		}

		TSharedPtr<FJsonObject> Journal;
		if (ReadObject(O, TEXT("journal"), Journal, TEXT("world"), Error, Warnings) && Journal.IsValid())
		{
			NoteUnknown(*Journal, { TEXT("entries"), TEXT("quests"), TEXT("topics") }, TEXT("world.journal"), Warnings);

			TArray<TSharedPtr<FJsonValue>> Entries;
			if (!ReadArray(*Journal, TEXT("entries"), Entries, TEXT("world.journal"), Error, Warnings))
			{
				return false;
			}
			for (int32 I = 0; I < Entries.Num(); ++I)
			{
				const FJsonObject* Row = nullptr;
				if (!RowOf(Entries, I, Row, TEXT("world.journal.entries"), Error))
				{
					return false;
				}
				FJournalEntry Entry;
				if (!ReadString(*Row, TEXT("topic"), Entry.Topic, TEXT("world.journal.entries"), Error, Warnings)
					|| !ReadString(*Row, TEXT("info_id"), Entry.InfoId, TEXT("world.journal.entries"), Error, Warnings)
					|| !ReadString(*Row, TEXT("text"), Entry.Text, TEXT("world.journal.entries"), Error, Warnings)
					|| !ReadString(*Row, TEXT("actor"), Entry.Actor, TEXT("world.journal.entries"), Error, Warnings)
					|| !ReadInt(*Row, TEXT("day"), Entry.Day, TEXT("world.journal.entries"), Error, Warnings)
					|| !ReadInt(*Row, TEXT("month"), Entry.Month, TEXT("world.journal.entries"), Error, Warnings)
					|| !ReadInt(*Row, TEXT("day_of_month"), Entry.DayOfMonth, TEXT("world.journal.entries"), Error, Warnings))
				{
					return false;
				}
				World.JournalEntries.Add(Entry);
			}

			TArray<TSharedPtr<FJsonValue>> Quests;
			if (!ReadArray(*Journal, TEXT("quests"), Quests, TEXT("world.journal"), Error, Warnings))
			{
				return false;
			}
			for (int32 I = 0; I < Quests.Num(); ++I)
			{
				const FJsonObject* Row = nullptr;
				if (!RowOf(Quests, I, Row, TEXT("world.journal.quests"), Error))
				{
					return false;
				}
				FQuest Quest;
				if (!ReadString(*Row, TEXT("key"), Quest.Key, TEXT("world.journal.quests"), Error, Warnings)
					|| !ReadString(*Row, TEXT("topic"), Quest.Topic, TEXT("world.journal.quests"), Error, Warnings)
					|| !ReadInt(*Row, TEXT("index"), Quest.Index, TEXT("world.journal.quests"), Error, Warnings)
					|| !ReadBool(*Row, TEXT("finished"), Quest.bFinished, TEXT("world.journal.quests"), Error, Warnings))
				{
					return false;
				}
				World.Quests.Add(Quest);
			}

			TArray<TSharedPtr<FJsonValue>> Topics;
			if (!ReadArray(*Journal, TEXT("topics"), Topics, TEXT("world.journal"), Error, Warnings))
			{
				return false;
			}
			for (int32 I = 0; I < Topics.Num(); ++I)
			{
				const FJsonObject* Row = nullptr;
				if (!RowOf(Topics, I, Row, TEXT("world.journal.topics"), Error))
				{
					return false;
				}
				FTopic Topic;
				if (!ReadString(*Row, TEXT("key"), Topic.Key, TEXT("world.journal.topics"), Error, Warnings)
					|| !ReadString(*Row, TEXT("topic"), Topic.Topic, TEXT("world.journal.topics"), Error, Warnings))
				{
					return false;
				}
				TArray<TSharedPtr<FJsonValue>> TopicEntries;
				if (!ReadArray(*Row, TEXT("entries"), TopicEntries, TEXT("world.journal.topics"), Error, Warnings))
				{
					return false;
				}
				for (int32 J = 0; J < TopicEntries.Num(); ++J)
				{
					const FJsonObject* EntryRow = nullptr;
					if (!RowOf(TopicEntries, J, EntryRow, TEXT("world.journal.topics.entries"), Error))
					{
						return false;
					}
					FEntry Entry;
					if (!ReadString(*EntryRow, TEXT("topic"), Entry.Topic, TEXT("world.journal.topics.entries"), Error, Warnings)
						|| !ReadString(*EntryRow, TEXT("info_id"), Entry.InfoId, TEXT("world.journal.topics.entries"), Error, Warnings)
						|| !ReadString(*EntryRow, TEXT("text"), Entry.Text, TEXT("world.journal.topics.entries"), Error, Warnings)
						|| !ReadString(*EntryRow, TEXT("actor"), Entry.Actor, TEXT("world.journal.topics.entries"), Error, Warnings))
					{
						return false;
					}
					Topic.Entries.Add(Entry);
				}
				World.JournalTopics.Add(Topic);
			}
		}

		TSharedPtr<FJsonObject> Clock;
		if (ReadObject(O, TEXT("clock"), Clock, TEXT("world"), Error, Warnings) && Clock.IsValid())
		{
			NoteUnknown(*Clock, { TEXT("hour"), TEXT("day"), TEXT("month"), TEXT("year"), TEXT("days_passed") },
						TEXT("world.clock"), Warnings);
			if (!ReadNumber(*Clock, TEXT("hour"), World.Clock.Hour, TEXT("world.clock"), Error, Warnings)
				|| !ReadInt(*Clock, TEXT("day"), World.Clock.Day, TEXT("world.clock"), Error, Warnings)
				|| !ReadInt(*Clock, TEXT("month"), World.Clock.Month, TEXT("world.clock"), Error, Warnings)
				|| !ReadInt(*Clock, TEXT("year"), World.Clock.Year, TEXT("world.clock"), Error, Warnings)
				|| !ReadInt(*Clock, TEXT("days_passed"), World.Clock.DaysPassed, TEXT("world.clock"), Error, Warnings))
			{
				return false;
			}
		}

		if (!ReadArray(O, TEXT("npc_inventories"), Rows, TEXT("world"), Error, Warnings))
		{
			return false;
		}
		for (int32 I = 0; I < Rows.Num(); ++I)
		{
			const FJsonObject* Row = nullptr;
			if (!RowOf(Rows, I, Row, TEXT("world.npc_inventories"), Error))
			{
				return false;
			}
			FNpcInventory Npc;
			if (!ReadString(*Row, TEXT("id"), Npc.Id, TEXT("world.npc_inventories"), Error, Warnings))
			{
				return false;
			}
			TArray<TSharedPtr<FJsonValue>> Slots;
			if (!ReadArray(*Row, TEXT("slots"), Slots, TEXT("world.npc_inventories"), Error, Warnings))
			{
				return false;
			}
			for (int32 J = 0; J < Slots.Num(); ++J)
			{
				const FJsonObject* SlotRow = nullptr;
				if (!RowOf(Slots, J, SlotRow, TEXT("world.npc_inventories.slots"), Error))
				{
					return false;
				}
				FSlot Slot;
				if (!ReadString(*SlotRow, TEXT("id"), Slot.Id, TEXT("world.npc_inventories.slots"), Error, Warnings)
					|| !ReadInt(*SlotRow, TEXT("count"), Slot.Count, TEXT("world.npc_inventories.slots"), Error, Warnings))
				{
					return false;
				}
				Npc.Slots.Add(Slot);
			}
			World.NpcInventories.Add(Npc);
		}

		if (!ReadArray(O, TEXT("seeded_npcs"), Rows, TEXT("world"), Error, Warnings))
		{
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Value : Rows)
		{
			if (Value->Type != EJson::String)
			{
				Error = TEXT("world.seeded_npcs: every id is a string");
				return false;
			}
			World.SeededNpcs.Add(Value->AsString());
		}

		if (!ReadArray(O, TEXT("globals"), Rows, TEXT("world"), Error, Warnings))
		{
			return false;
		}
		for (int32 I = 0; I < Rows.Num(); ++I)
		{
			const FJsonObject* Row = nullptr;
			if (!RowOf(Rows, I, Row, TEXT("world.globals"), Error))
			{
				return false;
			}
			FDoublePair Pair;
			if (!ReadString(*Row, TEXT("id"), Pair.Key, TEXT("world.globals"), Error, Warnings)
				|| !ReadNumber(*Row, TEXT("value"), Pair.Value, TEXT("world.globals"), Error, Warnings))
			{
				return false;
			}
			World.Globals.Add(Pair);
		}

		if (!ReadArray(O, TEXT("locals"), Rows, TEXT("world"), Error, Warnings))
		{
			return false;
		}
		for (int32 I = 0; I < Rows.Num(); ++I)
		{
			const FJsonObject* Row = nullptr;
			if (!RowOf(Rows, I, Row, TEXT("world.locals"), Error))
			{
				return false;
			}
			FLocals Local;
			if (!ReadString(*Row, TEXT("ref"), Local.Ref, TEXT("world.locals"), Error, Warnings))
			{
				return false;
			}
			TArray<TSharedPtr<FJsonValue>> Values;
			if (!ReadArray(*Row, TEXT("values"), Values, TEXT("world.locals"), Error, Warnings))
			{
				return false;
			}
			for (int32 J = 0; J < Values.Num(); ++J)
			{
				const FJsonObject* ValueRow = nullptr;
				if (!RowOf(Values, J, ValueRow, TEXT("world.locals.values"), Error))
				{
					return false;
				}
				FDoublePair Pair;
				if (!ReadString(*ValueRow, TEXT("name"), Pair.Key, TEXT("world.locals.values"), Error, Warnings)
					|| !ReadNumber(*ValueRow, TEXT("value"), Pair.Value, TEXT("world.locals.values"), Error, Warnings))
				{
					return false;
				}
				Local.Values.Add(Pair);
			}
			World.Locals.Add(Local);
		}

		// Format 4 (runtime step 45): the follow records. Optional: a file without the key has no follower
		// and gets no warning for it.
		if (O.HasField(TEXT("actor_follows")))
		{
			Rows.Reset();
			if (!ReadArray(O, TEXT("actor_follows"), Rows, TEXT("world"), Error, Warnings))
			{
				return false;
			}
			const FString Where = TEXT("world.actor_follows");
			for (int32 I = 0; I < Rows.Num(); ++I)
			{
				const FJsonObject* Row = nullptr;
				if (!RowOf(Rows, I, Row, Where, Error))
				{
					return false;
				}
				FMwActorFollow Follow;
				int64 RefNum = 0;
				double Scale = 0.0;
				if (!ReadString(*Row, TEXT("origin_cell"), Follow.OriginCell, Where, Error, Warnings)
					|| !ReadInt(*Row, TEXT("refnum"), RefNum, Where, Error, Warnings)
					|| !ReadString(*Row, TEXT("base_id"), Follow.BaseId, Where, Error, Warnings)
					|| !ReadString(*Row, TEXT("current_cell"), Follow.CurrentCell, Where, Error, Warnings)
					|| !ReadString(*Row, TEXT("destination_cell"), Follow.DestinationCell, Where, Error, Warnings)
					|| !ReadNumber(*Row, TEXT("scale"), Scale, Where, Error, Warnings)
					|| !ReadNumber(*Row, TEXT("yaw"), Follow.CurrentYawMw, Where, Error, Warnings)
					|| !ReadBool(*Row, TEXT("following"), Follow.bFollowing, Where, Error, Warnings))
				{
					return false;
				}
				// The optional indefinite-follow flag: read only when present, so an older save without the
				// key keeps the default false.
				if (Row->TryGetField(TEXT("indefinite")).IsValid())
				{
					if (!ReadBool(*Row, TEXT("indefinite"), Follow.bIndefinite, Where, Error, Warnings))
					{
						return false;
					}
				}
				auto ReadVector = [&](const TCHAR* Key, FVector& Out) -> bool
				{
					TArray<TSharedPtr<FJsonValue>> Values;
					if (!ReadArray(*Row, Key, Values, Where, Error, Warnings))
					{
						return false;
					}
					if (Values.Num() != 3)
					{
						Error = FString::Printf(TEXT("%s: \"%s\" needs three numbers"), *Where, Key);
						return false;
					}
					for (int32 J = 0; J < 3; ++J)
					{
						if (Values[J]->Type != EJson::Number)
						{
							Error = FString::Printf(TEXT("%s: \"%s\" holds numbers"), *Where, Key);
							return false;
						}
						Out[J] = Values[J]->AsNumber();
					}
					return true;
				};
				if (!ReadVector(TEXT("current_pos"), Follow.CurrentPosMw)
					|| !ReadVector(TEXT("destination_pos"), Follow.DestinationPosMw))
				{
					return false;
				}
				// The identity of a record is the origin cell and the reference number: both are needed, the
				// reference number is never zero, and the cells and the id are never empty. An inactive follower
				// may carry an empty destination (e.g. after a legitimate AiWander); an active one needs a
				// destination unless it follows the player indefinitely, and an indefinite record is exactly the
				// one without a destination: its destination cell stays empty and its destination position
				// stays zero.
				if (Follow.OriginCell.IsEmpty() || Follow.BaseId.IsEmpty() || Follow.CurrentCell.IsEmpty()
					|| (Follow.bFollowing && Follow.DestinationCell.IsEmpty() && !Follow.bIndefinite)
					|| (Follow.bIndefinite && (!Follow.DestinationCell.IsEmpty()
						|| !Follow.DestinationPosMw.IsNearlyZero())))
				{
					Error = FString::Printf(TEXT("%s row %d: the cells and the base id are never empty, an active follower needs a destination unless it is indefinite, and an indefinite record has no destination cell or destination position"), *Where, I);
					return false;
				}
				if (RefNum < 1 || RefNum > static_cast<int64>(MAX_uint32))
				{
					Error = FString::Printf(TEXT("%s row %d: the reference number is out of range"), *Where, I);
					return false;
				}
				Follow.RefNum = static_cast<uint32>(RefNum);
				// The numbers are finite and the scale is positive: a record without them cannot move.
				if (!FMath::IsFinite(Follow.CurrentPosMw.X) || !FMath::IsFinite(Follow.CurrentPosMw.Y)
					|| !FMath::IsFinite(Follow.CurrentPosMw.Z) || !FMath::IsFinite(Follow.DestinationPosMw.X)
					|| !FMath::IsFinite(Follow.DestinationPosMw.Y) || !FMath::IsFinite(Follow.DestinationPosMw.Z)
					|| !FMath::IsFinite(Follow.CurrentYawMw))
				{
					Error = FString::Printf(TEXT("%s row %d: the positions and the yaw are finite numbers"), *Where, I);
					return false;
				}
				if (!FMath::IsFinite(Scale) || Scale <= 0.0)
				{
					Error = FString::Printf(TEXT("%s row %d: the scale is a positive number"), *Where, I);
					return false;
				}
				Follow.RefScale = static_cast<float>(Scale);
				// The identity is unique: two records of one reference in one cell are one record.
				for (const FMwActorFollow& Other : World.ActorFollows)
				{
					if (Other.OriginCell.Equals(Follow.OriginCell, ESearchCase::IgnoreCase)
						&& Other.RefNum == Follow.RefNum)
					{
						Error = FString::Printf(
							TEXT("%s row %d: the reference %u of the cell \"%s\" has two follow records"), *Where, I,
							Follow.RefNum, *Follow.OriginCell);
						return false;
					}
				}
				World.ActorFollows.Add(MoveTemp(Follow));
			}
		}

		// Format 4 (runtime step 45): the equipment rows of the player. Optional: a file without the key has
		// no equipment and gets no warning for it.
		if (O.HasField(TEXT("player_equipment")))
		{
			Rows.Reset();
			if (!ReadArray(O, TEXT("player_equipment"), Rows, TEXT("world"), Error, Warnings))
			{
				return false;
			}
			const FString Where = TEXT("world.player_equipment");
			for (int32 I = 0; I < Rows.Num(); ++I)
			{
				const FJsonObject* Row = nullptr;
				if (!RowOf(Rows, I, Row, Where, Error))
				{
					return false;
				}
				FPlayerEquipRow Equip;
				if (!ReadString(*Row, TEXT("slot"), Equip.Slot, Where, Error, Warnings)
					|| !ReadString(*Row, TEXT("item_id"), Equip.ItemId, Where, Error, Warnings))
				{
					return false;
				}
				// The slot and the id are never empty, and the slot is a canonical name of
				// MwEquipment::SlotOrder or CarriedRight (case-insensitive), so the apply cannot fail on it.
				if (Equip.Slot.IsEmpty() || Equip.ItemId.IsEmpty())
				{
					Error = FString::Printf(TEXT("%s row %d: the slot and the item id are never empty"), *Where, I);
					return false;
				}
				bool bCanonical = Equip.Slot.Equals(MwEquipment::SlotCarriedRight, ESearchCase::IgnoreCase);
				for (const FString& Name : MwEquipment::SlotOrder())
				{
					bCanonical = bCanonical || Equip.Slot.Equals(Name, ESearchCase::IgnoreCase);
				}
				if (!bCanonical)
				{
					Error = FString::Printf(TEXT("%s row %d: \"%s\" is not an equipment slot"), *Where, I, *Equip.Slot);
					return false;
				}
				// The id is owned by the inventory of the file: an item the player does not carry cannot be
				// equipped when the save is applied.
				bool bOwned = false;
				for (const FSlot& Slot : World.Inventory)
				{
					bOwned = bOwned || Slot.Id.Equals(Equip.ItemId, ESearchCase::IgnoreCase);
				}
				if (!bOwned)
				{
					Error = FString::Printf(
						TEXT("%s row %d: the inventory has no item \"%s\""), *Where, I, *Equip.ItemId);
					return false;
				}
				// The slot is used once: two rows of one slot are one row.
				for (const FPlayerEquipRow& Other : World.PlayerEquipment)
				{
					if (Other.Slot.Equals(Equip.Slot, ESearchCase::IgnoreCase))
					{
						Error = FString::Printf(
							TEXT("%s row %d: the slot \"%s\" has two equipment rows"), *Where, I, *Equip.Slot);
						return false;
					}
				}
				World.PlayerEquipment.Add(MoveTemp(Equip));
			}
		}

		return ParseStats(O, World, Error, Warnings);
	}

	bool ParseEnvironment(const FJsonObject& Root, FEnvironmentSection& Env, FString& Error, TArray<FString>& Warnings)
	{
		TSharedPtr<FJsonObject> Section;
		if (!ReadObject(Root, TEXT("environment"), Section, TEXT("file"), Error, Warnings) || !Section.IsValid())
		{
			return true;
		}
		const FJsonObject& O = *Section;
		NoteUnknown(O, { TEXT("time"), TEXT("timescale"), TEXT("weather"), TEXT("region"), TEXT("region_weather"),
						TEXT("hours_to_weather_change"), TEXT("wind"), TEXT("random") }, TEXT("environment"), Warnings);

		TSharedPtr<FJsonObject> Time;
		if (ReadObject(O, TEXT("time"), Time, TEXT("environment"), Error, Warnings) && Time.IsValid())
		{
			NoteUnknown(*Time, { TEXT("hour"), TEXT("day"), TEXT("month"), TEXT("year"), TEXT("days_passed") },
						TEXT("environment.time"), Warnings);
			if (!ReadNumber(*Time, TEXT("hour"), Env.Time.Hour, TEXT("environment.time"), Error, Warnings)
				|| !ReadInt(*Time, TEXT("day"), Env.Time.Day, TEXT("environment.time"), Error, Warnings)
				|| !ReadInt(*Time, TEXT("month"), Env.Time.Month, TEXT("environment.time"), Error, Warnings)
				|| !ReadInt(*Time, TEXT("year"), Env.Time.Year, TEXT("environment.time"), Error, Warnings)
				|| !ReadInt(*Time, TEXT("days_passed"), Env.Time.DaysPassed, TEXT("environment.time"), Error, Warnings))
			{
				return false;
			}
		}

		if (!ReadNumber(O, TEXT("timescale"), Env.Timescale, TEXT("environment"), Error, Warnings))
		{
			return false;
		}

		TSharedPtr<FJsonObject> Weather;
		if (ReadObject(O, TEXT("weather"), Weather, TEXT("environment"), Error, Warnings) && Weather.IsValid())
		{
			NoteUnknown(*Weather, { TEXT("current"), TEXT("next"), TEXT("queued"), TEXT("factor") },
						TEXT("environment.weather"), Warnings);
			if (!ReadInt(*Weather, TEXT("current"), Env.WeatherCurrent, TEXT("environment.weather"), Error, Warnings)
				|| !ReadInt(*Weather, TEXT("next"), Env.WeatherNext, TEXT("environment.weather"), Error, Warnings)
				|| !ReadInt(*Weather, TEXT("queued"), Env.WeatherQueued, TEXT("environment.weather"), Error, Warnings)
				|| !ReadNumber(*Weather, TEXT("factor"), Env.WeatherFactor, TEXT("environment.weather"), Error, Warnings))
			{
				return false;
			}
		}

		if (!ReadString(O, TEXT("region"), Env.Region, TEXT("environment"), Error, Warnings))
		{
			return false;
		}

		TArray<TSharedPtr<FJsonValue>> Regions;
		if (!ReadArray(O, TEXT("region_weather"), Regions, TEXT("environment"), Error, Warnings))
		{
			return false;
		}
		for (int32 I = 0; I < Regions.Num(); ++I)
		{
			const FJsonObject* Row = nullptr;
			if (!RowOf(Regions, I, Row, TEXT("environment.region_weather"), Error))
			{
				return false;
			}
			FIntPair Pair;
			if (!ReadString(*Row, TEXT("region"), Pair.Key, TEXT("environment.region_weather"), Error, Warnings)
				|| !ReadInt(*Row, TEXT("weather"), Pair.Value, TEXT("environment.region_weather"), Error, Warnings))
			{
				return false;
			}
			Env.RegionWeather.Add(Pair);
		}

		if (!ReadNumber(O, TEXT("hours_to_weather_change"), Env.HoursToWeatherChange, TEXT("environment"), Error, Warnings))
		{
			return false;
		}

		TSharedPtr<FJsonObject> Wind;
		if (ReadObject(O, TEXT("wind"), Wind, TEXT("environment"), Error, Warnings) && Wind.IsValid())
		{
			NoteUnknown(*Wind, { TEXT("speed"), TEXT("current"), TEXT("next") }, TEXT("environment.wind"), Warnings);
			if (!ReadNumber(*Wind, TEXT("speed"), Env.WindSpeed, TEXT("environment.wind"), Error, Warnings)
				|| !ReadNumber(*Wind, TEXT("current"), Env.CurrentWindSpeed, TEXT("environment.wind"), Error, Warnings)
				|| !ReadNumber(*Wind, TEXT("next"), Env.NextWindSpeed, TEXT("environment.wind"), Error, Warnings))
			{
				return false;
			}
		}

		TSharedPtr<FJsonObject> Random;
		if (ReadObject(O, TEXT("random"), Random, TEXT("environment"), Error, Warnings) && Random.IsValid())
		{
			NoteUnknown(*Random, { TEXT("seed"), TEXT("initial_seed") }, TEXT("environment.random"), Warnings);
			if (!ReadInt(*Random, TEXT("seed"), Env.RandomSeed, TEXT("environment.random"), Error, Warnings)
				|| !ReadInt(*Random, TEXT("initial_seed"), Env.RandomInitialSeed, TEXT("environment.random"), Error, Warnings))
			{
				return false;
			}
		}

		return true;
	}

	bool ParsePlayer(const FJsonObject& Root, FPlayerSection& Player, FString& Error, TArray<FString>& Warnings)
	{
		TSharedPtr<FJsonObject> Section;
		if (!ReadObject(Root, TEXT("player"), Section, TEXT("file"), Error, Warnings) || !Section.IsValid())
		{
			return true;
		}
		const FJsonObject& O = *Section;
		NoteUnknown(O, { TEXT("cell"), TEXT("pos"), TEXT("rot"), TEXT("mode") }, TEXT("player"), Warnings);

		if (!ReadString(O, TEXT("cell"), Player.CellKey, TEXT("player"), Error, Warnings)
			|| !ReadString(O, TEXT("mode"), Player.Mode, TEXT("player"), Error, Warnings))
		{
			return false;
		}

		auto ReadVector = [&](const TCHAR* Key, FVector& Out) -> bool
		{
			TArray<TSharedPtr<FJsonValue>> Values;
			if (!ReadArray(O, Key, Values, TEXT("player"), Error, Warnings))
			{
				return false;
			}
			if (Values.Num() != 3)
			{
				Error = FString::Printf(TEXT("player: \"%s\" needs three numbers"), Key);
				return false;
			}
			for (int32 I = 0; I < 3; ++I)
			{
				if (Values[I]->Type != EJson::Number)
				{
					Error = FString::Printf(TEXT("player: \"%s\" holds numbers"), Key);
					return false;
				}
				Out[I] = Values[I]->AsNumber();
			}
			return true;
		};

		return ReadVector(TEXT("pos"), Player.Pos) && ReadVector(TEXT("rot"), Player.Rot);
	}

	bool ParseScripts(const FJsonObject& Root, FScriptSection& Scripts, FString& Error, TArray<FString>& Warnings)
	{
		TSharedPtr<FJsonObject> Section;
		if (!ReadObject(Root, TEXT("scripts"), Section, TEXT("file"), Error, Warnings) || !Section.IsValid())
		{
			return true;
		}
		const FJsonObject& O = *Section;
		NoteUnknown(O, { TEXT("globals"), TEXT("refs") }, TEXT("scripts"), Warnings);

		TArray<TSharedPtr<FJsonValue>> Globals;
		if (!ReadArray(O, TEXT("globals"), Globals, TEXT("scripts"), Error, Warnings))
		{
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Value : Globals)
		{
			if (Value->Type != EJson::Object)
			{
				Error = TEXT("scripts.globals: every script is an object");
				return false;
			}
			const FJsonObject& S = *Value->AsObject();
			NoteUnknown(S, { TEXT("name"), TEXT("target"), TEXT("locals") }, TEXT("scripts.globals"), Warnings);
			FScriptGlobal Script;
			if (!ReadString(S, TEXT("name"), Script.Name, TEXT("scripts.globals"), Error, Warnings)
				|| !ReadString(S, TEXT("target"), Script.Target, TEXT("scripts.globals"), Error, Warnings))
			{
				return false;
			}
			if (Script.Name.IsEmpty())
			{
				Error = TEXT("scripts.globals: a script needs a name");
				return false;
			}
			TArray<TSharedPtr<FJsonValue>> Locals;
			if (!ReadArray(S, TEXT("locals"), Locals, TEXT("scripts.globals"), Error, Warnings))
			{
				return false;
			}
			for (const TSharedPtr<FJsonValue>& Local : Locals)
			{
				if (Local->Type != EJson::Object)
				{
					Error = TEXT("scripts.globals: every local is an object");
					return false;
				}
				const FJsonObject& L = *Local->AsObject();
				NoteUnknown(L, { TEXT("name"), TEXT("value") }, TEXT("scripts.globals.locals"), Warnings);
				FDoublePair Pair;
				if (!ReadString(L, TEXT("name"), Pair.Key, TEXT("scripts.globals.locals"), Error, Warnings)
					|| !ReadNumber(L, TEXT("value"), Pair.Value, TEXT("scripts.globals.locals"), Error, Warnings))
				{
					return false;
				}
				if (Pair.Key.IsEmpty())
				{
					Error = TEXT("scripts.globals.locals: a local needs a name");
					return false;
				}
				Script.Locals.Add(Pair);
			}
			Scripts.Globals.Add(MoveTemp(Script));
		}

		TArray<TSharedPtr<FJsonValue>> Refs;
		if (!ReadArray(O, TEXT("refs"), Refs, TEXT("scripts"), Error, Warnings))
		{
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Value : Refs)
		{
			if (Value->Type != EJson::Object)
			{
				Error = TEXT("scripts.refs: every reference is an object");
				return false;
			}
			const FJsonObject& R = *Value->AsObject();
			NoteUnknown(R, { TEXT("cell"), TEXT("ref"), TEXT("id"), TEXT("pos"), TEXT("rot") }, TEXT("scripts.refs"), Warnings);
			FScriptRefState Ref;
			int64 RefNum = 0;
			if (!ReadString(R, TEXT("cell"), Ref.Cell, TEXT("scripts.refs"), Error, Warnings)
				|| !ReadString(R, TEXT("id"), Ref.Id, TEXT("scripts.refs"), Error, Warnings)
				|| !ReadInt(R, TEXT("ref"), RefNum, TEXT("scripts.refs"), Error, Warnings))
			{
				return false;
			}
			Ref.RefNum = static_cast<uint32>(RefNum);
			TArray<TSharedPtr<FJsonValue>> Place;
			if (!ReadArray(R, TEXT("pos"), Place, TEXT("scripts.refs"), Error, Warnings))
			{
				return false;
			}
			if (Place.Num() != 3)
			{
				Error = TEXT("scripts.refs: the position of a reference needs three numbers");
				return false;
			}
			for (int32 I = 0; I < 3; ++I)
			{
				if (Place[I]->Type != EJson::Number)
				{
					Error = TEXT("scripts.refs: the position of a reference holds numbers");
					return false;
				}
				Ref.Pos[I] = Place[I]->AsNumber();
			}
			TArray<TSharedPtr<FJsonValue>> Angle;
			if (!ReadArray(R, TEXT("rot"), Angle, TEXT("scripts.refs"), Error, Warnings))
			{
				return false;
			}
			if (Angle.Num() != 3)
			{
				Error = TEXT("scripts.refs: the angle of a reference needs three numbers");
				return false;
			}
			for (int32 I = 0; I < 3; ++I)
			{
				if (Angle[I]->Type != EJson::Number)
				{
					Error = TEXT("scripts.refs: the angle of a reference holds numbers");
					return false;
				}
				Ref.Rot[I] = Angle[I]->AsNumber();
			}
			Scripts.Refs.Add(Ref);
		}
		return true;
	}

}

// ------------------------------------------------------------------ the text

FString ToJson(const FSnapshot& Snapshot)
{
	TArray<FString> Content;
	for (const FString& File : Snapshot.Header.ContentFiles)
	{
		Content.Add(Quote(File));
	}

	TArray<FString> Root;
	Root.Add(IntField(TEXT("format"), Snapshot.Header.Format));
	Root.Add(StrField(TEXT("slot"), Snapshot.Header.Slot));
	Root.Add(StrField(TEXT("saved_at"), Snapshot.Header.SavedAt));
	Root.Add(StrField(TEXT("cell"), Snapshot.Header.CellKey));
	Root.Add(StrField(TEXT("cell_name"), Snapshot.Header.CellName));
	Root.Add(Field(TEXT("game_time"), GameTimeObject(Snapshot.Header.GameTime, 0)));
	Root.Add(StrField(TEXT("player_name"), Snapshot.Header.PlayerName));
	Root.Add(Field(TEXT("content"), Array(Content, 0)));
	Root.Add(StrField(TEXT("graphics"), Snapshot.Header.Graphics));
	Root.Add(Field(TEXT("world"), WorldObject(Snapshot.World, 0)));
	Root.Add(Field(TEXT("environment"), EnvironmentObject(Snapshot.Environment, 0)));
	Root.Add(Field(TEXT("player"), PlayerObject(Snapshot.Player, 0)));
	Root.Add(Field(TEXT("scripts"), ScriptsObject(Snapshot.Scripts, 0)));

	return Object(Root, 0) + TEXT("\n");
}

bool FromJson(const FString& Text, FSnapshot& Out, FString& Error, TArray<FString>& Warnings)
{
	Error.Reset();
	Warnings.Reset();
	Out = FSnapshot();

	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		Error = TEXT("the save is not a JSON object");
		return false;
	}

	NoteUnknown(*Root, { TEXT("format"), TEXT("slot"), TEXT("saved_at"), TEXT("cell"), TEXT("cell_name"),
						TEXT("game_time"), TEXT("player_name"), TEXT("content"), TEXT("graphics"), TEXT("world"),
						TEXT("environment"), TEXT("player"), TEXT("scripts") }, TEXT("file"), Warnings);

	int64 Format = FormatVersion;
	if (!ReadInt(*Root, TEXT("format"), Format, TEXT("file"), Error, Warnings))
	{
		return false;
	}
	if (Format > FormatVersion)
	{
		Error = FString::Printf(TEXT("format %lld is newer than %d: this build cannot read it"), Format, FormatVersion);
		return false;
	}
	if (Format <= 0)
	{
		Error = TEXT("format must be a positive number");
		return false;
	}

	Out.Header.Format = static_cast<int32>(Format);
	if (!ReadString(*Root, TEXT("slot"), Out.Header.Slot, TEXT("file"), Error, Warnings)
		|| !ReadString(*Root, TEXT("saved_at"), Out.Header.SavedAt, TEXT("file"), Error, Warnings)
		|| !ReadString(*Root, TEXT("cell"), Out.Header.CellKey, TEXT("file"), Error, Warnings)
		|| !ReadString(*Root, TEXT("cell_name"), Out.Header.CellName, TEXT("file"), Error, Warnings)
		|| !ReadString(*Root, TEXT("player_name"), Out.Header.PlayerName, TEXT("file"), Error, Warnings)
		|| !ReadString(*Root, TEXT("graphics"), Out.Header.Graphics, TEXT("file"), Error, Warnings))
	{
		return false;
	}

	TSharedPtr<FJsonObject> GameTime;
	if (ReadObject(*Root, TEXT("game_time"), GameTime, TEXT("file"), Error, Warnings) && GameTime.IsValid())
	{
		NoteUnknown(*GameTime, { TEXT("hour"), TEXT("day"), TEXT("month"), TEXT("year"), TEXT("days_passed") },
					TEXT("game_time"), Warnings);
		if (!ReadNumber(*GameTime, TEXT("hour"), Out.Header.GameTime.Hour, TEXT("game_time"), Error, Warnings)
			|| !ReadInt(*GameTime, TEXT("day"), Out.Header.GameTime.Day, TEXT("game_time"), Error, Warnings)
			|| !ReadInt(*GameTime, TEXT("month"), Out.Header.GameTime.Month, TEXT("game_time"), Error, Warnings)
			|| !ReadInt(*GameTime, TEXT("year"), Out.Header.GameTime.Year, TEXT("game_time"), Error, Warnings)
			|| !ReadInt(*GameTime, TEXT("days_passed"), Out.Header.GameTime.DaysPassed, TEXT("game_time"), Error, Warnings))
		{
			return false;
		}
	}

	TArray<TSharedPtr<FJsonValue>> Content;
	if (!ReadArray(*Root, TEXT("content"), Content, TEXT("file"), Error, Warnings))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : Content)
	{
		if (Value->Type != EJson::String)
		{
			Error = TEXT("content: every file is a string");
			return false;
		}
		Out.Header.ContentFiles.Add(Value->AsString());
	}

	if (!ParseWorld(*Root, Out.World, Error, Warnings) || !ParseEnvironment(*Root, Out.Environment, Error, Warnings)
		|| !ParsePlayer(*Root, Out.Player, Error, Warnings) || !ParseScripts(*Root, Out.Scripts, Error, Warnings))
	{
		return false;
	}
	return true;
}

bool WriteFile(const FString& Path, const FSnapshot& Snapshot, FString& Error)
{
	const FString Text = ToJson(Snapshot);
	const FString Temp = Path + TEXT(".tmp");
	if (!FFileHelper::SaveStringToFile(Text, *Temp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		Error = FString::Printf(TEXT("cannot write %s"), *Temp);
		return false;
	}
	// IFileManager::Move takes the destination first: the file is written to <path>.tmp and then renamed
	// over the slot, so a crash in the middle leaves the old file intact (spec 3, anti-goal).
	if (!IFileManager::Get().Move(*Path, *Temp, /*Replace=*/true, /*EvenIfReadOnly=*/true))
	{
		Error = FString::Printf(TEXT("cannot move %s to %s"), *Temp, *Path);
		return false;
	}
	return true;
}

bool ReadFile(const FString& Path, FSnapshot& Out, FString& Error, TArray<FString>& Warnings)
{
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *Path))
	{
		Error = FString::Printf(TEXT("cannot read %s"), *Path);
		return false;
	}
	return FromJson(Text, Out, Error, Warnings);
}

// ------------------------------------------------------------------ the snapshot of a running game

FSnapshot Capture(const UMwWorldState& State, const FMwEnvironment& Environment, const FMwContent* Content,
				  const FMwScriptWorld* FrameWorld, const FPlayerSection& Player, const FString& Slot)
{
	FSnapshot Snapshot;
	Snapshot.Header.Format = FormatVersion;
	Snapshot.Header.Slot = Slot;
	Snapshot.Header.SavedAt = FDateTime::Now().ToString(TEXT("%Y-%m-%d %H:%M:%S"));
	Snapshot.Header.CellKey = Player.CellKey;
	Snapshot.Header.CellName = Player.CellKey;
	Snapshot.Header.GameTime = Environment.Time;
	Snapshot.Header.PlayerName = State.Player().Name;
	if (Content != nullptr)
	{
		// File names only (spec 9 point 6): the folders differ between installs and worktrees.
		for (const FString& File : Content->Files)
		{
			Snapshot.Header.ContentFiles.Add(FPaths::GetCleanFilename(File));
		}
	}

	// The world.
	for (const UMwWorldState::FTaken& Ref : State.TakenRefs())
	{
		FTakenRef Out;
		Out.Cell = Ref.Cell;
		Out.RefNum = Ref.RefNum;
		Out.Id = Ref.Id;
		Out.Count = Ref.Count;
		Snapshot.World.Taken.Add(Out);
	}

	{
		TArray<FString> Keys;
		for (const TPair<FString, MwItems::FContents>& Pair : State.OpenedContainers())
		{
			Keys.Add(Pair.Key);
		}
		Algo::Sort(Keys, [](const FString& A, const FString& B) { return A.Compare(B) < 0; });
		for (const FString& Key : Keys)
		{
			const MwItems::FContents& Contents = State.OpenedContainers()[Key];
			FContainer Container;
			// The key of the map is "<cell>|<refnum>" (UMwWorldState::Key).
			int32 Bar = -1;
			for (int32 I = 0; I < Key.Len(); ++I)
			{
				if (Key[I] == TEXT('|'))
				{
					Bar = I;
					break;
				}
			}
			if (Bar >= 0)
			{
				Container.Cell = Key.Left(Bar);
				Container.RefNum = static_cast<uint32>(static_cast<uint64>(FCString::Atoi64(*Key.Mid(Bar + 1))));
			}
			else
			{
				Container.Cell = Key;
			}
			for (const MwLeveled::FInventoryEntry& Entry : Contents.Items)
			{
				FSlot Item;
				Item.Id = Entry.Id;
				Item.Count = Entry.Count;
				Container.Items.Add(Item);
			}
			for (const MwLeveled::FInventoryRoll& Roll : Contents.Rolls)
			{
				FRoll Out;
				Out.Id = Roll.Id;
				Out.Count = Roll.Count;
				Out.Kind = KindText(Roll.Kind);
				Out.Why = Roll.Why;
				Out.Depth = Roll.Depth;
				Out.List = Roll.List;
				Container.Rolls.Add(Out);
			}
			Container.Seed = Contents.Seed;
			Container.State = Contents.State;
			Snapshot.World.Containers.Add(Container);
		}
	}

	for (const UMwWorldState::FSlot& SlotValue : State.Slots())
	{
		FSlot Item;
		Item.Id = SlotValue.Id;
		Item.Count = SlotValue.Count;
		Snapshot.World.Inventory.Add(Item);
	}

	Snapshot.World.Player.Name = State.Player().Name;
	Snapshot.World.Player.Race = State.Player().Race;
	Snapshot.World.Player.Class = State.Player().Class;
	Snapshot.World.Player.Birthsign = State.Player().Birthsign;
	// Runtime step 41: the stats as the running game has them; not built yet, they are built again on load.
	Snapshot.World.bHasPlayerStats = State.HasPlayerStats();
	if (Snapshot.World.bHasPlayerStats)
	{
		Snapshot.World.PlayerStats = State.CachedStats();
	}
	Snapshot.World.Progress = State.LevelProgress();
	// Runtime step 42: the books read and the move counters.
	Snapshot.World.ReadBooks = State.PlayerReadBooks().Array();
	Snapshot.World.ReadBooks.Sort();
	Snapshot.World.SecondsRunning = State.PlayerMoveCounters().SecondsRunning;
	Snapshot.World.SecondsSwimming = State.PlayerMoveCounters().SecondsSwimming;
	for (const TPair<FString, UMwWorldState::FMerchant>& Merchant : State.MerchantTable())
	{
		FWorldSection::FMerchantRow Row;
		Row.Id = Merchant.Key;
		Row.Gold = Merchant.Value.Gold;
		Row.LastRestockHours = Merchant.Value.LastRestockHours;
		Snapshot.World.Merchants.Add(MoveTemp(Row));
	}
	Snapshot.World.Merchants.Sort([](const FWorldSection::FMerchantRow& A, const FWorldSection::FMerchantRow& B) { return A.Id < B.Id; });
	// Runtime step 45: the follow records of the actors that follow the player across cells.
	Snapshot.World.ActorFollows = State.ActorFollowRecords();
	// Runtime step 45: the equipment rows of the player, in the order the state keeps them.
	for (const UMwWorldState::FPlayerEquipSlot& Equip : State.PlayerEquipSlots())
	{
		FPlayerEquipRow Row;
		Row.Slot = Equip.Slot;
		Row.ItemId = Equip.ItemId;
		Snapshot.World.PlayerEquipment.Add(MoveTemp(Row));
	}
	TArray<FString> ChangedIds;
	State.ChangedActorStats().GetKeys(ChangedIds);
	ChangedIds.Sort();
	for (const FString& Id : ChangedIds)
	{
		Snapshot.World.ActorStats.Add(TPair<FString, FMwActorStats>(Id, State.ChangedActorStats()[Id]));
	}
	Snapshot.World.Player.bFemale = State.Player().bFemale;
	Snapshot.World.Player.Level = State.Player().Level;
	for (const FMwPlayerFaction& Faction : State.Player().Factions)
	{
		FPlayerFaction Out;
		Out.Id = Faction.Id;
		Out.Rank = Faction.Rank;
		Snapshot.World.Player.Factions.Add(Out);
	}

	{
		TArray<FString> Topics;
		for (const FString& Topic : State.KnownTopics())
		{
			Topics.Add(Topic);
		}
		Algo::Sort(Topics, [](const FString& A, const FString& B) { return A.Compare(B) < 0; });
		Snapshot.World.KnownTopics = Topics;
	}

	Snapshot.World.Dispositions = SortedPairs(State.Dispositions());
	Snapshot.World.Dead = SortedPairs(State.DeadReferences());
	Snapshot.World.Reputation = SortedPairs(State.ReputationTable());
	Snapshot.World.FactionRanks = SortedPairs(State.PlayerFactionRanks());
	Snapshot.World.FactionReputation = SortedPairs(State.FactionReputationTable());
	Snapshot.World.bPlayerFactionsSeeded = State.PlayerFactionsSeeded();

	{
		TArray<FString> Disabled;
		for (const FString& Ref : State.DisabledRefs())
		{
			Disabled.Add(Ref);
		}
		Algo::Sort(Disabled, [](const FString& A, const FString& B) { return A.Compare(B) < 0; });
		Snapshot.World.Disabled = Disabled;
	}

	for (const MwJournal::FJournalEntry& Entry : State.JournalEntries())
	{
		FJournalEntry Out;
		Out.Topic = Entry.Topic;
		Out.InfoId = Entry.InfoId;
		Out.Text = Entry.Text;
		Out.Actor = Entry.ActorName;
		Out.Day = Entry.Day;
		Out.Month = Entry.Month;
		Out.DayOfMonth = Entry.DayOfMonth;
		Snapshot.World.JournalEntries.Add(Out);
	}

	for (const TSharedPtr<MwJournal::FQuest>& Quest : State.JournalModel().Quests())
	{
		FQuest Out;
		Out.Key = Quest->Key;
		Out.Topic = Quest->Topic;
		Out.Index = Quest->Index;
		Out.bFinished = Quest->bFinished;
		Snapshot.World.Quests.Add(Out);
	}

	for (const TSharedPtr<MwJournal::FTopic>& Topic : State.JournalModel().Topics())
	{
		FTopic Out;
		Out.Key = Topic->Key;
		Out.Topic = Topic->Topic;
		for (const MwJournal::FEntry& Entry : Topic->Entries)
		{
			FEntry In;
			In.Topic = Entry.Topic;
			In.InfoId = Entry.InfoId;
			In.Text = Entry.Text;
			In.Actor = Entry.ActorName;
			Out.Entries.Add(In);
		}
		Snapshot.World.JournalTopics.Add(Out);
	}

	Snapshot.World.Clock = State.GameClock();

	{
		TArray<FString> Keys;
		for (const TPair<FString, TArray<UMwWorldState::FSlot>>& Pair : State.NpcInventoryTable())
		{
			Keys.Add(Pair.Key);
		}
		Algo::Sort(Keys, [](const FString& A, const FString& B) { return A.Compare(B) < 0; });
		for (const FString& Key : Keys)
		{
			FNpcInventory Npc;
			Npc.Id = Key;
			for (const UMwWorldState::FSlot& SlotValue : State.NpcInventoryTable()[Key])
			{
				FSlot Item;
				Item.Id = SlotValue.Id;
				Item.Count = SlotValue.Count;
				Npc.Slots.Add(Item);
			}
			Snapshot.World.NpcInventories.Add(Npc);
		}
	}

	if (FrameWorld != nullptr)
	{
		TArray<FString> Seeded;
		for (const FString& Id : FrameWorld->SeededNpcIds())
		{
			Seeded.Add(Id);
		}
		Algo::Sort(Seeded, [](const FString& A, const FString& B) { return A.Compare(B) < 0; });
		Snapshot.World.SeededNpcs = Seeded;

		// The global scripts that run, with the values their locals hold (spec 6.1 scripts).
		TArray<FMwGlobalScriptSave> Running;
		FrameWorld->RunningGlobalScriptsSnapshot(Running);
		for (const FMwGlobalScriptSave& Script : Running)
		{
			FScriptGlobal Out;
			Out.Name = Script.Name;
			Out.Target = Script.Target;
			for (const TPair<FString, double>& Local : Script.Locals)
			{
				FDoublePair Pair;
				Pair.Key = Local.Key;
				Pair.Value = Local.Value;
				Out.Locals.Add(Pair);
			}
			Snapshot.Scripts.Globals.Add(Out);
		}
		// The rotations a script assigned to the references that are not actors (spec 6.1 scripts).
		FrameWorld->CaptureRefRotations(Snapshot.Scripts.Refs);
	}

	Snapshot.World.Globals = SortedDoublePairs(State.GlobalValues());

	{
		TArray<FString> Keys;
		for (const TPair<FString, TSharedPtr<TMap<FString, double>>>& Pair : State.ScriptLocalsTable())
		{
			Keys.Add(Pair.Key);
		}
		Algo::Sort(Keys, [](const FString& A, const FString& B) { return A.Compare(B) < 0; });
		for (const FString& Key : Keys)
		{
			const TSharedPtr<TMap<FString, double>>& Map = State.ScriptLocalsTable()[Key];
			if (!Map.IsValid())
			{
				continue;
			}
			FLocals Local;
			Local.Ref = Key;
			Local.Values = SortedDoublePairs(*Map);
			Snapshot.World.Locals.Add(Local);
		}
	}

	// The environment.
	Snapshot.Environment.Time = Environment.Time;
	Snapshot.Environment.Timescale = Environment.Timescale;
	Snapshot.Environment.WeatherCurrent = Environment.Weather.Current;
	Snapshot.Environment.WeatherNext = Environment.Weather.Next;
	Snapshot.Environment.WeatherQueued = Environment.Weather.Queued;
	Snapshot.Environment.WeatherFactor = Environment.Weather.Factor;
	Snapshot.Environment.Region = Environment.Region;
	Snapshot.Environment.RegionWeather = SortedPairs(Environment.RegionWeather);
	Snapshot.Environment.HoursToWeatherChange = Environment.HoursToWeatherChange;
	Snapshot.Environment.WindSpeed = Environment.WindSpeed;
	Snapshot.Environment.CurrentWindSpeed = Environment.CurrentWindSpeed;
	Snapshot.Environment.NextWindSpeed = Environment.NextWindSpeed;
	Snapshot.Environment.RandomSeed = Environment.Random.GetCurrentSeed();
	Snapshot.Environment.RandomInitialSeed = Environment.Random.GetInitialSeed();

	Snapshot.Player = Player;
	return Snapshot;
}

bool Apply(const FSnapshot& Snapshot, UMwWorldState& State, FMwEnvironment& Environment,
		   const MwDialogue::FStore* Store, FMwScriptWorld* FrameWorld, FString& Error)
{
	Error.Reset();

	for (const FTakenRef& Ref : Snapshot.World.Taken)
	{
		State.AddTakenRef(Ref.Cell, Ref.RefNum, Ref.Id, Ref.Count);
	}

	for (const FContainer& Container : Snapshot.World.Containers)
	{
		MwItems::FContents Contents;
		for (const FSlot& Slot : Container.Items)
		{
			MwLeveled::FInventoryEntry Entry;
			Entry.Id = Slot.Id;
			Entry.Count = Slot.Count;
			Contents.Items.Add(Entry);
		}
		for (const FRoll& Roll : Container.Rolls)
		{
			MwLeveled::FInventoryRoll Out;
			Out.Id = Roll.Id;
			Out.Count = Roll.Count;
			if (Roll.Kind == TEXT("creature"))
			{
				Out.Kind = MwLeveled::EKind::Creature;
			}
			else if (Roll.Kind == TEXT("npc"))
			{
				Out.Kind = MwLeveled::EKind::Npc;
			}
			else if (Roll.Kind == TEXT("item"))
			{
				Out.Kind = MwLeveled::EKind::Item;
			}
			else if (Roll.Kind == TEXT("fail"))
			{
				Out.Kind = MwLeveled::EKind::Fail;
			}
			else
			{
				Out.Kind = MwLeveled::EKind::None;
			}
			Out.Why = Roll.Why;
			Out.Depth = Roll.Depth;
			Out.List = Roll.List;
			Contents.Rolls.Add(Out);
		}
		Contents.Seed = Container.Seed;
		Contents.State = Container.State;
		State.SetContainer(Container.Cell, Container.RefNum, Contents);
	}

	TArray<UMwWorldState::FSlot> Slots;
	for (const FSlot& Slot : Snapshot.World.Inventory)
	{
		UMwWorldState::FSlot Out;
		Out.Id = Slot.Id;
		Out.Count = Slot.Count;
		Slots.Add(Out);
	}
	State.SetInventorySlots(Slots);

	/* Runtime step 45: the equipment rows of the player, after the inventory is in place: RestorePlayerEquipSlot
	   needs the stacks the item ids name. The parser has already checked the slots and the ids, so a row that
	   is refused here is a corrupted state, not a corrupted file. */
	for (const FPlayerEquipRow& Row : Snapshot.World.PlayerEquipment)
	{
		if (!State.RestorePlayerEquipSlot(Row.Slot, Row.ItemId))
		{
			Error = FString::Printf(
				TEXT("world.player_equipment: the row of the slot \"%s\" and the item \"%s\" is refused"),
				*Row.Slot, *Row.ItemId);
			return false;
		}
	}

	FMwPlayer Character;
	Character.Name = Snapshot.World.Player.Name;
	Character.Race = Snapshot.World.Player.Race;
	Character.Class = Snapshot.World.Player.Class;
	Character.Birthsign = Snapshot.World.Player.Birthsign;
	Character.bFemale = Snapshot.World.Player.bFemale;
	Character.Level = Snapshot.World.Player.Level;
	for (const FPlayerFaction& Faction : Snapshot.World.Player.Factions)
	{
		FMwPlayerFaction Out;
		Out.Id = Faction.Id;
		Out.Rank = Faction.Rank;
		Character.Factions.Add(Out);
	}
	State.SetPlayer(Character);
	// Runtime step 41: SetPlayer dropped the stats; the slot puts back what it has.
	if (Snapshot.World.bHasPlayerStats)
	{
		State.SetPlayerStats(Snapshot.World.PlayerStats);
	}
	else
	{
		UE_LOG(LogMw, Display, TEXT("save: the slot has no player stats (format 1): they are built from the character"));
	}
	State.PlayerProgress() = Snapshot.World.Progress;
	State.PlayerReadBooks() = TSet<FString>(Snapshot.World.ReadBooks);
	State.PlayerMoveCounters().SecondsRunning = Snapshot.World.SecondsRunning;
	State.PlayerMoveCounters().SecondsSwimming = Snapshot.World.SecondsSwimming;
	for (const FWorldSection::FMerchantRow& Row : Snapshot.World.Merchants)
	{
		UMwWorldState::FMerchant Merchant;
		Merchant.Gold = Row.Gold;
		Merchant.LastRestockHours = Row.LastRestockHours;
		State.SetMerchant(Row.Id, Merchant);
	}
	for (const TPair<FString, FMwActorStats>& Actor : Snapshot.World.ActorStats)
	{
		State.SetActorStats(Actor.Key, Actor.Value);
	}
	// Runtime step 45: the follow records of the actors that follow the player across cells.
	for (const FMwActorFollow& Follow : Snapshot.World.ActorFollows)
	{
		if (!State.SetActorFollow(Follow))
		{
			Error = FString::Printf(TEXT("world.actor_follows: the record of the reference %u of the cell \"%s\" is refused"),
				Follow.RefNum, *Follow.OriginCell);
			return false;
		}
	}

	for (const FString& Topic : Snapshot.World.KnownTopics)
	{
		State.LearnTopic(Topic);
	}
	for (const FIntPair& Pair : Snapshot.World.Dispositions)
	{
		State.SetNpcDisposition(Pair.Key, Pair.Value);
	}
	for (const FIntPair& Pair : Snapshot.World.Dead)
	{
		State.SetNpcDead(Pair.Key, Pair.Value);
	}
	for (const FIntPair& Pair : Snapshot.World.Reputation)
	{
		State.SetReputation(Pair.Key, Pair.Value);
	}
	for (const FIntPair& Pair : Snapshot.World.FactionRanks)
	{
		State.SetPlayerFactionRank(Pair.Key, Pair.Value);
	}
	for (const FIntPair& Pair : Snapshot.World.FactionReputation)
	{
		State.SetPlayerFactionRep(Pair.Key, Pair.Value);
	}
	State.SetPlayerFactionsSeeded(Snapshot.World.bPlayerFactionsSeeded);

	for (const FString& Ref : Snapshot.World.Disabled)
	{
		State.SetDisabled(Ref, true);
	}

	/* The journal: the quest entries first, then the index and the finished flag of every quest, then the answers
	   of the topics. The text of an entry comes from the INFO of its index, so the store of the load order is
	   needed (spec 9 point 2). */
	MwJournal::FJournal& Journal = State.MutableJournalModel();
	Journal.Clear();
	for (const FJournalEntry& Entry : Snapshot.World.JournalEntries)
	{
		if (Store == nullptr)
		{
			Error = TEXT("world.journal: the dialogue store of the load order is needed for a journal entry");
			return false;
		}
		const MwDialogue::FDialogue* Topic = Store->Topic(Entry.Topic);
		if (Topic == nullptr)
		{
			Error = FString::Printf(TEXT("world.journal: the topic \"%s\" is not in the load order"), *Entry.Topic);
			return false;
		}
		int32 Index = 0;
		bool bFound = false;
		for (const MwDialogue::FInfo& Info : Topic->Infos)
		{
			if (Info.Id == Entry.InfoId)
			{
				Index = Info.JournalIndex;
				bFound = true;
				break;
			}
		}
		if (!bFound)
		{
			Error = FString::Printf(TEXT("world.journal: no INFO \"%s\" of the topic \"%s\""), *Entry.InfoId, *Entry.Topic);
			return false;
		}
		MwJournal::FDay Day;
		Day.Day = Entry.Day;
		Day.Month = Entry.Month;
		Day.DayOfMonth = Entry.DayOfMonth;
		Journal.AddEntry(*Store, Entry.Topic, Index, Entry.Actor, Day, nullptr);
	}
	for (const FQuest& Quest : Snapshot.World.Quests)
	{
		TSharedPtr<MwJournal::FQuest> Kept = Journal.GetQuest(Store, Quest.Key);
		Kept->SetIndex(Quest.Index);
		Kept->bFinished = Quest.bFinished;
	}
	for (const FTopic& Topic : Snapshot.World.JournalTopics)
		{
		if (Store == nullptr)
		{
			Error = TEXT("world.journal: the dialogue store is needed for a topic entry");
			return false;
		}
		for (const FEntry& Entry : Topic.Entries)
		{
			Journal.AddTopic(*Store, Topic.Key, Entry.InfoId, Entry.Actor, nullptr);
		}
	}

	for (const FNpcInventory& Npc : Snapshot.World.NpcInventories)
	{
		TArray<UMwWorldState::FSlot> NpcSlots;
		for (const FSlot& Slot : Npc.Slots)
		{
			UMwWorldState::FSlot Out;
			Out.Id = Slot.Id;
			Out.Count = Slot.Count;
			NpcSlots.Add(Out);
		}
		State.SetNpcSlots(Npc.Id, NpcSlots);
	}

	if (FrameWorld != nullptr)
	{
		for (const FString& Id : Snapshot.World.SeededNpcs)
		{
			FrameWorld->MarkNpcSeeded(Id);
		}
	}

	for (const FDoublePair& Pair : Snapshot.World.Globals)
	{
		State.SetGlobal(Pair.Key, Pair.Value);
	}
	// Apply the clock after GLOB so a stale saved global cannot overwrite it.
	State.SetGameClock(Snapshot.World.Clock);
	for (const FLocals& Local : Snapshot.World.Locals)
	{
		TSharedPtr<TMap<FString, double>> Map = State.MutableScriptLocals(Local.Ref);
		if (!Map.IsValid())
		{
			Error = FString::Printf(TEXT("world.locals: no map for the reference \"%s\""), *Local.Ref);
			return false;
		}
		for (const FDoublePair& Pair : Local.Values)
		{
			Map->Add(Pair.Key, Pair.Value);
		}
	}

	/* The scripts section: a script the startup already started keeps its description and takes the values of the
	   file into its locals; a script the file names and the world does not run yet is started once. No script is
	   started twice (spec 6.2 point 3: ResetToWorldStart ran AddStartup before this). */
	if (FrameWorld != nullptr)
	{
		/* Spec 6.2 point 1: the file is checked before anything is changed. A script the load order does not have
		   is refused before a single script of it is started, so a refused load leaves the world as it was. */
		for (const FScriptGlobal& Script : Snapshot.Scripts.Globals)
		{
			if (!FrameWorld->HasGlobalScript(Script.Name))
			{
				Error = FString::Printf(TEXT("scripts: the load order has no script record \"%s\""), *Script.Name);
				return false;
			}
		}
		for (const FScriptGlobal& Script : Snapshot.Scripts.Globals)
		{
			TArray<TPair<FString, double>> Locals;
			for (const FDoublePair& Pair : Script.Locals)
			{
				Locals.Add(TPair<FString, double>(Pair.Key, Pair.Value));
			}
			if (!FrameWorld->RestoreGlobalScript(Script.Name, Script.Target, Locals, Error))
			{
				return false;
			}
		}
		// The rotations a script assigned; an empty array clears the rotations the world holds.
		FrameWorld->RestoreRefRotations(Snapshot.Scripts.Refs);
	}

	Environment.Time = Snapshot.Environment.Time;
	Environment.Timescale = Snapshot.Environment.Timescale;
	Environment.Weather.Current = Snapshot.Environment.WeatherCurrent;
	Environment.Weather.Next = Snapshot.Environment.WeatherNext;
	Environment.Weather.Queued = Snapshot.Environment.WeatherQueued;
	Environment.Weather.Factor = Snapshot.Environment.WeatherFactor;
	Environment.Region = Snapshot.Environment.Region;
	Environment.RegionWeather.Empty();
	for (const FIntPair& Pair : Snapshot.Environment.RegionWeather)
		{
		Environment.RegionWeather.Add(Pair.Key, Pair.Value);
	}
	Environment.HoursToWeatherChange = Snapshot.Environment.HoursToWeatherChange;
	Environment.WindSpeed = Snapshot.Environment.WindSpeed;
	Environment.CurrentWindSpeed = Snapshot.Environment.CurrentWindSpeed;
	Environment.NextWindSpeed = Snapshot.Environment.NextWindSpeed;
	Environment.Random.Initialize(Snapshot.Environment.RandomSeed);

	return true;
}

FCounts Counts(const FSnapshot& Snapshot)
{
	FCounts C;
	C.Taken = Snapshot.World.Taken.Num();
	C.Containers = Snapshot.World.Containers.Num();
	C.Inventory = Snapshot.World.Inventory.Num();
	C.JournalEntries = Snapshot.World.JournalEntries.Num();
	C.Quests = Snapshot.World.Quests.Num();
	C.Topics = Snapshot.World.JournalTopics.Num();
	C.Globals = Snapshot.World.Globals.Num();
	C.Locals = Snapshot.World.Locals.Num();
	C.WorldTotal = C.Taken + C.Containers + C.Inventory + Snapshot.World.KnownTopics.Num() + C.JournalEntries
		+ C.Quests + C.Topics + Snapshot.World.Disabled.Num() + Snapshot.World.NpcInventories.Num()
		+ Snapshot.World.SeededNpcs.Num() + C.Globals + C.Locals;
	C.Environment = Snapshot.Environment.RegionWeather.Num() + 6;
	C.Player = 1;
	C.GlobalScripts = Snapshot.Scripts.Globals.Num();
	for (const FScriptGlobal& Script : Snapshot.Scripts.Globals)
	{
		C.ScriptLocals += Script.Locals.Num();
	}
	C.ScriptRefs = Snapshot.Scripts.Refs.Num();
	return C;
}

/* The keys of the world section, in the order the writer puts them. The test of the forgotten field reads them
   back from the text: a key of this list that is not in the JSON is a bug of the writer. */
const TArray<FString>& WorldFieldNames()
{
	static const TArray<FString> Names = {
		TEXT("taken"), TEXT("containers"), TEXT("inventory"), TEXT("player"), TEXT("known_topics"),
		TEXT("dispositions"), TEXT("dead"), TEXT("reputation"), TEXT("faction_ranks"), TEXT("faction_reputation"),
		TEXT("player_factions_seeded"), TEXT("disabled"), TEXT("journal"), TEXT("clock"), TEXT("npc_inventories"),
		TEXT("seeded_npcs"), TEXT("globals"), TEXT("locals"),
		// Format 2 (runtime step 41). "player_stats" is written only when the stats of the player were built.
		TEXT("level_progress"), TEXT("actor_stats"),
		// Format 3 (runtime step 42).
		TEXT("read_books"), TEXT("move_counters"),
		// Format 4 (runtime step 43).
		TEXT("merchants"),
		// Format 4 (runtime step 45).
		TEXT("actor_follows"), TEXT("player_equipment")
	};
	return Names;
}

// A field added to UMwWorldState changes its size: the format has to write it, and the number in the header of
// MwSaveFormat.h has to change with it. This is the tripwire of spec 8 point 1.
// A field added to UMwWorldState changes the bytes the state owns: the format has to write it, and the
// number in the header of MwSaveFormat.h has to change with it. This is the tripwire of spec 8 point 1.
static_assert(WorldStateFieldSize == 0 || sizeof(UMwWorldState) - sizeof(UGameInstanceSubsystem) == WorldStateFieldSize,
	"UMwWorldState grew: MwSaveFormat does not write the new field. Add it to the snapshot and to WorldStateFieldSize.");
}
