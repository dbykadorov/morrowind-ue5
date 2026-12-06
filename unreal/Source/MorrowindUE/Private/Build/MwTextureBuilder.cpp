#include "Build/MwTextureBuilder.h"
#include "Data/MwImage.h"
#include "Engine/Texture2D.h"

namespace
{
	UTexture2D* BuildBgra(const FMwImage& Image, const FString& Key, bool bSrgb);
}

UTexture2D* FMwTextureBuilder::Build(const FMwImage& Image, const FString& Key)
{
	return BuildBgra(Image, Key, true);
}

UTexture2D* FMwTextureBuilder::BuildLinear(const FMwImage& Image, const FString& Key)
{
	return BuildBgra(Image, Key, false);
}

namespace
{
UTexture2D* BuildBgra(const FMwImage& Image, const FString& Key, bool bSrgb)
{
	if (Image.Mips.Num() == 0)
	{
		return nullptr;
	}
	const FMwImageMip& Top = Image.Mips[0];
	UTexture2D* Texture = UTexture2D::CreateTransient(Top.Width, Top.Height, PF_B8G8R8A8, MakeUniqueObjectName(GetTransientPackage(), UTexture2D::StaticClass(), FName(TEXT("T_") + Key.Replace(TEXT("/"), TEXT("__")))));
	if (!Texture)
	{
		return nullptr;
	}
	FTexturePlatformData* Data = Texture->GetPlatformData();
	{
		FTexture2DMipMap& Mip0 = Data->Mips[0];
		void* Dest = Mip0.BulkData.Lock(LOCK_READ_WRITE);
		FMemory::Memcpy(Dest, Top.Bgra.GetData(), Top.Bgra.Num());
		Mip0.BulkData.Unlock();
	}
	for (int32 M = 1; M < Image.Mips.Num(); ++M)
	{
		const FMwImageMip& Src = Image.Mips[M];
		FTexture2DMipMap* Mip = new FTexture2DMipMap(Src.Width, Src.Height, 1);
		Data->Mips.Add(Mip);
		Mip->BulkData.Lock(LOCK_READ_WRITE);
		void* Dest = Mip->BulkData.Realloc(Src.Bgra.Num());
		FMemory::Memcpy(Dest, Src.Bgra.GetData(), Src.Bgra.Num());
		Mip->BulkData.Unlock();
	}
	Texture->SRGB = bSrgb;
	Texture->Filter = TF_Trilinear;
	Texture->NeverStream = true;
	Texture->UpdateResource();
	return Texture;
}
}

int64 FMwTextureBuilder::CompressedMipSize(EPixelFormat Format, int32 Width, int32 Height)
{
	// DXT1 and BC4 pack a 4x4 block into 8 bytes, DXT3, DXT5 and BC5 into 16.
	const int64 BlockBytes = (Format == PF_DXT1 || Format == PF_BC4) ? 8 : 16;
	return int64(FMath::Max(1, (Width + 3) / 4)) * int64(FMath::Max(1, (Height + 3) / 4)) * BlockBytes;
}

int64 FMwTextureBuilder::PlatformBytes(const UTexture2D* Texture)
{
	if (!Texture)
	{
		return 0;
	}
	int64 Bytes = 0;
	if (const FTexturePlatformData* Data = Texture->GetPlatformData())
	{
		for (const FTexture2DMipMap& Mip : Data->Mips)
		{
			Bytes += Mip.BulkData.GetBulkDataSize();
		}
	}
	return Bytes;
}

UTexture2D* FMwTextureBuilder::BuildCompressed(EPixelFormat Format, const TArray<FMwCompressedMip>& Mips, const FString& Key)
{
	if (Mips.Num() == 0 || (Format != PF_DXT1 && Format != PF_DXT3 && Format != PF_DXT5 && Format != PF_BC5 && Format != PF_BC4))
	{
		return nullptr;
	}
	for (const FMwCompressedMip& Src : Mips)
	{
		if (Src.Blocks.Num() != CompressedMipSize(Format, Src.Width, Src.Height))
		{
			return nullptr;
		}
	}
	const FMwCompressedMip& Top = Mips[0];
	UTexture2D* Texture = UTexture2D::CreateTransient(Top.Width, Top.Height, Format, MakeUniqueObjectName(GetTransientPackage(), UTexture2D::StaticClass(), FName(TEXT("T_") + Key.Replace(TEXT("/"), TEXT("__")))));
	if (!Texture)
	{
		return nullptr;
	}
	FTexturePlatformData* Data = Texture->GetPlatformData();
	for (int32 M = 0; M < Mips.Num(); ++M)
	{
		const FMwCompressedMip& Src = Mips[M];
		// CreateTransient made mip 0 with the block-aligned size of the format; the others are added here.
		FTexture2DMipMap* Mip = M == 0 ? &Data->Mips[0] : new FTexture2DMipMap(Src.Width, Src.Height, 1);
		if (M > 0)
		{
			Data->Mips.Add(Mip);
		}
		Mip->BulkData.Lock(LOCK_READ_WRITE);
		void* Dest = Mip->BulkData.Realloc(Src.Blocks.Num());
		FMemory::Memcpy(Dest, Src.Blocks.GetData(), Src.Blocks.Num());
		Mip->BulkData.Unlock();
	}
	// The DXT formats carry colour and are read as sRGB; BC5 carries the two angles of a normal map and BC4 a height
	// (runtime step 34), linear numbers that must not be turned into colour.
	Texture->SRGB = Format != PF_BC5 && Format != PF_BC4;
	Texture->Filter = TF_Trilinear;
	Texture->NeverStream = true;
	Texture->UpdateResource();
	return Texture;
}
