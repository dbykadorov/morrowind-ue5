// The class of the collider of an actor: the cell fills it in (AMwCell::AddActorCollider), and TryStepOnGround below
// is the low-level step of movement the later following and pursuit will drive.
#include "World/MwActorColliderComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "MwLog.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

/* Movement probes use ECC_Pawn to share the player's physical blockers. Door interaction boxes
   respond only to ECC_Visibility. */

/* The constants of TryStepOnGround, all in centimetres: the ground probe runs from 30 cm above the bottom of the box
   to 45 cm below it, the surface must be walkable (normal Z >= 0.65) and within 25 cm of the bottom, and the wall
   sweep uses the box shrunk by 4 cm on every axis so that the resting contact of the box on the floor does not read
   as a wall. */
namespace
{
	constexpr float GroundProbeUpCm = 30.0f;
	constexpr float GroundProbeDownCm = 45.0f;
	constexpr float MinWalkableNormalZ = 0.65f;
	constexpr float MaxGroundDeltaCm = 25.0f;
	constexpr float WallShrinkCm = 4.0f;
	// The dry-route slope retry of TryStepOnGround: when the first sweep is blocked by a ground-like surface
	// at the feet, the sweep box is retried once with this much lower clearance (centre lifted and half-height
	// reduced by the same amount, same top and XY), and the blocking hit must be within this many centimetres
	// of the higher support level.
	constexpr float SlopeStepRetryLiftCm = 6.0f;
	constexpr float SlopeStepFeetToleranceCm = 12.0f;
	// Maximum lift for a capsule step over a shallow contact with its walkable support.
	constexpr float CapsuleRiseCm = 16.0f;
	// The dry-follower indoor stair rise: a real indoor stair has a vertical riser well above the feet
	// (e.g. 34.4 cm), so the ordinary probe (starting 30 cm above the feet) misses the tread and the 25 cm
	// step limit rejects it. The stair re-probe runs from this much above the feet and accepts a walkable
	// tread up to the same height; the capsule crosses it with a small clearance above the tread.
	constexpr float StairMaxRiseCm = 45.0f;
	constexpr float StairClearanceCm = 2.0f;
	// The swim exit allows a higher step onto walkable shallows from below the surface.
	constexpr double SwimExitBelowWaterCm = 20.0;
	constexpr double SwimExitMaxRiseCm = 120.0;
	// The constants of TryStepForFollower: the bottom of the box must be within this range around the water surface
	// for the surface motion, the feet are aimed this far below the surface, and the vertical part of one step is
	// capped at this many centimetres.
	constexpr double SwimBodyBelowWaterCm = 320.0;
	constexpr double SwimBodyAboveWaterCm = 45.0;
	constexpr double SwimFootBelowWaterCm = 65.0;
	constexpr double SwimMaxStepZCm = 16.0;
	// The deepest the surface motion aims the feet below the water plane (depth band 65..320 cm).
	constexpr double SwimMaxDepthBelowWaterCm = 320.0;
}

FString UMwActorColliderComponent::Describe() const
{
	return FString::Printf(TEXT("%s %s of %s (%s)"), bCreature ? TEXT("creature") : TEXT("npc"), *Id, *CellKey, *BaseId);
}

bool UMwActorColliderComponent::TryStepOnGround(const FVector& HorizontalDelta, TOptional<double> WaterSurfaceZ,
	bool bAllowDryFollowerDrop)
{
	// No world, no visual, or a box that is not movable: nothing to step with.
	UWorld* World = GetWorld();
	USkeletalMeshComponent* VisualComp = Visual.Get();
	if (World == nullptr || VisualComp == nullptr || Mobility != EComponentMobility::Movable)
	{
		return false;
	}
	// Not answering queries (a disabled reference carries NoCollision) or zero movement: nothing to do.
	if (!IsQueryCollisionEnabled() || HorizontalDelta.IsNearlyZero())
	{
		return false;
	}

	const FVector Start = GetComponentLocation();
	const FVector Half = GetScaledBoxExtent();
	const FVector Bottom = Start - FVector(0.0, 0.0, Half.Z);
	const FVector Destination = Bottom + FVector(HorizontalDelta.X, HorizontalDelta.Y, 0.0);

	// Diagnostics only: -MWFollowTrace together with -MWFollowTraceRef=<numeric RefNum> enables a throttled
	// trace of this component's blocked step attempts. The command line is parsed once, nothing is formatted
	// unless both flags match this component, and at most one line is logged per second; the gameplay
	// conditions below are untouched.
	static const bool bFollowTraceFlag = FParse::Param(FCommandLine::Get(), TEXT("MWFollowTrace"));
	static const int32 FollowTraceRef = []
	{
		int32 Ref = -1;
		return FParse::Value(FCommandLine::Get(), TEXT("-MWFollowTraceRef="), Ref) ? Ref : -1;
	}();
	const bool bFollowTrace = bFollowTraceFlag && FollowTraceRef >= 0
		&& RefNum == static_cast<uint32>(FollowTraceRef);
	auto FollowTraceLog = [this, &HorizontalDelta](const TCHAR* Reason, const FHitResult& Hit) -> bool
	{
		static double LastLogTime[16] = {};
		const double Now = FPlatformTime::Seconds();
		const int32 Bucket = FMath::RoundToInt(FMath::Atan2(HorizontalDelta.Y, HorizontalDelta.X)
			/ FMath::DegreesToRadians(22.5));
		const int32 WrappedBucket = ((Bucket % 16) + 16) % 16;
		if (Now - LastLogTime[WrappedBucket] < 1.0)
		{
			return false;
		}
		LastLogTime[WrappedBucket] = Now;
		const USceneComponent* HitComp = Hit.GetComponent();
		UE_LOG(LogMw, Log,
			TEXT("MwSlopeTrace %s ref=%u step=%s location=%s hitComp=%s impact=%s normal=%s"),
			Reason, RefNum, *HorizontalDelta.ToString(),
			*GetComponentLocation().ToString(),
			HitComp != nullptr ? *HitComp->GetName() : TEXT("none"),
			*Hit.ImpactPoint.ToString(), *Hit.ImpactNormal.ToString());
		return true;
	};

	// The swim exit: only when the water surface is supplied and the bottom of the box is below it minus 20 cm. The
	// ground probe then starts 30 cm above the water surface so that the shore the follower swims out onto (at or
	// at normal swimming depth) is found, and the 25 cm limit is replaced by the 120 cm ascent limit below.
	const bool bSwimExit = WaterSurfaceZ.IsSet() && Bottom.Z < *WaterSurfaceZ - SwimExitBelowWaterCm;

	// The ground at the destination: a line trace from 30 cm above the bottom of the box to 45 cm below it (higher
	// for the swim exit), ignoring this collider (the box of the actor itself must not read as the floor). The
	// surface must be walkable and close enough to the bottom of the box to be stepped on.
	FHitResult GroundHit;
	const double TraceTopZ = bSwimExit
		? *WaterSurfaceZ + GroundProbeUpCm
		: static_cast<double>(Bottom.Z) + GroundProbeUpCm;
	FVector TraceStart(Destination.X, Destination.Y, TraceTopZ);
	FVector TraceEnd(Destination.X, Destination.Y, Bottom.Z - GroundProbeDownCm);
	FCollisionQueryParams GroundParams(SCENE_QUERY_STAT(MwActorStep), false);
	GroundParams.AddIgnoredComponent(this);
	auto TryDryFollowerDrop = [&]() -> bool
	{
		constexpr double MaxDropCm = 90.0;
		const double CapsuleRadius = FMath::Max(1.0, FMath::Max(Half.X, Half.Y) - WallShrinkCm);
		const double CapsuleHalfHeight = Half.Z - WallShrinkCm;
		if (CapsuleHalfHeight < 2.0 * CapsuleRadius
			|| (WaterSurfaceZ.IsSet() && Bottom.Z <= WaterSurfaceZ.GetValue()))
		{
			if (bFollowTrace)
			{
				const FHitResult NoHit;
				FollowTraceLog(TEXT("dry drop rejected: capsule size or water"), NoHit);
			}
			return false;
		}
		const auto Capsule = FCollisionShape::MakeCapsule(CapsuleRadius, CapsuleHalfHeight);
		const FVector Edge(Destination.X, Destination.Y, Start.Z);
		// Diagnostics only: the horizontal sweep is queried with SweepSingleByChannel instead of
		// SweepTestByChannel so a blocking hit can be logged; the boolean result is identical.
		FHitResult HorizontalHit;
		if (World->SweepSingleByChannel(HorizontalHit, Start, Edge, GetComponentQuat(), ECC_Pawn, Capsule,
			GroundParams))
		{
			if (bFollowTrace)
			{
				FollowTraceLog(TEXT("dry drop rejected: horizontal hit"), HorizontalHit);
			}
			return false;
		}
		FHitResult Landing;
		if (!World->SweepSingleByChannel(Landing, Edge, Edge - FVector(0.0, 0.0, MaxDropCm + WallShrinkCm),
			GetComponentQuat(), ECC_Pawn, Capsule, GroundParams))
		{
			if (bFollowTrace)
			{
				const FHitResult NoHit;
				FollowTraceLog(TEXT("dry drop rejected: down miss"), NoHit);
			}
			return false;
		}
		if (Landing.bStartPenetrating || Landing.ImpactNormal.Z < MinWalkableNormalZ)
		{
			// Bounded fallback for a dry interior follower descending 34 cm treads: the capsule's rim
			// can hit the steep riser edge before its centre reaches the lower walkable tread, which
			// rejected the landing as steep and left the follower to a sideways bypass that stalls.
			// A nonpenetrating contact with a positive normal Z, made at or behind the destination
			// (the capsule's trailing edge, never a wall ahead of the movement direction), is accepted
			// only when a short line at the destination XY confirms a walkable lower tread within
			// 90 cm below the feet with no water under it. The swept landing height and the full
			// horizontal collision above are kept unchanged; nothing is ignored and nothing teleports.
			// This fallback never depends on the trace diagnostics, so their throttle cannot mask it.
			bool bSteepTreadLanding = false;
			if (!Landing.bStartPenetrating && Landing.ImpactNormal.Z > 0.0
				&& bAllowDryFollowerDrop && CellKey.StartsWith(TEXT("interior/"))
				&& (!WaterSurfaceZ.IsSet() || Bottom.Z > WaterSurfaceZ.GetValue()))
			{
				const FVector MoveDirXY(HorizontalDelta.X, HorizontalDelta.Y, 0.0);
				const FVector ImpactOffsetXY(Landing.ImpactPoint.X - Destination.X,
					Landing.ImpactPoint.Y - Destination.Y, 0.0);
				const bool bTrailingEdge = MoveDirXY.IsNearlyZero()
					|| FVector::DotProduct(ImpactOffsetXY, MoveDirXY.GetSafeNormal()) <= 0.0;
				if (bTrailingEdge)
				{
					const FVector TreadStart(Destination.X, Destination.Y, Bottom.Z);
					const FVector TreadEnd(Destination.X, Destination.Y, Bottom.Z - MaxDropCm);
					FHitResult TreadHit;
					bSteepTreadLanding = World->LineTraceSingleByChannel(TreadHit, TreadStart, TreadEnd,
						ECC_Pawn, GroundParams)
						&& TreadHit.ImpactNormal.Z >= MinWalkableNormalZ
						&& (!WaterSurfaceZ.IsSet() || TreadHit.ImpactPoint.Z > WaterSurfaceZ.GetValue());
				}
			}
			if (!bSteepTreadLanding)
			{
				if (bFollowTrace)
				{
					FollowTraceLog(Landing.bStartPenetrating
						? TEXT("dry drop rejected: penetrating")
						: TEXT("dry drop rejected: steep normal"), Landing);
				}
				return false;
			}
		}
		const double LandCentreZ = Landing.Location.Z + WallShrinkCm;
		const double Drop = Start.Z - LandCentreZ;
		if (Drop < 0.0 || Drop > MaxDropCm
			|| (WaterSurfaceZ.IsSet() && LandCentreZ - Half.Z <= WaterSurfaceZ.GetValue()))
		{
			if (bFollowTrace)
			{
				const TCHAR* DryDropReason = (Drop < 0.0 || Drop > MaxDropCm)
					? TEXT("dry drop rejected: range")
					: TEXT("dry drop rejected: water landing");
				FollowTraceLog(DryDropReason, Landing);
			}
			return false;
		}
		if (bFollowTrace)
		{
			FollowTraceLog(TEXT("dry drop accepted"), Landing);
		}
		const FVector Step(Edge.X - Start.X, Edge.Y - Start.Y, -Drop);
		AddWorldOffset(Step, false, nullptr);
		VisualComp->AddWorldOffset(Step, false, nullptr);
		return true;
	};
	// The dry-follower indoor stair rise: a capsule whose leading edge meets the vertical riser before its
	// centre line reaches the tread cannot use the ordinary 25 cm step, and the ordinary ground probe
	// (30 cm above the feet) starts below a 34.4 cm tread. For a dry follower only, the destination is
	// re-probed from up to 45 cm above the feet; a walkable tread within 45 cm then goes through the
	// existing corridor flow: the capsule must sweep straight up without touching anything (no start
	// penetration, no ceiling or wall bypass), cross horizontally above the tread with a small clearance,
	// and resolve the landing with a downward sweep whose hit may be the tread itself under the capsule's
	// leading edge before the centre line arrives, or the next tread of a contiguous stair. The obstacle is
	// never ignored (only this component is); drops stay with the dry drop and water, swim exit, exterior
	// geometry beyond the limits, and ordinary non-follower steps keep their existing behavior.
	auto TryDryFollowerStairRise = [&](const FHitResult* Riser = nullptr) -> bool
	{
		if (WaterSurfaceZ.IsSet() && Bottom.Z <= WaterSurfaceZ.GetValue())
		{
			if (bFollowTrace)
			{
				const FHitResult NoHit;
				FollowTraceLog(TEXT("stair rejected: wet start"), NoHit);
			}
			return false;
		}
		const double CapsuleRadius = FMath::Max(1.0, FMath::Max(Half.X, Half.Y) - WallShrinkCm);
		const double CapsuleHalfHeight = Half.Z - WallShrinkCm;
		if (CapsuleHalfHeight < 2.0 * CapsuleRadius)
		{
			if (bFollowTrace)
			{
				const FHitResult NoHit;
				FollowTraceLog(TEXT("stair rejected: capsule size"), NoHit);
			}
			return false;
		}
		const auto Capsule = FCollisionShape::MakeCapsule(CapsuleRadius, CapsuleHalfHeight);
		// A start already overlapping geometry is never lifted out: the stair flow runs only from a clean
		// start, so a penetrating capsule cannot use it to bypass a wall or ceiling.
		if (World->OverlapBlockingTestByChannel(Start, GetComponentQuat(), ECC_Pawn, Capsule, GroundParams))
		{
			if (bFollowTrace)
			{
				const FHitResult NoHit;
				FollowTraceLog(TEXT("stair rejected: start overlap"), NoHit);
			}
			return false;
		}
		// The stair ground probe: same channel and params as the ordinary probe (this component
		// ignored, the stair itself not), but from 45 cm above the feet so a tread above the 30 cm
		// probe top is found. Only a walkable surface rising between the feet and 45 cm above them is
		// accepted; drops remain the dry drop's job. The probe XY is the destination itself, unless the
		// caller hands over the blocking riser: then the support is probed 3 cm beyond the riser impact
		// along the negative horizontal impact normal (the direction the capsule was pushing), and only
		// when that point lies within CapsuleRadius + 5 of the destination - never an arbitrary forward
		// snap. For consecutive stairs called without a riser, a probe that did not rise at the
		// destination is retried once at the destination plus the movement unit XY times the capsule
		// radius, which stays within the footprint.
		auto ProbeWalkableTread = [&](const FVector& ProbeXY, FHitResult& OutHit, double& OutRise) -> bool
		{
			const FVector StairProbeStart(ProbeXY.X, ProbeXY.Y, Bottom.Z + StairMaxRiseCm);
			const FVector StairProbeEnd(ProbeXY.X, ProbeXY.Y, Bottom.Z - GroundProbeDownCm);
			FHitResult Hit;
			if (!World->LineTraceSingleByChannel(Hit, StairProbeStart, StairProbeEnd, ECC_Pawn,
				GroundParams)
				|| Hit.ImpactNormal.Z < MinWalkableNormalZ)
			{
				return false;
			}
			const double Rise = Hit.ImpactPoint.Z - Bottom.Z;
			if (Rise <= 0.0 || Rise > StairMaxRiseCm)
			{
				return false;
			}
			OutHit = Hit;
			OutRise = Rise;
			return true;
		};
		FHitResult StairGround;
		double StairRise = 0.0;
		if (Riser != nullptr)
		{
			FVector RiserNormal(Riser->ImpactNormal.X, Riser->ImpactNormal.Y, 0.0);
			if (RiserNormal.Size() < KINDA_SMALL_NUMBER)
			{
				if (bFollowTrace)
				{
					const FHitResult NoHit;
					FollowTraceLog(TEXT("stair rejected: flat riser normal"), NoHit);
				}
				return false;
			}
			const FVector ProbeXY = FVector(Riser->ImpactPoint.X, Riser->ImpactPoint.Y, 0.0)
				- RiserNormal.GetSafeNormal() * 3.0;
			if (FVector::Dist2D(ProbeXY, Destination) > CapsuleRadius + 5.0)
			{
				if (bFollowTrace)
				{
					const FHitResult NoHit;
					FollowTraceLog(TEXT("stair rejected: probe beyond footprint"), NoHit);
				}
				return false;
			}
			if (!ProbeWalkableTread(ProbeXY, StairGround, StairRise))
			{
				if (bFollowTrace)
				{
					FollowTraceLog(TEXT("stair rejected: no walkable tread"), StairGround);
				}
				return false;
			}
		}
		else if (!ProbeWalkableTread(Destination, StairGround, StairRise))
		{
			const FVector MoveUnit = FVector(HorizontalDelta.X, HorizontalDelta.Y, 0.0).GetSafeNormal();
			const FVector ProbeXY = Destination + MoveUnit * CapsuleRadius;
			if (!ProbeWalkableTread(ProbeXY, StairGround, StairRise))
			{
				if (bFollowTrace)
				{
					FollowTraceLog(TEXT("stair rejected: no walkable tread"), StairGround);
				}
				return false;
			}
		}
		// The corridor: lift the capsule so its bottom clears the tread with a small clearance, sweep
		// straight up (any hit is a ceiling, wall or riser above the feet and blocks the step: nothing is
		// ignored), cross horizontally above the tread, then lower onto it.
		const double StairLift = StairRise + StairClearanceCm;
		const FVector FinalCentre(Destination.X, Destination.Y, StairGround.ImpactPoint.Z + Half.Z);
		const FVector RaisedEnd(FinalCentre.X, FinalCentre.Y, FinalCentre.Z + StairClearanceCm);
		FHitResult UpHit;
		if (World->SweepSingleByChannel(UpHit, Start, Start + FVector(0.0, 0.0, StairLift),
			GetComponentQuat(), ECC_Pawn, Capsule, GroundParams))
		{
			if (bFollowTrace)
			{
				FollowTraceLog(TEXT("stair rejected: up sweep"), UpHit);
			}
			return false;
		}
		FHitResult ForwardHit;
		if (World->SweepSingleByChannel(ForwardHit, Start + FVector(0.0, 0.0, StairLift), RaisedEnd,
			GetComponentQuat(), ECC_Pawn, Capsule, GroundParams))
		{
			if (bFollowTrace)
			{
				FollowTraceLog(TEXT("stair rejected: forward sweep"), ForwardHit);
			}
			return false;
		}
		// The landing sweep resolves the capsule centre on the tread. The capsule's leading edge can
		// touch the tread - or the next tread of a contiguous stair - before its centre line arrives;
		// that is accepted only as a clean, walkable contact inside the corridor and within the 45 cm
		// rise limit from the current centre.
		FHitResult DownHit;
		double StepCentreZ = FinalCentre.Z;
		if (World->SweepSingleByChannel(DownHit, RaisedEnd, FinalCentre, GetComponentQuat(), ECC_Pawn,
			Capsule, GroundParams))
		{
			const bool bSafeDown = !DownHit.bStartPenetrating
				&& DownHit.ImpactNormal.Z >= MinWalkableNormalZ
				&& DownHit.Location.Z >= FinalCentre.Z
				&& DownHit.Location.Z <= RaisedEnd.Z
				&& DownHit.Location.Z - Start.Z <= StairMaxRiseCm;
			if (!bSafeDown)
			{
				if (bFollowTrace)
				{
					FollowTraceLog(TEXT("stair rejected: down sweep"), DownHit);
				}
				return false;
			}
			StepCentreZ = DownHit.Location.Z;
		}
		if (bFollowTrace)
		{
			FollowTraceLog(TEXT("stair accepted"), StairGround);
		}
		const FVector Step(HorizontalDelta.X, HorizontalDelta.Y, StepCentreZ - Start.Z);
		AddWorldOffset(Step, false, nullptr);
		VisualComp->AddWorldOffset(Step, false, nullptr);
		return true;
	};
	const bool bGroundTraced = World->LineTraceSingleByChannel(GroundHit, TraceStart, TraceEnd, ECC_Pawn,
		GroundParams);
	if (bAllowDryFollowerDrop && !bSwimExit
		&& (!bGroundTraced
			|| (GroundHit.ImpactNormal.Z >= MinWalkableNormalZ
				&& GroundHit.ImpactPoint.Z < Bottom.Z - MaxGroundDeltaCm))
		&& TryDryFollowerDrop())
	{
		return true;
	}
	// The stair rise runs only where the ordinary probe yields no usable ground (miss, steep normal, or a
	// delta beyond the 25 cm limit), so every successful ordinary step - including all non-follower and
	// water-exit steps - is decided exactly as before, and the stair flow is follower-only.
	const bool bOrdinaryGroundFailed = !bGroundTraced
		|| GroundHit.ImpactNormal.Z < MinWalkableNormalZ
		|| FMath::Abs(GroundHit.ImpactPoint.Z - Bottom.Z) > MaxGroundDeltaCm;
	if (bOrdinaryGroundFailed && bAllowDryFollowerDrop && !bSwimExit && CellKey.StartsWith(TEXT("interior/"))
		&& TryDryFollowerStairRise())
	{
		return true;
	}
	if (!bGroundTraced || GroundHit.ImpactNormal.Z < MinWalkableNormalZ)
	{
		if (bFollowTrace)
		{
			const bool bTraced = FollowTraceLog(bGroundTraced ? TEXT("steep normal") : TEXT("ground miss"), GroundHit);
			// Diagnostics only: on a short ground miss, probe up to 300 cm below the bottom at the same
			// destination XY with the same ECC_Pawn query to see whether a surface exists further down.
			// The probe runs only when the log line above was actually emitted (the lambda returns false
			// under its throttle), so it is gated by the same once-per-second throttle and never runs on
			// a throttled or steep-normal failure.
			if (!bGroundTraced && bTraced)
			{
				FHitResult DeepHit;
				const FVector DeepStart(Destination.X, Destination.Y, Bottom.Z);
				const FVector DeepEnd(Destination.X, Destination.Y, Bottom.Z - 300.0);
				if (World->LineTraceSingleByChannel(DeepHit, DeepStart, DeepEnd, ECC_Pawn, GroundParams))
				{
					const USceneComponent* DeepComp = DeepHit.GetComponent();
					UE_LOG(LogMw, Log,
						TEXT("MwSlopeTrace deep probe ref=%u depth=%.1f impact=%s normal=%s hitComp=%s"),
						RefNum, Bottom.Z - DeepHit.ImpactPoint.Z, *DeepHit.ImpactPoint.ToString(),
						*DeepHit.ImpactNormal.ToString(),
						DeepComp != nullptr ? *DeepComp->GetName() : TEXT("none"));
				}
				else
				{
					UE_LOG(LogMw, Log, TEXT("MwSlopeTrace deep probe ref=%u long miss below %s"),
						RefNum, *DeepEnd.ToString());
				}
			}
		}
		return false;
	}
	const double GroundRise = GroundHit.ImpactPoint.Z - Bottom.Z;
	if (bSwimExit)
	{
		// Accept walkable shallows from the normal swimming depth up.
		if (GroundHit.ImpactPoint.Z < *WaterSurfaceZ - SwimFootBelowWaterCm || GroundRise > SwimExitMaxRiseCm)
		{
			if (bFollowTrace)
			{
				FollowTraceLog(TEXT("excessive rise"), GroundHit);
			}
			return false;
		}
	}
	else if (FMath::Abs(GroundRise) > MaxGroundDeltaCm)
	{
		if (bFollowTrace)
		{
			FollowTraceLog(TEXT("excessive rise"), GroundHit);
		}
		return false;
	}

	// The wall sweep: the box shrunk by 4 cm on every axis, so the resting contact on the floor is not a wall. The
	// actor's own component is ignored; the owning AMwCell is not, because it carries the terrain and the walls.
	const FVector SweepExtent(FMath::Max(1.0, Half.X - WallShrinkCm),
		FMath::Max(1.0, Half.Y - WallShrinkCm), FMath::Max(1.0, Half.Z - WallShrinkCm));
	const FVector FinalCentre(Destination.X, Destination.Y, GroundHit.ImpactPoint.Z + Half.Z);
	// A capsule clears shallow ground contours under tall actors while preserving their height and width.
	const double CapsuleRadius = FMath::Max(SweepExtent.X, SweepExtent.Y);
	if (SweepExtent.Z >= 2.0 * CapsuleRadius)
	{
		const FCollisionShape Capsule = FCollisionShape::MakeCapsule(CapsuleRadius, SweepExtent.Z);
		FHitResult CapsuleHit;
		if (World->SweepSingleByChannel(CapsuleHit, Start, FinalCentre, GetComponentQuat(), ECC_Pawn,
			Capsule, GroundParams))
		{
			const bool bDescending = GroundRise < 0.0;
			const bool bCompatibleRiseSupport = CapsuleHit.GetComponent() == GroundHit.GetComponent()
				|| (bDescending
					&& FVector::DotProduct(CapsuleHit.ImpactNormal, GroundHit.ImpactNormal) >= 0.9);
			// A sloped stair skin can start the capsule overlapping well below the probed feet, so the lift is
			// scaled by the slope (depth / normal.Z) to actually clear the overlap instead of a flat 16 cm.
			const bool bRecoveringSupportContact = CapsuleHit.bStartPenetrating
				&& CapsuleHit.PenetrationDepth <= CapsuleRiseCm
				&& CapsuleHit.ImpactNormal.Z >= MinWalkableNormalZ
				&& CapsuleHit.ImpactPoint.Z <= Bottom.Z + MaxGroundDeltaCm;
			const bool bRiseEligible = bRecoveringSupportContact
				|| (bCompatibleRiseSupport
					&& (!CapsuleHit.bStartPenetrating || CapsuleHit.PenetrationDepth <= CapsuleRiseCm)
					&& CapsuleHit.ImpactNormal.Z >= MinWalkableNormalZ
					&& CapsuleHit.ImpactPoint.Z <= FMath::Max(Bottom.Z, GroundHit.ImpactPoint.Z) + CapsuleRiseCm);
			if (!bRiseEligible)
			{
				// The corridor riser: a dry follower blocked by a clean, non-penetrating capsule contact
				// whose impact is 0..45 cm above the bottom of the box (a stair riser, e.g. 34.4 cm) while
				// the ordinary probe at the destination centre still finds flat ground, so the stair lambda
				// is never reached through bOrdinaryGroundFailed. The stair flow is re-run here with the
				// riser hit so the support is probed beyond it; follower-only, dry-only, interior-only.
				const bool bRiserBlocked = bAllowDryFollowerDrop && !bSwimExit
					&& CellKey.StartsWith(TEXT("interior/"))
					&& !CapsuleHit.bStartPenetrating
					&& CapsuleHit.ImpactPoint.Z >= Bottom.Z
					&& CapsuleHit.ImpactPoint.Z <= Bottom.Z + StairMaxRiseCm;
				if (bRiserBlocked && TryDryFollowerStairRise(&CapsuleHit))
				{
					return true;
				}
				// Bounded follower overlap recovery: a dry follower whose capsule starts penetrating a
				// shallow contact is nudged sideways out of the overlap instead of being blocked. The
				// escape direction is the MTD normal (which points OUT of the surface, so it is used
				// as-is, never negated) projected onto XY; the candidate is re-validated with the same
				// ground probe and the same capsule sweep, and a reverse sweep from the candidate back
				// to the start checks the corridor without ignoring the original geometry.
				const double Depth = CapsuleHit.PenetrationDepth;
				const FVector PushDir = FVector(CapsuleHit.Normal.X, CapsuleHit.Normal.Y, 0.0);
				const double PushMag = PushDir.Size();
				const bool bOverlapRecovery = bAllowDryFollowerDrop && !bSwimExit
					&& CapsuleHit.bStartPenetrating
					&& Depth > 0.0 && Depth <= CapsuleRiseCm
					&& PushMag >= 0.75;
				if (bOverlapRecovery)
				{
					// The horizontal distance that clears the overlap along the MTD direction.
					const double EscapeDist = (Depth + 3.0) / PushMag;
					if (EscapeDist > 26.0)
					{
						if (bFollowTrace)
						{
							FollowTraceLog(TEXT("overlap escape rejected: distance"), CapsuleHit);
						}
						return false;
					}
					const FVector EscapeDir = PushDir / PushMag;
					const FVector EscapeXY = Start + FVector(EscapeDir.X, EscapeDir.Y, 0.0) * EscapeDist;
					// The same ground probe as the ordinary step, from the candidate feet +30 to -45.
					FHitResult EscapeGround;
					const FVector ProbeStart(EscapeXY.X, EscapeXY.Y, Start.Z - Half.Z + GroundProbeUpCm);
					const FVector ProbeEnd(EscapeXY.X, EscapeXY.Y, Start.Z - Half.Z - GroundProbeDownCm);
					if (!World->LineTraceSingleByChannel(EscapeGround, ProbeStart, ProbeEnd, ECC_Pawn,
						GroundParams)
						|| EscapeGround.ImpactNormal.Z < MinWalkableNormalZ
						|| FMath::Abs(EscapeGround.ImpactPoint.Z - (Start.Z - Half.Z)) > MaxGroundDeltaCm
						|| (WaterSurfaceZ.IsSet() && EscapeGround.ImpactPoint.Z <= *WaterSurfaceZ))
					{
						if (bFollowTrace)
						{
							FollowTraceLog(TEXT("overlap escape rejected: ground"), EscapeGround);
						}
						return false;
					}
					// The endpoint capsule centre sits on the walkable ground like the ordinary step.
					const FVector EscapeCentre(EscapeXY.X, EscapeXY.Y,
						EscapeGround.ImpactPoint.Z + Half.Z);
					// The endpoint must not itself be blocked: an endpoint overlap test with the
					// same capsule, quaternion, channel and params, with the original component NOT ignored.
					if (World->OverlapBlockingTestByChannel(EscapeCentre, GetComponentQuat(),
						ECC_Pawn, Capsule, GroundParams))
					{
						if (bFollowTrace)
						{
							FollowTraceLog(TEXT("overlap escape rejected: endpoint"), CapsuleHit);
						}
						return false;
					}
					// Reverse sweep from the endpoint back to the start: the corridor is checked
					// without ignoring the original geometry, so a hit must be a clean directional
					// contact on the same component and outward-facing normal, reached only after
					// the capsule has cleared the original surface.
					FHitResult ReverseHit;
					if (World->SweepSingleByChannel(ReverseHit, EscapeCentre, Start, GetComponentQuat(),
						ECC_Pawn, Capsule, GroundParams))
					{
						const bool bCleanReverse = !ReverseHit.bStartPenetrating
							&& ReverseHit.GetComponent() == CapsuleHit.GetComponent()
							&& (CapsuleHit.Item < 0 || ReverseHit.Item == CapsuleHit.Item)
							&& FVector::DotProduct(ReverseHit.Normal, CapsuleHit.Normal) >= 0.5
							&& ReverseHit.Time >= 0.10;
						if (!bCleanReverse)
						{
							if (bFollowTrace)
							{
								FollowTraceLog(TEXT("overlap escape rejected: reverse"), ReverseHit);
							}
							return false;
						}
					}
					// No reverse hit: the endpoint is validated and the original hit was directional.
					if (bFollowTrace)
					{
						FollowTraceLog(TEXT("overlap escape accepted"), CapsuleHit);
					}
					const FVector Step(EscapeCentre.X - Start.X, EscapeCentre.Y - Start.Y,
						EscapeCentre.Z - Start.Z);
					AddWorldOffset(Step, false, nullptr);
					VisualComp->AddWorldOffset(Step, false, nullptr);
					return true;
				}
				if (bFollowTrace)
				{
					FollowTraceLog(TEXT("corridor block CapsuleHit"), CapsuleHit);
				}
				return false;
			}
			const double LiftCm = bRecoveringSupportContact
				? FMath::Min<double>(MaxGroundDeltaCm,
					FMath::Max<double>(CapsuleRiseCm, CapsuleHit.PenetrationDepth / CapsuleHit.ImpactNormal.Z + WallShrinkCm))
				: CapsuleRiseCm;
			const FVector Rise(0.0, 0.0, LiftCm);
			// Sweep horizontally above the upper support first, then descend, so a step is not clipped while lowering.
			const FVector RaisedEnd(FinalCentre.X, FinalCentre.Y,
				FMath::Max(Start.Z, FinalCentre.Z) + LiftCm);
			FHitResult UpHit;
			if (World->SweepSingleByChannel(UpHit, Start, Start + Rise, GetComponentQuat(), ECC_Pawn,
				Capsule, GroundParams))
			{
				// The raised sweep still checks the full capsule after separating from shallow support contact.
				const bool bLeavesSupport = CapsuleHit.bStartPenetrating && UpHit.bStartPenetrating
					&& (UpHit.GetComponent() == GroundHit.GetComponent()
						|| (bRecoveringSupportContact && UpHit.GetComponent() == CapsuleHit.GetComponent()))
					&& UpHit.ImpactNormal.Z >= MinWalkableNormalZ
					&& UpHit.PenetrationDepth <= CapsuleRiseCm
					&& UpHit.ImpactPoint.Z <= Bottom.Z + (bRecoveringSupportContact ? MaxGroundDeltaCm : CapsuleRiseCm);
				if (!bLeavesSupport)
				{
					if (bFollowTrace)
					{
						FollowTraceLog(TEXT("corridor block UpHit"), UpHit);
					}
					return false;
				}
			}
			if (World->SweepTestByChannel(Start + Rise, RaisedEnd, GetComponentQuat(), ECC_Pawn,
					Capsule, GroundParams))
			{
				if (bFollowTrace)
				{
					FHitResult CorridorHit;
					World->SweepSingleByChannel(CorridorHit, Start + Rise, RaisedEnd, GetComponentQuat(),
						ECC_Pawn, Capsule, GroundParams);
					FollowTraceLog(TEXT("corridor block CorridorHit"), CorridorHit);
				}
				return false;
			}
			// The landing sweep resolves the capsule centre on the walkable support.
			FHitResult DownHit;
			double StepCentreZ = FinalCentre.Z;
			if (World->SweepSingleByChannel(DownHit, RaisedEnd, FinalCentre, GetComponentQuat(),
				ECC_Pawn, Capsule, GroundParams))
			{
				// Exterior caps can settle onto contiguous walkable patches when a downward capsule sweep hits the next piece before its centre line.
				const bool bCompatibleSupport = DownHit.GetComponent() == GroundHit.GetComponent()
					|| (bRecoveringSupportContact && DownHit.GetComponent() == CapsuleHit.GetComponent())
					|| ((WaterSurfaceZ.IsSet() || bDescending)
						&& FVector::DotProduct(DownHit.ImpactNormal, GroundHit.ImpactNormal) >= 0.9);
				const bool bSafeDown = !DownHit.bStartPenetrating
					&& bCompatibleSupport
					&& DownHit.ImpactNormal.Z >= MinWalkableNormalZ
					&& DownHit.Location.Z >= FinalCentre.Z
					&& DownHit.Location.Z <= RaisedEnd.Z
					&& FMath::Abs(DownHit.Location.Z - Start.Z) <= (bSwimExit ? SwimExitMaxRiseCm : MaxGroundDeltaCm);
				if (!bSafeDown)
				{
					if (bFollowTrace)
					{
						FollowTraceLog(TEXT("corridor block DownHit"), DownHit);
					}
					return false;
				}
				StepCentreZ = DownHit.Location.Z;
			}
			const FVector Step(HorizontalDelta.X, HorizontalDelta.Y, StepCentreZ - Start.Z);
			AddWorldOffset(Step, false, nullptr);
			VisualComp->AddWorldOffset(Step, false, nullptr);
			return true;
		}
	}
	else
	{
		FHitResult WallHit;
		if (World->SweepSingleByChannel(WallHit, Start, FinalCentre, GetComponentQuat(), ECC_Pawn,
			FCollisionShape::MakeBox(SweepExtent), GroundParams))
		{
			// A corner of the original box can touch a walkable slope while its centre is grounded.
			// An initial overlap is eligible for the smaller sweep only on the confirmed support.
			const bool bTouchesSupport = WallHit.GetComponent() == GroundHit.GetComponent();
			const bool bSlopeRetry = !bSwimExit
				&& WallHit.ImpactNormal.Z >= MinWalkableNormalZ
				&& (!WallHit.bStartPenetrating || bTouchesSupport)
				&& WallHit.ImpactPoint.Z <= FMath::Max(Bottom.Z, GroundHit.ImpactPoint.Z) + SlopeStepFeetToleranceCm;
			if (!bSlopeRetry)
			{
				if (bFollowTrace)
				{
					FollowTraceLog(TEXT("corridor block WallHit"), WallHit);
				}
				return false;
			}
			const double RetryLift = FMath::Min<double>(SlopeStepRetryLiftCm, SweepExtent.Z - 1.0);
			const FVector Lift(0.0, 0.0, RetryLift);
			const FVector RetryExtent(SweepExtent.X, SweepExtent.Y, SweepExtent.Z - RetryLift);
			if (World->SweepTestByChannel(Start + Lift, FinalCentre + Lift, GetComponentQuat(), ECC_Pawn,
				FCollisionShape::MakeBox(RetryExtent), GroundParams))
			{
				if (bFollowTrace)
				{
					FHitResult RetryHit;
					World->SweepSingleByChannel(RetryHit, Start + Lift, FinalCentre + Lift,
						GetComponentQuat(), ECC_Pawn, FCollisionShape::MakeBox(RetryExtent), GroundParams);
					FollowTraceLog(TEXT("corridor block RetryHit"), RetryHit);
				}
				return false;
			}
		}
	}

	// The step: the box and its visual translated by the identical FVector, no rotation.
	const FVector Step(HorizontalDelta.X, HorizontalDelta.Y, GroundHit.ImpactPoint.Z - Bottom.Z);
	AddWorldOffset(Step, false, nullptr);
	VisualComp->AddWorldOffset(Step, false, nullptr);
	return true;
}

bool UMwActorColliderComponent::TryStepForFollower(const FVector& HorizontalDelta, TOptional<double> WaterSurfaceZ,
	bool bPreferDryRoute, TOptional<double> SwimTargetBottomZ)
{
	/* The dry-route preference: while the caller reports the player grounded above water and the bottom of
	   this box is still at or above the water surface, the follower must not shortcut through water. A step
	   whose destination ground lies beneath the surface is rejected before any movement, and the surface
	   motion below is never taken. A body already in the water (bottom below the surface) keeps the ordinary
	   behavior, so the recovery of existing swimmers is untouched. */
	bool bDryRoute = bPreferDryRoute && WaterSurfaceZ.IsSet();
	if (bDryRoute)
	{
		bDryRoute = GetComponentLocation().Z - GetScaledBoxExtent().Z >= *WaterSurfaceZ;
	}
	if (bDryRoute)
	{
		// Reject a landing beneath the water surface before movement: the same ground probe as the step
		// below (destination XY, bottom +30 cm to -45 cm, this component ignored). A miss or a surface at
		// or above the water leaves the ordinary step to decide; nothing moves on a rejection.
		UWorld* DryWorld = GetWorld();
		const FVector DryBottom = GetComponentLocation()
			- FVector(0.0, 0.0, GetScaledBoxExtent().Z);
		const FVector DryDest(DryBottom.X + HorizontalDelta.X, DryBottom.Y + HorizontalDelta.Y, DryBottom.Z);
		FHitResult DryGround;
		FCollisionQueryParams DryParams(SCENE_QUERY_STAT(MwActorStep), false);
		DryParams.AddIgnoredComponent(this);
		if (DryWorld != nullptr
			&& DryWorld->LineTraceSingleByChannel(DryGround,
				DryDest + FVector(0.0, 0.0, GroundProbeUpCm),
				DryDest - FVector(0.0, 0.0, GroundProbeDownCm),
				ECC_Pawn, DryParams)
			&& DryGround.ImpactPoint.Z < *WaterSurfaceZ)
		{
			return false;
		}
	}

	// The ordinary step first, with the water surface passed through for the swim exit.
	if (TryStepOnGround(HorizontalDelta, WaterSurfaceZ, true))
	{
		return true;
	}
	// The dry-route preference never enters the surface motion: no swimming while the follower is dry.
	if (bDryRoute)
	{
		return false;
	}
	// The surface motion below is only for water: without a water surface there is nothing to swim out of.
	if (!WaterSurfaceZ.IsSet())
	{
		return false;
	}
	const double WaterZ = *WaterSurfaceZ;

	// A real movable, query-answering body with a visual: flying (non-movable) bodies never move.
	UWorld* World = GetWorld();
	USkeletalMeshComponent* VisualComp = Visual.Get();
	if (World == nullptr || VisualComp == nullptr || Mobility != EComponentMobility::Movable
		|| !IsQueryCollisionEnabled())
	{
		return false;
	}
	// The horizontal movement must be finite and nonzero.
	const FVector Horizontal(HorizontalDelta.X, HorizontalDelta.Y, 0.0);
	if (!FMath::IsFinite(Horizontal.X) || !FMath::IsFinite(Horizontal.Y) || Horizontal.IsNearlyZero())
	{
		return false;
	}

	// The bottom of the box must be in the water band: between the surface minus 320 cm and plus 45 cm.
	const FVector Start = GetComponentLocation();
	const FVector Half = GetScaledBoxExtent();
	const double BottomZ = Start.Z - Half.Z;
	if (BottomZ < WaterZ - SwimBodyBelowWaterCm || BottomZ > WaterZ + SwimBodyAboveWaterCm)
	{
		return false;
	}

	/* Surface motion aims the feet 65 cm below the water plane, clamped explicitly to a depth of
	   65..320 cm below the surface. A shallow bank can block the descent while leaving a clear
	   horizontal path into deeper water. The deeper optional target is used only when the body is
	   already submerged (bottom at or below the surface minus 65 cm), the target is finite, and real
	   water exists (the surface gate above); when the target is absent the ordinary 65 cm depth
	   applies, so a body within the deeper band still recovers upward. */
	double TargetFeetZ = WaterZ - SwimFootBelowWaterCm;
	if (SwimTargetBottomZ.IsSet() && BottomZ <= WaterZ - SwimFootBelowWaterCm + 1.0
		&& FMath::IsFinite(*SwimTargetBottomZ))
	{
		TargetFeetZ = *SwimTargetBottomZ;
	}
	TargetFeetZ = FMath::Clamp(TargetFeetZ, WaterZ - SwimMaxDepthBelowWaterCm, WaterZ - SwimFootBelowWaterCm);
	const double Vertical = FMath::Clamp(TargetFeetZ - BottomZ, -SwimMaxStepZCm, SwimMaxStepZCm);
	FVector Step(Horizontal.X, Horizontal.Y, Vertical);
	const FVector Extent(FMath::Max(1.0, Half.X - 2.0), FMath::Max(1.0, Half.Y - 2.0),
		FMath::Max(1.0, Half.Z - 2.0));
	const double Radius = FMath::Max(Extent.X, Extent.Y);
	const FCollisionShape Shape = Extent.Z >= 2.0 * Radius
		? FCollisionShape::MakeCapsule(Radius, Extent.Z) : FCollisionShape::MakeBox(Extent);
	FCollisionQueryParams SweepParams(SCENE_QUERY_STAT(MwActorStep), false);
	SweepParams.AddIgnoredComponent(this);
	if (World->SweepTestByChannel(Start, Start + Step, GetComponentQuat(), ECC_Pawn, Shape, SweepParams))
	{
		/* Even when the combined sweep is blocked, a submerged swimmer tracking a deeper target may
		   continue with the plain horizontal step if that step is clear (e.g. under an overhang while
		   ascending toward the target); the both-blocked branch below still applies otherwise. */
		if (Vertical == 0.0
			|| (Vertical > 0.0 && (!SwimTargetBottomZ.IsSet() || BottomZ > WaterZ - SwimFootBelowWaterCm + 1.0))
			|| World->SweepTestByChannel(Start, Start + Horizontal, GetComponentQuat(), ECC_Pawn, Shape, SweepParams))
		{
			/* Both the combined XY+Z step and the horizontal fallback are blocked. A pure downward
			   displacement of at most one 16 cm step is allowed only when a depth target exists, the
			   body is already at least 65 cm below the surface, the vertical part is negative, and
			   the vertical sweep itself is clear; otherwise nothing moves and no unchecked
			   displacement is ever taken. */
			const FVector DownStep(0.0, 0.0, Vertical);
			const bool bDownAllowed = SwimTargetBottomZ.IsSet()
				&& BottomZ <= WaterZ - SwimFootBelowWaterCm + 1.0
				&& Vertical < 0.0
				&& !World->SweepTestByChannel(Start, Start + DownStep, GetComponentQuat(), ECC_Pawn, Shape, SweepParams);
			if (!bDownAllowed)
			{
				return false;
			}
			Step = DownStep;
		}
		else
		{
			Step = Horizontal;
		}
	}

	// The step: the box and its visual translated by the identical FVector, no rotation.
	AddWorldOffset(Step, false, nullptr);
	VisualComp->AddWorldOffset(Step, false, nullptr);
	return true;
}
