#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace MwTest
{
	// <repo>/tests/fixtures/runtime: the project lives in <repo>/unreal.
	inline FString FixtureDir()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT(".."), TEXT("tests"), TEXT("fixtures"), TEXT("runtime")));
	}

	inline TSharedPtr<FJsonObject> LoadJson(const FString& RelPath)
	{
		FString Text;
		TSharedPtr<FJsonObject> Json;
		if (FFileHelper::LoadFileToString(Text, *FPaths::Combine(FixtureDir(), RelPath)))
		{
			FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json);
		}
		return Json;
	}

	inline FVector Vec(const TArray<TSharedPtr<FJsonValue>>& A)
	{
		return FVector(A[0]->AsNumber(), A[1]->AsNumber(), A[2]->AsNumber());
	}

	// The "hex" field of a fixture: the bytes of a record, as tests/runtime_fixtures.py writes them.
	inline TArray<uint8> HexToBytes(const FString& Hex)
	{
		auto Digit = [](TCHAR C) -> int32 {
			if (C >= TEXT('0') && C <= TEXT('9')) { return C - TEXT('0'); }
			if (C >= TEXT('a') && C <= TEXT('f')) { return 10 + C - TEXT('a'); }
			if (C >= TEXT('A') && C <= TEXT('F')) { return 10 + C - TEXT('A'); }
			return 0;
		};
		TArray<uint8> Out;
		for (int32 I = 0; I + 1 < Hex.Len(); I += 2)
		{
			Out.Add(static_cast<uint8>(Digit(Hex[I]) * 16 + Digit(Hex[I + 1])));
		}
		return Out;
	}
}

#define MW_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
