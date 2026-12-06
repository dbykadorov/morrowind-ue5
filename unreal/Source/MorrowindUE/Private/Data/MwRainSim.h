#pragma once

#include "CoreMinimal.h"

// The rain of OpenMW 0.48 sky.cpp: drops born in a box around the camera and falling with the wind. Everything is
// in Morrowind units and the positions are RELATIVE TO THE CAMERA.

struct FMwRainDrop
{
	FVector3f Position = FVector3f::ZeroVector;
	FVector3f Velocity = FVector3f::ZeroVector;
	float Age = 0.f;
	// The lean of the drop against the wind and its spin about its own axis.
	float Tilt = 0.f;
	float Spin = 0.f;
};

class FMwRainSim
{
public:
	// Drops per second, the box they fall in and their velocity and tilt (MwPrecipitation::RainRate, RainRange and
	// RainVelocity of the weather).
	void SetParams(float RatePerSecond, const FVector3f& Range, const FVector3f& Velocity, float Angle);
	// CameraDelta: how far the camera moved since the last Step, in Morrowind units.
	void Step(float Dt, const FVector3f& CameraDelta);
	void SetSeed(uint32 Seed) { Rand = FRandomStream(Seed); }
	void Reset();
	const TArray<FMwRainDrop>& GetDrops() const { return Drops; }
	// The drops the last Step created.
	int32 EmittedThisStep() const { return EmittedStep; }
	// A drop placed by hand: the tests need one to fold back into the box.
	void AddDrop(const FMwRainDrop& Drop) { Drops.Add(Drop); }

	// sky.cpp: a drop lives one second.
	static constexpr float Lifetime = 1.0f;

private:
	float Rate = 0.f;
	FVector3f Range = FVector3f::ZeroVector;
	FVector3f Velocity = FVector3f::ZeroVector;
	float Angle = 0.f;
	// osgParticle::Counter: the fraction of a drop kept between the frames.
	float Carry = 0.f;
	int32 EmittedStep = 0;
	TArray<FMwRainDrop> Drops;
	FRandomStream Rand = FRandomStream(12345u);
};

// particleTemplate setSizeRange 5..15 over the one second lifetime.
float MwRainDropSize(float Age);
// The half sides of the quad of a drop: X = (0.1,0,0) * Size and Y = (0,0,1) * Size, turned around the X axis by
// Tilt and then around the Z axis by Spin.
void MwRainDropAxes(float Size, float Tilt, float Spin, FVector3f& OutHalfX, FVector3f& OutHalfY);
