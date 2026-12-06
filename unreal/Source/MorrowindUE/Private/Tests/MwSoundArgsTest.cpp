#include "Data/MwSoundArgs.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwSoundArgsTest, "MorrowindUE.Data.SoundArgs", MW_TEST_FLAGS)

namespace
{
	// Values the output variables keep when a call is rejected.
	constexpr double SoundArgsMarkerVolume = -99.0;
	const FString SoundArgsMarkerId = TEXT("marker");

	void SoundArgsVolume(FAutomationTestBase& T, const FString& Arg, double Expected)
	{
		double Volume = SoundArgsMarkerVolume;
		if (!T.TestTrue(TEXT("volume ") + Arg + TEXT(" accepted"), MwSoundArgs::Volume(Arg, Volume)))
		{
			return;
		}
		T.TestEqual(TEXT("volume ") + Arg + TEXT(" value"), Volume, Expected, 1e-9);
	}

	void SoundArgsVolumeRejected(FAutomationTestBase& T, const FString& Arg)
	{
		double Volume = SoundArgsMarkerVolume;
		T.TestFalse(TEXT("volume ") + Arg + TEXT(" rejected"), MwSoundArgs::Volume(Arg, Volume));
		T.TestEqual(TEXT("volume ") + Arg + TEXT(" keeps the value"), Volume, SoundArgsMarkerVolume, 1e-9);
	}

	void SoundArgsSound(FAutomationTestBase& T, const TArray<FString>& Args, const FString& ExpectedId, double ExpectedVolume)
	{
		const FString What = TEXT("sound ") + FString::Join(Args, TEXT(" "));
		FString Id = SoundArgsMarkerId;
		double Volume = SoundArgsMarkerVolume;
		if (!T.TestTrue(What + TEXT(" accepted"), MwSoundArgs::Sound(Args, Id, Volume)))
		{
			return;
		}
		T.TestEqual(What + TEXT(" id"), Id, ExpectedId);
		T.TestEqual(What + TEXT(" volume"), Volume, ExpectedVolume, 1e-9);
	}

	void SoundArgsSoundRejected(FAutomationTestBase& T, const TArray<FString>& Args)
	{
		const FString What = TEXT("sound ") + FString::Join(Args, TEXT(" "));
		FString Id = SoundArgsMarkerId;
		double Volume = SoundArgsMarkerVolume;
		T.TestFalse(What + TEXT(" rejected"), MwSoundArgs::Sound(Args, Id, Volume));
		T.TestEqual(What + TEXT(" keeps the id"), Id, SoundArgsMarkerId);
		T.TestEqual(What + TEXT(" keeps the volume"), Volume, SoundArgsMarkerVolume, 1e-9);
	}
}

bool FMwSoundArgsTest::RunTest(const FString&)
{
	SoundArgsVolume(*this, TEXT("0"), 0.0);
	SoundArgsVolume(*this, TEXT("0.5"), 0.5);
	SoundArgsVolume(*this, TEXT(" 1 "), 1.0);
	SoundArgsVolumeRejected(*this, TEXT(""));
	SoundArgsVolumeRejected(*this, TEXT("abc"));
	SoundArgsVolumeRejected(*this, TEXT("1.5"));
	SoundArgsVolumeRejected(*this, TEXT("-0.1"));
	SoundArgsVolumeRejected(*this, TEXT("1x"));

	SoundArgsSound(*this, { TEXT("rain") }, TEXT("rain"), 1.0);
	SoundArgsSound(*this, { TEXT("Door"), TEXT("Latched"), TEXT("One"), TEXT("Open") }, TEXT("Door Latched One Open"), 1.0);
	SoundArgsSound(*this, { TEXT("\"Door"), TEXT("Latched\"") }, TEXT("Door Latched"), 1.0);
	SoundArgsSound(*this, { TEXT("rain"), TEXT("volume=0.25") }, TEXT("rain"), 0.25);
	SoundArgsSound(*this, { TEXT("rain"), TEXT("VOLUME=1") }, TEXT("rain"), 1.0);
	SoundArgsSound(*this, { TEXT("volume=0.5"), TEXT("rain") }, TEXT("volume=0.5 rain"), 1.0);

	SoundArgsSoundRejected(*this, {});
	SoundArgsSoundRejected(*this, { TEXT("volume=0.5") });
	SoundArgsSoundRejected(*this, { TEXT("rain"), TEXT("volume=2") });
	SoundArgsSoundRejected(*this, { TEXT("rain"), TEXT("volume=x") });
	SoundArgsSoundRejected(*this, { TEXT("  ") });

	return true;
}
