#pragma once

#include "CoreMinimal.h"

enum class EMwDoorState : uint8 { Closed, Opening, Open, Closing };

struct FMwDoorSwing
{
	EMwDoorState State = EMwDoorState::Closed;
	double AngleDeg = 0.0;
};

inline constexpr double MwDoorOpenDeg = 90.0;
inline constexpr double MwDoorSpeedDegPerSec = 90.0;

void MwDoorUse(FMwDoorSwing& Door);
double MwDoorNextAngle(const FMwDoorSwing& Door, double DeltaSeconds);
bool MwDoorStep(FMwDoorSwing& Door, double DeltaSeconds, bool bBlocked);
const TCHAR* MwDoorUseLabel(const FMwDoorSwing& Door);
