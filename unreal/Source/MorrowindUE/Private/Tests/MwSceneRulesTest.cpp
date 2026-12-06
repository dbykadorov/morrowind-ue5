#include "Data/MwSceneRules.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwSceneRulesTest, "MorrowindUE.Data.SceneRules", MW_TEST_FLAGS)

bool FMwSceneRulesTest::RunTest(const FString&)
{
	const TSharedPtr<FJsonObject> Json = MwTest::LoadJson(TEXT("scene_rules.json"));
	if (!TestNotNull(TEXT("scene_rules.json"), Json.Get()))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : Json->GetArrayField(TEXT("cases")))
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const FString Model = Case->GetStringField(TEXT("model_path"));
		TSet<FString> Skip;
		for (const TSharedPtr<FJsonValue>& S : Case->GetArrayField(TEXT("skip_models")))
		{
			Skip.Add(S->AsString());
		}
		TSet<FString> NoCollision;
		for (const TSharedPtr<FJsonValue>& N : Case->GetArrayField(TEXT("no_collision_models")))
		{
			NoCollision.Add(N->AsString());
		}
		TestEqual(Model + TEXT(" key"), MwModelKey(Model), Case->GetStringField(TEXT("key")));
		if (!Case->GetStringField(TEXT("key")).IsEmpty())
		{
			TestEqual(Model + TEXT(" glb"), MwGlbKey(MwModelKey(Model)), Case->GetStringField(TEXT("glb")));
		}
		const FString Expected = Case->HasTypedField<EJson::Null>(TEXT("reason")) ? FString(TEXT("")) : Case->GetStringField(TEXT("reason"));
		TestEqual(Model + TEXT(" reason"), FString(MwSkipName(MwSkipReason(Case->GetStringField(TEXT("record_type")), Model, Skip))), Expected);
		TestEqual(Model + TEXT(" collision"), MwHasCollision(Case->GetStringField(TEXT("record_type")), Model, NoCollision), Case->GetBoolField(TEXT("collision")));
	}
	TestEqual(TEXT("terrain key"), MwTerrainKey(FIntPoint(-2, -9)), FString(TEXT("terrain/terrain_-2_-9.glb")));
	return true;
}
