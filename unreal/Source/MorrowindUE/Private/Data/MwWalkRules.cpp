#include "Data/MwWalkRules.h"
#include "Data/MwCoords.h"

namespace MwWalkRules
{

double FatigueTerm(const Gmsts& G, double Cur, double Max)
{
	double Norm = (Max > 0.0) ? FMath::Max(0.0, Cur / Max) : 1.0;
	return G.fFatigueBase - G.fFatigueMult * (1.0 - Norm);
}

double WalkSpeed(const Gmsts& G, int SpeedAttr, double NormEnc, bool Sneaking)
{
	// apps/openmw/mwclass/npc.cpp:1471-1487
	double W = G.fMinWalkSpeed + 0.01 * SpeedAttr * (G.fMaxWalkSpeed - G.fMinWalkSpeed);
	W *= 1.0 - G.fEncumberedMoveEffect * NormEnc;
	W = FMath::Max(0.0, W);
	if (Sneaking)
	{
		W *= G.fSneakSpeedMultiplier;
	}
	return W;
}

double RunSpeed(const Gmsts& G, int SpeedAttr, int Athletics, double NormEnc, bool Sneaking)
{
	// apps/openmw/mwclass/npc.cpp:1489-1495
	double WS = WalkSpeed(G, SpeedAttr, NormEnc, Sneaking);
	return WS * (0.01 * Athletics * G.fAthleticsRunBonus + G.fBaseRunMultiplier);
}

double SwimSpeed(const Gmsts& G, int SpeedAttr, int Athletics, double NormEnc, bool Running, double SwiftSwim, bool Sneaking)
{
	// apps/openmw/mwclass/npc.cpp:1497-1508
	double Base = Running ? RunSpeed(G, SpeedAttr, Athletics, NormEnc, Sneaking)
	                       : WalkSpeed(G, SpeedAttr, NormEnc, Sneaking);
	double Factor = (G.fSwimRunBase + 0.01 * Athletics * G.fSwimRunAthleticsMult);
	return Base * (1.0 + 0.01 * SwiftSwim) * Factor;
}

double JumpVelocity(const Gmsts& G, int Acrobatics, double NormEnc, bool RunStance, double FatTerm, double JumpEffect)
{
	const double AcrobaticsBase = G.fJumpAcrobaticsBase;
	const double AcroMultiplier = G.fJumpAcroMultiplier;
	const double EncumbranceBase = G.fJumpEncumbranceBase;
	const double EncumbranceMultiplier = G.fJumpEncumbranceMultiplier;

	const double CurveAcrobatics = (Acrobatics < 50) ? Acrobatics : 50.0;
	const double CurveInput = CurveAcrobatics / 15.0;

	const double AboveCapContribution = ((Acrobatics > 50) ? (static_cast<double>(Acrobatics) - 50.0) : 0.0) * 3.0 * AcroMultiplier;

	const double CurveContribution = FMath::Pow(CurveInput, AcroMultiplier);
	const double JumpEffectContribution = JumpEffect * 64.0;

	const double RawImpulse = AcrobaticsBase + CurveContribution + AboveCapContribution + JumpEffectContribution;

	const double LoadFactor = EncumbranceBase + EncumbranceMultiplier * (1.0 - NormEnc);
	const double LoadedImpulse = RawImpulse * LoadFactor;

	const double StanceFactor = RunStance ? G.fJumpRunMultiplier : 1.0;
	const double StanceImpulse = LoadedImpulse * StanceFactor;

	const double FinalImpulse = StanceImpulse * FatTerm;

	return (FinalImpulse + GRAVITY) / 3.0;
}

double AirControlFactor(const Gmsts& G, int Acrobatics)
{
	// apps/openmw/mwmechanics/character.cpp:2068-2080
	double V = G.fJumpMoveBase + G.fJumpMoveMult * Acrobatics / 100.0;
	return FMath::Min(1.0, V);
}

PlayerResults DefaultPlayer(const Gmsts& G, const PlayerInputs& In)
{
	double FatTerm = FatigueTerm(G, In.FatigueCur, In.FatigueMax);
	double Walk = WalkSpeed(G, In.Speed, In.NormEncumbrance, In.Sneaking);
	double Run = RunSpeed(G, In.Speed, In.Athletics, In.NormEncumbrance, In.Sneaking);
	double SwimWalk = SwimSpeed(G, In.Speed, In.Athletics, In.NormEncumbrance, false, In.SwiftSwim, In.Sneaking);
	double SwimRun = SwimSpeed(G, In.Speed, In.Athletics, In.NormEncumbrance, true, In.SwiftSwim, In.Sneaking);
	double JumpZ = JumpVelocity(G, In.Acrobatics, In.NormEncumbrance, true, FatTerm, 0.0);
	double MovingJump = JumpZ * 0.707; // apps/openmw/mwmechanics/character.cpp:2091
	double AirFact = AirControlFactor(G, In.Acrobatics);

	PlayerResults R;
	R.WalkSpeed = Walk;
	R.RunSpeed = Run;
	R.SwimWalkSpeed = SwimWalk;
	R.SwimRunSpeed = SwimRun;
	R.JumpVelocity = JumpZ;
	R.MovingJumpVertical = MovingJump;
	R.AirControlFactor = AirFact;
	R.Gravity = GRAVITY;
	R.StepUp = STEP_UP;
	R.StepDown = STEP_DOWN;
	R.MaxSlopeDeg = MAX_SLOPE_DEG;
	R.EyeHeight = EYE_HEIGHT;
	R.CapsuleRadius = CAPSULE_RADIUS;
	R.CapsuleHalfHeight = CAPSULE_HALF_HEIGHT;
	return R;
}

PlayerResultsCm DefaultPlayerCm(const Gmsts& G, const PlayerInputs& In)
{
	PlayerResults U = DefaultPlayer(G, In);
	PlayerResultsCm R;
	double C = MwCoords::UnitsToCm;
	R.WalkSpeed = U.WalkSpeed * C;
	R.RunSpeed = U.RunSpeed * C;
	R.SwimWalkSpeed = U.SwimWalkSpeed * C;
	R.SwimRunSpeed = U.SwimRunSpeed * C;
	R.JumpVelocity = U.JumpVelocity * C;
	R.MovingJumpVertical = U.MovingJumpVertical * C;
	R.AirControlFactor = U.AirControlFactor;
	R.Gravity = U.Gravity * C * C; // u/s^2 -> cm/s^2
	R.StepUp = U.StepUp * C;
	R.StepDown = U.StepDown * C;
	R.MaxSlopeDeg = U.MaxSlopeDeg;
	R.EyeHeight = U.EyeHeight * C;
	R.CapsuleRadius = U.CapsuleRadius * C;
	R.CapsuleHalfHeight = U.CapsuleHalfHeight * C;
	return R;
}

double SwimCentreZ(double WaterZ, double HalfHeight, double SwimHeightScale)
{
	// Feet at Centre - Half; the water at Feet + Scale * 2 * Half.
	return WaterZ - (2.0 * SwimHeightScale - 1.0) * HalfHeight;
}

bool StartsSwimming(double CentreZ, double WaterZ, double HalfHeight)
{
	return CentreZ < SwimCentreZ(WaterZ, HalfHeight);
}

bool LeavesWater(double CentreZ, double WaterZ, double HalfHeight)
{
	return CentreZ > SwimCentreZ(WaterZ, HalfHeight) + SWIM_LEAVE_SHARE * HalfHeight;
}

} // namespace MwWalkRules
