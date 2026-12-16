/* MwDialogueWindow.cpp */
#include "UI/MwDialogueWindow.h"
#include "Data/MwContent.h"
#include "Engine/Texture2D.h"
#include "Game/MwGameInstance.h"
#include "Input/Events.h"
#include "MwLog.h"
#include "Rendering/DrawElements.h"
#include "UI/MwUiAssets.h"
#include "UI/MwUiSubsystem.h"
#include "UI/MwUiTheme.h"
#include "UI/MwUiWindow.h"
#include "UI/SMwText.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"

namespace
{
	/* openmw_dialogue_window.layout, in the client area of MW_Window (which UI/MwUiWindow.h puts 8 px inside the
	   frame and 28 px under the caption). The layout starts its children 8 px further in: the history box at
	   8,8 of the client area, the right column at x=398. */
	constexpr float ContentInset = 8.0f;
	constexpr float HistoryBoxW = 381.0f;
	constexpr float RightColumnW = 166.0f;
	// 389 -> 398 of the layout.
	constexpr float ColumnGap = 9.0f;
	// The history sits at 15,15 while the box starts at 8,8: the thin border and the air inside it.
	constexpr float HistoryInset = 7.0f;
	constexpr float DispositionH = 18.0f;
	constexpr float GoodbyeH = 23.0f;
	// The gaps of the layout: the bar ends at 26 and the list starts at 31; the list ends at 359 and the
	// button at 366.
	constexpr float BarToListGap = 5.0f;
	constexpr float ListToButtonGap = 7.0f;
	// BookTypesetter sectionBreak(9): the air OpenMW leaves above a response.
	constexpr float SectionGap = 9.0f;

	/* The buttons of a Choice: MW_Button is its caption plus the frame (SMwButton::ComputeDesiredSize adds 8 px
	   to the text), and the row of them is as wide as the history box - the panel OpenMW wraps its buttons in. */
	constexpr float ChoiceButtonMinW = 96.0f;
	constexpr float ChoiceButtonFrame = 8.0f;
	constexpr float ChoiceButtonGap = 6.0f;
	constexpr float ChoiceRowGap = 4.0f;

	/* The generic bribe: three buttons (10, 100, 1000) in the right column between the disposition bar and the
	   topic list, shown only while the view offers a bribe. Three of them fit the 166 px column with a small gap. */
	constexpr float BribeButtonGap = 4.0f;
	constexpr float BribeButtonMinW = 50.0f;
	constexpr int32 BribeAmounts[] = { 10, 100, 1000 };

	// The inset and the scrollbar column of SMwList (the file-local constants of UI/MwUiWidgets.cpp).
	constexpr float ListInset = 3.0f;
	constexpr float ListScrollArrow = 20.0f;

	// The width of a caption in the game's face: what SMwButton makes of it, measured before the widget tree is
	// built, so the rows of a Choice can be packed the way OpenMW packs its buttons.
	float MwCaptionWidth(const FMwUiTheme& Theme, const FString& Caption)
	{
		const FMwBitmapFont* Face = Theme.Face();
		if (Face == nullptr)
		{
			return 0.0f;
		}
		float Pen = 0.0f;
		for (const TCHAR Ch : Caption)
		{
			const FMwFontGlyph* Glyph = MwGlyphForCode(*Face, static_cast<uint32>(Ch));
			Pen += Glyph != nullptr ? MwPenAdvance(*Glyph) : 0.0f;
		}
		return Pen;
	}

	FLinearColor InkColor(const FMwFallback* Settings, const TCHAR* Key, const FIntVector& Default)
	{
		const FIntVector C = Settings != nullptr
			? MwFallback::GetColor(*Settings, Key, Default) : Default;
		return FLinearColor(static_cast<float>(C.X) / 255.0f, static_cast<float>(C.Y) / 255.0f,
			static_cast<float>(C.Z) / 255.0f);
	}
}

FMwDialogueColours MwDialogueColours(const FMwUiTheme& Theme, const FMwFallback* Settings)
{
	FMwDialogueColours Out;
	Out.Normal = Theme.Text();
	Out.Header = Theme.Header();
	// The three colours the skins name but FMwUiTheme does not carry, from the same settings the skins read
	// (config/fallback.cfg, the FontColor_color_* of Morrowind).
	Out.Notice = InkColor(Settings, TEXT("fontcolor_color_notify"), FIntVector(223, 201, 159));
	Out.Link = InkColor(Settings, TEXT("fontcolor_color_link"), FIntVector(112, 126, 207));
	Out.LinkHover = InkColor(Settings, TEXT("fontcolor_color_link_over"), FIntVector(143, 155, 218));
	return Out;
}

// ------------------------------------------------------------------ the layout of several colours

FMwStyledParagraph MwLayoutStyledSpans(const FMwBitmapFont& Font, TConstArrayView<FMwDialogueSpan> Spans,
	float WrapWidth, int32 Scale)
{
	FMwStyledParagraph Out;
	const int32 S = FMath::Max(1, Scale);
	const int32 TextureWidth = Font.Texture.IsValid() ? Font.Texture->Width : 0;
	const int32 TextureHeight = Font.Texture.IsValid() ? Font.Texture->Height : 0;

	auto Measure = [&Font](const FString& Word)
	{
		float Pen = 0.0f;
		for (const TCHAR Ch : Word)
		{
			const FMwFontGlyph* Glyph = MwGlyphForCode(Font, static_cast<uint32>(Ch));
			Pen += Glyph ? MwPenAdvance(*Glyph) : 0.0f;
		}
		return Pen;
	};
	const FMwFontGlyph* Space = MwGlyphForCode(Font, 32u);
	const float SpaceWidth = Space != nullptr ? MwPenAdvance(*Space) : 0.0f;

	// The words of every span, in the order of the text. Empty words are dropped, so a span that ends with a
	// space and the one after it do not make two spaces of it. A word remembers whether the text itself had
	// white space in front of it: the runs of an entry are cut at a link, so "my " + "ring" + "." are three
	// runs of one sentence, and the full stop after a link must not gain a space of its own.
	struct FWord
	{
		FString Text;
		int32 Span = 0;
		bool bSpaceBefore = false;
	};
	TArray<FWord> Words;
	bool bPrevIsSpace = false;
	bool bAnyWord = false;
	for (int32 I = 0; I < Spans.Num(); ++I)
	{
		const FString& Text = Spans[I].Text;
		int32 Position = 0;
		while (Position < Text.Len())
		{
			if (FChar::IsWhitespace(Text[Position]))
			{
				bPrevIsSpace = true;
				++Position;
				continue;
			}
			int32 End = Position;
			while (End < Text.Len() && !FChar::IsWhitespace(Text[End]))
			{
				++End;
			}
			FWord Word;
			Word.Text = Text.Mid(Position, End - Position);
			Word.Span = I;
			Word.bSpaceBefore = bAnyWord && bPrevIsSpace;
			Words.Add(MoveTemp(Word));
			bAnyWord = true;
			bPrevIsSpace = false;
			Position = End;
		}
		// A span that ends with white space leaves the next span with a space in front of its first word.
		Out.SpanColors.Add(Spans[I].Color);
		Out.SpanTopics.Add(Spans[I].Topic);
	}

	// The greedy word break of MwLayoutText: a word that does not fit starts a line of its own and overflows.
	TArray<TArray<FWord>> Lines;
	{
		TArray<FWord> Line;
		float Pen = 0.0f;
		for (const FWord& Word : Words)
		{
			const float Width = Measure(Word.Text);
			// A word the text glued to the one before it - the "." that follows a link - never starts a line.
			if (!Line.IsEmpty() && Word.bSpaceBefore && WrapWidth > 0.0f
				&& Pen + SpaceWidth + Width > WrapWidth)
			{
				Lines.Add(MoveTemp(Line));
				Line.Reset();
				Pen = 0.0f;
			}
			if (!Line.IsEmpty() && Word.bSpaceBefore)
			{
				Pen += SpaceWidth;
			}
			Line.Add(Word);
			Pen += Width;
		}
		// An empty paragraph is still one empty line box, as SMwText makes of an empty string.
		Lines.Add(MoveTemp(Line));
	}

	Out.Lines = Lines.Num();
	Out.Height = static_cast<float>(Lines.Num()) * Font.Size * static_cast<float>(S);
	float Widest = 0.0f;
	for (const TArray<FWord>& Line : Lines)
	{
		float Pen = 0.0f;
		for (int32 I = 0; I < Line.Num(); ++I)
		{
			if (I > 0 && Line[I].bSpaceBefore)
			{
				Pen += SpaceWidth;
			}
			Pen += Measure(Line[I].Text);
		}
		Widest = FMath::Max(Widest, Pen);
	}
	Out.Width = (WrapWidth > 0.0f ? WrapWidth : Widest) * static_cast<float>(S);

	for (int32 Row = 0; Row < Lines.Num(); ++Row)
	{
		float Pen = 0.0f;
		for (int32 I = 0; I < Lines[Row].Num(); ++I)
		{
			if (I > 0 && Space != nullptr && Lines[Row][I].bSpaceBefore)
			{
				// The space between two words moves the pen and draws nothing.
				Pen += MwPenAdvance(*Space);
			}
			for (const TCHAR Ch : Lines[Row][I].Text)
			{
				const FMwFontGlyph* Glyph = MwGlyphForCode(Font, static_cast<uint32>(Ch));
				if (Glyph == nullptr)
				{
					continue;
				}
				const FIntRect Rect = MwGlyphRect(*Glyph, TextureWidth, TextureHeight);
				if (Rect.Width() > 0 && Rect.Height() > 0)
				{
					FMwStyledGlyph Styled;
					Styled.Source = Rect;
					Styled.X = (Pen + Glyph->Kerning) * static_cast<float>(S);
					// The baseline is the bottom of the line box (fonts.py render_line).
					Styled.Y = (Row * Font.Size + (Font.Size - Glyph->Ascent)) * static_cast<float>(S);
					Styled.Width = static_cast<float>(Rect.Width()) * static_cast<float>(S);
					Styled.Height = static_cast<float>(Rect.Height()) * static_cast<float>(S);
					Styled.Line = Row;
					Styled.Span = Lines[Row][I].Span;
					Out.Glyphs.Add(Styled);
				}
				Pen += MwPenAdvance(*Glyph);
			}
		}
	}
	return Out;
}

// ------------------------------------------------------------------ the history pane

void SMwDialogueHistory::Construct(const FArguments& InArgs)
{
	Theme = InArgs._Theme;
	Colours = InArgs._Colours;
	WrapWidth = InArgs._WrapWidth;
	Scale = FMath::Max(1, InArgs._Scale);
	ViewHeightPx = InArgs._ViewHeight;
	OnLinkClicked = InArgs._OnLinkClicked;
	// A long conversation is taller than the pane: its glyphs must not run over the frame of the window.
	SetClipping(EWidgetClipping::ClipToBounds);
}

void SMwDialogueHistory::SetColours(const FMwDialogueColours& InColours)
{
	Colours = InColours;
	Invalidate(EInvalidateWidgetReason::Paint);
}

void SMwDialogueHistory::SetEntries(const TArray<FMwDialogueEntry>& Entries)
{
	const FMwBitmapFont* Face = Theme.IsValid() ? Theme->Face() : nullptr;
	Paragraphs.Reset();
	if (Face != nullptr)
	{
		for (const FMwDialogueEntry& Entry : Entries)
		{
			TArray<FMwDialogueSpan> Spans;
			for (const FMwDialogueRun& Run : Entry.Runs)
			{
				FMwDialogueSpan Span;
				Span.Text = Run.Text;
				if (Run.Topic.IsEmpty())
				{
					// The title of a topic in the ink of fontcolour=header, a line of the game in notify, the
					// rest as the NPC said it.
					Span.Color = Entry.Kind == FMwDialogueEntry::EKind::Topic ? Colours.Header
						: Entry.Kind == FMwDialogueEntry::EKind::Notice ? Colours.Notice : Colours.Normal;
				}
				else
				{
					Span.Color = Colours.Link;
					Span.Topic = Run.Topic;
				}
				Spans.Add(MoveTemp(Span));
			}
			FMwStyledParagraph Paragraph = MwLayoutStyledSpans(*Face, Spans, WrapWidth, Scale);
			Paragraph.GapBefore = Paragraphs.IsEmpty() ? 0.0f : SectionGap;
			Paragraphs.Add(MoveTemp(Paragraph));
		}
	}
	LineHeightPx = Face != nullptr ? Face->Size * static_cast<float>(Scale) : LineHeightPx;
	RebuildOffsets();
	RebuildLinks();
	ScrollToEnd();
	Invalidate(EInvalidateWidgetReason::Layout | EInvalidateWidgetReason::Paint);
}

void SMwDialogueHistory::RebuildOffsets()
{
	ParagraphTops.Reset(Paragraphs.Num());
	float Top = 0.0f;
	for (const FMwStyledParagraph& Paragraph : Paragraphs)
	{
		Top += Paragraph.GapBefore;
		ParagraphTops.Add(Top);
		Top += Paragraph.Height;
	}
	ContentHeightPx = Top;
}

void SMwDialogueHistory::RebuildLinks()
{
	Links.Reset();
	for (int32 P = 0; P < Paragraphs.Num(); ++P)
	{
		const FMwStyledParagraph& Paragraph = Paragraphs[P];
		const float Top = ParagraphTops.IsValidIndex(P) ? ParagraphTops[P] : 0.0f;
		// One box per span and line: a link broken over two lines gives two boxes, so the air of the next
		// line under it is not clickable.
		TArray<int32> Keys;
		TArray<FVector4> Boxes;
		for (const FMwStyledGlyph& Glyph : Paragraph.Glyphs)
		{
			if (!Paragraph.SpanTopics.IsValidIndex(Glyph.Span) || Paragraph.SpanTopics[Glyph.Span].IsEmpty())
			{
				continue;
			}
			const int32 Key = Glyph.Span * 4096 + Glyph.Line;
			const float X0 = Glyph.X;
			const float X1 = Glyph.X + Glyph.Width;
			const float Y0 = Top + Glyph.Y;
			const float Y1 = Y0 + Glyph.Height;
			int32 At = Keys.IndexOfByPredicate([Key](int32 V) { return V == Key; });
			if (At == INDEX_NONE)
			{
				Keys.Add(Key);
				Boxes.Add(FVector4(X0, Y0, X1, Y1));
				continue;
			}
			FVector4& Box = Boxes[At];
			Box.X = FMath::Min(Box.X, X0);
			Box.Y = FMath::Min(Box.Y, Y0);
			Box.Z = FMath::Max(Box.Z, X1);
			Box.W = FMath::Max(Box.W, Y1);
		}
		for (int32 I = 0; I < Keys.Num(); ++I)
		{
			const int32 Span = Keys[I] / 4096;
			FMwDialogueLink Link;
			Link.Rect = FVector4(Boxes[I].X, Boxes[I].Y, Boxes[I].Z - Boxes[I].X, Boxes[I].W - Boxes[I].Y);
			Link.Topic = Paragraph.SpanTopics[Span];
			Link.Span = Span;
			Links.Add(MoveTemp(Link));
		}
	}
}

void SMwDialogueHistory::ScrollToEnd()
{
	ScrollOffsetPx = ClampScroll(ContentHeightPx - ViewHeightPx);
}

void SMwDialogueHistory::SetScrollOffset(float InOffset)
{
	ScrollOffsetPx = ClampScroll(InOffset);
	Invalidate(EInvalidateWidgetReason::Paint);
}

float SMwDialogueHistory::ClampScroll(float InOffset) const
{
	return FMath::Clamp(InOffset, 0.0f, FMath::Max(0.0f, ContentHeightPx - ViewHeightPx));
}

FVector4 SMwDialogueHistory::LinkRect(int32 Index) const
{
	return Links.IsValidIndex(Index) ? Links[Index].Rect : FVector4(0.0, 0.0, 0.0, 0.0);
}

FString SMwDialogueHistory::LinkTopic(int32 Index) const
{
	return Links.IsValidIndex(Index) ? Links[Index].Topic : FString();
}

int32 SMwDialogueHistory::HitLink(const FVector2D& Local) const
{
	if (!bLinksActive)
	{
		return INDEX_NONE;
	}
	// The boxes live in the coordinates of the whole text, the point in the pane.
	const float Y = static_cast<float>(Local.Y) + ScrollOffsetPx;
	for (int32 I = 0; I < Links.Num(); ++I)
	{
		const FVector4& Box = Links[I].Rect;
		if (Local.X >= Box.X && Local.X <= Box.X + Box.Z && Y >= Box.Y && Y <= Box.Y + Box.W)
		{
			return I;
		}
	}
	return INDEX_NONE;
}

FVector2D SMwDialogueHistory::ComputeDesiredSize(float) const
{
	// The pane asks for the box it breaks to; the height says how much of the text there is, the slot of the
	// window gives the pane what is left of it.
	return FVector2D(WrapWidth, FMath::Max(LineHeightPx, FMath::Min(ContentHeightPx, ViewHeightPx)));
}

int32 SMwDialogueHistory::OnPaint(const FPaintArgs&, const FGeometry& AllottedGeometry, const FSlateRect&,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool) const
{
	const FMwBitmapFont* Face = Theme.IsValid() ? Theme->Face() : nullptr;
	UTexture2D* Atlas = Theme.IsValid() ? Theme->FaceAtlas() : nullptr;
	if (Face == nullptr || Atlas == nullptr)
	{
		return LayerId;
	}
	LineHeightPx = Face->Size * static_cast<float>(Scale);
	ViewHeightPx = static_cast<float>(AllottedGeometry.Size.Y);
	ScrollOffsetPx = ClampScroll(ScrollOffsetPx);

	FSlateBrush Brush = FMwUiBrush::MakeBrush(Atlas);
	if (!FMwUiTheme::Drawable(&Brush))
	{
		// The atlas has no render resource this frame yet (the guard of the theme): the text shows a frame later.
		return LayerId;
	}
	const float TextureWidth = static_cast<float>(Atlas->GetSizeX());
	const float TextureHeight = static_cast<float>(Atlas->GetSizeY());
	const FLinearColor Tint = InWidgetStyle.GetColorAndOpacityTint();
	const float PaneHeight = static_cast<float>(AllottedGeometry.Size.Y);

	for (int32 P = 0; P < Paragraphs.Num(); ++P)
	{
		const FMwStyledParagraph& Paragraph = Paragraphs[P];
		const float Top = (ParagraphTops.IsValidIndex(P) ? ParagraphTops[P] : 0.0f) - ScrollOffsetPx;
		for (const FMwStyledGlyph& Glyph : Paragraph.Glyphs)
		{
			const float Y = Top + Glyph.Y;
			if (Y + Glyph.Height < 0.0f || Y > PaneHeight)
			{
				continue;
			}
			const bool bLink = Paragraph.SpanTopics.IsValidIndex(Glyph.Span)
				&& !Paragraph.SpanTopics[Glyph.Span].IsEmpty();
			FLinearColor Color = Paragraph.SpanColors.IsValidIndex(Glyph.Span)
				? Paragraph.SpanColors[Glyph.Span] : Colours.Normal;
			if (bLink && HoveredSpan == Glyph.Span)
			{
				Color = Colours.LinkHover;
			}
			Brush.SetUVRegion(FBox2f(
				FVector2f(Glyph.Source.Min.X / TextureWidth, Glyph.Source.Min.Y / TextureHeight),
				FVector2f(Glyph.Source.Max.X / TextureWidth, Glyph.Source.Max.Y / TextureHeight)));
			FSlateDrawElement::MakeBox(OutDrawElements, LayerId,
				AllottedGeometry.ToPaintGeometry(FVector2f(Glyph.Width, Glyph.Height),
					FSlateLayoutTransform(FVector2f(Glyph.X, Y))),
				&Brush, ESlateDrawEffect::None, Color * Tint);
		}
	}
	return LayerId + 1;
}

FReply SMwDialogueHistory::OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (Event.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}
	const FVector2D Local = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
	const int32 Hit = HitLink(Local);
	if (Hit == INDEX_NONE)
	{
		return FReply::Unhandled();
	}
	const FString Topic = Links[Hit].Topic;
	UE_LOG(LogMw, Display, TEXT("mw dialogue: the link '%s' was clicked"), *Topic);
	OnLinkClicked.ExecuteIfBound(Topic);
	return FReply::Handled();
}

FReply SMwDialogueHistory::OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event)
{
	const FVector2D Local = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
	const int32 Hit = HitLink(Local);
	const int32 Span = Hit == INDEX_NONE ? INDEX_NONE : Links[Hit].Span;
	if (Span != HoveredSpan)
	{
		HoveredSpan = Span;
		Invalidate(EInvalidateWidgetReason::Paint);
	}
	return Hit == INDEX_NONE ? FReply::Unhandled() : FReply::Handled();
}

void SMwDialogueHistory::OnMouseLeave(const FPointerEvent&)
{
	if (HoveredSpan != INDEX_NONE)
	{
		HoveredSpan = INDEX_NONE;
		Invalidate(EInvalidateWidgetReason::Paint);
	}
}

FReply SMwDialogueHistory::OnMouseWheel(const FGeometry&, const FPointerEvent& Event)
{
	if (ContentHeightPx <= ViewHeightPx)
	{
		return FReply::Unhandled();
	}
	// Three lines of the face per notch, the step MyGUI's book page moves by.
	SetScrollOffset(ScrollOffsetPx - static_cast<float>(Event.GetWheelDelta()) * 3.0f * LineHeightPx);
	return FReply::Handled();
}

// ------------------------------------------------------------------ the list of topics

void SMwTopicList::Construct(const FArguments& InArgs)
{
	SMwList::FArguments Base;
	Base._Theme = InArgs._Theme;
	Base._TextScale = InArgs._TextScale;
	Base._OnActivate = InArgs._OnActivate;
	SMwList::Construct(Base);
}

FReply SMwTopicList::OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	const FReply Reply = SMwList::OnMouseButtonDown(Geometry, Event);
	if (!Reply.IsEventHandled() || !OnRowClicked)
	{
		return Reply;
	}
	const FVector2D Local = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
	const FVector2D Size = Geometry.Size;
	// A press on a row, not on the scrollbar column and not on the frame of the box.
	if (Local.X < ListInset || Local.X > Size.X - ListInset
		|| Local.Y < ListInset || Local.Y > Size.Y - ListInset
		|| Local.X >= Size.X - ListInset - ListScrollArrow)
	{
		return Reply;
	}
	const int32 Row = GetSelection();
	if (Row >= 0 && Row < NumItems())
	{
		OnRowClicked(Row);
	}
	return Reply;
}

// ------------------------------------------------------------------ the window

FMwUiDialogueWindow::FMwUiDialogueWindow(UMwUiSubsystem* InOwner, TSharedRef<IMwDialogueController> InController)
	: Owner(InOwner)
	, Controller(InController)
{
}

FMwUiDialogueWindow::~FMwUiDialogueWindow()
{
	if (TickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
		TickerHandle.Reset();
	}
}

FString FMwUiDialogueWindow::Title() const
{
	return Controller.IsValid() ? Controller->View().NpcName : FString();
}

void FMwUiDialogueWindow::Build()
{
	UMwUiSubsystem* Ui = Owner.Get();
	if (Ui == nullptr)
	{
		return;
	}
	Theme = Ui->ThemeShared();
	if (!Theme.IsValid())
	{
		UE_LOG(LogMw, Warning, TEXT("mw dialogue: no theme, the window cannot be built"));
		return;
	}
	const UMwGameInstance* Game = Ui->GetGameInstance() ? Cast<UMwGameInstance>(Ui->GetGameInstance()) : nullptr;
	const FMwContent* Content = Game ? Game->Content.Get() : nullptr;
	// The caption of ByeButton and of the goodbye link: the string of the GMST record sGoodbye.
	GoodbyeCaption = Content ? Content->GmstText(TEXT("sGoodbye"), TEXT("Goodbye")) : FString(TEXT("Goodbye"));
	// The heading over the bribe buttons: the string of the GMST record sBribe, English "Bribe" as the fallback.
	BribeCaption = Content ? Content->GmstText(TEXT("sBribe"), TEXT("Bribe")) : FString(TEXT("Bribe"));
	const FMwFallback* Settings = Game ? &Game->EnvironmentSettings : nullptr;
	Colours = MwDialogueColours(*Theme, Settings);

	// The history: the box of the layout, the text 7 px inside it.
	const float HistoryWrap = HistoryBoxW - 2.0f * HistoryInset;
	const float PaneHeight = WindowHeight - SMwWindow::ClientTop - SMwWindow::ClientLeft - 2.0f * ContentInset;
	TSharedPtr<SMwDialogueHistory> HistoryWidget;
	const TSharedRef<SBox> HistoryBox = SNew(SBox).WidthOverride(HistoryBoxW)
		[
			SNew(SOverlay)
			+ SOverlay::Slot()
			[
				SNew(SMwPieceFrame)
				.Theme(Theme)
				.TopLeft(TEXT("menu_thin_border_top_left_corner"))
				.TopRight(TEXT("menu_thin_border_top_right_corner"))
				.BottomLeft(TEXT("menu_thin_border_bottom_left_corner"))
				.BottomRight(TEXT("menu_thin_border_bottom_right_corner"))
				.Left(TEXT("menu_thin_border_left"))
				.Top(TEXT("menu_thin_border_top"))
				.Right(TEXT("menu_thin_border_right"))
				.Bottom(TEXT("menu_thin_border_bottom"))
			]
			+ SOverlay::Slot().Padding(FMargin(HistoryInset))
			[
				SAssignNew(HistoryWidget, SMwDialogueHistory)
				.Theme(Theme)
				.Colours(Colours)
				.WrapWidth(HistoryWrap)
				.ViewHeight(PaneHeight)
				.OnLinkClicked(FOnMwDialogueLink::CreateLambda([this](const FString& Topic) { AskTopic(Topic); }))
			]
		];
	History = HistoryWidget;

	/* The buttons of a Choice, under the history while one waits. OpenMW writes the questions into the text of
	   the page as links of the answer colour; buttons of the skins say the same thing and are plainly
	   clickable, which is what the acceptance of the step asks for. The column of rows is filled in Refresh:
	   a row is as wide as the history box and a button that does not fit starts the next one. */
	const TSharedRef<SVerticalBox> Choices = SNew(SVerticalBox);
	ChoiceRows = Choices;
	Choices->SetVisibility(EVisibility::Collapsed);

	const TSharedRef<SVerticalBox> Left = SNew(SVerticalBox)
		+ SVerticalBox::Slot().FillHeight(1.0f)[ HistoryBox ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, ListToButtonGap, 0.0f, 0.0f)[ Choices ];

	// The right column: the disposition bar with its number, the topics, "Goodbye".
	TSharedPtr<SMwBar> Bar;
	const TSharedRef<SMwText> BarText = Theme->MakeText(FText::GetEmpty(), Colours.Normal);
	const TSharedRef<SBox> BarBox = SNew(SBox).HeightOverride(DispositionH)
		[
			SNew(SOverlay)
			+ SOverlay::Slot()
			[
				SAssignNew(Bar, SMwBar)
				.Theme(Theme)
				// MW_Progress_Blue of the layout: the track of menu_bar_gray, the fill of magic.
				.FillColor(Theme->BarMagic())
				.Fraction(0.0f)
				.TrackHeight(DispositionH - 4.0f)
			]
			// The ProgressText child of the skin: the number at the right edge of the bar.
			+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
			[
				BarText
			]
		];
	DispositionBar = Bar;
	DispositionText = BarText;

	TSharedPtr<SMwTopicList> TopicList;
	TSharedPtr<SMwButton> Bye;
	/* The bribe row sits between the bar and the list and is collapsed until the view offers a bribe; Refresh
	   fills it with the three buttons. The gap under the row lives inside it, so a collapsed row leaves the
	   layout as it was. */
	TSharedPtr<SVerticalBox> BribeRowWidget;
	const TSharedRef<SVerticalBox> Right = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[ BarBox ]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SAssignNew(BribeRowWidget, SVerticalBox)
		]
		+ SVerticalBox::Slot().FillHeight(1.0f).Padding(0.0f, BarToListGap, 0.0f, 0.0f)
		[
			SAssignNew(TopicList, SMwTopicList)
			.Theme(Theme)
			.OnActivate(FSimpleDelegate::CreateLambda([this]() { AskSelectedTopic(); }))
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, ListToButtonGap, 0.0f, 0.0f)
		[
			SNew(SBox).HeightOverride(GoodbyeH)
			[
				SAssignNew(Bye, SMwButton)
				.Theme(Theme)
				.Height(GoodbyeH)
				.MinWidth(RightColumnW)
				// The caption of ByeButton in the layout: the string of the GMST record sGoodbye.
				.Text(FText::FromString(GoodbyeCaption))
				.OnClicked(FSimpleDelegate::CreateLambda([this]() { OnGoodbye(); }))
			]
		];
	Topics = TopicList;
	GoodbyeButton = Bye;
	BribeRow = BribeRowWidget;
	if (BribeRow.IsValid())
	{
		BribeRow->SetVisibility(EVisibility::Collapsed);
	}
	if (TopicList.IsValid())
	{
		TopicList->SetOnRowClicked([this](int32 Row) { AskTopicRow(Row); });
	}

	const TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1.0f)[ Left ]
		+ SHorizontalBox::Slot().AutoWidth().Padding(ColumnGap, 0.0f, 0.0f, 0.0f)
		[
			SNew(SBox).WidthOverride(RightColumnW)[ Right ]
		];

	FMwUiWindowDesc Desc;
	// The title of the window is the name of the NPC (DialogueWindow::setPtr calls setTitle in OpenMW).
	Desc.Title = FText::FromString(Title());
	Desc.Content = SNew(SBox).Padding(FMargin(ContentInset))[ Row ];
	Desc.Size = FVector2D(WindowWidth, WindowHeight);
	Desc.bModal = true;
	Window = Ui->OpenWindow(Desc);
}

bool FMwUiDialogueWindow::Open()
{
	UMwUiSubsystem* Ui = Owner.Get();
	if (Ui == nullptr || Controller == nullptr)
	{
		UE_LOG(LogMw, Warning, TEXT("mw dialogue: no ui subsystem or no controller to open the window on"));
		return false;
	}
	if (IsOpen())
	{
		return true;
	}
	if (!Ui->EnsureRoot())
	{
		UE_LOG(LogMw, Warning, TEXT("mw dialogue: no viewport to open the window on"));
		return false;
	}
	Build();
	if (!Window.IsValid())
	{
		return false;
	}
	bOpened = true;
	bGoodbyeSent = false;
	Refresh();
	// The watch of OpenMW's DialogueWindow::onFrame: the view is read again every frame, and the window goes
	// when the talk ends - by Goodbye, by the controller, or by Esc taking the window out of the stack.
	TickerHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateLambda([this](float Delta) -> bool { return Tick(Delta); }), 0.0f);
	const FMwDialogueView& V = Controller->View();
	UE_LOG(LogMw, Display, TEXT("mw dialogue: '%s' open, %d entries, %d topics, disposition %d, %d windows in the stack"),
		*Title(), V.History.Num(), V.Topics.Num(), V.Disposition, Ui->WindowCount());
	return true;
}

void FMwUiDialogueWindow::Close()
{
	if (TickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
		TickerHandle.Reset();
	}
	UMwUiSubsystem* Ui = Owner.Get();
	if (Ui != nullptr && Window.IsValid())
	{
		Ui->CloseWindow(Window);
	}
	Window.Reset();
	History.Reset();
	Topics.Reset();
	DispositionBar.Reset();
	DispositionText.Reset();
	GoodbyeButton.Reset();
	ChoiceRows.Reset();
	ChoiceButtons.Reset();
	BribeRow.Reset();
	bOpened = false;
}

bool FMwUiDialogueWindow::IsOpen() const
{
	const UMwUiSubsystem* Ui = Owner.Get();
	return bOpened && Ui != nullptr && Ui->IsWindowOpen(Window);
}

bool FMwUiDialogueWindow::bInChoice() const
{
	return Controller.IsValid() && !Controller->View().Choices.IsEmpty();
}

bool FMwUiDialogueWindow::bGoodbyeEnabled() const
{
	return GoodbyeButton.IsValid() && GoodbyeButton->IsEnabled();
}

bool FMwUiDialogueWindow::GoodbyeButtonCenter(FVector2D& OutCenter) const
{
	if (!GoodbyeButton.IsValid())
	{
		return false;
	}
	const FGeometry Geometry = GoodbyeButton->GetTickSpaceGeometry();
	OutCenter = Geometry.GetAbsolutePosition() + Geometry.Size * 0.5f;
	return true;
}

bool FMwUiDialogueWindow::ChoiceButtonCenter(int32 Index, FVector2D& OutCenter) const
{
	if (!ChoiceButtons.IsValidIndex(Index))
	{
		return false;
	}
	const FGeometry Geometry = ChoiceButtons[Index]->GetTickSpaceGeometry();
	OutCenter = Geometry.GetAbsolutePosition() + Geometry.Size * 0.5f;
	return true;
}

int32 FMwUiDialogueWindow::TopicCount() const
{
	return Topics.IsValid() ? Topics->NumItems() : 0;
}

bool FMwUiDialogueWindow::TopicButtonCenter(int32 Index, FVector2D& OutCenter) const
{
	return Topics.IsValid() && Topics->RowCenter(Index, OutCenter);
}

/* The click of one of the bribe buttons, and the call mw.bribe of World/MwDevCommands.cpp makes: the guards of
   the window (no bribe offered, a Choice waits, goodbye locked, the talk ended), then IMwDialogueController::Bribe,
   which owns the mechanics and the state writes. The view is read again through AfterAction, as every action is. */
bool FMwUiDialogueWindow::Bribe(int32 Gold)
{
	if (!Controller.IsValid())
	{
		return false;
	}
	const FMwDialogueView& V = Controller->View();
	if (V.AvailableBribeGold < 0 || !V.Choices.IsEmpty() || V.bGoodbyeOnly || V.bEnded)
	{
		UE_LOG(LogMw, Display,
			TEXT("mw dialogue: the bribe of %d was refused by the window (gold %d, %d choices wait, goodbye %d, ended %d)"),
			Gold, V.AvailableBribeGold, V.Choices.Num(), V.bGoodbyeOnly ? 1 : 0, V.bEnded ? 1 : 0);
		return false;
	}
	const bool bAttempted = Controller->Bribe(Gold);
	UE_LOG(LogMw, Display, TEXT("mw dialogue: the bribe of %d gold was %s"), Gold,
		bAttempted ? TEXT("attempted") : TEXT("refused by the controller"));
	AfterAction();
	return bAttempted;
}

FString FMwUiDialogueWindow::TopicAt(int32 Index) const
{
	// The rows of the list: the services first (runtime step 42), then the topics.
	if (!Controller.IsValid())
	{
		return FString();
	}
	const FMwDialogueView& V = Controller->View();
	if (V.Services.IsValidIndex(Index))
	{
		return V.Services[Index];
	}
	return V.Topics.IsValidIndex(Index - V.Services.Num()) ? V.Topics[Index - V.Services.Num()] : FString();
}

void FMwUiDialogueWindow::Refresh()
{
	if (!Controller.IsValid())
	{
		return;
	}
	const FMwDialogueView& V = Controller->View();
	const bool bChoiceWaits = !V.Choices.IsEmpty();
	// While a Choice waits, or after Goodbye in a reply script, the topics and the links do not answer.
	const bool bLocked = bChoiceWaits || V.bGoodbyeOnly;
	if (History.IsValid())
	{
		History->SetEntries(V.History);
		History->SetLinksActive(!bLocked);
	}
	if (Topics.IsValid())
	{
		TArray<TSharedPtr<FString>> Items;
		// Runtime step 42: the services of the NPC above the topics (DialogueWindow::updateTopics).
		for (const FString& Service : V.Services)
		{
			Items.Add(MakeShared<FString>(Service));
		}
		for (const FString& Topic : V.Topics)
		{
			Items.Add(MakeShared<FString>(Topic));
		}
		Topics->SetItems(Items);
		// While a Choice waits only its buttons answer (DialogueWindow::updateHistory).
		Topics->SetEnabled(!bLocked);
	}
	if (DispositionBar.IsValid())
	{
		DispositionBar->SetFraction(FMath::Clamp(static_cast<float>(V.Disposition) / 100.0f, 0.0f, 1.0f));
	}
	if (DispositionText.IsValid())
	{
		// The number over the bar, as OpenMW writes it.
		DispositionText->SetText(FText::FromString(FString::Printf(TEXT("%d/100"), V.Disposition)));
	}
	if (GoodbyeButton.IsValid())
	{
		GoodbyeButton->SetEnabled(!bChoiceWaits);
	}
	if (BribeRow.IsValid())
	{
		/* The generic bribe: the three buttons 10, 100 and 1000 while the view offers a bribe
		   (AvailableBribeGold >= 0, the player's gold), one of them greyed out when the player cannot pay it.
		   The row is rebuilt the way the Choice buttons are; the click goes through Bribe, the same call
		   mw.bribe makes. */
		const bool bBribeOffered = V.AvailableBribeGold >= 0;
		BribeRow->SetVisibility(bBribeOffered ? EVisibility::Visible : EVisibility::Collapsed);
		BribeRow->ClearChildren();
		if (bBribeOffered)
		{
			// The heading over the buttons: the same header text the Training and Travel windows write their
			// titles with (GMST sBribe, English "Bribe" as the fallback), so the amounts are not naked numbers.
			if (Theme.IsValid())
			{
				BribeRow->AddSlot().AutoHeight().HAlign(HAlign_Center)
				[
					Theme->MakeText(FText::FromString(BribeCaption), Theme->Header())
				];
			}
			TSharedPtr<SHorizontalBox> Row = SNew(SHorizontalBox);
			for (const int32 Amount : BribeAmounts)
			{
				TSharedPtr<SMwButton> Button;
				Row->AddSlot().AutoWidth().Padding(0.0f, 0.0f, BribeButtonGap, 0.0f)
				[
					SAssignNew(Button, SMwButton)
					.Theme(Theme)
					.Text(FText::FromString(FString::Printf(TEXT("%d"), Amount)))
					.Height(24.0f)
					.MinWidth(BribeButtonMinW)
					.OnClicked(FSimpleDelegate::CreateLambda([this, Amount]() { Bribe(Amount); }))
				];
				if (Button.IsValid())
				{
					// A bribe the player cannot pay for is greyed out; the click is refused while a Choice waits,
					// after goodbye or once the talk ended (Bribe above).
					Button->SetEnabled(!bChoiceWaits && !V.bGoodbyeOnly && !V.bEnded && V.AvailableBribeGold >= Amount);
				}
			}
			// The air above the buttons lives inside the row, so a collapsed row leaves the layout as it was.
			BribeRow->AddSlot().AutoHeight().Padding(FMargin(0.0f, ChoiceRowGap, 0.0f, 0.0f))[ Row.ToSharedRef() ];
		}
	}
	if (ChoiceRows.IsValid())
	{
		/* The buttons of the Choice, packed the way OpenMW's DialogueWindow lays its buttons out: every button
		   is as wide as its caption plus the frame of MW_Button, and a button that does not fit in the row
		   starts a row of its own instead of running over the next one. */
		ChoiceRows->ClearChildren();
		ChoiceButtons.Reset();
		TSharedPtr<SHorizontalBox> Row;
		float RowWidth = 0.0f;
		for (const FMwDialogueChoice& Choice : V.Choices)
		{
			const float ButtonWidth = Theme.IsValid()
				? FMath::Max(ChoiceButtonMinW, MwCaptionWidth(*Theme, Choice.Text) + ChoiceButtonFrame)
				: ChoiceButtonMinW;
			if (!Row.IsValid() || RowWidth + ButtonWidth > HistoryBoxW)
			{
				const bool bFirstRow = !Row.IsValid();
				Row = SNew(SHorizontalBox);
				ChoiceRows->AddSlot().AutoHeight().Padding(0.0f, bFirstRow ? 0.0f : ChoiceRowGap)[ Row.ToSharedRef() ];
				RowWidth = 0.0f;
			}
			TSharedPtr<SMwButton> Button;
			Row->AddSlot().AutoWidth().Padding(0.0f, 0.0f, ChoiceButtonGap, 0.0f)
			[
				SAssignNew(Button, SMwButton)
				.Theme(Theme)
				.Text(FText::FromString(Choice.Text))
				.Height(24.0f)
				.MinWidth(ChoiceButtonMinW)
				.OnClicked(FSimpleDelegate::CreateLambda([this, Number = Choice.Number]() { Choose(Number); }))
			];
			if (Button.IsValid())
			{
				ChoiceButtons.Add(Button);
			}
			RowWidth += ButtonWidth + ChoiceButtonGap;
		}
		if (V.bGoodbyeOnly)
		{
			// DialogueWindow::updateHistory writes the sGoodbye link after the history; here it is one button.
			const FString Caption = GoodbyeCaption.IsEmpty() ? FString(TEXT("Goodbye")) : GoodbyeCaption;
			TSharedPtr<SMwButton> Button;
			ChoiceRows->AddSlot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SAssignNew(Button, SMwButton)
					.Theme(Theme)
					.Text(FText::FromString(Caption))
					.Height(24.0f)
					.MinWidth(ChoiceButtonMinW)
					.OnClicked(FSimpleDelegate::CreateLambda([this]() { OnGoodbye(); }))
				]
			];
			if (Button.IsValid())
			{
				ChoiceButtons.Add(Button);
			}
		}
		ChoiceRows->SetVisibility(bLocked ? EVisibility::Visible : EVisibility::Collapsed);
	}
	LastHistoryCount = V.History.Num();
	LastTopicsCount = V.Topics.Num();
	LastChoicesCount = V.Choices.Num();
	LastDisposition = V.Disposition;
	LastBribeGold = V.AvailableBribeGold;
	bLastGoodbyeOnly = V.bGoodbyeOnly;
}

void FMwUiDialogueWindow::AskTopic(const FString& Topic)
{
	if (!Controller.IsValid() || Topic.IsEmpty())
	{
		return;
	}
	if (!Controller->View().Choices.IsEmpty() || Controller->View().bGoodbyeOnly)
	{
		UE_LOG(LogMw, Display, TEXT("mw dialogue: a choice or goodbye waits, '%s' cannot be asked now"), *Topic);
		return;
	}
	Controller->AskTopic(Topic);
	AfterAction();
}

bool FMwUiDialogueWindow::SelectTravelService()
{
	if (!Controller.IsValid())
	{
		return false;
	}
	const FMwDialogueView& V = Controller->View();
	for (int32 Row = 0; Row < V.Services.Num(); ++Row)
	{
		if (V.ServiceKinds.IsValidIndex(Row) && V.ServiceKinds[Row] == 5)
		{
			// The same handler a topic row click takes: the choice and goodbye guards and
			// CheckServiceRefused run inside it, and Kind 5 opens the travel window.
			AskTopicRow(Row);
			return true;
		}
	}
	return false;
}

void FMwUiDialogueWindow::AskTopicRow(int32 Row)
{
	if (!Controller.IsValid())
	{
		return;
	}
	const FMwDialogueView& V = Controller->View();
	if (V.Services.IsValidIndex(Row))
	{
		// onSelectListItem: a service row opens its window over the conversation, unless checkServiceRefused answers.
		UMwUiSubsystem* Ui = Owner.Get();
		if (!V.Choices.IsEmpty() || V.bGoodbyeOnly || Ui == nullptr)
		{
			return;
		}
		const int32 Kind = V.ServiceKinds.IsValidIndex(Row) ? V.ServiceKinds[Row] : 4;
		const FString NpcId = V.NpcId;
		const int32 Disposition = V.Disposition;
		UE_LOG(LogMw, Display, TEXT("mw dialogue: service '%s' (%d) of %s"), *V.Services[Row], Kind, *NpcId);
		if (Controller->CheckServiceRefused(Kind))
		{
			AfterAction();
			return;
		}
		if (Kind == 1)
		{
			Ui->OpenBarterWindow(NpcId, Disposition);
		}
		else if (Kind == 5)
		{
			Ui->OpenTravelWindow(NpcId, Disposition);
		}
		else
		{
			Ui->OpenTrainingWindow(NpcId, Disposition);
		}
		return;
	}
	const TArray<FString>& Topics_ = V.Topics;
	if (!Topics_.IsValidIndex(Row - V.Services.Num()))
	{
		return;
	}
	AskTopic(Topics_[Row - V.Services.Num()]);
}

void FMwUiDialogueWindow::AskSelectedTopic()
{
	if (Topics.IsValid())
	{
		AskTopicRow(Topics->GetSelection());
	}
}

void FMwUiDialogueWindow::Choose(int32 Number)
{
	if (!Controller.IsValid())
	{
		return;
	}
	Controller->Choose(Number);
	AfterAction();
}

void FMwUiDialogueWindow::OnGoodbye()
{
	if (!Controller.IsValid())
	{
		return;
	}
	bGoodbyeSent = true;
	Controller->Goodbye();
	AfterAction();
}

void FMwUiDialogueWindow::AfterAction()
{
	Refresh();
	if (Controller.IsValid() && Controller->View().bEnded)
	{
		UE_LOG(LogMw, Display, TEXT("mw dialogue: the talk with '%s' ended, the window closes"), *Title());
		Close();
	}
}

bool FMwUiDialogueWindow::Tick(float)
{
	UMwUiSubsystem* Ui = Owner.Get();
	if (Ui == nullptr)
	{
		TickerHandle.Reset();
		return false;
	}
	if (!Ui->IsWindowOpen(Window))
	{
		// Esc took the window away: the stack closes the top window itself and UI/MwUiWindow.h gives no way to
		// take that over, so the talk ends here the way OpenMW's exit() ends it. Goodbye goes once.
		if (!bGoodbyeSent && Controller.IsValid())
		{
			bGoodbyeSent = true;
			Controller->Goodbye();
		}
		UE_LOG(LogMw, Display, TEXT("mw dialogue: the window was closed by the stack, goodbye sent"));
		TickerHandle.Reset();
		bOpened = false;
		Window.Reset();
		return false;
	}
	if (!Controller.IsValid())
	{
		return true;
	}
	const FMwDialogueView& V = Controller->View();
	if (V.History.Num() != LastHistoryCount || V.Topics.Num() != LastTopicsCount
		|| V.Choices.Num() != LastChoicesCount || V.Disposition != LastDisposition
		|| V.AvailableBribeGold != LastBribeGold || V.bGoodbyeOnly != bLastGoodbyeOnly)
	{
		Refresh();
	}
	if (V.bEnded)
	{
		UE_LOG(LogMw, Display, TEXT("mw dialogue: the controller ended the talk, the window closes"));
		Close();
		return false;
	}
	return true;
}
