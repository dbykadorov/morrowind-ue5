#include "Data/MwCoords.h"

namespace
{
	struct FMat3
	{
		double M[3][3];
	};

	FMat3 Mul(const FMat3& A, const FMat3& B)
	{
		FMat3 R;
		for (int32 I = 0; I < 3; ++I)
		{
			for (int32 J = 0; J < 3; ++J)
			{
				R.M[I][J] = A.M[I][0] * B.M[0][J] + A.M[I][1] * B.M[1][J] + A.M[I][2] * B.M[2][J];
			}
		}
		return R;
	}

	FMat3 RotX(double A) { const double C = FMath::Cos(A), S = FMath::Sin(A); return {{{1, 0, 0}, {0, C, -S}, {0, S, C}}}; }
	FMat3 RotY(double A) { const double C = FMath::Cos(A), S = FMath::Sin(A); return {{{C, 0, S}, {0, 1, 0}, {-S, 0, C}}}; }
	FMat3 RotZ(double A) { const double C = FMath::Cos(A), S = FMath::Sin(A); return {{{C, -S, 0}, {S, C, 0}, {0, 0, 1}}}; }

	// coords.py matrix_to_quat, branch for branch: the same sign of the quaternion as Python.
	FQuat MatrixToQuat(const FMat3& Mat)
	{
		const auto& M = Mat.M;
		const double Trace = M[0][0] + M[1][1] + M[2][2];
		if (Trace > 0.0)
		{
			const double S = FMath::Sqrt(Trace + 1.0) * 2.0;
			return FQuat((M[2][1] - M[1][2]) / S, (M[0][2] - M[2][0]) / S, (M[1][0] - M[0][1]) / S, 0.25 * S);
		}
		if (M[0][0] > M[1][1] && M[0][0] > M[2][2])
		{
			const double S = FMath::Sqrt(1.0 + M[0][0] - M[1][1] - M[2][2]) * 2.0;
			return FQuat(0.25 * S, (M[0][1] + M[1][0]) / S, (M[0][2] + M[2][0]) / S, (M[2][1] - M[1][2]) / S);
		}
		if (M[1][1] > M[2][2])
		{
			const double S = FMath::Sqrt(1.0 + M[1][1] - M[0][0] - M[2][2]) * 2.0;
			return FQuat((M[0][1] + M[1][0]) / S, 0.25 * S, (M[1][2] + M[2][1]) / S, (M[0][2] - M[2][0]) / S);
		}
		const double S = FMath::Sqrt(1.0 + M[2][2] - M[0][0] - M[1][1]) * 2.0;
		return FQuat((M[0][2] + M[2][0]) / S, (M[1][2] + M[2][1]) / S, 0.25 * S, (M[1][0] - M[0][1]) / S);
	}
}

namespace MwCoords
{
	FVector ToUePosition(const FVector& MwPos)
	{
		return FVector(MwPos.X * UnitsToCm, -MwPos.Y * UnitsToCm, MwPos.Z * UnitsToCm);
	}

	FQuat ToUeRotation(const FVector& RotDeg)
	{
		// OpenMW: v' = Rx(-x) * Ry(-y) * Rz(-z) * v; then M * R * M with M = diag(1, -1, 1).
		const FMat3 R = Mul(RotX(-FMath::DegreesToRadians(RotDeg.X)),
			Mul(RotY(-FMath::DegreesToRadians(RotDeg.Y)), RotZ(-FMath::DegreesToRadians(RotDeg.Z))));
		FMat3 U;
		for (int32 I = 0; I < 3; ++I)
		{
			for (int32 J = 0; J < 3; ++J)
			{
				U.M[I][J] = R.M[I][J] * (((I == 1) != (J == 1)) ? -1.0 : 1.0);
			}
		}
		return MatrixToQuat(U);
	}

	double ClampScale(double Scale)
	{
		return FMath::Clamp(Scale, MinScale, MaxScale);
	}

	FTransform RefTransform(const FVector& MwPos, const FVector& RotDeg, double Scale)
	{
		return FTransform(ToUeRotation(RotDeg), ToUePosition(MwPos), FVector(ClampScale(Scale)));
	}

	FVector CellOrigin(FIntPoint Grid)
	{
		return ToUePosition(FVector(Grid.X * CellSize, Grid.Y * CellSize, 0.0));
	}

	double PlayerYaw(double RotZDeg)
	{
		return RotZDeg - 90.0;
	}

	FVector3f GlbToUe(const FVector3f& Glb)
	{
		return FVector3f(Glb.X, Glb.Z, Glb.Y) * GlbToCm;
	}

	FVector3f GlbDirToUe(const FVector3f& Dir)
	{
		return FVector3f(Dir.X, Dir.Z, Dir.Y);
	}
}

FVector MwCoords::ToMwPosition(const FVector& UePos)
{
	return FVector(UePos.X / UnitsToCm, -UePos.Y / UnitsToCm, UePos.Z / UnitsToCm);
}

FIntPoint MwCoords::GridOf(const FVector& MwPos)
{
	return FIntPoint(FMath::FloorToInt32(MwPos.X / CellSize), FMath::FloorToInt32(MwPos.Y / CellSize));
}

FVector MwCoords::ToMwRotation(const FQuat& Q)
{
	/* The math matrix (column vectors) of the quaternion - the same expansion of a quaternion that
	   MatrixToQuat above turns into one, so the two are exact inverses of each other. */
	const double X = Q.X, Y = Q.Y, Z = Q.Z, W = Q.W;
	FMat3 U = {{
		{1.0 - 2.0 * (Y * Y + Z * Z), 2.0 * (X * Y - Z * W), 2.0 * (X * Z + Y * W)},
		{2.0 * (X * Y + Z * W), 1.0 - 2.0 * (X * X + Z * Z), 2.0 * (Y * Z - X * W)},
		{2.0 * (X * Z - Y * W), 2.0 * (Y * Z + X * W), 1.0 - 2.0 * (X * X + Y * Y)},
	}};
	// ToUeRotation built UE's matrix as M * R * M with M = diag(1,-1,1); M is its own inverse, so the
	// OpenMW matrix R comes back the same way it went in.
	FMat3 R;
	for (int32 I = 0; I < 3; ++I)
	{
		for (int32 J = 0; J < 3; ++J)
		{
			R.M[I][J] = U.M[I][J] * (((I == 1) != (J == 1)) ? -1.0 : 1.0);
		}
	}
	/* R = Rx(a) * Ry(b) * Rz(c) with the three rotations of above: its first row is
	   [Cb*Cc, -Cb*Sc, Sb], R[1][2] is **-Sa*Cb** (row 1 of Rx is [0, Ca, -Sa], column 2 of Ry*Rz is
	   [Sb, 0, Cb]) and R[2][2] is Ca*Cb. The angles of the file are (-a, -b, -c). */
	const double Sb = FMath::Clamp(R.M[0][2], -1.0, 1.0);
	const double B = FMath::Asin(Sb);
	const double Cb = FMath::Cos(B);
	double A = 0.0;
	double C = 0.0;
	if (Cb > 1e-6)
	{
		A = FMath::Atan2(-R.M[1][2], R.M[2][2]);
		C = FMath::Atan2(-R.M[0][1], R.M[0][0]);
	}
	else
	{
		// A pitch of +-90: only a+c (Sb=1) or c-a (Sb=-1) is fixed, so the roll takes the pair and yaw stays 0.
		A = -FMath::Atan2(R.M[1][0], R.M[1][1]);
	}
	return FVector(FMath::RadiansToDegrees(-A), FMath::RadiansToDegrees(-B), FMath::RadiansToDegrees(-C));
}
