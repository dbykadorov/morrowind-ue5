#include "Data/MwBsa.h"
#include "Data/MwDataFiles.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwBsaTest, "MorrowindUE.Data.Bsa", MW_TEST_FLAGS)

bool FMwBsaTest::RunTest(const FString&)
{
	// Load expected JSON
	FString JsonPath = FPaths::Combine(MwTest::FixtureDir(), TEXT("bsa/expected.json"));
	FString JsonText;
	if (!FFileHelper::LoadFileToString(JsonText, *JsonPath))
	{
		TestTrue(TEXT("load expected json"), false);
		return false;
	}
	TSharedPtr<FJsonValue> Root;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
	if (!FJsonSerializer::Deserialize(Reader, Root))
	{
		TestTrue(TEXT("json parse"), false);
		return false;
	}
	TSharedPtr<FJsonObject> Obj = Root->AsObject();

	// Test a.bsa
	FString APath = FPaths::Combine(MwTest::FixtureDir(), TEXT("bsa/a.bsa"));
	FString Error;
	FMwBsa A;
	bool Ok = A.Open(APath, Error);
	TestTrue(TEXT("a.bsa open"), Ok);
	if (!Ok)
	{
		TestTrue(TEXT("a.bsa error"), false);
		return false;
	}
	TArray<FString> ANames = A.Names();
	TSharedPtr<FJsonObject> AExp = Obj->GetObjectField(TEXT("a.bsa"));
	TArray<TSharedPtr<FJsonValue>> AExpNames = AExp->GetArrayField(TEXT("names"));
	TestEqual(TEXT("a.bsa name count"), ANames.Num(), AExpNames.Num());
	for (int32 I = 0; I < ANames.Num() && I < AExpNames.Num(); ++I)
	{
		FString Name = ANames[I];
		FString ExpName = AExpNames[I]->AsString();
		TestEqual(FString::Printf(TEXT("a.bsa name %d"), I), Name, ExpName);
		TArray<uint8> Data;
		bool ReadOk = A.Read(Name, Data);
		TestTrue(FString::Printf(TEXT("a.bsa read %s"), *Name), ReadOk);
		if (ReadOk)
		{
			FString Hex;
			for (uint8 Byte : Data)
			{
				Hex += FString::Printf(TEXT("%02x"), Byte);
			}
			TSharedPtr<FJsonObject> Files = AExp->GetObjectField(TEXT("files"));
			FString ExpHex = Files->GetStringField(Name);
			TestEqual(FString::Printf(TEXT("a.bsa hex %s"), *Name), Hex, ExpHex);
		}
	}

	// Test b.bsa
	FString BPath = FPaths::Combine(MwTest::FixtureDir(), TEXT("bsa/b.bsa"));
	FMwBsa B;
	Ok = B.Open(BPath, Error);
	TestTrue(TEXT("b.bsa open"), Ok);
	TArray<FString> BNames = B.Names();
	TSharedPtr<FJsonObject> BExp = Obj->GetObjectField(TEXT("b.bsa"));
	TArray<TSharedPtr<FJsonValue>> BExpNames = BExp->GetArrayField(TEXT("names"));
	TestEqual(TEXT("b.bsa name count"), BNames.Num(), BExpNames.Num());

	// Test bad.bsa fails
	FString BadPath = FPaths::Combine(MwTest::FixtureDir(), TEXT("bsa/bad.bsa"));
	FMwBsa Bad;
	Ok = Bad.Open(BadPath, Error);
	TestFalse(TEXT("bad.bsa open fails"), Ok);
	TestTrue(TEXT("bad.bsa error non-empty"), !Error.IsEmpty());
	TestTrue(TEXT("bad.bsa error contains path"), Error.Contains(BadPath));

	// Test empty.bsa with zero files
	FString EmptyPath = FPaths::Combine(MwTest::FixtureDir(), TEXT("bsa/empty.bsa"));
	FMwBsa Empty;
	Ok = Empty.Open(EmptyPath, Error);
	TestTrue(TEXT("empty.bsa open"), Ok);
	TestEqual(TEXT("empty.bsa name count"), Empty.Names().Num(), 0);

	// Test DataFiles lookup
	FString DataDir = FPaths::Combine(MwTest::FixtureDir(), TEXT("bsa"), TEXT("data"));
	TArray<FString> ArchivePaths;
	ArchivePaths.Add(APath);
	ArchivePaths.Add(BPath);
	FMwDataFiles DF;
	Ok = DF.Open(DataDir, ArchivePaths, Error);
	TestTrue(TEXT("DataFiles open"), Ok);
	TSharedPtr<FJsonObject> Lookup = Obj->GetObjectField(TEXT("lookup"));
	TArray<FString> AllNames;
	for (const FString& N : ANames)
	{
		AllNames.Add(N);
	}
	for (const FString& N : BNames)
	{
		if (!AllNames.Contains(N))
		{
			AllNames.Add(N);
		}
	}
	for (const FString& Name : AllNames)
	{
		TSharedPtr<FJsonObject> Entry = Lookup->GetObjectField(Name);
		FString ExpSource = Entry->GetStringField(TEXT("source"));
		FString Src = DF.SourceOf(Name);
		TestEqual(FString::Printf(TEXT("source %s"), *Name), Src, ExpSource);
		TArray<uint8> Data;
		bool ReadOk = DF.Read(Name, Data);
		if (!ExpSource.IsEmpty())
		{
			TestTrue(FString::Printf(TEXT("read %s"), *Name), ReadOk);
			FString Hex;
			for (uint8 Byte : Data)
			{
				Hex += FString::Printf(TEXT("%02x"), Byte);
			}
			FString ExpHex = Entry->GetStringField(TEXT("hex"));
			TestEqual(FString::Printf(TEXT("hex %s"), *Name), Hex, ExpHex);
		}
		else
		{
			TestFalse(FString::Printf(TEXT("read missing %s"), *Name), ReadOk);
		}
	}
	return true;
}
