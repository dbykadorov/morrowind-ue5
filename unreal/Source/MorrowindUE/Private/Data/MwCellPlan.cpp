#include "Data/MwCellPlan.h"
#include "Data/MwCellDoc.h"
#include "Data/MwContent.h"
#include "Data/MwCoords.h"
#include "Data/MwLight.h"
#include "Data/MwSceneRules.h"
#include "World/MwGroundcover.h"

const TCHAR* MwActivatableName(EMwActivatable Kind)
{
	switch (Kind)
	{
	case EMwActivatable::Item: return TEXT("item");
	case EMwActivatable::Container: return TEXT("container");
	case EMwActivatable::Activator: return TEXT("activator");
	default: return TEXT("");
	}
}

uint32 MwRefNumOf(const FString& Id)
{
	return Id.IsEmpty() ? 0u : static_cast<uint32>(FCString::Atoi(*Id));
}

EMwActivatable MwActivatableOf(const FString& RecordType, const FString& BaseId, const FMwContent* Content)
{
	if (RecordType == TEXT("DOOR") || RecordType.IsEmpty())
	{
		// A door is activatable, but it already has its own component (World/MwDoorComponent.h).
		return EMwActivatable::None;
	}
	const FString Id = BaseId.ToLower();
	if (Content != nullptr)
	{
		// Armor and clothing live in Wearables; placed pieces are picked up like other carried items.
		// Lights remain items only when the item index says they are carryable.
		if (Content->Items.Contains(Id) || Content->Wearables.Contains(Id))
		{
			return EMwActivatable::Item;
		}
		if (RecordType == TEXT("CONT") || Content->Containers.Contains(Id))
		{
			return EMwActivatable::Container;
		}
		if (RecordType == TEXT("ACTI"))
			{
			// activator.cpp: getName answers the FNAM or the id, and hasToolTip is false without a name, so an
			// activator with no name of its own is only geometry.
			const FMwEsmNamed* Named = Content->Named.Find(Id);
			return Named && !Named->Name.IsEmpty() ? EMwActivatable::Activator : EMwActivatable::None;
			}
		return EMwActivatable::None;
	}
	// Without the records: the type alone. A LIGH reference is a lamp, not an item, and every ACTI counts.
	if (RecordType == TEXT("CONT"))
	{
		return EMwActivatable::Container;
	}
	return RecordType == TEXT("ACTI") ? EMwActivatable::Activator : EMwActivatable::None;
}

int32 MwActivatablesToBuild(const FMwCellPlan& Plan, TFunctionRef<bool(const FMwPlacedActivatable&)> IsTaken,
							TArray<FMwPlacedActivatable>& Out)
{
	int32 Skipped = 0;
	for (const FMwPlacedActivatable& Placed : Plan.Activatables)
	{
		if (IsTaken(Placed))
		{
			++Skipped;
			continue;
		}
		Out.Add(Placed);
	}
	return Skipped;
}

FMwCellPlan MwPlanCell(const FMwCellDoc& Doc, const TSet<FString>& SkipKeys, const TSet<FString>& NoCollisionKeys,
					   const FMwContent* Content, FVector WorldOffset)
{
	auto Place = [WorldOffset](const FVector& Pos, const FVector& Rot, double Scale)
	{
		FTransform Transform = MwCoords::RefTransform(Pos, Rot, Scale);
		Transform.AddToTranslation(WorldOffset);
		return Transform;
	};
	FMwCellPlan Plan;
	Plan.Grid = Doc.Grid.Get(FIntPoint::ZeroValue);
	Plan.Interior = Doc.Interior;
	// The references the document lists among the actors of the cell: they are actors, not skipped geometry, and an
	// actor reference the cell names in its npcs or creatures list is not counted as skipped (runtime steps 14
	// and 15: every NPC_ and every CREA and LEVC reference of a cell stands in one of those two lists).
	TSet<FString> ActorRefs;
	for (const FMwNpcRef& Npc : Doc.Npcs)
	{
		ActorRefs.Add(Npc.Id);
	}
	for (const FMwCreatureRef& Creature : Doc.Creatures)
	{
		ActorRefs.Add(Creature.Id);
	}
	for (const FMwRef& Ref : Doc.Refs)
	{
		const EMwSkip Reason = MwSkipReason(Ref.RecordType, Ref.ModelPath, SkipKeys);
		if (Reason != EMwSkip::None)
		{
			if (Reason != EMwSkip::Actor || !ActorRefs.Contains(Ref.Id))
			{
				Plan.Skipped.FindOrAdd(MwSkipName(Reason))++;
			}
			continue;
		}
		const FTransform Transform = Place(Ref.Pos, Ref.RotDeg, Ref.Scale);
		bool bLightModel = false;
		if (Ref.Light.IsSet() && !(Ref.Light->Flags & MwLight::OffByDefault))
		{
			Plan.Lights.Add({Transform, *Ref.Light, Ref.Id, Ref.BaseId});
			bLightModel = true;
		}
		if (Ref.Door.IsSet())
		{
			Plan.Doors.Add({MwGlbKey(MwModelKey(Ref.ModelPath)), Transform, *Ref.Door, Ref.BaseId,
				MwRefNumOf(Ref.Id)});
		}
		else if (!Ref.ModelPath.IsEmpty() && MwActivatableOf(Ref.RecordType, Ref.BaseId, Content) != EMwActivatable::None)
		{
			// Runtime step 22: an item, a container or a named activator is not an instance of a mesh group. It
			// keeps the place and the model it had, but the loader builds a component that knows which reference
			// it is, so the look ray and the activation can find the record behind it.
			const EMwActivatable Kind = MwActivatableOf(Ref.RecordType, Ref.BaseId, Content);
			const FString Key = MwGlbKey(MwModelKey(Ref.ModelPath));
			FMwPlacedActivatable& Added = Plan.Activatables.Add_GetRef({Key, Transform, Ref.Id, MwRefNumOf(Ref.Id),
				Ref.BaseId.ToLower(), Ref.RecordType, Kind, MwHasCollision(Ref.RecordType, Ref.ModelPath, NoCollisionKeys)});
			// A carryable light still lights the cell: its model is the model of the light, so it is drawn without
			// shadowing its own source (MwCellPlan.h), which the component of the reference does as the group did.
			Added.bCollision = bLightModel ? false : Added.bCollision;
			Added.bCastShadow = !bLightModel;
			++Plan.Placed;
		}
		else if (!Ref.ModelPath.IsEmpty())
		{
			// A door without a teleport opens in the game; until doors open it does not collide (else it walls a room off).
			if (Ref.RecordType == TEXT("DOOR"))
			{
				const bool bCollides = MwHasCollision(Ref.RecordType, Ref.ModelPath, NoCollisionKeys);
				if (bCollides)
				{
					Plan.SwingDoors.Add({MwGlbKey(MwModelKey(Ref.ModelPath)), Transform, Ref.Id, Ref.BaseId});
					++Plan.Placed;
				}
				else
				{
					Plan.MeshesNoCollision.FindOrAdd(MwGlbKey(MwModelKey(Ref.ModelPath)))
						.Add({Transform, Ref.BaseId.ToLower()});
					++Plan.Placed;
				}
			}
			else if (MwIsGroundcoverRef(Ref.RecordType, Ref.ModelPath, Ref.BaseId, Content))
			{
				// Runtime step 38 G2d: the grass of a groundcover plugin. It is geometry the player walks through,
				// not an object: it gets a group of its own, without a collision body and without a shadow.
				Plan.MeshesGroundcover.FindOrAdd(MwGlbKey(MwModelKey(Ref.ModelPath)))
					.Add({Transform, Ref.BaseId.ToLower()});
				++Plan.Placed;
			}
			else
			{
				const bool bCollides = MwHasCollision(Ref.RecordType, Ref.ModelPath, NoCollisionKeys);
				// The model of a light stands around its own light source: it must not shadow it (MwCellPlan.h).
				TMap<FString, TArray<FMwPlacedInstance>>& Group = bLightModel ? Plan.MeshesNoShadow
					: (bCollides ? Plan.Meshes : Plan.MeshesNoCollision);
				Group.FindOrAdd(MwGlbKey(MwModelKey(Ref.ModelPath))).Add({Transform, Ref.BaseId.ToLower()});
				++Plan.Placed;
			}
		}
	}
	if (Doc.bHasLand && Doc.Grid.IsSet())
	{
		Plan.TerrainKey = MwTerrainKey(*Doc.Grid);
		Plan.TerrainTransform = FTransform(MwCoords::CellOrigin(*Doc.Grid) + WorldOffset);
	}
	// The people of the cell, in the order of the document. A reference of a NPC_ record is in Refs too (it is what
	// says where the person stands), and it is not placed as geometry: it becomes an actor.
	for (const FMwNpcRef& Npc : Doc.Npcs)
	{
		Plan.Npcs.Add({Npc.Id, Npc.BaseId.ToLower(), Place(Npc.Pos, Npc.RotDeg, 1.0), Npc.Scale});
	}
	// The creatures of the cell, in the order of the document: what stands there is known only when the records are
	// read, and for a leveled list only when the reference has drawn (Data/MwLeveled.h).
	for (const FMwCreatureRef& Creature : Doc.Creatures)
	{
		Plan.Creatures.Add({Creature.Id, Creature.BaseId.ToLower(), Place(Creature.Pos, Creature.RotDeg, 1.0), Creature.Scale});
	}
	return Plan;
}
