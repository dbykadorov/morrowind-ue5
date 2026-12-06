#include "Data/MwEsmReader.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwEsmReaderTest, "MorrowindUE.Data.EsmReader", MW_TEST_FLAGS)

bool FMwEsmReaderTest::RunTest(const FString&)
{
	// We'll load file manually
	FString Text;
	FString Path = FPaths::Combine(MwTest::FixtureDir(), TEXT("esm/mini_expected.json"));
	FFileHelper::LoadFileToString(Text, *Path);
	TSharedPtr<FJsonValue> Root;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
	if (!FJsonSerializer::Deserialize(Reader, Root))
	{
		TestTrue(TEXT("JSON parse"), false);
		return false;
	}
	TArray<TSharedPtr<FJsonValue>> Records;
	if (Root->Type == EJson::Array)
	{
		Records = Root->AsArray();
	}
	else
	{
		TestTrue(TEXT("root is array"), false);
		return false;
	}

	TArray<FMwEsmRecord> Actual;
	FString Error;
	bool Ok = MwForEachEsmRecord(FPaths::Combine(MwTest::FixtureDir(), TEXT("esm/mini.esm")), [&](const FMwEsmRecord& Rec) {
		Actual.Add(Rec);
		return true;
	}, Error);
	TestTrue(TEXT("mini.esm read ok"), Ok);
	TestEqual(TEXT("record count"), Actual.Num(), Records.Num());
	for (int32 i = 0; i < Actual.Num() && i < Records.Num(); ++i)
	{
		const FMwEsmRecord& Rec = Actual[i];
		const TSharedPtr<FJsonObject> Exp = Records[i]->AsObject();
		TestEqual(FString::Printf(TEXT("record %d type"), i), Rec.Type, Exp->GetStringField(TEXT("type")));
		TestEqual(FString::Printf(TEXT("record %d flags"), i), Rec.Flags, Exp->GetNumberField(TEXT("flags")));
		const TArray<TSharedPtr<FJsonValue>> Subs = Exp->GetArrayField(TEXT("subs"));
		TArray<FMwEsmSub> SubList = MwEsmSubrecords(Rec.Data);
		TestEqual(FString::Printf(TEXT("record %d sub count"), i), SubList.Num(), Subs.Num());
		for (int32 j = 0; j < SubList.Num() && j < Subs.Num(); ++j)
		{
			const FMwEsmSub& Sub = SubList[j];
			const TSharedPtr<FJsonObject> SubExp = Subs[j]->AsObject();
			TestEqual(FString::Printf(TEXT("record %d sub %d type"), i, j), Sub.Type, SubExp->GetStringField(TEXT("type")));
			TestEqual(FString::Printf(TEXT("record %d sub %d size"), i, j), Sub.Size, (int32)SubExp->GetNumberField(TEXT("size")));
			// Verify payload hex
			FString Hex;
			int32 Start = Sub.Offset;
			int32 End = FMath::Min<int32>(Start + Sub.Size, Rec.Data.Num());
			for (int32 k = Start; k < End; ++k)
			{
				Hex += FString::Printf(TEXT("%02x"), Rec.Data[k]);
			}
			TestTrue(FString::Printf(TEXT("record %d sub %d hex"), i, j), Hex.Equals(SubExp->GetStringField(TEXT("hex")), ESearchCase::CaseSensitive));

		}
	}

	// Test truncated file
	FString TruncError;
	bool TruncOk = MwForEachEsmRecord(FPaths::Combine(MwTest::FixtureDir(), TEXT("esm/truncated.esm")), [&](const FMwEsmRecord& Rec) {
		return true;
	}, TruncError);
	TestFalse(TEXT("truncated read fails"), TruncOk);
	TestTrue(TEXT("truncated error contains runs past"), TruncError.Contains(TEXT("runs past the end")));

	// Test MwEsmString on NAME of MISC using expected name from JSON
	FString MiscName;
	FString ExpectedMiscName;
	for (int32 i = 0; i < Records.Num(); ++i)
	{
		const TSharedPtr<FJsonObject> Obj = Records[i]->AsObject();
		if (Obj->GetStringField(TEXT("type")) == TEXT("MISC"))
		{
			if (Obj->HasField(TEXT("name")))
			{
				ExpectedMiscName = Obj->GetStringField(TEXT("name"));
			}
			break;
		}
	}
	MwForEachEsmRecord(FPaths::Combine(MwTest::FixtureDir(), TEXT("esm/mini.esm")), [&](const FMwEsmRecord& Rec) {
		if (Rec.Type == TEXT("MISC"))
		{
			TArray<FMwEsmSub> Subs = MwEsmSubrecords(Rec.Data);
			for (const FMwEsmSub& Sub : Subs)
			{
				if (Sub.Type == TEXT("NAME"))
				{
					MiscName = MwEsmString(Rec.Data, Sub);
				}
			}
		}
		return true;
	}, Error);
	TestTrue(TEXT("MISC NAME string"), !ExpectedMiscName.IsEmpty() && MiscName.Equals(ExpectedMiscName, ESearchCase::CaseSensitive));
	return true;
}
