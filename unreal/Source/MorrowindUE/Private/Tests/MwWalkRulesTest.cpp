#include "CoreMinimal.h"
#include "Data/MwWalkRules.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

namespace MorrowindUE::Tests
{

static bool Approx(double A, double B, double Eps)
{
	return FMath::Abs(A - B) <= Eps;
}

bool Test_WalkRules()
{
	TSharedPtr<FJsonObject> Root = MwTest::LoadJson(TEXT("walk.json"));
	if (!Root.IsValid())
	{
		return false;
	}

	TSharedPtr<FJsonObject> Inputs = Root->GetObjectField(TEXT("inputs"));
	TSharedPtr<FJsonObject> Gmst = Root->GetObjectField(TEXT("gmst"));
	TSharedPtr<FJsonObject> Results = Root->GetObjectField(TEXT("results"));

	MwWalkRules::Gmsts G;
	G.fMinWalkSpeed = Gmst->GetNumberField(TEXT("fMinWalkSpeed"));
	G.fMaxWalkSpeed = Gmst->GetNumberField(TEXT("fMaxWalkSpeed"));
	G.fEncumberedMoveEffect = Gmst->GetNumberField(TEXT("fEncumberedMoveEffect"));
	G.fSneakSpeedMultiplier = Gmst->GetNumberField(TEXT("fSneakSpeedMultiplier"));
	G.fAthleticsRunBonus = Gmst->GetNumberField(TEXT("fAthleticsRunBonus"));
	G.fBaseRunMultiplier = Gmst->GetNumberField(TEXT("fBaseRunMultiplier"));
	G.fSwimRunBase = Gmst->GetNumberField(TEXT("fSwimRunBase"));
	G.fSwimRunAthleticsMult = Gmst->GetNumberField(TEXT("fSwimRunAthleticsMult"));
	G.fJumpEncumbranceBase = Gmst->GetNumberField(TEXT("fJumpEncumbranceBase"));
	G.fJumpEncumbranceMultiplier = Gmst->GetNumberField(TEXT("fJumpEncumbranceMultiplier"));
	G.fJumpAcrobaticsBase = Gmst->GetNumberField(TEXT("fJumpAcrobaticsBase"));
	G.fJumpAcroMultiplier = Gmst->GetNumberField(TEXT("fJumpAcroMultiplier"));
	G.fJumpRunMultiplier = Gmst->GetNumberField(TEXT("fJumpRunMultiplier"));
	G.fJumpMoveBase = Gmst->GetNumberField(TEXT("fJumpMoveBase"));
	G.fJumpMoveMult = Gmst->GetNumberField(TEXT("fJumpMoveMult"));
	G.fFatigueBase = Gmst->GetNumberField(TEXT("fFatigueBase"));
	G.fFatigueMult = Gmst->GetNumberField(TEXT("fFatigueMult"));

	MwWalkRules::PlayerInputs In;
	In.Speed = Inputs->GetIntegerField(TEXT("speed"));
	In.Athletics = Inputs->GetIntegerField(TEXT("athletics"));
	In.Acrobatics = Inputs->GetIntegerField(TEXT("acrobatics"));
	In.NormEncumbrance = Inputs->GetNumberField(TEXT("encumbrance"));
	In.Sneaking = Inputs->GetBoolField(TEXT("sneaking"));
	In.SwiftSwim = Inputs->GetNumberField(TEXT("swift_swim"));
	In.FatigueCur = Inputs->GetNumberField(TEXT("fatigue_cur"));
	In.FatigueMax = Inputs->GetNumberField(TEXT("fatigue_max"));

	MwWalkRules::PlayerResults R = MwWalkRules::DefaultPlayer(G, In);

	auto Check = [&](const TCHAR* Name, double Expected, double Actual)
	{
		if (!Approx(Expected, Actual, 1e-9))
		{
			UE_LOG(LogTemp, Error, TEXT("WalkRules mismatch %s: expected %f got %f"), Name, Expected, Actual);
			return false;
		}
		return true;
	};

	bool Ok = true;
	Ok &= Check(TEXT("WalkSpeed"), Results->GetNumberField(TEXT("walk_speed")), R.WalkSpeed);
	Ok &= Check(TEXT("RunSpeed"), Results->GetNumberField(TEXT("run_speed")), R.RunSpeed);
	Ok &= Check(TEXT("SwimWalkSpeed"), Results->GetNumberField(TEXT("swim_walk_speed")), R.SwimWalkSpeed);
	Ok &= Check(TEXT("SwimRunSpeed"), Results->GetNumberField(TEXT("swim_run_speed")), R.SwimRunSpeed);
	Ok &= Check(TEXT("JumpVelocity"), Results->GetNumberField(TEXT("jump_velocity")), R.JumpVelocity);
	Ok &= Check(TEXT("MovingJumpVertical"), Results->GetNumberField(TEXT("moving_jump_vertical")), R.MovingJumpVertical);
	Ok &= Check(TEXT("AirControlFactor"), Results->GetNumberField(TEXT("air_control_factor")), R.AirControlFactor);
	Ok &= Check(TEXT("Gravity"), Results->GetNumberField(TEXT("gravity")), R.Gravity);
	Ok &= Check(TEXT("StepUp"), Results->GetNumberField(TEXT("step_up")), R.StepUp);
	Ok &= Check(TEXT("StepDown"), Results->GetNumberField(TEXT("step_down")), R.StepDown);
	Ok &= Check(TEXT("MaxSlopeDeg"), Results->GetNumberField(TEXT("max_slope_deg")), R.MaxSlopeDeg);
	Ok &= Check(TEXT("EyeHeight"), Results->GetNumberField(TEXT("eye_height")), R.EyeHeight);
	Ok &= Check(TEXT("CapsuleRadius"), Results->GetNumberField(TEXT("capsule_radius")), R.CapsuleRadius);
	Ok &= Check(TEXT("CapsuleHalfHeight"), Results->GetNumberField(TEXT("capsule_half_height")), R.CapsuleHalfHeight);

	return Ok;
}

bool Test_SwimLevel()
{
	using namespace MwWalkRules;
	bool Ok = true;
	const double Half = CAPSULE_HALF_HEIGHT;
	// The centre swims 0.8 of the half height under the water (fSwimHeightScale 0.9 of the height above the feet).
	Ok &= Approx(SwimCentreZ(0.0, Half), -0.8 * Half, 1e-9);
	Ok &= Approx(SwimCentreZ(100.0, Half), 100.0 - 0.8 * Half, 1e-9);
	// The eyes of the player at the swim level are just over the water: above it, by less than 10 units.
	const double Eye = SwimCentreZ(0.0, Half) + EYE_HEIGHT - Half;
	Ok &= Eye > 0.0 && Eye < 10.0;
	// Below the level it swims, above it not; it leaves the water only a quarter of the half height higher.
	Ok &= StartsSwimming(SwimCentreZ(0.0, Half) - 1.0, 0.0, Half);
	Ok &= !StartsSwimming(SwimCentreZ(0.0, Half) + 1.0, 0.0, Half);
	Ok &= !LeavesWater(SwimCentreZ(0.0, Half) + 0.2 * Half, 0.0, Half);
	Ok &= LeavesWater(SwimCentreZ(0.0, Half) + 0.3 * Half, 0.0, Half);
	if (!Ok)
	{
		UE_LOG(LogTemp, Error, TEXT("swim level: rules fail"));
	}
	return Ok;
}

} // namespace MorrowindUE::Tests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwWalkRulesTest, "MorrowindUE.Data.WalkRules", MW_TEST_FLAGS)

bool FMwWalkRulesTest::RunTest(const FString& Parameters)
{
	return MorrowindUE::Tests::Test_WalkRules();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwSwimLevelTest, "MorrowindUE.Data.SwimLevel", MW_TEST_FLAGS)

bool FMwSwimLevelTest::RunTest(const FString& Parameters)
{
	return MorrowindUE::Tests::Test_SwimLevel();
}
