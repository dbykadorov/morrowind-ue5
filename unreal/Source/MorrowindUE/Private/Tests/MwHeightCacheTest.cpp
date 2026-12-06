#include "Build/MwTextureBuilder.h"
#include "Data/MwImage.h"
#include "Data/MwTextureSource.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Tests/MwTestUtil.h"
#include "World/MwNormals.h"

// The height map of a texture for the parallax of runtime step 34: the grey PNG tools/height_bake.py writes to
// <cache>/materials/ph, read through the BC4 disk cache <cache>/materials/bc4/<key>.dds. The stamp of that file is
// the CRC of the colour texture, Kind 5 and the version of the height builder, so a texture whose colour changes
// rebuilds its height map instead of reusing the stale one.

namespace
{
	// An 8x8 grey BGRA mip, the value of a texel being its column times 30: the height PNG of the test.
	FMwImageMip HeightCacheGreyMip()
	{
		FMwImageMip Mip;
		Mip.Width = 8;
		Mip.Height = 8;
		Mip.Bgra.SetNum(8 * 8 * 4);
		for (int32 Y = 0; Y < 8; ++Y)
		{
			for (int32 X = 0; X < 8; ++X)
			{
				const uint8 V = static_cast<uint8>(X * 30);
				const int32 I = (Y * 8 + X) * 4;
				Mip.Bgra[I + 0] = V;
				Mip.Bgra[I + 1] = V;
				Mip.Bgra[I + 2] = V;
				Mip.Bgra[I + 3] = 255;
			}
		}
		return Mip;
	}

	// How many bytes two mip lists differ in, -1 when they do not even have the same mips.
	int32 HeightCacheDiff(const TArray<FMwCompressedMip>& A, const TArray<FMwCompressedMip>& B)
	{
		if (A.Num() != B.Num())
		{
			return -1;
		}
		int32 Diff = 0;
		for (int32 I = 0; I < A.Num(); ++I)
		{
			if (A[I].Width != B[I].Width || A[I].Height != B[I].Height || A[I].Blocks.Num() != B[I].Blocks.Num())
			{
				return -1;
			}
			for (int32 J = 0; J < A[I].Blocks.Num(); ++J)
			{
				if (A[I].Blocks[J] != B[I].Blocks[J])
				{
					++Diff;
				}
			}
		}
		return Diff;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwHeightCacheTest, "MorrowindUE.Data.HeightCache", MW_TEST_FLAGS)

bool FMwHeightCacheTest::RunTest(const FString&)
{
	const FString Root = FPaths::ProjectSavedDir() / TEXT("MwHeightCacheTest");
	IFileManager::Get().DeleteDirectory(*Root, false, true);
	const FString Key = TEXT("tx_test_height");
	const FString Png = Root / TEXT("materials") / TEXT("ph") / Key + TEXT(".png");
	const FString Dds = Root / TEXT("materials") / TEXT("bc4") / Key + TEXT(".dds");

	// A colour texture read as BGRA: the stamp of the cache hashes its top mip.
	FMwLoadedTexture Loaded;
	Loaded.Format = PF_Unknown;
	Loaded.Image.Mips.Add(HeightCacheGreyMip());

	// No height PNG: nothing to read and nothing to write.
	{
		TArray<FMwCompressedMip> Out;
		bool bCached = true;
		MwHeightForTexture(Loaded, Root, Key, Out, bCached);
		TestEqual(TEXT("no PNG gives no mip"), static_cast<int32>(Out.Num()), 0);
		TestFalse(TEXT("nothing came from the cache"), bCached);
		TestFalse(TEXT("no cache file was written"), FPaths::FileExists(Dds));
	}

	// The grey PNG of tools/height_bake.py.
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Png), true);
	TArray64<uint8> PngBytes;
	if (!TestTrue(TEXT("the grey mip encodes to PNG"), MwEncodePng(HeightCacheGreyMip(), PngBytes)))
	{
		IFileManager::Get().DeleteDirectory(*Root, false, true);
		return true;
	}
	if (!TestTrue(TEXT("the height PNG is written"), FFileHelper::SaveArrayToFile(PngBytes, *Png)))
	{
		IFileManager::Get().DeleteDirectory(*Root, false, true);
		return true;
	}

	// The first call builds the BC4 mips from the PNG and writes them to the cache.
	TArray<FMwCompressedMip> Built;
	bool bCached = true;
	MwHeightForTexture(Loaded, Root, Key, Built, bCached);
	TestFalse(TEXT("the first call is not from the cache"), bCached);
	TestEqual(TEXT("the mip chain down to 1x1"), static_cast<int32>(Built.Num()), 4);
	if (Built.Num() == 4)
	{
		const int32 WantW[4] = {8, 4, 2, 1};
		const int32 WantH[4] = {8, 4, 2, 1};
		for (int32 I = 0; I < 4; ++I)
		{
			const FString At = FString::Printf(TEXT("mip %d"), I);
			TestEqual(At + TEXT(" width"), Built[I].Width, WantW[I]);
			TestEqual(At + TEXT(" height"), Built[I].Height, WantH[I]);
		}
		// 8x8 is 2x2 BC4 blocks of 8 bytes.
		TestEqual(TEXT("the top mip block bytes"), static_cast<int32>(Built[0].Blocks.Num()), 2 * 2 * 8);
	}
	TestTrue(TEXT("the cache file exists"), FPaths::FileExists(Dds));

	// The second call reads the same blocks from the cache file.
	{
		TArray<FMwCompressedMip> Read;
		MwHeightForTexture(Loaded, Root, Key, Read, bCached);
		TestTrue(TEXT("the second call comes from the cache"), bCached);
		TestEqual(TEXT("the same mips as the built ones"), HeightCacheDiff(Built, Read), 0);
	}

	// A different colour texture: the stamp no longer matches, so the height map is built again.
	{
		Loaded.Image.Mips[0].Bgra[0] = 200;
		TArray<FMwCompressedMip> Rebuilt;
		MwHeightForTexture(Loaded, Root, Key, Rebuilt, bCached);
		TestFalse(TEXT("another colour texture rebuilds"), bCached);
		TestEqual(TEXT("the rebuilt chain has its mips"), static_cast<int32>(Rebuilt.Num()), 4);
	}

	IFileManager::Get().DeleteDirectory(*Root, false, true);
	return true;
}
