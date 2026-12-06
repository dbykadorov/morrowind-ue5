#include "Data/MwTangents.h"

namespace
{
	// The same vector made unit, or false when it is too short to name a direction at all.
	bool MakeUnit(FVector3f& V)
	{
		const float Len = V.Size();
		if (Len <= 1e-8f)
		{
			return false;
		}
		V /= Len;
		return true;
	}

	// A unit vector at right angles to the unit normal N: N crossed with Z, or with Y when Z is nearly N itself.
	FVector3f Perpendicular(const FVector3f& N)
	{
		FVector3f T = N.Cross(FVector3f(0.0f, 0.0f, 1.0f));
		if (!MakeUnit(T))
		{
			T = N.Cross(FVector3f(0.0f, 1.0f, 0.0f));
			MakeUnit(T);
		}
		return T;
	}
}

void MwComputeTangents(TConstArrayView<FVector3f> Positions, TConstArrayView<FVector3f> Normals, TConstArrayView<FVector2f> UVs,
	TConstArrayView<uint32> Indices, TArray<FVector3f>& OutTangents, TArray<float>& OutSigns)
{
	const int32 VertCount = Positions.Num();
	const int32 UvCount = UVs.Num();

	// The summed tangent and binormal of every triangle that touches a vertex, in the direction of increasing U and V.
	// Init, not SetNum: the sums start at zero and are added into, so they must be filled, not just sized.
	TArray<FVector3f> SumT;
	TArray<FVector3f> SumB;
	const FVector3f Zero(0.0f, 0.0f, 0.0f);
	SumT.Init(Zero, VertCount);
	SumB.Init(Zero, VertCount);

	for (int32 Tri = 0; Tri + 2 < Indices.Num(); Tri += 3)
	{
		const uint32 I0 = Indices[Tri];
		const uint32 I1 = Indices[Tri + 1];
		const uint32 I2 = Indices[Tri + 2];
		// A triangle naming a vertex with no position or no UV of its own is skipped whole, along with that index.
		if (I0 >= static_cast<uint32>(VertCount) || I1 >= static_cast<uint32>(VertCount) || I2 >= static_cast<uint32>(VertCount) ||
			I0 >= static_cast<uint32>(UvCount) || I1 >= static_cast<uint32>(UvCount) || I2 >= static_cast<uint32>(UvCount))
		{
			continue;
		}

		const FVector3f& P0 = Positions[I0];
		const FVector3f& P1 = Positions[I1];
		const FVector3f& P2 = Positions[I2];
		const FVector2f& U0 = UVs[I0];
		const FVector2f& U1 = UVs[I1];
		const FVector2f& U2 = UVs[I2];

		const FVector3f E1 = P1 - P0;
		const FVector3f E2 = P2 - P0;
		const float Du1 = U1.X - U0.X;
		const float Dv1 = U1.Y - U0.Y;
		const float Du2 = U2.X - U0.X;
		const float Dv2 = U2.Y - U0.Y;

		// The UV area of the triangle: without it there is no way to tell which way U and V run across it.
		const float D = Du1 * Dv2 - Du2 * Dv1;
		if (FMath::Abs(D) < 1e-12f)
		{
			continue;
		}
		const float R = 1.0f / D;

		const FVector3f T = (E1 * Dv2 - E2 * Dv1) * R;
		const FVector3f B = (E2 * Du1 - E1 * Du2) * R;

		SumT[I0] += T;
		SumT[I1] += T;
		SumT[I2] += T;
		SumB[I0] += B;
		SumB[I1] += B;
		SumB[I2] += B;
	}

	OutTangents.Init(Zero, VertCount);
	OutSigns.Init(1.0f, VertCount);

	for (int32 V = 0; V < VertCount; ++V)
	{
		// The normal of the vertex, when it has one worth the name.
		FVector3f N(0.0f, 0.0f, 1.0f);
		bool bHasNormal = false;
		if (V < Normals.Num())
		{
			FVector3f Cand = Normals[V];
			if (MakeUnit(Cand))
			{
				N = Cand;
				bHasNormal = true;
			}
		}

		if (bHasNormal)
		{
			// Take the part of the summed tangent that lies in the plane of the normal: that is the direction U runs
			// across the surface here. A vertex no usable triangle touches lands in the fallback below.
			FVector3f T = SumT[V] - N * N.Dot(SumT[V]);
			if (!MakeUnit(T))
			{
				OutTangents[V] = Perpendicular(N);
				OutSigns[V] = 1.0f;
			}
			else
			{
				OutTangents[V] = T;
				// The sign that makes the binormal, Cross(N, T) turned by it, point along increasing V.
				OutSigns[V] = N.Cross(T).Dot(SumB[V]) < 0.0f ? -1.0f : 1.0f;
			}
		}
		else
		{
			// No normal to project against: the summed tangent as it is, or X when there is none at all.
			FVector3f T = SumT[V];
			if (!MakeUnit(T))
			{
				T = FVector3f(1.0f, 0.0f, 0.0f);
			}
			OutTangents[V] = T;
			OutSigns[V] = 1.0f;
		}
	}
}
