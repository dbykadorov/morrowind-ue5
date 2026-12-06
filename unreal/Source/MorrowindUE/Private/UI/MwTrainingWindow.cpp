/* Runtime step 42: the training window of UMwUiSubsystem (mwgui_trainingwindow.cpp, openmw_trainingwindow.layout).
   The rules are Data/MwGrowth (TrainerSkills, TrainingPrice, CanTrain); a lesson raises the skill by
   MwStats::IncreaseSkill, takes the gold, lets two hours pass (rest(2, false) and advanceTime(2)) and ends the
   conversation, as onTrainingFinished leaves the dialogue mode. */

#include "UI/MwUiSubsystem.h"

#include "Data/MwGrowth.h"
#include "Data/MwStats.h"
#include "Game/MwGameInstance.h"
#include "MwLog.h"
#include "UI/MwDialogueWindow.h"
#include "UI/MwUiTheme.h"
#include "UI/MwUiWidgets.h"
#include "UI/MwUiWindow.h"
#include "UI/SMwText.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "World/MwWorldState.h"

namespace
{
	const TCHAR* const GoldId = TEXT("gold_001");
}

bool UMwUiSubsystem::OpenTrainingWindow(const FString& NpcId, int32 Disposition)
{
	if (TrainingWindow.IsValid() && !IsWindowOpen(TrainingWindow))
	{
		TrainingWindow.Reset();
	}
	UMwGameInstance* Instance = Cast<UMwGameInstance>(GetGameInstance());
	UMwWorldState* State = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMwWorldState>() : nullptr;
	if (Instance == nullptr || State == nullptr || !Instance->Content.IsValid() || TrainingWindow.IsValid() || !EnsureRoot())
	{
		return false;
	}
	const FMwContent& Content = *Instance->Content;
	FMwActorStats Trainer;
	if (!MwGrowth::OffersTraining(Content, NpcId) || !State->ActorStats(Content, NpcId, Trainer))
	{
		return false;
	}
	TrainerId = NpcId;
	TrainerDisposition = Disposition;
	Theme();
	const TSharedPtr<FMwUiTheme> T = ThemePtr;
	const FMwActorStats& Player = State->PlayerStats(&Content);
	const int32 Gold = State->Count(GoldId);

	// setPtr: the three best skills of the trainer, each a button "<skill> - <price>"; a dear one is greyed.
	const TSharedRef<SVerticalBox> Options = SNew(SVerticalBox);
	TArray<FString> Log;
	for (const int32 Skill : MwGrowth::TrainerSkills(Trainer))
	{
		const int32 Price = MwGrowth::TrainingPrice(Content, Player, Trainer, Skill, Disposition);
		const TCHAR* Id = MwGrowth::SkillGmstId(Skill);
		const FString Caption = FString::Printf(TEXT("%s - %d"), *Content.GmstText(Id, Id), Price);
		Log.Add(FString::Printf(TEXT("%d:%d"), Skill, Price));
		Options->AddSlot().AutoHeight().Padding(4.f, 2.f)
		[
			SNew(SMwButton).Theme(T).Text(FText::FromString(Caption)).TextScale(1)
			.OnClicked(FSimpleDelegate::CreateLambda([this, Skill]() { TrainSkill(Skill); }))
		];
	}
	const FString GoldText = FString::Printf(TEXT("%s: %d"), *Content.GmstText(TEXT("sGold"), TEXT("Gold")), Gold);

	FMwUiWindowDesc Desc;
	Desc.Title = FText::GetEmpty();
	Desc.Size = FVector2D(319.0, 200.0);
	Desc.bModal = true;
	Desc.Content = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 2.f)
		[
			T->MakeText(FText::FromString(Content.GmstText(TEXT("sServiceTrainingTitle"), TEXT("Training"))), T->Header())
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(5.f, 2.f)
		[
			T->MakeText(FText::FromString(Content.GmstText(TEXT("sTrainingServiceTitle"), TEXT("Select skill to train"))), T->Text())
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(6.f, 4.f)[ Options ]
		+ SVerticalBox::Slot().AutoHeight().Padding(8.f, 6.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)[ T->MakeText(FText::FromString(GoldText), T->Text()) ]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SMwButton).Theme(T).Text(FText::FromString(Content.GmstText(TEXT("sCancel"), TEXT("Cancel"))))
				.OnClicked(FSimpleDelegate::CreateLambda([this]() { CloseTrainingWindow(); }))
			]
		];
	TrainingWindow = OpenWindow(Desc);
	UE_LOG(LogMw, Display, TEXT("training: %s, disposition %d, gold %d, skills %s"), *NpcId, Disposition, Gold, *FString::Join(Log, TEXT(" ")));
	return TrainingWindow.IsValid();
}

void UMwUiSubsystem::CloseTrainingWindow()
{
	if (TrainingWindow.IsValid())
	{
		CloseWindow(TrainingWindow);
	}
	TrainingWindow.Reset();
}

bool UMwUiSubsystem::TrainSkill(int32 Skill)
{
	UMwGameInstance* Instance = Cast<UMwGameInstance>(GetGameInstance());
	UMwWorldState* State = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMwWorldState>() : nullptr;
	if (Instance == nullptr || State == nullptr || !Instance->Content.IsValid() || TrainerId.IsEmpty() || Skill < 0 || Skill >= 27)
	{
		return false;
	}
	const FMwContent& Content = *Instance->Content;
	FMwActorStats Trainer;
	if (!State->ActorStats(Content, TrainerId, Trainer))
	{
		return false;
	}
	FMwActorStats& Player = State->MutablePlayerStats(&Content);
	const int32 Price = MwGrowth::TrainingPrice(Content, Player, Trainer, Skill, TrainerDisposition);
	const int32 Gold = State->Count(GoldId);
	const EMwTrainRefusal Refusal = MwGrowth::CanTrain(Content, Player, Trainer, Skill, Price, Gold);
	if (Refusal == EMwTrainRefusal::NotEnoughGold)
	{
		// onTrainingSelected returns silently: the button of a dear skill does nothing.
		UE_LOG(LogMw, Display, TEXT("training: skill %d costs %d, the player has %d gold"), Skill, Price, Gold);
		return false;
	}
	if (Refusal != EMwTrainRefusal::None)
	{
		const FString Message = Refusal == EMwTrainRefusal::TrainerSkillTooLow
			? Content.GmstText(TEXT("sServiceTrainingWords"), TEXT("I cannot train you in that skill."))
			: Content.GmstText(TEXT("sNotifyMessage17"), TEXT("You cannot train a skill above its governing attribute."));
		UE_LOG(LogMw, Display, TEXT("training: skill %d refused: %s"), Skill, *Message);
		ShowMessage(Message);
		return false;
	}
	const FMwEsmClass* Class = Content.Classes.Find(State->Player().Class.ToLower());
	if (Class == nullptr)
	{
		return false;
	}
	bool bReady = false;
	MwStats::IncreaseSkill(Content, *Class, Skill, Player, State->PlayerProgress(), true, bReady);
	State->Remove(GoldId, Price);
	// rest(2, false) and advanceTime(2): two hours of waiting.
	MwGrowth::RestHours(Content, Player, 2, false, State->TotalWeight(Content));
	Instance->Environment.AdvanceHours(2.0, Instance->Environment.Region, Content);
	State->SetGameClock(Instance->Environment.Time);
	const FString Message = MwGrowth::SkillRaisedMessage(Content, Skill, Player.Skills[Skill].Base, false);
	UE_LOG(LogMw, Display, TEXT("training: %s skill %d -> %d for %d gold, gold left %d, hour %.2f"), *TrainerId, Skill,
		Player.Skills[Skill].Base, Price, State->Count(GoldId), Instance->Environment.Time.Hour);
	ShowMessage(Message);
	if (bReady)
	{
		ShowMessage(MwGrowth::LevelUpReadyMessage(Content));
	}
	// onTrainingFinished: back to the game - the training and the conversation close.
	CloseTrainingWindow();
	// The talk ends the way Goodbye ends it (the session runs its goodbye), then the window closes.
	if (DialoguePtr.IsValid())
	{
		DialoguePtr->SayGoodbye();
	}
	CloseDialogue();
	return true;
}
