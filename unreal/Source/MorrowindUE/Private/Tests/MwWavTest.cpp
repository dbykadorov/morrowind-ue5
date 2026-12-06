#include "Data/MwWav.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

static int32 WavHexDigit(TCHAR C)
{
	if (C >= TEXT('0') && C <= TEXT('9'))
	{
		return C - TEXT('0');
	}
	if (C >= TEXT('a') && C <= TEXT('f'))
	{
		return 10 + C - TEXT('a');
	}
	if (C >= TEXT('A') && C <= TEXT('F'))
	{
		return 10 + C - TEXT('A');
	}
	return 0;
}

static TArray<uint8> WavHexToBytes(const FString& Hex)
{
	TArray<uint8> Out;
	for (int32 i = 0; i + 1 < Hex.Len(); i += 2)
	{
		Out.Add(static_cast<uint8>(WavHexDigit(Hex[i]) * 16 + WavHexDigit(Hex[i + 1])));
	}
	return Out;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwWavTest, "MorrowindUE.Data.Wav", MW_TEST_FLAGS)

bool FMwWavTest::RunTest(const FString&)
{
	const TSharedPtr<FJsonObject> Json = MwTest::LoadJson(TEXT("wav.json"));
	if (!TestNotNull(TEXT("wav.json"), Json.Get()))
	{
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* Files = nullptr;
	if (!Json->TryGetArrayField(TEXT("files"), Files) || Files->Num() < 10)
	{
		TestTrue(TEXT("files"), false);
		return false;
	}

	int32 ParsedCount = 0;
	int32 ErrorCount = 0;

	for (const TSharedPtr<FJsonValue>& Value : *Files)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("wav case"), Exp.Get()))
		{
			continue;
		}

		const FString Case = FString::Printf(TEXT("wav %s"), *Exp->GetStringField(TEXT("name")));
		const TArray<uint8> Bytes = WavHexToBytes(Exp->GetStringField(TEXT("hex")));
		FMwWav Wav;
		FString Error;

		if (Exp->HasTypedField<EJson::String>(TEXT("error")))
		{
			++ErrorCount;
			if (!TestFalse(Case + TEXT(" is rejected"), MwParseWav(Bytes, Wav, Error)))
			{
				continue;
			}
			TestEqual(Case + TEXT(" error"), Error, Exp->GetStringField(TEXT("error")));
			continue;
		}

		++ParsedCount;
		if (!TestTrue(Case + TEXT(" parses"), MwParseWav(Bytes, Wav, Error)))
		{
			continue;
		}
		TestEqual(Case + TEXT(" channels"), Wav.Channels, static_cast<int32>(Exp->GetNumberField(TEXT("channels"))));
		TestEqual(Case + TEXT(" rate"), Wav.Rate, static_cast<int32>(Exp->GetNumberField(TEXT("rate"))));
		TestEqual(Case + TEXT(" frames"), Wav.Frames, static_cast<int32>(Exp->GetNumberField(TEXT("frames"))));

		const TArray<TSharedPtr<FJsonValue>>* Samples = nullptr;
		if (!Exp->TryGetArrayField(TEXT("samples"), Samples))
		{
			TestTrue(Case + TEXT(" samples"), false);
			continue;
		}
		if (!TestEqual(Case + TEXT(" sample count"), Wav.Samples.Num(), Samples->Num()))
		{
			continue;
		}
		for (int32 i = 0; i < Samples->Num(); ++i)
		{
			TestEqual(FString::Printf(TEXT("%s sample %d"), *Case, i), static_cast<int32>(Wav.Samples[i]), static_cast<int32>((*Samples)[i]->AsNumber()));
		}
		TestEqual(Case + TEXT(" peak"), MwWavPeak(Wav), static_cast<int32>(Exp->GetNumberField(TEXT("peak"))));
	}

	TestTrue(TEXT("cases that parse"), ParsedCount > 0);
	TestTrue(TEXT("cases that fail"), ErrorCount > 0);
	return true;
}
