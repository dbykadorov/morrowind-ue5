#include "Data/MwRainSim.h"

#include "Data/MwPrecipitation.h"

void FMwRainSim::SetParams(float RatePerSecond, const FVector3f& InRange, const FVector3f& InVelocity, float InAngle)
{
	Rate = RatePerSecond;
	Range = InRange;
	Velocity = InVelocity;
	Angle = InAngle;
}

void FMwRainSim::Reset()
{
	Drops.Reset();
	Carry = 0.f;
	EmittedStep = 0;
}

void FMwRainSim::Step(float Dt, const FVector3f& CameraDelta)
{
	// (a) The WrapAroundOperator of osg runs first: the box follows the camera, so every drop that the camera left
	// behind comes back on the other side.
	for (FMwRainDrop& Drop : Drops)
	{
		Drop.Position = MwPrecipitation::WrapAround(Drop.Position - CameraDelta, Range);
	}

	// (b) Emit. sky.cpp never lets more than 0.2 s of births pass in one frame.
	const float EmitDt = FMath::Min(Dt, 0.2f);
	Carry += EmitDt * Rate;
	const int32 Count = static_cast<int32>(FMath::FloorToInt(Carry));
	Carry -= static_cast<float>(Count);
	const FVector3f Half = Range * 0.5f;
	EmittedStep = 0;
	for (int32 I = 0; I < Count; ++I)
	{
		FMwRainDrop& Drop = Drops.AddDefaulted_GetRef();
		Drop.Position = FVector3f(Rand.FRand() * Range.X - Half.X, Rand.FRand() * Range.Y - Half.Y, Rand.FRand() * Range.Z - Half.Z);
		// A drop keeps the velocity it was born with.
		Drop.Velocity = Velocity;
		Drop.Age = 0.f;
		Drop.Tilt = -Angle;
		Drop.Spin = (Rand.FRand() * 2.0f - 1.0f) * UE_PI;
		++EmittedStep;
	}

	// (c) Every drop falls and ages.
	for (FMwRainDrop& Drop : Drops)
	{
		Drop.Position += Drop.Velocity * Dt;
		Drop.Age += Dt;
	}

	// (d) The drops that lived their second are gone; compact in one pass instead of shifting one by one.
	int32 Write = 0;
	for (int32 I = 0; I < Drops.Num(); ++I)
	{
		if (Drops[I].Age < Lifetime)
		{
			Drops[Write++] = Drops[I];
		}
	}
	Drops.SetNum(Write);
}

float MwRainDropSize(float Age)
{
	return 5.0f + 10.0f * Age;
}

void MwRainDropAxes(float Size, float Tilt, float Spin, FVector3f& OutHalfX, FVector3f& OutHalfY)
{
	// A positive angle turns counter clockwise looking down the axis towards the origin.
	auto AroundX = [](const FVector3f& V, float A) {
		const float C = FMath::Cos(A);
		const float S = FMath::Sin(A);
		return FVector3f(V.X, V.Y * C - V.Z * S, V.Y * S + V.Z * C);
	};
	auto AroundZ = [](const FVector3f& V, float A) {
		const float C = FMath::Cos(A);
		const float S = FMath::Sin(A);
		return FVector3f(V.X * C - V.Y * S, V.X * S + V.Y * C, V.Z);
	};
	OutHalfX = AroundZ(AroundX(FVector3f(0.1f * Size, 0.0f, 0.0f), Tilt), Spin);
	OutHalfY = AroundZ(AroundX(FVector3f(0.0f, 0.0f, Size), Tilt), Spin);
}
