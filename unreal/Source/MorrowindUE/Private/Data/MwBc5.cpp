#include "Data/MwBc5.h"
#include "Data/MwImage.h"

// The BC4 half of the format, the one BC5 is made of: byte 0 holds the higher endpoint Red0, byte 1 the lower Red1, and
// bytes 2..7 a little endian stream of 16 three bit indices, the texel 0 of the block in the lowest bits. The endpoints
// in order pick the 8 value palette; the decoder reads them in either order, which is how a constant block (Red0 == Red1)
// round trips exactly.

namespace
{
	// The palette of a block with the endpoints Red0 and Red1: the 8 value one when Red0 is the higher of the two, the
	// 6 value one (with 0 and 255 pinned at the end) otherwise.
	void Bc4Palette(uint8 Red0, uint8 Red1, uint8 Pal[8])
	{
		Pal[0] = Red0;
		Pal[1] = Red1;
		if (Red0 > Red1)
		{
			for (int32 I = 2; I < 8; ++I)
			{
				Pal[I] = static_cast<uint8>(((8 - I) * Red0 + (I - 1) * Red1 + 3) / 7);
			}
		}
		else
		{
			for (int32 I = 2; I < 6; ++I)
			{
				Pal[I] = static_cast<uint8>(((6 - I) * Red0 + (I - 1) * Red1 + 2) / 5);
			}
			Pal[6] = 0;
			Pal[7] = 255;
		}
	}

	// The palette entry nearest to Value, the lower index on a tie.
	int32 NearestIndex(const uint8 Pal[8], uint8 Value)
	{
		int32 Best = 0;
		int32 BestDiff = FMath::Abs(static_cast<int32>(Pal[0]) - static_cast<int32>(Value));
		for (int32 I = 1; I < 8; ++I)
		{
			const int32 Diff = FMath::Abs(static_cast<int32>(Pal[I]) - static_cast<int32>(Value));
			if (Diff < BestDiff)
			{
				BestDiff = Diff;
				Best = I;
			}
		}
		return Best;
	}
}

void MwEncodeBc4Block(const uint8 Values[16], uint8 Out[8])
{
	uint8 Max = Values[0];
	uint8 Min = Values[0];
	for (int32 I = 1; I < 16; ++I)
	{
		Max = FMath::Max(Max, Values[I]);
		Min = FMath::Min(Min, Values[I]);
	}

	// A flat block has no range to spread the palette over: both endpoints are the value and every texel reads index 0.
	uint64 Bits = 0;
	if (Max == Min)
	{
		Bits = static_cast<uint64>(Max) | (static_cast<uint64>(Max) << 8);
	}
	else
	{
		// Storing the higher endpoint first asks the decoder for the 8 value palette, the one that fits a block of
		// varying values best.
		const uint8 Red0 = Max;
		const uint8 Red1 = Min;
		uint8 Pal[8];
		Bc4Palette(Red0, Red1, Pal);
		Bits = static_cast<uint64>(Red0) | (static_cast<uint64>(Red1) << 8);
		for (int32 I = 0; I < 16; ++I)
		{
			Bits |= static_cast<uint64>(NearestIndex(Pal, Values[I])) << (16 + 3 * I);
		}
	}

	for (int32 I = 0; I < 8; ++I)
	{
		Out[I] = static_cast<uint8>((Bits >> (8 * I)) & 0xFF);
	}
}

void MwDecodeBc4Block(const uint8 In[8], uint8 Values[16])
{
	const uint8 Red0 = In[0];
	const uint8 Red1 = In[1];
	uint8 Pal[8];
	Bc4Palette(Red0, Red1, Pal);

	uint64 Bits = 0;
	for (int32 I = 0; I < 6; ++I)
	{
		Bits |= static_cast<uint64>(In[2 + I]) << (8 * I);
	}
	for (int32 I = 0; I < 16; ++I)
	{
		Values[I] = Pal[static_cast<int32>((Bits >> (3 * I)) & 7)];
	}
}

bool MwEncodeBc5(const FMwImageMip& Mip, TArray<uint8>& Out)
{
	Out.Reset();
	const int32 Width = Mip.Width;
	const int32 Height = Mip.Height;
	if (Width < 1 || Height < 1 || static_cast<int64>(Mip.Bgra.Num()) != static_cast<int64>(Width) * Height * 4)
	{
		return false;
	}

	const int32 BlocksX = FMath::Max(1, (Width + 3) / 4);
	const int32 BlocksY = FMath::Max(1, (Height + 3) / 4);
	Out.SetNum(BlocksX * BlocksY * 16);

	int32 Write = 0;
	for (int32 BY = 0; BY < BlocksY; ++BY)
	{
		for (int32 BX = 0; BX < BlocksX; ++BX)
		{
			uint8 Red[16];
			uint8 Green[16];
			for (int32 Y = 0; Y < 4; ++Y)
			{
				for (int32 X = 0; X < 4; ++X)
				{
					// The part of the block outside the mip repeats the last row and column of it.
					const int32 SX = FMath::Min(BX * 4 + X, Width - 1);
					const int32 SY = FMath::Min(BY * 4 + Y, Height - 1);
					const int32 Src = (SY * Width + SX) * 4;
					Red[Y * 4 + X] = Mip.Bgra[Src + 2];
					Green[Y * 4 + X] = Mip.Bgra[Src + 1];
				}
			}
			MwEncodeBc4Block(Red, Out.GetData() + Write);
			MwEncodeBc4Block(Green, Out.GetData() + Write + 8);
			Write += 16;
		}
	}
	return true;
}

bool MwDecodeBc5(TConstArrayView<uint8> Blocks, int32 Width, int32 Height, TArray<uint8>& OutRg)
{
	OutRg.Reset();
	const int32 BlocksX = FMath::Max(1, (Width + 3) / 4);
	const int32 BlocksY = FMath::Max(1, (Height + 3) / 4);
	if (static_cast<int64>(Blocks.Num()) != static_cast<int64>(BlocksX) * BlocksY * 16)
	{
		return false;
	}
	if (Width < 1 || Height < 1)
	{
		return true;
	}
	OutRg.SetNum(static_cast<int64>(Width) * Height * 2);

	for (int32 BY = 0; BY < BlocksY; ++BY)
	{
		for (int32 BX = 0; BX < BlocksX; ++BX)
		{
			const uint8* Block = Blocks.GetData() + (BY * BlocksX + BX) * 16;
			uint8 Red[16];
			uint8 Green[16];
			MwDecodeBc4Block(Block, Red);
			MwDecodeBc4Block(Block + 8, Green);
			for (int32 Y = 0; Y < 4; ++Y)
			{
				const int32 TY = BY * 4 + Y;
				if (TY >= Height)
				{
					break;
				}
				for (int32 X = 0; X < 4; ++X)
				{
					const int32 TX = BX * 4 + X;
					if (TX >= Width)
					{
						break;
					}
					const int32 Dst = (TY * Width + TX) * 2;
					OutRg[Dst] = Red[Y * 4 + X];
					OutRg[Dst + 1] = Green[Y * 4 + X];
				}
			}
		}
	}
	return true;
}

bool MwEncodeBc4(const FMwImageMip& Mip, TArray<uint8>& Out)
{
	Out.Reset();
	const int32 Width = Mip.Width;
	const int32 Height = Mip.Height;
	if (Width < 1 || Height < 1 || static_cast<int64>(Mip.Bgra.Num()) != static_cast<int64>(Width) * Height * 4)
	{
		return false;
	}

	const int32 BlocksX = FMath::Max(1, (Width + 3) / 4);
	const int32 BlocksY = FMath::Max(1, (Height + 3) / 4);
	Out.SetNum(BlocksX * BlocksY * 8);

	int32 Write = 0;
	for (int32 BY = 0; BY < BlocksY; ++BY)
	{
		for (int32 BX = 0; BX < BlocksX; ++BX)
		{
			uint8 Red[16];
			for (int32 Y = 0; Y < 4; ++Y)
			{
				for (int32 X = 0; X < 4; ++X)
				{
					// The part of the block outside the mip repeats the last row and column of it.
					const int32 SX = FMath::Min(BX * 4 + X, Width - 1);
					const int32 SY = FMath::Min(BY * 4 + Y, Height - 1);
					const int32 Src = (SY * Width + SX) * 4;
					Red[Y * 4 + X] = Mip.Bgra[Src + 2];
				}
			}
			MwEncodeBc4Block(Red, Out.GetData() + Write);
			Write += 8;
		}
	}
	return true;
}

bool MwDecodeBc4(TConstArrayView<uint8> Blocks, int32 Width, int32 Height, TArray<uint8>& OutR)
{
	OutR.Reset();
	const int32 BlocksX = FMath::Max(1, (Width + 3) / 4);
	const int32 BlocksY = FMath::Max(1, (Height + 3) / 4);
	if (static_cast<int64>(Blocks.Num()) != static_cast<int64>(BlocksX) * BlocksY * 8)
	{
		return false;
	}
	if (Width < 1 || Height < 1)
	{
		return true;
	}
	OutR.SetNum(static_cast<int64>(Width) * Height);

	for (int32 BY = 0; BY < BlocksY; ++BY)
	{
		for (int32 BX = 0; BX < BlocksX; ++BX)
		{
			const uint8* Block = Blocks.GetData() + (BY * BlocksX + BX) * 8;
			uint8 Red[16];
			MwDecodeBc4Block(Block, Red);
			for (int32 Y = 0; Y < 4; ++Y)
			{
				const int32 TY = BY * 4 + Y;
				if (TY >= Height)
				{
					break;
				}
				for (int32 X = 0; X < 4; ++X)
				{
					const int32 TX = BX * 4 + X;
					if (TX >= Width)
					{
						break;
					}
					OutR[TY * Width + TX] = Red[Y * 4 + X];
				}
			}
		}
	}
	return true;
}
