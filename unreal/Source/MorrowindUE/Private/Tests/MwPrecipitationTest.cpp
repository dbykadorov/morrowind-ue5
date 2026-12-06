#include "Data/MwEnvironment.h"
#include "Data/MwParticleSim.h"
#include "Data/MwPrecipitation.h"
#include "Data/MwRainSim.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

// The precipitation, wind and rain rules of OpenMW 0.48 (tools/tes3tool/weather.py, mwworld/weather.cpp and
// mwworld/sky.cpp), checked against numbers worked out by hand.

namespace
{
	const double PrecipTol = 1e-9;
	const float FloatTol = 1e-4f;

	void CheckVec3f(FAutomationTestBase& T, const FString& What, const FVector3f& Actual, double X, double Y, double Z)
	{
		T.TestEqual(What + TEXT(" x"), Actual.X, static_cast<float>(X), FloatTol);
		T.TestEqual(What + TEXT(" y"), Actual.Y, static_cast<float>(Y), FloatTol);
		T.TestEqual(What + TEXT(" z"), Actual.Z, static_cast<float>(Z), FloatTol);
	}

	// The attitude turned a vector into what it should.
	void CheckTurn(FAutomationTestBase& T, const FString& What, const FQuat4f& Q, const FVector3f& From, double X, double Y, double Z)
	{
		const FVector3f To = Q.RotateVector(From);
		CheckVec3f(T, What, To, X, Y, Z);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwPrecipitationTest, "MorrowindUE.Data.Precipitation", MW_TEST_FLAGS)

bool FMwPrecipitationTest::RunTest(const FString&)
{
	// The repository settings, the way Tests/MwWeatherTest.cpp reads them.
	FMwFallback Settings;
	const FString CfgPath = FPaths::Combine(MwTest::FixtureDir(), TEXT(".."), TEXT(".."), TEXT(".."), TEXT("config"), TEXT("fallback.cfg"));
	if (!TestTrue(TEXT("config/fallback.cfg"), MwFallback::Load(CfgPath, FString(), Settings)))
	{
		return false;
	}
	const TArray<MwWeather::FWeather> Table = MwWeather::TableOf(Settings);
	// The assumed fStromWindSpeed and Weather_Precip_Gravity of tests/test_weather.py.
	const double StormWindSpeed = 0.7;
	const double RainSpeed = 575.0;

	if (!TestEqual(TEXT("ten weathers"), Table.Num(), MwWeather::Count))
	{
		return false;
	}

	// The rain settings of the table (test_table_precipitation).
	TestEqual(TEXT("Rain rain_effect"), Table[4].bRainEffect, true);
	TestEqual(TEXT("Rain max_raindrops"), Table[4].RainMaxRaindrops, 400.0, PrecipTol);
	TestEqual(TEXT("Rain entrance_speed"), Table[4].RainEntranceSpeed, 6.0, PrecipTol);
	TestEqual(TEXT("Rain threshold"), Table[4].RainThreshold, 0.55, PrecipTol);
	TestEqual(TEXT("Rain diameter"), Table[4].RainDiameter, 500.0, PrecipTol);
	TestEqual(TEXT("Rain min_height"), Table[4].RainMinHeight, 250.0, PrecipTol);
	TestEqual(TEXT("Rain max_height"), Table[4].RainMaxHeight, 750.0, PrecipTol);
	TestEqual(TEXT("Clear rain_effect"), Table[0].bRainEffect, false);
	TestEqual(TEXT("Clear particle_effect"), Table[0].ParticleEffect, FString());
	TestEqual(TEXT("Ashstorm particle_effect"), Table[6].ParticleEffect, FString(TEXT("meshes\\ashcloud.nif")));
	TestEqual(TEXT("Blight particle_effect"), Table[7].ParticleEffect, FString(TEXT("meshes\\blightcloud.nif")));
	TestEqual(TEXT("Snow particle_effect"), Table[8].ParticleEffect, FString(TEXT("meshes\\snow.nif")));
	TestEqual(TEXT("Blizzard particle_effect"), Table[9].ParticleEffect, FString(TEXT("meshes\\blizzard.nif")));
	for (int32 I = 0; I < 6; ++I)
	{
		TestEqual(FString::Printf(TEXT("weather %d particle_effect"), I), Table[I].ParticleEffect, FString());
	}

	// precipitation: only a wind above 0.7 is a storm (test_precipitation). Ashstorm (0.82) and Blight
	// (0.93) are storms too, next to the blizzard's 0.9.
	const MwPrecipitation::FResult Rain = MwPrecipitation::Of(Table, 4, RainSpeed, StormWindSpeed);
	TestEqual(TEXT("Rain is_storm"), Rain.bIsStorm, false);
	TestEqual(TEXT("Thunderstorm is_storm"), MwPrecipitation::Of(Table, 5, RainSpeed, StormWindSpeed).bIsStorm, false);
	TestEqual(TEXT("Ashstorm is_storm"), MwPrecipitation::Of(Table, 6, RainSpeed, StormWindSpeed).bIsStorm, true);
	TestEqual(TEXT("Blight is_storm"), MwPrecipitation::Of(Table, 7, RainSpeed, StormWindSpeed).bIsStorm, true);
	TestEqual(TEXT("Snow is_storm"), MwPrecipitation::Of(Table, 8, RainSpeed, StormWindSpeed).bIsStorm, false);
	TestEqual(TEXT("Blizzard is_storm"), MwPrecipitation::Of(Table, 9, RainSpeed, StormWindSpeed).bIsStorm, true);
	TestEqual(TEXT("Rain alpha"), Rain.Alpha, 1.0, PrecipTol);
	TestEqual(TEXT("Rain rain_speed"), Rain.RainSpeed, 575.0, PrecipTol);
	TestEqual(TEXT("Rain max_raindrops"), Rain.RainMaxRaindrops, 400.0, PrecipTol);
	TestEqual(TEXT("Rain entrance_speed"), Rain.RainEntranceSpeed, 6.0, PrecipTol);
	TestEqual(TEXT("Rain particle_effect"), Rain.ParticleEffect, FString());
	TestEqual(TEXT("Rain rain_effect"), Rain.bRainEffect, true);
	TestEqual(TEXT("Ashstorm particle_effect"), MwPrecipitation::Of(Table, 6, RainSpeed, StormWindSpeed).ParticleEffect,
		FString(TEXT("meshes\\ashcloud.nif")));
	TestEqual(TEXT("Ashstorm rain_effect"), MwPrecipitation::Of(Table, 6, RainSpeed, StormWindSpeed).bRainEffect, false);

	// precipitation_transition: Rain's threshold is 0.55 (test_precipitation_transition). Below it Clear still
	// shows and fades as 1 - factor / 0.55; at and above it Rain fades in as (factor - 0.55) / 0.45.
	struct FStep
	{
		double Factor;
		double Alpha;
		bool bRain;
	};
	const FStep Steps[] = {{0.0, 1.0, false}, {0.3, 1.0 - 0.3 / 0.55, false}, {0.55, 0.0, true}, {0.8, (0.8 - 0.55) / 0.45, true}, {1.0, 1.0, true}};
	for (const FStep& S : Steps)
	{
		const MwPrecipitation::FResult R = MwPrecipitation::TransitionOf(Table, 0, 4, S.Factor, RainSpeed, StormWindSpeed);
		TestEqual(FString::Printf(TEXT("clear->rain f=%g alpha"), S.Factor), R.Alpha, S.Alpha, PrecipTol);
		TestEqual(FString::Printf(TEXT("clear->rain f=%g rain_effect"), S.Factor), R.bRainEffect, S.bRain);
	}
	// A weather with no threshold fades as if it were 0.5.
	TArray<MwWeather::FWeather> NoThreshold = Table;
	NoThreshold[4].RainThreshold = 0.0;
	TestEqual(TEXT("no threshold f=0.25 alpha"), MwPrecipitation::TransitionOf(NoThreshold, 0, 4, 0.25, RainSpeed, StormWindSpeed).Alpha, 0.5, PrecipTol);
	TestEqual(TEXT("no threshold f=0.25 rain_effect"), MwPrecipitation::TransitionOf(NoThreshold, 0, 4, 0.25, RainSpeed, StormWindSpeed).bRainEffect, false);
	TestEqual(TEXT("no threshold f=0.5 rain_effect"), MwPrecipitation::TransitionOf(NoThreshold, 0, 4, 0.5, RainSpeed, StormWindSpeed).bRainEffect, true);

	// state_result: no transition answers Of, a running one answers TransitionOf with 1 - Factor.
	MwWeather::FState State;
	State.Current = 4;
	State.Next = MwWeather::None;
	const MwPrecipitation::FResult Still = MwPrecipitation::StateOf(Table, State, RainSpeed, StormWindSpeed);
	TestEqual(TEXT("state without a transition rain_effect"), Still.bRainEffect, true);
	TestEqual(TEXT("state without a transition alpha"), Still.Alpha, 1.0, PrecipTol);
	State.Current = 0;
	State.Next = 4;
	State.Factor = 0.45; // the transition factor is 1 - 0.45 = 0.55, right at Rain's threshold
	const MwPrecipitation::FResult Going = MwPrecipitation::StateOf(Table, State, RainSpeed, StormWindSpeed);
	TestEqual(TEXT("state mid transition alpha"), Going.Alpha, 0.0, PrecipTol);
	TestEqual(TEXT("state mid transition rain_effect"), Going.bRainEffect, true);

	// rain_rate and rain_range (test_rain_rate_and_range), on the rain numbers of the table: 400 drops at 6
	// per second, a 500 wide box over 250..750.
	TestEqual(TEXT("rate 400/6"), MwPrecipitation::RainRate(400.0, 6.0), 1333.333333333, 1e-9 * 1333.333333333);
	TestEqual(TEXT("rate 600/8"), MwPrecipitation::RainRate(600.0, 8.0), 1500.0, PrecipTol);
	CheckVec3f(*this, TEXT("range 500 250 750"), MwPrecipitation::RainRange(500.0, 250.0, 750.0), 500.0, 500.0, 500.0);

	// rain_velocity (test_rain_velocity).
	FVector3f Velocity;
	float Angle;
	MwPrecipitation::RainVelocity(0.0, 575.0, Velocity, Angle);
	TestEqual(TEXT("still angle"), Angle, 0.0f, FloatTol);
	CheckVec3f(*this, TEXT("still velocity"), Velocity, 0.0, 0.0, -575.0);
	MwPrecipitation::RainVelocity(50.0, 575.0, Velocity, Angle);
	TestEqual(TEXT("windy angle"), Angle, static_cast<float>(-UE_DOUBLE_PI / 4.0), 1e-6f);
	CheckVec3f(*this, TEXT("windy velocity"), Velocity, 0.0, -406.5864, -813.1728);

	// particle_alpha (test_particle_alpha).
	TestEqual(TEXT("rain alpha"), MwPrecipitation::ParticleAlpha(0.5, true), 0.3, PrecipTol);
	TestEqual(TEXT("storm alpha"), MwPrecipitation::ParticleAlpha(0.5, false), 0.5, PrecipTol);

	// wrap_around (test_wrap_around): 6 goes past the half 5 to -4, -6 comes back to 4.
	CheckVec3f(*this, TEXT("wrap 4 -4 0"), MwPrecipitation::WrapAround(FVector3f(4.0f, -4.0f, 0.0f), FVector3f(10.0f, 10.0f, 10.0f)), 4.0, -4.0, 0.0);
	CheckVec3f(*this, TEXT("wrap 6 0 0"), MwPrecipitation::WrapAround(FVector3f(6.0f, 0.0f, 0.0f), FVector3f(10.0f, 10.0f, 10.0f)), -4.0, 0.0, 0.0);
	CheckVec3f(*this, TEXT("wrap -6 0 0"), MwPrecipitation::WrapAround(FVector3f(-6.0f, 0.0f, 0.0f), FVector3f(10.0f, 10.0f, 10.0f)), 4.0, 0.0, 0.0);

	// storm_direction (test_storm_direction).
	CheckVec3f(*this, TEXT("ash south of the mountain"), MwPrecipitation::StormDirection(FString(TEXT("meshes\\ashcloud.nif")), 25000.0, 0.0), 0.0, -1.0, 0.0);
	CheckVec3f(*this, TEXT("blight north of the mountain"), MwPrecipitation::StormDirection(FString(TEXT("meshes\\blightcloud.nif")), 25000.0, 140000.0), 0.0, 1.0, 0.0);
	CheckVec3f(*this, TEXT("at the mountain"), MwPrecipitation::StormDirection(FString(TEXT("meshes\\ashcloud.nif")), 25000.0, 70000.0), 0.0, 0.0, 0.0);
	CheckVec3f(*this, TEXT("snow direction"), MwPrecipitation::StormDirection(FString(TEXT("meshes\\snow.nif")), 0.0, 0.0), 0.0, 1.0, 0.0);
	CheckVec3f(*this, TEXT("no effect direction"), MwPrecipitation::StormDirection(FString(), 12345.0, 6789.0), 0.0, 1.0, 0.0);
	// The name is compared without regard to case.
	CheckVec3f(*this, TEXT("upper case ash"), MwPrecipitation::StormDirection(FString(TEXT("Meshes\\AshCloud.NIF")), 25000.0, 0.0), 0.0, -1.0, 0.0);

	// wind (test_wind).
	TestEqual(TEXT("target 0.5"), MwPrecipitation::WindTarget(0.5), 4.0, PrecipTol);
	TestEqual(TEXT("target 10"), MwPrecipitation::WindTarget(10.0), 70.0, PrecipTol);
	// A wind of 0.5 aims at 4; a step from 0 starts at that target.
	TestEqual(TEXT("step from 0 roll 0.5"), MwPrecipitation::WindStep(0.5, false, 0.0, 0.5), 4.0, PrecipTol);
	TestEqual(TEXT("step from 0 roll 1"), MwPrecipitation::WindStep(0.5, false, 0.0, 1.0), 6.0, PrecipTol);
	// Rain halves the change: (1 - 0.5) * 0.5 * 4 + 4 = 5.
	TestEqual(TEXT("step with rain"), MwPrecipitation::WindStep(0.5, true, 4.0, 1.0), 5.0, PrecipTol);
	// 9.9 is not below twice the target of 4, so the current speed is kept.
	TestEqual(TEXT("step out of range"), MwPrecipitation::WindStep(0.5, false, 7.9, 1.0), 7.9, PrecipTol);

	// storm_attitude: the shortest turn from (0,1,0), or from (-1,0,0) for a blizzard.
	CheckTurn(*this, TEXT("turn north to south"), MwPrecipitation::StormAttitude(false, FVector3f(0.0f, -1.0f, 0.0f)),
		FVector3f(0.0f, 1.0f, 0.0f), 0.0, -1.0, 0.0);
	CheckTurn(*this, TEXT("blizzard turn west to north"), MwPrecipitation::StormAttitude(true, FVector3f(0.0f, 1.0f, 0.0f)),
		FVector3f(-1.0f, 0.0f, 0.0f), 0.0, 1.0, 0.0);
	CheckTurn(*this, TEXT("turn north to east"), MwPrecipitation::StormAttitude(false, FVector3f(1.0f, 0.0f, 0.0f)),
		FVector3f(0.0f, 1.0f, 0.0f), 1.0, 0.0, 0.0);
	TestTrue(TEXT("a zero direction is the identity"), MwPrecipitation::StormAttitude(false, FVector3f::ZeroVector).IsIdentity());

	// FMwEnvironment: the wind of the weather.
	FMwEnvironment Env;
	Env.bReady = true;
	Env.Table = Table;
	Env.RainSpeed = RainSpeed;
	Env.StormWindSpeed = StormWindSpeed;
	Env.Random = FRandomStream(97531u);
	Env.Weather = MwWeather::FState();
	Env.Weather.Current = 4; // Rain
	const MwPrecipitation::FResult EnvRain = Env.Precipitation();
	TestEqual(TEXT("environment rain_effect"), EnvRain.bRainEffect, true);
	TestEqual(TEXT("environment rain_max_raindrops"), EnvRain.RainMaxRaindrops, 400.0, PrecipTol);
	TestEqual(TEXT("environment is_storm"), EnvRain.bIsStorm, false);
	// Indoors there is no wind at all.
	TestEqual(TEXT("interior wind"), Env.StepWind(false), 0.0, PrecipTol);
	TestEqual(TEXT("interior wind_speed"), Env.WindSpeed, 0.0, PrecipTol);
	TestEqual(TEXT("interior current_wind"), Env.CurrentWindSpeed, 0.0, PrecipTol);
	TestEqual(TEXT("interior next_wind"), Env.NextWindSpeed, 0.0, PrecipTol);
	// Rain's wind is 0.35: the target is 2.8, and a step from 0 starts at it and stays in half to twice the target.
	const double First = Env.StepWind(true);
	TestTrue(TEXT("exterior wind within 1.4..5.6"), First > 1.4 && First < 5.6);
	TestEqual(TEXT("exterior wind is the wind speed"), Env.WindSpeed, First, PrecipTol);
	TestEqual(TEXT("exterior current wind is the wind speed"), Env.CurrentWindSpeed, First, PrecipTol);
	TestEqual(TEXT("no transition clears the next wind"), Env.NextWindSpeed, 0.0, PrecipTol);
	Env.AddWeatherTransition(0);
	TestEqual(TEXT("a transition was started"), Env.Weather.Next, 0);
	const double Second = Env.StepWind(true);
	// Factor 1 at the start of a transition: the blend is the wind of the current weather.
	TestEqual(TEXT("transition wind is the current wind"), Second, Env.CurrentWindSpeed, PrecipTol);
	TestTrue(TEXT("transition wind within 1.4..5.6"), Second > 1.4 && Second < 5.6);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwRainSimTest, "MorrowindUE.Data.RainSim", MW_TEST_FLAGS)

bool FMwRainSimTest::RunTest(const FString&)
{
	FMwRainSim Sim;
	Sim.SetSeed(1u);
	const FVector3f Range(600.0f, 600.0f, 450.0f);
	const FVector3f Fall(0.0f, 0.0f, -575.0f);

	// 100 drops a second, five steps of 0.1 s: 50 born, none of them old enough to die.
	Sim.SetParams(100.0f, Range, Fall, 0.0f);
	int32 Born = 0;
	for (int32 I = 0; I < 5; ++I)
	{
		Sim.Step(0.1f, FVector3f::ZeroVector);
		Born += Sim.EmittedThisStep();
	}
	TestEqual(TEXT("drops born in 0.5 s"), Born, 50);
	TestEqual(TEXT("drops still live"), Sim.GetDrops().Num(), 50);
	bool bAllYoung = true;
	bool bInside = true;
	for (const FMwRainDrop& D : Sim.GetDrops())
	{
		if (D.Age >= 1.0f)
		{
			bAllYoung = false;
		}
		if (FMath::Abs(D.Position.X) > 300.0f || FMath::Abs(D.Position.Y) > 300.0f)
		{
			bInside = false;
		}
	}
	TestTrue(TEXT("every drop is younger than a second"), bAllYoung);
	TestTrue(TEXT("every drop is inside the box in x and y"), bInside);

	// A whole second at once: the drops that were already there and the ones born this step all reach their
	// lifetime, so none of them is left.
	Sim.SetParams(10.0f, Range, Fall, 0.0f);
	Sim.Step(1.0f, FVector3f::ZeroVector);
	TestEqual(TEXT("drops born in one capped step"), Sim.EmittedThisStep(), 2);
	TestEqual(TEXT("drops of age 1 or more are gone"), Sim.GetDrops().Num(), 0);

	// A drop of age 0.5 stepped by 0.5 reaches its lifetime and is removed.
	Sim.Reset();
	Sim.SetParams(0.0f, Range, Fall, 0.0f);
	FMwRainDrop Old;
	Old.Position = FVector3f::ZeroVector;
	Old.Age = 0.5f;
	Sim.AddDrop(Old);
	Sim.Step(0.5f, FVector3f::ZeroVector);
	TestEqual(TEXT("a drop of age 1.0 is removed"), Sim.GetDrops().Num(), 0);

	// The emit dt is capped at 0.2 s: one second at 100 drops a second emits 20, not 100.
	Sim.Reset();
	Sim.SetParams(100.0f, Range, Fall, 0.0f);
	Sim.Step(1.0f, FVector3f::ZeroVector);
	TestEqual(TEXT("the emit dt is capped"), Sim.EmittedThisStep(), 20);

	// The box follows the camera: a drop at 4 with the camera moving -2 in x is at 6 against the box and folds
	// back to -4 (fmod(6 + 5, 10) - 5 = 1 - 5).
	Sim.Reset();
	Sim.SetParams(0.0f, FVector3f(10.0f, 10.0f, 10.0f), FVector3f::ZeroVector, 0.0f);
	FMwRainDrop One;
	One.Position = FVector3f(4.0f, 0.0f, 0.0f);
	One.Velocity = FVector3f::ZeroVector;
	Sim.AddDrop(One);
	Sim.Step(0.1f, FVector3f(-2.0f, 0.0f, 0.0f));
	TestEqual(TEXT("the wrapped drop x"), Sim.GetDrops()[0].Position.X, -4.0f, FloatTol);

	// The counter keeps the fraction between the frames: 3 drops a second over ten steps of 0.1 s is 3.0 s of
	// births, and the float carry reaches 1.0 at the fourth, seventh and tenth step.
	Sim.Reset();
	Sim.SetParams(3.0f, FVector3f(10.0f, 10.0f, 10.0f), FVector3f::ZeroVector, 0.0f);
	Born = 0;
	for (int32 I = 0; I < 10; ++I)
	{
		Sim.Step(0.1f, FVector3f::ZeroVector);
		Born += Sim.EmittedThisStep();
	}
	TestEqual(TEXT("three drops in a second"), Born, 3);
	TestEqual(TEXT("all three are still live"), Sim.GetDrops().Num(), 3);

	// The size of a drop grows from 5 to 15 over its one second life.
	TestEqual(TEXT("size at birth"), MwRainDropSize(0.0f), 5.0f, FloatTol);
	TestEqual(TEXT("size at half a second"), MwRainDropSize(0.5f), 10.0f, FloatTol);
	TestEqual(TEXT("size at the end"), MwRainDropSize(1.0f), 15.0f, FloatTol);

	// The sides of the drop quad: X is 0.1 * Size along x, Y is Size along z, tilted and spun.
	FVector3f X, Y;
	MwRainDropAxes(10.0f, 0.0f, 0.0f, X, Y);
	CheckVec3f(*this, TEXT("axes 10 0 0 x"), X, 1.0, 0.0, 0.0);
	CheckVec3f(*this, TEXT("axes 10 0 0 y"), Y, 0.0, 0.0, 10.0);
	MwRainDropAxes(10.0f, static_cast<float>(UE_DOUBLE_PI / 2.0), 0.0f, X, Y);
	CheckVec3f(*this, TEXT("axes 10 pi/2 0 x"), X, 1.0, 0.0, 0.0);
	CheckVec3f(*this, TEXT("axes 10 pi/2 0 y"), Y, 0.0, -10.0, 0.0);
	MwRainDropAxes(10.0f, 0.0f, static_cast<float>(UE_DOUBLE_PI / 2.0), X, Y);
	CheckVec3f(*this, TEXT("axes 10 0 pi/2 x"), X, 0.0, 1.0, 0.0);
	CheckVec3f(*this, TEXT("axes 10 0 pi/2 y"), Y, 0.0, 0.0, 10.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwParticleWrapTest, "MorrowindUE.Data.ParticleWrap", MW_TEST_FLAGS)

bool FMwParticleWrapTest::RunTest(const FString&)
{
	const FVector3f Extent(10.0f, 10.0f, 10.0f);

	// A world space system keeps its particles in the world: 4 with the camera moving -2 in x is 6 against the
	// box and folds back to -4.
	{
		FMwParticleSim Sim;
		FMwParticleSystemDesc D;
		D.bLocalSpace = false;
		D.bAutoPlay = true;
		D.Quota = 100;
		Sim.SetDesc(D);
		FMwParticle P;
		P.Position = FVector3f(4.0f, 0.0f, 0.0f);
		Sim.AddParticle(P);
		Sim.WrapAround(FVector3f(-2.0f, 0.0f, 0.0f), Extent, FTransform::Identity);
		CheckVec3f(*this, TEXT("world space wrap"), Sim.GetParticles()[0].Position, -4.0, 0.0, 0.0);
		// The position of a world space particle is the world already: the emitter does not move it again.
		Sim.WrapAround(FVector3f::ZeroVector, Extent, FTransform(FVector(100.0, 0.0, 0.0)));
		CheckVec3f(*this, TEXT("world space ignores the emitter"), Sim.GetParticles()[0].Position, -4.0, 0.0, 0.0);
		}

	// A local space system: the particle at 4 of an emitter at 100 is at 104 in the world, 106 with the camera moving
	// -2. Past the half 5: fmod(106 + 5, 10) - 5 = 1 - 5 = -4, and back in the space of the emitter -4 - 100 = -104.
	{
		FMwParticleSim Sim;
		FMwParticleSystemDesc D;
		D.bLocalSpace = true;
		D.bAutoPlay = true;
		D.Quota = 100;
		Sim.SetDesc(D);
		FMwParticle P;
		P.Position = FVector3f(4.0f, 0.0f, 0.0f);
		Sim.AddParticle(P);
		Sim.WrapAround(FVector3f(-2.0f, 0.0f, 0.0f), Extent, FTransform(FVector(100.0, 0.0, 0.0)));
		CheckVec3f(*this, TEXT("local space wrap"), Sim.GetParticles()[0].Position, -104.0, 0.0, 0.0);
	}
	return true;
}
