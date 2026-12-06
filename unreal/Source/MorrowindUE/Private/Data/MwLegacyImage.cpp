#include "Data/MwLegacyImage.h"
#include "Data/MwImage.h"
#include "Misc/Paths.h"

namespace
{
	static bool ReadLittleInt32(const TConstArrayView<uint8>& Bytes, int32 Offset, int32& Out)
	{
		if (Offset + 3 >= Bytes.Num())
		{
			return false;
		}
		Out = Bytes[Offset] | (Bytes[Offset + 1] << 8) | (Bytes[Offset + 2] << 16) | (Bytes[Offset + 3] << 24);
		return true;
	}
	static bool ReadLittleInt16(const TConstArrayView<uint8>& Bytes, int32 Offset, int32& Out)
	{
		if (Offset + 1 >= Bytes.Num())
		{
			return false;
		}
		Out = Bytes[Offset] | (Bytes[Offset + 1] << 8);
		return true;
	}
}

bool MwDecodeTga(TConstArrayView<uint8> Bytes, FMwImage& Out, FString& Error)
{
	if (Bytes.Num() < 18)
	{
		Error = TEXT("TGA is too small");
		return false;
	}
	const uint8 IdLength = Bytes[0];
	const uint8 ColorMapType = Bytes[1];
	const uint8 ImageType = Bytes[2];
	const uint16 Width = Bytes[12] | (Bytes[13] << 8);
	const uint16 Height = Bytes[14] | (Bytes[15] << 8);
	const uint8 PixelDepth = Bytes[16];
	const uint8 Descriptor = Bytes[17];
	if (ImageType != 2 && ImageType != 10)
	{
		Error = TEXT("TGA image type not supported");
		return false;
	}
	if (ColorMapType != 0)
	{
		Error = TEXT("TGA colormap not supported");
		return false;
	}
	if (PixelDepth != 24 && PixelDepth != 32)
	{
		Error = TEXT("TGA pixel depth not supported");
		return false;
	}
	if (Width == 0 || Height == 0)
	{
		Error = TEXT("TGA has zero size");
		return false;
	}
	const int32 PixelSize = PixelDepth / 8;
	const int32 TotalPixels = Width * Height;
	const int32 DataOffset = 18 + IdLength;
	if (DataOffset > Bytes.Num())
	{
		Error = TEXT("TGA header extends beyond data");
		return false;
	}
	TArray<uint8> Raw;
	Raw.SetNumUninitialized(TotalPixels * PixelSize);
	int32 Pos = DataOffset;
	if (ImageType == 2)
	{
		if (Bytes.Num() < DataOffset + TotalPixels * PixelSize)
		{
			Error = TEXT("TGA data too short");
			return false;
		}
		for (int32 I = 0; I < TotalPixels; ++I)
		{
			for (int32 B = 0; B < PixelSize; ++B)
			{
				Raw[I * PixelSize + B] = Bytes[Pos++];
			}
		}
	}
	else
	{
		int32 PixelIndex = 0;
		while (PixelIndex < TotalPixels)
		{
			if (Pos >= Bytes.Num())
			{
				Error = TEXT("TGA RLE truncated");
				return false;
			}
			const uint8 PacketHeader = Bytes[Pos++];
			const int32 PacketSize = (PacketHeader & 0x7F) + 1;
			const bool IsRLE = (PacketHeader & 0x80) != 0;
			if (IsRLE)
			{
				if (Pos + PixelSize > Bytes.Num())
				{
					Error = TEXT("TGA RLE truncated");
					return false;
				}
				uint8 Template[4];
				for (int32 B = 0; B < PixelSize; ++B)
				{
					Template[B] = Bytes[Pos + B];
				}
				Pos += PixelSize;
				for (int32 C = 0; C < PacketSize && PixelIndex < TotalPixels; ++C)
				{
					for (int32 B = 0; B < PixelSize; ++B)
					{
						Raw[PixelIndex * PixelSize + B] = Template[B];
					}
					++PixelIndex;
				}
			}
			else
			{
				for (int32 C = 0; C < PacketSize && PixelIndex < TotalPixels; ++C)
				{
					if (Pos + PixelSize > Bytes.Num())
					{
						Error = TEXT("TGA RLE truncated");
						return false;
					}
					for (int32 B = 0; B < PixelSize; ++B)
					{
						Raw[PixelIndex * PixelSize + B] = Bytes[Pos + B];
					}
					Pos += PixelSize;
					++PixelIndex;
				}
			}
		}
	}
	const bool TopLeft = (Descriptor & 0x20) != 0;
	FMwImageMip Top;
	Top.Width = Width;
	Top.Height = Height;
	Top.Bgra.SetNumUninitialized(Width * Height * 4);
	for (int32 YFile = 0; YFile < Height; ++YFile)
	{
		const int32 DestY = TopLeft ? YFile : (Height - 1 - YFile);
		for (int32 X = 0; X < Width; ++X)
		{
			const int32 FileIndex = YFile * Width + X;
			const int32 SrcOffset = FileIndex * PixelSize;
			const int32 DestOffset = (DestY * Width + X) * 4;
			if (PixelDepth == 24)
			{
				Top.Bgra[DestOffset + 0] = Raw[SrcOffset + 0];
				Top.Bgra[DestOffset + 1] = Raw[SrcOffset + 1];
				Top.Bgra[DestOffset + 2] = Raw[SrcOffset + 2];
				Top.Bgra[DestOffset + 3] = 255;
			}
			else
			{
				Top.Bgra[DestOffset + 0] = Raw[SrcOffset + 0];
				Top.Bgra[DestOffset + 1] = Raw[SrcOffset + 1];
				Top.Bgra[DestOffset + 2] = Raw[SrcOffset + 2];
				Top.Bgra[DestOffset + 3] = Raw[SrcOffset + 3];
			}
		}
	}
	FMwImage Result;
	Result.Mips.Add(MoveTemp(Top));
	MwBuildMips(Result);
	Out = MoveTemp(Result);
	return true;
}

bool MwDecodeBmp(TConstArrayView<uint8> Bytes, FMwImage& Out, FString& Error)
{
	if (Bytes.Num() < 54)
	{
		Error = TEXT("BMP is too small");
		return false;
	}
	if (Bytes[0] != 0x42 || Bytes[1] != 0x4D)
	{
		Error = TEXT("BMP signature invalid");
		return false;
	}
	int32 PixelOffset = 0;
	if (!ReadLittleInt32(Bytes, 10, PixelOffset))
	{
		Error = TEXT("BMP parse error");
		return false;
	}
	int32 Width = 0;
	int32 HeightSigned = 0;
	int32 BitsPerPixel = 0;
	if (!ReadLittleInt32(Bytes, 18, Width) || !ReadLittleInt32(Bytes, 22, HeightSigned) || !ReadLittleInt32(Bytes, 28, BitsPerPixel))
	{
		Error = TEXT("BMP parse error");
		return false;
	}
	if (Width <= 0)
	{
		Error = TEXT("BMP width invalid");
		return false;
	}
	if (BitsPerPixel != 24 && BitsPerPixel != 32)
	{
		Error = TEXT("BMP bits per pixel not supported");
		return false;
	}
	const bool TopDown = HeightSigned < 0;
	const int32 Height = FMath::Abs(HeightSigned);
	const int32 PixelSize = BitsPerPixel / 8;
	const int32 RowStride = ((Width * BitsPerPixel + 31) / 32) * 4;
	if (PixelOffset + RowStride * Height > Bytes.Num())
	{
		Error = TEXT("BMP data truncated");
		return false;
	}
	FMwImageMip Top;
	Top.Width = Width;
	Top.Height = Height;
	Top.Bgra.SetNumUninitialized(Width * Height * 4);
	int32 Pos = PixelOffset;
	for (int32 YFile = 0; YFile < Height; ++YFile)
	{
		const int32 DestY = TopDown ? YFile : (Height - 1 - YFile);
		for (int32 X = 0; X < Width; ++X)
		{
			const int32 DestOffset = (DestY * Width + X) * 4;
			if (BitsPerPixel == 24)
			{
				Top.Bgra[DestOffset + 0] = Bytes[Pos + 0];
				Top.Bgra[DestOffset + 1] = Bytes[Pos + 1];
				Top.Bgra[DestOffset + 2] = Bytes[Pos + 2];
				Top.Bgra[DestOffset + 3] = 255;
			}
			else
			{
				Top.Bgra[DestOffset + 0] = Bytes[Pos + 0];
				Top.Bgra[DestOffset + 1] = Bytes[Pos + 1];
				Top.Bgra[DestOffset + 2] = Bytes[Pos + 2];
				Top.Bgra[DestOffset + 3] = 255;
			}
			Pos += PixelSize;
		}
		Pos += RowStride - Width * PixelSize;
	}
	FMwImage Result;
	Result.Mips.Add(MoveTemp(Top));
	MwBuildMips(Result);
	Out = MoveTemp(Result);
	return true;
}
