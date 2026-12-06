#include "Data/MwLight.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwLightTest, "MorrowindUE.Data.Light", MW_TEST_FLAGS)

bool FMwLightTest::RunTest(const FString&)
{
	const TSharedPtr<FJsonObject> Json = MwTest::LoadJson(TEXT("lights.json"));
	if (!TestNotNull(TEXT("lights.json"), Json.Get()))
	{
		return false;
	}
	TestEqual(TEXT("flicker bit"), MwLight::Flicker, 0x08u);
	TestEqual(TEXT("pulse slow bit"), MwLight::PulseSlow, 0x100u);
	for (const TSharedPtr<FJsonValue>& Value : Json->GetArrayField(TEXT("attenuation")))
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const FVector Expected = MwTest::Vec(Case->GetArrayField(TEXT("values")));
		const FVector3d Actual = MwLight::Attenuation(Case->GetNumberField(TEXT("radius")));
		const FString Name = FString::Printf(TEXT("attenuation r=%g"), Case->GetNumberField(TEXT("radius")));
		TestEqual(Name + TEXT(" c"), Actual.X, Expected.X, 1e-9);
		TestEqual(Name + TEXT(" l"), Actual.Y, Expected.Y, 1e-9);
		TestEqual(Name + TEXT(" q"), Actual.Z, Expected.Z, 1e-9);
	}
	for (const TSharedPtr<FJsonValue>& Value : Json->GetArrayField(TEXT("intensity")))
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const double Radius = Case->GetNumberField(TEXT("radius"));
		const double Distance = Case->GetNumberField(TEXT("distance"));
		TestEqual(FString::Printf(TEXT("intensity r=%g d=%g"), Radius, Distance), MwLight::IntensityAt(Radius, Distance),
		          Case->GetNumberField(TEXT("value")), 1e-9);
	}
	for (const TSharedPtr<FJsonValue>& Value : Json->GetArrayField(TEXT("brightness")))
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const double Time = Case->GetNumberField(TEXT("time"));
		const double Phase = Case->GetNumberField(TEXT("phase"));
		const double Actual = MwLight::Brightness(static_cast<uint32>(Case->GetNumberField(TEXT("flags"))), Time, Phase);
		TestEqual(FString::Printf(TEXT("%s phase=%g t=%g"), *Case->GetStringField(TEXT("name")), Phase, Time), Actual,
		          Case->GetNumberField(TEXT("value")), 1e-6);
		TestTrue(TEXT("brightness range"), Actual >= 0.0 && Actual <= MwLight::MaxBrightness);
	}
	// Incremental stepping through increasing times gives exactly the replay values.
	for (const uint32 Bit : {MwLight::Flicker, MwLight::FlickerSlow, MwLight::Pulse, MwLight::PulseSlow})
	{
		MwLight::FFlicker Stepper(Bit, 0.4);
		for (const double Time : {0.0, 0.01, 0.07, 0.5, 0.51, 1.3, 2.0, 2.0, 7.9, 30.0, 100.0})
		{
			TestEqual(FString::Printf(TEXT("incremental bit=%u t=%g"), Bit, Time), Stepper.Advance(Time), MwLight::Brightness(Bit, Time, 0.4), 0.0);
		}
		TestEqual(TEXT("time never runs backwards"), Stepper.Advance(1.0), MwLight::Brightness(Bit, 100.0, 0.4), 0.0);
	}

	// The UE curve Intensity * (1 - (d / cutoff)^2)^Exponent fitted to IntensityAt. Expected values: an
	// independent Python least-squares fit on the same 16 points and exponent grid.
	const MwLight::FFalloffFit Fit = MwLight::FitFalloff(256.0);
	TestEqual(TEXT("fit exponent"), Fit.Exponent, 3.875, 1e-9);
	TestEqual(TEXT("fit intensity"), Fit.Intensity, 0.9747378, 1e-6);
	TestEqual(TEXT("fit error"), Fit.Error, 0.0858614, 1e-6);
	for (const double Exponent : {2.0, 8.0, Fit.Exponent - 0.025, Fit.Exponent + 0.025})
	{
		TestTrue(FString::Printf(TEXT("fit beats exponent %g"), Exponent), Fit.Error <= MwLight::FalloffFor(256.0, Exponent).Error);
	}
	for (const double Radius : {16.0, 1024.0})
	{
		// The OpenMW curve depends on distance / radius only, so the fit does too.
		const MwLight::FFalloffFit Other = MwLight::FitFalloff(Radius);
		TestEqual(FString::Printf(TEXT("fit exponent r=%g"), Radius), Other.Exponent, Fit.Exponent, 1e-9);
		TestEqual(FString::Printf(TEXT("fit intensity r=%g"), Radius), Other.Intensity, Fit.Intensity, 1e-9);
	}
	TestEqual(TEXT("zero radius gives no light"), MwLight::FitFalloff(0.0).Intensity, 0.0);

	// Flicker phase per reference of a cell: stable, in [0, 1), different for different references, and for the
	// same ref number in different cells (FRMR numbers repeat across cells).
	const double Phase = MwLight::PhaseOf(TEXT("0,0"), TEXT("8"));
	TestTrue(TEXT("phase range"), Phase >= 0.0 && Phase < 1.0);
	TestEqual(TEXT("phase stable"), MwLight::PhaseOf(TEXT("0,0"), TEXT("8")), Phase);
	TestNotEqual(TEXT("phases differ by ref"), MwLight::PhaseOf(TEXT("0,0"), TEXT("1")), Phase);
	TestNotEqual(TEXT("phases differ by cell"), MwLight::PhaseOf(TEXT("1,0"), TEXT("8")), Phase);
	TestNotEqual(TEXT("phases differ by interior"), MwLight::PhaseOf(TEXT("interior/a.cell.json"), TEXT("8")), Phase);

	// The shadow policy: the Max lights nearest to the pawn, nearest first; equal distances by index; Max < 0 all.
	const TArray<FVector> Lights = {FVector(500, 0, 0), FVector(0, 100, 0), FVector(0, 0, -300), FVector(-100, 0, 0), FVector(0, 0, 1000)};
	TestEqual(TEXT("nearest 3"), MwLight::NearestLights(Lights, FVector::ZeroVector, 3), TArray<int32>({1, 3, 2}));
	TestEqual(TEXT("nearest 0"), MwLight::NearestLights(Lights, FVector::ZeroVector, 0), TArray<int32>());
	TestEqual(TEXT("more than there are"), MwLight::NearestLights(Lights, FVector::ZeroVector, 8), TArray<int32>({1, 3, 2, 0, 4}));
	TestEqual(TEXT("all"), MwLight::NearestLights(Lights, FVector::ZeroVector, -1), TArray<int32>({1, 3, 2, 0, 4}));
	TestEqual(TEXT("from elsewhere"), MwLight::NearestLights(Lights, FVector(0, 0, 900), 2), TArray<int32>({4, 1}));
	TestEqual(TEXT("none"), MwLight::NearestLights({}, FVector::ZeroVector, 8), TArray<int32>());
	return true;
}
