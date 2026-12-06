#include "Data/MwPrecipitation.h"

namespace
{
	// Red Mountain, the source of the ash and blight storms.
	const FVector3f RedMountain(25000.0f, 70000.0f, 0.0f);
	const double RainAlphaFactor = 0.6;

	bool IsAshOrBlight(const FString& ParticleEffect)
	{
		// The effect names come from the weather table and from the mesh paths of the game: compare them without
		// regard to case.
		const FString Lower = ParticleEffect.ToLower();
		return Lower == TEXT("meshes\\ashcloud.nif") || Lower == TEXT("meshes\\blightcloud.nif");
	}
}

MwPrecipitation::FResult MwPrecipitation::Of(TConstArrayView<MwWeather::FWeather> Table, int32 Id, double RainSpeed, double StormWindSpeed)
{
	const MwWeather::FWeather& W = Table[Id];
	FResult Out;
	Out.bIsStorm = W.WindSpeed > StormWindSpeed;
	Out.ParticleEffect = W.ParticleEffect;
	Out.bRainEffect = W.bRainEffect;
	Out.RainSpeed = RainSpeed;
	Out.RainEntranceSpeed = W.RainEntranceSpeed;
	Out.RainMaxRaindrops = W.RainMaxRaindrops;
	Out.RainDiameter = W.RainDiameter;
	Out.RainMinHeight = W.RainMinHeight;
	Out.RainMaxHeight = W.RainMaxHeight;
	Out.Alpha = 1.0;
	return Out;
}

MwPrecipitation::FResult MwPrecipitation::TransitionOf(TConstArrayView<MwWeather::FWeather> Table, int32 CurrentId, int32 NextId,
	double Factor, double RainSpeed, double StormWindSpeed)
{
	double Threshold = Table[NextId].RainThreshold;
	// A weather without a threshold fades like one at 0.5.
	if (Threshold <= 0.0)
	{
		Threshold = 0.5;
	}
	FResult Out = Factor < Threshold ? Of(Table, CurrentId, RainSpeed, StormWindSpeed) : Of(Table, NextId, RainSpeed, StormWindSpeed);
	Out.Alpha = Factor < Threshold ? 1.0 - Factor / Threshold : (Factor - Threshold) / (1.0 - Threshold);
	return Out;
}

MwPrecipitation::FResult MwPrecipitation::StateOf(TConstArrayView<MwWeather::FWeather> Table, const MwWeather::FState& State,
	double RainSpeed, double StormWindSpeed)
{
	if (State.Next == MwWeather::None)
	{
		return Of(Table, State.Current, RainSpeed, StormWindSpeed);
	}
	return TransitionOf(Table, State.Current, State.Next, 1.0 - State.Factor, RainSpeed, StormWindSpeed);
}

double MwPrecipitation::RainRate(double MaxRaindrops, double EntranceSpeed)
{
	return MaxRaindrops / EntranceSpeed * 20.0;
}

FVector3f MwPrecipitation::RainRange(double Diameter, double MinHeight, double MaxHeight)
{
	return FVector3f(static_cast<float>(Diameter), static_cast<float>(Diameter), static_cast<float>((MinHeight + MaxHeight) / 2.0));
}

void MwPrecipitation::RainVelocity(double WindSpeed, double RainSpeed, FVector3f& OutVelocity, float& OutAngle)
{
	const double Angle = -FMath::Atan(WindSpeed / 50.0);
	OutAngle = static_cast<float>(Angle);
	OutVelocity = FVector3f(0.0f, static_cast<float>(RainSpeed * FMath::Sin(Angle)), static_cast<float>(-RainSpeed / FMath::Cos(Angle)));
}

double MwPrecipitation::ParticleAlpha(double Alpha, bool bRain)
{
	return bRain ? Alpha * RainAlphaFactor : Alpha;
}

FVector3f MwPrecipitation::WrapAround(const FVector3f& Position, const FVector3f& Range)
{
	auto Fold = [](double Pos, double Extent) {
		const double Half = Extent / 2.0;
		if (Pos < -Half)
		{
			return Half + FMath::Fmod(Pos - Half, Extent);
		}
		if (Pos > Half)
		{
			return FMath::Fmod(Pos + Half, Extent) - Half;
		}
		return Pos;
	};
	return FVector3f(static_cast<float>(Fold(Position.X, Range.X)), static_cast<float>(Fold(Position.Y, Range.Y)),
		static_cast<float>(Fold(Position.Z, Range.Z)));
}

FVector3f MwPrecipitation::StormDirection(const FString& ParticleEffect, double PlayerX, double PlayerY)
{
	if (IsAshOrBlight(ParticleEffect))
	{
		const double X = PlayerX - RedMountain.X;
		const double Y = PlayerY - RedMountain.Y;
		const double Length = FMath::Sqrt(X * X + Y * Y);
		// At the mountain itself the direction is zero, as osg normalize leaves it.
		if (Length > 0.0)
		{
			return FVector3f(static_cast<float>(X / Length), static_cast<float>(Y / Length), 0.0f);
		}
		return FVector3f::ZeroVector;
	}
	return FVector3f(0.0f, 1.0f, 0.0f);
}

double MwPrecipitation::WindTarget(double BaseWindSpeed)
{
	return FMath::Min(8.0 * BaseWindSpeed, 70.0);
}

double MwPrecipitation::WindStep(double BaseWindSpeed, bool bHasRain, double CurrentSpeed, double Roll)
{
	const double Target = WindTarget(BaseWindSpeed);
	if (CurrentSpeed == 0.0)
	{
		CurrentSpeed = Target;
	}
	// Rain halves the change, and a step outside half to twice the target is dropped.
	const double Multiplier = bHasRain ? 0.5 : 1.0;
	const double Updated = (Roll - 0.5) * Multiplier * Target + CurrentSpeed;
	if (Updated > 0.5 * Target && Updated < 2.0 * Target)
	{
		CurrentSpeed = Updated;
	}
	return CurrentSpeed;
}

FQuat4f MwPrecipitation::StormAttitude(bool bBlizzard, const FVector3f& Direction)
{
	if (Direction.SizeSquared() <= 0.0)
	{
		return FQuat4f::Identity;
	}
	const FVector3f From = bBlizzard ? FVector3f(-1.0f, 0.0f, 0.0f) : FVector3f(0.0f, 1.0f, 0.0f);
	return FQuat4f::FindBetweenNormals(From, Direction.GetUnsafeNormal());
}
