#pragma once

#include "CoreMinimal.h"

namespace MwWalkRules
{

// Constants in Morrowind units
static constexpr double GRAVITY = 8.96 * 69.99125109;
static constexpr double STEP_UP = 34.0;
static constexpr double STEP_DOWN = 62.0;
static constexpr double MAX_SLOPE_DEG = 46.0;
static constexpr double EYE_HEIGHT = 124.0;
static constexpr double CAPSULE_RADIUS = 29.28;
static constexpr double CAPSULE_HALF_HEIGHT = 66.5;

struct PlayerInputs
{
	int Speed = 50;
	int Athletics = 30;
	int Acrobatics = 30;
	double NormEncumbrance = 0.0;
	bool Sneaking = false;
	double SwiftSwim = 0.0;
	double FatigueCur = 100.0;
	double FatigueMax = 100.0;
};

struct PlayerResults
{
	double WalkSpeed = 0.0;
	double RunSpeed = 0.0;
	double SwimWalkSpeed = 0.0;
	double SwimRunSpeed = 0.0;
	double JumpVelocity = 0.0;
	double MovingJumpVertical = 0.0;
	double AirControlFactor = 0.0;
	double Gravity = GRAVITY;
	double StepUp = STEP_UP;
	double StepDown = STEP_DOWN;
	double MaxSlopeDeg = MAX_SLOPE_DEG;
	double EyeHeight = EYE_HEIGHT;
	double CapsuleRadius = CAPSULE_RADIUS;
	double CapsuleHalfHeight = CAPSULE_HALF_HEIGHT;
};

struct Gmsts
{
	double fMinWalkSpeed = 100.0;
	double fMaxWalkSpeed = 200.0;
	double fEncumberedMoveEffect = 0.3;
	double fSneakSpeedMultiplier = 0.75;
	double fAthleticsRunBonus = 1.0;
	double fBaseRunMultiplier = 1.75;
	double fSwimRunBase = 0.5;
	double fSwimRunAthleticsMult = 0.1;
	double fJumpEncumbranceBase = 0.5;
	double fJumpEncumbranceMultiplier = 1.0;
	double fJumpAcrobaticsBase = 128.0;
	double fJumpAcroMultiplier = 4.0;
	double fJumpRunMultiplier = 1.0;
	double fJumpMoveBase = 0.5;
	double fJumpMoveMult = 0.5;
	double fFatigueBase = 1.25;
	double fFatigueMult = 0.5;
};

double FatigueTerm(const Gmsts& G, double Cur, double Max);
double WalkSpeed(const Gmsts& G, int SpeedAttr, double NormEnc, bool Sneaking);
double RunSpeed(const Gmsts& G, int SpeedAttr, int Athletics, double NormEnc, bool Sneaking);
double SwimSpeed(const Gmsts& G, int SpeedAttr, int Athletics, double NormEnc, bool Running, double SwiftSwim, bool Sneaking);
double JumpVelocity(const Gmsts& G, int Acrobatics, double NormEnc, bool RunStance, double FatTerm, double JumpEffect);
double AirControlFactor(const Gmsts& G, int Acrobatics);
PlayerResults DefaultPlayer(const Gmsts& G, const PlayerInputs& In);

struct PlayerResultsCm
{
	double WalkSpeed = 0.0;
	double RunSpeed = 0.0;
	double SwimWalkSpeed = 0.0;
	double SwimRunSpeed = 0.0;
	double JumpVelocity = 0.0;
	double MovingJumpVertical = 0.0;
	double AirControlFactor = 0.0;
	double Gravity = 0.0;
	double StepUp = 0.0;
	double StepDown = 0.0;
	double MaxSlopeDeg = 0.0;
	double EyeHeight = 0.0;
	double CapsuleRadius = 0.0;
	double CapsuleHalfHeight = 0.0;
};

PlayerResultsCm DefaultPlayerCm(const Gmsts& G, const PlayerInputs& In);

// Swimming (fix of 10.11.2026). An actor swims when the water is above its feet by fSwimHeightScale of its height
// (apps/openmw/mwworld/worldimp.cpp World::isSwimming); the capsule centre at that depth is the swim level: below it
// the pawn swims, and swimming it does not rise above it, the eyes just over the water.
static constexpr double SWIM_HEIGHT_SCALE = 0.9;
// The pawn leaves the water when its centre is this share of the half height above the swim level (a shore or a step
// lifted it); between the two it keeps what it does, so it does not flicker at the level.
static constexpr double SWIM_LEAVE_SHARE = 0.25;
double SwimCentreZ(double WaterZ, double HalfHeight, double SwimHeightScale = SWIM_HEIGHT_SCALE);
bool StartsSwimming(double CentreZ, double WaterZ, double HalfHeight);
bool LeavesWater(double CentreZ, double WaterZ, double HalfHeight);

} // namespace MwWalkRules
