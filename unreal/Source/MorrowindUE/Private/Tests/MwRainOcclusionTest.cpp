#include "Materials/MaterialInterface.h"
#include "Misc/AutomationTest.h"
#include "Tests/MwTestUtil.h"
#include "UObject/UObjectGlobals.h"
#include "World/MwRainOcclusion.h"

// The picture around the camera of the remaster (runtime step 31 portion 3c): when a new one is due, and how the
// material of the drops turns the depth it read into the opacity of a drop.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwRainOcclusionRulesTest, "MorrowindUE.World.RainOcclusionRules", MW_TEST_FLAGS)

bool FMwRainOcclusionRulesTest::RunTest(const FString& Parameters)
{
	const FVector Here(1000.0, -200.0, 40.0);

	TestEqual(TEXT("no picture yet is a new one"), MwRainOcclusion::NeedsCapture(false, Here, Here, 0.f), true);
	TestEqual(TEXT("the camera that stayed put in a second keeps its picture"),
		MwRainOcclusion::NeedsCapture(true, Here, Here, 1.f), false);
	TestEqual(TEXT("749 cm is under the move of 750"),
		MwRainOcclusion::NeedsCapture(true, Here, Here + FVector(749.0, 0.0, 0.0), 1.f), false);
	TestEqual(TEXT("751 cm in the ground plane is a new picture"),
		MwRainOcclusion::NeedsCapture(true, Here, Here + FVector(751.0, 0.0, 0.0), 1.f), true);
	TestEqual(TEXT("a camera that only climbs keeps its picture"),
		MwRainOcclusion::NeedsCapture(true, Here, Here + FVector(0.0, 0.0, 1000.0), 1.f), false);
	TestEqual(TEXT("2.1 s pass anyway: cells stream in around the camera"),
		MwRainOcclusion::NeedsCapture(true, Here, Here, 2.1f), true);

	// The formula of the material: whole above the surface of the picture, gone 16 cm under it.
	TestEqual(TEXT("a drop above the surface is whole"), MwRainOcclusion::Visibility(100.f, 120.f), 1.f);
	TestEqual(TEXT("a drop 8 cm below the surface is half there"), MwRainOcclusion::Visibility(100.f, 92.f), 0.5f);
	TestEqual(TEXT("a drop 16 cm below the surface is not there"), MwRainOcclusion::Visibility(100.f, 84.f), 0.f);
	TestEqual(TEXT("a drop 100 cm below the surface is not there"), MwRainOcclusion::Visibility(100.f, 0.f), 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwRainMaterialTest, "MorrowindUE.World.RainMaterial", MW_TEST_FLAGS)

bool FMwRainMaterialTest::RunTest(const FString& Parameters)
{
	UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr,
		TEXT("/Game/World/Materials/M_MW_Rain.M_MW_Rain"));
	TestNotNull(TEXT("the material of the rain is loaded"), Material);
	if (!Material)
	{
		return false;
	}

	float Value = -1.f;
	FLinearColor Color;
	UTexture* Texture = nullptr;
	TestTrue(TEXT("M_MW_Rain has the OcclusionOn parameter"),
		Material->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("OcclusionOn")), Value));
	TestEqual(TEXT("the occlusion is off until the game takes a picture"), Value, 0.f);
	for (const TCHAR* Name : {TEXT("OcclusionTopZ"), TEXT("OcclusionExtentCm"), TEXT("SoftCm"), TEXT("MipBias")})
	{
		TestTrue(FString::Printf(TEXT("M_MW_Rain has the %s parameter"), Name),
			Material->GetScalarParameterValue(FHashedMaterialParameterInfo(Name), Value));
	}
	TestTrue(TEXT("M_MW_Rain has the OcclusionCenter parameter"),
		Material->GetVectorParameterValue(FHashedMaterialParameterInfo(TEXT("OcclusionCenter")), Color));
	TestTrue(TEXT("M_MW_Rain has the OcclusionMap parameter"),
		Material->GetTextureParameterValue(FHashedMaterialParameterInfo(TEXT("OcclusionMap")), Texture));
	return true;
}
