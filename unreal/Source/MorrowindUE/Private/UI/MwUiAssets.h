#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Data/MwBitmapFont.h"
#include "MwUiAssets.generated.h"

class UTexture2D;
class FMwDataFiles;
struct FSlateBrush;

/* The interface resources of Data Files (spec 4 of runtime step 21): the textures the original UI is built
   from - frames, buttons, bars, cursors, splashes - and the bitmap fonts of Fonts/. They are read through
   FMwDataFiles (a BSA or a loose file), decoded by the same readers the game's textures use, and kept here for
   the life of the process: the object is rooted and the textures hang off its UPROPERTY map, so a map change
   does not drop them and a widget can hold a raw brush over one of them.

   Interface art is drawn as it is: point sampling, no mipmaps (the survey of tools/tes3tool/ui_assets.py finds
   no DDS of the interface with a mip level in the file), and no sRGB for the font atlas, whose ink is the alpha
   channel and whose RGB is plain white. */

UCLASS()
class UMwUiAssets : public UObject
{
	GENERATED_BODY()

public:
	// The one cache of the process, rooted so it outlives every map.
	static UMwUiAssets& Get();

	// A UI texture by its Data Files name: "menu_divider" or "textures/menu_divider.dds" or "Splash/Blue_Moon.tga".
	// Null with Error when the file is not there or cannot be decoded.
	UTexture2D* LoadTexture(const FMwDataFiles& Files, const FString& Name, FString& Error);

	// The .fnt of Data Files/Fonts with the .tex it names, cached by name. Null with Error when either is missing.
	TSharedPtr<const FMwBitmapFont> LoadFont(const FMwDataFiles& Files, const FString& Name, FString& Error);
	// The texture of a font's .tex: one mip, point sampled, not sRGB (the ink is its alpha).
	UTexture2D* FontAtlas(const FMwBitmapFont& Font, FString& Error);

	// What the cache holds, for the log of a dev command.
	int32 TextureCount() const { return Textures_.Num(); }
	int32 FontCount() const { return Fonts_.Num(); }

private:
	UPROPERTY(Transient)
	TMap<FString, TObjectPtr<UTexture2D>> Textures_;
	// The atlas of a font by the name of its .fnt.
	UPROPERTY(Transient)
	TMap<FString, TObjectPtr<UTexture2D>> Atlases_;
	TMap<FString, TSharedPtr<const FMwBitmapFont>> Fonts_;
};

// FSlateBrush over the textures of UMwUiAssets.
namespace FMwUiBrush
{
	// The whole image, drawn at its own size.
	FSlateBrush MakeBrush(const UTexture2D* Texture);
	// A nine-slice brush: the margins in texture pixels, the way the Box skin of OpenMW cuts a frame piece
	// (menu_thick_border_left and its corners) so only the corners keep their size and the edges stretch.
	FSlateBrush MakeBoxBrush(const UTexture2D* Texture, float Left, float Top, float Right, float Bottom);
}
