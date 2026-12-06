/* SMwText.cpp */
#include "UI/SMwText.h"
#include "Engine/Texture2D.h"
#include "Rendering/DrawElements.h"
#include "UI/MwUiAssets.h"
#include "UI/MwUiTheme.h"

void SMwText::Construct(const FArguments& InArgs)
{
	Text = InArgs._Text.ToString();
	Color = InArgs._Color;
	WrapWidth = InArgs._WrapWidth;
	Scale = FMath::Max(1, InArgs._Scale);
	Alignment = InArgs._Alignment;
}

void SMwText::SetFont(const TSharedPtr<const FMwBitmapFont>& InFont, UTexture2D* InAtlas)
{
	Font = InFont;
	Atlas = InAtlas;
	DropLayout();
}

void SMwText::SetText(const FText& InText)
{
	Text = InText.ToString();
	DropLayout();
	Invalidate(EInvalidateWidgetReason::Layout | EInvalidateWidgetReason::Paint);
}

void SMwText::SetColor(const FLinearColor& InColor)
{
	Color = InColor;
	Invalidate(EInvalidateWidgetReason::Paint);
}

void SMwText::SetWrapWidth(float InWrapWidth)
{
	WrapWidth = InWrapWidth;
	DropLayout();
	Invalidate(EInvalidateWidgetReason::Layout | EInvalidateWidgetReason::Paint);
}

void SMwText::SetScale(int32 InScale)
{
	Scale = FMath::Max(1, InScale);
	DropLayout();
	Invalidate(EInvalidateWidgetReason::Layout | EInvalidateWidgetReason::Paint);
}

void SMwText::SetAlignment(EMwTextAlign InAlignment)
{
	Alignment = InAlignment;
	DropLayout();
	Invalidate(EInvalidateWidgetReason::Layout | EInvalidateWidgetReason::Paint);
}

void SMwText::DropLayout() const
{
	// The cache belongs to the text, the face, the wrap width and the alignment it was made with: every setter of
	// one of those drops it, or a widget that is laid out before it is changed keeps the first layout for good.
	// The label under the crosshair is the case that showed it: FMwUiTheme::MakeText gives the widget its face,
	// which lays it out left aligned, and the HUD asks for the centring afterwards - the cache said it was done.
	bLayoutValid = false;
	Relayout();
}

void SMwText::Relayout() const
{
	if (bLayoutValid || !Font.IsValid())
	{
		return;
	}
	FMwTextLayoutOptions Options;
	Options.WrapWidth = WrapWidth;
	Options.Align = Alignment;
	Options.Scale = Scale;
	LayoutCache = MwLayoutText(*Font.Get(), Text, Options);
	bLayoutValid = true;
}

const FMwTextLayout& SMwText::GetLayout() const
{
	Relayout();
	return LayoutCache;
}

FVector2D SMwText::GetTextDesiredSize() const
{
	return FVector2D(GetLayout().Width, GetLayout().Height);
}

FVector2D SMwText::ComputeDesiredSize(float) const
{
	const FMwTextLayout& Laid = GetLayout();
	// An unwrapped text asks for its widest line; a wrapped one for the box it is wrapped to.
	return FVector2D(Laid.Width, Laid.Height);
}

int32 MwDrawTextLayout(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& AllottedGeometry,
	const FMwTextLayout& Laid, UTexture2D* Texture, const FLinearColor& Color)
{
	if (!Texture || Laid.Glyphs.IsEmpty())
	{
		return LayerId;
	}
	const float TextureWidth = static_cast<float>(Texture->GetSizeX());
	const float TextureHeight = static_cast<float>(Texture->GetSizeY());
	// One brush for the whole string: only its UVRegion moves, from the slot of one glyph to the next.
	FSlateBrush Brush = FMwUiBrush::MakeBrush(Texture);
	if (!FMwUiTheme::Drawable(&Brush))
	{
		// The atlas of the face has no render resource yet (the runtime loader made the texture this
		// frame): the text is skipped, it shows up a frame later.
		return LayerId;
	}
	for (const FMwTextGlyph& Glyph : Laid.Glyphs)
	{
		Brush.SetUVRegion(FBox2f(
			FVector2f(Glyph.Source.Min.X / TextureWidth, Glyph.Source.Min.Y / TextureHeight),
			FVector2f(Glyph.Source.Max.X / TextureWidth, Glyph.Source.Max.Y / TextureHeight)));
		FSlateDrawElement::MakeBox(OutDrawElements, LayerId,
			AllottedGeometry.ToPaintGeometry(FVector2f(Glyph.Width, Glyph.Height),
				FSlateLayoutTransform(FVector2f(Glyph.X, Glyph.Y))),
			&Brush, ESlateDrawEffect::None, Color);
	}
	return LayerId + 1;
}

int32 SMwText::OnPaint(const FPaintArgs&, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool) const
{
	UTexture2D* Texture = Atlas.Get();
	if (!Font.IsValid() || !Texture)
	{
		return LayerId;
	}
	return MwDrawTextLayout(OutDrawElements, LayerId, AllottedGeometry, GetLayout(), Texture,
		Color * InWidgetStyle.GetColorAndOpacityTint());
}
