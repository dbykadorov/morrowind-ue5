#include "Data/MwNormalMap.h"

#include <vector>

// The normal map of a colour texture (runtime step 33): the height is the luminance with its own blurred self
// subtracted, so the baked light of a texture drops out and only its relief stays; the slopes of that height at three
// scales give the normal. Everything wraps around, so a tiling texture has no seam inside.

namespace
{
	// The srgb weights of the luminance.
	const double LumaR = 0.2126;
	const double LumaG = 0.7152;
	const double LumaB = 0.0722;

	// The scales of the slope and their weights: the fine grain and the shapes of stones and planks a few dozen
	// pixels wide (the probe of 08.11.2026 showed three scales up to 4 pixels too faint on textures of 1024-2048).
	const int32 NumScales = 5;
	const int32 SlopeScale[NumScales] = {1, 2, 4, 8, 16};
	const double SlopeWeight[NumScales] = {0.3, 0.25, 0.2, 0.15, 0.1};

	// The gain that turns the slopes of a 0..1 height into the tilt of a bump map.
	const double SlopeGain = 8.0;

	// The share of the alpha below which a pixel gives no height of its own.
	const int32 AlphaMask = 128;

	// x outside 0..N-1 becomes (x mod N + N) mod N.
	int32 WrapCoord(int32 X, int32 N)
	{
		const int32 M = X % N;
		return M < 0 ? M + N : M;
	}

	// A component of a unit normal as a byte: round((v * 0.5 + 0.5) * 255), clamped to the byte range.
	uint8 EncodeNormalByte(double V)
	{
		// The value is clamped to 0..255 first, so adding a half and cutting off the fraction is the rounding.
		return static_cast<uint8>(FMath::Clamp((V * 0.5 + 0.5) * 255.0, 0.0, 255.0) + 0.5);
	}

	// The bytes of a normal of a mip: B = X, G = Y, R = Z, A = 255.
	void WriteNormal(FMwImageMip& Mip, int32 X, int32 Y, double Nx, double Ny, double Nz)
	{
		const int32 I = (Y * Mip.Width + X) * 4;
		Mip.Bgra[I] = EncodeNormalByte(Nx);
		Mip.Bgra[I + 1] = EncodeNormalByte(Ny);
		Mip.Bgra[I + 2] = EncodeNormalByte(Nz);
		Mip.Bgra[I + 3] = 255;
	}

	// The normal of a pixel of a mip, read back from its bytes.
	void ReadNormal(const FMwImageMip& Mip, int32 X, int32 Y, double& OutX, double& OutY, double& OutZ)
	{
		const int32 I = (Y * Mip.Width + X) * 4;
		OutX = Mip.Bgra[I] / 255.0 * 2.0 - 1.0;
		OutY = Mip.Bgra[I + 1] / 255.0 * 2.0 - 1.0;
		OutZ = Mip.Bgra[I + 2] / 255.0 * 2.0 - 1.0;
	}

	// The box blur of Field with radius Radius over a torus: two separable passes with running sums, so that the cost
	// does not grow with the square of the radius.
	void BoxBlurWrap(std::vector<double>& Field, int32 W, int32 H, int32 Radius, std::vector<double>& Work)
	{
		const double Window = 2.0 * Radius + 1.0;
		for (int32 Y = 0; Y < H; ++Y)
		{
			const int32 Row = Y * W;
			double Sum = 0.0;
			for (int32 D = -Radius; D <= Radius; ++D)
			{
				Sum += Field[Row + WrapCoord(D, W)];
			}
			for (int32 X = 0; X < W; ++X)
			{
				Work[Row + X] = Sum / Window;
				Sum += Field[Row + WrapCoord(X + Radius + 1, W)] - Field[Row + WrapCoord(X - Radius, W)];
			}
		}
		for (int32 X = 0; X < W; ++X)
		{
			double Sum = 0.0;
			for (int32 D = -Radius; D <= Radius; ++D)
			{
				Sum += Work[WrapCoord(D, H) * W + X];
			}
			for (int32 Y = 0; Y < H; ++Y)
			{
				Field[Y * W + X] = Sum / Window;
				Sum += Work[WrapCoord(Y + Radius + 1, H) * W + X] - Work[WrapCoord(Y - Radius, H) * W + X];
			}
		}
	}
}

bool MwBuildNormalMap(const FMwImageMip& Top, float Strength, FMwImage& Out)
{
	const int32 W = Top.Width;
	const int32 H = Top.Height;
	if (W <= 0 || H <= 0 || static_cast<int64>(Top.Bgra.Num()) != static_cast<int64>(W) * H * 4)
	{
		return false;
	}

	// a) The luminance of every pixel and the mask of the opaque ones.
	std::vector<double> Luma(static_cast<size_t>(W) * H, 0.5);
	std::vector<uint8> Opaque(static_cast<size_t>(W) * H, 0);
	double SumAll = 0.0;
	int64 CountAll = 0;
	for (int32 Y = 0; Y < H; ++Y)
	{
		for (int32 X = 0; X < W; ++X)
		{
			const int32 I = (Y * W + X) * 4;
			const double B = Top.Bgra[I];
			const double G = Top.Bgra[I + 1];
			const double R = Top.Bgra[I + 2];
			const int64 P = static_cast<int64>(Y) * W + X;
			Luma[P] = (LumaR * R + LumaG * G + LumaB * B) / 255.0;
			if (Top.Bgra[I + 3] >= AlphaMask)
			{
				Opaque[P] = 1;
				SumAll += Luma[P];
				++CountAll;
			}
		}
	}

	// b) The height of the mask: a transparent pixel takes the mean luminance of its opaque neighbours, so that the
	// edge of a leaf makes no cliff; with no opaque pixel at all it takes the mean of the image, or 0.5.
	std::vector<double> Height(static_cast<size_t>(W) * H, 0.5);
	for (int32 Y = 0; Y < H; ++Y)
	{
		for (int32 X = 0; X < W; ++X)
		{
			const int64 P = static_cast<int64>(Y) * W + X;
			if (Opaque[P])
			{
				Height[P] = Luma[P];
				continue;
			}
			double Sum = 0.0;
			int32 Count = 0;
			for (int32 DY = -1; DY <= 1; ++DY)
			{
				for (int32 DX = -1; DX <= 1; ++DX)
				{
					const int64 Q = static_cast<int64>(WrapCoord(Y + DY, H)) * W + WrapCoord(X + DX, W);
					if (Opaque[Q])
					{
						Sum += Luma[Q];
						++Count;
					}
				}
			}
			if (Count > 0)
			{
				Height[P] = Sum / Count;
			}
			else
			{
				Height[P] = CountAll > 0 ? SumAll / static_cast<double>(CountAll) : 0.5;
			}
		}
	}

	// c) The relief: the height minus its own strong blur, which drops the baked light and keeps the detail.
	const int32 Radius = FMath::Max(1, FMath::Max(W, H) / 8);
	std::vector<double> Work(static_cast<size_t>(W) * H, 0.0);
	std::vector<double> Blur = Height;
	BoxBlurWrap(Blur, W, H, Radius, Work);
	for (size_t P = 0; P < Height.size(); ++P)
	{
		Height[P] -= Blur[P];
	}

	// d) The normal of every pixel from the slopes of the relief at three scales. The strength of the rule scales the
	// tilt; the Z axis stays 1 before the normalising, so a flat pixel is exactly (0, 0, 1).
	FMwImage Built;
	FMwImageMip& Mip0 = Built.Mips.AddDefaulted_GetRef();
	Mip0.Width = W;
	Mip0.Height = H;
	Mip0.Bgra.SetNum(W * H * 4);
	const double S = Strength;
	for (int32 Y = 0; Y < H; ++Y)
	{
		for (int32 X = 0; X < W; ++X)
		{
			double Dx = 0.0;
			double Dy = 0.0;
			for (int32 K = 0; K < NumScales; ++K)
			{
				const int32 Step = SlopeScale[K];
				const double Weight = SlopeWeight[K];
				const int64 Right = static_cast<int64>(Y) * W + WrapCoord(X + Step, W);
				const int64 Left = static_cast<int64>(Y) * W + WrapCoord(X - Step, W);
				const int64 Down = static_cast<int64>(WrapCoord(Y + Step, H)) * W + X;
				const int64 Up = static_cast<int64>(WrapCoord(Y - Step, H)) * W + X;
				Dx += Weight * (Height[Right] - Height[Left]) / (2.0 * Step);
				Dy += Weight * (Height[Down] - Height[Up]) / (2.0 * Step);
			}
			double Nx = -Dx * S * SlopeGain;
			double Ny = Dy * S * SlopeGain;
			const double Len = FMath::Sqrt(Nx * Nx + Ny * Ny + 1.0);
			Nx /= Len;
			Ny /= Len;
			WriteNormal(Mip0, X, Y, Nx, Ny, 1.0 / Len);
		}
	}

	// e) The mip chain down to 1x1: every pixel is the sum of the vectors of its 2x2 block, normalised, so that the
	// small mips keep the direction of the detail instead of averaging two tilts into a flat one.
	while (Built.Mips.Last().Width > 1 || Built.Mips.Last().Height > 1)
	{
		const FMwImageMip& Src = Built.Mips.Last();
		const int32 NW = FMath::Max(1, Src.Width / 2);
		const int32 NH = FMath::Max(1, Src.Height / 2);
		FMwImageMip Dst;
		Dst.Width = NW;
		Dst.Height = NH;
		Dst.Bgra.SetNum(NW * NH * 4);
		for (int32 J = 0; J < NH; ++J)
		{
			for (int32 I = 0; I < NW; ++I)
			{
				double SumX = 0.0;
				double SumY = 0.0;
				double SumZ = 0.0;
				for (int32 DY = 0; DY <= 1; ++DY)
				{
					const int32 SY = J * 2 + DY;
					if (SY >= Src.Height)
					{
						continue;
					}
					for (int32 DX = 0; DX <= 1; ++DX)
					{
						const int32 SX = I * 2 + DX;
						if (SX >= Src.Width)
						{
							continue;
						}
						double Vx, Vy, Vz;
						ReadNormal(Src, SX, SY, Vx, Vy, Vz);
						SumX += Vx;
						SumY += Vy;
						SumZ += Vz;
					}
				}
				const double Len = FMath::Sqrt(SumX * SumX + SumY * SumY + SumZ * SumZ);
				if (Len < 1e-6)
				{
					WriteNormal(Dst, I, J, 0.0, 0.0, 1.0);
				}
				else
				{
					WriteNormal(Dst, I, J, SumX / Len, SumY / Len, SumZ / Len);
				}
			}
		}
		Built.Mips.Add(MoveTemp(Dst));
	}

	Out = MoveTemp(Built);
	return true;
}
