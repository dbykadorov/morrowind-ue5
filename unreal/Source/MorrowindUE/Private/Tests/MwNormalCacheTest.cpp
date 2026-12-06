#include "Data/MwNormalCache.h"
#include "Data/MwBc5.h"
#include "Data/MwImage.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

// The disk cache of one remaster normal map (runtime step 33, M3b): the mips of the BC5 'ATI2' DDS written by
// MwWriteNormalCache and read back by MwReadNormalCache, and the stamp in the header's reserved words that makes a
// file built from another colour texture, another kind of source or another encoder version read as stale.

namespace
{
	// The little endian uint32 at Offset of the file.
	uint32 ReadU32LE(const TArray<uint8>& Bytes, int32 Offset)
	{
		return static_cast<uint32>(Bytes[Offset]) | (static_cast<uint32>(Bytes[Offset + 1]) << 8)
			| (static_cast<uint32>(Bytes[Offset + 2]) << 16) | (static_cast<uint32>(Bytes[Offset + 3]) << 24);
	}

	// A BGRA mip of Width x Height whose red runs X*17 + Y*7 and green is its mirror: a small ramp, so the BC5
	// encoder has something to compress and every block still round trips.
	void MakeMip(int32 Width, int32 Height, FMwImageMip& Mip)
	{
		Mip.Width = Width;
		Mip.Height = Height;
		Mip.Bgra.SetNum(Width * Height * 4);
		for (int32 Y = 0; Y < Height; ++Y)
		{
			for (int32 X = 0; X < Width; ++X)
			{
				const uint8 V = static_cast<uint8>(X * 17 + Y * 7);
				const int32 I = (Y * Width + X) * 4;
				Mip.Bgra[I + 0] = 0;
				Mip.Bgra[I + 1] = static_cast<uint8>(255 - V);
				Mip.Bgra[I + 2] = V;
				Mip.Bgra[I + 3] = 255;
			}
		}
	}

	// One mip of the chain as the blocks the cache stores: the BGRA mip encoded with the BC5 encoder.
	bool EncodeMip(int32 Width, int32 Height, FMwCompressedMip& Mip)
	{
		FMwImageMip Source;
		MakeMip(Width, Height, Source);
		TArray<uint8> Blocks;
		if (!MwEncodeBc5(Source, Blocks))
		{
			return false;
		}
		Mip.Width = Width;
		Mip.Height = Height;
		Mip.Blocks = MoveTemp(Blocks);
		return true;
	}

	// The mip chain of the tests: 8x4, then 4x2, 2x1 and 1x1, each half the size of the one before.
	bool BuildChain(TArray<FMwCompressedMip>& Mips)
	{
		const int32 Sizes[4][2] = {{8, 4}, {4, 2}, {2, 1}, {1, 1}};
		Mips.Reset();
		for (int32 I = 0; I < 4; ++I)
		{
			FMwCompressedMip Mip;
			if (!EncodeMip(Sizes[I][0], Sizes[I][1], Mip))
			{
				return false;
			}
			Mips.Add(MoveTemp(Mip));
		}
		return true;
	}

	// One mip of the chain as BC4 blocks: the same BGRA mip, encoded with the one channel encoder of the height maps.
	bool EncodeMipBc4(int32 Width, int32 Height, FMwCompressedMip& Mip)
	{
		FMwImageMip Source;
		MakeMip(Width, Height, Source);
		TArray<uint8> Blocks;
		if (!MwEncodeBc4(Source, Blocks))
		{
			return false;
		}
		Mip.Width = Width;
		Mip.Height = Height;
		Mip.Blocks = MoveTemp(Blocks);
		return true;
	}

	// The same four mips as the BC5 chain, only encoded as BC4.
	bool BuildChainBc4(TArray<FMwCompressedMip>& Mips)
	{
		const int32 Sizes[4][2] = {{8, 4}, {4, 2}, {2, 1}, {1, 1}};
		Mips.Reset();
		for (int32 I = 0; I < 4; ++I)
		{
			FMwCompressedMip Mip;
			if (!EncodeMipBc4(Sizes[I][0], Sizes[I][1], Mip))
			{
				return false;
			}
			Mips.Add(MoveTemp(Mip));
		}
		return true;
	}

	// The stamp the tests write and read back: a learned material normal of encoder version 1 of a colour texture
	// whose top mip hashes to 0x12345678.
	FMwNormalStamp GoodStamp()
	{
		FMwNormalStamp Stamp;
		Stamp.SourceCrc = 0x12345678;
		Stamp.Kind = 2;
		Stamp.Version = 1;
		return Stamp;
	}

	// How many bytes the two mip lists differ in, -1 when they are not even the same length.
	int32 DiffBytes(const TArray<uint8>& A, const TArray<uint8>& B)
	{
		if (A.Num() != B.Num())
		{
			return -1;
		}
		int32 Diff = 0;
		for (int32 I = 0; I < A.Num(); ++I)
		{
			if (A[I] != B[I])
			{
				++Diff;
			}
		}
		return Diff;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwNormalCacheRoundTripTest, "MorrowindUE.Data.NormalCache.RoundTrip", MW_TEST_FLAGS)

bool FMwNormalCacheRoundTripTest::RunTest(const FString&)
{
	// The four mips written with a stamp come back with the same sizes and the same block bytes.
	TArray<FMwCompressedMip> Mips;
	if (!TestTrue(TEXT("the mip chain encodes"), BuildChain(Mips)))
	{
		return true;
	}

	TArray<uint8> File;
	if (!TestTrue(TEXT("the cache file is written"), MwWriteNormalCache(Mips, GoodStamp(), File)))
	{
		return true;
	}
	// 128 header bytes plus 32 + 16 + 16 + 16 of blocks.
	TestEqual(TEXT("the file size"), static_cast<int32>(File.Num()), 128 + 32 + 16 + 16 + 16);

	TArray<FMwCompressedMip> Read;
	if (!TestTrue(TEXT("the cache file reads back"), MwReadNormalCache(File, GoodStamp(), Read)))
	{
		return true;
	}
	if (!TestEqual(TEXT("every mip is there"), static_cast<int32>(Read.Num()), 4))
	{
		return true;
	}
	const int32 WantW[4] = {8, 4, 2, 1};
	const int32 WantH[4] = {4, 2, 1, 1};
	for (int32 I = 0; I < 4; ++I)
	{
		const FString At = FString::Printf(TEXT("mip %d"), I);
		TestEqual(At + TEXT(" width"), Read[I].Width, WantW[I]);
		TestEqual(At + TEXT(" height"), Read[I].Height, WantH[I]);
		TestEqual(At + TEXT(" block bytes"), static_cast<int32>(Read[I].Blocks.Num()), static_cast<int32>(Mips[I].Blocks.Num()));
		TestEqual(At + TEXT(" differing bytes"), DiffBytes(Read[I].Blocks, Mips[I].Blocks), 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwNormalCacheHeaderTest, "MorrowindUE.Data.NormalCache.Header", MW_TEST_FLAGS)

bool FMwNormalCacheHeaderTest::RunTest(const FString&)
{
	// The file is a plain DDS: the magic, then the header that says what size the mips are and how many of them.
	TArray<FMwCompressedMip> Mips;
	if (!TestTrue(TEXT("the mip chain encodes"), BuildChain(Mips)))
	{
		return true;
	}
	TArray<uint8> File;
	if (!TestTrue(TEXT("the cache file is written"), MwWriteNormalCache(Mips, GoodStamp(), File)))
	{
		return true;
	}
	TestEqual(TEXT("the magic is DDS "), static_cast<int32>(ReadU32LE(File, 0)), 0x20534444);
	TestEqual(TEXT("the header size"), static_cast<int32>(ReadU32LE(File, 4)), 124);
	TestEqual(TEXT("the FourCC is ATI2"), static_cast<int32>(ReadU32LE(File, 84)), 0x32495441);
	TestEqual(TEXT("the width"), static_cast<int32>(ReadU32LE(File, 16)), 8);
	TestEqual(TEXT("the height"), static_cast<int32>(ReadU32LE(File, 12)), 4);
	TestEqual(TEXT("the mip count"), static_cast<int32>(ReadU32LE(File, 28)), 4);
	// The stamp sits in the reserved words: MWN1, then the colour texture hash, the kind and the version.
	TestEqual(TEXT("the cache marker"), static_cast<int32>(ReadU32LE(File, 32)), 0x314E574D);
	TestEqual(TEXT("the source crc"), static_cast<int32>(ReadU32LE(File, 36)), 0x12345678);
	TestEqual(TEXT("the kind"), static_cast<int32>(ReadU32LE(File, 40)), 2);
	TestEqual(TEXT("the version"), static_cast<int32>(ReadU32LE(File, 44)), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwNormalCacheStaleTest, "MorrowindUE.Data.NormalCache.Stale", MW_TEST_FLAGS)

bool FMwNormalCacheStaleTest::RunTest(const FString&)
{
	// A file stamped with a different colour texture, a different kind of source or a different encoder version is
	// stale: the reader refuses it rather than painting the wall with the wrong normal.
	TArray<FMwCompressedMip> Mips;
	if (!TestTrue(TEXT("the mip chain encodes"), BuildChain(Mips)))
	{
		return true;
	}
	TArray<uint8> File;
	if (!TestTrue(TEXT("the cache file is written"), MwWriteNormalCache(Mips, GoodStamp(), File)))
	{
		return true;
	}

	const FMwNormalStamp Good = GoodStamp();

	FMwNormalStamp OtherTexture = Good;
	++OtherTexture.SourceCrc;
	TArray<FMwNormalStamp> Stale;
	Stale.Add(OtherTexture);
	FMwNormalStamp OtherKind = Good;
	OtherKind.Kind = 1;
	Stale.Add(OtherKind);
	FMwNormalStamp OtherVersion = Good;
	OtherVersion.Version = 2;
	Stale.Add(OtherVersion);

	for (int32 I = 0; I < Stale.Num(); ++I)
	{
		TArray<FMwCompressedMip> Read;
		const FString At = FString::Printf(TEXT("the stale stamp %d"), I);
		TestFalse(At + TEXT(" is refused"), MwReadNormalCache(File, Stale[I], Read));
		TestEqual(At + TEXT(" reads no mip"), static_cast<int32>(Read.Num()), 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwNormalCacheTruncatedTest, "MorrowindUE.Data.NormalCache.Truncated", MW_TEST_FLAGS)

bool FMwNormalCacheTruncatedTest::RunTest(const FString&)
{
	// The reader counts the bytes: a file that is one byte short, one byte long, cut down to its header or empty is
	// not a cache file.
	TArray<FMwCompressedMip> Mips;
	if (!TestTrue(TEXT("the mip chain encodes"), BuildChain(Mips)))
	{
		return true;
	}
	TArray<uint8> File;
	if (!TestTrue(TEXT("the cache file is written"), MwWriteNormalCache(Mips, GoodStamp(), File)))
	{
		return true;
	}

	TArray<uint8> Short = File;
	Short.SetNum(File.Num() - 1);
	{
		TArray<FMwCompressedMip> Read;
		TestFalse(TEXT("the last byte missing"), MwReadNormalCache(Short, GoodStamp(), Read));
		TestEqual(TEXT("nothing read"), static_cast<int32>(Read.Num()), 0);
	}

	TArray<uint8> Long = File;
	Long.Add(0);
	{
		TArray<FMwCompressedMip> Read;
		TestFalse(TEXT("one byte too many"), MwReadNormalCache(Long, GoodStamp(), Read));
		TestEqual(TEXT("nothing read"), static_cast<int32>(Read.Num()), 0);
	}

	TArray<uint8> Head = File;
	Head.SetNum(100);
	{
		TArray<FMwCompressedMip> Read;
		TestFalse(TEXT("only the first 100 bytes"), MwReadNormalCache(Head, GoodStamp(), Read));
		TestEqual(TEXT("nothing read"), static_cast<int32>(Read.Num()), 0);
	}

	{
		TArray<uint8> Empty;
		TArray<FMwCompressedMip> Read;
		TestFalse(TEXT("no bytes at all"), MwReadNormalCache(Empty, GoodStamp(), Read));
		TestEqual(TEXT("nothing read"), static_cast<int32>(Read.Num()), 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwNormalCacheBadWriteTest, "MorrowindUE.Data.NormalCache.BadWrite", MW_TEST_FLAGS)

bool FMwNormalCacheBadWriteTest::RunTest(const FString&)
{
	// Nothing to write, and a mip whose blocks do not fill it, are both refused before a byte is written.
	{
		TArray<FMwCompressedMip> NoMips;
		TArray<uint8> File;
		TestFalse(TEXT("no mip at all"), MwWriteNormalCache(NoMips, GoodStamp(), File));
		TestEqual(TEXT("nothing written"), static_cast<int32>(File.Num()), 0);
	}

	TArray<FMwCompressedMip> Mips;
	if (!TestTrue(TEXT("the mip chain encodes"), BuildChain(Mips)))
	{
		return true;
	}
	{
		TArray<FMwCompressedMip> ShortChain = Mips;
		ShortChain[0].Blocks.SetNum(ShortChain[0].Blocks.Num() - 1);
		TArray<uint8> File;
		TestFalse(TEXT("a mip one block byte short"), MwWriteNormalCache(ShortChain, GoodStamp(), File));
		TestEqual(TEXT("nothing written"), static_cast<int32>(File.Num()), 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwNormalCacheBc4Test, "MorrowindUE.Data.NormalCache.Bc4", MW_TEST_FLAGS)

bool FMwNormalCacheBc4Test::RunTest(const FString&)
{
	// The same cache file can hold the BC4 height maps of the remaster: the FourCC says ATI1, the blocks are half as
	// big, and reading such a file as BC5 (or a BC5 file as BC4) is refused.
	TArray<FMwCompressedMip> Mips;
	if (!TestTrue(TEXT("the BC4 mip chain encodes"), BuildChainBc4(Mips)))
	{
		return true;
	}

	TArray<uint8> File;
	if (!TestTrue(TEXT("the BC4 cache file is written"), MwWriteNormalCache(Mips, GoodStamp(), File, PF_BC4)))
	{
		return true;
	}
	TestEqual(TEXT("the FourCC is ATI1"), static_cast<int32>(ReadU32LE(File, 84)), 0x31495441);
	// 128 header bytes plus 16 + 8 + 8 + 8 of blocks.
	TestEqual(TEXT("the file size"), static_cast<int32>(File.Num()), 128 + 16 + 8 + 8 + 8);

	TArray<FMwCompressedMip> Read;
	if (!TestTrue(TEXT("the BC4 cache file reads back"), MwReadNormalCache(File, GoodStamp(), Read, PF_BC4)))
	{
		return true;
	}
	if (!TestEqual(TEXT("every mip is there"), static_cast<int32>(Read.Num()), 4))
	{
		return true;
	}
	const int32 WantW[4] = {8, 4, 2, 1};
	const int32 WantH[4] = {4, 2, 1, 1};
	for (int32 I = 0; I < 4; ++I)
	{
		const FString At = FString::Printf(TEXT("mip %d"), I);
		TestEqual(At + TEXT(" width"), Read[I].Width, WantW[I]);
		TestEqual(At + TEXT(" height"), Read[I].Height, WantH[I]);
		TestEqual(At + TEXT(" block bytes"), static_cast<int32>(Read[I].Blocks.Num()), static_cast<int32>(Mips[I].Blocks.Num()));
		TestEqual(At + TEXT(" differing bytes"), DiffBytes(Read[I].Blocks, Mips[I].Blocks), 0);
	}

	// A BC4 file read as BC5: the FourCC does not match, so nothing comes back.
	{
		TArray<FMwCompressedMip> Wrong;
		TestFalse(TEXT("the BC4 file read as BC5"), MwReadNormalCache(File, GoodStamp(), Wrong, PF_BC5));
		TestEqual(TEXT("nothing read"), static_cast<int32>(Wrong.Num()), 0);
	}

	// And a BC5 file read as BC4 is refused the same way.
	TArray<FMwCompressedMip> Bc5Mips;
	if (TestTrue(TEXT("the BC5 mip chain encodes"), BuildChain(Bc5Mips)))
	{
		TArray<uint8> Bc5File;
		if (TestTrue(TEXT("the BC5 cache file is written"), MwWriteNormalCache(Bc5Mips, GoodStamp(), Bc5File)))
		{
			TArray<FMwCompressedMip> Wrong;
			TestFalse(TEXT("the BC5 file read as BC4"), MwReadNormalCache(Bc5File, GoodStamp(), Wrong, PF_BC4));
			TestEqual(TEXT("nothing read"), static_cast<int32>(Wrong.Num()), 0);
		}
	}

	// Writing BC4 blocks under the BC5 format fails on the block sizes, and a format the cache does not hold is
	// refused before a byte is written.
	{
		TArray<uint8> Out;
		TestFalse(TEXT("BC4 blocks written as BC5"), MwWriteNormalCache(Mips, GoodStamp(), Out, PF_BC5));
		TestEqual(TEXT("nothing written"), static_cast<int32>(Out.Num()), 0);
	}
	{
		TArray<uint8> Out;
		TestFalse(TEXT("a format the cache does not hold"), MwWriteNormalCache(Mips, GoodStamp(), Out, PF_DXT1));
		TestEqual(TEXT("nothing written either"), static_cast<int32>(Out.Num()), 0);
	}
	return true;
}
