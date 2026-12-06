#include "Data/MwDoorSwing.h"

void MwDoorUse(FMwDoorSwing& Door)
{
	switch (Door.State)
	{
	case EMwDoorState::Closed:
		Door.State = EMwDoorState::Opening;
		break;
	case EMwDoorState::Open:
		Door.State = EMwDoorState::Closing;
		break;
	case EMwDoorState::Opening:
		Door.State = EMwDoorState::Closing;
		break;
	case EMwDoorState::Closing:
		Door.State = EMwDoorState::Opening;
		break;
	}
}

double MwDoorNextAngle(const FMwDoorSwing& Door, double DeltaSeconds)
{
	double Angle = Door.AngleDeg;
	switch (Door.State)
	{
	case EMwDoorState::Opening:
		Angle += MwDoorSpeedDegPerSec * DeltaSeconds;
		if (Angle > MwDoorOpenDeg)
		{
			Angle = MwDoorOpenDeg;
		}
		break;
	case EMwDoorState::Closing:
		Angle -= MwDoorSpeedDegPerSec * DeltaSeconds;
		if (Angle < 0.0)
		{
			Angle = 0.0;
		}
		break;
	default:
		break;
	}
	return Angle;
}

bool MwDoorStep(FMwDoorSwing& Door, double DeltaSeconds, bool bBlocked)
{
	if (Door.State == EMwDoorState::Closed || Door.State == EMwDoorState::Open)
	{
		return false;
	}

	if (bBlocked)
	{
		if (Door.State == EMwDoorState::Opening)
		{
			Door.State = EMwDoorState::Closing;
		}
		else if (Door.State == EMwDoorState::Closing)
		{
			Door.State = EMwDoorState::Opening;
		}
		return true;
	}

	double NextAngle = MwDoorNextAngle(Door, DeltaSeconds);
	Door.AngleDeg = NextAngle;

	if (Door.State == EMwDoorState::Opening)
	{
		if (NextAngle >= MwDoorOpenDeg - 1e-9)
		{
			Door.AngleDeg = MwDoorOpenDeg;
			Door.State = EMwDoorState::Open;
			return false;
		}
	}
	else if (Door.State == EMwDoorState::Closing)
	{
		if (NextAngle <= 1e-9)
		{
			Door.AngleDeg = 0.0;
			Door.State = EMwDoorState::Closed;
			return false;
		}
	}

	return true;
}

const TCHAR* MwDoorUseLabel(const FMwDoorSwing& Door)
{
	if (Door.State == EMwDoorState::Closed || Door.State == EMwDoorState::Closing)
	{
		return TEXT("Open");
	}
	return TEXT("Close");
}
