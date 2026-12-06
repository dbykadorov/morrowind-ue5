// The journal book of runtime step 27 portion 3: the window of vendor/OpenMW-src/apps/gui/journalwindow.cpp and
// its layout mygui/openmw_journal.layout, drawn with the textures of Morrowind.bsa and the pages of
// Data/MwBookTypesetter.h.
//
// The layout (openmw_journal.layout): a 565x390 window with no frame of its own - the book itself is the ImageBox
// "JImage", tx_menubook at -70,0 sized 705x390 - two MW_BookPage widgets 240x320 at 30,22 and 295,22, the page
// numbers at 150,350 and 410,350, and under them the buttons PrevPageBTN 205,350 48x32, NextPageBTN 300,350,
// CloseBTN / JournalBTN at 460,350 and OptionsBTN 40,350 64x32. The "OptionsOverlay" is tx_menubook_bookmark at
// 293,0 386x350 and holds the three topic-index columns (92x260 at 20/75/130,10), the TopicsList and QuestsList
// widgets (8,40 226x212), TopicsBTN 20,265, QuestsBTN 130,265, CancelBTN 92,290 and the two quest-mode buttons
// ShowActiveBTN 76,15 96x32 and ShowAllBTN 83,15 72x32.
//
// The behaviour is JournalWindowImpl (journalwindow.cpp): a stack of (book, page) states, two pages shown at a
// time, Prev/Next by two, a topic link pushing the topic's book, the Options button showing the A-Z index, a
// letter showing the list of its topics, a name in that list pushing its topic book, the Quests button showing the
// quest list with active/all, Cancel leaving the overlay, the Journal button popping back, and the journal opening
// on its last page (onOpen, :236-256: `page = pageCount()-1; if (page%2) --page`).
#pragma once

#include "CoreMinimal.h"
#include "Data/MwBookTypesetter.h"
#include "Input/Reply.h"
#include "Styling/SlateBrush.h"
#include "Templates/SharedPointer.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SLeafWidget.h"

class FMwUiTheme;
class SMwText;
class SMwTopicList;
class SMwWindow;
class SBox;
class SConstraintCanvas;
class SOverlay;
class UTexture2D;
class UMwUiSubsystem;
class UMwWorldState;
struct FMwBitmapFont;
struct FMwContent;
namespace MwDialogue { struct FStore; }

// The ink of the book. journalbooks.cpp makes the two styles of every book: createStyle("", Colour(0.60,0,0)) for
// the header and createStyle("", Colour::Black) for the body; a topic link is createHotStyle with
// textColours.journalLink / journalLinkOver (AddSpan, :34-38) and a letter of the index journalTopic /
// journalTopicOver (:243-245). Those colours are FontColor_color_journal_* of config/fallback.cfg.
struct FMwJournalColours
{
	FLinearColor Header = FLinearColor(0.6f, 0.0f, 0.0f);
	FLinearColor Body = FLinearColor::Black;
	FLinearColor Link = FLinearColor(37 / 255.f, 49 / 255.f, 112 / 255.f);
	FLinearColor LinkHover = FLinearColor(58 / 255.f, 77 / 255.f, 175 / 255.f);
	FLinearColor Topic = FLinearColor::Black;
	FLinearColor TopicHover = FLinearColor(58 / 255.f, 77 / 255.f, 175 / 255.f);
};

// One piece of the layout that is only a picture: MyGUI's ImageBox with ImageTexture (the book, the bookmark).
// Such a picture keeps the size and the place openmw_journal.layout gives it - JImage is 705x390 at -70,0, wider
// than the window - and what falls outside the window is clipped, as MyGUI clips it. It is therefore placed by
// FMwUiJournalWindow::AddPictureSlot, not by AddSlot, whose SBox would clamp it to the room it has.
class SMwBookImage : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SMwBookImage) {}
		SLATE_ARGUMENT(TSharedPtr<const FMwUiTheme>, Theme)
		SLATE_ARGUMENT(FString, Texture)
		// The name of the widget in the layout, for the log of its box (JImage, OptionsOverlay).
		SLATE_ARGUMENT(FString, LayoutName)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	// The box the widget was arranged in - its size and place before the clip of the window is applied. Empty
	// before the first paint.
	FString GeometryDebug() const;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override { return Size; }
	void SetSize2D(FVector2D InSize) { Size = InSize; Invalidate(EInvalidateWidgetReason::Layout); }
	// The size it was arranged at - the box of the layout, not the part of it the window clips away.
	FVector2D ArrangedSize() const { return GetCachedGeometry().Size; }

private:
	TSharedPtr<const FMwUiTheme> Theme;
	FString TextureName;
	FString LayoutName;
	FVector2D Size = FVector2D::ZeroVector;
};

/* One page of the book: the runs of one page of a typeset book, drawn glyph by glyph in the face of the interface
   (BookPage::draw of bookpage.cpp walks visitRuns and writes every run at its place). A run that carries a topic
   is a link: it takes the link colour and a click on its box asks that topic. */
class SMwBookPage : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SMwBookPage) {}
		SLATE_ARGUMENT(TSharedPtr<const FMwUiTheme>, Theme)
		SLATE_ARGUMENT(FMwJournalColours, Colours)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	// showPage (bookpage.cpp): null or a page index past the end shows nothing.
	void ShowPage(const TSharedPtr<MwBook::FBook>& BookIn, int32 PageIndex);
	// The box of the page in the units of the interface (240x320 for a book page, 92x260 for an index column).
	void SetSize2D(FVector2D InSize) { Size = InSize; Invalidate(EInvalidateWidgetReason::Layout); }
	void SetColours(const FMwJournalColours& InColours) { Colours = InColours; Invalidate(EInvalidateWidgetReason::Paint); }

	int32 LinkCount() const { return Links.Num(); }
	FString LinkTopic(int32 Index) const;
	// The box of one link in the pixels of this widget: x, y, w, h.
	FVector4 LinkRect(int32 Index) const;
	// The centre of one link in the screen pixels of the Slate window (the point a real click goes to).
	bool LinkCenter(int32 Index, FVector2D& OutCenter) const;
	int32 HitLink(const FVector2D& Local) const;
	// What a test reads back: the text of the page, line by line joined.
	FString PageText() const;

	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override { return Size; }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override;
	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual void OnMouseLeave(const FPointerEvent& Event) override;
	virtual FReply OnMouseWheel(const FGeometry& Geometry, const FPointerEvent& Event) override;

	// adviseLinkClicked and eventMouseWheel of the two BookPage widgets (journalwindow.cpp:120-131): the window
	// answers them, the page only knows the box of the link.
	void SetOnLinkClicked(TFunction<void(const FString&)> InHandler) { OnLinkClicked = MoveTemp(InHandler); }
	void SetOnWheel(TFunction<void(int32)> InHandler) { OnWheel = MoveTemp(InHandler); }

private:
	struct FLinkBox
	{
		FVector4 Rect = FVector4(0, 0, 0, 0);
		FString Topic;
		int32 Span = 0;
	};

	TSharedPtr<const FMwUiTheme> Theme;
	FMwJournalColours Colours;
	TSharedPtr<MwBook::FBook> Book;
	int32 Page = INDEX_NONE;
	TArray<FLinkBox> Links;
	FVector2D Size = FVector2D::ZeroVector;
	int32 HoveredSpan = INDEX_NONE;
	TFunction<void(const FString&)> OnLinkClicked;
	TFunction<void(int32)> OnWheel;
	friend class FMwUiJournalWindow;
};

// An ImageButton of the layout: the same picture in three states (ImageNormal / ImageHighlighted / ImagePushed),
// drawn into the box the layout gives it.
class SMwBookButton : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SMwBookButton) {}
		SLATE_ARGUMENT(TSharedPtr<const FMwUiTheme>, Theme)
		SLATE_ARGUMENT(FString, Idle)
		SLATE_ARGUMENT(FString, Over)
		SLATE_ARGUMENT(FString, Pressed)
		SLATE_EVENT(FSimpleDelegate, OnClicked)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	void SetVisible2D(bool bInVisible) { SetVisibility(bInVisible ? EVisibility::Visible : EVisibility::Hidden); }
	bool IsVisible2D() const { return GetVisibility() == EVisibility::Visible; }

	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override { return Size; }
	void SetSize2D(FVector2D InSize) { Size = InSize; Invalidate(EInvalidateWidgetReason::Layout); }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override;
	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual void OnMouseLeave(const FPointerEvent& Event) override;

private:
	TSharedPtr<const FMwUiTheme> Theme;
	FString IdleName;
	FString OverName;
	FString PressedName;
	FSimpleDelegate OnClicked;
	FVector2D Size = FVector2D::ZeroVector;
	bool bHovered = false;
	bool bPressed = false;
};

// The window itself. Like FMwUiDialogueWindow it is held by UMwUiSubsystem and owns the SMwWindow of the stack.
class FMwUiJournalWindow : public TSharedFromThis<FMwUiJournalWindow>
{
public:
	explicit FMwUiJournalWindow(UMwUiSubsystem* InOwner);
	~FMwUiJournalWindow();

	bool Open();
	void Close();
	bool IsOpen() const;

	// The buttons of the layout.
	void NextPage();
	void PrevPage();
	void NotifyOptions();
	void NotifyTopics();
	void NotifyQuests();
	void NotifyShowAll();
	void NotifyShowActive();
	void NotifyCancel();
	void NotifyClose();
	void NotifyJournal();
	// notifyTopicClicked / notifyTopicSelected / notifyQuestClicked.
	void OpenTopic(const FString& TopicId);
	void OpenQuest(const FString& QuestName);
	// notifyIndexLinkClicked: a letter of the index.
	void OpenLetter(TCHAR Letter);

	int32 Page() const;
	int32 PageCount() const;
	int32 StateDepth() const { return States.Num(); }
	bool OptionsMode() const { return bOptions; }
	bool QuestMode() const { return bQuests; }
	bool AllQuestsMode() const { return bAllQuests; }
	bool TopicsMode() const { return bTopics; }
	FString LeftPageText() const;
	FString RightPageText() const;
	int32 TopicRowCount() const;
	FString TopicRow(int32 Index) const;
	// What a failing test prints about the list of the letter: its place, its visibility, how many rows fit.
	FString TopicListDebug() const;
	int32 QuestRowCount() const;
	FString QuestRow(int32 Index) const;
	// The links of the two pages shown, in the order left then right.
	int32 LinkCount() const;
	FString LinkTopic(int32 Index) const;
	bool LinkCenter(int32 Index, FVector2D& OutCenter) const;
	// The two index columns of the overlay, the same three ways (the letters of createLatinJournalIndex).
	int32 IndexLinkCount() const;
	bool IndexLinkCenter(int32 Index, FVector2D& OutCenter) const;
	// The centre of one button of the window, in the screen pixels of its Slate window.
	bool ButtonCenter(const FString& Name, FVector2D& OutCenter) const;
	bool TopicRowCenter(int32 Index, FVector2D& OutCenter) const;
	// The box of the two pictures of the layout (JImage, OptionsOverlay) as they were arranged, before the clip of
	// the window: what a frame check compares with the pixels of the book.
	FString PictureGeometryDebug() const;
	// The arranged size of the two pictures: the book (JImage, 705x390) and the bookmark (OptionsOverlay, 386x350).
	bool PictureSizes(FVector2D& OutBook, FVector2D& OutBookmark) const;
	TSharedPtr<SMwWindow> Widget() const { return Window; }

private:
	void Build();
	void Refresh();
	// The books of journalbooks.cpp.
	TSharedPtr<MwBook::FBook> MakeJournalBook();
	TSharedPtr<MwBook::FBook> MakeTopicBook(const FString& TopicId);
	TSharedPtr<MwBook::FBook> MakeQuestBook(const FString& QuestName);
	TSharedPtr<MwBook::FBook> MakeIndexBook();
	void PushBook(const TSharedPtr<MwBook::FBook>& NewBook, int32 Page);
	void ReplaceBook(const TSharedPtr<MwBook::FBook>& NewBook, int32 Page);
	void PopBook();
	void UpdateShowingPages();
	void UpdateCloseJournalButton();
	void SetBookMode();
	void SetOptionsMode();
	void SetLetterList(TCHAR Letter);
	const FMwContent* Content() const;
	UMwWorldState* WorldState() const;
	const MwDialogue::FStore* Store() const;
	// A slot of the overlay: the box that places one widget of the layout.
	TSharedPtr<SBox> AddSlot(const TSharedRef<SWidget>& Content, float X, float Y, float W, float H);
	// A slot for a picture that may be bigger than the window: an SConstraintCanvas, which arranges its child at the
	// size the child wants and does not clamp it to the room it has (unlike SBox). The child keeps the box of the
	// layout; the clip of the window cuts what falls outside it.
	TSharedPtr<SConstraintCanvas> AddPictureSlot(const TSharedRef<SWidget>& Content, float X, float Y);
	TSharedPtr<SMwBookButton> AddButton(const FString& Name, const FString& Base, float X, float Y, float W, float H,
									   TFunction<void()> Handler);

	UMwUiSubsystem* Owner = nullptr;
	TSharedPtr<SMwWindow> Window;
	// The widget tree of Build(): the SBox of the layout size with the SOverlay of every slot in it.
	TSharedPtr<SBox> Root;
	// The two pictures of the layout, kept so a frame check can read their arranged box back.
	TSharedPtr<SMwBookImage> BookImage;
	TSharedPtr<SMwBookImage> BookmarkImage;
	TSharedPtr<const FMwUiTheme> Theme;
	FMwJournalColours Colours;
	// The state of JournalWindowImpl: the stack of (book, page), the index book, and the four mode flags.
	struct FState
	{
		TSharedPtr<MwBook::FBook> Book;
		int32 Page = 0;
	};
	TArray<FState> States;
	TSharedPtr<MwBook::FBook> IndexBook;
	bool bQuests = false;
	bool bAllQuests = false;
	bool bOptions = false;
	bool bTopics = false;
	FString Letter;

	TSharedPtr<SMwBookPage> LeftPage;
	TSharedPtr<SMwBookPage> RightPage;
	TSharedPtr<SMwBookPage> LeftIndex;
	TSharedPtr<SMwBookPage> RightIndex;
	TSharedPtr<SMwTopicList> TopicsList;
	TSharedPtr<SMwTopicList> QuestsList;
	// The names the two lists show, kept so a test can read a row back (SMwList keeps its items private).
	TArray<TSharedPtr<FString>> TopicNames;
	TArray<TSharedPtr<FString>> QuestNames;
	TSharedPtr<SMwText> PageOneNum;
	TSharedPtr<SMwText> PageTwoNum;
	TSharedPtr<SBox> OverlaySlot;
	TSharedPtr<SBox> IndexLeftSlot;
	TSharedPtr<SBox> IndexRightSlot;
	TSharedPtr<SBox> TopicsListSlot;
	TSharedPtr<SBox> QuestsListSlot;
	TSharedPtr<SBox> ShowAllSlot;
	TSharedPtr<SBox> ShowActiveSlot;
	TSharedPtr<SBox> PageOneSlot;
	TSharedPtr<SBox> PageTwoSlot;
	TMap<FString, TSharedPtr<SMwBookButton>> Buttons;
	TMap<FString, TSharedPtr<SBox>> ButtonSlots;
	// The journal of the last Refresh, so the pages are typeset again only when it changed.
	int32 LastEntryCount = -1;
	int32 LastTopicCount = -1;
	bool bOpened = false;

public:
	// The size of the window in the units of the interface (openmw_journal.layout, "_Main").
	static constexpr float WindowWidth = 565.0f;
	static constexpr float WindowHeight = 390.0f;
};
