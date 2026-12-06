#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateBrush.h"
#include "Widgets/SLeafWidget.h"
#include "Data/MwBitmapFont.h"

class UTexture2D;
class FSlateWindowElementList;

/* A string drawn with one of the bitmap fonts of Data Files/Fonts (spec 4 of runtime step 21).

   One quad per glyph, made with FSlateDrawElement::MakeBox over the .tex atlas of the font: the UVRegion of the
   brush is the texture rect of the slot, the colour of the text is the tint of the element (the atlas is white
   ink in its alpha channel), and the size of the quad is that rect times a whole-number scale, so the bitmap
   stays crisp. The layout - advance, kerning, line height, word wrap and alignment - is Data/MwBitmapFont.cpp,
   the same rules tools/tes3tool/fonts.py lays the fixture out with. */
class SMwText : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SMwText)
		: _Text(FText::GetEmpty())
		, _Color(FLinearColor::White)
		, _WrapWidth(0.0f)
		, _Scale(1)
		, _Alignment(EMwTextAlign::Left)
	{}
		// The text to draw.
		SLATE_ARGUMENT(FText, Text)
		// The colour of the ink (Morrowind's FontColor_color_* settings, not a pixel of the atlas).
		SLATE_ARGUMENT(FLinearColor, Color)
		// Break the lines to this width and align them in it; 0 asks for no wrap.
		SLATE_ARGUMENT(float, WrapWidth)
		// A whole-number zoom of the bitmap.
		SLATE_ARGUMENT(int32, Scale)
		SLATE_ARGUMENT(EMwTextAlign, Alignment)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	// The font and the texture built from its .tex (UMwUiAssets::LoadFont and FontAtlas).
	void SetFont(const TSharedPtr<const FMwBitmapFont>& InFont, UTexture2D* InAtlas);
	void SetText(const FText& InText);
	void SetColor(const FLinearColor& InColor);
	void SetWrapWidth(float InWrapWidth);
	void SetScale(int32 InScale);
	void SetAlignment(EMwTextAlign InAlignment);

	// The laid out box, for the log of a dev command.
	FVector2D GetTextDesiredSize() const;
	const FMwTextLayout& GetLayout() const;

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;

private:
	// Forgets the laid out box and lays the string out again: every setter of an input of the layout calls it.
	void DropLayout() const;
	void Relayout() const;
	TSharedPtr<const FMwBitmapFont> Font;
	TWeakObjectPtr<UTexture2D> Atlas;
	FString Text;
	FLinearColor Color = FLinearColor::White;
	float WrapWidth = 0.0f;
	int32 Scale = 1;
	EMwTextAlign Alignment = EMwTextAlign::Left;
	// Laid out on demand: the text, the font and the wrap width are the only inputs.
	mutable FMwTextLayout LayoutCache;
	mutable bool bLayoutValid = false;
};

/* Draws one laid out string at the origin of Geometry (SMwList paints its rows this way: the rows cannot be
   child widgets, because how many of them fit is only known once the list has a height, and a list built
   before its first paint would keep the one row it made then). Returns the layer after the glyphs. */
int32 MwDrawTextLayout(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& Geometry,
	const FMwTextLayout& Layout, UTexture2D* Atlas, const FLinearColor& Color);
