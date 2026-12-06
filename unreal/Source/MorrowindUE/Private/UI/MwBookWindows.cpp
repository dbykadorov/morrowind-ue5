/* Runtime step 42: the book and the scroll windows of UMwUiSubsystem (mwgui_bookwindow.cpp + openmw_book.layout,
   mwgui_scrollwindow.cpp + openmw_scroll.layout). The text is Data/MwBookText (the BookTextParser of formatting.cpp)
   laid out by Data/MwBookTypesetter and drawn by the page widget of the journal (UI/MwJournalWindow.h). Opening a
   book reads it (mwclass_book ActionRead): a skill book raises its skill once, UMwWorldState::ReadBook. */

#include "UI/MwUiSubsystem.h"

#include "Data/MwBookText.h"
#include "Data/MwBookTypesetter.h"
#include "Data/MwGrowth.h"
#include "Game/MwGameInstance.h"
#include "MwLog.h"
#include "UI/MwJournalWindow.h"
#include "UI/MwUiTheme.h"
#include "UI/MwUiWindow.h"
#include "UI/SMwText.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SConstraintCanvas.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SOverlay.h"
#include "World/MwWorldState.h"

namespace
{
	// The box of a widget of the layout, the same rule as FMwUiJournalWindow::AddSlot.
	TSharedRef<SBox> LayoutSlot(const TSharedRef<SWidget>& Content, float X, float Y, float W, float H)
	{
		const TSharedRef<SBox> Box = SNew(SBox).WidthOverride(W).HeightOverride(H).Padding(FMargin(X, Y, 0.f, 0.f))
			.HAlign(HAlign_Left).VAlign(VAlign_Top)
			[
				SNew(SBox).WidthOverride(W).HeightOverride(H)[ Content ]
			];
		Box->SetVisibility(EVisibility::SelfHitTestInvisible);
		return Box;
	}

	// A picture bigger than the room it stands in (FMwUiJournalWindow::AddPictureSlot).
	TSharedRef<SConstraintCanvas> PictureSlot(const TSharedRef<SWidget>& Content, float X, float Y)
	{
		const TSharedRef<SConstraintCanvas> Canvas = SNew(SConstraintCanvas)
			+ SConstraintCanvas::Slot().Anchors(FAnchors(0.f, 0.f)).Alignment(FVector2D::ZeroVector).AutoSize(true)
			.Offset(FMargin(X, Y, 0.f, 0.f))[ Content ];
		Canvas->SetVisibility(EVisibility::SelfHitTestInvisible);
		return Canvas;
	}

	TSharedRef<SMwBookButton> ImageButton(const TSharedPtr<const FMwUiTheme>& Theme, const FString& Base, float W, float H,
		TFunction<void()> OnClick)
	{
		const TSharedRef<SMwBookButton> Button = SNew(SMwBookButton).Theme(Theme)
			.Idle(Base + TEXT("_idle")).Over(Base + TEXT("_over")).Pressed(Base + TEXT("_pressed"))
			.OnClicked(FSimpleDelegate::CreateLambda([OnClick]() { if (OnClick) { OnClick(); } }));
		Button->SetSize2D(FVector2D(W, H));
		return Button;
	}
}

bool UMwUiSubsystem::OpenBookWindow(const FString& BookId, TFunction<void()> OnTake)
{
	if (BookWindow.IsValid() && !IsWindowOpen(BookWindow))
	{
		CloseBookWindow();
	}
	UMwGameInstance* Instance = Cast<UMwGameInstance>(GetGameInstance());
	UMwWorldState* State = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMwWorldState>() : nullptr;
	if (Instance == nullptr || State == nullptr || !Instance->Content.IsValid() || BookWindow.IsValid() || !EnsureRoot())
	{
		return false;
	}
	const FMwContent& Content = *Instance->Content;
	const FMwEsmItem* Book = Content.Items.Find(BookId.ToLower());
	if (Book == nullptr || Book->Record != TEXT("BOOK"))
	{
		return false;
	}
	Theme();
	const TSharedPtr<FMwUiTheme> T = ThemePtr;
	const FMwBitmapFont* Face = T->Face();
	if (Face == nullptr)
	{
		return false;
	}

	// ActionRead: a skill book raises its skill the first time it is opened.
	int32 Skill = -1;
	bool bReady = false;
	if (State->ReadBook(Content, BookId, Skill, bReady))
	{
		ShowMessage(MwGrowth::SkillRaisedMessage(Content, Skill, State->PlayerStats(&Content).Skills[Skill].Base, true));
	}
	if (bReady)
	{
		ShowMessage(MwGrowth::LevelUpReadyMessage(Content));
	}

	bBookScroll = Book->IsScroll != 0;
	BookTake = MoveTemp(OnTake);
	BookPageIndex = 0;
	// fixDefinesBook (interpretercontext.cpp): the names of the player the letters use; the rest of its defines
	// are not ported.
	FString Text = Book->Text;
	const FMwPlayer& Player = State->Player();
	const FMwEsmRace* Race = Content.Races.Find(Player.Race.ToLower());
	const FMwEsmClass* Class = Content.Classes.Find(Player.Class.ToLower());
	Text = Text.Replace(TEXT("%PCName"), *Player.Name, ESearchCase::IgnoreCase)
		.Replace(TEXT("%PCRace"), Race ? *Race->Name : *Player.Race, ESearchCase::IgnoreCase)
		.Replace(TEXT("%PCClass"), Class ? *Class->Name : *Player.Class, ESearchCase::IgnoreCase);
	const MwJournal::FView View = MwBookText::Sections(MwBookText::Parse(Text));
	FMwJournalColours Colours;
	FMwUiWindowDesc Desc;
	Desc.Title = FText::GetEmpty();
	Desc.bModal = true;
	Desc.bFramed = false;
	Desc.bDraggable = false;
	Desc.OnKey = [this](const FKeyEvent& Key)
	{
		if (Key.GetKey() == EKeys::Escape)
		{
			CloseBookWindow();
			return FReply::Handled();
		}
		if (!bBookScroll && (Key.GetKey() == EKeys::Left || Key.GetKey() == EKeys::Right))
		{
			BookTurn(Key.GetKey() == EKeys::Left ? -2 : 2);
			return FReply::Handled();
		}
		return FReply::Unhandled();
	};

	const TSharedRef<SOverlay> Page = SNew(SOverlay);
	Page->SetVisibility(EVisibility::SelfHitTestInvisible);
	if (bBookScroll)
	{
		// openmw_scroll.layout: scroll.dds over the window, TextView 410x235 at 60,84 scrolling a page 410 wide.
		BookData = MakeShared<MwBook::FBook>(MwBook::Typeset(*Face, View, 390, 100000));
		int32 Height = 16;
		if (BookData->Pages.Num() > 0 && BookData->Pages[0].Lines.Num() > 0)
		{
			Height = BookData->Pages[0].Lines.Last().Bottom + 4;
		}
		SAssignNew(BookLeft, SMwBookPage).Theme(T).Colours(Colours);
		BookLeft->SetSize2D(FVector2D(390.0, Height));
		BookLeft->ShowPage(BookData, 0);
		BookRight.Reset();
		const TSharedRef<SMwBookImage> Picture = SNew(SMwBookImage).Theme(T).Texture(TEXT("scroll")).LayoutName(TEXT("ScrollImage"));
		Picture->SetSize2D(FVector2D(512.0, 372.0));
		Page->AddSlot()[ PictureSlot(Picture, 0.f, 0.f) ];
		Page->AddSlot()[ LayoutSlot(SNew(SScrollBox) + SScrollBox::Slot()[ BookLeft.ToSharedRef() ], 60.f, 84.f, 410.f, 235.f) ];
		if (BookTake)
		{
			Page->AddSlot()[ LayoutSlot(ImageButton(T, TEXT("tx_menubook_take"), 128.f, 32.f, [this]() { BookTakeNow(); }), 12.f, 14.f, 128.f, 32.f) ];
		}
		Page->AddSlot()[ LayoutSlot(ImageButton(T, TEXT("tx_menubook_close"), 128.f, 32.f, [this]() { CloseBookWindow(); }), 415.f, 20.f, 128.f, 32.f) ];
		Desc.Size = FVector2D(512.0, 372.0);
	}
	else
	{
		// openmw_book.layout: tx_menubook 728x398 at -71,0; the pages 250x328 at 30,15 and 310,15.
		BookData = MakeShared<MwBook::FBook>(MwBook::Typeset(*Face, View, 250, 328, MwJournal::LineHeight, true));
		SAssignNew(BookLeft, SMwBookPage).Theme(T).Colours(Colours);
		SAssignNew(BookRight, SMwBookPage).Theme(T).Colours(Colours);
		BookLeft->SetSize2D(FVector2D(250.0, 328.0));
		BookRight->SetSize2D(FVector2D(250.0, 328.0));
		BookLeftNumber = T->MakeText(FText::GetEmpty(), FLinearColor::Black);
		BookRightNumber = T->MakeText(FText::GetEmpty(), FLinearColor::Black);
		const TSharedRef<SMwBookImage> Picture = SNew(SMwBookImage).Theme(T).Texture(TEXT("tx_menubook")).LayoutName(TEXT("JImage"));
		Picture->SetSize2D(FVector2D(728.0, 398.0));
		Page->AddSlot()[ PictureSlot(Picture, -71.f, 0.f) ];
		Page->AddSlot()[ LayoutSlot(BookLeft.ToSharedRef(), 30.f, 15.f, 250.f, 328.f) ];
		Page->AddSlot()[ LayoutSlot(BookRight.ToSharedRef(), 310.f, 15.f, 250.f, 328.f) ];
		Page->AddSlot()[ LayoutSlot(SNew(SBox).HAlign(HAlign_Center)[ BookLeftNumber.ToSharedRef() ], 30.f, 358.f, 250.f, 16.f) ];
		Page->AddSlot()[ LayoutSlot(SNew(SBox).HAlign(HAlign_Center)[ BookRightNumber.ToSharedRef() ], 310.f, 358.f, 250.f, 16.f) ];
		if (BookTake)
		{
			Page->AddSlot()[ LayoutSlot(ImageButton(T, TEXT("tx_menubook_take"), 64.f, 32.f, [this]() { BookTakeNow(); }), 40.f, 358.f, 64.f, 32.f) ];
		}
		Page->AddSlot()[ LayoutSlot(ImageButton(T, TEXT("tx_menubook_prev"), 48.f, 32.f, [this]() { BookTurn(-2); }), 205.f, 358.f, 48.f, 32.f) ];
		Page->AddSlot()[ LayoutSlot(ImageButton(T, TEXT("tx_menubook_next"), 48.f, 32.f, [this]() { BookTurn(2); }), 330.f, 358.f, 48.f, 32.f) ];
		Page->AddSlot()[ LayoutSlot(ImageButton(T, TEXT("tx_menubook_close"), 48.f, 32.f, [this]() { CloseBookWindow(); }), 488.f, 358.f, 48.f, 32.f) ];
		Desc.Size = FVector2D(584.0, 398.0);
	}
	const TSharedRef<SBox> Box = SNew(SBox).WidthOverride(Desc.Size.X).HeightOverride(Desc.Size.Y)[ Page ];
	Box->SetClipping(EWidgetClipping::ClipToBounds);
	Box->SetVisibility(EVisibility::SelfHitTestInvisible);
	Desc.Content = Box;
	BookWindow = OpenWindow(Desc);
	BookTurn(0);
	UE_LOG(LogMw, Display, TEXT("book: %s open (%s), %d page(s), skill %d, take %s"), *BookId,
		bBookScroll ? TEXT("scroll") : TEXT("book"), BookData->PageCount(), Skill, BookTake ? TEXT("yes") : TEXT("no"));
	return BookWindow.IsValid();
}

void UMwUiSubsystem::CloseBookWindow()
{
	if (BookWindow.IsValid())
	{
		CloseWindow(BookWindow);
	}
	BookWindow.Reset();
	BookLeft.Reset();
	BookRight.Reset();
	BookLeftNumber.Reset();
	BookRightNumber.Reset();
	BookData.Reset();
	BookTake = nullptr;
}

bool UMwUiSubsystem::BookTurn(int32 Delta)
{
	if (!BookWindow.IsValid() || !BookData.IsValid() || bBookScroll)
	{
		return false;
	}
	const int32 Pages = BookData->PageCount();
	const int32 Next = BookPageIndex + Delta;
	// bookwindow.cpp nextPage/prevPage: the pair of pages moves by two while there is a page to show.
	if (Delta != 0 && (Next < 0 || Next >= Pages))
	{
		return false;
	}
	BookPageIndex = FMath::Max(0, Next);
	BookLeft->ShowPage(BookData, BookPageIndex);
	BookRight->ShowPage(BookData, BookPageIndex + 1);
	BookLeftNumber->SetText(BookPageIndex < Pages ? FText::AsNumber(BookPageIndex + 1) : FText::GetEmpty());
	BookRightNumber->SetText(BookPageIndex + 1 < Pages ? FText::AsNumber(BookPageIndex + 2) : FText::GetEmpty());
	return true;
}

void UMwUiSubsystem::BookTakeNow()
{
	TFunction<void()> Take = MoveTemp(BookTake);
	CloseBookWindow();
	if (Take)
	{
		Take();
	}
}

FString UMwUiSubsystem::BookText() const
{
	FString Text = BookLeft.IsValid() ? BookLeft->PageText() : FString();
	if (BookRight.IsValid())
	{
		Text += TEXT(" | ") + BookRight->PageText();
	}
	return Text;
}
