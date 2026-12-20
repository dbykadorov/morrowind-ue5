#include "Data/MwContent.h"
#include "World/MwGroundcover.h"
#include "Data/MwEsmReader.h"
#include "Data/MwEsmParse.h"
#include "Data/MwTooltip.h"
#include "Data/MwScript.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"

static bool IsObjectType(const FString& Type)
{
	static const TArray<FString> Types = {
		TEXT("STAT"), TEXT("DOOR"), TEXT("LIGH"), TEXT("CONT"), TEXT("CREA"), TEXT("ACTI"), TEXT("MISC"), TEXT("WEAP"), TEXT("ARMO"), TEXT("CLOT"),
		TEXT("BOOK"), TEXT("ALCH"), TEXT("INGR"), TEXT("APPA"), TEXT("LOCK"), TEXT("PROB"), TEXT("REPA"), TEXT("NPC_"), TEXT("LEVC"), TEXT("LEVI"), TEXT("BODY")
	};
	return Types.Contains(Type);
}

static FString ReadStringFromSub(const TArray<uint8>& Data, const FMwEsmSub& Sub)
{
	return MwEsmString(Data, Sub);
}

static bool HasSubrecord(const TArray<FMwEsmSub>& Subs, const FString& Type)
{
	for (const FMwEsmSub& S : Subs)
	{
		if (S.Type == Type)
		{
			return true;
		}
	}
	return false;
}

static FString GetSubString(const TArray<uint8>& Data, const TArray<FMwEsmSub>& Subs, const FString& Type)
{
	for (const FMwEsmSub& S : Subs)
	{
		if (S.Type == Type)
		{
			FString Str = MwEsmString(Data, S);
			return Str.TrimStartAndEnd();
		}
	}
	return FString();
}

static bool GetLandTextureSub(const TArray<uint8>& Data, int32& OutIndex, FString& OutTexture)
{
	TArray<FMwEsmSub> Subs = MwEsmSubrecords(Data);
	int32 Index = -1;
	FString Texture;
	for (const FMwEsmSub& S : Subs)
	{
		if (S.Type == TEXT("INTV") && S.Size >= 4)
		{
			uint32 V;
			memcpy(&V, Data.GetData() + S.Offset, 4);
			Index = (int32)V;
		}
		if (S.Type == TEXT("DATA"))
		{
			Texture = MwEsmString(Data, S);
			Texture = Texture.TrimStartAndEnd();
		}
	}
	if (Index >= 0 && !Texture.IsEmpty())
	{
		OutIndex = Index;
		OutTexture = Texture;
		return true;
	}
	return false;
}

const FString* FMwContent::LandTexture(int32 File, int32 Index) const
{
	if (File < 0 || File >= LandTextures.Num())
	{
		return nullptr;
	}
	const TMap<int32, FString>& Map = LandTextures[File];
	const FString* Ptr = Map.Find(Index);
	return Ptr;
}

bool MwLoadContent(const TArray<FString>& Files, FMwContent& Out, FString& Error)
{
	if (Files.Num() == 0)
	{
		Error = TEXT("no files");
		return false;
	}
	Out.Files = Files;
	// Validate files and collect masters
	struct FileInfo
	{
		FString Path;
		FString Name;
		TArray<FString> Masters;
	};
	TArray<FileInfo> Infos;
	TMap<FString, int32> NameToIndex;
	for (int32 I = 0; I < Files.Num(); ++I)
	{
		const FString& Path = Files[I];
		if (!FPaths::FileExists(Path))
		{
			Error = FString::Printf(TEXT("%s missing"), *Path);
			return false;
		}
		FString FileName = FPaths::GetCleanFilename(Path);
		NameToIndex.Add(FileName.ToLower(), I);
		// Read first record
		FString FirstError;
		bool bGot = false;
		auto Visitor = [&](const FMwEsmRecord& Rec) -> bool {
			if (!bGot)
			{
				if (Rec.Type != TEXT("TES3"))
				{
					Error = FString::Printf(TEXT("%s first record not TES3"), *Path);
					return false;
				}
				// Parse masters
				TArray<FMwEsmSub> Subs = MwEsmSubrecords(Rec.Data);
				TArray<FString> Masters;
				for (const FMwEsmSub& S : Subs)
				{
					if (S.Type == TEXT("MAST"))
					{
						FString Name = MwEsmString(Rec.Data, S);
						Name = Name.TrimStartAndEnd();
						Masters.Add(Name);
					}
				}
				FileInfo Info;
				Info.Path = Path;
				Info.Name = FileName;
				Info.Masters = Masters;
				Infos.Add(Info);
				bGot = true;
				return false; // stop after first
			}
			return true;
		};
		if (!MwForEachEsmRecord(Path, Visitor, FirstError))
		{
			Error = FirstError;
			return false;
		}
		if (!bGot)
		{
			Error = FString::Printf(TEXT("%s empty"), *Path);
			return false;
		}
	}
	// Validate masters order
	for (int32 I = 0; I < Infos.Num(); ++I)
	{
		const FileInfo& Info = Infos[I];
		for (const FString& MasterName : Info.Masters)
		{
			FString Key = MasterName.ToLower();
			int32* Found = NameToIndex.Find(Key);
			if (!Found)
			{
				Error = FString::Printf(TEXT("master %s not found"), *MasterName);
				return false;
			}
			if (*Found >= I)
			{
				Error = FString::Printf(TEXT("master %s must be earlier"), *MasterName);
				return false;
			}
		}
	}
	// Prepare structures
	Out.Objects.Empty();
	Out.Lights.Empty();
	Out.Lands.Empty();
	Out.Exteriors.Empty();
	Out.Globals.Empty();
	Out.Sounds.Empty();
	Out.DoorSounds.Empty();
	Out.LightSounds.Empty();
	Out.Regions.Empty();
	Out.Interiors.Empty();
	Out.Npcs.Empty();
	Out.Creatures.Empty();
	Out.LeveledCreatures.Empty();
	Out.Wearables.Empty();
	Out.LeveledItems.Empty();
	Out.Items.Empty();
	Out.LightsStatic.Empty();
	Out.Containers.Empty();
	Out.Gmsts.Empty();
	Out.Named.Empty();
	Out.Enchantments.Empty();
	Out.StartScripts.Empty();
	Out.BodyParts.Empty();
	Out.Races.Empty();
	Out.Classes.Empty();
	Out.Birthsigns.Empty();
	Out.Spells.Empty();
	Out.Skills.Empty();
	Out.MagicEffects.Empty();
	Out.LandTextures.SetNum(Files.Num());
	for (int32 I = 0; I < Files.Num(); ++I)
	{
		Out.LandTextures[I].Empty();
	}
	// Process each file
	for (int32 FileIdx = 0; FileIdx < Infos.Num(); ++FileIdx)
	{
		const FileInfo& Info = Infos[FileIdx];
		const FString& Path = Info.Path;
		const TArray<FString>& Masters = Info.Masters;
		if (MwGroundcoverPlugin(Path))
		{
			Out.GroundcoverFiles.Add(FileIdx);
		}
		FString RecError;
		auto RecordVisitor = [&](const FMwEsmRecord& Rec) -> bool {
			const FString& Type = Rec.Type;
			if (Type == TEXT("TES3"))
			{
				return true;
			}
			TArray<FMwEsmSub> Subs = MwEsmSubrecords(Rec.Data);
			if (IsObjectType(Type))
			{
				FString Name = GetSubString(Rec.Data, Subs, TEXT("NAME"));
				FString Model = GetSubString(Rec.Data, Subs, TEXT("MODL"));
				bool bDeleted = HasSubrecord(Subs, TEXT("DELE"));
				if (!Name.IsEmpty())
				{
					FString Key = Name.ToLower();
					Model.ReplaceInline(TEXT("\\"), TEXT("/"));
					if (bDeleted)
					{
						Out.Objects.Remove(Key);
					}
					else
					{
						FMwContentObject Obj;
						Obj.Type = Type;
						Obj.Model = Model;
						Out.Objects.Add(Key, Obj);
						if (Out.GroundcoverFiles.Contains(FileIdx))
						{
							Out.GroundcoverObjects.Add(Key);
						}
					}
				}
			}
			if (Type == TEXT("SSCR"))
			{
				/* ESM::StartScript (records.hpp): DATA is the refnum of the SCPT record, NAME its id. OpenMW keeps the
				   id (esmstore.hpp:61 mStartScripts) and GlobalScripts::addStartup starts each of them after `main` at
				   a new game (mwscript_globalscripts.cpp:203-215). Runtime step 29: Tribunal.esm brings TribunalMain,
				   MarkTRStartScript and TribFabAttackCheck, Bloodmoon.esm brings BMStartUpScript. */
				const FString Id = GetSubString(Rec.Data, Subs, TEXT("NAME")).ToLower();
				if (!Id.IsEmpty())
				{
					Out.StartScripts.Add(TPair<FString, FString>(Id, Info.Name));
				}
				return true;
			}
			if (Type == TEXT("LIGH"))
			{
				bool bDeleted = HasSubrecord(Subs, TEXT("DELE"));
				if (bDeleted)
				{
					FString Name = GetSubString(Rec.Data, Subs, TEXT("NAME"));
					if (!Name.IsEmpty())
					{
						Out.Lights.Remove(Name.ToLower());
					}
				}
				else
				{
					FString Name;
					int32 Radius = 0;
					FIntVector Color;
					int32 Flags = 0;
					if (MwEsmLightOf(Rec, Name, Radius, Color, Flags))
					{
						FString Key = Name.ToLower();
						FMwContentLight Light;
						Light.Radius = Radius;
						Light.Color = Color;
						Light.Flags = Flags;
						Out.Lights.Add(Key, Light);
					}
				}
			}
			if (Type == TEXT("GMST"))
			{
				// The store of OpenMW looks a GMST id up without case and a later file replaces an earlier
				// string (tooltips.py load_gmsts over gmst_map).
				const FMwEsmGmst Gmst = MwEsmGmstOf(Rec);
				if (!Gmst.Name.IsEmpty())
				{
					Out.Gmsts.Add(Gmst.Name.ToLower(), Gmst);
				}
			}
			if (Type == TEXT("DOOR") || Type == TEXT("ACTI") || Type == TEXT("STAT"))
			{
				// The name of a door, of an activator and of a static, which the Objects map does not keep.
				FMwEsmNamed Named;
				if (MwEsmNamedOf(Rec, Named))
				{
					Out.Named.Add(Named.Id.ToLower(), Named);
				}
			}
			if (Type == TEXT("ENCH"))
			{
				const FMwEsmEnchantment Enchant = MwEsmEnchantmentOf(Rec);
				if (!Enchant.Id.IsEmpty())
				{
					Out.Enchantments.Add(Enchant.Id.ToLower(), Enchant);
				}
			}
			if (Type == TEXT("SCPT"))
			{
				// A script of the load order (loadscpt.cpp): SCHD names it, SCTX holds its source. The frame
				// model of step 25 compiles these once and runs them frame by frame.
				FString Id;
				FString Source;
				for (const FMwEsmSub& S : Subs)
				{
					if (S.Type == TEXT("SCHD") && Id.IsEmpty())
					{
						Id = MwEsmString(Rec.Data, S).TrimStartAndEnd();
					}
					else if (S.Type == TEXT("SCTX"))
					{
						// The source keeps its line breaks: the declarations are one per line.
						Source = MwEsmString(Rec.Data, S);
					}
				}
				if (!Id.IsEmpty())
				{
					Out.ScriptSources.Add(Id.ToLower(), Source);
				}
			}
			if (MwEsmScriptRecordType(Type))
			{
				/* The SCRI subrecord of an object record: the script its references run. OpenMW takes the script
				   of a reference from its base record (`Class::getScript` -> `ref->mBase->mScript`); a name that
				   no SCPT record defines is cleared there (esmstore.cpp:122-125 removeMissingScripts), which the
				   frame model does where it needs the tree - the records of a file are not ordered, so the name
				   is kept here and resolved later. */
				const FString Id = GetSubString(Rec.Data, Subs, TEXT("NAME")).TrimStartAndEnd();
				const FString Script = GetSubString(Rec.Data, Subs, TEXT("SCRI")).TrimStartAndEnd();
				if (!Id.IsEmpty() && !Script.IsEmpty())
				{
					if (HasSubrecord(Subs, TEXT("DELE")))
					{
						Out.Scripts.Remove(Id.ToLower());
					}
					else
					{
						Out.Scripts.Add(Id.ToLower(), Script.ToLower());
					}
				}
			}
			if (Type == TEXT("GLOB"))
			{
				const FMwEsmGlobal Global = MwEsmGlobalOf(Rec);
				if (!Global.Id.IsEmpty())
				{
					Out.Globals.Add(Global.Id.ToLower(), Global);
				}
			}
			if (Type == TEXT("REGN"))
			{
				const FMwEsmRegion Region = MwEsmRegionOf(Rec);
				if (!Region.Id.IsEmpty())
				{
					Out.Regions.Add(Region.Id.ToLower(), Region);
				}
			}
			if (Type == TEXT("SOUN"))
			{
				const FMwEsmSound Sound = MwEsmSoundOf(Rec);
				if (!Sound.Id.IsEmpty())
				{
					Out.Sounds.Add(Sound.Id.ToLower(), Sound);
				}
			}
			if (Type == TEXT("DOOR"))
			{
				const FMwEsmDoorSounds Door = MwEsmDoorSoundsOf(Rec);
				if (!Door.Id.IsEmpty())
				{
					Out.DoorSounds.Add(Door.Id.ToLower(), Door);
				}
			}
			if (Type == TEXT("LIGH"))
			{
				const FString Sound = MwEsmLightSoundOf(Rec);
				const FString Name = GetSubString(Rec.Data, Subs, TEXT("NAME"));
				if (!Name.IsEmpty())
				{
					Out.LightSounds.Add(Name.ToLower(), Sound);
				}
			}
			if (Type == TEXT("NPC_"))
			{
				const FMwEsmNpc Npc = MwEsmNpcOf(Rec);
				if (!Npc.Id.IsEmpty())
				{
					Out.Npcs.Add(Npc.Id.ToLower(), Npc);
					Out.NpcRecords.Add(Npc.Id.ToLower(), Rec);
				}
			}
			if (Type == TEXT("CREA"))
			{
				const FMwEsmCreature Creature = MwEsmCreatureOf(Rec);
				if (!Creature.Id.IsEmpty())
				{
					Out.Creatures.Add(Creature.Id.ToLower(), Creature);
				}
			}
			if (Type == TEXT("LEVC"))
			{
				// A leveled creature list (runtime step 15): a later file replaces the list of the same id.
				const FMwEsmLeveledCreature List = MwEsmLeveledCreatureOf(Rec);
				if (!List.Id.IsEmpty())
				{
					Out.LeveledCreatures.Add(List.Id.ToLower(), List);
				}
			}
			if (Type == TEXT("LEVI"))
			{
				// A leveled item list (runtime step 19): what a line of an NPC inventory can name besides an
				// item; a later file replaces the list of the same id.
				const FMwEsmLeveledItem List = MwEsmLeveledItemOf(Rec);
				if (!List.Id.IsEmpty())
				{
					Out.LeveledItems.Add(List.Id.ToLower(), List);
				}
			}
			if (Type == TEXT("BODY"))
			{
				const FMwEsmBodyPart Body = MwEsmBodyPartOf(Rec);
				if (!Body.Id.IsEmpty())
				{
					Out.BodyParts.Add(Body.Id.ToLower(), Body);
				}
			}
			if (Type == TEXT("CONT"))
			{
				// A container of the load order (roadmap stage 3): its NPCO lines are what it holds, and
				// Data/MwItems.h rolls the leveled lines of them. A deleted record leaves the map, as a deleted
				// object does.
				const FMwEsmContainer Container = MwEsmContainerOf(Rec);
				if (!Container.Id.IsEmpty())
				{
					if (HasSubrecord(Subs, TEXT("DELE")))
					{
						Out.Containers.Remove(Container.Id.ToLower());
					}
					else
					{
						Out.Containers.Add(Container.Id.ToLower(), Container);
					}
				}
			}
			if (MwEsmIsItemRecordType(Type))
			{
				// The carryable item records of stage 3 (tools/tes3tool/items.py). A LIGH record joins the items
				// only with the Carry flag of loadligh.hpp; without it the record is one of the lamps a cell
				// places, which is the split items.py makes too. A CLOT or an ARMO record is not read here: it
				// stays in Wearables, the one record the inventory and the dressing rule both use.
				FMwEsmItem Item;
				if (MwEsmItemOf(Rec, Item) && !Item.Id.IsEmpty())
				{
					const FString Key = Item.Id.ToLower();
					if (HasSubrecord(Subs, TEXT("DELE")))
					{
						Out.Items.Remove(Key);
						Out.LightsStatic.Remove(Key);
					}
					else if (Type == TEXT("LIGH") && !Item.bCarryable)
					{
						Out.LightsStatic.Add(Key, Item);
					}
					else
					{
						Out.Items.Add(Key, Item);
					}
				}
			}
			if (Type == TEXT("CLOT") || Type == TEXT("ARMO"))
			{
				// A clothes or armour record (runtime step 19): the type, the value, the armor rating and the
				// part references of the item. A later file replaces the record of the same id.
				const FMwEsmWearable Item = (Type == TEXT("CLOT")) ? MwEsmClothingOf(Rec) : MwEsmArmorOf(Rec);
				if (!Item.Id.IsEmpty())
				{
					Out.Wearables.Add(Item.Id.ToLower(), Item);
				}
			}
			if (Type == TEXT("RACE"))
			{
				const FMwEsmRace Race = MwEsmRaceOf(Rec);
				if (!Race.Id.IsEmpty())
				{
					Out.Races.Add(Race.Id.ToLower(), Race);
				}
			}
			if (Type == TEXT("CLAS"))
			{
				// A class record of the load order: the secondary and the main skills of each of the five pairs.
				const FMwEsmClass Class = MwEsmClassOf(Rec);
				if (!Class.Id.IsEmpty())
				{
					Out.Classes.Add(Class.Id.ToLower(), Class);
				}
			}
			if (Type == TEXT("BSGN"))
			{
				const FMwEsmBirthsign Birthsign = MwEsmBirthsignOf(Rec);
				if (!Birthsign.Id.IsEmpty())
				{
					Out.Birthsigns.Add(Birthsign.Id.ToLower(), Birthsign);
				}
			}
			if (Type == TEXT("SKIL"))
			{
				const FMwEsmSkill Skill = MwEsmSkillOf(Rec);
				Out.Skills.Add(Skill.Index, Skill);
			}
			if (Type == TEXT("SPEL"))
			{
				const FMwEsmSpell Spell = MwEsmSpellOf(Rec);
				if (!Spell.Id.IsEmpty())
				{
					Out.Spells.Add(Spell.Id.ToLower(), Spell);
				}
			}
			if (Type == TEXT("MGEF"))
			{
				const FMwEsmMagicEffect MagicEffect = MwEsmMagicEffectOf(Rec);
				Out.MagicEffects.Add(MagicEffect.Index, MagicEffect);
			}
			if (Type == TEXT("LTEX"))
			{
				int32 Index = 0;
				FString Texture;
				if (GetLandTextureSub(Rec.Data, Index, Texture))
				{
					Out.LandTextures[FileIdx].Add(Index, Texture);
				}
			}
			if (Type == TEXT("LAND"))
			{
				bool bHasIntv = false;
				FIntPoint Grid;
				for (const FMwEsmSub& S : Subs)
				{
					if (S.Type == TEXT("INTV") && S.Size >= 8)
					{
						int32 X, Y;
						memcpy(&X, Rec.Data.GetData() + S.Offset, 4);
						memcpy(&Y, Rec.Data.GetData() + S.Offset + 4, 4);
						Grid = FIntPoint(X, Y);
						bHasIntv = true;
						break;
					}
				}
				if (bHasIntv)
				{
					TPair<int32, FMwEsmRecord> Pair;
					Pair.Key = FileIdx;
					Pair.Value = Rec;
					Out.Lands.Add(Grid, Pair);
				}
			}
			if (Type == TEXT("CELL"))
			{
				FMwEsmCellHeader Header = MwEsmCellHeaderOf(Rec);
				if (!Header.bValid)
				{
					return true;
				}
				bool bInterior = (Header.Flags & 0x01) != 0;
				FString CellKey;
				if (bInterior)
				{
					CellKey = Header.Name.ToLower();
					FMwContentCell* CellPtr = Out.Interiors.Find(CellKey);
					if (!CellPtr)
					{
						FMwContentCell NewCell;
						NewCell.Name = Header.Name;
						NewCell.HeaderFile = FileIdx;
						NewCell.Header = Rec;
						NewCell.Env = MwEsmCellEnvOf(Rec);
						Out.Interiors.Add(CellKey, NewCell);
						CellPtr = &Out.Interiors[CellKey];
					}
					else
					{
						CellPtr->Name = Header.Name;
						CellPtr->HeaderFile = FileIdx;
						CellPtr->Header = Rec;
						MwEsmCellEnvApply(CellPtr->Env, Rec);
					}
					// Process refs
					TArray<FMwEsmRef> Refs = MwEsmCellRefsOf(Rec);
					// Build ref map for quick lookup
					TArray<int32> ToRemove;
					for (int32 RIdx = 0; RIdx < Refs.Num(); ++RIdx)
					{
						const FMwEsmRef& Ref = Refs[RIdx];
						uint32 Frmr = Ref.Frmr;
						uint8 High = (Frmr >> 24) & 0xFF;
						uint32 Low = Frmr & 0xFFFFFF;
						int32 CreatingIdx = FileIdx;
						if (High != 0)
						{
							int32 MasterIdx = High - 1;
							if (MasterIdx >= 0 && MasterIdx < Masters.Num())
							{
								FString MasterName = Masters[MasterIdx];
								FString Key = MasterName.ToLower();
								int32* Found = NameToIndex.Find(Key);
								if (Found)
								{
									CreatingIdx = *Found;
								}
							}
						}
						if (Ref.bDeleted)
						{
							// Remove if exists
							for (int32 I = 0; I < CellPtr->Refs.Num(); ++I)
							{
								const FMwContentRef& Existing = CellPtr->Refs[I];
								if (Existing.File == CreatingIdx && Existing.RefNum == Low)
								{
									CellPtr->Refs.RemoveAt(I);
									break;
								}
							}
							continue;
						}
						if (Ref.MovedTo.IsSet())
						{
							FIntPoint Target = Ref.MovedTo.GetValue();
							FMwContentCell* TargetCell = nullptr;
							if (Out.Exteriors.Contains(Target))
							{
								TargetCell = &Out.Exteriors[Target];
							}
							else
							{
								FMwContentCell NewTarget;
								TargetCell = &Out.Exteriors.Add(Target, NewTarget);
							}
							FMwContentRef NewRef;
							NewRef.File = CreatingIdx;
							NewRef.RefNum = Low;
							NewRef.Ref = Ref;
							// Replace if exists
							bool bReplaced = false;
							for (int32 I = 0; I < TargetCell->Refs.Num(); ++I)
							{
								if (TargetCell->Refs[I].File == CreatingIdx && TargetCell->Refs[I].RefNum == Low)
								{
									TargetCell->Refs[I] = NewRef;
									bReplaced = true;
									break;
								}
							}
							if (!bReplaced)
							{
								TargetCell->Refs.Add(NewRef);
							}
							continue;
						}
						// Normal add/replace
						bool bReplaced = false;
						for (int32 I = 0; I < CellPtr->Refs.Num(); ++I)
						{
							if (CellPtr->Refs[I].File == CreatingIdx && CellPtr->Refs[I].RefNum == Low)
							{
								FMwContentRef NewRef;
								NewRef.File = CreatingIdx;
								NewRef.RefNum = Low;
								NewRef.Ref = Ref;
								CellPtr->Refs[I] = NewRef;
								bReplaced = true;
								break;
							}
						}
						if (!bReplaced)
						{
							FMwContentRef NewRef;
							NewRef.File = CreatingIdx;
							NewRef.RefNum = Low;
							NewRef.Ref = Ref;
							CellPtr->Refs.Add(NewRef);
						}
					}
				}
				else
				{
					FIntPoint Grid = Header.Grid;
					FMwContentCell* CellPtr = Out.Exteriors.Find(Grid);
					if (!CellPtr)
					{
						FMwContentCell NewCell;
						NewCell.Name = Header.Name;
						NewCell.HeaderFile = FileIdx;
						NewCell.DefiningFile = FileIdx;
						NewCell.Header = Rec;
						NewCell.Env = MwEsmCellEnvOf(Rec);
						Out.Exteriors.Add(Grid, NewCell);
						CellPtr = &Out.Exteriors[Grid];
					}
					else
					{
						CellPtr->Name = Header.Name;
						CellPtr->HeaderFile = FileIdx;
						CellPtr->Header = Rec;
						MwEsmCellEnvApply(CellPtr->Env, Rec);
					}
					TArray<FMwEsmRef> Refs = MwEsmCellRefsOf(Rec);
					for (int32 RIdx = 0; RIdx < Refs.Num(); ++RIdx)
					{
						const FMwEsmRef& Ref = Refs[RIdx];
						uint32 Frmr = Ref.Frmr;
						uint8 High = (Frmr >> 24) & 0xFF;
						uint32 Low = Frmr & 0xFFFFFF;
						int32 CreatingIdx = FileIdx;
						if (High != 0)
						{
							int32 MasterIdx = High - 1;
							if (MasterIdx >= 0 && MasterIdx < Masters.Num())
							{
								FString MasterName = Masters[MasterIdx];
								FString Key = MasterName.ToLower();
								int32* Found = NameToIndex.Find(Key);
								if (Found)
								{
									CreatingIdx = *Found;
								}
							}
						}
						if (Ref.bDeleted)
						{
							for (int32 I = 0; I < CellPtr->Refs.Num(); ++I)
							{
								if (CellPtr->Refs[I].File == CreatingIdx && CellPtr->Refs[I].RefNum == Low)
								{
									CellPtr->Refs.RemoveAt(I);
									break;
								}
							}
							continue;
						}
						if (Ref.MovedTo.IsSet())
						{
							FIntPoint Target = Ref.MovedTo.GetValue();
							FMwContentCell* TargetCell = nullptr;
							if (Out.Exteriors.Contains(Target))
							{
								TargetCell = &Out.Exteriors[Target];
							}
							else
							{
								FMwContentCell NewTarget;
								TargetCell = &Out.Exteriors.Add(Target, NewTarget);
							}
							FMwContentRef NewRef;
							NewRef.File = CreatingIdx;
							NewRef.RefNum = Low;
							NewRef.Ref = Ref;
							bool bReplaced = false;
							for (int32 I = 0; I < TargetCell->Refs.Num(); ++I)
							{
								if (TargetCell->Refs[I].File == CreatingIdx && TargetCell->Refs[I].RefNum == Low)
								{
									TargetCell->Refs[I] = NewRef;
									bReplaced = true;
									break;
								}
							}
							if (!bReplaced)
							{
								TargetCell->Refs.Add(NewRef);
							}
							continue;
						}
						bool bReplaced = false;
						for (int32 I = 0; I < CellPtr->Refs.Num(); ++I)
						{
							if (CellPtr->Refs[I].File == CreatingIdx && CellPtr->Refs[I].RefNum == Low)
							{
								FMwContentRef NewRef;
								NewRef.File = CreatingIdx;
								NewRef.RefNum = Low;
								NewRef.Ref = Ref;
								CellPtr->Refs[I] = NewRef;
								bReplaced = true;
								break;
							}
						}
						if (!bReplaced)
						{
							FMwContentRef NewRef;
							NewRef.File = CreatingIdx;
							NewRef.RefNum = Low;
							NewRef.Ref = Ref;
							CellPtr->Refs.Add(NewRef);
						}
					}
				}
			}
			return true;
		};
		if (!MwForEachEsmRecord(Path, RecordVisitor, RecError))
		{
			Error = RecError;
			return false;
		}
	}
	/* The explicit reference targets of every script of the load order, once, over the merged ScriptSources:
	   a script that writes `Dagoth_door00->Rotate Z -15` names that reference even when the reference and
	   its base record carry no SCRI, which is what keeps those references addressable for SetAngle / Rotate
	   (FMwContent::ScriptReferencedIds, read by UMwWorldSubsystem::CollectScriptRefs). */
	MwCollectScriptReferencedIds(Out.ScriptSources, Out.ScriptReferencedIds);
	return true;
}

void MwCollectScriptReferencedIds(const TMap<FString, FString>& ScriptSources, TSet<FString>& OutIds)
{
	// The same tokens the parser reads an explicit reference with (Data/MwScript.cpp FParser::Explicit):
	// a name or a keyword followed by the `->` special. `;` comments never reach the loop - the scanner
	// drops them (scanner.cpp reads them to the newline) - and a quoted id arrives as one name token whose
	// Value keeps its text without the quotes (NameToken), so a quoted target survives as written.
	for (const TPair<FString, FString>& Pair : ScriptSources)
	{
		MwScript::FScanner Scanner(Pair.Value);
		MwScript::FToken Token;
		FString Pending;
		bool bPending = false;
		while (Scanner.Next(Token))
		{
			if (Token.IsSpecial(TEXT("ref")))
			{
				if (bPending)
				{
					OutIds.Add(Pending.ToLower());
				}
				bPending = false;
			}
			else if (Token.Kind == TEXT("name") || Token.Kind == TEXT("keyword"))
			{
				// Value is the dequoted text (Literal carries the raw source including quotes), so a
				// quoted id survives as written; the set is casefolded on add regardless.
				Pending = Token.Value;
				bPending = true;
			}
			else
			{
				// A newline, a number, a special other than the arrow: nothing before an explicit reference.
				bPending = false;
			}
		}
	}
}

double FMwContent::Global(const TCHAR* Id, double Default) const
{
	const FMwEsmGlobal* Found = Globals.Find(FString(Id).ToLower());
	return Found ? Found->Value : Default;
}

FString FMwContent::GmstText(const TCHAR* Name, const TCHAR* Default) const
{
	const FMwEsmGmst* Found = Gmsts.Find(FString(Name).ToLower());
	if (Found == nullptr)
	{
		return Default ? FString(Default) : FString();
	}
	// gmst_text of tooltips.py: a float is written the way ToolTips::toString writes it, an int as itself and a
	// string as itself.
	if (Found->Type == TEXT('s'))
	{
		return Found->Text;
	}
	return MwTooltip::ToString(Found->Number);
}

double FMwContent::GmstNumber(const TCHAR* Name, double Default) const
{
	const FMwEsmGmst* Found = Gmsts.Find(FString(Name).ToLower());
	return (Found == nullptr || Found->Type == TEXT('s')) ? Default : Found->Number;
}

FString FMwContent::RegionOf(FIntPoint Grid) const
{
	const FMwContentCell* Cell = Exteriors.Find(Grid);
	return Cell ? MwEsmCellRegionOf(Cell->Header).ToLower() : FString();
}

const FMwEsmRef* MwContentRefOf(const FMwContent& Content, const FString& CellKey, uint32 RefNum)
{
	// Named interiors can contain commas. Only fall back to a grid when the key is numeric.
	const FMwContentCell* Cell = Content.Interiors.Find(CellKey.ToLower());
	if (Cell == nullptr)
	{
		FString X;
		FString Y;
		FIntPoint Grid;
		if (CellKey.Split(TEXT(","), &X, &Y)
			&& LexTryParseString(Grid.X, *X) && LexTryParseString(Grid.Y, *Y))
		{
			Cell = Content.Exteriors.Find(Grid);
		}
	}
	if (Cell == nullptr)
	{
		return nullptr;
	}
	for (const FMwContentRef& Ref : Cell->Refs)
	{
		if (Ref.RefNum == RefNum)
		{
			return &Ref.Ref;
		}
	}
	return nullptr;
}
