// Copyright (c) Morrowind Contributors. See LICENSE.

/* Runtime step 38 G2a: the wind of the world for the trees and the bushes.
   MwWindStrength turns the Wind01 of the weather (World/MwWeatherEffects.cpp) into the strength the materials get;
   MwIsFloraModel says which instanced groups the wind may rock; the third test is the defect of the first attempt
   (G1): the sway instance was made from the bare parent and lost the textures of the cell material, so the leaves
   disappeared. Here the instance is made from the _Sway copy of the parent and the overrides of the original are
   copied onto it - the test checks that BaseTexture and UseVertexColor survive the copy. */

#include "Misc/AutomationTest.h"
#include "Tests/MwTestUtil.h"
#include "Build/MwMaterialLibrary.h"
#include "Build/MwTextureBuilder.h"
#include "Data/MwImage.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "World/MwGfx.h"
#include "World/MwWind.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwWindStrengthTest, "MorrowindUE.World.Wind.Strength", MW_TEST_FLAGS)

bool FMwWindStrengthTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("a calm day is the calm cvar"), MwWindStrength(0.0f, 0.15f, 1.0f), 0.15f);
	TestEqual(TEXT("a storm is the storm cvar"), MwWindStrength(1.0f, 0.15f, 1.0f), 1.0f);
	TestEqual(TEXT("half a storm is halfway between them"), MwWindStrength(0.5f, 0.15f, 1.0f), 0.575f);
	TestEqual(TEXT("-1 in either cvar turns the wind off"), MwWindStrength(1.0f, -1.0f, 1.0f), 0.0f);
	TestEqual(TEXT("-1 in the other one too"), MwWindStrength(1.0f, 0.15f, -1.0f), 0.0f);
	TestEqual(TEXT("a wind above 1 is clamped"), MwWindStrength(2.0f, 0.15f, 1.0f), 1.0f);
	TestEqual(TEXT("a negative wind is clamped to calm"), MwWindStrength(-1.0f, 0.15f, 1.0f), 0.15f);
	TestEqual(TEXT("both ends zero is no wind"), MwWindStrength(0.7f, 0.0f, 0.0f), 0.0f);

	float X, Y;
	MwWindDirection(X, Y, 0.0);
	TestTrue(TEXT("the direction is a unit vector"), FMath::Abs(FMath::Sqrt(X * X + Y * Y) - 1.0f) < 0.001f);
	MwWindDirection(X, Y, 15.0);
	TestTrue(TEXT("the direction turns with time"), FMath::Abs(X - 1.0f) > 0.01f);

	// The wind of the world is one number: setting it twice with the same value writes nothing and registers
	// nothing, so a classic run that never registers a material stays untouched.
	const int32 Before = MwSwayMaterialCount();
	MwSetWind(nullptr, 0.0f);
	MwSetWind(nullptr, 0.0f);
	TestEqual(TEXT("no material is created by the wind itself"), MwSwayMaterialCount(), Before);
	return true;
}

/* Runtime step 38 G2b: the wind of the weather steps by a random amount every frame, so the wind of the world has to
   approach it instead of taking it as it is. The test walks the smoothing frame by frame and checks that no frame
   moves the wind by more than the bound, and that it does reach the target. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwWindSmoothingTest, "MorrowindUE.World.Wind.Smoothing", MW_TEST_FLAGS)

bool FMwWindSmoothingTest::RunTest(const FString& Parameters)
{
	const float Frame = 1.0f / 60.0f;
	const float Tau = 2.0f;
	// A step from the calm wind to the storm: one frame may move at most 1 - exp(-dt/tau) of the gap.
	const float LargestPossibleStep = 1.0f - FMath::Exp(-Frame / Tau);
	float Wind = 0.15f;
	float Biggest = 0.f;
	for (int32 FrameIndex = 0; FrameIndex < 600; ++FrameIndex)
	{
		const float Next = MwSmoothToward(Wind, 1.0f, Frame, Tau);
		Biggest = FMath::Max(Biggest, FMath::Abs(Next - Wind));
		Wind = Next;
	}
	TestTrue(TEXT("no frame jumps more than the bound"), Biggest <= LargestPossibleStep + 0.0001f);
	TestTrue(TEXT("the jump of one frame is small: ") + FString::Printf(TEXT("%0.4f"), Biggest), Biggest < 0.02f);
	TestTrue(TEXT("after ten seconds the wind is at the wind of the weather"), FMath::Abs(Wind - 1.0f) < 0.01f);

	TestEqual(TEXT("no smoothing (tau 0) takes the target at once"), MwSmoothToward(0.15f, 1.0f, Frame, 0.0f), 1.0f);
	TestEqual(TEXT("a frame of zero length changes nothing"), MwSmoothToward(0.15f, 1.0f, 0.0f, Tau), 0.15f);
	TestEqual(TEXT("a calm target is reached from above"), MwSmoothToward(1.0f, 0.15f, Tau, Tau), 1.0f - 0.85f * (1.0f - FMath::Exp(-1.0f)));

	// The dead zone of the trunk, the same numbers as in the World Position Offset of the sway materials.
	TestEqual(TEXT("the foot of a trunk does not move"), MwSwayWeight(0.0f), 0.0f);
	TestEqual(TEXT("a quarter of the height is still still"), MwSwayWeight(0.25f), 0.0f);
	TestEqual(TEXT("half the height moves with one ninth of the crown"), MwSwayWeight(0.5f), 1.0f / 9.0f);
	TestEqual(TEXT("the top of the mesh has the whole sway"), MwSwayWeight(1.0f), 1.0f);
	TestEqual(TEXT("a height above the mesh is clamped"), MwSwayWeight(1.5f), 1.0f);
	TestEqual(TEXT("a negative height is clamped to the foot"), MwSwayWeight(-0.5f), 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwWindFloraTest, "MorrowindUE.World.Wind.Flora", MW_TEST_FLAGS)

bool FMwWindFloraTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("a tree is flora"), MwIsFloraModel(TEXT("flora_bc_tree_01")));
	TestTrue(TEXT("a bush is flora"), MwIsFloraModel(TEXT("FLORA_GL_BUSH_02")));
	TestTrue(TEXT("the grass of an ash field is flora"), MwIsFloraModel(TEXT("flora_ash_grass_b_01")));
	TestFalse(TEXT("a rock is not"), MwIsFloraModel(TEXT("terrain_rock_bc_15")));
	TestFalse(TEXT("a wall is not"), MwIsFloraModel(TEXT("house_wall_01")));
	TestFalse(TEXT("an empty id is not"), MwIsFloraModel(TEXT("")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwWindSwayMaterialTest, "MorrowindUE.World.Wind.SwayMaterial", MW_TEST_FLAGS)

bool FMwWindSwayMaterialTest::RunTest(const FString& Parameters)
{
	FMwMaterialLibrary Library;
	FString Error;
	if (!TestTrue(TEXT("the material parents load: ") + Error, Library.Initialize(Error)))
	{
		return false;
	}
	// A texture of the run: the parameters of the cell material that the sway copy must keep.
	FMwImage Image;
	Image.Mips.Add(FMwImageMip{4, 4, TArray<uint8>()});
	Image.Mips[0].Bgra.SetNum(4 * 4 * 4);
	for (int32 I = 0; I < Image.Mips[0].Bgra.Num(); ++I)
	{
		Image.Mips[0].Bgra[I] = uint8(I % 4 == 0 ? 255 : 128);
	}
	UTexture2D* Texture = FMwTextureBuilder::Build(Image, TEXT("tx_wind_fixture"));
	if (!TestNotNull(TEXT("fixture texture"), Texture))
	{
		return false;
	}

	UMaterialInstanceDynamic* CellMaterial = Library.FindOrCreate(TEXT("MI_wind_fixture_mask"), EMwAlpha::Mask, true, Texture);
	if (!TestNotNull(TEXT("the material of a cell"), CellMaterial))
	{
		return false;
	}

	UMaterialInterface* SwayParent = MwSwayParentOf(CellMaterial);
	if (!TestNotNull(TEXT("M_MW_Masked_Sway exists in /Game/World/Materials (tools/ue/sway_material.py)"), SwayParent))
	{
		return false;
	}
	TestEqual(TEXT("the sway parent is the copy of the masked parent"), SwayParent->GetName(), FString(TEXT("M_MW_Masked_Sway")));

	const int32 RegisteredBefore = MwSwayMaterialCount();
	UMaterialInstanceDynamic* Sway = MwMakeSwayMaterial(CellMaterial, 0.0, 240.0);
	if (!TestNotNull(TEXT("the sway instance of the plant"), Sway))
	{
		return false;
	}
	// The defect of G1 was here: the texture of the cell was lost and the leaves drew the default material.
	UTexture* Carried = nullptr;
	TestTrue(TEXT("BaseTexture is carried over to the sway instance"),
		Sway->GetTextureParameterValue(FName(TEXT("BaseTexture")), Carried) && Carried == Texture);
	float UseVertexColor = 0.f;
	TestTrue(TEXT("UseVertexColor is carried over"),
		Sway->GetScalarParameterValue(FName(TEXT("UseVertexColor")), UseVertexColor) && UseVertexColor == 1.f);
	float SwayFlag = 0.f, BaseZ = 0.f, Height = 0.f;
	TestTrue(TEXT("Sway is on"), Sway->GetScalarParameterValue(FName(TEXT("Sway")), SwayFlag) && SwayFlag == 1.f);
	TestTrue(TEXT("the base of the mesh is known"), Sway->GetScalarParameterValue(FName(TEXT("FloraBaseZ")), BaseZ) && BaseZ == 0.f);
	TestTrue(TEXT("the height of the mesh is known"), Sway->GetScalarParameterValue(FName(TEXT("FloraHeight")), Height) && Height == 240.f);
	TestTrue(TEXT("the sway instance is registered"), MwSwayMaterialCount() == RegisteredBefore + 1);
	// A material that has no sway copy (the translucent parent of a glow) is left alone.
	TestNull(TEXT("no sway copy of M_MW_Translucent"), MwSwayParentOf(Library.Neutral()));
	/* Runtime step 38 G2c: the wind is one collection, not one write per material. The sway copy reads WindStrength,
	   WindDirX and WindDirY from MPC_MW_Wind, so they are no longer parameters of the material; the instance of a
	   plant keeps only its own numbers. This test has no world, so MwSetWind is called with nullptr and the fallback
	   (write every registered material) is what runs here - the check below is made on the parent, before it.
	   The collection itself is exercised in the run of the game (the log line "wind: ... in MPC_MW_Wind"). */
	TestTrue(TEXT("MPC_MW_Wind of tools/ue/wind_collection.py is in the build"), MwWindCollectionReady());
	float WindValue = 0.f;
	TestFalse(TEXT("WindStrength is not a scalar of the sway material any more"),
		SwayParent->GetScalarParameterValue(FName(TEXT("WindStrength")), WindValue));
	MwSetWind(nullptr, 1.0f);
	TestTrue(TEXT("the wind of the world is the wind of the weather"), MwWindStrengthNow() > 0.f);
	float OwnSway = 0.f;
	TestTrue(TEXT("the plant still keeps its own Sway parameter"),
		Sway->GetScalarParameterValue(FName(TEXT("Sway")), OwnSway) && OwnSway == 1.f);
	return true;
}

/* Runtime step 38 G2c: the motion blur of the camera. UE blurs a moving camera by 0.5 out of the box; the owner
   asked for weaker (16.11.2026): 0.25 in the remaster, 0 in the classic. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwMotionBlurTest, "MorrowindUE.World.Gfx.MotionBlur", MW_TEST_FLAGS)

bool FMwMotionBlurTest::RunTest(const FString& Parameters)
{
	const MwGfx::FSettings Remaster = MwGfx::ForPreset(TEXT("remaster"));
	const MwGfx::FSettings Classic = MwGfx::ForPreset(TEXT("classic"));
	TestEqual(TEXT("the remaster blurs less than UE's default of 0.5"), Remaster.MotionBlur, 0.25f);
	TestEqual(TEXT("the classic has no motion blur"), Classic.MotionBlur, 0.0f);
	TestEqual(TEXT("the remaster preset keeps the wind"), Remaster.bWind, true);
	TestEqual(TEXT("the classic preset has no wind"), Classic.bWind, false);
	return true;
}
