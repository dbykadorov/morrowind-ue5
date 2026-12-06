#include "Data/MwPlayer.h"

#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "MwLog.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

FMwPlayer FMwPlayer::Default()
{
	// dialogue.first_scene_player: the male Dark Elf the survey and the fixture of the first scene use.
	FMwPlayer Player;
	Player.Name = TEXT("Terun Marbrus");
	Player.Race = TEXT("Dark Elf");
	Player.bFemale = false;
	Player.Class = TEXT("Battlemage");
	Player.Birthsign = TEXT("Fay");
	Player.Level = 1;
	return Player;
}

int32 FMwPlayer::RankIn(const FString& FactionId) const
{
	for (const FMwPlayerFaction& Faction : Factions)
	{
		if (Faction.Id.Equals(FactionId, ESearchCase::IgnoreCase))
		{
			return Faction.Rank;
		}
	}
	return -1;
}

FString FMwPlayer::FirstFaction() const
{
	return Factions.IsEmpty() ? FString() : Factions[0].Id;
}

namespace MwPlayer
{
	FString DefaultConfigPath()
	{
		// <repo>/config/player.json: the project lives in <repo>/unreal, like the other settings files.
		return FPaths::ConvertRelativePathToFull(
			FPaths::Combine(FPaths::ProjectDir(), TEXT(".."), TEXT("config"), TEXT("player.json")));
	}

	namespace
	{
		// "male", "female", "man", "woman", "m", "f"; anything else keeps the sex that is already set.
		bool SexOf(const FString& Text, bool& OutFemale)
		{
			if (Text.Equals(TEXT("female"), ESearchCase::IgnoreCase) || Text.Equals(TEXT("woman"), ESearchCase::IgnoreCase)
				|| Text.Equals(TEXT("f"), ESearchCase::IgnoreCase))
			{
				OutFemale = true;
				return true;
			}
			if (Text.Equals(TEXT("male"), ESearchCase::IgnoreCase) || Text.Equals(TEXT("man"), ESearchCase::IgnoreCase)
				|| Text.Equals(TEXT("m"), ESearchCase::IgnoreCase))
			{
				OutFemale = false;
				return true;
			}
			return false;
		}
	}

	bool LoadConfig(const FString& Path, FMwPlayer& Out, FString& Error, bool* OutUsedDefault)
	{
		if (OutUsedDefault != nullptr)
		{
			*OutUsedDefault = false;
		}
		Error.Reset();

		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *Path))
		{
			// No file: the fixed character of the first scene, which is what the spec asks for. The caller gets
			// it whether or not `Out` was filled before, so a caller that has no character of its own still gets
			// the one of dialogue.first_scene_player.
			if (OutUsedDefault != nullptr)
			{
				*OutUsedDefault = true;
			}
			Out = FMwPlayer::Default();
			UE_LOG(LogMw, Display, TEXT("player: no %s: the default character"), *Path);
			return true;
		}

		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			Error = FString::Printf(TEXT("%s is not a JSON object"), *Path);
			return false;
		}

		FString Sex;
		Root->TryGetStringField(TEXT("name"), Out.Name);
		Root->TryGetStringField(TEXT("race"), Out.Race);
		if (Root->TryGetStringField(TEXT("sex"), Sex) && !Sex.IsEmpty() && !SexOf(Sex, Out.bFemale))
		{
			Error = FString::Printf(TEXT("%s: sex must be \"male\" or \"female\", not \"%s\""), *Path, *Sex);
			return false;
		}
		Root->TryGetStringField(TEXT("class"), Out.Class);
		Root->TryGetStringField(TEXT("birthsign"), Out.Birthsign);
		if (const TSharedPtr<FJsonValue> Level = Root->TryGetField(TEXT("level")))
		{
			Out.Level = FMath::Max(1, static_cast<int32>(Level->AsNumber()));
		}

		Out.Factions.Reset();
		const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
		if (Root->TryGetArrayField(TEXT("factions"), Rows) && Rows != nullptr)
		{
			for (const TSharedPtr<FJsonValue>& Row : *Rows)
			{
				FMwPlayerFaction Faction;
				if (Row->Type == EJson::Object)
				{
					const TSharedPtr<FJsonObject> Obj = Row->AsObject();
					if (!Obj.IsValid() || !Obj->TryGetStringField(TEXT("id"), Faction.Id))
					{
						Error = FString::Printf(TEXT("%s: a faction needs an \"id\""), *Path);
						return false;
					}
					Faction.Rank = static_cast<int32>(Obj->GetNumberField(TEXT("rank")));
				}
				else
				{
					Faction.Id = Row->AsString();
					Faction.Rank = 0;
				}
				if (!Faction.Id.IsEmpty())
				{
					Out.Factions.Add(MoveTemp(Faction));
				}
			}
		}
		return true;
	}

	FMwPlayer LoadFromRepository(FString& Error)
	{
		FMwPlayer Player = FMwPlayer::Default();
		bool bUsedDefault = false;
		if (!LoadConfig(DefaultConfigPath(), Player, Error, &bUsedDefault))
		{
			UE_LOG(LogMw, Error, TEXT("player: %s"), *Error);
			// A broken settings file must not stop the game: the default character answers instead.
			Player = FMwPlayer::Default();
		}
		else
		{
			UE_LOG(LogMw, Display, TEXT("player: name=%s race=%s sex=%s class=%s level=%d factions=%d"),
				   *Player.Name, *Player.Race, Player.bFemale ? TEXT("female") : TEXT("male"), *Player.Class,
				   Player.Level, Player.Factions.Num());
		}
		return Player;
	}
}
