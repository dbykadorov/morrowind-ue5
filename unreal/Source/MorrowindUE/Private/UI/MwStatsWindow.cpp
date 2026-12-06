#include "UI/MwStatsWindow.h"

#include "Data/MwContent.h"
#include "Data/MwPlayer.h"
#include "Data/MwStats.h"
#include "Data/MwTooltip.h"
#include "UI/MwUiTheme.h"
#include "UI/MwUiWidgets.h"
#include "UI/SMwText.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"

namespace
{
	// The GMST of each attribute and skill, in ESM order (ESM::Attribute::sGmstAttributeIds, ESM::Skill::sSkillNameIds).
	const TCHAR* const AttributeGmst[8] = { TEXT("sAttributeStrength"), TEXT("sAttributeIntelligence"),
		TEXT("sAttributeWillpower"), TEXT("sAttributeAgility"), TEXT("sAttributeSpeed"), TEXT("sAttributeEndurance"),
		TEXT("sAttributePersonality"), TEXT("sAttributeLuck") };
	const TCHAR* const SkillGmst[27] = { TEXT("sSkillBlock"), TEXT("sSkillArmorer"), TEXT("sSkillMediumarmor"),
		TEXT("sSkillHeavyarmor"), TEXT("sSkillBluntweapon"), TEXT("sSkillLongblade"), TEXT("sSkillAxe"),
		TEXT("sSkillSpear"), TEXT("sSkillAthletics"), TEXT("sSkillEnchant"), TEXT("sSkillDestruction"),
		TEXT("sSkillAlteration"), TEXT("sSkillIllusion"), TEXT("sSkillConjuration"), TEXT("sSkillMysticism"),
		TEXT("sSkillRestoration"), TEXT("sSkillAlchemy"), TEXT("sSkillUnarmored"), TEXT("sSkillSecurity"),
		TEXT("sSkillSneak"), TEXT("sSkillAcrobatics"), TEXT("sSkillLightarmor"), TEXT("sSkillShortblade"),
		TEXT("sSkillMarksman"), TEXT("sSkillMercantile"), TEXT("sSkillSpeechcraft"), TEXT("sSkillHandtohand") };

	FString Gmst(const FMwContent& Content, const TCHAR* Name)
	{
		const FString Text = MwTooltip::Resolve(FString::Printf(TEXT("#{%s}"), Name), Content);
		return Text.IsEmpty() ? FString(Name) : Text;
	}

	// One line of the window: the label on the left, the value on the right of the column.
	TSharedRef<SWidget> Row(const FMwUiTheme& Theme, const FString& Label, const FString& Value, FLinearColor LabelColor)
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0f)
			[
				Theme.MakeText(FText::FromString(Label), LabelColor)
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				Theme.MakeText(FText::FromString(Value), Theme.Text())
			];
	}

	// A bar with its label and the current/maximum over it (the HealthFrame of the stats layout).
	TSharedRef<SWidget> BarRow(const TSharedPtr<const FMwUiTheme>& Theme, const FString& Label, const FMwDynamicStat& Stat,
		FLinearColor Fill)
	{
		const float Fraction = Stat.Base > 0.0f ? FMath::Clamp(Stat.Current / Stat.Base, 0.0f, 1.0f) : 0.0f;
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(0.45f).VAlign(VAlign_Center)
			[
				Theme->MakeText(FText::FromString(Label), Theme->Header())
			]
			+ SHorizontalBox::Slot().FillWidth(0.55f).VAlign(VAlign_Center)
			[
				SNew(SOverlay)
				+ SOverlay::Slot()
				[
					SNew(SBox).HeightOverride(18.0f)
					[
						SNew(SMwBar).Theme(Theme).FillColor(Fill).Fraction(Fraction).TrackHeight(14.0f)
					]
				]
				+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
				[
					Theme->MakeText(FText::FromString(FString::Printf(TEXT("%d/%d"), FMath::RoundToInt(Stat.Current),
						FMath::RoundToInt(Stat.Base))), Theme->Text())
				]
			];
	}
}

namespace MwStatsWindow
{
	void SkillGroups(const FMwContent& Content, const FString& ClassId, TArray<int32>& OutMajor, TArray<int32>& OutMinor,
		TArray<int32>& OutMisc)
	{
		OutMajor.Reset();
		OutMinor.Reset();
		OutMisc.Reset();
		const FMwEsmClass* Class = Content.Classes.Find(ClassId.ToLower());
		for (int32 Skill = 0; Skill < 27; ++Skill)
		{
			bool bMajor = false;
			bool bMinor = false;
			for (int32 I = 0; Class != nullptr && I < 5; ++I)
			{
				bMajor = bMajor || Class->Major[I] == Skill;
				bMinor = bMinor || Class->Minor[I] == Skill;
			}
			(bMajor ? OutMajor : bMinor ? OutMinor : OutMisc).Add(Skill);
		}
		// StatsWindow::addSkills sorts each group by the name of the skill.
		auto ByName = [&Content](int32 A, int32 B) { return Gmst(Content, SkillGmst[A]) < Gmst(Content, SkillGmst[B]); };
		OutMajor.Sort(ByName);
		OutMinor.Sort(ByName);
		OutMisc.Sort(ByName);
	}

	TSharedRef<SWidget> Build(const TSharedPtr<const FMwUiTheme>& Theme, const FMwContent& Content, const FMwPlayer& Player,
		const FMwActorStats& Stats, const FMwLevelProgress& Progress)
	{
		const FMwUiTheme& T = *Theme;
		const FMwEsmRace* Race = Content.Races.Find(Player.Race.ToLower());
		const FMwEsmClass* Class = Content.Classes.Find(Player.Class.ToLower());
		const FMwEsmBirthsign* Sign = Content.Birthsigns.Find(Player.Birthsign.ToLower());

		// The left column: who the player is, the bars, the progress, the attributes.
		const TSharedRef<SVerticalBox> Left = SNew(SVerticalBox);
		Left->AddSlot().AutoHeight()[ T.MakeText(FText::FromString(Player.Name), T.Header()) ];
		Left->AddSlot().AutoHeight()[ Row(T, Gmst(Content, TEXT("sLevel")), FString::FromInt(Stats.Level), T.Header()) ];
		Left->AddSlot().AutoHeight()[ Row(T, Gmst(Content, TEXT("sRace")), Race ? Race->Name : Player.Race, T.Header()) ];
		Left->AddSlot().AutoHeight()[ Row(T, Gmst(Content, TEXT("sClass")), Class ? Class->Name : Player.Class, T.Header()) ];
		Left->AddSlot().AutoHeight()[ Row(T, Gmst(Content, TEXT("sBirthSign")), Sign ? Sign->Name : Player.Birthsign, T.Header()) ];
		Left->AddSlot().AutoHeight().Padding(0.0f, 8.0f, 0.0f, 0.0f)[ BarRow(Theme, Gmst(Content, TEXT("sHealth")), Stats.Health, T.BarHealth()) ];
		Left->AddSlot().AutoHeight().Padding(0.0f, 2.0f)[ BarRow(Theme, Gmst(Content, TEXT("sMagic")), Stats.Magicka, T.BarMagic()) ];
		Left->AddSlot().AutoHeight()[ BarRow(Theme, Gmst(Content, TEXT("sFatigue")), Stats.Fatigue, T.BarFatigue()) ];
		const int32 Total = FMath::RoundToInt(Content.GmstNumber(TEXT("iLevelupTotal"), 10.0));
		// The label of the progress is long ("Progress towards level increase"): the value goes on a line of its own.
		const TSharedRef<SMwText> ProgressLabel = T.MakeText(FText::FromString(Gmst(Content, TEXT("sLevelProgress"))), T.Header());
		ProgressLabel->SetWrapWidth(190.0f);
		Left->AddSlot().AutoHeight().Padding(0.0f, 8.0f, 0.0f, 0.0f)
		[
			ProgressLabel
		];
		Left->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
		[
			Row(T, FString(), FString::Printf(TEXT("%d/%d"), Progress.Progress, Total), T.Header())
		];
		for (int32 I = 0; I < 8; ++I)
		{
			Left->AddSlot().AutoHeight()[ Row(T, Gmst(Content, AttributeGmst[I]), FString::FromInt(Stats.Attributes[I].Value()), T.Text()) ];
		}

		// The right column: the skills of the class in their groups, then the factions and the reputation.
		TArray<int32> Major, Minor, Misc;
		SkillGroups(Content, Player.Class, Major, Minor, Misc);
		const TSharedRef<SScrollBox> Right = SNew(SScrollBox);
		auto Group = [&](const TCHAR* Header, const TArray<int32>& Skills)
		{
			Right->AddSlot().Padding(0.0f, 6.0f, 0.0f, 2.0f)[ T.MakeText(FText::FromString(Gmst(Content, Header)), T.Header()) ];
			for (const int32 Skill : Skills)
			{
				Right->AddSlot()[ Row(T, Gmst(Content, SkillGmst[Skill]), FString::FromInt(Stats.Skills[Skill].Value()), T.Text()) ];
			}
		};
		Group(TEXT("sSkillClassMajor"), Major);
		Group(TEXT("sSkillClassMinor"), Minor);
		Group(TEXT("sSkillClassMisc"), Misc);
		if (!Player.Factions.IsEmpty())
		{
			Right->AddSlot().Padding(0.0f, 6.0f, 0.0f, 2.0f)[ T.MakeText(FText::FromString(Gmst(Content, TEXT("sFaction"))), T.Header()) ];
			for (const FMwPlayerFaction& Faction : Player.Factions)
			{
				Right->AddSlot()[ T.MakeText(FText::FromString(Faction.Id), T.Text()) ];
			}
		}
		Right->AddSlot().Padding(0.0f, 6.0f, 0.0f, 0.0f)[ Row(T, Gmst(Content, TEXT("sReputation")), TEXT("0"), T.Header()) ];
		Right->AddSlot()[ Row(T, Gmst(Content, TEXT("sBounty")), TEXT("0"), T.Header()) ];

		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(0.5f).Padding(8.0f, 6.0f, 6.0f, 6.0f)
			[
				Left
			]
			+ SHorizontalBox::Slot().FillWidth(0.5f).Padding(6.0f, 6.0f, 8.0f, 6.0f)
			[
				Right
			];
	}
}
