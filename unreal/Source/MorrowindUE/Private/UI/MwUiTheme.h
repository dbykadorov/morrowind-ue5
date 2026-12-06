#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateTypes.h"
#include "Data/MwFallback.h"
#include "UObject/WeakObjectPtr.h"

class FMwDataFiles;
class UTexture2D;
struct FMwBitmapFont;

/* The brushes and the colours the interface elements are built from (spec 4 of runtime step 21).

   The textures are the ones the MyGUI skins of OpenMW name (vendor/OpenMW-src/mygui): the window frame is
   menu_thick_border_* with the head block pieces, the button is menu_button_frame_*, the box around a list or a
   tooltip is menu_thin_border_*, the scrollbar is menu_scroll_*, the bar is menu_bar_*, the pointer is tx_cursor.
   The colours are the FontColor_color_* settings of the game (config/fallback.cfg, the same file the environment is
   set up from), not colours of our own.

   The brushes are held here for the life of the theme; a widget keeps a pointer to one of them. The textures they
   point at belong to UMwUiAssets, which is rooted, so they outlive every map.

   A brush may only be drawn when the render thread has made the resource of the texture behind it: the runtime
   loader builds a UTexture2D on the game thread and its FTextureResource one tick later, and
   FSlateDrawElement::MakeBox dereferences that resource while painting (the crash of runtime/cache/reports/game:
   EXCEPTION_ACCESS_VIOLATION reading 0x24, a null UTextureResource plus the offset of its texture). Load() waits
   for the render thread before any brush exists, and Drawable() is the guard every element runs before MakeBox. */
class FMwUiTheme
{
public:
	// Loads the textures of the skins. False with Error when a whole family is missing.
	bool Load(const TSharedPtr<const class FMwDataFiles>& Files, const FMwFallback& Settings, FString& Error);
	bool IsLoaded() const { return bLoaded; }

	// The whole texture, drawn at its own size; null when the file is not in Data Files.
	const FSlateBrush* Image(const FString& Name) const;
	// A nine-slice of the texture, the margins in texture pixels (FMwUiBrush::MakeBoxBrush).
	const FSlateBrush* Box(const FString& Name, float Left, float Top, float Right, float Bottom) const;
	// A part of the texture, drawn at its own size: the 20x20 arrow that sits in the 32x32 of menu_scroll_up.
	const FSlateBrush* Crop(const FString& Name, float X, float Y, float Width, float Height) const;

	// Load every piece and the face now, waiting for the render thread to take the textures first
	// (FlushRenderingCommands), so every brush this theme hands out has a resource behind it.
	// Called at the end of Load(); a widget built later never sees a half-made brush.
	void Prewarm();

	// The guard before FSlateDrawElement::MakeBox: false when the brush is null, names no texture, or the
	// render thread has not made the resource of that texture yet. Logs once per texture and the piece is
	// skipped, so a texture that is not ready shows up a frame later instead of killing the paint.
	static bool Drawable(const FSlateBrush* Brush);

	// The font of the interface: century_gothic_font_regular, the face the game's skins use, and the texture of
	// its .tex. Null when Data Files has no fonts.
	const FMwBitmapFont* Face() const { return Font.Get(); }
	const TSharedPtr<const FMwBitmapFont>& FaceShared() const { return Font; }
	class UTexture2D* FaceAtlas() const { return Atlas.Get(); }
	// A SMwText set to that face.
	TSharedRef<class SMwText> MakeText(const FText& Text, FLinearColor Color, int32 Scale = 1) const;
	// The ink colours of the game's skins.
	FLinearColor Text() const { return Normal; }             // fontcolour=normal
	FLinearColor TextHover() const { return NormalOver; }    // fontcolour=normal_over
	FLinearColor TextPressed() const { return NormalPressed; }
	FLinearColor TextSelected() const { return Active; }     // fontcolour=active: the selected line of a list
	FLinearColor TextDisabled() const { return Disabled; }
	FLinearColor Header() const { return Headline; }         // fontcolour=header: the title of a window
	// The fill of a bar (openmw_hud_energybar.skin.xml colours menu_bar_gray with these).
	FLinearColor BarHealth() const { return Health; }
	FLinearColor BarMagic() const { return Magic; }
	FLinearColor BarFatigue() const { return Fatigue; }
	/* The dark ground under a window and a tooltip: the BlackBG child of MW_Window (openmw_windows.skin.xml),
	   the "transparent" texture tinted with fontcolour=background. Morrowind.bsa has no black or transparent
	   texture - OpenMW makes them - so this is a solid quad of that colour, and its alpha is the game's
	   `menu transparency` (vendor/OpenMW-src/settings-default.cfg: 0.84), not a number of our own. */
	FLinearColor Background() const { return FLinearColor(BackgroundRgb.R, BackgroundRgb.G, BackgroundRgb.B, BackgroundAlpha); }

private:
	// The names of the pieces the elements of spec 4 are built from.
	static const TArray<const TCHAR*>& TextureNames();
	// False while the render thread has not made the resource of the texture yet, or the texture is gone.
	static bool Ready(class UTexture2D* Texture);

	// Data Files of the running game, kept so a widget can ask for a brush by name at any time.
	TSharedPtr<const class FMwDataFiles> Files_;
	// Shared, not stored by value: a widget keeps the pointer a call returns, and a growing TMap moves
	// the values it holds.
	mutable TMap<FString, TSharedPtr<FSlateBrush>> Brushes_;
	TSharedPtr<const FMwBitmapFont> Font;
	TWeakObjectPtr<UTexture2D> Atlas;
	FLinearColor Normal = FLinearColor(202 / 255.f, 165 / 255.f, 96 / 255.f);
	FLinearColor NormalOver = FLinearColor(223 / 255.f, 201 / 255.f, 159 / 255.f);
	FLinearColor NormalPressed = FLinearColor(243 / 255.f, 237 / 255.f, 221 / 255.f);
	FLinearColor Active = FLinearColor(96 / 255.f, 112 / 255.f, 202 / 255.f);
	FLinearColor ActiveOver = FLinearColor(159 / 255.f, 169 / 255.f, 223 / 255.f);
	FLinearColor Disabled = FLinearColor(179 / 255.f, 168 / 255.f, 135 / 255.f);
	FLinearColor Headline = FLinearColor(223 / 255.f, 201 / 255.f, 159 / 255.f);
	FLinearColor Health = FLinearColor(200 / 255.f, 60 / 255.f, 30 / 255.f);
	FLinearColor Magic = FLinearColor(53 / 255.f, 69 / 255.f, 159 / 255.f);
	FLinearColor Fatigue = FLinearColor(0.f, 150 / 255.f, 60 / 255.f);
	FLinearColor BackgroundRgb = FLinearColor::Black;
	// GUI menu transparency of the settings (OpenMW's default 0.84).
	float BackgroundAlpha = 0.84f;
	bool bLoaded = false;
};
