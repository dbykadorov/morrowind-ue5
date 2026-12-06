#include "Data/MwAnim.h"
#include "Data/MwAnimSource.h"
#include "Data/MwNif.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Tests/MwTestUtil.h"

// Runtime step 17: the keys of a KF, the groups of its text keys and the pose of a bone at a time
// (Data/MwAnim.cpp) against the synthetic KF of tests/runtime_fixtures.py (tests/fixtures/runtime/anim.json and
// anim/keys.kf), which tools/tes3tool/anim.py computes by OpenMW 0.48's rule. The game's own KFs are checked by
// mw.verify_anim against the es3 reference.
namespace
{
	// The keys are float32 and the pose travels through doubles: that is the room allowed.
	constexpr double MwAnimTol = 1e-4;

	void MwAnimExpectVector(FAutomationTestBase& Test, const FString& Name, const TArray<TSharedPtr<FJsonValue>>& Got,
	                        const TArray<TSharedPtr<FJsonValue>>& Want)
	{
		if (!Test.TestEqual(FString::Printf(TEXT("%s: the same number of numbers"), *Name), Got.Num(), Want.Num()))
		{
			return;
		}
		for (int32 I = 0; I < Want.Num(); ++I)
		{
			Test.TestEqual(FString::Printf(TEXT("%s [%d]"), *Name, I), Got[I]->AsNumber(), Want[I]->AsNumber(),
			               MwAnimTol);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwAnimTest, "MorrowindUE.Data.Anim", MW_TEST_FLAGS)

bool FMwAnimTest::RunTest(const FString&)
{
	const TSharedPtr<FJsonObject> Json = MwTest::LoadJson(TEXT("anim.json"));
	if (!TestNotNull(TEXT("anim.json"), Json.Get()))
	{
		return false;
	}
	// The constants of the rule, so that a renamed or reordered one shows up here.
	const TSharedPtr<FJsonObject>* Rule = nullptr;
	if (!TestTrue(TEXT("anim.json has the rule"), Json->TryGetObjectField(TEXT("rule"), Rule)))
	{
		return false;
	}
	const TSharedPtr<FJsonObject>* KeyTypes = nullptr;
	if (TestTrue(TEXT("rule.key_types"), (*Rule)->TryGetObjectField(TEXT("key_types"), KeyTypes)))
	{
		TestEqual(TEXT("linear key type"), (*KeyTypes)->GetNumberField(TEXT("linear")), 1.0);
		TestEqual(TEXT("quadratic key type"), (*KeyTypes)->GetNumberField(TEXT("quadratic")), 2.0);
		TestEqual(TEXT("tcb key type"), (*KeyTypes)->GetNumberField(TEXT("tcb")), 3.0);
		TestEqual(TEXT("xyz key type"), (*KeyTypes)->GetNumberField(TEXT("xyz")), 4.0);
		TestEqual(TEXT("constant key type"), (*KeyTypes)->GetNumberField(TEXT("constant")), 5.0);
	}
	const TSharedPtr<FJsonObject>* Extrapolation = nullptr;
	if (TestTrue(TEXT("rule.extrapolation"), (*Rule)->TryGetObjectField(TEXT("extrapolation"), Extrapolation)))
	{
		TestEqual(TEXT("cycle flag bits"), (*Extrapolation)->GetNumberField(TEXT("cycle")), 0.0);
		TestEqual(TEXT("reverse flag bits"), (*Extrapolation)->GetNumberField(TEXT("reverse")), 2.0);
		TestEqual(TEXT("constant flag bits"), (*Extrapolation)->GetNumberField(TEXT("constant")), 4.0);
	}
	const TArray<TSharedPtr<FJsonValue>>* Orders = nullptr;
	if (TestTrue(TEXT("rule.axis_orders"), (*Rule)->TryGetArrayField(TEXT("axis_orders"), Orders)))
	{
		TestEqual(TEXT("nine axis orders"), Orders->Num(), 9);
		TestEqual(TEXT("the first axis order"), (*Orders)[0]->AsString(), FString(TEXT("XYZ")));
		TestEqual(TEXT("the third axis order"), (*Orders)[2]->AsString(), FString(TEXT("YZX")));
	}

	// The KF itself.
	TArray<uint8> Bytes;
	if (!TestTrue(TEXT("the fixture KF is there"),
	              FFileHelper::LoadFileToArray(Bytes, *FPaths::Combine(MwTest::FixtureDir(), TEXT("anim"), TEXT("keys.kf")))))
	{
		return false;
	}
	FMwNif Nif;
	FString Error;
	if (!TestTrue(TEXT("the KF parses"), MwParseNif(Bytes, Nif, Error)))
	{
		AddError(Error);
		return false;
	}
	TestEqual(TEXT("blocks of the KF"), Nif.Blocks.Num(), 17);
	TestEqual(TEXT("one root of the KF"), Nif.Roots.Num(), 1);
	TestEqual(TEXT("the root of the KF"), Nif.Roots[0], 0);

	TArray<MwAnim::FBone> Bones;
	MwAnim::MwAnimBones(Nif, Bones);
	const TArray<TSharedPtr<FJsonValue>>* WantBones = nullptr;
	if (!TestTrue(TEXT("anim.json has bones"), Json->TryGetArrayField(TEXT("bones"), WantBones)))
	{
		return false;
	}
	if (!TestEqual(TEXT("one controller per bone"), Bones.Num(), WantBones->Num()))
	{
		return false;
	}
	for (int32 I = 0; I < WantBones->Num(); ++I)
	{
		const TSharedPtr<FJsonObject> Want = (*WantBones)[I]->AsObject();
		const MwAnim::FBone& Bone = Bones[I];
		TestEqual(FString::Printf(TEXT("bone %d name"), I), Bone.Name, Want->GetStringField(TEXT("name")));
		const FMwNifBlock& Controller = Nif.Blocks[Bone.Controller];
		const FMwNifBlock& Data = Nif.Blocks[Bone.Data];
		TestEqual(FString::Printf(TEXT("bone %d is a keyframe controller"), I), Controller.Type,
		          FString(TEXT("NiKeyframeController")));
		TestEqual(FString::Printf(TEXT("bone %d drives a keyframe data"), I), Data.Type,
		          FString(TEXT("NiKeyframeData")));
		const TSharedPtr<FJsonObject>* Ctrl = nullptr;
		if (Want->TryGetObjectField(TEXT("controller"), Ctrl))
		{
			TestEqual(FString::Printf(TEXT("bone %d controller flags"), I), double(Controller.TimeController.Flags),
			          (*Ctrl)->GetNumberField(TEXT("flags")));
			TestEqual(FString::Printf(TEXT("bone %d controller frequency"), I),
			          double(Controller.TimeController.Frequency), (*Ctrl)->GetNumberField(TEXT("frequency")), MwAnimTol);
			TestEqual(FString::Printf(TEXT("bone %d controller phase"), I), double(Controller.TimeController.Phase),
			          (*Ctrl)->GetNumberField(TEXT("phase")), MwAnimTol);
			TestEqual(FString::Printf(TEXT("bone %d controller start"), I),
			          double(Controller.TimeController.StartTime), (*Ctrl)->GetNumberField(TEXT("start")), MwAnimTol);
			TestEqual(FString::Printf(TEXT("bone %d controller stop"), I),
			          double(Controller.TimeController.StopTime), (*Ctrl)->GetNumberField(TEXT("stop")), MwAnimTol);
		}
		TestEqual(FString::Printf(TEXT("bone %d rotation key type"), I), double(Data.RotationKeys.Type),
		          Want->GetNumberField(TEXT("rotations")));
		TestEqual(FString::Printf(TEXT("bone %d translation key type"), I), double(Data.TranslationKeys.Type),
		          Want->GetNumberField(TEXT("translations")));
		TestEqual(FString::Printf(TEXT("bone %d scale key type"), I), double(Data.ScaleKeys.Type),
		          Want->GetNumberField(TEXT("scales")));
		TestEqual(FString::Printf(TEXT("bone %d axis order"), I), double(Data.RotationKeys.AxisOrder),
		          Want->GetNumberField(TEXT("axis_order")));
	}
	// The bone with the XYZ keys keeps the three tracks; the one without scale keys has none.
	for (const MwAnim::FBone& Bone : Bones)
	{
		const FMwNifBlock& Data = Nif.Blocks[Bone.Data];
		if (Bone.Name == TEXT("Bone Xyz"))
		{
			TestEqual(TEXT("xyz x keys"), Data.RotationKeys.X.Times.Num(), 3);
			TestEqual(TEXT("xyz y keys"), Data.RotationKeys.Y.Times.Num(), 2);
			TestEqual(TEXT("xyz z keys"), Data.RotationKeys.Z.Times.Num(), 3);
			TestEqual(TEXT("xyz has no quaternion keys"), Data.RotationKeys.Values.Num(), 0);
		}
		if (Bone.Name == TEXT("Bone Constant"))
		{
			TestEqual(TEXT("constant scale keys"), Data.ScaleKeys.Values.Num(), 2);
			TestEqual(TEXT("quaternion keys"), Data.RotationKeys.Values.Num(), 3);
		}
		if (Bone.Name == TEXT("Bone Quadratic"))
		{
			TestEqual(TEXT("quadratic position tangents"), Data.TranslationKeys.InTangents.Num(), 3);
			TestEqual(TEXT("quaternion keys have no tangents"), Data.RotationKeys.Values.Num(), 3);
		}
	}

	// The groups of the text keys.
	TArray<TPair<float, FString>> Keys;
	MwAnim::MwAnimTextKeys(Nif, Keys);
	TMap<FString, MwAnim::FGroup> Groups;
	MwAnim::MwAnimGroups(Keys, Groups);
	const TSharedPtr<FJsonObject>* WantGroups = nullptr;
	if (!TestTrue(TEXT("anim.json has groups"), Json->TryGetObjectField(TEXT("groups"), WantGroups)))
	{
		return false;
	}
	TestEqual(TEXT("the same number of groups"), Groups.Num(), (*WantGroups)->Values.Num());
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Entry : (*WantGroups)->Values)
	{
		const MwAnim::FGroup* Found = Groups.Find(Entry.Key);
		if (!TestNotNull(FString::Printf(TEXT("group %s"), *Entry.Key), Found))
		{
			continue;
		}
		const TSharedPtr<FJsonObject> Want = Entry.Value->AsObject();
		TestEqual(FString::Printf(TEXT("group %s start"), *Entry.Key), double(Found->Start),
		          Want->GetNumberField(TEXT("start")), MwAnimTol);
		TestEqual(FString::Printf(TEXT("group %s stop"), *Entry.Key), double(Found->Stop),
		          Want->GetNumberField(TEXT("stop")), MwAnimTol);
		TestEqual(FString::Printf(TEXT("group %s loop start"), *Entry.Key), double(Found->LoopStart),
		          Want->GetNumberField(TEXT("loop_start")), MwAnimTol);
		TestEqual(FString::Printf(TEXT("group %s loop stop"), *Entry.Key), double(Found->LoopStop),
		          Want->GetNumberField(TEXT("loop_stop")), MwAnimTol);
	}

	// The pose of every bone at every sampled time.
	const TArray<TSharedPtr<FJsonValue>>* Poses = nullptr;
	if (!TestTrue(TEXT("anim.json has poses"), Json->TryGetArrayField(TEXT("poses"), Poses)))
	{
		return false;
	}
	TestTrue(TEXT("the poses are not empty"), Poses->Num() > 0);
	for (const TSharedPtr<FJsonValue>& Value : *Poses)
	{
		const TSharedPtr<FJsonObject> Set = Value->AsObject();
		const float Time = static_cast<float>(Set->GetNumberField(TEXT("time")));
		const TSharedPtr<FJsonObject>* SetBones = nullptr;
		if (!Set->TryGetObjectField(TEXT("bones"), SetBones))
		{
			continue;
		}
		for (const MwAnim::FBone& Bone : Bones)
		{
			const TSharedPtr<FJsonObject>* Want = nullptr;
			if (!(*SetBones)->TryGetObjectField(Bone.Name, Want))
			{
				continue;
			}
			const MwAnim::FPose Pose = MwAnim::MwAnimBonePose(Nif.Blocks[Bone.Controller], Nif.Blocks[Bone.Data], Time);
			const FString What = FString::Printf(TEXT("%s at %.4f"), *Bone.Name, Time);
			TestEqual(FString::Printf(TEXT("%s: the sampled time"), *What), double(Pose.Time),
			          (*Want)->GetNumberField(TEXT("time")), MwAnimTol);
			for (const TPair<FString, uint8>& Channel : {TPair<FString, uint8>{TEXT("rotation"), MwAnim::RotationChannel},
				TPair<FString, uint8>{TEXT("translation"), MwAnim::TranslationChannel}})
			{
				const TArray<TSharedPtr<FJsonValue>>* WantValues = nullptr;
				const bool bWants = (*Want)->TryGetArrayField(Channel.Key, WantValues);
				TestEqual(FString::Printf(TEXT("%s: %s keys"), *What, *Channel.Key),
				          (Pose.Channels & Channel.Value) != 0, bWants);
				if (bWants && WantValues)
				{
					TArray<TSharedPtr<FJsonValue>> Got;
					if (Channel.Value == MwAnim::RotationChannel)
					{
						Got.Add(MakeShared<FJsonValueNumber>(Pose.Rotation.X));
						Got.Add(MakeShared<FJsonValueNumber>(Pose.Rotation.Y));
						Got.Add(MakeShared<FJsonValueNumber>(Pose.Rotation.Z));
						Got.Add(MakeShared<FJsonValueNumber>(Pose.Rotation.W));
					}
					else
					{
						Got.Add(MakeShared<FJsonValueNumber>(Pose.Translation.X));
						Got.Add(MakeShared<FJsonValueNumber>(Pose.Translation.Y));
						Got.Add(MakeShared<FJsonValueNumber>(Pose.Translation.Z));
					}
					MwAnimExpectVector(*this, FString::Printf(TEXT("%s: %s"), *What, *Channel.Key), Got, *WantValues);
				}
			}
			double WantScale = 0.0;
			const bool bWantsScale = (*Want)->TryGetNumberField(TEXT("scale"), WantScale);
			TestEqual(FString::Printf(TEXT("%s: scale keys"), *What), (Pose.Channels & MwAnim::ScaleChannel) != 0,
			          bWantsScale);
			if (bWantsScale)
			{
				TestEqual(FString::Printf(TEXT("%s: scale"), *What), double(Pose.Scale), WantScale, MwAnimTol);
			}
		}
	}
	return true;
}

// Runtime step 18: the KF layers of an actor, in the order OpenMW adds its animation sources
// (npcanimation.cpp updateNpcBase:515-524 for a person, creatureanimation.cpp:38-39 for a creature). No file is
// read: the rule is names only, and the last layer named is the one that wins a group.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwAnimLayerRuleTest, "MorrowindUE.Data.AnimLayers", MW_TEST_FLAGS)

bool FMwAnimLayerRuleTest::RunTest(const FString&)
{
	// A person of the base skeleton: the base KF is named by the setting and by its own model, and a file named
	// twice is kept once, where it was named last.
	TestEqual(TEXT("a male of the base skeleton has one layer"),
	          MwAnimSource::NpcLayerFiles(TEXT("meshes/base_anim.nif"), TEXT("meshes/base_anim.nif"), TEXT("dark_elf")).Num(),
	          1);
	// A woman: the base KF under the KF of her skeleton, which has no idle group of its own.
	const TArray<FString> Female = MwAnimSource::NpcLayerFiles(TEXT("meshes/base_anim_female.nif"),
	                                                           TEXT("meshes/base_anim_female.nif"), TEXT("dark_elf"));
	TestEqual(TEXT("a woman has two layers"), Female.Num(), 2);
	TestEqual(TEXT("the first layer of a woman is the base KF"), Female.IsValidIndex(0) ? Female[0] : TEXT(""),
	          FString(TEXT("meshes/xbase_anim.kf")));
	TestEqual(TEXT("the last layer of a woman is her skeleton"), Female.IsValidIndex(1) ? Female[1] : TEXT(""),
	          FString(TEXT("meshes/xbase_anim_female.kf")));
	// An Argonian gets the swim KF last of all (updateNpcBase:522).
	const TArray<FString> Argonian = MwAnimSource::NpcLayerFiles(TEXT("meshes/xbase_animkna.nif"),
	                                                             TEXT("meshes/xbase_animkna.nif"), TEXT("argonian"));
	TestEqual(TEXT("an Argonian has three layers"), Argonian.Num(), 3);
	TestEqual(TEXT("the last layer of an Argonian is the swim KF"),
	          Argonian.IsValidIndex(2) ? Argonian[2] : TEXT(""), FString(TEXT("meshes/xargonian_swimkna.kf")));

	// A creature of four legs: its own KF only (creatureanimation.cpp:39).
	const TArray<FString> Crab = MwAnimSource::CreatureLayerFiles(TEXT("meshes/r/cavemudcrab.nif"), false);
	TestEqual(TEXT("a creature that is not Bipedal has one layer"), Crab.Num(), 1);
	TestEqual(TEXT("the layer of a creature is its own KF"), Crab.IsValidIndex(0) ? Crab[0] : TEXT(""),
	          FString(TEXT("meshes/r/xcavemudcrab.kf")));
	// A Bipedal creature: the base KF before its own (creatureanimation.cpp:38), so the groups its own KF lacks -
	// the idle of the people, for the golden saint - come from the base one, and its own still wins the rest.
	const TArray<FString> Saint = MwAnimSource::CreatureLayerFiles(TEXT("meshes/r/goldensaint.nif"), true);
	TestEqual(TEXT("a Bipedal creature has two layers"), Saint.Num(), 2);
	TestEqual(TEXT("the first layer of a Bipedal creature is the base KF"), Saint.IsValidIndex(0) ? Saint[0] : TEXT(""),
	          FString(TEXT("meshes/xbase_anim.kf")));
	TestEqual(TEXT("the last layer of a Bipedal creature is its own KF"), Saint.IsValidIndex(1) ? Saint[1] : TEXT(""),
	          FString(TEXT("meshes/r/xgoldensaint.kf")));
	// A creature skinned to the base skeleton: one layer, not two of the same file.
	TestEqual(TEXT("a Bipedal creature of the base skeleton has one layer"),
	          MwAnimSource::CreatureLayerFiles(TEXT("meshes/base_anim.nif"), true).Num(), 1);
	return true;
}

// The reader of a KF: the sequence root, the chains of its extra data and controllers, and the keys of every
// channel, including the types the meshes of the game never use (constant keys).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwAnimKfParseTest, "MorrowindUE.Data.AnimKfParse", MW_TEST_FLAGS)

bool FMwAnimKfParseTest::RunTest(const FString&)
{
	TArray<uint8> Bytes;
	if (!TestTrue(TEXT("the fixture KF is there"),
	              FFileHelper::LoadFileToArray(Bytes, *FPaths::Combine(MwTest::FixtureDir(), TEXT("anim"), TEXT("keys.kf")))))
	{
		return false;
	}
	FMwNif Nif;
	FString Error;
	if (!TestTrue(TEXT("the KF parses"), MwParseNif(Bytes, Nif, Error)))
	{
		AddError(Error);
		return false;
	}
	// The text keys are kept as the file wrote them, new lines and all.
	int32 TextKeys = 0;
	for (const FMwNifBlock& Block : Nif.Blocks)
	{
		if (Block.Type == TEXT("NiTextKeyExtraData"))
		{
			TextKeys += Block.TextKeys.Num();
		}
	}
	TestEqual(TEXT("text keys of the file"), TextKeys, 11);
	TestEqual(TEXT("the sequence root"), Nif.Blocks[0].Type, FString(TEXT("NiSequenceStreamHelper")));
	TestEqual(TEXT("the first extra data of the sequence"), Nif.Blocks[0].ExtraData, 1);
	TestEqual(TEXT("the first controller of the sequence"), Nif.Blocks[0].Controller, 7);
	TestEqual(TEXT("the text keys point at the first string"), Nif.Blocks[1].ExtraData, 2);
	TestEqual(TEXT("a string extra data keeps its string as its name"), Nif.Blocks[2].Name, FString(TEXT("Bone Linear")));
	TestEqual(TEXT("a controller points at its data"), Nif.Blocks[7].ControllerData, 12);
	// The keys of the first bone: linear quaternions, positions and scales.
	const FMwNifBlock& Data = Nif.Blocks[12];
	TestEqual(TEXT("rotation keys"), Data.RotationKeys.Values.Num(), 3);
	TestTrue(TEXT("the first quaternion is the identity"),
	         Data.RotationKeys.Values[0].Equals(FQuat4f(0.f, 0.f, 0.f, 1.f), 1e-6f));
	TestTrue(TEXT("the second quaternion turns 90 degrees about Z"),
	         Data.RotationKeys.Values[1].Equals(FQuat4f(0.f, 0.f, 0.7071068f, 0.7071068f), 1e-6f));
	TestEqual(TEXT("position keys"), Data.TranslationKeys.Values.Num(), 3);
	TestEqual(TEXT("the x of the middle position key"), Data.TranslationKeys.Values[1].X, 10.f);
	TestEqual(TEXT("the y of the middle position key"), Data.TranslationKeys.Values[1].Y, -5.f);
	TestEqual(TEXT("the z of the middle position key"), Data.TranslationKeys.Values[1].Z, 2.5f);
	TestEqual(TEXT("scale keys"), Data.ScaleKeys.Values.Num(), 2);
	// The XYZ bone: the axis order and three float tracks, and no scale keys at all.
	const FMwNifBlock& Xyz = Nif.Blocks[15];
	TestEqual(TEXT("xyz key type"), Xyz.RotationKeys.Type, 4);
	TestEqual(TEXT("xyz axis order"), Xyz.RotationKeys.AxisOrder, 2);
	TestEqual(TEXT("xyz x angle of the middle key"), Xyz.RotationKeys.X.Values[1], 1.5707963f, 1e-6f);
	TestEqual(TEXT("no scale keys"), Xyz.ScaleKeys.Values.Num(), 0);
	// The constant bone: type 5 keys, which the meshes of the game never use.
	const FMwNifBlock& Constant = Nif.Blocks[16];
	TestEqual(TEXT("constant rotation keys"), Constant.RotationKeys.Type, 5);
	TestEqual(TEXT("constant position keys"), Constant.TranslationKeys.Type, 5);
	TestEqual(TEXT("constant scale keys"), Constant.ScaleKeys.Type, 5);
	return true;
}
