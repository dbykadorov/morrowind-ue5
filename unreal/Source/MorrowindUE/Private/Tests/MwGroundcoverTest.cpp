// Copyright (c) Morrowind Contributors. See LICENSE.

/* Runtime step 38 G2d: the groundcover of a mod (Remiros' Groundcover). The tests here are the rule that tells a
   grass reference from an object of the world, the distance of the fade, and the preset switch: a classic run has no
   groundcover, a remaster has it, and mw.gfx.grass 0 turns it off for the measurement frames. */

#include "Misc/AutomationTest.h"
#include "HAL/IConsoleManager.h"
#include "Tests/MwTestUtil.h"
#include "Data/MwContent.h"
#include "World/MwGfx.h"
#include "World/MwGroundcover.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwGroundcoverRefTest, "MorrowindUE.World.Groundcover.Ref", MW_TEST_FLAGS)

bool FMwGroundcoverRefTest::RunTest(const FString& Parameters)
{
	// The meshes of Remiros' Groundcover all live in meshes/grass/ of the plugin.
	TestTrue(TEXT("a STAT of the grass folder is groundcover"),
		MwIsGroundcoverRef(TEXT("STAT"), TEXT("meshes/grass/rem_bc_grass_01.nif"), TEXT("rem_bc_grass_01"), nullptr));
	TestTrue(TEXT("a backslash in the path of the record is the same folder"),
		MwIsGroundcoverRef(TEXT("STAT"), TEXT("Meshes\\Grass\\rem_gl_grass_01b.nif"), TEXT("x"), nullptr));
	TestFalse(TEXT("a tree is not groundcover"),
		MwIsGroundcoverRef(TEXT("STAT"), TEXT("meshes/flora_ash_grass_b_01.nif"), TEXT("flora_ash_grass_b_01"), nullptr));
	TestFalse(TEXT("a door in a grass folder is still a door"),
		MwIsGroundcoverRef(TEXT("DOOR"), TEXT("meshes/grass/door.nif"), TEXT("x"), nullptr));
	TestFalse(TEXT("a reference with no model is not grass"),
		MwIsGroundcoverRef(TEXT("STAT"), TEXT(""), TEXT("x"), nullptr));

	// A record defined by a plugin of -MWGroundcover= is groundcover even when its mesh is not in grass/.
	FMwContent Content;
	Content.GroundcoverObjects.Add(TEXT("rem_mushroom_01"));
	TestTrue(TEXT("a record of a groundcover plugin is groundcover"),
		MwIsGroundcoverRef(TEXT("STAT"), TEXT("meshes/rem_mushroom_01.nif"), TEXT("Rem_Mushroom_01"), &Content));
	TestFalse(TEXT("an id the plugin does not define is not groundcover"),
		MwIsGroundcoverRef(TEXT("STAT"), TEXT("meshes/other_mushroom.nif"), TEXT("other_mushroom"), &Content));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwGroundcoverUpMixTest, "MorrowindUE.World.Groundcover.UpMix", MW_TEST_FLAGS)

bool FMwGroundcoverUpMixTest::RunTest(const FString& Parameters)
{
	/* Runtime step 38 G2e: the normal of a blade of grass leans toward the up of the ground. The meshes of the mod
	   have their vertex normals pointing down, so the mix must not be 0. */
	TestEqual(TEXT("the default up mix of a tuft is 0.8"), MwGrassUpMix(), 0.8f);
	IConsoleVariable* Console = IConsoleManager::Get().FindConsoleVariable(TEXT("mw.grass.up_mix"));
	if (Console)
	{
		Console->Set(-0.5f);
		TestEqual(TEXT("a negative mix clamps to the normal of the mesh"), MwGrassUpMix(), 0.f);
		Console->Set(2.f);
		TestEqual(TEXT("a mix over one clamps to straight up"), MwGrassUpMix(), 1.f);
		Console->Set(0.8f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwGroundcoverPresetTest, "MorrowindUE.World.Groundcover.Preset", MW_TEST_FLAGS)

bool FMwGroundcoverPresetTest::RunTest(const FString& Parameters)
{
	const MwGfx::FSettings Remaster = MwGfx::ForPreset(TEXT("remaster"));
	const MwGfx::FSettings Classic = MwGfx::ForPreset(TEXT("classic"));
	TestEqual(TEXT("the remaster draws the grass of the mod"), Remaster.bGrass, true);
	TestEqual(TEXT("the classic has no groundcover at all"), Classic.bGrass, false);
	TestEqual(TEXT("the default distance of the fade is 6500 cm (runtime step 38 G2i)"), MwGrassDistanceCm(), 6500.f);
	TestEqual(TEXT("the grass of the mod casts no shadow by default"), MwGrassShadows(), false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwGroundcoverDistanceTest, "MorrowindUE.World.Groundcover.Distance", MW_TEST_FLAGS)

bool FMwGroundcoverDistanceTest::RunTest(const FString& Parameters)
{
	/* Runtime step 38 G2i: the fade distance comes from the cvar, and MwApplyGrassDistance writes it into every grass
	   material and component registered. With nothing registered the call is a no-op and must not crash. */
	IConsoleManager::Get().FindConsoleVariable(TEXT("mw.grass.distance"))->Set(6500.f);
	TestEqual(TEXT("the cvar gives the distance of the fade"), MwGrassDistanceCm(), 6500.f);
	TestEqual(TEXT("no grass material is written when none is registered"), MwApplyGrassDistance(), 0);
	IConsoleManager::Get().FindConsoleVariable(TEXT("mw.grass.distance"))->Set(5500.f);
	TestEqual(TEXT("a change of the cvar is seen at once"), MwGrassDistanceCm(), 5500.f);
	// Give the default back, so the other groundcover test still reads the shipped number.
	IConsoleManager::Get().FindConsoleVariable(TEXT("mw.grass.distance"))->Set(6500.f);
	return true;
}
