// Copyright (c) Morrowind Contributors. See LICENSE.

#include "Data/MwStartState.h"

#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "MwLog.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace MwStartState
{
	FString DefaultConfigPath()
	{
		// <repo>/config/start_after_chargen.json: the project lives in <repo>/unreal, like config/player.json.
		return FPaths::ConvertRelativePathToFull(
			FPaths::Combine(FPaths::ProjectDir(), TEXT(".."), TEXT("config"), TEXT("start_after_chargen.json")));
	}

	namespace
	{
		bool ReadNumber(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key, double& Out)
		{
			const TSharedPtr<FJsonValue> Value = Obj->TryGetField(Key);
			if (!Value.IsValid() || Value->Type != EJson::Number)
			{
				return false;
			}
			Out = Value->AsNumber();
			return true;
		}

		// "items", "journal", "globals", ... : an array of objects, each read by `Row`.
		template <typename Fn>
		bool ReadRows(const TSharedPtr<FJsonObject>& Root, const TCHAR* Field, Fn&& Row, FString& Error)
		{
			const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
			if (!Root->TryGetArrayField(Field, Values) || Values == nullptr)
			{
				return true; // a missing group is simply nothing
			}
			for (const TSharedPtr<FJsonValue>& Value : *Values)
			{
				const TSharedPtr<FJsonObject> Item = Value->AsObject();
				if (!Item.IsValid())
				{
					Error = FString::Printf(TEXT("%s: every row of \"%s\" is an object"), Field, Field);
					return false;
				}
				if (!Row(Item))
				{
					Error = FString::Printf(TEXT("%s: a row of \"%s\" is missing a field"), Field, Field);
					return false;
				}
			}
			return true;
		}
	}

	bool LoadConfig(const FString& Path, FMwStartState& Out, FString& Error)
	{
		Error.Reset();

		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *Path))
		{
			Error = FString::Printf(TEXT("cannot read %s"), *Path);
			return false;
		}

		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			Error = FString::Printf(TEXT("%s is not a JSON object"), *Path);
			return false;
		}

		const TSharedPtr<FJsonObject>* Start = nullptr;
		if (!Root->TryGetObjectField(TEXT("start"), Start) || !Start->IsValid())
		{
			Error = FString::Printf(TEXT("%s: no \"start\" object"), *Path);
			return false;
		}
		if (!(*Start)->TryGetStringField(TEXT("cell"), Out.Cell))
		{
			Error = FString::Printf(TEXT("%s: \"start\" needs a \"cell\""), *Path);
			return false;
		}
		const TSharedPtr<FJsonObject>* Pos = nullptr;
		if (!(*Start)->TryGetObjectField(TEXT("pos"), Pos) || !Pos->IsValid())
		{
			Error = FString::Printf(TEXT("%s: \"start\" needs a \"pos\""), *Path);
			return false;
		}
		Out.Pos = FVector(static_cast<float>((*Pos)->GetNumberField(TEXT("x"))),
						 static_cast<float>((*Pos)->GetNumberField(TEXT("y"))),
						 static_cast<float>((*Pos)->GetNumberField(TEXT("z"))));
		Out.FacingRad = (*Start)->GetNumberField(TEXT("facing_rad"));

		if (!ReadRows(Root, TEXT("items"), [&](const TSharedPtr<FJsonObject>& Row) {
				FMwStartItem Item;
				if (!Row->TryGetStringField(TEXT("id"), Item.Id))
				{
					return false;
				}
				Item.Count = static_cast<int32>(Row->GetNumberField(TEXT("count")));
				Out.Items.Add(MoveTemp(Item));
				return true;
			}, Error))
		{
			return false;
		}
		if (!ReadRows(Root, TEXT("journal"), [&](const TSharedPtr<FJsonObject>& Row) {
				FMwStartJournal Entry;
				if (!Row->TryGetStringField(TEXT("quest"), Entry.Quest))
				{
					return false;
				}
				Entry.Index = static_cast<int32>(Row->GetNumberField(TEXT("index")));
				Out.Journal.Add(MoveTemp(Entry));
				return true;
			}, Error))
		{
			return false;
		}
		if (!ReadRows(Root, TEXT("globals"), [&](const TSharedPtr<FJsonObject>& Row) {
				FString Id;
				double Value = 0.0;
				if (!Row->TryGetStringField(TEXT("id"), Id) || !ReadNumber(Row, TEXT("value"), Value))
				{
					return false;
				}
				Out.Globals.Add(Id.ToLower(), Value);
				return true;
			}, Error))
		{
			return false;
		}
		if (!ReadRows(Root, TEXT("locals"), [&](const TSharedPtr<FJsonObject>& Row) {
				FMwStartLocal Local;
				if (!Row->TryGetStringField(TEXT("ref"), Local.Ref)
					|| !Row->TryGetStringField(TEXT("name"), Local.Name)
					|| !ReadNumber(Row, TEXT("value"), Local.Value))
				{
					return false;
				}
				Out.Locals.Add(MoveTemp(Local));
				return true;
			}, Error))
		{
			return false;
		}
		if (!ReadRows(Root, TEXT("topics"), [&](const TSharedPtr<FJsonObject>& Row) {
				FString Id;
				if (!Row->TryGetStringField(TEXT("id"), Id))
				{
					return false;
				}
				Out.Topics.Add(MoveTemp(Id));
				return true;
			}, Error))
		{
			return false;
		}
		if (!ReadRows(Root, TEXT("disabled_refs"), [&](const TSharedPtr<FJsonObject>& Row) {
				FString Ref;
				if (!Row->TryGetStringField(TEXT("ref"), Ref))
				{
					return false;
				}
				Out.Disabled.Add(Ref.ToLower());
				return true;
			}, Error))
		{
			return false;
		}

		const TSharedPtr<FJsonObject>* Races = nullptr;
		if (Root->TryGetObjectField(TEXT("race_values"), Races) && Races->IsValid())
		{
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*Races)->Values)
			{
				Out.RaceValues.Add(Pair.Key, static_cast<int32>(Pair.Value->AsNumber()));
			}
		}

		Out.bValid = true;
		return true;
	}

	FMwStartState LoadFromRepository(FString& Error)
	{
		FMwStartState State;
		if (!LoadConfig(DefaultConfigPath(), State, Error))
		{
			UE_LOG(LogMw, Warning, TEXT("start: no state after character creation: %s"), *Error);
			return FMwStartState();
		}
		UE_LOG(LogMw, Display,
			   TEXT("start after chargen: cell=%s pos=%.1f,%.1f,%.1f facing=%.4f items=%d journal=%d globals=%d "
					"locals=%d topics=%d disabled=%d"),
			   *State.Cell, State.Pos.X, State.Pos.Y, State.Pos.Z, State.FacingRad, State.Items.Num(),
			   State.Journal.Num(), State.Globals.Num(), State.Locals.Num(), State.Topics.Num(),
			   State.Disabled.Num());
		return State;
	}
}
