#include "Data/MwBc5.h"
#include "Data/MwImage.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

// The BC5 codec of the remaster normal maps (runtime step 33, M3): the encoder takes the red and green bytes of a
// decoded BGRA mip and writes the 4x4 blocks the texture builder stores, the decoder reads them back so the tests can
// compare them with the source. BC5 keeps two channels, which is exactly the pair of tangent space angles of a normal map.

namespace
{
	// A row major byte array of Count copies of Value.
	TArray<uint8> Flat(int32 Count, uint8 Value)
	{
		TArray<uint8> Out;
		Out.SetNum(Count);
		for (int32 I = 0; I < Count; ++I)
		{
			Out[I] = Value;
		}
		return Out;
	}

	// A BGRA mip of Width x Height from the row major red and green bytes given (blue 0, alpha 255).
	void MakeMip(int32 Width, int32 Height, TConstArrayView<uint8> Red, TConstArrayView<uint8> Green, FMwImageMip& Mip)
	{
		Mip.Width = Width;
		Mip.Height = Height;
		Mip.Bgra.SetNum(Width * Height * 4);
		for (int32 I = 0; I < Width * Height; ++I)
		{
			Mip.Bgra[I * 4 + 0] = 0;
			Mip.Bgra[I * 4 + 1] = Green[I];
			Mip.Bgra[I * 4 + 2] = Red[I];
			Mip.Bgra[I * 4 + 3] = 255;
		}
	}

	// Encodes the mip, decodes it back and fails the test when either step refuses or a texel of either channel comes
	// back further than Tol from the source.
	void RoundTrip(FAutomationTestBase& T, const FString& What, const FMwImageMip& Mip, double Tol)
	{
		TArray<uint8> Blocks;
		if (!T.TestTrue(What + TEXT(" encodes"), MwEncodeBc5(Mip, Blocks)))
		{
			return;
		}
		const int32 Want = FMath::Max(1, (Mip.Width + 3) / 4) * FMath::Max(1, (Mip.Height + 3) / 4) * 16;
		T.TestEqual(What + TEXT(" block bytes"), static_cast<int32>(Blocks.Num()), Want);

		TArray<uint8> Back;
		if (!T.TestTrue(What + TEXT(" decodes"), MwDecodeBc5(Blocks, Mip.Width, Mip.Height, Back)))
		{
			return;
		}
		T.TestEqual(What + TEXT(" decoded bytes"), static_cast<int32>(Back.Num()), Mip.Width * Mip.Height * 2);
		for (int32 I = 0; I < Mip.Width * Mip.Height; ++I)
		{
			const FString At = FString::Printf(TEXT("%s texel %d"), *What, I);
			T.TestEqual(At + TEXT(" red"), static_cast<double>(Mip.Bgra[I * 4 + 2]), static_cast<double>(Back[I * 2]), Tol);
			T.TestEqual(At + TEXT(" green"), static_cast<double>(Mip.Bgra[I * 4 + 1]), static_cast<double>(Back[I * 2 + 1]), Tol);
		}
	}

	// The row major red and green bytes of a Width x Height mip where the red runs X*17 + Y*7 and the green is its
	// mirror: a small ramp, so no 4x4 block spans more than a quarter of the range.
	void Ramp(int32 Width, int32 Height, TArray<uint8>& Red, TArray<uint8>& Green)
	{
		Red.SetNum(Width * Height);
		Green.SetNum(Width * Height);
		for (int32 Y = 0; Y < Height; ++Y)
		{
			for (int32 X = 0; X < Width; ++X)
			{
				const uint8 V = static_cast<uint8>(X * 17 + Y * 7);
				Red[Y * Width + X] = V;
				Green[Y * Width + X] = static_cast<uint8>(255 - V);
			}
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwBc5ConstantTest, "MorrowindUE.Data.Bc5.Constant", MW_TEST_FLAGS)

bool FMwBc5ConstantTest::RunTest(const FString&)
{
	// A flat block has nothing to spread a palette over: both endpoints are the value itself and every texel reads index
	// 0, so both channels come back bit for bit.
	FMwImageMip Mip;
	MakeMip(4, 4, Flat(16, 200), Flat(16, 17), Mip);

	TArray<uint8> Blocks;
	TestTrue(TEXT("the flat mip encodes"), MwEncodeBc5(Mip, Blocks));
	TestEqual(TEXT("one 4x4 block"), static_cast<int32>(Blocks.Num()), 16);
	TestEqual(TEXT("the red endpoint"), static_cast<int32>(Blocks[0]), 200);
	TestEqual(TEXT("the red endpoint twice"), static_cast<int32>(Blocks[1]), 200);
	TestEqual(TEXT("the green endpoint"), static_cast<int32>(Blocks[8]), 17);
	TestEqual(TEXT("the green endpoint twice"), static_cast<int32>(Blocks[9]), 17);
	// The index bits of each BC4 half, bytes 2..7 of the red block and 10..15 of the green one; bytes 8 and 9 are the
	// green endpoints.
	for (int32 I = 2; I < 8; ++I)
	{
		TestEqual(FString::Printf(TEXT("the red index byte %d is clear"), I), static_cast<int32>(Blocks[I]), 0);
		TestEqual(FString::Printf(TEXT("the green index byte %d is clear"), I), static_cast<int32>(Blocks[I + 8]), 0);
	}

	TArray<uint8> Back;
	TestTrue(TEXT("the flat block decodes"), MwDecodeBc5(Blocks, 4, 4, Back));
	TestEqual(TEXT("two bytes per texel"), static_cast<int32>(Back.Num()), 32);
	for (int32 I = 0; I < 16; ++I)
	{
		TestEqual(FString::Printf(TEXT("texel %d red"), I), static_cast<int32>(Back[I * 2]), 200);
		TestEqual(FString::Printf(TEXT("texel %d green"), I), static_cast<int32>(Back[I * 2 + 1]), 17);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwBc5GradientTest, "MorrowindUE.Data.Bc5.Gradient", MW_TEST_FLAGS)

bool FMwBc5GradientTest::RunTest(const FString&)
{
	// A ramp over the whole 0..255 range, red running X*16 + Y and green its mirror: the range of one 4x4 block is at
	// most 51, so the 8 value palette steps about 7.3 and no texel can end up off by more than 4.
	const int32 W = 16;
	const int32 H = 16;
	TArray<uint8> Red;
	TArray<uint8> Green;
	Red.SetNum(W * H);
	Green.SetNum(W * H);
	for (int32 Y = 0; Y < H; ++Y)
	{
		for (int32 X = 0; X < W; ++X)
		{
			const uint8 V = static_cast<uint8>(X * 16 + Y);
			Red[Y * W + X] = V;
			Green[Y * W + X] = static_cast<uint8>(255 - V);
		}
	}
	FMwImageMip Mip;
	MakeMip(W, H, Red, Green, Mip);

	// 4x4 blocks of 16 bytes, 16 of them.
	RoundTrip(*this, TEXT("the 16x16 ramp"), Mip, 4.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwBc5FullRangeTest, "MorrowindUE.Data.Bc5.FullRange", MW_TEST_FLAGS)

bool FMwBc5FullRangeTest::RunTest(const FString&)
{
	// One block using the whole range, red k*17 and green 255 - k*17 for texel k: over a range of 255 the palette steps
	// 32, so the worst texel sits 17 away and 19 leaves room for the rounding of the palette itself.
	TArray<uint8> Red;
	TArray<uint8> Green;
	Red.SetNum(16);
	Green.SetNum(16);
	for (int32 K = 0; K < 16; ++K)
	{
		Red[K] = static_cast<uint8>(K * 17);
		Green[K] = static_cast<uint8>(255 - K * 17);
	}
	FMwImageMip Mip;
	MakeMip(4, 4, Red, Green, Mip);

	RoundTrip(*this, TEXT("the full range block"), Mip, 19.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwBc5SizesTest, "MorrowindUE.Data.Bc5.Sizes", MW_TEST_FLAGS)

bool FMwBc5SizesTest::RunTest(const FString&)
{
	// The block count rounds up to whole 4x4 blocks, at least one, whatever the shape of the mip.
	const int32 Sizes[4][2] = {{1, 1}, {2, 2}, {5, 3}, {4, 8}};
	const int32 Want[4] = {16, 16, 2 * 1 * 16, 1 * 2 * 16};
	for (int32 I = 0; I < 4; ++I)
	{
		TArray<uint8> Red;
		TArray<uint8> Green;
		Ramp(Sizes[I][0], Sizes[I][1], Red, Green);
		FMwImageMip Mip;
		MakeMip(Sizes[I][0], Sizes[I][1], Red, Green, Mip);

		TArray<uint8> Blocks;
		const FString At = FString::Printf(TEXT("the %dx%d mip"), Sizes[I][0], Sizes[I][1]);
		if (!TestTrue(At + TEXT(" encodes"), MwEncodeBc5(Mip, Blocks)))
		{
			continue;
		}
		TestEqual(At + TEXT(" block bytes"), static_cast<int32>(Blocks.Num()), Want[I]);
	}

	// The 5x3 one in full: the second block column is the last source column repeated, so every texel still comes back
	// within 19.
	TArray<uint8> Red;
	TArray<uint8> Green;
	Ramp(5, 3, Red, Green);
	FMwImageMip Mip;
	MakeMip(5, 3, Red, Green, Mip);
	TArray<uint8> Blocks;
	TestTrue(TEXT("the 5x3 mip encodes"), MwEncodeBc5(Mip, Blocks));
	TArray<uint8> Back;
	TestTrue(TEXT("the 5x3 blocks decode"), MwDecodeBc5(Blocks, 5, 3, Back));
	TestEqual(TEXT("two bytes for each of the 15 texels"), static_cast<int32>(Back.Num()), 5 * 3 * 2);
	for (int32 I = 0; I < 15; ++I)
	{
		const FString At = FString::Printf(TEXT("the 5x3 texel %d"), I);
		TestEqual(At + TEXT(" red"), static_cast<double>(Mip.Bgra[I * 4 + 2]), static_cast<double>(Back[I * 2]), 19.0);
		TestEqual(At + TEXT(" green"), static_cast<double>(Mip.Bgra[I * 4 + 1]), static_cast<double>(Back[I * 2 + 1]), 19.0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwBc5BadInputTest, "MorrowindUE.Data.Bc5.BadInput", MW_TEST_FLAGS)

bool FMwBc5BadInputTest::RunTest(const FString&)
{
	// A mip with no texels at all is nothing to encode.
	FMwImageMip Empty;
	Empty.Width = 0;
	Empty.Height = 4;
	Empty.Bgra.SetNum(4 * 4);
	TArray<uint8> Blocks;
	TestFalse(TEXT("a zero width mip"), MwEncodeBc5(Empty, Blocks));
	TestEqual(TEXT("nothing written"), static_cast<int32>(Blocks.Num()), 0);

	// And so is one whose pixel data does not fill it.
	FMwImageMip Short;
	Short.Width = 4;
	Short.Height = 4;
	Short.Bgra.SetNum(10);
	TestFalse(TEXT("10 bytes for a 4x4 mip"), MwEncodeBc5(Short, Blocks));
	TestEqual(TEXT("nothing written either"), static_cast<int32>(Blocks.Num()), 0);

	// Decoding wants the whole 16 bytes of the block, no more and no less.
	FMwImageMip Mip;
	MakeMip(4, 4, Flat(16, 128), Flat(16, 64), Mip);
	TestTrue(TEXT("the good 4x4 encodes"), MwEncodeBc5(Mip, Blocks));
	Blocks.SetNum(15);
	TArray<uint8> Back;
	TestFalse(TEXT("15 bytes for a 4x4"), MwDecodeBc5(Blocks, 4, 4, Back));
	TestEqual(TEXT("nothing written"), static_cast<int32>(Back.Num()), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwBc4RoundTripTest, "MorrowindUE.Data.Bc4.RoundTrip", MW_TEST_FLAGS)

bool FMwBc4RoundTripTest::RunTest(const FString&)
{
	// The one channel version of the same codec, for the height maps of the remaster: an 8x8 mip whose red runs
	// X*30 + Y*3 (blue and green clear, alpha 255). One 4x4 block spans at most 3*30 + 3*3 = 99, so the eight palette
	// values step about 14 and no texel can end up further than 8 from its source height.
	const int32 W = 8;
	const int32 H = 8;
	TArray<uint8> Red;
	Red.SetNum(W * H);
	for (int32 Y = 0; Y < H; ++Y)
	{
		for (int32 X = 0; X < W; ++X)
		{
			Red[Y * W + X] = static_cast<uint8>(X * 30 + Y * 3);
		}
	}
	FMwImageMip Mip;
	MakeMip(W, H, Red, Flat(W * H, 0), Mip);

	TArray<uint8> Blocks;
	if (!TestTrue(TEXT("the 8x8 mip encodes"), MwEncodeBc4(Mip, Blocks)))
	{
		return true;
	}
	// Two block columns and two block rows, eight bytes each.
	TestEqual(TEXT("four blocks of 8 bytes"), static_cast<int32>(Blocks.Num()), 2 * 2 * 8);

	TArray<uint8> Back;
	if (!TestTrue(TEXT("the 8x8 blocks decode"), MwDecodeBc4(Blocks, W, H, Back)))
	{
		return true;
	}
	TestEqual(TEXT("one byte per texel"), static_cast<int32>(Back.Num()), 64);
	for (int32 I = 0; I < W * H; ++I)
	{
		TestEqual(FString::Printf(TEXT("the 8x8 texel %d height"), I), static_cast<double>(Mip.Bgra[I * 4 + 2]), static_cast<double>(Back[I]), 8.0);
	}

	// A mip that is not a multiple of four: 5x3 gives two block columns and one block row, and the decoder still
	// writes one byte for each of the 15 texels.
	TArray<uint8> SmallRed;
	SmallRed.SetNum(5 * 3);
	for (int32 Y = 0; Y < 3; ++Y)
	{
		for (int32 X = 0; X < 5; ++X)
		{
			SmallRed[Y * 5 + X] = static_cast<uint8>(X * 30 + Y * 3);
		}
	}
	FMwImageMip Small;
	MakeMip(5, 3, SmallRed, Flat(15, 0), Small);
	TArray<uint8> SmallBlocks;
	if (TestTrue(TEXT("the 5x3 mip encodes"), MwEncodeBc4(Small, SmallBlocks)))
	{
		TestEqual(TEXT("two blocks of 8 bytes"), static_cast<int32>(SmallBlocks.Num()), 2 * 1 * 8);
		TArray<uint8> SmallBack;
		if (TestTrue(TEXT("the 5x3 blocks decode"), MwDecodeBc4(SmallBlocks, 5, 3, SmallBack)))
		{
			TestEqual(TEXT("one byte for each of the 15 texels"), static_cast<int32>(SmallBack.Num()), 15);
		}
	}

	// A mip with no texels at all, and one whose pixel data does not fill it, are both refused with nothing written.
	FMwImageMip Empty;
	Empty.Width = 0;
	Empty.Height = 4;
	Empty.Bgra.SetNum(4 * 4);
	TArray<uint8> BadBlocks;
	TestFalse(TEXT("a zero width mip"), MwEncodeBc4(Empty, BadBlocks));
	TestEqual(TEXT("nothing written"), static_cast<int32>(BadBlocks.Num()), 0);

	FMwImageMip Short;
	Short.Width = 4;
	Short.Height = 4;
	Short.Bgra.SetNum(10);
	TestFalse(TEXT("10 bytes for a 4x4 mip"), MwEncodeBc4(Short, BadBlocks));
	TestEqual(TEXT("nothing written either"), static_cast<int32>(BadBlocks.Num()), 0);

	// Decoding wants the whole 8 bytes of every block, no more and no less.
	TArray<uint8> WrongSize = Blocks;
	WrongSize.SetNum(31);
	TArray<uint8> Unused;
	TestFalse(TEXT("31 bytes for an 8x8 mip"), MwDecodeBc4(WrongSize, 8, 8, Unused));
	TestEqual(TEXT("nothing written"), static_cast<int32>(Unused.Num()), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwBc5Bc4PaletteTest, "MorrowindUE.Data.Bc5.Bc4Palette", MW_TEST_FLAGS)

bool FMwBc5Bc4PaletteTest::RunTest(const FString&)
{
	// The two extremes fix the endpoints and the fourteen 128s land on the nearest of the steps between them: the
	// endpoints come back exact, the flat middle is off by half a palette step.
	uint8 Values[16];
	Values[0] = 0;
	Values[1] = 255;
	for (int32 I = 2; I < 16; ++I)
	{
		Values[I] = 128;
	}
	uint8 Encoded[8];
	MwEncodeBc4Block(Values, Encoded);
	TestEqual(TEXT("the higher endpoint first"), static_cast<int32>(Encoded[0]), 255);
	TestEqual(TEXT("the lower endpoint second"), static_cast<int32>(Encoded[1]), 0);

	uint8 Back[16];
	MwDecodeBc4Block(Encoded, Back);
	TestEqual(TEXT("the black texel"), static_cast<int32>(Back[0]), 0);
	TestEqual(TEXT("the white texel"), static_cast<int32>(Back[1]), 255);
	for (int32 I = 2; I < 16; ++I)
	{
		TestEqual(FString::Printf(TEXT("the mid texel %d"), I), static_cast<double>(Back[I]), 128.0, 19.0);
	}
	return true;
}
