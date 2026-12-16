#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Data/MwBitmapFont.h"
#include "Data/MwFallback.h"
#include "Input/Reply.h"
#include "Templates/SharedPointer.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SLeafWidget.h"
#include "UI/MwUiWidgets.h"
#include "World/MwDialogueView.h"

class FMwUiTheme;
class SHorizontalBox;
class SVerticalBox;
class SMwBar;
class SMwButton;
class SMwText;
class SMwWindow;
class UTexture2D;
class UMwUiSubsystem;

/* The dialogue window of runtime step 23 (spec 3.1 and 4 of the design): the history of the conversation on the
   left with the topics of the text as links, the name of the NPC as the title, the disposition bar, the list of
   topics on the right, the buttons of a Choice while one waits, and "Goodbye".

   The shape is openmw_dialogue_window.layout (vendor/OpenMW-src/mygui): a 588x433 MW_Window whose client area
   holds a MW_Box 381x381 at 8,8 with the history inside it, and a column 166 wide at x=398 with the disposition
   bar (18 tall), the list of topics and the Goodbye button (23 tall).

   The window decides nothing: it draws FMwDialogueView and calls IMwDialogueController (World/MwDialogueView.h),
   the contract with World/MwDialogueSession. */

/* The ink of the dialogue window. FMwUiTheme carries normal, header and active; the link colours are the
   fontcolour=link / link_over of the skins (config/fallback.cfg, the same settings the skins read), which the
   theme does not expose, so the window reads them itself. */
struct FMwDialogueColours
{
	FLinearColor Normal;     // fontcolour=normal: what the NPC said
	FLinearColor Header;     // fontcolour=header: the title of a topic the player asked
	FLinearColor Notice;     // fontcolour=notify: a line of the game
	FLinearColor Link;       // fontcolour=link: a topic in the text
	FLinearColor LinkHover;  // fontcolour=link_over
};

// The colours of the window: the theme for the two it has, the settings for the three it does not.
FMwDialogueColours MwDialogueColours(const FMwUiTheme& Theme, const FMwFallback* Settings);

// One piece of an entry: text in one colour, and the topic a click asks when it is a link.
struct FMwDialogueSpan
{
	FString Text;
	FLinearColor Color = FLinearColor::White;
	// Empty for plain text.
	FString Topic;
};

// One glyph of a styled paragraph: the rect of its slot in the atlas and the box it is painted into.
struct FMwStyledGlyph
{
	FIntRect Source = FIntRect();
	float X = 0.0f;
	float Y = 0.0f;
	float Width = 0.0f;
	float Height = 0.0f;
	int32 Line = 0;
	int32 Span = 0;
};

// A paragraph of several colours laid out in one box: the glyphs carry the span they belong to, which is what
// makes a link clickable and colours the words of the heading differently.
struct FMwStyledParagraph
{
	TArray<FMwStyledGlyph> Glyphs;
	// The colour and the topic of every span, indexed by FMwStyledGlyph::Span: what colours the words and
	// which of them a click asks.
	TArray<FLinearColor> SpanColors;
	TArray<FString> SpanTopics;
	int32 Lines = 0;
	float Width = 0.0f;
	float Height = 0.0f;
	// The space left above the paragraph (the sectionBreak(9) OpenMW's Response writes).
	float GapBefore = 0.0f;
};

/* The rules of MwLayoutText over several spans: the words of every span in order, a greedy break at spaces, a
   word wider than the box keeping a line of its own, and the same pen (advance, kerning, ascent over the
   baseline). One difference: runs of spaces collapse to one, so a link that starts after "my " does not add a
   second space. */
FMwStyledParagraph MwLayoutStyledSpans(const FMwBitmapFont& Font, TConstArrayView<FMwDialogueSpan> Spans,
	float WrapWidth, int32 Scale);

// One clickable link of the history: the box of the words of one span on one line, in the coordinates of the
// whole text (before the scroll).
struct FMwDialogueLink
{
	FVector4 Rect = FVector4(0.0, 0.0, 0.0, 0.0); // x, y, w, h
	FString Topic;
	int32 Span = 0;
};

// A topic of the history the player clicked.
DECLARE_DELEGATE_OneParam(FOnMwDialogueLink, const FString& /*Topic*/);

/* The history pane: the entries of the conversation, one paragraph each, scrolled so that the end of it is in
   view (OpenMW's DialogueWindow puts the scrollbar at range-1 for the same reason). The text is not a child
   widget per entry: the pane has to break the lines of a paragraph across the colours of its runs, and a link
   has to be hit-testable word by word. */
class SMwDialogueHistory : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SMwDialogueHistory)
		: _WrapWidth(0.0f)
		, _ViewHeight(0.0f)
		, _Scale(1)
	{}
		SLATE_ARGUMENT(TSharedPtr<const FMwUiTheme>, Theme)
		SLATE_ARGUMENT(FMwDialogueColours, Colours)
		// The box the paragraphs break to, and the height the pane has on the screen (the hint the first
		// scroll-to-end uses, before the first paint).
		SLATE_ARGUMENT(float, WrapWidth)
		SLATE_ARGUMENT(float, ViewHeight)
		SLATE_ARGUMENT(int32, Scale)
		// A click on a link: the topic id it carries.
		SLATE_EVENT(FOnMwDialogueLink, OnLinkClicked)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void SetColours(const FMwDialogueColours& InColours);
	// Lays the entries out again and puts the end of the text in view.
	void SetEntries(const TArray<FMwDialogueEntry>& Entries);
	// While a Choice waits its links take no click (the topics and the links go grey with it).
	void SetLinksActive(bool bInActive) { bLinksActive = bInActive; Invalidate(EInvalidateWidgetReason::Paint); }
	bool LinksActive() const { return bLinksActive; }

	void ScrollToEnd();
	void SetScrollOffset(float InOffset);
	// What a test and the log of a dev command read back.
	float ContentHeight() const { return ContentHeightPx; }
	float ScrollOffset() const { return ScrollOffsetPx; }
	float ViewHeight() const { return ViewHeightPx; }
	int32 ParagraphCount() const { return Paragraphs.Num(); }
	int32 LinkCount() const { return Links.Num(); }
	FVector4 LinkRect(int32 Index) const;
	FString LinkTopic(int32 Index) const;
	// The link under a point of the pane, or INDEX_NONE.
	int32 HitLink(const FVector2D& Local) const;

	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override;
	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual void OnMouseLeave(const FPointerEvent& Event) override;
	virtual FReply OnMouseWheel(const FGeometry& Geometry, const FPointerEvent& Event) override;

private:
	// The boxes of the links, in the coordinates of the whole text.
	void RebuildLinks();
	// The top of every paragraph, in the coordinates of the whole text.
	void RebuildOffsets();
	float ClampScroll(float InOffset) const;

	TSharedPtr<const FMwUiTheme> Theme;
	FMwDialogueColours Colours;
	TArray<FMwStyledParagraph> Paragraphs;
	// The top of every paragraph, in the coordinates of the whole text.
	TArray<float> ParagraphTops;
	TArray<FMwDialogueLink> Links;
	FOnMwDialogueLink OnLinkClicked;
	float WrapWidth = 0.0f;
	int32 Scale = 1;
	// The height of the pane on the screen: the hint of the argument, then the height of the last paint.
	mutable float ViewHeightPx = 0.0f;
	mutable float ContentHeightPx = 0.0f;
	mutable float ScrollOffsetPx = 0.0f;
	// The wheel moves the pane by whole lines.
	mutable float LineHeightPx = 16.0f;
	bool bLinksActive = true;
	int32 HoveredSpan = INDEX_NONE;
};

/* The list of topics: SMwList with the click of a row taken as the question. MyGUI's MW_SimpleList is a column
   of buttons, so one click asks (MWList::eventItemSelected in OpenMW's dialogue window); SMwList only fires its
   OnActivate on Enter and on a double click, which stays as it is. */
class SMwTopicList : public SMwList
{
public:
	// The arguments of SMwList again: a Slate widget's FArguments does not inherit the ones of its parent, so
	// the subclass names what it forwards to SMwList::Construct.
	SLATE_BEGIN_ARGS(SMwTopicList)
		: _TextScale(1)
	{}
		SLATE_ARGUMENT(TSharedPtr<const FMwUiTheme>, Theme)
		SLATE_ARGUMENT(int32, TextScale)
		SLATE_EVENT(FSimpleDelegate, OnActivate)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	// The row a press landed on, or nothing when it was the scrollbar.
	void SetOnRowClicked(TFunction<void(int32)> InHandler) { OnRowClicked = MoveTemp(InHandler); }

	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;

private:
	TFunction<void(int32)> OnRowClicked;
};

/* The window itself, held by UMwUiSubsystem (OpenDialogue). The pattern is FMwUiItemWindows: the widget tree is
   built once, and Refresh writes what the controller says into it.

   A ticker watches the window the way OpenMW's DialogueWindow::onFrame does: it redraws when the view changed,
   closes the window when the conversation ended, and tells the controller Goodbye when the window went away by
   Esc - the stack closes the top window itself and UI/MwUiWindow.h has no way to hand that over. */
class FMwUiDialogueWindow
{
public:
	FMwUiDialogueWindow(UMwUiSubsystem* InOwner, TSharedRef<IMwDialogueController> InController);
	~FMwUiDialogueWindow();

	bool Open();
	void Close();
	bool IsOpen() const;
	// Draws what Controller->View() says: the history, the topics, the bar, the choice buttons.
	void Refresh();

	TSharedPtr<SMwWindow> Widget() const { return Window; }
	const TSharedPtr<IMwDialogueController>& ControllerRef() const { return Controller; }
	// The parts a test and a dev command read.
	SMwDialogueHistory* HistoryWidget() const { return History.Get(); }
	int32 TopicCount() const;
	FString TopicAt(int32 Index) const;
	int32 ChoiceCount() const { return ChoiceButtons.Num(); }
	bool bGoodbyeEnabled() const;
	bool bInChoice() const;
	/* The centre of a button of the window in the screen pixels of its Slate window: the point a real click is sent
		to (mw.talk_input_test, runtime step 23 portion 5). GetTickSpaceGeometry is the geometry the last tick laid
		out, which is what the hit test of Slate uses. False when the widget is not there or was never laid out. */
	bool GoodbyeButtonCenter(FVector2D& OutCenter) const;
	bool ChoiceButtonCenter(int32 Index, FVector2D& OutCenter) const;
	/* The centre of one row of the topic list, in the screen pixels of the Slate window: the point a real click
	   on a topic goes to (mw.ring_quest_test, runtime step 24 portion 4). */
	bool TopicButtonCenter(int32 Index, FVector2D& OutCenter) const;
	/* The generic bribe (the fixed core contract of World/MwDialogueView.h): the window offers the buttons 10,
	   100 and 1000 while View().AvailableBribeGold is >= 0, and greys one out the player cannot pay for.
	   Bribe is the click of one of those buttons - the same call the button makes - and mw.bribe of
	   World/MwDevCommands.cpp goes through it, so the smoke input and the player take one path. True when the
	   controller was called and answered that it attempted the bribe; false when the window refused (no bribe
	   offered, a Choice waits, goodbye locked, the talk ended, or the controller refused). */
	bool Bribe(int32 Gold);
	/* Asks a topic of the open conversation, the same call a topic row click makes (AskTopicRow -> AskTopic):
	   the window guards the choice and goodbye locks, then IMwDialogueController::AskTopic. mw.dialogue_ask of
	   World/MwDevCommands.cpp goes through it, so the console input and the player take one path. */
	void AskTopic(const FString& Topic);
	/* The travel service of the open conversation: the first row of View().Services whose ServiceKinds entry is
	   5 (Travel), asked through AskTopicRow - the same handler a topic row click takes, so the choice and
	   goodbye guards and CheckServiceRefused run exactly as for the player. True when the handler was invoked
	   (a valid service row, no Choice waiting, goodbye not locked); the travel window it opens (or the refusal
	   it answers) is the controller's business. mw.dialogue_travel of World/MwDevCommands.cpp goes through it. */
	bool SelectTravelService();
	// The size of the window, from openmw_dialogue_window.layout.
	static constexpr float WindowWidth = 588.0f;
	static constexpr float WindowHeight = 433.0f;
	// Runtime step 42: the end of the talk the Goodbye button makes (after a training lesson).
	void SayGoodbye() { OnGoodbye(); }

private:
	void Build();
	// A row of the list and the row Enter selects.
	void AskTopicRow(int32 Row);
	void AskSelectedTopic();
	void Choose(int32 Number);
	void OnGoodbye();
	// After an action: the view is read again, and an ended conversation closes the window.
	void AfterAction();
	// The frame watch (see the class comment).
	bool Tick(float DeltaSeconds);
	// The title of the window: the name of the NPC.
	FString Title() const;

	TWeakObjectPtr<UMwUiSubsystem> Owner;
	TSharedPtr<IMwDialogueController> Controller;
	TSharedPtr<SMwWindow> Window;
	TSharedPtr<const FMwUiTheme> Theme;
	TSharedPtr<SMwDialogueHistory> History;
	TSharedPtr<SMwTopicList> Topics;
	TSharedPtr<SMwBar> DispositionBar;
	TSharedPtr<SMwText> DispositionText;
	TSharedPtr<SMwButton> GoodbyeButton;
	/* The buttons of a Choice: a column of rows, each row a line of buttons. OpenMW's DialogueWindow sizes every
	   button to its caption and starts a new row when the row would be wider than the panel, so a long answer
	   wraps instead of running into the next button. */
	TSharedPtr<SVerticalBox> ChoiceRows;
	TArray<TSharedPtr<SMwButton>> ChoiceButtons;
	/* The row of the bribe buttons (10, 100, 1000) between the disposition bar and the topic list, shown only
	   while the view offers a bribe (AvailableBribeGold >= 0). */
	TSharedPtr<SVerticalBox> BribeRow;
	FMwDialogueColours Colours;
	// What the last Refresh drew, so a frame that changed nothing lays nothing out again.
	int32 LastHistoryCount = -1;
	int32 LastTopicsCount = -1;
	int32 LastChoicesCount = -1;
	int32 LastDisposition = -1;
	// The gold the last Refresh drew the bribe row for (-1: none offered), so a frame that changed the gold
	// lays the row out again.
	int32 LastBribeGold = -1;
	bool bLastGoodbyeOnly = false;
	FString GoodbyeCaption;
	// The heading of the bribe row: the string of the GMST record sBribe, English "Bribe" as the fallback.
	FString BribeCaption;
	bool bOpened = false;
	// Goodbye is told to the controller once, whoever ended the conversation.
	bool bGoodbyeSent = false;
	FTSTicker::FDelegateHandle TickerHandle;
};
