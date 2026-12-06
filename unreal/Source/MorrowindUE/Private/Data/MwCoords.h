#pragma once

#include "CoreMinimal.h"

// The coordinate contract between Morrowind and Unreal (tools/tes3tool/coords.py; spec of the scene, 5.2).
namespace MwCoords
{
	constexpr double UnitsToCm = 1.42875;
	constexpr double CellSize = 8192.0;
	constexpr double MinScale = 0.5;
	constexpr double MaxScale = 2.0;
	// One GLB unit is 100 Morrowind units.
	constexpr float GlbToCm = 142.875f;

	FVector ToUePosition(const FVector& MwPos);
	FVector ToMwPosition(const FVector& UePos);
	// Exterior cell that contains a Morrowind position.
	FIntPoint GridOf(const FVector& MwPos);
	FQuat ToUeRotation(const FVector& RotDeg);
	/* The angles of ESM::Position::rot back from the rotation of a built component: the inverse of
	   ToUeRotation, so a component placed with RefTransform gives its own three degrees back. The degrees are
	   not wrapped: what the file wrote is what comes back (plus the rounding of the float the component keeps). */
	FVector ToMwRotation(const FQuat& Q);
	double ClampScale(double Scale);
	FTransform RefTransform(const FVector& MwPos, const FVector& RotDeg, double Scale);
	// South-west corner of an exterior cell: where its terrain mesh stands.
	FVector CellOrigin(FIntPoint Grid);
	// Yaw of a viewer with Morrowind rotation rot_z (Morrowind actors face +Y at zero).
	double PlayerYaw(double RotZDeg);
	// Cache GLB axes (Blender glTF export) to Unreal: (x, y, z) -> (x, z, y), positions in cm.
	FVector3f GlbToUe(const FVector3f& Glb);
	FVector3f GlbDirToUe(const FVector3f& Dir);
}
