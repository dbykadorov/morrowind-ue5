/* MwDds.cpp */
#include "MwDds.h"
#include "Misc/Parse.h"

static inline uint32 ReadU32(const uint8* p)
{
	return *reinterpret_cast<const uint32*>(p);
}

static uint32 CeilDiv(uint32 a, uint32 b)
{
	return (a + b - 1) / b;
}

bool MwParseDds(TConstArrayView<uint8> Bytes, FMwDds& Out, FString& Error)
{
	if (Bytes.Num() < 128)
	{
		Error = TEXT("DDS too short");
		return false;
	}
	const uint8* p = Bytes.GetData();
	if (p[0] != 'D' || p[1] != 'D' || p[2] != 'S' || p[3] != ' ')
	{
		Error = TEXT("Invalid DDS magic");
		return false;
	}
	// Header fields
	uint32 dwSize = ReadU32(p + 4);
	if (dwSize != 124)
	{
		Error = TEXT("Invalid DDS header size");
		return false;
	}
	uint32 dwFlags = ReadU32(p + 8);
	uint32 dwHeight = ReadU32(p + 12);
	uint32 dwWidth = ReadU32(p + 16);
	uint32 dwPitch = ReadU32(p + 20);
	uint32 dwDepth = ReadU32(p + 24);
	uint32 dwMipMapCount = ReadU32(p + 28);
	// Skip reserved
	const uint8* pf = p + 76;
	uint32 pfSize = ReadU32(pf);
	uint32 pfFlags = ReadU32(pf + 4);
	uint32 pfFourCC = ReadU32(pf + 8);
	uint32 pfRGBBitCount = ReadU32(pf + 12);
	uint32 pfRMask = ReadU32(pf + 16);
	uint32 pfGMask = ReadU32(pf + 20);
	uint32 pfBMask = ReadU32(pf + 24);
	uint32 pfAMask = ReadU32(pf + 28);

	// DX10 check
	if (pfFourCC == 0x30315844) // 'DX10'
	{
		Error = TEXT("DX10 DDS not supported");
		return false;
	}

	EMwDdsFormat Format = EMwDdsFormat::Unsupported;
	if (pfFourCC == 0x31545844) // 'DXT1'
	{
		Format = EMwDdsFormat::BC1;
	}
	else if (pfFourCC == 0x33545844) // 'DXT3'
	{
		Format = EMwDdsFormat::BC2;
	}
	else if (pfFourCC == 0x35545844) // 'DXT5'
	{
		Format = EMwDdsFormat::BC3;
	}
	else if (pfFlags & 0x40) // DDPF_RGB
	{
		if (pfRGBBitCount == 32)
		{
			if (pfRMask == 0x00FF0000 && pfGMask == 0x0000FF00 && pfBMask == 0x000000FF && pfAMask == 0xFF000000)
			{
				Format = EMwDdsFormat::BGRA8;
			}
			else if (pfRMask == 0x000000FF && pfGMask == 0x0000FF00 && pfBMask == 0x00FF0000 && pfAMask == 0xFF000000)
			{
				Format = EMwDdsFormat::RGBA8;
			}
			else
			{
				Format = EMwDdsFormat::RGBA8;
			}
		}
		else if (pfRGBBitCount == 24)
		{
			Format = EMwDdsFormat::BGR8;
		}
	}

	if (Format == EMwDdsFormat::Unsupported)
	{
		Error = TEXT("Unsupported DDS format");
		return false;
	}

	int32 MipCount = dwMipMapCount > 0 ? dwMipMapCount : 1;
	Out.Format = Format;
	Out.Mips.Reset();

	int32 Offset = 128;
	int32 CurW = dwWidth;
	int32 CurH = dwHeight;
	for (int32 i = 0; i < MipCount; ++i)
	{
		int32 W = CurW;
		int32 H = CurH;
		if (W <= 0) W = 1;
		if (H <= 0) H = 1;

		int32 BlockW = CeilDiv(W, 4);
		int32 BlockH = CeilDiv(H, 4);
		int32 DataSize = 0;
		if (Format == EMwDdsFormat::BC1)
		{
			DataSize = BlockW * BlockH * 8;
		}
		else if (Format == EMwDdsFormat::BC2 || Format == EMwDdsFormat::BC3)
		{
			DataSize = BlockW * BlockH * 16;
		}
		else
		{
			int32 BytesPerPixel = 0;
			if (Format == EMwDdsFormat::BGRA8 || Format == EMwDdsFormat::RGBA8)
				BytesPerPixel = 4;
			else if (Format == EMwDdsFormat::BGR8)
				BytesPerPixel = 3;
			DataSize = W * H * BytesPerPixel;
		}

		if (Offset + DataSize > Bytes.Num())
		{
			if (i == 0)
			{
				Error = TEXT("Top mip data incomplete");
				return false;
			}
			break;
		}

		FMwDdsMip Mip;
		Mip.Width = W;
		Mip.Height = H;
		Mip.Data.SetNumUninitialized(DataSize);
		if (DataSize > 0)
		{
			FMemory::Memcpy(Mip.Data.GetData(), p + Offset, DataSize);
		}
		Out.Mips.Add(Mip);
		Offset += DataSize;
		CurW = FMath::Max(1, CurW / 2);
		CurH = FMath::Max(1, CurH / 2);
	}
	return true;
}

// BCn decoding as Pillow's BcnDecode.c (the reference of the PNG cache): 5/6-bit expansion by bit replication,
// integer interpolation; BC2/BC3 always use four colours and keep alpha in the first 8 bytes of the block.
static void DecodeColorBlock(const uint8* Src, bool bSeparateAlpha, uint8 Out[16][4])
{
	const uint16 C0 = static_cast<uint16>(Src[0] | (Src[1] << 8));
	const uint16 C1 = static_cast<uint16>(Src[2] | (Src[3] << 8));
	int32 P[4][4];
	auto Decode565 = [](uint16 C, int32* Px)
	{
		int32 R = (C & 0xF800) >> 8; R |= R >> 5;
		int32 G = (C & 0x07E0) >> 3; G |= G >> 6;
		int32 B = (C & 0x001F) << 3; B |= B >> 5;
		Px[0] = R; Px[1] = G; Px[2] = B; Px[3] = 255;
	};
	Decode565(C0, P[0]);
	Decode565(C1, P[1]);
	for (int32 Ch = 0; Ch < 3; ++Ch)
	{
		if (C0 > C1 || bSeparateAlpha)
		{
			P[2][Ch] = (2 * P[0][Ch] + P[1][Ch]) / 3;
			P[3][Ch] = (P[0][Ch] + 2 * P[1][Ch]) / 3;
		}
		else
		{
			P[2][Ch] = (P[0][Ch] + P[1][Ch]) / 2;
			P[3][Ch] = 0;
		}
	}
	P[2][3] = 255;
	P[3][3] = (C0 > C1 || bSeparateAlpha) ? 255 : 0;
	const uint32 Lut = ReadU32(Src + 4);
	for (int32 N = 0; N < 16; ++N)
	{
		const int32* Px = P[(Lut >> (2 * N)) & 3];
		Out[N][0] = static_cast<uint8>(Px[2]);
		Out[N][1] = static_cast<uint8>(Px[1]);
		Out[N][2] = static_cast<uint8>(Px[0]);
		Out[N][3] = static_cast<uint8>(Px[3]);
	}
}

static void DecodeBc2Alpha(const uint8* Src, uint8 Out[16][4])
{
	for (int32 N = 0; N < 16; ++N)
	{
		const int32 Bit = N * 4;
		const uint8 A = (Src[Bit >> 3] >> (Bit & 7)) & 0x0F;
		Out[N][3] = static_cast<uint8>((A << 4) | A);
	}
}

static void DecodeBc3Alpha(const uint8* Src, uint8 Out[16][4])
{
	const int32 A0 = Src[0];
	const int32 A1 = Src[1];
	int32 A[8] = {A0, A1};
	if (A0 > A1)
	{
		for (int32 I = 1; I <= 6; ++I)
		{
			A[I + 1] = ((7 - I) * A0 + I * A1) / 7;
		}
	}
	else
	{
		for (int32 I = 1; I <= 4; ++I)
		{
			A[I + 1] = ((5 - I) * A0 + I * A1) / 5;
		}
		A[6] = 0;
		A[7] = 255;
	}
	const uint32 Lut1 = Src[2] | (Src[3] << 8) | (Src[4] << 16);
	const uint32 Lut2 = Src[5] | (Src[6] << 8) | (Src[7] << 16);
	for (int32 N = 0; N < 16; ++N)
	{
		const uint32 Code = N < 8 ? (Lut1 >> (3 * N)) & 7 : (Lut2 >> (3 * (N - 8))) & 7;
		Out[N][3] = static_cast<uint8>(A[Code]);
	}
}

static bool DecodeBcn(const FMwDdsMip& MipInfo, EMwDdsFormat Format, TArray<uint8>& OutBgra, FString& Error)
{
	const int32 W = MipInfo.Width;
	const int32 H = MipInfo.Height;
	const int32 BlockBytes = Format == EMwDdsFormat::BC1 ? 8 : 16;
	const int32 BlocksX = CeilDiv(W, 4);
	const int32 BlocksY = CeilDiv(H, 4);
	if (MipInfo.Data.Num() < BlocksX * BlocksY * BlockBytes)
	{
		Error = TEXT("Mip data incomplete");
		return false;
	}
	const uint8* Data = MipInfo.Data.GetData();
	uint8 Px[16][4];
	for (int32 By = 0; By < BlocksY; ++By)
	{
		for (int32 Bx = 0; Bx < BlocksX; ++Bx)
		{
			const uint8* Block = Data + (By * BlocksX + Bx) * BlockBytes;
			if (Format == EMwDdsFormat::BC1)
			{
				DecodeColorBlock(Block, false, Px);
			}
			else
			{
				DecodeColorBlock(Block + 8, true, Px);
				if (Format == EMwDdsFormat::BC2)
				{
					DecodeBc2Alpha(Block, Px);
				}
				else
				{
					DecodeBc3Alpha(Block, Px);
				}
			}
			for (int32 N = 0; N < 16; ++N)
			{
				const int32 X = Bx * 4 + (N & 3);
				const int32 Y = By * 4 + (N >> 2);
				if (X < W && Y < H)
				{
					FMemory::Memcpy(&OutBgra[(Y * W + X) * 4], Px[N], 4);
				}
			}
		}
	}
	return true;
}

bool MwDecodeDdsMip(const FMwDds& Dds, int32 Mip, TArray<uint8>& OutBgra, FString& Error)
{
	if (Mip < 0 || Mip >= Dds.Mips.Num())
	{
		Error = TEXT("Mip index out of range");
		return false;
	}
	const FMwDdsMip& MipInfo = Dds.Mips[Mip];
	int32 W = MipInfo.Width;
	int32 H = MipInfo.Height;
	if (W <= 0 || H <= 0)
	{
		Error = TEXT("Invalid mip size");
		return false;
	}
	int32 PixelCount = W * H;
	OutBgra.SetNumUninitialized(PixelCount * 4);
	FMemory::Memset(OutBgra.GetData(), 0, PixelCount * 4);

	switch (Dds.Format)
	{
	case EMwDdsFormat::BC1:
	case EMwDdsFormat::BC2:
	case EMwDdsFormat::BC3:
		if (!DecodeBcn(MipInfo, Dds.Format, OutBgra, Error))
		{
			return false;
		}
		break;
	case EMwDdsFormat::BGRA8:
	{
		const uint8* Src = MipInfo.Data.GetData();
		const int32 Bytes = W * H * 4;
		FMemory::Memcpy(OutBgra.GetData(), Src, Bytes);
		break;
	}
	case EMwDdsFormat::RGBA8:
	{
		const uint8* Src = MipInfo.Data.GetData();
		uint8* Dst = OutBgra.GetData();
		for (int32 i = 0; i < W * H; ++i)
		{
			uint8 r = Src[i * 4 + 0];
			uint8 g = Src[i * 4 + 1];
			uint8 b = Src[i * 4 + 2];
			uint8 a = Src[i * 4 + 3];
			Dst[i * 4 + 0] = b;
			Dst[i * 4 + 1] = g;
			Dst[i * 4 + 2] = r;
			Dst[i * 4 + 3] = a;
		}
		break;
	}
	case EMwDdsFormat::BGR8:
	{
		const uint8* Src = MipInfo.Data.GetData();
		uint8* Dst = OutBgra.GetData();
		for (int32 i = 0; i < W * H; ++i)
		{
			Dst[i * 4 + 0] = Src[i * 3 + 0];
			Dst[i * 4 + 1] = Src[i * 3 + 1];
			Dst[i * 4 + 2] = Src[i * 3 + 2];
			Dst[i * 4 + 3] = 255;
		}
		break;
	}
	default:
		Error = TEXT("Unsupported format");
		return false;
	}
	return true;
}
