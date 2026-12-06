#include "Data/MwSkyRules.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwSkyRulesTest, "MorrowindUE.Data.SkyRules", MW_TEST_FLAGS)

namespace
{
	constexpr double SkyRulesTol = 1e-9;

	// The fixture names the mesh kind as a string.
	MwSkyRules::EMesh SkyRulesMeshKind(const FString& Name)
	{
		if (Name == TEXT("atmosphere"))
		{
			return MwSkyRules::EMesh::Atmosphere;
		}
		if (Name == TEXT("clouds"))
		{
			return MwSkyRules::EMesh::Clouds;
		}
		return MwSkyRules::EMesh::Stars;
	}
}

bool FMwSkyRulesTest::RunTest(const FString&)
{
	const TSharedPtr<FJsonObject> Json = MwTest::LoadJson(TEXT("sky_rules.json"));
	if (!TestNotNull(TEXT("sky_rules.json"), Json.Get()))
	{
		return false;
	}

	TestEqual(TEXT("body distance"), MwSkyRules::BodyDistance, 1000.0, SkyRulesTol);
	TestEqual(TEXT("body size"), MwSkyRules::BodySize, 450.0, SkyRulesTol);

	const TArray<TSharedPtr<FJsonValue>>& VertexAlpha = Json->GetArrayField(TEXT("vertex_alpha"));
	if (!TestTrue(TEXT("vertex_alpha not empty"), VertexAlpha.Num() > 0))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : VertexAlpha)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const FString Kind = Case->GetStringField(TEXT("kind"));
		const int32 Index = Case->GetIntegerField(TEXT("index"));
		if (!TestTrue(Kind + TEXT(" kind"), Kind == TEXT("atmosphere") || Kind == TEXT("clouds") || Kind == TEXT("stars")))
		{
			continue;
		}
		TOptional<double> OriginalRed;
		if (Case->HasField(TEXT("original_red")))
		{
			OriginalRed = Case->GetNumberField(TEXT("original_red"));
		}
		const FString Name = FString::Printf(TEXT("vertex alpha %s %d"), *Kind, Index);
		TestEqual(Name, MwSkyRules::VertexAlpha(SkyRulesMeshKind(Kind), Index, OriginalRed), Case->GetNumberField(TEXT("alpha")), SkyRulesTol);
	}

	const TArray<TSharedPtr<FJsonValue>>& MoonTextures = Json->GetArrayField(TEXT("moon_textures"));
	if (!TestTrue(TEXT("moon_textures not empty"), MoonTextures.Num() > 0))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : MoonTextures)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const FString Moon = Case->GetStringField(TEXT("moon"));
		const int32 Phase = Case->GetIntegerField(TEXT("phase"));
		const FString Name = FString::Printf(TEXT("moon texture %s %d"), *Moon, Phase);
		TestEqual(Name, MwSkyRules::MoonTexture(Moon, Phase), Case->GetStringField(TEXT("texture")));
	}

	const TArray<TSharedPtr<FJsonValue>>& BadTextures = Json->GetArrayField(TEXT("bad_moon_textures"));
	if (!TestTrue(TEXT("bad_moon_textures not empty"), BadTextures.Num() > 0))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : BadTextures)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const FString Moon = Case->GetStringField(TEXT("moon"));
		const int32 Phase = Case->GetIntegerField(TEXT("phase"));
		const FString Name = FString::Printf(TEXT("bad moon texture %s %d"), *Moon, Phase);
		TestEqual(Name, MwSkyRules::MoonTexture(Moon, Phase), FString(TEXT("")));
	}

	const TArray<TSharedPtr<FJsonValue>>& MoonCircles = Json->GetArrayField(TEXT("moon_circles"));
	if (!TestTrue(TEXT("moon_circles not empty"), MoonCircles.Num() > 0))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : MoonCircles)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const FString Moon = Case->GetStringField(TEXT("moon"));
		TestEqual(TEXT("moon circle ") + Moon, MwSkyRules::MoonCircleTexture(Moon), Case->GetStringField(TEXT("texture")));
	}

	const TArray<TSharedPtr<FJsonValue>>& MoonDirections = Json->GetArrayField(TEXT("moon_directions"));
	if (!TestTrue(TEXT("moon_directions not empty"), MoonDirections.Num() > 0))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : MoonDirections)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const double Angle = Case->GetNumberField(TEXT("angle"));
		const double Offset = Case->GetNumberField(TEXT("axis_offset"));
		const FVector Expected = MwTest::Vec(Case->GetArrayField(TEXT("direction")));
		const FVector3d Actual = MwSkyRules::MoonDirection(Angle, Offset);
		const FString Name = FString::Printf(TEXT("moon direction %g %g"), Angle, Offset);
		TestEqual(Name + TEXT(" x"), Actual.X, Expected.X, SkyRulesTol);
		TestEqual(Name + TEXT(" y"), Actual.Y, Expected.Y, SkyRulesTol);
		TestEqual(Name + TEXT(" z"), Actual.Z, Expected.Z, SkyRulesTol);
	}

	const TArray<TSharedPtr<FJsonValue>>& MoonSizes = Json->GetArrayField(TEXT("moon_sizes"));
	if (!TestTrue(TEXT("moon_sizes not empty"), MoonSizes.Num() > 0))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : MoonSizes)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const double Setting = Case->GetNumberField(TEXT("setting"));
		TestEqual(FString::Printf(TEXT("moon size %g"), Setting), MwSkyRules::MoonSize(Setting), Case->GetNumberField(TEXT("size")), SkyRulesTol);
	}

	const TArray<TSharedPtr<FJsonValue>>& AngularSizes = Json->GetArrayField(TEXT("angular_sizes"));
	if (!TestTrue(TEXT("angular_sizes not empty"), AngularSizes.Num() > 0))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : AngularSizes)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const double Size = Case->GetNumberField(TEXT("size"));
		TestEqual(FString::Printf(TEXT("angular size %g"), Size), MwSkyRules::BodyAngularSizeDeg(Size), Case->GetNumberField(TEXT("degrees")), SkyRulesTol);
	}

	const TArray<TSharedPtr<FJsonValue>>& CloudScrolls = Json->GetArrayField(TEXT("cloud_scrolls"));
	if (!TestTrue(TEXT("cloud_scrolls not empty"), CloudScrolls.Num() > 0))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : CloudScrolls)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const double Timer = Case->GetNumberField(TEXT("timer"));
		const double RealSeconds = Case->GetNumberField(TEXT("real_seconds"));
		const double CloudSpeed = Case->GetNumberField(TEXT("cloud_speed"));
		const FString Name = FString::Printf(TEXT("cloud scroll %g %g %g"), Timer, RealSeconds, CloudSpeed);
		TestEqual(Name, MwSkyRules::CloudScroll(Timer, RealSeconds, CloudSpeed), Case->GetNumberField(TEXT("value")), SkyRulesTol);
	}

	const TArray<TSharedPtr<FJsonValue>>& StarsRolls = Json->GetArrayField(TEXT("stars_rolls"));
	if (!TestTrue(TEXT("stars_rolls not empty"), StarsRolls.Num() > 0))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : StarsRolls)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const double Roll = Case->GetNumberField(TEXT("roll"));
		const double RealSeconds = Case->GetNumberField(TEXT("real_seconds"));
		const double Timescale = Case->GetNumberField(TEXT("timescale"));
		const FString Name = FString::Printf(TEXT("stars roll %g %g %g"), Roll, RealSeconds, Timescale);
		TestEqual(Name, MwSkyRules::StarsRoll(Roll, RealSeconds, Timescale), Case->GetNumberField(TEXT("value")), SkyRulesTol);
	}

	const TArray<TSharedPtr<FJsonValue>>& CloudColors = Json->GetArrayField(TEXT("cloud_colors"));
	if (!TestTrue(TEXT("cloud_colors not empty"), CloudColors.Num() > 0))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : CloudColors)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const FVector Fog = MwTest::Vec(Case->GetArrayField(TEXT("fog")));
		const FVector Expected = MwTest::Vec(Case->GetArrayField(TEXT("color")));
		const FVector3d Actual = MwSkyRules::CloudColor(Fog);
		const FString Name = FString::Printf(TEXT("cloud color %g %g %g"), Fog.X, Fog.Y, Fog.Z);
		TestEqual(Name + TEXT(" r"), Actual.X, Expected.X, SkyRulesTol);
		TestEqual(Name + TEXT(" g"), Actual.Y, Expected.Y, SkyRulesTol);
		TestEqual(Name + TEXT(" b"), Actual.Z, Expected.Z, SkyRulesTol);
	}

	return true;
}
