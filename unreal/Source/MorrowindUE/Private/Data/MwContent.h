#pragma once

#include "CoreMinimal.h"
#include "Data/MwEsmReader.h"
#include "Data/MwEsmParse.h"

struct FMwContentRef
{
	int32 File = 0;
	uint32 RefNum = 0;
	FMwEsmRef Ref;
};

struct FMwContentCell
{
	FString Name;
	int32 HeaderFile = -1;
	/* The file that first defined this cell (runtime step 29): HeaderFile is the last one that touched it, so a
	   later file still changes the cell, while the scene filter of exterior_files asks who defined it. */
	int32 DefiningFile = -1;
	FMwEsmRecord Header;
	/* The cell environment merged over the whole load order (runtime step 30 portion 3b): a later file that re-lists
	   the cell without AMBI keeps the ambient, fog and water of the file that first defined it. Header stays the last
	   record as it was. */
	FMwEsmCellEnv Env;
	TArray<FMwContentRef> Refs;
};

struct FMwContentObject
{
	FString Type;
	FString Model;
};

struct FMwContentLight
{
	int32 Radius = 0;
	FIntVector Color;
	int32 Flags = 0;
};

struct FMwContent
{
	TArray<FString> Files;
	TMap<FString, FMwContentObject> Objects;
	TMap<FString, FMwContentLight> Lights;
	TMap<FIntPoint, TPair<int32, FMwEsmRecord>> Lands;
	TMap<FIntPoint, FMwContentCell> Exteriors;
	TMap<FString, FMwContentCell> Interiors;
	TArray<TMap<int32, FString>> LandTextures;
	// Global variables and regions by lower-cased id (runtime step 11); a later file replaces an earlier one.
	TMap<FString, FMwEsmGlobal> Globals;
	TMap<FString, FMwEsmRegion> Regions;
	// Sounds by lower-cased id, and the sound ids of doors and lights by their lower-cased ids (runtime step 12).
	TMap<FString, FMwEsmSound> Sounds;
	TMap<FString, FMwEsmDoorSounds> DoorSounds;
	TMap<FString, FString> LightSounds;
	// The people, the creatures and the parts of the body by lower-cased id (runtime step 13).
	TMap<FString, FMwEsmNpc> Npcs;
	// The NPC_ records themselves, later file wins: the dialogue reads its brief from them (MwDialogue::ParseNpcBrief,
	// runtime step 23) - faction, disposition and script are not in FMwEsmNpc.
	TMap<FString, FMwEsmRecord> NpcRecords;
	TMap<FString, FMwEsmCreature> Creatures;
	TMap<FString, FMwEsmBodyPart> BodyParts;
	// The races by lower-cased id (runtime step 14): the beast flag and the height and the weight of each sex.
	TMap<FString, FMwEsmRace> Races;
	// The classes, the birthsigns and the spells by lower-cased id, and the skills and the magic effects by
	// index (the characteristics of the records of step 41). A later file replaces an earlier one.
	TMap<FString, FMwEsmClass> Classes;
	TMap<FString, FMwEsmBirthsign> Birthsigns;
	TMap<FString, FMwEsmSpell> Spells;
	TMap<int32, FMwEsmSkill> Skills;
	TMap<int32, FMwEsmMagicEffect> MagicEffects;
	// The leveled creature lists by lower-cased id (runtime step 15): what a creature reference of a cell can
	// name besides a CREA record; the rule that picks one entry is Data/MwLeveled.h.
	TMap<FString, FMwEsmLeveledCreature> LeveledCreatures;
	// The CLOT and ARMO records by lower-cased id (runtime step 19): the things an NPC wears, with the part
	// references of their CLOT/ARMO records; the rule that dresses an NPC is Data/MwEquipment.h.
	TMap<FString, FMwEsmWearable> Wearables;
	// The leveled item lists by lower-cased id (runtime step 19): what a line of an NPC inventory can name
	// besides an item; the rule that rolls one over its count is Data/MwLeveled.h.
	TMap<FString, FMwEsmLeveledItem> LeveledItems;
	// The carryable item records of roadmap stage 3 by lower-cased id: MISC, WEAP, BOOK, INGR, ALCH, APPA, LOCK,
	// PROB and REPA, and the LIGH record of a light that carries the Carry flag. A CLOT or an ARMO record is not
	// here: it stays in Wearables, which the inventory and the dressing rule of an NPC both read (items.py
	// reuses the same two records for the same reason).
	TMap<FString, FMwEsmItem> Items;
	// A LIGH record without the Carry flag (loadligh.hpp): one of the lamps a cell places, not an item. The
	// radius, the colour and the flags of it are already in Lights, which the light builder reads.
	TMap<FString, FMwEsmItem> LightsStatic;
	// The CONT records of the load order by lower-cased id: the name, the model, the script, the CNDT capacity,
	// the flags and the NPCO lines of the container (Data/MwItems.h resolves those lines).
	TMap<FString, FMwEsmContainer> Containers;
	// The GMST records of the load order by lower-cased name (runtime step 22): the strings, the ints and the
	// floats MyGUI's setCaptionWithReplacing puts in place of the #{sName} tokens of a tooltip (Data/MwTooltip.h
	// writes its lines with those tokens). esm_reader.py read_gmsts and tooltips.py load_gmsts keep the same map,
	// where a later file replaces an earlier string.
	TMap<FString, FMwEsmGmst> Gmsts;
	// The DOOR, ACTI and STAT records by lower-cased id: the name a tooltip shows for them, which the Objects map
	// does not keep (tooltips.py parse_door and parse_static).
	/* Runtime step 38 G2d: the object records a groundcover plugin of -MWGroundcover= defines (Remiros'
	// Groundcover), and the indices of those files in the load order. A reference of a cell that points at one
	// of them is grass: it is drawn as an instance of its mesh without collision and faded with the distance
	// (World/MwGroundcover.cpp, Data/MwCellPlan.h MeshesGroundcover). */
	TSet<FString> GroundcoverObjects;
	TSet<int32> GroundcoverFiles;
	TMap<FString, FMwEsmNamed> Named;
	// The ENCH records by lower-cased id: the enchantment an item names, whose type is the last line of the
	// tooltip and whose charge is its bar (loadench.hpp).
	TMap<FString, FMwEsmEnchantment> Enchantments;
	/* The SSCR records of the load order, in file order (runtime step 29). ESM::StartScript (records.hpp) holds
	   DATA, the refnum of the SCPT, and NAME, the id of the script; OpenMW keeps the id in
	   Store<ESM::StartScript> mStartScripts (esmstore.hpp:61) and GlobalScripts::addStartup (mwscript_globalscripts.cpp:203)
	   starts every one of them after `main` at a new game. The pair is the lower-cased script id and the file name
	   that defines it: Tribunal.esm has TribunalMain, MarkTRStartScript and TribFabAttackCheck, Bloodmoon.esm has
	   BMStartUpScript, Morrowind.esm has none. */
	TArray<TPair<FString, FString>> StartScripts;
	/* The scripts of the load order (runtime step 25 portion 3).

	   `Scripts` maps the lower-cased id of an **object** record to the lower-cased id of the SCPT record it
	   names: the SCRI subrecord of loadacti.cpp, loadnpc.cpp, loadcont.cpp and the other object loaders, for
	   the record types that can carry one (tools/tes3tool/mwscript_survey.py SCRIPT_RECORD_TYPES). This is
	   where OpenMW reads the script of a reference from - `Class::getScript` returns `ref->mBase->mScript`
	   (activator.cpp:85, container.cpp:233, door.cpp:262, creature.cpp:495, light.cpp:103) - and a reference
	   that names one itself (FMwEsmRef::Script) wins over it, which is what mwinterp.py:2074-2098 does.

	   `ScriptSources` maps the lower-cased id of a SCPT record to its SCTX source (loadscpt.cpp): the text
	   `ScriptManager::compile` turns into the tree the frame model runs. The dialogue store keeps the same
	   records' declarations (MwDialogue::FStore::ScriptLocals); the source is kept here because the content is
	   read at the start of the game and the store is built for the first conversation. */
	TMap<FString, FString> Scripts;
	TMap<FString, FString> ScriptSources;
	/* The casefolded ids that a script of the load order names by an explicit reference (`id->Func`), collected
	   once after the last file of MwLoadContent merges its SCPT sources (MwCollectScriptReferencedIds below).
	   A reference of a cell whose own and base records carry no SCRI is still addressable when a script names
	   it this way - the main-quest gate of Dagoth_door00 / Dagoth_door01 turns them with Rotate and SetAngle
	   although the static records run no script of their own - so UMwWorldSubsystem::CollectScriptRefs keeps
	   those references listed with an empty script instead of dropping them. */
	TSet<FString> ScriptReferencedIds;
	// The value of a global, or Default without it.
	double Global(const TCHAR* Id, double Default) const;
	// The string of a GMST record, or Default without it; a number is written the way ToolTips::toString writes
	// it, which is what gmst_text of tooltips.py does.
	FString GmstText(const TCHAR* Name, const TCHAR* Default = nullptr) const;
	// The number of a GMST record, or Default without it (a string GMST has no number).
	double GmstNumber(const TCHAR* Name, double Default) const;
	// The lower-cased region id of an island cell; empty without the cell or the region.
	FString RegionOf(FIntPoint Grid) const;
	const FString* LandTexture(int32 File, int32 Index) const;
};

bool MwLoadContent(const TArray<FString>& Files, FMwContent& Out, FString& Error);

/* The explicit reference targets of the scripts, by casefolded id, into OutIds: every token the MwScript
   scanner reads as a name or a keyword and that is followed by the `->` special is an id a script names a
   reference by (scanner.cpp's S_ref). Quoted ids keep their text without the quotes, `;` comments are gone
   with the scanner, and a member access (`id.Member`) is not a reference. MwLoadContent fills
   FMwContent::ScriptReferencedIds with this over the merged ScriptSources. */
void MwCollectScriptReferencedIds(const TMap<FString, FString>& ScriptSources, TSet<FString>& OutIds);

/* The reference of a cell as the load order read it, by the key of the cell ("x,y" outside, the name of the cell
   inside, MwLeveled::CellKey) and the number of the reference. Null when the content has no such cell or no such
   reference - which is how it is for a cell that came from the cache and not from the ESM (Data/MwCellSource.h).
   Runtime step 22: the look label and the activation ask the owner, the lock and the count of a reference, and only
   the parsed cell keeps them. */
const FMwEsmRef* MwContentRefOf(const FMwContent& Content, const FString& CellKey, uint32 RefNum);