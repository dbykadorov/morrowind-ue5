/* Runtime step 42: the rest and wait window (mwgui_waitdialog.cpp, openmw_wait_dialog.layout) and the level-up
   window (mwgui_levelupdialog.cpp, openmw_levelup_dialog.layout) of UMwUiSubsystem. The rules are Data/MwGrowth
   (CanRest, RestHours, HoursUntilHealed) and Data/MwStats (LevelupAttributeMultiplier, SetAttribute, LevelUp); the
   time is FMwEnvironment::AdvanceHours. */

#include "UI/MwUiSubsystem.h"

#include "Data/MwCoords.h"
#include "Data/MwGrowth.h"
#include "Data/MwJournal.h"
#include "Data/MwStats.h"
#include "EngineUtils.h"
#include "Game/MwGameInstance.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "MwLog.h"
#include "UI/MwJournalWindow.h"
#include "UI/MwUiTheme.h"
#include "UI/MwUiWidgets.h"
#include "UI/MwUiWindow.h"
#include "UI/SMwText.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "World/MwCell.h"
#include "World/MwWorldState.h"

namespace
{
	// The seconds of real time one hour of the rest takes on the screen (the TimeAdvancer of the wait dialog).
	constexpr float RestSecondsPerHour = 0.1f;

	const TCHAR* const AttributeGmst[8] = { TEXT("sAttributeStrength"), TEXT("sAttributeIntelligence"),
		TEXT("sAttributeWillpower"), TEXT("sAttributeAgility"), TEXT("sAttributeSpeed"), TEXT("sAttributeEndurance"),
		TEXT("sAttributePersonality"), TEXT("sAttributeLuck") };

	struct FRestContext
	{
		UMwGameInstance* Instance = nullptr;
		UMwWorldState* State = nullptr;
		const FMwContent* Content = nullptr;
		bool IsValid() const { return Instance && State && Content; }
	};

	FRestContext ContextOf(UGameInstance* GameInstance)
	{
		FRestContext C;
		C.Instance = Cast<UMwGameInstance>(GameInstance);
		C.State = GameInstance ? GameInstance->GetSubsystem<UMwWorldState>() : nullptr;
		C.Content = (C.Instance && C.Instance->Content.IsValid()) ? C.Instance->Content.Get() : nullptr;
		return C;
	}

	FString Gmst(const FMwContent& Content, const TCHAR* Name, const TCHAR* Default)
	{
		return Content.GmstText(Name, Default);
	}

	// Where the player stands: in the air, under water, and whether the cell lets him sleep (canRest).
	void PlayerPlace(UWorld* World, const FMwContent& Content, bool& bInAir, bool& bUnderwater, bool& bNoSleep)
	{
		bInAir = bUnderwater = bNoSleep = false;
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		const ACharacter* Character = PC ? Cast<ACharacter>(PC->GetPawn()) : nullptr;
		if (const UCharacterMovementComponent* Move = Character ? Character->GetCharacterMovement() : nullptr)
		{
			bInAir = Move->MovementMode == MOVE_Falling;
			bUnderwater = Move->MovementMode == MOVE_Swimming;
		}
		if (World == nullptr)
		{
			return;
		}
		for (TActorIterator<AMwCell> It(World); It; ++It)
		{
			if (!It->InteriorFile.IsEmpty() && It->Environment.IsSet())
			{
				const FString& Name = It->Environment->Name;
				const FMwContentCell* Cell = Content.Interiors.Find(Name);
				Cell = Cell ? Cell : Content.Interiors.Find(Name.ToLower());
				bNoSleep = Cell && Cell->Env.NoSleep();
				return;
			}
		}
		if (Character)
		{
			const FIntPoint Grid = MwCoords::GridOf(MwCoords::ToMwPosition(Character->GetActorLocation()));
			const FMwContentCell* Cell = Content.Exteriors.Find(Grid);
			bNoSleep = Cell && Cell->Env.NoSleep();
		}
	}

	TSharedRef<SWidget> Button(const TSharedPtr<FMwUiTheme>& Theme, const FString& Text, TFunction<void()> OnClick)
	{
		return SNew(SMwButton).Theme(Theme).Text(FText::FromString(Text))
			.OnClicked(FSimpleDelegate::CreateLambda([OnClick]() { OnClick(); }));
	}
}

// ------------------------------------------------------------------ the rest window

bool UMwUiSubsystem::OpenRestWindow(bool bFromBed)
{
	if (RestWindow.IsValid() && !IsWindowOpen(RestWindow))
	{
		RestWindow.Reset();
		RestBody.Reset();
	}
	const FRestContext C = ContextOf(GetGameInstance());
	if (!C.IsValid() || RestWindow.IsValid() || IsResting() || !EnsureRoot())
	{
		return false;
	}
	bool bInAir = false;
	bool bUnderwater = false;
	bool bNoSleep = false;
	PlayerPlace(GetWorld(), *C.Content, bInAir, bUnderwater, bNoSleep);
	const EMwRestCheck Check = MwGrowth::CanRest(bInAir, bUnderwater, bNoSleep, bFromBed);
	if (Check == EMwRestCheck::InAir || Check == EMwRestCheck::Underwater)
	{
		// waitdialog.cpp: resting in the air or under water is not allowed.
		const FString Text = Gmst(*C.Content, TEXT("sNotifyMessage1"), TEXT("You cannot rest here."));
		UE_LOG(LogMw, Display, TEXT("rest: refused (%s): %s"), Check == EMwRestCheck::InAir ? TEXT("in the air") : TEXT("under water"), *Text);
		ShowMessage(Text);
		return false;
	}
	bRestCanSleep = Check == EMwRestCheck::Ok;
	RestChosenHours = 1;
	Theme();
	FMwUiWindowDesc Desc;
	Desc.Title = FText::GetEmpty();
	Desc.Content = SAssignNew(RestBody, SBox);
	Desc.Size = FVector2D(600.0, 170.0);
	Desc.bModal = true;
	Desc.OnKey = [this](const FKeyEvent& Key)
	{
		if (Key.GetKey() == EKeys::Escape)
		{
			CloseRestWindow();
			return FReply::Handled();
		}
		if (Key.GetKey() == EKeys::Up || Key.GetKey() == EKeys::Down)
		{
			RestChosenHours = FMath::Clamp(RestChosenHours + (Key.GetKey() == EKeys::Up ? 1 : -1), 1, 24);
			RebuildRestWindow();
			return FReply::Handled();
		}
		return FReply::Unhandled();
	};
	RestWindow = OpenWindow(Desc);
	RebuildRestWindow();
	UE_LOG(LogMw, Display, TEXT("rest: window open, %s%s"), bRestCanSleep ? TEXT("sleep allowed") : TEXT("only waiting"),
		bFromBed ? TEXT(" (bed)") : TEXT(""));
	return RestWindow.IsValid();
}

void UMwUiSubsystem::CloseRestWindow()
{
	if (RestWindow.IsValid())
	{
		CloseWindow(RestWindow);
	}
	RestWindow.Reset();
	RestBody.Reset();
}

void UMwUiSubsystem::RebuildRestWindow()
{
	const FRestContext C = ContextOf(GetGameInstance());
	if (!C.IsValid() || !RestBody.IsValid())
	{
		return;
	}
	const FMwContent& Content = *C.Content;
	const TSharedPtr<FMwUiTheme> T = ThemePtr;
	const FMwGameTime& Time = C.Instance->Environment.Time;
	// waitdialog.cpp onOpen: "<day> <month> (#{sDay} <days>) <hour> <a.m./p.m.>".
	int32 Hour = static_cast<int32>(Time.Hour);
	const bool bPm = Hour >= 12;
	Hour = Hour >= 13 ? Hour - 12 : (Hour == 0 ? 12 : Hour);
	const FString Date = FString::Printf(TEXT("%d %s (%s %d) %d %s"), Time.Day, *MwJournal::MonthName(Content, Time.Month),
		*Gmst(Content, TEXT("sDay"), TEXT("Day")), Time.DaysPassed + 1, Hour,
		*Gmst(Content, bPm ? TEXT("sSaveMenuHelp05") : TEXT("sSaveMenuHelp04"), bPm ? TEXT("p.m.") : TEXT("a.m.")));
	const FString Question = bRestCanSleep ? Gmst(Content, TEXT("sRestMenu3"), TEXT("Rest for how long?"))
		: Gmst(Content, TEXT("sRestIllegal"), TEXT("You cannot rest here. Wait for how long?"));
	const FMwActorStats& Stats = C.State->PlayerStats(&Content);
	const bool bFull = Stats.Health.Current >= Stats.Health.Base && Stats.Magicka.Current >= Stats.Magicka.Base;

	const TSharedRef<SHorizontalBox> Buttons = SNew(SHorizontalBox);
	if (bRestCanSleep && !bFull)
	{
		Buttons->AddSlot().AutoWidth().Padding(4.f, 0.f)[ Button(T, Gmst(Content, TEXT("sUntilHealed"), TEXT("Until Healed")),
			[this]() { const FRestContext X = ContextOf(GetGameInstance()); if (X.IsValid()) { const int32 H = MwGrowth::HoursUntilHealed(*X.Content, X.State->PlayerStats(X.Content)); CloseRestWindow(); StartRest(H, true); } }) ];
	}
	Buttons->AddSlot().AutoWidth().Padding(4.f, 0.f)[ Button(T, Gmst(Content, bRestCanSleep ? TEXT("sRest") : TEXT("sWait"), bRestCanSleep ? TEXT("Rest") : TEXT("Wait")),
		[this]() { const int32 H = RestChosenHours; const bool bSleep = bRestCanSleep; CloseRestWindow(); StartRest(H, bSleep); }) ];
	Buttons->AddSlot().AutoWidth().Padding(4.f, 0.f)[ Button(T, Gmst(Content, TEXT("sCancel"), TEXT("Cancel")), [this]() { CloseRestWindow(); }) ];

	RestBody->SetContent(
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 4.f)[ T->MakeText(FText::FromString(Date), T->Header()) ]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 4.f)[ T->MakeText(FText::FromString(Question), T->Text()) ]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 4.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Button(T, TEXT("<"), [this]() { RestChosenHours = FMath::Max(1, RestChosenHours - 1); RebuildRestWindow(); }) ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.f, 0.f)
			[
				SNew(SBox).WidthOverride(240.f).HeightOverride(18.f)
				[
					SNew(SMwBar).Theme(T).FillColor(T->BarFatigue()).Fraction(RestChosenHours / 24.f).TrackHeight(14.f)
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Button(T, TEXT(">"), [this]() { RestChosenHours = FMath::Min(24, RestChosenHours + 1); RebuildRestWindow(); }) ]
		]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 2.f)
		[
			T->MakeText(FText::FromString(FString::Printf(TEXT("%d %s"), RestChosenHours, *Gmst(Content, TEXT("sRestMenu2"), TEXT("hours")))), T->Text())
		]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(0.f, 6.f, 8.f, 0.f)[ Buttons ]);
}

bool UMwUiSubsystem::StartRest(int32 Hours, bool bSleep)
{
	const FRestContext C = ContextOf(GetGameInstance());
	if (!C.IsValid() || IsResting() || Hours <= 0 || !EnsureRoot())
	{
		return false;
	}
	RestHoursTotal = FMath::Clamp(Hours, 1, 24);
	RestHoursLeft = RestHoursTotal;
	bRestSleeping = bSleep;
	RestStepTimer = 0.f;
	Theme();
	FMwUiWindowDesc Desc;
	Desc.Title = FText::GetEmpty();
	Desc.Content = SNew(SBox).WidthOverride(300.f).HeightOverride(20.f)
		[
			SAssignNew(RestBar, SMwBar).Theme(ThemePtr).FillColor(ThemePtr->BarFatigue()).Fraction(0.f).TrackHeight(14.f)
		];
	Desc.Size = FVector2D(330.0, 60.0);
	Desc.bModal = true;
	Desc.bDraggable = false;
	// The progress of the hours takes no key: the rest runs to its end, as the TimeAdvancer of the dialog does.
	Desc.OnKey = [](const FKeyEvent&) { return FReply::Handled(); };
	RestProgressWindow = OpenWindow(Desc);
	const FMwActorStats& Stats = C.State->PlayerStats(C.Content);
	UE_LOG(LogMw, Display, TEXT("rest: %s %d hour(s) from %.2f h day %d, health %.1f/%.1f magicka %.1f/%.1f fatigue %.1f/%.1f"),
		bSleep ? TEXT("sleep") : TEXT("wait"), RestHoursTotal, C.Instance->Environment.Time.Hour, C.Instance->Environment.Time.Day,
		Stats.Health.Current, Stats.Health.Base, Stats.Magicka.Current, Stats.Magicka.Base, Stats.Fatigue.Current, Stats.Fatigue.Base);
	RestTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UMwUiSubsystem::TickRest));
	return true;
}

bool UMwUiSubsystem::TickRest(float DeltaSeconds)
{
	const FRestContext C = ContextOf(GetGameInstance());
	if (!C.IsValid() || RestHoursLeft <= 0)
	{
		RestHoursLeft = 0;
		return false;
	}
	RestStepTimer += DeltaSeconds;
	while (RestStepTimer >= RestSecondsPerHour && RestHoursLeft > 0)
	{
		RestStepTimer -= RestSecondsPerHour;
		// One hour: the stats (MechanicsManager::rest) and the clock (World::advanceTime), as onWaitingProgressChanged.
		FMwActorStats& Stats = C.State->MutablePlayerStats(C.Content);
		MwGrowth::RestHours(*C.Content, Stats, 1, bRestSleeping, C.State->TotalWeight(*C.Content));
		C.Instance->Environment.AdvanceHours(1.0, C.Instance->Environment.Region, *C.Content);
		C.State->SetGameClock(C.Instance->Environment.Time);
		--RestHoursLeft;
		if (RestBar.IsValid())
		{
			RestBar->SetFraction(1.f - static_cast<float>(RestHoursLeft) / RestHoursTotal);
		}
	}
	if (RestHoursLeft > 0)
	{
		return true;
	}
	if (RestProgressWindow.IsValid())
	{
		CloseWindow(RestProgressWindow);
	}
	RestProgressWindow.Reset();
	const FMwActorStats& Stats = C.State->PlayerStats(C.Content);
	const int32 Total = static_cast<int32>(C.Content->GmstNumber(TEXT("iLevelupTotal"), 10.0));
	UE_LOG(LogMw, Display, TEXT("rest: done at %.2f h day %d month %d days passed %d, health %.1f/%.1f magicka %.1f/%.1f fatigue %.1f/%.1f, level progress %d/%d"),
		C.Instance->Environment.Time.Hour, C.Instance->Environment.Time.Day, C.Instance->Environment.Time.Month,
		C.Instance->Environment.Time.DaysPassed, Stats.Health.Current, Stats.Health.Base, Stats.Magicka.Current,
		Stats.Magicka.Base, Stats.Fatigue.Current, Stats.Fatigue.Base, C.State->PlayerProgress().Progress, Total);
	// onWaitingFinished: a sleep with enough progress goes on to the level-up.
	if (bRestSleeping && C.State->PlayerProgress().Progress >= Total)
	{
		OpenLevelUpWindow();
	}
	bRestSleeping = false;
	return false;
}

// ------------------------------------------------------------------ the level-up window

bool UMwUiSubsystem::OpenLevelUpWindow()
{
	if (LevelUpWindow.IsValid() && !IsWindowOpen(LevelUpWindow))
	{
		LevelUpWindow.Reset();
		LevelUpBody.Reset();
	}
	const FRestContext C = ContextOf(GetGameInstance());
	if (!C.IsValid() || LevelUpWindow.IsValid() || !EnsureRoot())
	{
		return false;
	}
	const FMwActorStats& Stats = C.State->PlayerStats(C.Content);
	int32 Available = 0;
	for (int32 I = 0; I < 8; ++I)
	{
		Available += Stats.Attributes[I].Base < 100 ? 1 : 0;
	}
	LevelUpCoins = FMath::Min(3, Available);
	LevelUpPicked.Reset();
	Theme();
	FMwUiWindowDesc Desc;
	Desc.Title = FText::GetEmpty();
	Desc.Content = SAssignNew(LevelUpBody, SBox);
	Desc.Size = FVector2D(440.0, 470.0);
	Desc.bModal = true;
	// No Esc: the level-up ends with OK only.
	Desc.OnKey = [](const FKeyEvent& Key) { return Key.GetKey() == EKeys::Escape ? FReply::Handled() : FReply::Unhandled(); };
	LevelUpWindow = OpenWindow(Desc);
	RebuildLevelUpWindow();
	UE_LOG(LogMw, Display, TEXT("levelup: window open, level %d -> %d, %d attribute(s) to pick"), Stats.Level, Stats.Level + 1, LevelUpCoins);
	return LevelUpWindow.IsValid();
}

void UMwUiSubsystem::RebuildLevelUpWindow()
{
	const FRestContext C = ContextOf(GetGameInstance());
	if (!C.IsValid() || !LevelUpBody.IsValid())
	{
		return;
	}
	const FMwContent& Content = *C.Content;
	const TSharedPtr<FMwUiTheme> T = ThemePtr;
	const FMwActorStats& Stats = C.State->PlayerStats(&Content);
	const FMwLevelProgress& Progress = C.State->PlayerProgress();
	const int32 Level = Stats.Level + 1;

	// getLevelupClassImage: the picture of the specialization the increases went to.
	const int32 Combat = Progress.SpecIncreases[0];
	const int32 Magic = Progress.SpecIncreases[1];
	const int32 Stealth = Progress.SpecIncreases[2];
	const FString Image = MwGrowth::LevelUpClassImage(Combat, Magic, Stealth);
	const FString* Description = C.Instance->EnvironmentSettings.Find(FString::Printf(TEXT("level_up_level%d"), Level));
	if (Description == nullptr)
	{
		Description = C.Instance->EnvironmentSettings.Find(TEXT("level_up_default"));
	}

	const TSharedRef<SVerticalBox> Attributes = SNew(SVerticalBox);
	for (int32 I = 0; I < 8; ++I)
	{
		const bool bOpen = Stats.Attributes[I].Base < 100;
		const bool bPicked = LevelUpPicked.Contains(I);
		const int32 Mult = FMath::Min(MwStats::LevelupAttributeMultiplier(Content, Progress, I), 100 - Stats.Attributes[I].Base);
		const int32 Value = Stats.Attributes[I].Base + (bPicked ? Mult : 0);
		const FLinearColor Color = !bOpen ? T->TextDisabled() : (bPicked ? T->TextSelected() : T->Text());
		Attributes->AddSlot().AutoHeight().Padding(0.f, 1.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(28.f)
				[
					T->MakeText(FText::FromString(bOpen && Mult > 1 ? FString::Printf(TEXT("x%d"), Mult) : FString()), T->Text())
				]
			]
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
			[
				SNew(SMwButton).Theme(T).Text(FText::FromString(Gmst(Content, AttributeGmst[I], AttributeGmst[I])))
				.OnClicked(FSimpleDelegate::CreateLambda([this, I]() { LevelUpToggle(I); }))
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.f, 0.f)
			[
				T->MakeText(FText::FromString(FString::FromInt(Value)), Color)
			]
		];
	}

	const TSharedRef<SMwText> DescriptionText = T->MakeText(FText::FromString(Description ? *Description : FString()), T->Text());
	DescriptionText->SetWrapWidth(400.f);
	LevelUpBody->SetContent(
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 4.f)
		[
			SNew(SBox).WidthOverride(256.f).HeightOverride(128.f)
			[
				SNew(SMwBookImage).Theme(T).Texture(FString::Printf(TEXT("textures/levelup/%s.dds"), *Image)).LayoutName(TEXT("ClassImage"))
			]
		]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
		[
			T->MakeText(FText::FromString(FString::Printf(TEXT("%s %d"), *Gmst(Content, TEXT("sLevelUpMenu1"), TEXT("You have ascended to Level")), Level)), T->Header())
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(8.f, 4.f)
		[
			DescriptionText
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(40.f, 4.f)[ Attributes ]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(0.f, 6.f, 8.f, 0.f)
		[
			Button(T, Gmst(Content, TEXT("sOK"), TEXT("OK")), [this]() { LevelUpConfirm(); })
		]);
}

bool UMwUiSubsystem::LevelUpToggle(int32 Attribute)
{
	const FRestContext C = ContextOf(GetGameInstance());
	if (!C.IsValid() || !LevelUpWindow.IsValid() || Attribute < 0 || Attribute >= 8
		|| C.State->PlayerStats(C.Content).Attributes[Attribute].Base >= 100)
	{
		return false;
	}
	// onAttributeClicked: a picked attribute is given back; a fourth pick replaces the last one.
	if (LevelUpPicked.Contains(Attribute))
	{
		LevelUpPicked.Remove(Attribute);
	}
	else if (LevelUpPicked.Num() >= LevelUpCoins && LevelUpCoins > 0)
	{
		LevelUpPicked[LevelUpCoins - 1] = Attribute;
	}
	else
	{
		LevelUpPicked.Add(Attribute);
	}
	RebuildLevelUpWindow();
	return true;
}

bool UMwUiSubsystem::LevelUpConfirm()
{
	const FRestContext C = ContextOf(GetGameInstance());
	if (!C.IsValid() || !LevelUpWindow.IsValid())
	{
		return false;
	}
	if (LevelUpPicked.Num() < LevelUpCoins)
	{
		// onOkButtonClicked: three attributes first.
		ShowMessage(Gmst(*C.Content, TEXT("sNotifyMessage36"), TEXT("You must select three attributes.")));
		return false;
	}
	FMwActorStats& Stats = C.State->MutablePlayerStats(C.Content);
	FMwLevelProgress& Progress = C.State->PlayerProgress();
	TArray<FString> Log;
	for (const int32 I : LevelUpPicked)
	{
		const int32 Mult = MwStats::LevelupAttributeMultiplier(*C.Content, Progress, I);
		const int32 Base = FMath::Min(100, Stats.Attributes[I].Base + Mult);
		Log.Add(FString::Printf(TEXT("%d:%d->%d"), I, Stats.Attributes[I].Base, Base));
		MwStats::SetAttribute(*C.Content, Stats, I, Base, Stats.Attributes[I].Modifier);
	}
	MwStats::LevelUp(*C.Content, Stats, Progress);
	UE_LOG(LogMw, Display, TEXT("levelup: level %d, attributes %s, health %.1f/%.1f, progress %d"), Stats.Level,
		*FString::Join(Log, TEXT(" ")), Stats.Health.Current, Stats.Health.Base, Progress.Progress);
	CloseWindow(LevelUpWindow);
	LevelUpWindow.Reset();
	LevelUpBody.Reset();
	LevelUpPicked.Reset();
	return true;
}
