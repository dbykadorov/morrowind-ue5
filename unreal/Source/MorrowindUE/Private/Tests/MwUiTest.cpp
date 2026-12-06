/* The scale rule of the interface and the rules of the window stack (runtime step 21, portion 2). Both run
   without a viewport: the scale is a number, the stack is a container of widgets nobody paints. */
#include "Engine/UserInterfaceSettings.h"
#include "Misc/AutomationTest.h"
#include "Tests/MwTestUtil.h"
#include "UI/MwUiHud.h"
#include "UI/MwUiScale.h"
#include "UI/MwUiSubsystem.h"
#include "UI/MwUiWidgets.h"
#include "UI/MwUiWindow.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwUiScaleTest, "MorrowindUE.UI.Scale", MW_TEST_FLAGS)

bool FMwUiScaleTest::RunTest(const FString&)
{
	// Spec 3.4: whole and half steps by the height of the screen, 720 lines = 1.0, never below it.
	TestEqual(TEXT("480 lines stays 1.0"), MwUiScaleForHeight(480.0f, 1.0f), 1.0f);
	TestEqual(TEXT("360 lines stays 1.0"), MwUiScaleForHeight(360.0f, 1.0f), 1.0f);
	TestEqual(TEXT("720 lines"), MwUiScaleForHeight(720.0f, 1.0f), 1.0f);
	// Half steps: 800 is nearer 720 than 1080, 1000 nearer 1080 than 720.
	TestEqual(TEXT("800 lines"), MwUiScaleForHeight(800.0f, 1.0f), 1.0f);
	TestEqual(TEXT("1000 lines"), MwUiScaleForHeight(1000.0f, 1.0f), 1.5f);
	TestEqual(TEXT("1080 lines"), MwUiScaleForHeight(1080.0f, 1.0f), 1.5f);
	TestEqual(TEXT("1440 lines"), MwUiScaleForHeight(1440.0f, 1.0f), 2.0f);
	TestEqual(TEXT("2160 lines"), MwUiScaleForHeight(2160.0f, 1.0f), 3.0f);
	// The multiplier of the player (mw.UI.Scale) goes on top of the step.
	TestEqual(TEXT("720 x 2"), MwUiScaleForHeight(720.0f, 2.0f), 2.0f);
	TestEqual(TEXT("1440 x 0.5"), MwUiScaleForHeight(1440.0f, 0.5f), 1.0f);

	// The engine's own scale of the game UI layer must be 1.0 at every resolution, or it would multiply ours
	// (unreal/Config/DefaultEngine.ini, [/Script/Engine.UserInterfaceSettings]: the flat UIScaleCurve).
	const UUserInterfaceSettings* Settings = GetDefault<UUserInterfaceSettings>();
	TestEqual(TEXT("the engine layer at 1280x720"), Settings->GetDPIScaleBasedOnSize(FIntPoint(1280, 720)), 1.0f);
	TestEqual(TEXT("the engine layer at 2560x1440"), Settings->GetDPIScaleBasedOnSize(FIntPoint(2560, 1440)), 1.0f);
	TestEqual(TEXT("the engine layer at 1920x1080"), Settings->GetDPIScaleBasedOnSize(FIntPoint(1920, 1080)), 1.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwUiStackTest, "MorrowindUE.UI.WindowStack", MW_TEST_FLAGS)

bool FMwUiStackTest::RunTest(const FString&)
{
	FMwUiStack Stack;
	TestEqual(TEXT("an empty stack"), Stack.Count(), 0);
	TestFalse(TEXT("an empty stack leaves the game its input"), Stack.BlocksGameInput());
	TestFalse(TEXT("nothing to close"), Stack.CloseTop());
	TestTrue(TEXT("a window that is not in the stack takes no input"), Stack.BlocksInputOf(nullptr));

	// The stack holds the widgets; nobody paints them here, so an empty window is enough.
	const TSharedPtr<SMwWindow> Bottom = SNew(SMwWindow).Title(FText::FromString(TEXT("Bottom")));
	const TSharedPtr<SMwWindow> Modal = SNew(SMwWindow).Title(FText::FromString(TEXT("Modal")));
	const TSharedPtr<SMwWindow> Top = SNew(SMwWindow).Title(FText::FromString(TEXT("Top")));

	Stack.Push(Bottom, false);
	TestTrue(TEXT("one window takes the input"), Stack.BlocksGameInput());
	TestEqual(TEXT("one window"), Stack.Count(), 1);
	TestTrue(TEXT("the only window is the top one"), Stack.Top() == Bottom);
	TestFalse(TEXT("the top window is not modal"), Stack.TopIsModal());
	TestFalse(TEXT("the top window blocks nothing"), Stack.BlocksInputOf(Bottom));

	Stack.Push(Modal, true);
	Stack.Push(Top, false);
	TestEqual(TEXT("three windows"), Stack.Count(), 3);
	TestTrue(TEXT("the top is the last one in"), Stack.Top() == Top);
	// The modal window in the middle keeps the one under it from the input; the one above it does not.
	TestTrue(TEXT("a window under a modal one is blocked"), Stack.BlocksInputOf(Bottom));
	TestFalse(TEXT("the modal window itself is not blocked"), Stack.BlocksInputOf(Modal));
	TestFalse(TEXT("the window above the modal one is not blocked"), Stack.BlocksInputOf(Top));

	// Esc closes the top window; the rules below it do not change.
	TestTrue(TEXT("closing the top window"), Stack.CloseTop());
	TestEqual(TEXT("two windows left"), Stack.Count(), 2);
	TestTrue(TEXT("the modal window is now the top one"), Stack.Top() == Modal);
	TestTrue(TEXT("the top window is modal"), Stack.TopIsModal());
	TestTrue(TEXT("the window under it is still blocked"), Stack.BlocksInputOf(Bottom));

	// Closing the modal one frees the one under it.
	TestTrue(TEXT("removing a window by pointer"), Stack.Remove(Modal));
	TestFalse(TEXT("the bottom window takes input again"), Stack.BlocksInputOf(Bottom));
	TestTrue(TEXT("closing the last window"), Stack.CloseTop());
	TestEqual(TEXT("the stack is empty"), Stack.Count(), 0);
	TestFalse(TEXT("the game takes its input back"), Stack.BlocksGameInput());
	return true;
}

/* The arithmetic of the elements (runtime step 21, portion 3): the rows of a list, the thumb of its scrollbar
   and the fill of a bar. The frames of portion 2 showed one row where thirty belong, a thumb over the whole
   track and a bar at 50 % for 60 %; all three are numbers, so they are checked as numbers. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwUiElementsTest, "MorrowindUE.UI.Elements", MW_TEST_FLAGS)

bool FMwUiElementsTest::RunTest(const FString&)
{
	// How many rows fit is worked out from the height of the list in every paint, not from the height it had
	// when it was built (0 before the first paint, which is what left the demo list with one row).
	TestEqual(TEXT("a list 301 px tall, rows of 18"), MwVisibleRows(301.0f, 18.0f), 16);
	TestEqual(TEXT("no room yet"), MwVisibleRows(0.0f, 18.0f), 0);
	TestEqual(TEXT("one row of room"), MwVisibleRows(20.0f, 18.0f), 1);
	TestEqual(TEXT("a negative height"), MwVisibleRows(-5.0f, 18.0f), 0);

	// The thumb is as long as the part of the list that is visible.
	const FMwThumbRect Half = MwThumbRect(255.0f, 15, 30, 0);
	TestEqual(TEXT("half the list is half the track"), Half.Height, 127.5f);
	TestEqual(TEXT("at the top of the track"), Half.Y, 0.0f);
	const FMwThumbRect End = MwThumbRect(255.0f, 15, 30, 15);
	TestEqual(TEXT("the last row puts the thumb at the end"), End.Y + End.Height, 255.0f);
	TestEqual(TEXT("a third of the list"), MwThumbRect(255.0f, 10, 30, 0).Height, 85.0f);
	TestEqual(TEXT("everything visible is the whole track"), MwThumbRect(255.0f, 30, 30, 0).Height, 255.0f);
	TestEqual(TEXT("no items, no thumb"), MwThumbRect(255.0f, 0, 0, 0).Height, 0.0f);

	// The fill of the bar: the track of the box (2 px of inset on each side) times the fraction.
	TestTrue(TEXT("60 % of a 404 px bar"), FMath::IsNearlyEqual(MwBarFillWidth(404.0f, 2.0f, 0.6f), 240.0f, 0.01f));
	TestTrue(TEXT("a full bar"), FMath::IsNearlyEqual(MwBarFillWidth(404.0f, 2.0f, 1.0f), 400.0f, 0.01f));
	TestTrue(TEXT("the fraction is clamped"), FMath::IsNearlyEqual(MwBarFillWidth(404.0f, 2.0f, 2.0f), 400.0f, 0.01f));
	TestEqual(TEXT("no bar"), MwBarFillWidth(4.0f, 2.0f, 0.5f), 0.0f);
	return true;
}

/* The message stack of the HUD (runtime step 21, portion 3): a line lives for its lifetime and fades over the
   last second of it. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwUiMessagesTest, "MorrowindUE.UI.Messages", MW_TEST_FLAGS)

bool FMwUiMessagesTest::RunTest(const FString&)
{
	FMwUiMessages Messages;
	TestEqual(TEXT("an empty stack"), Messages.Count(), 0);
	Messages.Add(TEXT("first"), 0.0, 4.0);
	Messages.Add(TEXT("second"), 1.0, 4.0);
	TestEqual(TEXT("two lines"), Messages.Count(), 2);
	TestEqual(TEXT("whole while it is young"), FMwUiMessages::Opacity(Messages.ItemsRef()[0], 1.0, 4.0), 1.0f);
	TestEqual(TEXT("half faded"), FMwUiMessages::Opacity(Messages.ItemsRef()[0], 3.5, 4.0), 0.5f);
	TestEqual(TEXT("gone"), FMwUiMessages::Opacity(Messages.ItemsRef()[0], 4.0, 4.0), 0.0f);
	TestEqual(TEXT("the first line drops out"), Messages.Expire(4.5), 1);
	TestEqual(TEXT("the second line is left"), Messages.ItemsRef()[0].Text, FString(TEXT("second")));
	TestEqual(TEXT("the stack is empty again"), Messages.Expire(6.0), 0);
	return true;
}
