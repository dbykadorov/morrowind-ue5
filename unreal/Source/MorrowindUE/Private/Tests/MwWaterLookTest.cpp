#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Tests/MwTestUtil.h"
#include "World/MwGfx.h"
#include "World/MwWaterLook.h"

// The water look of runtime step 37 W2: the switch of the preset and the formula of the wave amplitude. The numbers
// of the formula are the defaults of mw.water.wave_calm (0.6) and mw.water.wave_storm (1.8).

namespace
{
	// A console variable set by the test and put back to the value it had when the guard was built, whatever the
	// test returns (the same guard as Tests/MwGfxTest.cpp, for this file alone).
	class FWaterCvarGuard
	{
	public:
		explicit FWaterCvarGuard(const TCHAR* Name)
		{
			Variable = IConsoleManager::Get().FindConsoleVariable(Name);
			if (Variable)
			{
				Old = Variable->GetString();
			}
		}

		~FWaterCvarGuard()
		{
			if (Variable)
			{
				Variable->Set(*Old);
			}
		}

		bool Set(const TCHAR* Value) const
		{
			if (!Variable)
			{
				return false;
			}
			Variable->Set(Value);
			return true;
		}

		bool Found() const { return Variable != nullptr; }

	private:
		IConsoleVariable* Variable = nullptr;
		FString Old;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwWaterLookTest, "MorrowindUE.World.WaterLook", MW_TEST_FLAGS)

bool FMwWaterLookTest::RunTest(const FString& Parameters)
{
	// The switch of the preset: the remaster looks at the water, classic keeps the water of step 35.
	TestEqual(TEXT("the remaster has the water look"), MwGfx::ForPreset(TEXT("remaster")).bWater, true);
	TestEqual(TEXT("classic has no water look"), MwGfx::ForPreset(TEXT("classic")).bWater, false);
	TestEqual(TEXT("an empty preset has no water look"), MwGfx::ForPreset(TEXT("")).bWater, false);

	// mw.gfx.water overrides the preset alone, like every other switch of the graphics.
	FWaterCvarGuard Preset(TEXT("mw.gfx.preset"));
	FWaterCvarGuard Water(TEXT("mw.gfx.water"));
	if (!Preset.Found() || !Water.Found())
	{
		AddError(TEXT("the mw.gfx preset or water cvar is not registered"));
		return false;
	}
	if (!Preset.Set(TEXT("remaster")) || !Water.Set(TEXT("0")))
	{
		AddError(TEXT("the mw.gfx cvars could not be set"));
		return false;
	}
	TestEqual(TEXT("mw.gfx.water 0 turns the water look off in the remaster"), MwGfx::Current().bWater, false);
	if (!Water.Set(TEXT("1")))
	{
		AddError(TEXT("the mw.gfx water cvar could not be set"));
		return false;
	}
	TestEqual(TEXT("mw.gfx.water 1 turns it on again"), MwGfx::Current().bWater, true);
	if (!Preset.Set(TEXT("classic")) || !Water.Set(TEXT("-1")))
	{
		AddError(TEXT("the mw.gfx cvars could not be set"));
		return false;
	}
	TestEqual(TEXT("classic keeps no water look even with the preset cvar at -1"), MwGfx::Current().bWater, false);

	// The amplitude of the waves: the calm value at no wind, the storm value at a full wind, in between a straight
	// line, and never more than 3 times the amplitude the map baked.
	TestEqual(TEXT("no wind gives the calm waves"), FMwWaterLook::WaveFactor(0.f, 0.6f, 1.8f), 0.6f);
	TestEqual(TEXT("a full wind gives the storm waves"), FMwWaterLook::WaveFactor(1.f, 0.6f, 1.8f), 1.8f);
	TestEqual(TEXT("half a wind is half way"), FMwWaterLook::WaveFactor(0.5f, 0.6f, 1.8f), 1.2f);
	TestEqual(TEXT("a wind over 1 keeps the linear growth up to the clamp"), FMwWaterLook::WaveFactor(2.f, 0.6f, 1.8f), 3.f);
	TestEqual(TEXT("the factor never goes above 3"), FMwWaterLook::WaveFactor(1.f, 2.9f, 4.f), 3.f);
	TestEqual(TEXT("a calm of 0 has no waves without wind"), FMwWaterLook::WaveFactor(0.f, 0.f, 1.8f), 0.f);

	// The underwater view of runtime step 37 W5: -1 leaves what the map baked, any other number is the value itself.
	TestEqual(TEXT("-1 keeps the baked fog"), FMwWaterLook::UnderwaterFog(-1.f, 0.0002f), 0.0002f);
	TestEqual(TEXT("a number is the fog of the run"), FMwWaterLook::UnderwaterFog(0.0015f, 0.0002f), 0.0015f);
	TestEqual(TEXT("0 is no fog at all"), FMwWaterLook::UnderwaterFog(0.f, 0.0002f), 0.f);
	// The tint of the absorption: the alpha of the vector is not a colour and stays.
	const FLinearColor Baked(25.0, 5.0, 2.0, 7500.0);
	TestEqual(TEXT("-1 keeps the baked absorption"), FMwWaterLook::UnderwaterAbsorption(Baked, -1.f), Baked);
	TestEqual(TEXT("1 changes nothing"), FMwWaterLook::UnderwaterAbsorption(Baked, 1.f), Baked);
	TestEqual(TEXT("0.5 halves the colour and keeps the alpha"), FMwWaterLook::UnderwaterAbsorption(Baked, 0.5f),
		FLinearColor(12.5, 2.5, 1.0, 7500.0));
	TestEqual(TEXT("0 makes the water colourless to the fog"), FMwWaterLook::UnderwaterAbsorption(Baked, 0.f),
		FLinearColor(0.0, 0.0, 0.0, 7500.0));
	// The weight of the distortion blendable: only when the preset has the water and the camera is under it.
	// runtime step 37 W5b: the strength of the distortion material; -1 keeps what the material baked.
	TestEqual(TEXT("-1 keeps the strength of the material"), FMwWaterLook::UnderwaterDistortStrength(-1.f, 0.003f), 0.003f);
	TestEqual(TEXT("the cvar is the strength of the run"), FMwWaterLook::UnderwaterDistortStrength(0.006f, 0.003f), 0.006f);
	TestEqual(TEXT("0 turns the shimmer off"), FMwWaterLook::UnderwaterDistortStrength(0.f, 0.003f), 0.f);
	TestEqual(TEXT("under water of the remaster"), MwDistortWeight(true, true), 1.f);
	TestEqual(TEXT("above the water of the remaster"), MwDistortWeight(true, false), 0.f);
	TestEqual(TEXT("classic has no distortion even under water"), MwDistortWeight(false, true), 0.f);
	return true;
}
