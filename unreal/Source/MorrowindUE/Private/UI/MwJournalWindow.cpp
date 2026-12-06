/* MwJournalWindow.cpp - the book window of openmw_journal.layout and the state machine of journalwindow.cpp. */
#include "UI/MwJournalWindow.h"

#include "Data/MwBitmapFont.h"
#include "Data/MwContent.h"
#include "Data/MwDialogue.h"
#include "Data/MwJournal.h"
#include "Game/MwGameInstance.h"
#include "Input/Events.h"
#include "MwLog.h"
#include "Templates/SharedPointer.h"
#include "UI/MwDialogueWindow.h"
#include "UI/MwUiAssets.h"
#include "UI/MwUiSubsystem.h"
#include "UI/MwUiTheme.h"
#include "UI/MwUiWindow.h"
#include "UI/SMwText.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SConstraintCanvas.h"
#include "World/MwWorldState.h"

namespace
{
	// The boxes of openmw_journal.layout, in the units of the interface. The first group is the book itself, the
	// second the OptionsOverlay - whose children are placed relative to it, so they are added to the overlay's own
	// slot with the overlay's left/top added here.
	struct FBoxDesc { const TCHAR* Name; const TCHAR* Texture; float X, Y, W, H; };

	// The three states of an ImageButton of the layout.
	FString StateName(const TCHAR* Base, const TCHAR* Suffix) { return FString::Printf(TEXT("%s_%s"), Base, Suffix); }

	/* Show or hide one slot box of the layout. Such a box is SelfHitTestInvisible (AddSlot): it places its child but
	   is not a hit target itself, because the slot of an SOverlay - and so its box - covers the whole window. A
	   plain EVisibility::Visible here would put the box back into the hit test grid, where it stands in front of
	   every page and button painted in an earlier slot; "shown" therefore means SelfHitTestInvisible. */
	void SetSlotVisible(const TSharedPtr<SBox>& Slot, bool bVisible)
	{
		if (Slot.IsValid())
		{
			Slot->SetVisibility(bVisible ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed);
		}
	}
}

// ------------------------------------------------------------------ SMwBookImage

void SMwBookImage::Construct(const FArguments& InArgs)
{
	Theme = InArgs._Theme;
	TextureName = InArgs._Texture;
	LayoutName = InArgs._LayoutName;
}

FString SMwBookImage::GeometryDebug() const
{
	// The geometry of the last paint: the box the widget was arranged in, which is the box of the layout, and not
	// the part of it the window clips away.
	const FGeometry& Geo = GetCachedGeometry();
	return FString::Printf(TEXT("%s at %.0f,%.0f size %.0fx%.0f"), *LayoutName, Geo.AbsolutePosition.X,
		Geo.AbsolutePosition.Y, Geo.Size.X, Geo.Size.Y);
}

int32 SMwBookImage::OnPaint(const FPaintArgs&, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
							FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle&,
							bool) const
{
	if (!Theme.IsValid() || TextureName.IsEmpty())
	{
		return LayerId;
	}
	const FSlateBrush* Brush = Theme->Image(TextureName);
	if (!FMwUiTheme::Drawable(Brush))
	{
		return LayerId;
	}
	const FVector2D Extent = AllottedGeometry.GetLocalSize();
	FSlateDrawElement::MakeBox(OutDrawElements, LayerId,
		AllottedGeometry.ToPaintGeometry(Extent, FSlateLayoutTransform()), Brush, ESlateDrawEffect::None);
	return LayerId + 1;
}

// ------------------------------------------------------------------ SMwBookPage

void SMwBookPage::Construct(const FArguments& InArgs)
{
	Theme = InArgs._Theme;
	Colours = InArgs._Colours;
	Size = FVector2D::ZeroVector;
}

void SMwBookPage::ShowPage(const TSharedPtr<MwBook::FBook>& BookIn, int32 PageIndex)
{
	Book = BookIn;
	Page = (BookIn.IsValid() && PageIndex >= 0 && PageIndex < BookIn->PageCount()) ? PageIndex : INDEX_NONE;
	Links.Reset();
	if (Page != INDEX_NONE)
	{
		/* The boxes of the links of this page (BookPage::draw collects them the same way, bookpage.cpp:660-700).
		   A page is a window into the laid out book, from its Top to its Bottom, and its lines keep the top the
		   typesetter gave them in the whole book - so the top of the page comes off, as the pen of doRender does
		   (bookpage.cpp:1216, `mCoord.top - mViewTop`). The box of a link is counted in the page, like the point
		   of a click. */
		const int32 PageTop = Book->Pages[Page].Top;
		for (const MwBook::FLine& Line : Book->Pages[Page].Lines)
		{
			for (const MwBook::FRun& Run : Line.Runs)
			{
				if (Run.Link.IsEmpty())
				{
					continue;
				}
				FLinkBox Box;
				Box.Rect = FVector4(Run.Left, Line.Top - PageTop, Run.Right - Run.Left, Line.Bottom - Line.Top);
				Box.Topic = Run.Link;
				Links.Add(MoveTemp(Box));
			}
		}
	}
	HoveredSpan = INDEX_NONE;
	Invalidate(EInvalidateWidgetReason::Paint);
}

FString SMwBookPage::LinkTopic(int32 Index) const
{
	return Links.IsValidIndex(Index) ? Links[Index].Topic : FString();
}

FVector4 SMwBookPage::LinkRect(int32 Index) const
{
	return Links.IsValidIndex(Index) ? Links[Index].Rect : FVector4(0, 0, 0, 0);
}

bool SMwBookPage::LinkCenter(int32 Index, FVector2D& OutCenter) const
{
	if (!Links.IsValidIndex(Index) || !FSlateApplication::IsInitialized())
	{
		return false;
	}
	const FGeometry Geometry = GetTickSpaceGeometry();
	const FVector2D Local(Links[Index].Rect.X + Links[Index].Rect.Z * 0.5,
						 Links[Index].Rect.Y + Links[Index].Rect.W * 0.5);
	OutCenter = Geometry.LocalToAbsolute(Local);
	return true;
}

int32 SMwBookPage::HitLink(const FVector2D& Local) const
{
	for (int32 I = 0; I < Links.Num(); ++I)
	{
		const FVector4& R = Links[I].Rect;
		if (Local.X >= R.X && Local.X <= R.X + R.Z && Local.Y >= R.Y && Local.Y <= R.Y + R.W)
		{
			return I;
		}
	}
	return INDEX_NONE;
}

FString SMwBookPage::PageText() const
{
	FString Out;
	if (Page == INDEX_NONE || !Book.IsValid())
	{
		return Out;
	}
	for (const MwBook::FLine& Line : Book->Pages[Page].Lines)
	{
		for (const MwBook::FRun& Run : Line.Runs)
		{
			Out += Run.Text;
		}
		Out += TEXT("\n");
	}
	return Out;
}

int32 SMwBookPage::OnPaint(const FPaintArgs&, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
						   FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle&,
						   bool) const
{
	if (Page == INDEX_NONE || !Book.IsValid() || !Theme.IsValid())
	{
		return LayerId;
	}
	const FMwBitmapFont* Face = Theme->Face();
	UTexture2D* Atlas = Theme->FaceAtlas();
	if (Face == nullptr || Atlas == nullptr)
	{
		return LayerId;
	}
	const float TexW = static_cast<float>(Atlas->GetSizeX());
	const float TexH = static_cast<float>(Atlas->GetSizeY());
	FSlateBrush Brush = FMwUiBrush::MakeBrush(Atlas);
	if (!FMwUiTheme::Drawable(&Brush))
	{
		return LayerId;
	}
	int32 Layer = LayerId;
	/* A page is the window of the book between its Top and Bottom (bookpage.cpp: a Page keeps mTop and mBottom,
	   and doRender:1216 puts the pen at `mCoord.top - mViewTop`): the lines keep the top the typesetter gave them
	   in the whole book, so the top of the page comes off every one of them. Without it the second page of a book
	   is drawn a whole page below its box - under the book, over the world. */
	const float PageTop = static_cast<float>(Book->Pages[Page].Top);
	/* The box of the page itself. MyGUI's BookPage is a StaticText that covers its whole box, so a click anywhere
	   in the page reaches it, and not only a click on an inked glyph. */
	Brush.SetUVRegion(FBox2f(FVector2f(0.0f, 0.0f), FVector2f(0.0f, 0.0f)));
	FSlateDrawElement::MakeBox(OutDrawElements, Layer, AllottedGeometry.ToPaintGeometry(), &Brush,
		ESlateDrawEffect::None, FLinearColor(0.0f, 0.0f, 0.0f, 0.0f));
	++Layer;
	for (const MwBook::FLine& Line : Book->Pages[Page].Lines)
	{
		for (const MwBook::FRun& Run : Line.Runs)
		{
			FLinearColor Color = Colours.Body;
			if (Run.Style == TEXT("header"))
			{
				Color = Colours.Header;
			}
			else if (Run.Style == TEXT("link"))
			{
				// The index letters are journalTopic, a topic in a text journalLink (journalbooks.cpp).
				Color = (Run.Text.StartsWith(TEXT("(")) && Run.Text.Len() == 5) ? Colours.Topic : Colours.Link;
			}
			// The pen of the run: the same arithmetic the typesetter used (advance + kerning), so the glyphs
			// land where the run's box says they do.
			float Pen = static_cast<float>(Run.Left);
			for (int32 C = 0; C < Run.Text.Len(); ++C)
			{
				const FMwFontGlyph* Glyph = MwGlyphForCode(*Face, static_cast<uint32>(Run.Text[C]));
				if (Glyph == nullptr)
				{
					continue;
				}
				const float Advance = Glyph->Advance + Glyph->Kerning;
				const FIntRect Rect = MwGlyphRect(*Glyph, Atlas->GetSizeX(), Atlas->GetSizeY());
				if (Rect.Min.X != 0 || Rect.Min.Y != 0 || Rect.Max.X != 0 || Rect.Max.Y != 0)
				{
					Brush.SetUVRegion(FBox2f(
						FVector2f(Rect.Min.X / TexW, Rect.Min.Y / TexH),
						FVector2f(Rect.Max.X / TexW, Rect.Max.Y / TexH)));
					FSlateDrawElement::MakeBox(OutDrawElements, Layer,
						AllottedGeometry.ToPaintGeometry(FVector2f(static_cast<float>(Rect.Width()),
							static_cast<float>(Rect.Height())),
							FSlateLayoutTransform(FVector2f(Pen + Glyph->Kerning,
								Line.Top - PageTop + (Face->Size - Glyph->Ascent)))),
						&Brush, ESlateDrawEffect::None, Color);
				}
				Pen += Advance;
			}
		}
	}
	return Layer;
}

FReply SMwBookPage::OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (Event.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}
	const int32 Link = HitLink(Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()));
	if (Link == INDEX_NONE || !OnLinkClicked)
	{
		return FReply::Unhandled();
	}
	// BookPage's ClickCallback (journalwindow.cpp:120-126): the topic of the link opens its book.
	OnLinkClicked(Links[Link].Topic);
	return FReply::Handled();
}

FReply SMwBookPage::OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event)
{
	const int32 Hit = HitLink(Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()));
	if (Hit != HoveredSpan)
	{
		HoveredSpan = Hit;
		Invalidate(EInvalidateWidgetReason::Paint);
	}
	return Hit == INDEX_NONE ? FReply::Unhandled() : FReply::Handled();
}

void SMwBookPage::OnMouseLeave(const FPointerEvent&)
{
	if (HoveredSpan != INDEX_NONE)
	{
		HoveredSpan = INDEX_NONE;
		Invalidate(EInvalidateWidgetReason::Paint);
	}
}

FReply SMwBookPage::OnMouseWheel(const FGeometry&, const FPointerEvent& Event)
{
	if (OnWheel)
	{
		// notifyMouseWheel (journalwindow.cpp:459-464): a wheel down is a page forward.
		OnWheel(Event.GetWheelDelta() < 0 ? 1 : -1);
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

// ------------------------------------------------------------------ SMwBookButton

void SMwBookButton::Construct(const FArguments& InArgs)
{
	Theme = InArgs._Theme;
	IdleName = InArgs._Idle;
	OverName = InArgs._Over;
	PressedName = InArgs._Pressed;
	OnClicked = InArgs._OnClicked;
}

int32 SMwBookButton::OnPaint(const FPaintArgs&, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
							 FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle&,
							 bool) const
{
	if (!Theme.IsValid())
	{
		return LayerId;
	}
	const FString& Name = bPressed ? PressedName : (bHovered ? OverName : IdleName);
	const FSlateBrush* Brush = Theme->Image(Name);
	if (!FMwUiTheme::Drawable(Brush))
	{
		return LayerId;
	}
	const FVector2D Extent = AllottedGeometry.GetLocalSize();
	FSlateDrawElement::MakeBox(OutDrawElements, LayerId,
		AllottedGeometry.ToPaintGeometry(Extent, FSlateLayoutTransform()), Brush, ESlateDrawEffect::None);
	return LayerId + 1;
}

FReply SMwBookButton::OnMouseButtonDown(const FGeometry&, const FPointerEvent& Event)
{
	if (Event.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}
	bPressed = true;
	Invalidate(EInvalidateWidgetReason::Paint);
	return FReply::Handled();
}

FReply SMwBookButton::OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (Event.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}
	const bool bWasPressed = bPressed;
	bPressed = false;
	Invalidate(EInvalidateWidgetReason::Paint);
	const FVector2D Local = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
	if (bWasPressed && OnClicked.IsBound() && Local.X >= 0 && Local.Y >= 0
		&& Local.X <= Geometry.GetLocalSize().X && Local.Y <= Geometry.GetLocalSize().Y)
	{
		OnClicked.Execute();
		return FReply::Handled();
	}
	return FReply::Handled();
}

FReply SMwBookButton::OnMouseMove(const FGeometry&, const FPointerEvent&)
{
	if (!bHovered)
	{
		bHovered = true;
		Invalidate(EInvalidateWidgetReason::Paint);
	}
	return FReply::Handled();
}

void SMwBookButton::OnMouseLeave(const FPointerEvent&)
{
	bHovered = false;
	bPressed = false;
	Invalidate(EInvalidateWidgetReason::Paint);
}

// ------------------------------------------------------------------ the window

namespace
{
	// The boxes of openmw_journal.layout. The overlay's children are given in window units already.
	struct FLayoutBox
	{
		const TCHAR* Name;
		float X, Y, W, H;
	};
}

FMwUiJournalWindow::FMwUiJournalWindow(UMwUiSubsystem* InOwner)
	: Owner(InOwner)
{
	if (Owner)
	{
		Theme = Owner->ThemeShared();
	}
	if (Theme.IsValid())
	{
		const FMwFallback* Settings = nullptr;
		if (const UGameInstance* Instance = Owner ? Owner->GetGameInstance() : nullptr)
		{
			const UMwGameInstance* Game = Cast<UMwGameInstance>(Instance);
			Settings = Game ? &Game->EnvironmentSettings : nullptr;
		}
		// The link colours are FontColor_color_journal_link / _over of config/fallback.cfg; the theme carries the
		// ink of the skins but not these, so they are read here (as FMwDialogueColours does for the dialogue).
		auto Ink = [Settings](const TCHAR* Name, const FLinearColor& Default)
		{
			if (Settings == nullptr || !Settings->Contains(Name))
			{
				return Default;
			}
			const FIntVector C = MwFallback::GetColor(*Settings, Name, FIntVector(255, 255, 255));
			return FLinearColor(C.X / 255.f, C.Y / 255.f, C.Z / 255.f);
		};
		Colours.Link = Ink(TEXT("fontcolor_color_journal_link"), Colours.Link);
		Colours.LinkHover = Ink(TEXT("fontcolor_color_journal_link_over"), Colours.LinkHover);
		Colours.Topic = Ink(TEXT("fontcolor_color_journal_topic"), Colours.Topic);
		Colours.TopicHover = Ink(TEXT("fontcolor_color_journal_topic_over"), Colours.TopicHover);
	}
}

FMwUiJournalWindow::~FMwUiJournalWindow()
{
	Close();
}

const FMwContent* FMwUiJournalWindow::Content() const
{
	const UGameInstance* Instance = Owner ? Owner->GetGameInstance() : nullptr;
	const UMwGameInstance* Game = Instance ? Cast<UMwGameInstance>(Instance) : nullptr;
	return Game ? Game->Content.Get() : nullptr;
}

UMwWorldState* FMwUiJournalWindow::WorldState() const
{
	return Owner ? UMwWorldState::Get(Owner->GetWorld()) : nullptr;
}

const MwDialogue::FStore* FMwUiJournalWindow::Store() const
{
	UMwWorldState* State = WorldState();
	const FMwContent* C = Content();
	if (State == nullptr || C == nullptr)
	{
		return nullptr;
	}
	FString Error;
	return State->DialogueStore(*C, Error);
}

bool FMwUiJournalWindow::IsOpen() const
{
	return Window.IsValid() && Owner != nullptr && Owner->IsWindowOpen(Window);
}

// The books of journalbooks.cpp, typeset with the face of the interface.
TSharedPtr<MwBook::FBook> FMwUiJournalWindow::MakeJournalBook()
{
	UMwWorldState* State = WorldState();
	const MwDialogue::FStore* S = Store();
	const FMwContent* C = Content();
	const FMwBitmapFont* Face = Theme.IsValid() ? Theme->Face() : nullptr;
	if (State == nullptr || S == nullptr || C == nullptr || Face == nullptr)
	{
		return nullptr;
	}
	MwJournal::FView View;
	if (State->JournalEntries().Num() == 0)
	{
		// createEmptyJournalBook (journalbooks.cpp:160-170).
		MwJournal::FSection Section;
		Section.Kind = TEXT("empty");
		Section.Gap = 0;
		MwJournal::FRun Header;
		Header.Text = TEXT("You have no journal entries!");
		Header.Style = TEXT("header");
		Section.Runs.Add(MoveTemp(Header));
		Section.Runs.Add(MwJournal::FRun());   // the lineBreak ()
		Section.Runs.Last().bBreak = true;
		MwJournal::FRun Body;
		Body.Text = TEXT("You should have gone though the starting quest and got an initial quest.");
		Section.Runs.Add(MoveTemp(Body));
		View.Add(MoveTemp(Section));
	}
	else
	{
		View = MwJournal::JournalSections(State->JournalModel(), *S, *C);
	}
	return MakeShared<MwBook::FBook>(MwBook::Typeset(*Face, View, MwJournal::PageWidth, MwJournal::PageHeight));
}

TSharedPtr<MwBook::FBook> FMwUiJournalWindow::MakeTopicBook(const FString& TopicId)
{
	UMwWorldState* State = WorldState();
	const MwDialogue::FStore* S = Store();
	const FMwContent* C = Content();
	const FMwBitmapFont* Face = Theme.IsValid() ? Theme->Face() : nullptr;
	if (State == nullptr || S == nullptr || C == nullptr || Face == nullptr)
	{
		return nullptr;
	}
	const MwJournal::FView View = MwJournal::TopicPageSections(State->JournalModel(), *S, *C, TopicId);
	return MakeShared<MwBook::FBook>(MwBook::Typeset(*Face, View, MwJournal::PageWidth, MwJournal::PageHeight));
}

TSharedPtr<MwBook::FBook> FMwUiJournalWindow::MakeQuestBook(const FString& QuestName)
{
	UMwWorldState* State = WorldState();
	const MwDialogue::FStore* S = Store();
	const FMwContent* C = Content();
	const FMwBitmapFont* Face = Theme.IsValid() ? Theme->Face() : nullptr;
	if (State == nullptr || S == nullptr || C == nullptr || Face == nullptr)
	{
		return nullptr;
	}
	const MwJournal::FView View = MwJournal::QuestPageSections(State->JournalModel(), *S, *C, QuestName);
	return MakeShared<MwBook::FBook>(MwBook::Typeset(*Face, View, MwJournal::PageWidth, MwJournal::PageHeight));
}

TSharedPtr<MwBook::FBook> FMwUiJournalWindow::MakeIndexBook()
{
	UMwWorldState* State = WorldState();
	const FMwBitmapFont* Face = Theme.IsValid() ? Theme->Face() : nullptr;
	if (State == nullptr || Face == nullptr)
	{
		return nullptr;
	}
	// createTopicIndexBook -> createLatinJournalIndex: 92 x 260, two pages (mIndexPagesCount = 2).
	const MwJournal::FView View = MwJournal::TopicIndexSections(State->JournalModel());
	return MakeShared<MwBook::FBook>(MwBook::Typeset(*Face, View, MwJournal::TopicIndexWidth,
													 MwJournal::TopicIndexHeight));
}

void FMwUiJournalWindow::PushBook(const TSharedPtr<MwBook::FBook>& NewBook, int32 Page)
{
	FState State;
	State.Book = NewBook;
	State.Page = Page;
	States.Add(MoveTemp(State));
	UpdateShowingPages();
	UpdateCloseJournalButton();
}

void FMwUiJournalWindow::ReplaceBook(const TSharedPtr<MwBook::FBook>& NewBook, int32 Page)
{
	if (States.Num() > 0)
	{
		States.Last().Book = NewBook;
		States.Last().Page = Page;
		UpdateShowingPages();
	}
}

void FMwUiJournalWindow::PopBook()
{
	if (States.Num() > 0)
	{
		States.Pop();
	}
	UpdateShowingPages();
	UpdateCloseJournalButton();
}

void FMwUiJournalWindow::UpdateShowingPages()
{
	const int32 Page = States.Num() > 0 ? States.Last().Page : 0;
	const int32 RelPages = States.Num() > 0 && States.Last().Book.IsValid()
		? States.Last().Book->PageCount() - Page : 0;
	if (States.Num() > 0 && States.Last().Book.IsValid())
	{
		LeftPage->ShowPage(States.Last().Book, Page);
		RightPage->ShowPage(States.Last().Book, Page + 1);
	}
	else
	{
		LeftPage->ShowPage(nullptr, INDEX_NONE);
		RightPage->ShowPage(nullptr, INDEX_NONE);
	}
	// updateShowingPages (journalwindow.cpp:344-380): Next only when a third page waits, Prev only off the first.
	if (const TSharedPtr<SMwBookButton>* Next = Buttons.Find(TEXT("NextPageBTN")))
	{
		(*Next)->SetVisible2D(RelPages > 2);
	}
	if (const TSharedPtr<SMwBookButton>* Prev = Buttons.Find(TEXT("PrevPageBTN")))
	{
		(*Prev)->SetVisible2D(Page > 0);
	}
	SetSlotVisible(PageOneSlot, RelPages > 0);
	if (PageOneNum.IsValid())
	{
		PageOneNum->SetText(FText::AsNumber(Page + 1));
	}
	SetSlotVisible(PageTwoSlot, RelPages > 1);
	if (PageTwoNum.IsValid())
	{
		PageTwoNum->SetText(FText::AsNumber(Page + 2));
	}
}

void FMwUiJournalWindow::UpdateCloseJournalButton()
{
	// updateCloseJournalButton (journalwindow.cpp:336-340): one state shows Close, two or more show Journal.
	if (const TSharedPtr<SMwBookButton>* Close = Buttons.Find(TEXT("CloseBTN")))
	{
		(*Close)->SetVisible2D(States.Num() < 2);
	}
	if (const TSharedPtr<SMwBookButton>* Journal = Buttons.Find(TEXT("JournalBTN")))
	{
		(*Journal)->SetVisible2D(States.Num() >= 2);
	}
}

void FMwUiJournalWindow::SetBookMode()
{
	bOptions = false;
	bTopics = false;
	if (const TSharedPtr<SMwBookButton>* Options = Buttons.Find(TEXT("OptionsBTN")))
	{
		(*Options)->SetVisible2D(true);
	}
	SetSlotVisible(OverlaySlot, false);
	UpdateShowingPages();
	UpdateCloseJournalButton();
}

void FMwUiJournalWindow::SetOptionsMode()
{
	bOptions = true;
	bTopics = false;
	if (const TSharedPtr<SMwBookButton>* Options = Buttons.Find(TEXT("OptionsBTN")))
	{
		(*Options)->SetVisible2D(false);
	}
	SetSlotVisible(OverlaySlot, true);
	for (const TCHAR* Hidden : { TEXT("PrevPageBTN"), TEXT("NextPageBTN"), TEXT("CloseBTN"), TEXT("JournalBTN") })
	{
		if (const TSharedPtr<SMwBookButton>* Button = Buttons.Find(Hidden))
		{
			(*Button)->SetVisible2D(false);
		}
	}
	SetSlotVisible(TopicsListSlot, false);
	SetSlotVisible(QuestsListSlot, bQuests);
	SetSlotVisible(IndexLeftSlot, !bQuests);
	SetSlotVisible(IndexRightSlot, !bQuests);
	SetSlotVisible(ShowAllSlot, bQuests && !bAllQuests);
	SetSlotVisible(ShowActiveSlot, bQuests && bAllQuests);
	SetSlotVisible(PageOneSlot, false);
	SetSlotVisible(PageTwoSlot, false);
	// setOptionsMode (journalwindow.cpp:281-317) also hides the right page: the overlay stands over it.
	RightPage->ShowPage(nullptr, INDEX_NONE);
	if (bQuests)
	{
		NotifyQuests();
	}
	else
	{
		NotifyTopics();
	}
}

void FMwUiJournalWindow::SetLetterList(TCHAR Ch)
{
	// notifyIndexLinkClicked (journalwindow.cpp:474-493): the three index columns go away, the list of the
	// topics of that letter comes up.
	SetSlotVisible(IndexLeftSlot, false);
	SetSlotVisible(IndexRightSlot, false);
	SetSlotVisible(TopicsListSlot, true);
	bTopics = true;
	this->Letter = FString(1, &Ch);
	TArray<TSharedPtr<FString>> Items;
	UMwWorldState* State = WorldState();
	if (State == nullptr)
	{
		return;
	}
	for (const FString& Name : MwJournal::TopicListNames(State->JournalModel(), Ch))
	{
		Items.Add(MakeShared<FString>(Name));
	}
	TopicsList->SetItems(Items);
	TopicNames = Items;
}

// ------------------------------------------------------------------ the buttons of the layout

void FMwUiJournalWindow::NotifyOptions()
{
	// notifyOptions (journalwindow.cpp:428-445).
	SetOptionsMode();
	if (!IndexBook.IsValid())
	{
		IndexBook = MakeIndexBook();
	}
	// mIndexPagesCount == 2 for the Latin index: the first column on the left page, the second on the right.
	LeftIndex->ShowPage(IndexBook, 0);
	RightIndex->ShowPage(IndexBook, 1);
}

void FMwUiJournalWindow::NotifyTopics()
{
	// notifyTopics (journalwindow.cpp:495-511).
	bQuests = false;
	bTopics = false;
	SetSlotVisible(IndexLeftSlot, true);
	SetSlotVisible(IndexRightSlot, true);
	SetSlotVisible(TopicsListSlot, false);
	SetSlotVisible(QuestsListSlot, false);
	SetSlotVisible(ShowAllSlot, false);
	SetSlotVisible(ShowActiveSlot, false);
}

void FMwUiJournalWindow::NotifyQuests()
{
	// notifyQuests (journalwindow.cpp:527-556): the list of the quest names of visitQuestNames, the active ones
	// or all of them. Morrowind.esm has no QSTN name, so the list is empty there - as OpenMW shows it.
	bQuests = true;
	SetSlotVisible(IndexLeftSlot, false);
	SetSlotVisible(IndexRightSlot, false);
	SetSlotVisible(TopicsListSlot, false);
	SetSlotVisible(QuestsListSlot, true);
	SetSlotVisible(ShowAllSlot, !bAllQuests);
	SetSlotVisible(ShowActiveSlot, bAllQuests);
	TArray<TSharedPtr<FString>> Items;
	const MwDialogue::FStore* S = Store();
	UMwWorldState* State = WorldState();
	if (S != nullptr && State != nullptr)
	{
		for (const MwJournal::FSection& Section : MwJournal::QuestListSections(State->JournalModel(), *S,
																	!bAllQuests))
		{
			for (const MwJournal::FRun& Run : Section.Runs)
			{
				if (!Run.Text.IsEmpty())
				{
					Items.Add(MakeShared<FString>(Run.Text));
				}
			}
		}
	}
	QuestsList->SetItems(Items);
	QuestNames = Items;
}

void FMwUiJournalWindow::NotifyShowAll()
{
	bAllQuests = true;
	NotifyQuests();
}

void FMwUiJournalWindow::NotifyShowActive()
{
	bAllQuests = false;
	NotifyQuests();
}

void FMwUiJournalWindow::NotifyCancel()
{
	// notifyCancel (journalwindow.cpp:573-585): out of the letter list back to the index, out of the overlay
	// back to the book.
	if (bTopics)
	{
		NotifyTopics();
	}
	else
	{
		SetBookMode();
	}
}

void FMwUiJournalWindow::NotifyClose()
{
	// notifyClose: popGuiMode.
	if (Owner != nullptr)
	{
		Owner->CloseWindow(Window);
	}
}

void FMwUiJournalWindow::NotifyJournal()
{
	// notifyJournal (journalwindow.cpp:466-472): back to the book under the one that is shown.
	PopBook();
}

void FMwUiJournalWindow::OpenTopic(const FString& TopicId)
{
	// notifyTopicClicked (journalwindow.cpp:395-411): the topic's book replaces the top state when one is
	// already open, and is pushed otherwise.
	const TSharedPtr<MwBook::FBook> Book = MakeTopicBook(TopicId);
	if (!Book.IsValid())
	{
		return;
	}
	if (States.Num() > 1)
	{
		ReplaceBook(Book, 0);
	}
	else
	{
		PushBook(Book, 0);
	}
	SetSlotVisible(OverlaySlot, false);
	if (const TSharedPtr<SMwBookButton>* Options = Buttons.Find(TEXT("OptionsBTN")))
	{
		(*Options)->SetVisible2D(true);
	}
	bOptions = false;
	bTopics = false;
	UpdateCloseJournalButton();
}

void FMwUiJournalWindow::OpenQuest(const FString& QuestName)
{
	// notifyQuestClicked (journalwindow.cpp:427-443), the same with the book of that quest.
	const TSharedPtr<MwBook::FBook> Book = MakeQuestBook(QuestName);
	if (!Book.IsValid())
	{
		return;
	}
	if (States.Num() > 1)
	{
		ReplaceBook(Book, 0);
	}
	else
	{
		PushBook(Book, 0);
	}
	SetSlotVisible(OverlaySlot, false);
	if (const TSharedPtr<SMwBookButton>* Options = Buttons.Find(TEXT("OptionsBTN")))
	{
		(*Options)->SetVisible2D(true);
	}
	bOptions = false;
	UpdateCloseJournalButton();
}

void FMwUiJournalWindow::OpenLetter(TCHAR Ch)
{
	SetLetterList(Ch);
}

void FMwUiJournalWindow::NextPage()
{
	// notifyNextPage (journalwindow.cpp:607-624): two pages at a time, and never past the last pair.
	if (bOptions || States.Num() == 0 || !States.Last().Book.IsValid())
	{
		return;
	}
	int32& Page = States.Last().Page;
	if (Page + 2 < States.Last().Book->PageCount())
	{
		Page += 2;
		UpdateShowingPages();
	}
}

void FMwUiJournalWindow::PrevPage()
{
	// notifyPrevPage (:626-643).
	if (bOptions || States.Num() == 0)
	{
		return;
	}
	int32& Page = States.Last().Page;
	if (Page >= 2)
	{
		Page -= 2;
		UpdateShowingPages();
	}
}

// ------------------------------------------------------------------ the widget tree

TSharedPtr<SBox> FMwUiJournalWindow::AddSlot(const TSharedRef<SWidget>& InContent, float X, float Y, float W, float H)
{
	/* The box of a widget of the layout. SBox places its child at the size the child WANTS (its desired size,
		s27-p3: WidthOverride on this box only sizes the box itself, which an SOverlay slot ignores), so a widget
		that has no size of its own - SMwList, whose desired size is the 4x4 of its thin frame - arrives as 4x4 and
		can neither be painted nor clicked. The inner box carries the size of the layout box: its desired size is
		W x H, and an SBox fills itself with its child, so the widget gets exactly the box openmw_journal.layout
		gives it. */
	const TSharedRef<SBox> Box = SNew(SBox)
		.WidthOverride(W)
		.HeightOverride(H)
		.Padding(FMargin(X, Y, 0.0, 0.0))
		.HAlign(HAlign_Left)
		.VAlign(VAlign_Top)
		[
			SNew(SBox).WidthOverride(W).HeightOverride(H)[ InContent ]
		];
	/* A slot of an SOverlay gets the whole box of the overlay, and the place of a widget of the layout sits in the
	   padding of its box - so every one of these boxes covers the whole window. A Visible box is a hit target of
	   its own, the slots are painted in their order, and FHittestGrid::GetHitIndexFromCellIndex answers from the
	   front-most widget of the cell (HittestGrid.cpp:1015, the sort key is the layer of SWidget::Paint:1577): the
	   box of the last slot would take the clicks meant for a page or a button of an earlier one. The boxes of the
	   layout are layout only; what is inside them answers. */
	Box->SetVisibility(EVisibility::SelfHitTestInvisible);
	return Box;
}

/* A slot for one of the two pictures of the layout, which are bigger than the room they stand in: JImage is 705x390
   at -70,0 in a window 565 wide, OptionsOverlay is 386x350 at 293,0. AddSlot cannot be used for them - SBox
   arranges its child at min(desired size, the room it has) (SBox.cpp: OnArrangeChildren clamps ChildSize to
   SlotWidth/SlotHeight), so the book came out 635 wide and the bookmark 272, squeezed against the layout while the
   pages and the buttons next to it kept their coordinates.

   SConstraintCanvas does not clamp: ArrangeLayeredChildren takes the size of an AutoSize child from its desired
   size and its place from the anchor and the offset, with no min against the room (SConstraintCanvas.cpp:251-280),
   so the picture is arranged at exactly the box of the layout - including the negative x of JImage. What falls
   outside the window is cut by the clip of the window itself (Root->SetClipping(EWidgetClipping::ClipToBounds) in
   Build), which is what MyGUI does with a widget that sticks out of its window. */
TSharedPtr<SConstraintCanvas> FMwUiJournalWindow::AddPictureSlot(const TSharedRef<SWidget>& Content, float X, float Y)
{
	const TSharedRef<SConstraintCanvas> Canvas = SNew(SConstraintCanvas)
		+ SConstraintCanvas::Slot()
		.Anchors(FAnchors(0.0f, 0.0f))
		.Alignment(FVector2D::ZeroVector)
		.AutoSize(true)
		.Offset(FMargin(X, Y, 0.0f, 0.0f))
		[ Content ];
	// The same reason as AddSlot: the canvas covers the whole window and is not a hit target of its own.
	Canvas->SetVisibility(EVisibility::SelfHitTestInvisible);
	return Canvas;
}

TSharedPtr<SMwBookButton> FMwUiJournalWindow::AddButton(const FString& Name, const FString& Base, float X, float Y,
															float W, float H, TFunction<void()> Handler)
{
	const TSharedRef<SMwBookButton> Button = SNew(SMwBookButton)
		.Theme(Theme)
		.Idle(FString::Printf(TEXT("%s_idle"), *Base))
		.Over(FString::Printf(TEXT("%s_over"), *Base))
		.Pressed(FString::Printf(TEXT("%s_pressed"), *Base))
		.OnClicked(FSimpleDelegate::CreateLambda([Handler]() { if (Handler) { Handler(); } }));
	Button->SetSize2D(FVector2D(W, H));
	Buttons.Add(Name, Button);
	ButtonSlots.Add(Name, AddSlot(Button, X, Y, W, H));
	return Button;
}

void FMwUiJournalWindow::Build()
{
	if (!Theme.IsValid())
	{
		return;
	}
	// The textures of the layout: tx_menubook (the book, 705x390 at -70,0) and tx_menubook_bookmark (the overlay).
	const TSharedRef<SMwBookImage> Book = SNew(SMwBookImage).Theme(Theme).Texture(TEXT("tx_menubook"))
		.LayoutName(TEXT("JImage"));
	Book->SetSize2D(FVector2D(705.0, 390.0));
	BookImage = Book;
	const TSharedRef<SMwBookImage> Bookmark = SNew(SMwBookImage).Theme(Theme).Texture(TEXT("tx_menubook_bookmark"))
		.LayoutName(TEXT("OptionsOverlay"));
	Bookmark->SetSize2D(FVector2D(386.0, 350.0));
	BookmarkImage = Bookmark;

	LeftPage = SNew(SMwBookPage).Theme(Theme).Colours(Colours);
	RightPage = SNew(SMwBookPage).Theme(Theme).Colours(Colours);
	LeftIndex = SNew(SMwBookPage).Theme(Theme).Colours(Colours);
	RightIndex = SNew(SMwBookPage).Theme(Theme).Colours(Colours);
	LeftPage->SetSize2D(FVector2D(240.0, 320.0));
	RightPage->SetSize2D(FVector2D(240.0, 320.0));
	LeftIndex->SetSize2D(FVector2D(92.0, 260.0));
	RightIndex->SetSize2D(FVector2D(92.0, 260.0));
	// The two BookPage widgets and the two index columns answer the same way (journalwindow.cpp:120-137).
	TWeakPtr<FMwUiJournalWindow> Self = AsShared();
	auto LinkHandler = [Self](const FString& Topic)
	{
		if (TSharedPtr<FMwUiJournalWindow> Window = Self.Pin())
		{
			Window->OpenTopic(Topic);
		}
	};
	auto WheelHandler = [Self](int32 Direction)
	{
		TSharedPtr<FMwUiJournalWindow> Window = Self.Pin();
		if (!Window.IsValid())
		{
			return;
		}
		if (Direction > 0) { Window->NextPage(); }
		else { Window->PrevPage(); }
	};
	for (const TSharedPtr<SMwBookPage>& Page : { LeftPage, RightPage })
	{
		Page->SetOnLinkClicked(LinkHandler);
		Page->SetOnWheel(WheelHandler);
	}
	for (const TSharedPtr<SMwBookPage>& Page : { LeftIndex, RightIndex })
	{
		Page->SetOnLinkClicked([Self](const FString& Text)
		{
			TSharedPtr<FMwUiJournalWindow> Window = Self.Pin();
			/* A letter of the index is a one-character link: createLatinJournalIndex writes the text `( A )` but the
			   hot style carries the letter itself as the value of the link (the third argument of createHotStyle),
			   which is what TopicIndexSections keeps in FRun::Link. So the string here is "A", not "( A )". */
			if (Window.IsValid() && !Text.IsEmpty())
			{
				Window->OpenLetter(Text[0]);
			}
		});
	}

	TopicsList = SNew(SMwTopicList).Theme(Theme).TextScale(1);
	QuestsList = SNew(SMwTopicList).Theme(Theme).TextScale(1);
	TopicsList->SetOnRowClicked([Self](int32 Row)
	{
		TSharedPtr<FMwUiJournalWindow> Window = Self.Pin();
		if (Window.IsValid() && Window->TopicRow(Row).IsEmpty() == false)
		{
			Window->OpenTopic(Window->TopicRow(Row));
		}
	});
	QuestsList->SetOnRowClicked([Self](int32 Row)
	{
		TSharedPtr<FMwUiJournalWindow> Window = Self.Pin();
		if (Window.IsValid() && !Window->QuestRow(Row).IsEmpty())
		{
			Window->OpenQuest(Window->QuestRow(Row));
		}
	});

	PageOneNum = Theme->MakeText(FText::AsNumber(1), FLinearColor::Black);
	PageTwoNum = Theme->MakeText(FText::AsNumber(2), FLinearColor::Black);

	// The buttons of the book (the names of journalwindow.cpp).
	AddButton(TEXT("OptionsBTN"), TEXT("tx_menubook_options"), 40, 350, 64, 32, [Self]()
	{
		if (TSharedPtr<FMwUiJournalWindow> W = Self.Pin()) { W->NotifyOptions(); }
	});
	AddButton(TEXT("PrevPageBTN"), TEXT("tx_menubook_prev"), 205, 350, 48, 32, [Self]()
	{
		if (TSharedPtr<FMwUiJournalWindow> W = Self.Pin()) { W->PrevPage(); }
	});
	AddButton(TEXT("NextPageBTN"), TEXT("tx_menubook_next"), 300, 350, 48, 32, [Self]()
	{
		if (TSharedPtr<FMwUiJournalWindow> W = Self.Pin()) { W->NextPage(); }
	});
	AddButton(TEXT("CloseBTN"), TEXT("tx_menubook_close"), 460, 350, 48, 32, [Self]()
	{
		if (TSharedPtr<FMwUiJournalWindow> W = Self.Pin()) { W->NotifyClose(); }
	});
	AddButton(TEXT("JournalBTN"), TEXT("tx_menubook_journal"), 460, 350, 64, 32, [Self]()
	{
		if (TSharedPtr<FMwUiJournalWindow> W = Self.Pin()) { W->NotifyJournal(); }
	});
	AddButton(TEXT("TopicsBTN"), TEXT("tx_menubook_topics"), 20, 265, 56, 32, [Self]()
	{
		if (TSharedPtr<FMwUiJournalWindow> W = Self.Pin()) { W->NotifyTopics(); }
	});
	AddButton(TEXT("QuestsBTN"), TEXT("tx_menubook_quests"), 130, 265, 56, 32, [Self]()
	{
		if (TSharedPtr<FMwUiJournalWindow> W = Self.Pin()) { W->NotifyQuests(); }
	});
	AddButton(TEXT("CancelBTN"), TEXT("tx_menubook_cancel"), 92, 290, 56, 32, [Self]()
	{
		if (TSharedPtr<FMwUiJournalWindow> W = Self.Pin()) { W->NotifyCancel(); }
	});
	AddButton(TEXT("ShowAllBTN"), TEXT("tx_menubook_quests_all"), 83, 15, 72, 32, [Self]()
	{
		if (TSharedPtr<FMwUiJournalWindow> W = Self.Pin()) { W->NotifyShowAll(); }
	});
	AddButton(TEXT("ShowActiveBTN"), TEXT("tx_menubook_quests_active"), 76, 15, 96, 32, [Self]()
	{
		if (TSharedPtr<FMwUiJournalWindow> W = Self.Pin()) { W->NotifyShowActive(); }
	});

	/* OptionsOverlay (openmw_journal.layout:71-118): one ImageBox of tx_menubook_bookmark at 293,0 386x350, and
	   every widget of the bookmark is placed inside it - so the slot of the overlay is what setBookMode and
	   setOptionsMode show and hide (journalwindow.cpp:278-317), the bookmark and its buttons together. Their boxes
	   below are the numbers of the layout, counted from the corner of the bookmark. */
	const TSharedRef<SOverlay> BookmarkOverlay = SNew(SOverlay)
		+ SOverlay::Slot()[ AddPictureSlot(Bookmark, 0, 0).ToSharedRef() ]
		+ SOverlay::Slot()[ (IndexLeftSlot = AddSlot(LeftIndex.ToSharedRef(), 20, 10, 92, 260)).ToSharedRef() ]
		+ SOverlay::Slot()[ (IndexRightSlot = AddSlot(RightIndex.ToSharedRef(), 130, 10, 92, 260)).ToSharedRef() ]
		+ SOverlay::Slot()[ (TopicsListSlot = AddSlot(TopicsList.ToSharedRef(), 8, 40, 226, 212)).ToSharedRef() ]
		+ SOverlay::Slot()[ (QuestsListSlot = AddSlot(QuestsList.ToSharedRef(), 8, 40, 226, 212)).ToSharedRef() ]
		+ SOverlay::Slot()[ (ShowActiveSlot = *ButtonSlots.Find(TEXT("ShowActiveBTN"))).ToSharedRef() ]
		+ SOverlay::Slot()[ (ShowAllSlot = *ButtonSlots.Find(TEXT("ShowAllBTN"))).ToSharedRef() ]
		+ SOverlay::Slot()[ ButtonSlots.Find(TEXT("TopicsBTN"))->ToSharedRef() ]
		+ SOverlay::Slot()[ ButtonSlots.Find(TEXT("QuestsBTN"))->ToSharedRef() ]
		+ SOverlay::Slot()[ ButtonSlots.Find(TEXT("CancelBTN"))->ToSharedRef() ];

	// The order of the slots is the order of the layout: the book, its pages, the buttons, then the overlay.
	const TSharedRef<SOverlay> RootOverlay = SNew(SOverlay)
		+ SOverlay::Slot()[ AddPictureSlot(Book, -70, 0).ToSharedRef() ]
		+ SOverlay::Slot()[ AddSlot(LeftPage.ToSharedRef(), 30, 22, 240, 320).ToSharedRef() ]
		+ SOverlay::Slot()[ AddSlot(RightPage.ToSharedRef(), 295, 22, 240, 320).ToSharedRef() ]
		+ SOverlay::Slot()[ (PageOneSlot = AddSlot(PageOneNum.ToSharedRef(), 150, 350, 32, 16)).ToSharedRef() ]
		+ SOverlay::Slot()[ (PageTwoSlot = AddSlot(PageTwoNum.ToSharedRef(), 410, 350, 32, 16)).ToSharedRef() ]
		+ SOverlay::Slot()[ ButtonSlots.Find(TEXT("OptionsBTN"))->ToSharedRef() ]
		+ SOverlay::Slot()[ ButtonSlots.Find(TEXT("PrevPageBTN"))->ToSharedRef() ]
		+ SOverlay::Slot()[ ButtonSlots.Find(TEXT("NextPageBTN"))->ToSharedRef() ]
		+ SOverlay::Slot()[ ButtonSlots.Find(TEXT("CloseBTN"))->ToSharedRef() ]
		+ SOverlay::Slot()[ ButtonSlots.Find(TEXT("JournalBTN"))->ToSharedRef() ]
		+ SOverlay::Slot()[ (OverlaySlot = AddSlot(BookmarkOverlay, 293, 0, 386, 350)).ToSharedRef() ];

	// The same reason as AddSlot: the boxes of the layout are not hit targets of their own.
	RootOverlay->SetVisibility(EVisibility::SelfHitTestInvisible);
	BookmarkOverlay->SetVisibility(EVisibility::SelfHitTestInvisible);
	Root = SNew(SBox).WidthOverride(WindowWidth).HeightOverride(WindowHeight)[ RootOverlay ];
	Root->SetVisibility(EVisibility::SelfHitTestInvisible);
	/* The window is the clip of its pictures (openmw_journal.layout: JImage and OptionsOverlay stick out of it and
	   MyGUI cuts them at the border of the window). ClipToBounds, not ClipToBoundsAlways: the box of Root is the box
	   of the window, and its clip still meets the clip of whatever the window is drawn in. Everything else of the
	   layout is inside the box, so nothing else is cut. */
	Root->SetClipping(EWidgetClipping::ClipToBounds);
}

FString FMwUiJournalWindow::PictureGeometryDebug() const
{
	return FString::Printf(TEXT("JImage[%s] OptionsOverlay[%s]"),
		BookImage.IsValid() ? *BookImage->GeometryDebug() : TEXT("none"),
		BookmarkImage.IsValid() ? *BookmarkImage->GeometryDebug() : TEXT("none"));
}

bool FMwUiJournalWindow::PictureSizes(FVector2D& OutBook, FVector2D& OutBookmark) const
{
	if (!BookImage.IsValid() || !BookmarkImage.IsValid())
	{
		return false;
	}
	OutBook = BookImage->ArrangedSize();
	OutBookmark = BookmarkImage->ArrangedSize();
	return true;
}

bool FMwUiJournalWindow::Open()
{
	if (IsOpen())
	{
		return true;
	}
	if (Owner == nullptr || !Owner->EnsureRoot())
	{
		UE_LOG(LogMw, Warning, TEXT("mw journal: no viewport to open the book on"));
		return false;
	}
	Theme = Owner->ThemeShared();
	Build();
	if (!Root.IsValid())
	{
		return false;
	}
	FMwUiWindowDesc Desc;
	Desc.Title = FText::GetEmpty();
	Desc.Content = Root;
	Desc.Size = FVector2D(WindowWidth, WindowHeight);
	Desc.bModal = true;
	/* The book IS the window (openmw_journal.layout: the Window has skin "", and JImage of tx_menubook fills it),
	   so no MW_Window frame, no head block and no client offset go around it; and it has no caption to drag. */
	Desc.bFramed = false;
	Desc.bDraggable = false;
	// The J key of the pawn opens the book; while the book is open the input mode is UIOnly and the pawn gets no
	// key at all, so the window answers J itself and closes (the journal mode of OpenMW leaves on the same key).
	TWeakPtr<FMwUiJournalWindow> Self = AsShared();
	Desc.OnKey = [Self](const FKeyEvent& Event)
	{
		TSharedPtr<FMwUiJournalWindow> W = Self.Pin();
		if (!W.IsValid() || Event.IsRepeat())
		{
			return FReply::Unhandled();
		}
		if (Event.GetKey() == EKeys::J)
		{
			W->NotifyClose();
			return FReply::Handled();
		}
		return FReply::Unhandled();
	};
	Window = Owner->OpenWindow(Desc);
	if (!Window.IsValid())
	{
		return false;
	}
	bOpened = true;
	// onOpen (journalwindow.cpp:236-256): the journal book, fast-forwarded to its last page.
	States.Reset();
	SetBookMode();
	PushBook(MakeJournalBook(), 0);
	if (States.Num() > 0 && States.Last().Book.IsValid())
	{
		int32& Page = States.Last().Page;
		Page = States.Last().Book->PageCount() - 1;
		if (Page % 2)
		{
			--Page;
		}
		UpdateShowingPages();
	}
	UE_LOG(LogMw, Display, TEXT("mw journal: the book is open, %d pages, showing page %d"),
			 States.Num() > 0 && States.Last().Book.IsValid() ? States.Last().Book->PageCount() : 0, Page());
	return true;
}

void FMwUiJournalWindow::Close()
{
	if (Owner != nullptr && Window.IsValid())
	{
		Owner->CloseWindow(Window);
	}
	Window.Reset();
	States.Reset();
	IndexBook.Reset();
	bOpened = false;
}

// ------------------------------------------------------------------ what a test reads back

int32 FMwUiJournalWindow::Page() const
{
	return States.Num() > 0 ? States.Last().Page : 0;
}

int32 FMwUiJournalWindow::PageCount() const
{
	return States.Num() > 0 && States.Last().Book.IsValid() ? States.Last().Book->PageCount() : 0;
}

FString FMwUiJournalWindow::LeftPageText() const { return LeftPage.IsValid() ? LeftPage->PageText() : FString(); }
FString FMwUiJournalWindow::RightPageText() const { return RightPage.IsValid() ? RightPage->PageText() : FString(); }

int32 FMwUiJournalWindow::LinkCount() const
{
	return (LeftPage.IsValid() ? LeftPage->LinkCount() : 0) + (RightPage.IsValid() ? RightPage->LinkCount() : 0);
}

FString FMwUiJournalWindow::LinkTopic(int32 Index) const
{
	const int32 Left = LeftPage.IsValid() ? LeftPage->LinkCount() : 0;
	if (Index < Left)
	{
		return LeftPage->LinkTopic(Index);
	}
	return RightPage.IsValid() ? RightPage->LinkTopic(Index - Left) : FString();
}

bool FMwUiJournalWindow::LinkCenter(int32 Index, FVector2D& OutCenter) const
{
	const int32 Left = LeftPage.IsValid() ? LeftPage->LinkCount() : 0;
	if (Index < Left)
	{
		return LeftPage->LinkCenter(Index, OutCenter);
	}
	return RightPage.IsValid() ? RightPage->LinkCenter(Index - Left, OutCenter) : false;
}

int32 FMwUiJournalWindow::IndexLinkCount() const
{
	return (LeftIndex.IsValid() ? LeftIndex->LinkCount() : 0) + (RightIndex.IsValid() ? RightIndex->LinkCount() : 0);
}

bool FMwUiJournalWindow::IndexLinkCenter(int32 Index, FVector2D& OutCenter) const
{
	const int32 Left = LeftIndex.IsValid() ? LeftIndex->LinkCount() : 0;
	if (Index < Left)
	{
		return LeftIndex->LinkCenter(Index, OutCenter);
	}
	return RightIndex.IsValid() ? RightIndex->LinkCenter(Index - Left, OutCenter) : false;
}

int32 FMwUiJournalWindow::TopicRowCount() const { return TopicsList.IsValid() ? TopicsList->NumItems() : 0; }
FString FMwUiJournalWindow::TopicRow(int32 Index) const
{
	if (!TopicNames.IsValidIndex(Index))
	{
		return FString();
	}
	return *TopicNames[Index];
}
FString FMwUiJournalWindow::TopicListDebug() const
{
	if (!TopicsList.IsValid())
	{
		return FString(TEXT("no list"));
	}
	const FGeometry G = TopicsList->GetTickSpaceGeometry();
	auto VisName = [](EVisibility V)
	{
		if (V == EVisibility::Visible) { return TEXT("visible"); }
		if (V == EVisibility::SelfHitTestInvisible) { return TEXT("self_invisible"); }
		if (V == EVisibility::HitTestInvisible) { return TEXT("invisible"); }
		if (V == EVisibility::Collapsed) { return TEXT("collapsed"); }
		return TEXT("hidden");
	};
	return FString::Printf(TEXT("list vis=%s rows=%d fit=%d first=%d geom=%.0f,%.0f %.0fx%.0f slot vis=%s"),
		VisName(TopicsList->GetVisibility()), TopicsList->NumItems(), TopicsList->VisibleRows(),
		TopicsList->FirstVisible(), G.GetAbsolutePosition().X, G.GetAbsolutePosition().Y, G.Size.X, G.Size.Y,
		TopicsListSlot.IsValid() ? VisName(TopicsListSlot->GetVisibility()) : TEXT("none"));
}

int32 FMwUiJournalWindow::QuestRowCount() const { return QuestsList.IsValid() ? QuestsList->NumItems() : 0; }
FString FMwUiJournalWindow::QuestRow(int32 Index) const
{
	if (!QuestNames.IsValidIndex(Index))
	{
		return FString();
	}
	return *QuestNames[Index];
}

bool FMwUiJournalWindow::ButtonCenter(const FString& Name, FVector2D& OutCenter) const
{
	const TSharedPtr<SMwBookButton>* Button = Buttons.Find(Name);
	if (Button == nullptr || !Button->IsValid() || !FSlateApplication::IsInitialized())
	{
		return false;
	}
	const FGeometry Geometry = (*Button)->GetTickSpaceGeometry();
	OutCenter = Geometry.LocalToAbsolute(Geometry.GetLocalSize() * 0.5);
	return true;
}

bool FMwUiJournalWindow::TopicRowCenter(int32 Index, FVector2D& OutCenter) const
{
	return TopicsList.IsValid() && TopicsList->RowCenter(Index, OutCenter);
}



