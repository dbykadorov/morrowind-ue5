#include "Data/MwImage.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Modules/ModuleManager.h"

static FMwImageMip Half(const FMwImageMip& Src)
{
	FMwImageMip Dst;
	Dst.Width = FMath::Max(1, Src.Width / 2);
	Dst.Height = FMath::Max(1, Src.Height / 2);
	Dst.Bgra.SetNumUninitialized(Dst.Width * Dst.Height * 4);
	for (int32 Y = 0; Y < Dst.Height; ++Y)
	{
		for (int32 X = 0; X < Dst.Width; ++X)
		{
			for (int32 C = 0; C < 4; ++C)
			{
				int32 Sum = 0;
				for (int32 DY = 0; DY < 2; ++DY)
				{
					for (int32 DX = 0; DX < 2; ++DX)
					{
						const int32 SX = FMath::Min(X * 2 + DX, Src.Width - 1);
						const int32 SY = FMath::Min(Y * 2 + DY, Src.Height - 1);
						Sum += Src.Bgra[(SY * Src.Width + SX) * 4 + C];
					}
				}
				Dst.Bgra[(Y * Dst.Width + X) * 4 + C] = uint8(Sum / 4);
			}
		}
	}
	return Dst;
}

bool MwDecodePng(TConstArrayView<uint8> Bytes, FMwImage& Out, FString& Error)
{
	constexpr int32 MaxDimension = 16384;
	if (Bytes.Num() == 0)
	{
		Error = TEXT("PNG is empty");
		return false;
	}
	IImageWrapperModule& Module = FModuleManager::GetModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	TSharedPtr<IImageWrapper> Wrapper = Module.CreateImageWrapper(EImageFormat::PNG);
	if (!Wrapper.IsValid() || !Wrapper->SetCompressed(Bytes.GetData(), Bytes.Num()))
	{
		Error = TEXT("PNG does not decode");
		return false;
	}
	const int32 Width = Wrapper->GetWidth();
	const int32 Height = Wrapper->GetHeight();
	if (Width <= 0 || Height <= 0 || Width > MaxDimension || Height > MaxDimension)
	{
		Error = FString::Printf(TEXT("PNG size %dx%d is out of range"), Width, Height);
		return false;
	}
	FMwImageMip Top;
	if (!Wrapper->GetRaw(ERGBFormat::BGRA, 8, Top.Bgra) || Top.Bgra.Num() != Width * Height * 4)
	{
		Error = TEXT("PNG does not decode");
		return false;
	}
	Top.Width = Width;
	Top.Height = Height;
	FMwImage Result;
	Result.Mips.Add(MoveTemp(Top));
	while (Result.Mips.Last().Width > 1 || Result.Mips.Last().Height > 1)
	{
		FMwImageMip Next = Half(Result.Mips.Last());
		Result.Mips.Add(MoveTemp(Next));
	}
	Out = MoveTemp(Result);
	return true;
}

bool MwEncodePng(const FMwImageMip& Mip, TArray64<uint8>& Out)
{
	if (Mip.Width <= 0 || Mip.Height <= 0 || Mip.Bgra.Num() != Mip.Width * Mip.Height * 4)
	{
		return false;
	}
	IImageWrapperModule& Module = FModuleManager::GetModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	TSharedPtr<IImageWrapper> Wrapper = Module.CreateImageWrapper(EImageFormat::PNG);
	if (!Wrapper.IsValid() || !Wrapper->SetRaw(Mip.Bgra.GetData(), Mip.Bgra.Num(), Mip.Width, Mip.Height, ERGBFormat::BGRA, 8))
	{
		return false;
	}
	Out = Wrapper->GetCompressed();
	return Out.Num() > 0;
}

void MwBuildMips(FMwImage& Image)
{
	while (Image.Mips.Num() > 0 && (Image.Mips.Last().Width > 1 || Image.Mips.Last().Height > 1))
	{
		FMwImageMip Next = Half(Image.Mips.Last());
		Image.Mips.Add(MoveTemp(Next));
	}
}
