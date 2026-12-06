#include "Data/MwBodies.h"
#include "Algo/Sort.h"
#include "Data/MwSceneRules.h"

namespace MwBodies
{
	namespace
	{
		// Every MODL of a record is relative to the Meshes folder of Data Files.
		const TCHAR* const MwBodiesModelPrefix = TEXT("meshes/");

		// A BODY record and the lower-cased id it is ordered by.
		struct FMwBodiesOrderedBody
		{
			FString Key;
			const FMwEsmBodyPart* Body = nullptr;
		};

		// The model of a BODY record as a mesh path: lower case, forward slashes and under meshes/.
		FString MwBodiesModelPath(const FString& Model)
		{
			return FString(MwBodiesModelPrefix) + MwModelKey(Model);
		}
	}

	const TArray<FPartType>& PartTypes()
	{
		static const TArray<FPartType> Types = {
			{TEXT("Head"), TEXT("Head"), TEXT("Head")},
			{TEXT("Hair"), TEXT("Head"), TEXT("hair")},
			{TEXT("Neck"), TEXT("Neck"), TEXT("Neck")},
			{TEXT("Cuirass"), TEXT("Chest"), TEXT("Chest")},
			{TEXT("Groin"), TEXT("Groin"), TEXT("Groin")},
			{TEXT("Skirt"), TEXT("Groin"), TEXT("Groin")},
			{TEXT("RHand"), TEXT("Right Hand"), TEXT("Right Hand")},
			{TEXT("LHand"), TEXT("Left Hand"), TEXT("Left Hand")},
			{TEXT("RWrist"), TEXT("Right Wrist"), TEXT("Right Wrist")},
			{TEXT("LWrist"), TEXT("Left Wrist"), TEXT("Left Wrist")},
			{TEXT("Shield"), TEXT("Shield Bone"), TEXT("Shield Bone")},
			{TEXT("RForearm"), TEXT("Right Forearm"), TEXT("Right Forearm")},
			{TEXT("LForearm"), TEXT("Left Forearm"), TEXT("Left Forearm")},
			{TEXT("RUpperarm"), TEXT("Right Upper Arm"), TEXT("Right Upper Arm")},
			{TEXT("LUpperarm"), TEXT("Left Upper Arm"), TEXT("Left Upper Arm")},
			{TEXT("RFoot"), TEXT("Right Foot"), TEXT("Right Foot")},
			{TEXT("LFoot"), TEXT("Left Foot"), TEXT("Left Foot")},
			{TEXT("RAnkle"), TEXT("Right Ankle"), TEXT("Right Ankle")},
			{TEXT("LAnkle"), TEXT("Left Ankle"), TEXT("Left Ankle")},
			{TEXT("RKnee"), TEXT("Right Knee"), TEXT("Right Knee")},
			{TEXT("LKnee"), TEXT("Left Knee"), TEXT("Left Knee")},
			{TEXT("RLeg"), TEXT("Right Upper Leg"), TEXT("Right Upper Leg")},
			{TEXT("LLeg"), TEXT("Left Upper Leg"), TEXT("Left Upper Leg")},
			{TEXT("RPauldron"), TEXT("Right Clavicle"), TEXT("Right Clavicle")},
			{TEXT("LPauldron"), TEXT("Left Clavicle"), TEXT("Left Clavicle")},
			{TEXT("Weapon"), TEXT("Weapon Bone"), TEXT("Weapon Bone")},
			{TEXT("Tail"), TEXT("Tail"), TEXT("Tail")},
		};
		return Types;
	}

	TArray<FString> PartTypesOf(int32 BodyPart)
	{
		switch (BodyPart)
		{
		case BodyPartNeck:
			return {FString(TEXT("Neck"))};
		case BodyPartChest:
			return {FString(TEXT("Cuirass"))};
		case BodyPartGroin:
			return {FString(TEXT("Groin"))};
		case BodyPartHand:
			return {FString(TEXT("RHand")), FString(TEXT("LHand"))};
		case BodyPartWrist:
			return {FString(TEXT("RWrist")), FString(TEXT("LWrist"))};
		case BodyPartForearm:
			return {FString(TEXT("RForearm")), FString(TEXT("LForearm"))};
		case BodyPartUpperarm:
			return {FString(TEXT("RUpperarm")), FString(TEXT("LUpperarm"))};
		case BodyPartFoot:
			return {FString(TEXT("RFoot")), FString(TEXT("LFoot"))};
		case BodyPartAnkle:
			return {FString(TEXT("RAnkle")), FString(TEXT("LAnkle"))};
		case BodyPartKnee:
			return {FString(TEXT("RKnee")), FString(TEXT("LKnee"))};
		case BodyPartUpperleg:
			return {FString(TEXT("RLeg")), FString(TEXT("LLeg"))};
		case BodyPartTail:
			return {FString(TEXT("Tail"))};
		default:
			// Head and hair come from the NPC record; the skirt, the shield, the pauldrons and the weapon come
			// from worn items; a record without BYDT has no part at all.
			return {};
		}
	}

	TMap<FString, FString> ChooseParts(TConstArrayView<FMwEsmBodyPart> Bodies, const FString& Race, bool bFemale)
	{
		TArray<FMwBodiesOrderedBody> Order;
		Order.Reserve(Bodies.Num());
		for (const FMwEsmBodyPart& Body : Bodies)
		{
			if (Body.Id.IsEmpty())
			{
				continue;
			}
			FMwBodiesOrderedBody Item;
			Item.Key = Body.Id.ToLower();
			Item.Body = &Body;
			Order.Add(MoveTemp(Item));
		}
		// The records go through in the order of their lower-cased ids.
		Algo::Sort(Order, [](const FMwBodiesOrderedBody& A, const FMwBodiesOrderedBody& B) { return A.Key < B.Key; });

		TMap<FString, FString> Chosen;
		for (const FMwBodiesOrderedBody& Item : Order)
		{
			const FMwEsmBodyPart& Body = *Item.Body;
			if (Body.bNotPlayable || Body.Type != BodyTypeSkin
				|| !Body.Race.Equals(Race, ESearchCase::IgnoreCase)
				|| Item.Key.EndsWith(BodyFirstPersonSuffix))
			{
				continue;
			}
			const TArray<FString> Types = PartTypesOf(Body.Part);
			if (Types.IsEmpty())
			{
				continue;
			}
			if (Body.bFemale == bFemale)
			{
				for (const FString& Type : Types)
				{
					Chosen.Add(Type, Body.Id);
				}
			}
			else if (bFemale)
			{
				// A male part on a female NPC: the fallback for a slot no female part covers. A female part is
				// never taken by a male NPC.
				for (const FString& Type : Types)
				{
					Chosen.FindOrAdd(Type, Body.Id);
				}
			}
		}
		return Chosen;
	}

	TArray<FPart> NpcParts(const FMwEsmNpc& Npc, TConstArrayView<FMwEsmBodyPart> Bodies)
	{
		TMap<FString, FString> Chosen = ChooseParts(Bodies, Npc.Race, Npc.bFemale);
		if (!Npc.Head.IsEmpty())
		{
			Chosen.Add(TEXT("Head"), Npc.Head);
		}
		if (!Npc.Hair.IsEmpty())
		{
			Chosen.Add(TEXT("Hair"), Npc.Hair);
		}
		TMap<FString, const FMwEsmBodyPart*> ById;
		for (const FMwEsmBodyPart& Body : Bodies)
		{
			if (!Body.Id.IsEmpty())
			{
				ById.Add(Body.Id.ToLower(), &Body);
			}
		}
		TArray<FPart> Parts;
		for (const FPartType& Type : PartTypes())
		{
			const FString* Id = Chosen.Find(FString(Type.Type));
			const FMwEsmBodyPart* const* Found = Id ? ById.Find(Id->ToLower()) : nullptr;
			if (!Found)
			{
				continue;
			}
			FPart Part;
			Part.Type = Type.Type;
			Part.Body = (*Found)->Id;
			Part.Model = MwBodiesModelPath((*Found)->Model);
			Part.Bone = Type.Bone;
			Part.Filter = Type.Filter;
			Parts.Add(MoveTemp(Part));
		}
		return Parts;
	}

	FString RaceSkeleton(const FMwEsmRace& Race, bool bFemale)
	{
		// SceneUtil::getActorSkeleton: a beast race is skinned to the beast skeleton, male or female.
		if (Race.bBeast)
		{
			return FString(BaseAnimKnaModel);
		}
		return FString(bFemale ? BaseAnimFemaleModel : BaseAnimModel);
	}

	FString NpcSkeleton(const FMwEsmNpc& Npc, const FMwEsmRace* Race)
	{
		// updateNpcBase: a record with a model of its own is skinned to that model (Vivec, and every beast
		// race NPC of Morrowind.esm, whose model is base_animKnA.nif); any other to its race and sex.
		if (!Npc.Model.IsEmpty())
		{
			return MwBodiesModelPath(Npc.Model);
		}
		static const FMwEsmRace NoRace;
		return RaceSkeleton(Race ? *Race : NoRace, Npc.bFemale);
	}

	FVector NpcScale(const FMwEsmRace* Race, bool bFemale, double RefScale)
	{
		// npc.cpp adjustScale: the weight of the race on x and y, its height on z; the scale of the reference
		// (World::scaleObject) multiplies all three.
		const double Height = Race == nullptr ? 1.0 : (bFemale ? Race->HeightFemale : Race->HeightMale);
		const double Weight = Race == nullptr ? 1.0 : (bFemale ? Race->WeightFemale : Race->WeightMale);
		return FVector(RefScale * Weight, RefScale * Weight, RefScale * Height);
	}
}
