#include "Data/MwNormalMap.h"
#include "Tests/MwTestUtil.h"
#include "Math/Vector.h"
#include "Misc/AutomationTest.h"

// The normal map builder of the remaster (runtime step 33): the height is the luminance of the top mip with its own
// strong blur subtracted, its slopes at three scales give a tangent space normal, encoded as BGRA with B = X, G = Y
// (the DirectX axis: +Y is the top row) and R = Z, with a mip chain down to 1x1.

namespace
{
	// A top mip of W*H BGRA pixels; Colour fills the B, G, R, A of each.
	FMwImageMip MakeMip(int32 W, int32 H, const TFunction<void(int32, int32, uint8&, uint8&, uint8&, uint8&)>& Colour)
	{
		FMwImageMip Mip;
		Mip.Width = W;
		Mip.Height = H;
		Mip.Bgra.SetNum(W * H * 4);
		for (int32 Y = 0; Y < H; ++Y)
		{
			for (int32 X = 0; X < W; ++X)
			{
				uint8 B = 0;
				uint8 G = 0;
				uint8 R = 0;
				uint8 A = 255;
				Colour(X, Y, B, G, R, A);
				const int32 I = (Y * W + X) * 4;
				Mip.Bgra[I] = B;
				Mip.Bgra[I + 1] = G;
				Mip.Bgra[I + 2] = R;
				Mip.Bgra[I + 3] = A;
			}
		}
		return Mip;
	}

	// A black and white mip: white (255 in every channel) where In is true, black elsewhere, all of it opaque.
	FMwImageMip MakeBandMip(int32 W, int32 H, const TFunction<bool(int32, int32)>& In)
	{
		return MakeMip(W, H, [&](int32 X, int32 Y, uint8& B, uint8& G, uint8& R, uint8& A)
		{
			const uint8 V = In(X, Y) ? 255 : 0;
			B = V;
			G = V;
			R = V;
			A = 255;
		});
	}

	// The normal of a pixel of a mip, read back from its bytes: B = X, G = Y, R = Z with v = byte / 255 * 2 - 1.
	FVector DecodeNormal(const FMwImage& Image, int32 Mip, int32 X, int32 Y)
	{
		const FMwImageMip& M = Image.Mips[Mip];
		const int32 I = (Y * M.Width + X) * 4;
		return FVector(M.Bgra[I] / 255.0 * 2.0 - 1.0, M.Bgra[I + 1] / 255.0 * 2.0 - 1.0, M.Bgra[I + 2] / 255.0 * 2.0 - 1.0);
	}

	// The three components of a decoded normal against an expected vector, each within Tol.
	void CheckNormal(FAutomationTestBase& T, const FString& What, const FVector& Actual, double X, double Y, double Z,
		double Tol)
	{
		T.TestEqual(What + TEXT(" x"), static_cast<double>(Actual.X), X, Tol);
		T.TestEqual(What + TEXT(" y"), static_cast<double>(Actual.Y), Y, Tol);
		T.TestEqual(What + TEXT(" z"), static_cast<double>(Actual.Z), Z, Tol);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwNormalMapFlatTest, "MorrowindUE.Data.NormalMap.Flat", MW_TEST_FLAGS)

bool FMwNormalMapFlatTest::RunTest(const FString&)
{
	// A flat grey texture has no relief at all: every pixel of every mip is the flat normal (0, 0, 1).
	const FMwImageMip Top = MakeMip(8, 8, [](int32, int32, uint8& B, uint8& G, uint8& R, uint8& A)
	{
		B = 128;
		G = 128;
		R = 128;
		A = 255;
	});
	FMwImage Out;
	if (!TestTrue(TEXT("a flat grey texture builds"), MwBuildNormalMap(Top, 1.0f, Out)))
	{
		return false;
	}
	TestEqual(TEXT("the chain of mips 8, 4, 2, 1"), Out.Mips.Num(), 4);
	for (int32 M = 0; M < Out.Mips.Num(); ++M)
	{
		const FMwImageMip& Mip = Out.Mips[M];
		for (int32 Y = 0; Y < Mip.Height; ++Y)
		{
			for (int32 X = 0; X < Mip.Width; ++X)
			{
				CheckNormal(*this, FString::Printf(TEXT("mip %d pixel %d %d"), M, X, Y), DecodeNormal(Out, M, X, Y),
					0.0, 0.0, 1.0, 0.01);
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwNormalMapSlopeXTest, "MorrowindUE.Data.NormalMap.SlopeX", MW_TEST_FLAGS)

bool FMwNormalMapSlopeXTest::RunTest(const FString&)
{
	// A white band from x = 8 to x = 23 of an otherwise black 32x32 texture: at its left edge the brightness grows
	// along +X, so the normal tilts to -X; at the right edge it grows back to -X, so the normal tilts to +X.
	const FMwImageMip Top = MakeBandMip(32, 32, [](int32 X, int32 Y)
	{
		return X >= 8 && X < 24;
	});
	FMwImage Out;
	if (!TestTrue(TEXT("a band along X builds"), MwBuildNormalMap(Top, 1.0f, Out)))
	{
		return false;
	}
	const FVector Left = DecodeNormal(Out, 0, 8, 16);
	TestTrue(TEXT("the left edge of the band tilts to -X"), Left.X < -0.1);
	TestTrue(TEXT("the left edge has no tilt along Y"), FMath::Abs(Left.Y) < 0.01);
	const FVector Right = DecodeNormal(Out, 0, 23, 16);
	TestTrue(TEXT("the right edge of the band tilts to +X"), Right.X > 0.1);
	TestTrue(TEXT("the right edge has no tilt along Y"), FMath::Abs(Right.Y) < 0.01);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwNormalMapSlopeYTest, "MorrowindUE.Data.NormalMap.SlopeY", MW_TEST_FLAGS)

bool FMwNormalMapSlopeYTest::RunTest(const FString&)
{
	// The same band along Y: row 0 is the top, so at y = 8 the brightness grows downward and the normal tilts to +Y,
	// the DirectX axis that points to the top row.
	const FMwImageMip Top = MakeBandMip(32, 32, [](int32 X, int32 Y)
	{
		return Y >= 8 && Y < 24;
	});
	FMwImage Out;
	if (!TestTrue(TEXT("a band along Y builds"), MwBuildNormalMap(Top, 1.0f, Out)))
	{
		return false;
	}
	const FVector Edge = DecodeNormal(Out, 0, 16, 8);
	TestTrue(TEXT("the top edge of the band tilts to +Y"), Edge.Y > 0.1);
	TestTrue(TEXT("the top edge has no tilt along X"), FMath::Abs(Edge.X) < 0.01);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwNormalMapSeamTest, "MorrowindUE.Data.NormalMap.Seam", MW_TEST_FLAGS)

bool FMwNormalMapSeamTest::RunTest(const FString&)
{
	// A texture that is white on its left half and black on its right one tiles with a seam at x = 0 and an inside
	// edge at x = 16. The builder wraps around, so the two edges are mirror images of each other: the same tilt with
	// the opposite sign.
	const FMwImageMip Top = MakeBandMip(32, 32, [](int32 X, int32 Y)
	{
		return X < 16;
	});
	FMwImage Out;
	if (!TestTrue(TEXT("a half white texture builds"), MwBuildNormalMap(Top, 1.0f, Out)))
	{
		return false;
	}
	const FVector Seam = DecodeNormal(Out, 0, 0, 5);
	const FVector Inside = DecodeNormal(Out, 0, 16, 5);
	TestTrue(TEXT("the wrap seam tilts as much as the inside edge"), FMath::Abs(Seam.X + Inside.X) <= 0.02);
	TestTrue(TEXT("the wrap seam tilts along X"), FMath::Abs(Seam.X) > 0.1);
	TestTrue(TEXT("the inside edge tilts along X"), FMath::Abs(Inside.X) > 0.1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwNormalMapSizesTest, "MorrowindUE.Data.NormalMap.Sizes", MW_TEST_FLAGS)

bool FMwNormalMapSizesTest::RunTest(const FString&)
{
	// The odd sizes: 1x1, 2x2, 3x5 and 4x1 all build, with the chain of mips that their size gives and the right
	// number of bytes in every mip.
	struct FSize
	{
		int32 Width;
		int32 Height;
		int32 Mips;
	};
	const FSize Sizes[] = {{1, 1, 1}, {2, 2, 2}, {3, 5, 3}, {4, 1, 3}};
	for (const FSize& S : Sizes)
	{
		const FMwImageMip Top = MakeBandMip(S.Width, S.Height, [](int32 X, int32 Y)
		{
			return ((X + Y) & 1) != 0;
		});
		FMwImage Out;
		const FString What = FString::Printf(TEXT("%dx%d"), S.Width, S.Height);
		if (!TestTrue(What + TEXT(" builds"), MwBuildNormalMap(Top, 1.0f, Out)))
		{
			return false;
		}
		TestEqual(What + TEXT(" mip count"), Out.Mips.Num(), S.Mips);
		TestTrue(What + TEXT(" ends at 1x1"), Out.Mips.Last().Width == 1 && Out.Mips.Last().Height == 1);
		for (int32 M = 0; M < Out.Mips.Num(); ++M)
		{
			const FString At = FString::Printf(TEXT("%dx%d mip %d"), S.Width, S.Height, M);
			TestTrue(At + TEXT(" has W*H*4 bytes"),
				Out.Mips[M].Bgra.Num() == Out.Mips[M].Width * Out.Mips[M].Height * 4);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwNormalMapMaskTest, "MorrowindUE.Data.NormalMap.Mask", MW_TEST_FLAGS)

bool FMwNormalMapMaskTest::RunTest(const FString&)
{
	// A transparent pixel gives no height of its own: it takes the mean of its opaque neighbours, so a single hole in
	// a flat grey texture makes no bump around it.
	const FMwImageMip Top = MakeMip(16, 16, [](int32 X, int32 Y, uint8& B, uint8& G, uint8& R, uint8& A)
	{
		if (X == 8 && Y == 8)
		{
			B = 255;
			G = 255;
			R = 255;
			A = 0;
			return;
		}
		B = 128;
		G = 128;
		R = 128;
		A = 255;
	});
	FMwImage Out;
	if (!TestTrue(TEXT("a texture with a hole builds"), MwBuildNormalMap(Top, 1.0f, Out)))
	{
		return false;
	}
	for (int32 Y = 7; Y <= 9; ++Y)
	{
		for (int32 X = 7; X <= 9; ++X)
		{
			CheckNormal(*this, FString::Printf(TEXT("around the hole %d %d"), X, Y), DecodeNormal(Out, 0, X, Y),
				0.0, 0.0, 1.0, 0.02);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwNormalMapBadInputTest, "MorrowindUE.Data.NormalMap.BadInput", MW_TEST_FLAGS)

bool FMwNormalMapBadInputTest::RunTest(const FString&)
{
	// A mip whose bytes do not fill it, or one with no size at all, is refused and leaves Out alone.
	FMwImage Out;
	Out.Mips.AddDefaulted();
	Out.Mips[0].Width = 7;
	Out.Mips[0].Height = 7;
	Out.Mips[0].Bgra.SetNum(7 * 7 * 4);

	FMwImageMip Short;
	Short.Width = 4;
	Short.Height = 4;
	Short.Bgra.SetNum(10);
	TestFalse(TEXT("too few bytes are refused"), MwBuildNormalMap(Short, 1.0f, Out));

	FMwImageMip NoWidth;
	NoWidth.Width = 0;
	NoWidth.Height = 4;
	NoWidth.Bgra.SetNum(16);
	TestFalse(TEXT("a zero width is refused"), MwBuildNormalMap(NoWidth, 1.0f, Out));

	FMwImageMip Empty;
	Empty.Width = 4;
	Empty.Height = 4;
	TestFalse(TEXT("no bytes at all are refused"), MwBuildNormalMap(Empty, 1.0f, Out));

	TestTrue(TEXT("Out is written only on success"),
		Out.Mips.Num() == 1 && Out.Mips[0].Width == 7 && Out.Mips[0].Height == 7 && Out.Mips[0].Bgra.Num() == 7 * 7 * 4);
	return true;
}
