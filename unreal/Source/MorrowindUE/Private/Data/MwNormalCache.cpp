/* MwNormalCache.cpp */
#include "Data/MwNormalCache.h"

namespace
{
	// The whole DDS header of these files: 4 magic bytes then the 124 byte header, so the mip data starts at 128.
	const int32 HeaderBytes = 128;
	const uint32 DdsMagic = 0x20534444;      // 'D','D','S',' '
	const uint32 MwnMagic = 0x314E574D;      // 'M','W','N','1' in reserved1[0]
	const uint32 Ati2FourCC = 0x32495441;    // 'A','T','I','2' (BC5, the two channels of a normal map)
	const uint32 Ati1FourCC = 0x31495441;    // 'A','T','I','1' (BC4, the one channel of a height map)

	// Little endian uint32 at the given offset of the buffer.
	void WriteU32(uint8* P, uint32 V)
	{
		P[0] = static_cast<uint8>(V & 0xFF);
		P[1] = static_cast<uint8>((V >> 8) & 0xFF);
		P[2] = static_cast<uint8>((V >> 16) & 0xFF);
		P[3] = static_cast<uint8>((V >> 24) & 0xFF);
	}

	uint32 ReadU32(const uint8* P)
	{
		return static_cast<uint32>(P[0]) | (static_cast<uint32>(P[1]) << 8) | (static_cast<uint32>(P[2]) << 16) | (static_cast<uint32>(P[3]) << 24);
	}

	// The bytes of every mip one after the other, top first.
	int64 MipDataBytes(const TArray<FMwCompressedMip>& Mips)
	{
		int64 Bytes = 0;
		for (const FMwCompressedMip& Mip : Mips)
		{
			Bytes += Mip.Blocks.Num();
		}
		return Bytes;
	}
}

bool MwWriteNormalCache(const TArray<FMwCompressedMip>& Mips, const FMwNormalStamp& Stamp, TArray<uint8>& Out, EPixelFormat Format)
{
	Out.Reset();
	// The cache holds the BC5 normals or the BC4 heights of the remaster; nothing else has a FourCC here.
	if (Format != PF_BC5 && Format != PF_BC4)
	{
		return false;
	}
	if (Mips.Num() <= 0)
	{
		return false;
	}
	// Every mip must carry exactly the blocks the format needs for its size, else the file would lie about it.
	for (const FMwCompressedMip& Mip : Mips)
	{
		if (Mip.Width < 1 || Mip.Height < 1)
		{
			Out.Reset();
			return false;
		}
		if (static_cast<int64>(Mip.Blocks.Num()) != FMwTextureBuilder::CompressedMipSize(Format, Mip.Width, Mip.Height))
		{
			Out.Reset();
			return false;
		}
	}

	const FMwCompressedMip& Top = Mips[0];
	const int64 DataBytes = MipDataBytes(Mips);
	Out.SetNumUninitialized(HeaderBytes + DataBytes);
	uint8* P = Out.GetData();

	// Magic, then the 124 byte header at offset 4.
	WriteU32(P + 0, DdsMagic);
	WriteU32(P + 4, 124);
	WriteU32(P + 8, 0x000A1007); // CAPS | HEIGHT | WIDTH | PIXELFORMAT | MIPMAPCOUNT | LINEARSIZE
	WriteU32(P + 12, static_cast<uint32>(Top.Height));
	WriteU32(P + 16, static_cast<uint32>(Top.Width));
	WriteU32(P + 20, static_cast<uint32>(Mips[0].Blocks.Num())); // dwPitchOrLinearSize: the bytes of mip 0
	WriteU32(P + 24, 0);                                         // dwDepth
	WriteU32(P + 28, static_cast<uint32>(Mips.Num()));           // dwMipMapCount
	// dwReserved1[11] at +28 of the header: the stamp, then zeros.
	WriteU32(P + 32, MwnMagic);
	WriteU32(P + 36, Stamp.SourceCrc);
	WriteU32(P + 40, Stamp.Kind);
	WriteU32(P + 44, Stamp.Version);
	// The reserved words run from file offset 32 to 75: the stamp in the first four, zeros in the other seven.
	for (int32 I = 4; I < 11; ++I)
	{
		WriteU32(P + 32 + 4 * I, 0);
	}
	// The pixel format at +72 of the header: a FourCC, no bit count, no masks.
	WriteU32(P + 76, 32);
	WriteU32(P + 80, 0x4);       // DDPF_FOURCC
	WriteU32(P + 84, Format == PF_BC5 ? Ati2FourCC : Ati1FourCC);
	for (int32 I = 3; I < 8; ++I)
	{
		WriteU32(P + 76 + 4 * I, 0);
	}
	// dwCaps at +104 of the header, then dwCaps2, the cubemap fields and the last reserved word.
	WriteU32(P + 108, 0x401008); // COMPLEX | TEXTURE | MIPMAP
	// dwCaps2, the three cubemap words and the last reserved word follow it, all zero.
	for (int32 I = 1; I <= 4; ++I)
	{
		WriteU32(P + 108 + 4 * I, 0);
	}

	// Then the blocks of every mip, top first.
	int64 Offset = HeaderBytes;
	for (const FMwCompressedMip& Mip : Mips)
	{
		if (Mip.Blocks.Num() > 0)
		{
			FMemory::Memcpy(P + Offset, Mip.Blocks.GetData(), Mip.Blocks.Num());
		}
		Offset += Mip.Blocks.Num();
	}
	return true;
}

bool MwReadNormalCache(TConstArrayView<uint8> Bytes, const FMwNormalStamp& Want, TArray<FMwCompressedMip>& OutMips, EPixelFormat Format)
{
	OutMips.Reset();
	if (Format != PF_BC5 && Format != PF_BC4)
	{
		return false;
	}
	if (Bytes.Num() < HeaderBytes)
	{
		return false;
	}
	const uint8* P = Bytes.GetData();
	if (ReadU32(P + 0) != DdsMagic || ReadU32(P + 4) != 124)
	{
		return false;
	}
	// The stamp sits in the reserved words of the header: it has to say MWN1 and match what the caller wants.
	if (ReadU32(P + 32) != MwnMagic)
	{
		return false;
	}
	FMwNormalStamp Got;
	Got.SourceCrc = ReadU32(P + 36);
	Got.Kind = ReadU32(P + 40);
	Got.Version = ReadU32(P + 44);
	if (!(Got == Want))
	{
		return false;
	}
	// The pixel format must carry the FourCC of the wanted format, whatever the rest of it says.
	if (ReadU32(P + 80) != 0x4 || ReadU32(P + 84) != (Format == PF_BC5 ? Ati2FourCC : Ati1FourCC))
	{
		return false;
	}
	const int32 MipCount = static_cast<int32>(ReadU32(P + 28));
	if (MipCount < 1)
	{
		return false;
	}
	const int32 TopWidth = static_cast<int32>(ReadU32(P + 16));
	const int32 TopHeight = static_cast<int32>(ReadU32(P + 12));
	if (TopWidth < 1 || TopHeight < 1)
	{
		return false;
	}

	// The mip data after the header must be exactly the blocks of the chain the header promises: no more, no less.
	const int64 DataEnd = static_cast<int64>(Bytes.Num()) - HeaderBytes;
	int64 Offset = 0;
	TArray<FMwCompressedMip> Mips;
	// A header could claim more mips than the bytes could ever hold; reserve only what the data can fit.
	Mips.Reserve(FMath::Min(MipCount, static_cast<int32>(DataEnd / FMwTextureBuilder::CompressedMipSize(Format, 1, 1)) + 1));
	for (int32 K = 0; K < MipCount; ++K)
	{
		const int32 W = FMath::Max(1, TopWidth >> K);
		const int32 H = FMath::Max(1, TopHeight >> K);
		const int64 Size = FMwTextureBuilder::CompressedMipSize(Format, W, H);
		if (Offset + Size > DataEnd)
		{
			OutMips.Reset();
			return false;
		}
		FMwCompressedMip Mip;
		Mip.Width = W;
		Mip.Height = H;
		Mip.Blocks.SetNumUninitialized(static_cast<int32>(Size));
		if (Size > 0)
		{
			FMemory::Memcpy(Mip.Blocks.GetData(), P + HeaderBytes + Offset, static_cast<int32>(Size));
		}
		Mips.Add(MoveTemp(Mip));
		Offset += Size;
	}
	if (Offset != DataEnd)
	{
		OutMips.Reset();
		return false;
	}
	OutMips = MoveTemp(Mips);
	return true;
}
