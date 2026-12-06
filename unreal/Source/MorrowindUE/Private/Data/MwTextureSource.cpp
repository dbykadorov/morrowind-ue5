/* MwTextureSource.cpp */
#include "Data/MwTextureSource.h"
#include "Data/MwDataFiles.h"
#include "Data/MwDds.h"
#include "Data/MwLegacyImage.h"
#include "Data/MwImage.h"
#include "Build/MwTextureBuilder.h"

static FString NormalizeName(const FString& Name)
{
	FString Out = Name;
	Out.ReplaceInline(TEXT("\\"), TEXT("/"), ESearchCase::CaseSensitive);
	Out = Out.TrimStartAndEnd();
	return Out;
}

static bool StartsWithTextures(const FString& Name)
{
	FString Lower = Name.ToLower();
	return Lower.StartsWith(TEXT("textures/"));
}

FMwTextureInfo MwAlphaStatistics(const TArray<uint8>& Bgra)
{
	FMwTextureInfo Info;
	const int32 Num = Bgra.Num();
	if (Num < 4)
	{
		return Info;
	}
	const int32 PixelCount = Num / 4;
	int32 Histogram[256] = {0};
	for (int32 I = 0; I < PixelCount; ++I)
	{
		const int32 Alpha = Bgra[I * 4 + 3];
		if (Alpha >= 0 && Alpha < 256)
		{
			++Histogram[Alpha];
		}
	}
	int32 Total = PixelCount;
	int32 Clear = 0;
	int32 Opaque = 0;
	constexpr int32 CLEAR_MAX = 5;
	constexpr int32 OPAQUE_MIN = 250;
	for (int32 A = 0; A <= CLEAR_MAX; ++A)
	{
		Clear += Histogram[A];
	}
	for (int32 A = OPAQUE_MIN; A < 256; ++A)
	{
		Opaque += Histogram[A];
	}
	if (Total > 0)
	{
		Info.Opaque = static_cast<double>(Opaque) / Total;
		Info.Clear = static_cast<double>(Clear) / Total;
		Info.Partial = 1.0 - Info.Opaque - Info.Clear;
	}
	return Info;
}

bool MwLoadTexture(const FMwDataFiles& Files, const FString& TextureName, FMwLoadedTexture& Out, FString& Error)
{
	FString Name = NormalizeName(TextureName);
	// A plain texture name lives under textures/. A name that already carries a folder is taken as it stands:
	// the Splash/ pictures of the loading screen sit loose at the top of Data Files (spec 4 of step 21).
	if (!StartsWithTextures(Name) && !Name.Contains(TEXT("/")))
	{
		Name = TEXT("textures/") + Name;
	}
	int32 SlashIdx = INDEX_NONE;
	Name.FindLastChar(TEXT('/'), SlashIdx);
	FString Folder;
	FString FileName;
	if (SlashIdx != INDEX_NONE)
	{
		Folder = Name.Left(SlashIdx);
		FileName = Name.Right(Name.Len() - SlashIdx - 1);
	}
	else
	{
		Folder = TEXT("");
		FileName = Name;
	}
	int32 DotIdx = INDEX_NONE;
	FileName.FindLastChar(TEXT('.'), DotIdx);
	FString Stem;
	FString Extension;
	if (DotIdx != INDEX_NONE)
	{
		Stem = FileName.Left(DotIdx);
		Extension = FileName.Right(FileName.Len() - DotIdx - 1);
	}
	else
	{
		Stem = FileName;
		Extension = TEXT("");
	}
	TArray<FString> Candidates;
	Candidates.Add(Extension.ToLower());
	Candidates.Add(TEXT("dds"));
	Candidates.Add(TEXT("tga"));
	Candidates.Add(TEXT("bmp"));
	TSet<FString> Seen;
	TArray<uint8> Bytes;
	FString FoundPath;
	for (const FString& Ext : Candidates)
	{
		if (Ext.IsEmpty())
		{
			continue;
		}
		if (Seen.Contains(Ext))
		{
			continue;
		}
		Seen.Add(Ext);
		FString CandidatePath;
		if (Folder.IsEmpty())
		{
			CandidatePath = Stem + TEXT(".") + Ext;
		}
		else
		{
			CandidatePath = Folder + TEXT("/") + Stem + TEXT(".") + Ext;
		}
		if (Files.Read(CandidatePath, Bytes))
		{
			FoundPath = CandidatePath;
			break;
		}
	}
	if (FoundPath.IsEmpty())
	{
		FString List;
		for (const FString& Ext : Candidates)
		{
			if (Ext.IsEmpty())
			{
				continue;
			}
			if (!List.IsEmpty())
			{
				List += TEXT(", ");
			}
			FString P;
			if (Folder.IsEmpty())
			{
				P = Stem + TEXT(".") + Ext;
			}
			else
			{
				P = Folder + TEXT("/") + Stem + TEXT(".") + Ext;
			}
			List += P;
		}
		Error = TEXT("not found in Data Files: ") + List;
		return false;
	}
	Out.Source = FoundPath;
	// Determine extension
	int32 DotPos = INDEX_NONE;
	FoundPath.FindLastChar(TEXT('.'), DotPos);
	FString ExtLower;
	if (DotPos != INDEX_NONE)
	{
		ExtLower = FoundPath.Right(FoundPath.Len() - DotPos - 1);
	}
	ExtLower = ExtLower.ToLower();
	if (ExtLower == TEXT("dds"))
	{
		FMwDds Dds;
		FString ParseErr;
		if (!MwParseDds(MakeArrayView(Bytes), Dds, ParseErr))
		{
			Error = ParseErr;
			return false;
		}
		// Compressed formats
		if (Dds.Format == EMwDdsFormat::BC1 || Dds.Format == EMwDdsFormat::BC2 || Dds.Format == EMwDdsFormat::BC3)
		{
			EPixelFormat PixelFmt = PF_Unknown;
			if (Dds.Format == EMwDdsFormat::BC1) PixelFmt = PF_DXT1;
			else if (Dds.Format == EMwDdsFormat::BC2) PixelFmt = PF_DXT3;
			else if (Dds.Format == EMwDdsFormat::BC3) PixelFmt = PF_DXT5;
			bool Complete = true;
			for (const FMwDdsMip& Mip : Dds.Mips)
			{
				int64 Expected = FMwTextureBuilder::CompressedMipSize(PixelFmt, Mip.Width, Mip.Height);
				if (Mip.Data.Num() != Expected)
				{
					Complete = false;
					break;
				}
			}
			// A chain that stops before 1x1 is used as it is (owner decision 2026-10-09: Morrowind's DDS mostly stop
			// early, as in the original and OpenMW); only a DDS without any smaller mip is unpacked and given mips.
			if (Complete && Dds.Mips.Num() < 2)
			{
				Complete = false;
			}
			if (Complete)
			{
				Out.Format = PixelFmt;
				Out.Blocks.Reset();
				for (const FMwDdsMip& Mip : Dds.Mips)
				{
					FMwCompressedMip Cmp;
					Cmp.Width = Mip.Width;
					Cmp.Height = Mip.Height;
					Cmp.Blocks = Mip.Data;
					Out.Blocks.Add(MoveTemp(Cmp));
				}
				Out.bUnpacked = false;
			}
			else
			{
				Out.Format = PF_Unknown;
				Out.bUnpacked = true;
				FMwImage Img;
				for (int32 I = 0; I < Dds.Mips.Num(); ++I)
				{
					TArray<uint8> Bgra;
					FString DecErr;
					if (!MwDecodeDdsMip(Dds, I, Bgra, DecErr))
					{
						Error = DecErr;
						return false;
					}
					FMwImageMip Mip;
					Mip.Width = Dds.Mips[I].Width;
					Mip.Height = Dds.Mips[I].Height;
					Mip.Bgra = MoveTemp(Bgra);
					Img.Mips.Add(MoveTemp(Mip));
				}
				MwBuildMips(Img);
				Out.Image = MoveTemp(Img);
			}
			// Info
			TArray<uint8> TopBgra;
			FString DecErr;
			if (MwDecodeDdsMip(Dds, 0, TopBgra, DecErr))
			{
				Out.Info = MwAlphaStatistics(TopBgra);
			}
			return true;
		}
		else
		{
			// Uncompressed DDS
			Out.Format = PF_Unknown;
			Out.bUnpacked = true;
			FMwImage Img;
			for (int32 I = 0; I < Dds.Mips.Num(); ++I)
			{
				TArray<uint8> Bgra;
				FString DecErr;
				if (!MwDecodeDdsMip(Dds, I, Bgra, DecErr))
				{
					Error = DecErr;
					return false;
				}
				FMwImageMip Mip;
				Mip.Width = Dds.Mips[I].Width;
				Mip.Height = Dds.Mips[I].Height;
				Mip.Bgra = MoveTemp(Bgra);
				Img.Mips.Add(MoveTemp(Mip));
			}
			MwBuildMips(Img);
			Out.Image = MoveTemp(Img);
			// Info from top mip
			if (Img.Mips.Num() > 0)
			{
				Out.Info = MwAlphaStatistics(Img.Mips[0].Bgra);
			}
			return true;
		}
	}
	else if (ExtLower == TEXT("tga") || ExtLower == TEXT("bmp"))
	{
		FMwImage Img;
		FString DecErr;
		bool Ok = false;
		if (ExtLower == TEXT("tga"))
		{
			Ok = MwDecodeTga(MakeArrayView(Bytes), Img, DecErr);
		}
		else
		{
			Ok = MwDecodeBmp(MakeArrayView(Bytes), Img, DecErr);
		}
		if (!Ok)
		{
			Error = DecErr;
			return false;
		}
		Out.Format = PF_Unknown;
		Out.bUnpacked = false;
		Out.Image = MoveTemp(Img);
		if (Out.Image.Mips.Num() > 0)
		{
			Out.Info = MwAlphaStatistics(Out.Image.Mips[0].Bgra);
		}
		return true;
	}
	else
	{
		Error = TEXT("Unsupported texture extension");
		return false;
	}
}
