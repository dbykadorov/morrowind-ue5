#include "Data/MwMaterialDesc.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwMaterialDescTest, "MorrowindUE.Data.MaterialDesc", MW_TEST_FLAGS)

bool FMwMaterialDescTest::RunTest(const FString&)
{
	const TSharedPtr<FJsonObject> TextureCases = MwTest::LoadJson(TEXT("textures.json"));
	if (!TestTrue(TEXT("textures.json loads"), TextureCases.IsValid()))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : TextureCases->GetArrayField(TEXT("cases")))
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		TestEqual(Case->GetStringField(TEXT("name")), MwTextureKey(Case->GetStringField(TEXT("name"))), Case->GetStringField(TEXT("key")));
	}
	const TSharedPtr<FJsonObject> MaterialCases = MwTest::LoadJson(TEXT("materials.json"));
	if (!TestTrue(TEXT("materials.json loads"), MaterialCases.IsValid()))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : MaterialCases->GetArrayField(TEXT("cases")))
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const TSharedPtr<FJsonObject> I = Case->GetObjectField(TEXT("info"));
		FMwTextureInfo Info;
		Info.Opaque = I->GetNumberField(TEXT("opaque"));
		Info.Clear = I->GetNumberField(TEXT("clear"));
		Info.Partial = I->GetNumberField(TEXT("partial"));
		const EMwAlpha Mode = MwAlphaMode(Case->GetStringField(TEXT("alpha")), Info);
		const FString Texture = Case->GetStringField(TEXT("texture"));
		TestEqual(Texture + TEXT(" mode"), FString(MwAlphaName(Mode)), Case->GetStringField(TEXT("mode")));
		TestEqual(Texture + TEXT(" instance"), MwInstanceKey(MwTextureKey(Texture), Mode, Case->GetBoolField(TEXT("vertex_colors"))), Case->GetStringField(TEXT("instance")));
	}
	FString Text, Error;
	FFileHelper::LoadFileToString(Text, *FPaths::Combine(MwTest::FixtureDir(), TEXT("cache/meshes/x/box.materials.json")));
	TMap<FName, FMwSlotDesc> Slots;
	TestTrue(TEXT("slots parse"), MwParseSlots(Text, Slots, Error));
	TestEqual(TEXT("slot count"), Slots.Num(), 2);
	TestTrue(TEXT("vertex colours"), Slots.FindRef(TEXT("mw_aaaaaaaaaaaa")).bVertexColors);
	FFileHelper::LoadFileToString(Text, *FPaths::Combine(MwTest::FixtureDir(), TEXT("cache/textures/tx_fixture.json")));
	FMwTextureInfo Info;
	TestTrue(TEXT("info parses"), MwParseTextureInfo(Text, Info, Error));
	TestEqual(TEXT("clear"), Info.Clear, 0.5333, 1e-9);

	// Malformed documents are rejected, never crash, and leave Out untouched.
	const TCHAR* BadSlots[] = {
		TEXT(""), TEXT("not json"), TEXT("[]"), TEXT("{}"), TEXT("{\"slots\": 5}"),
		TEXT("{\"slots\": {\"mw_a\": 5}}"), TEXT("{\"slots\": {\"mw_a\": null}}"),
		TEXT("{\"slots\": {\"mw_ok\": {\"alpha\": \"opaque\"}, \"mw_a\": \"x\"}}"),
	};
	for (const TCHAR* Bad : BadSlots)
	{
		TMap<FName, FMwSlotDesc> Out;
		Out.Add(TEXT("keep"), FMwSlotDesc());
		FString Err;
		TestFalse(FString::Printf(TEXT("bad slots rejected: %s"), Bad), MwParseSlots(Bad, Out, Err));
		TestFalse(TEXT("slots error text"), Err.IsEmpty());
		TestEqual(TEXT("slots Out untouched"), Out.Num(), 1);
	}
	TMap<FName, FMwSlotDesc> Lenient;
	FString Err;
	TestTrue(TEXT("wrong field types tolerated"), MwParseSlots(TEXT("{\"slots\": {\"mw_a\": {\"alpha\": 3, \"texture\": false, \"vertex_colors\": [1]}}}"), Lenient, Err));
	TestEqual(TEXT("wrong-typed slot defaults"), Lenient.FindRef(TEXT("mw_a")).bVertexColors, false);

	const TCHAR* BadInfo[] = {
		TEXT(""), TEXT("not json"), TEXT("[]"), TEXT("{}"), TEXT("{\"alpha\": 5}"), TEXT("{\"alpha\": null}"),
	};
	for (const TCHAR* Bad : BadInfo)
	{
		FMwTextureInfo Out;
		Out.Clear = 0.25;
		FString InfoErr;
		TestFalse(FString::Printf(TEXT("bad info rejected: %s"), Bad), MwParseTextureInfo(Bad, Out, InfoErr));
		TestFalse(TEXT("info error text"), InfoErr.IsEmpty());
		TestEqual(TEXT("info Out untouched"), Out.Clear, 0.25);
	}
	FMwTextureInfo Partial;
	TestTrue(TEXT("missing numbers keep defaults"), MwParseTextureInfo(TEXT("{\"alpha\": {\"clear\": \"x\"}}"), Partial, Err));
	TestEqual(TEXT("default opaque"), Partial.Opaque, 1.0);
	return true;
}
