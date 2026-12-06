#pragma once

#include "CoreMinimal.h"
#include "Data/MwEsmParse.h"

// Which body parts an NPC wears: the rule of OpenMW apps/openmw/mwrender/npcanimation.cpp for the third person
// view of a mortal NPC (tools/tes3tool/bodies.py). A BODY record covers one part of the body and fills the part
// reference types of that part; the head and the hair come from the NPC record.
namespace MwBodies
{
	// The part of the body a BODY record covers (BYDT byte 0). Head and hair are not chosen this way: they come
	// from the NPC record.
	constexpr int32 BodyPartHead = 0;
	constexpr int32 BodyPartHair = 1;
	constexpr int32 BodyPartNeck = 2;
	constexpr int32 BodyPartChest = 3;
	constexpr int32 BodyPartGroin = 4;
	constexpr int32 BodyPartHand = 5;
	constexpr int32 BodyPartWrist = 6;
	constexpr int32 BodyPartForearm = 7;
	constexpr int32 BodyPartUpperarm = 8;
	constexpr int32 BodyPartFoot = 9;
	constexpr int32 BodyPartAnkle = 10;
	constexpr int32 BodyPartKnee = 11;
	constexpr int32 BodyPartUpperleg = 12;
	constexpr int32 BodyPartTail = 14;
	// BYDT byte 3: 0 skin, 1 clothing, 2 armor. Only a skin part dresses an NPC.
	constexpr int32 BodyTypeSkin = 0;
	// A part whose id ends with this (any case) is its first person version, never used in the third person view.
	constexpr const TCHAR* BodyFirstPersonSuffix = TEXT("1st");

	// A part reference type of the skeleton: the bone it attaches to and the filter of the part, which is the
	// shapes of a skinned NIF it takes (its attach bone, except for the hair).
	struct FPartType
	{
		const TCHAR* Type = TEXT("");
		const TCHAR* Bone = TEXT("");
		const TCHAR* Filter = TEXT("");
	};

	// Every part reference type, in the order of PARTS of bodies.py.
	const TArray<FPartType>& PartTypes();

	// The part reference types a BODY record of a part of the body fills; empty for head, hair and the parts no
	// BODY record gives (skirt, shield, pauldrons and weapon come from worn items).
	TArray<FString> PartTypesOf(int32 BodyPart);

	// Part reference type -> id of the BODY record, for an NPC of this race and sex (choose_parts of bodies.py).
	// The records go in the order of their lower-cased ids: a record of the sex of the NPC replaces what was
	// there, a male record on a female NPC only fills the empty slots, any other record is skipped.
	TMap<FString, FString> ChooseParts(TConstArrayView<FMwEsmBodyPart> Bodies, const FString& Race, bool bFemale);

	// One part of an NPC: the BODY record it comes from and where it attaches.
	struct FPart
	{
		FString Type;
		// The id of the BODY record.
		FString Body;
		// Its model, lower case and under meshes/.
		FString Model;
		FString Bone;
		FString Filter;
	};

	// The parts of an NPC in the order of PartTypes(): ChooseParts plus the head and the hair of the record.
	// A part reference type no BODY record filled is left out, and so is a head or hair id of no BODY record.
	TArray<FPart> NpcParts(const FMwEsmNpc& Npc, TConstArrayView<FMwEsmBodyPart> Bodies);

	// The skeletons an NPC is skinned to (OpenMW SceneUtil::getActorSkeleton, the [Models] of its settings).
	constexpr const TCHAR* BaseAnimModel = TEXT("meshes/base_anim.nif");
	constexpr const TCHAR* BaseAnimFemaleModel = TEXT("meshes/base_anim_female.nif");
	// A beast race (Argonian, Khajiit: bit 0x0002 of the RACE flags) takes the beast skeleton whatever its sex.
	constexpr const TCHAR* BaseAnimKnaModel = TEXT("meshes/base_animkna.nif");

	// The skeleton of a race and sex: the beast skeleton for a beast race, else the one of the sex.
	FString RaceSkeleton(const FMwEsmRace& Race, bool bFemale);

	// The skeleton an NPC is skinned to in the third person view (npcanimation.cpp updateNpcBase): the model of
	// the record when it has one of its own (Vivec, and every beast race NPC of Morrowind.esm), else the
	// skeleton of its race and sex. Race may be null: an NPC whose race has no record is not a beast.
	FString NpcSkeleton(const FMwEsmNpc& Npc, const FMwEsmRace* Race);

	// The scale an NPC is drawn at (npc.cpp adjustScale): the height of the race scales z, its weight scales
	// x and y, and the scale of the reference multiplies all three. A null Race scales by 1.0.
	FVector NpcScale(const FMwEsmRace* Race, bool bFemale, double RefScale);
}
