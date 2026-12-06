/* MwUiAssets.cpp */
#include "UI/MwUiAssets.h"
#include "Build/MwTextureBuilder.h"
#include "Data/MwDataFiles.h"
#include "Data/MwTextureSource.h"
#include "Engine/Texture2D.h"
#include "MwLog.h"
#include "Styling/SlateBrush.h"

UMwUiAssets& UMwUiAssets::Get()
{
	static TWeakObjectPtr<UMwUiAssets> Cache;
	UMwUiAssets* Self = Cache.Get();
	if (!Self)
	{
		Self = NewObject<UMwUiAssets>(GetTransientPackage(), TEXT("MwUiAssets"));
		// The cache lives across maps: the widgets of the interface hold brushes over its textures.
		Self->AddToRoot();
		Cache = Self;
	}
	return *Self;
}

UTexture2D* UMwUiAssets::LoadTexture(const FMwDataFiles& Files, const FString& Name, FString& Error)
{
	const FString Key = Name.ToLower();
	if (const TObjectPtr<UTexture2D>* Found = Textures_.Find(Key))
	{
		return Found->Get();
	}
	FMwLoadedTexture Loaded;
	if (!MwLoadTexture(Files, Name, Loaded, Error))
	{
		return nullptr;
	}
	// Interface art is drawn one texel for one pixel: the top mip only, whatever the loader made of the file.
	UTexture2D* Texture = nullptr;
	if (Loaded.Format != PF_Unknown && Loaded.Blocks.Num() > 0)
	{
		TArray<FMwCompressedMip> Top;
		Top.Add(Loaded.Blocks[0]);
		Texture = FMwTextureBuilder::BuildCompressed(Loaded.Format, Top, Key);
	}
	else if (Loaded.Image.Mips.Num() > 0)
	{
		FMwImage OneMip;
		OneMip.Mips.Add(Loaded.Image.Mips[0]);
		Texture = FMwTextureBuilder::Build(OneMip, Key);
	}
	if (!Texture)
	{
		Error = FString::Printf(TEXT("cannot build a texture from %s"), *Loaded.Source);
		return nullptr;
	}
	Texture->SRGB = true;
	Texture->Filter = TF_Nearest;
	Texture->NeverStream = true;
	Texture->UpdateResource();
	Textures_.Add(Key, Texture);
	UE_LOG(LogMw, Display, TEXT("ui texture %s from %s %dx%d"), *Name, *Loaded.Source,
		Texture->GetSizeX(), Texture->GetSizeY());
	return Texture;
}

TSharedPtr<const FMwBitmapFont> UMwUiAssets::LoadFont(const FMwDataFiles& Files, const FString& Name, FString& Error)
{
	const FString Key = Name.ToLower();
	if (const TSharedPtr<const FMwBitmapFont>* Found = Fonts_.Find(Key))
	{
		return *Found;
	}
	FMwBitmapFont Font;
	if (!MwLoadFont(Files, Name, Font, Error))
	{
		return nullptr;
	}
	const TSharedPtr<const FMwBitmapFont> Shared = MakeShared<FMwBitmapFont>(MoveTemp(Font));
	Fonts_.Add(Key, Shared);
	UE_LOG(LogMw, Display, TEXT("ui font %s size=%.0f bitmap=%dx%d"), *Shared->Name, Shared->Size,
		Shared->Texture.IsValid() ? Shared->Texture->Width : 0,
		Shared->Texture.IsValid() ? Shared->Texture->Height : 0);
	return Shared;
}

UTexture2D* UMwUiAssets::FontAtlas(const FMwBitmapFont& Font, FString& Error)
{
	const FString Key = Font.Name.ToLower();
	if (const TObjectPtr<UTexture2D>* Found = Atlases_.Find(Key))
	{
		return Found->Get();
	}
	if (!Font.Texture.IsValid() || Font.Texture->Rgba.Num() == 0)
	{
		Error = TEXT("the font has no bitmap");
		return nullptr;
	}
	// The .tex is RGBA with the ink in the alpha channel; the texture the widget draws with is BGRA.
	FMwImage Image;
	FMwImageMip Mip;
	Mip.Width = Font.Texture->Width;
	Mip.Height = Font.Texture->Height;
	Mip.Bgra.SetNumUninitialized(Font.Texture->Rgba.Num());
	for (int32 I = 0; I < Font.Texture->Rgba.Num(); I += 4)
	{
		Mip.Bgra[I + 0] = Font.Texture->Rgba[I + 2];
		Mip.Bgra[I + 1] = Font.Texture->Rgba[I + 1];
		Mip.Bgra[I + 2] = Font.Texture->Rgba[I + 0];
		Mip.Bgra[I + 3] = Font.Texture->Rgba[I + 3];
	}
	Image.Mips.Add(MoveTemp(Mip));
	UTexture2D* Texture = FMwTextureBuilder::Build(Image, TEXT("font_") + Key);
	if (!Texture)
	{
		Error = TEXT("cannot build a texture from the bitmap of the font");
		return nullptr;
	}
	// White ink in the alpha: no sRGB (it would not change white, but the alpha is the whole picture) and no
	// filtering, so a glyph stays the pixels the artist drew.
	Texture->SRGB = false;
	Texture->Filter = TF_Nearest;
	Texture->NeverStream = true;
	Texture->UpdateResource();
	Atlases_.Add(Key, Texture);
	return Texture;
}

FSlateBrush FMwUiBrush::MakeBrush(const UTexture2D* Texture)
{
	FSlateBrush Brush;
	Brush.DrawAs = ESlateBrushDrawType::Image;
	Brush.SetResourceObject(const_cast<UTexture2D*>(Texture));
	if (Texture)
	{
		Brush.SetImageSize(FVector2f(static_cast<float>(Texture->GetSizeX()), static_cast<float>(Texture->GetSizeY())));
	}
	return Brush;
}

FSlateBrush FMwUiBrush::MakeBoxBrush(const UTexture2D* Texture, float Left, float Top, float Right, float Bottom)
{
	FSlateBrush Brush = MakeBrush(Texture);
	if (!Texture)
	{
		return Brush;
	}
	// The margins of a nine-slice brush are fractions of the image, not pixels.
	const float Width = static_cast<float>(Texture->GetSizeX());
	const float Height = static_cast<float>(Texture->GetSizeY());
	Brush.Margin = FMargin(Left / Width, Top / Height, Right / Width, Bottom / Height);
	return Brush;
}
