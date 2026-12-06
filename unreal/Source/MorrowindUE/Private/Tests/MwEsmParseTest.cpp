#include "Data/MwEsmParse.h"
#include "Data/MwEsmReader.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwEsmParseTest, "MorrowindUE.Data.EsmParse", MW_TEST_FLAGS)

bool FMwEsmParseTest::RunTest(const FString&)
{
    FString JsonText;
    FString JsonPath = FPaths::Combine(MwTest::FixtureDir(), TEXT("esm/parse_expected.json"));
    if (!FFileHelper::LoadFileToString(JsonText, *JsonPath))
    {
        TestTrue(TEXT("load parse_expected.json"), false);
        return false;
    }
    TSharedPtr<FJsonValue> Root;
    TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
    if (!FJsonSerializer::Deserialize(Reader, Root) || Root->Type != EJson::Array)
    {
        TestTrue(TEXT("parse json"), false);
        return false;
    }
    TArray<TSharedPtr<FJsonValue>> ExpectedArr = Root->AsArray();
    FString Error;
    int32 Index = 0;
    bool bOk = true;
    auto Visit = [&](const FMwEsmRecord& Rec)
    {
        if (Index >= ExpectedArr.Num())
        {
            return true;
        }
        TSharedPtr<FJsonObject> Exp = ExpectedArr[Index]->AsObject();
        FString Type = Exp->GetStringField(TEXT("type"));
        if (Rec.Type != Type)
        {
            TestTrue(FString::Printf(TEXT("record %d type"), Index), false);
            bOk = false;
        }
        if (Type == TEXT("STAT") || Type == TEXT("MISC"))
        {
            FString Id;
            FString Model;
            bool bRes = MwEsmObjectOf(Rec, Id, Model);
            TestTrue(FString::Printf(TEXT("record %d object of"), Index), bRes);
            if (Exp->HasField(TEXT("object_id_lower")))
            {
                TestEqual(FString::Printf(TEXT("record %d object id"), Index), Id, Exp->GetStringField(TEXT("object_id_lower")));
            }
            if (Exp->HasField(TEXT("object_model")))
            {
                TestEqual(FString::Printf(TEXT("record %d object model"), Index), Model, Exp->GetStringField(TEXT("object_model")));
            }
        }
        if (Type == TEXT("LIGH"))
        {
            FString Id;
            int32 Radius;
            FIntVector Color;
            int32 Flags;
            bool bRes = MwEsmLightOf(Rec, Id, Radius, Color, Flags);
            TestTrue(FString::Printf(TEXT("record %d light of"), Index), bRes);
            if (Exp->HasField(TEXT("light_id_lower")))
            {
                TestEqual(FString::Printf(TEXT("record %d light id"), Index), Id, Exp->GetStringField(TEXT("light_id_lower")));
            }
            if (Exp->HasField(TEXT("light_radius")))
            {
                TestEqual(FString::Printf(TEXT("record %d light radius"), Index), Radius, (int32)Exp->GetNumberField(TEXT("light_radius")));
            }
            if (Exp->HasField(TEXT("light_flags")))
            {
                TestEqual(FString::Printf(TEXT("record %d light flags"), Index), Flags, (int32)Exp->GetNumberField(TEXT("light_flags")));
            }
            if (Exp->HasField(TEXT("light_color")))
            {
                TArray<TSharedPtr<FJsonValue>> Arr = Exp->GetArrayField(TEXT("light_color"));
                TestEqual(FString::Printf(TEXT("record %d light color r"), Index), Color.X, (int32)Arr[0]->AsNumber());
                TestEqual(FString::Printf(TEXT("record %d light color g"), Index), Color.Y, (int32)Arr[1]->AsNumber());
                TestEqual(FString::Printf(TEXT("record %d light color b"), Index), Color.Z, (int32)Arr[2]->AsNumber());
            }
        }
        if (Type == TEXT("CELL"))
        {
            FMwEsmCellHeader H = MwEsmCellHeaderOf(Rec);
            if (Exp->HasField(TEXT("cell_header_valid")))
            {
                TestEqual(FString::Printf(TEXT("record %d cell valid"), Index), H.bValid, Exp->GetBoolField(TEXT("cell_header_valid")));
            }
            if (Exp->HasField(TEXT("cell_header_flags")))
            {
                TestEqual(FString::Printf(TEXT("record %d cell flags"), Index), H.Flags, Exp->GetNumberField(TEXT("cell_header_flags")));
            }
            if (Exp->HasField(TEXT("cell_header_name")))
            {
                TestEqual(FString::Printf(TEXT("record %d cell name"), Index), H.Name, Exp->GetStringField(TEXT("cell_header_name")));
            }
            if (Exp->HasField(TEXT("cell_refs")))
            {
                TArray<FMwEsmRef> Refs = MwEsmCellRefsOf(Rec);
                TArray<TSharedPtr<FJsonValue>> RefArr = Exp->GetArrayField(TEXT("cell_refs"));
                TestEqual(FString::Printf(TEXT("record %d refs count"), Index), Refs.Num(), RefArr.Num());
                for (int32 i = 0; i < Refs.Num() && i < RefArr.Num(); ++i)
                {
                    TSharedPtr<FJsonObject> RefExp = RefArr[i]->AsObject();
                    const FMwEsmRef& R = Refs[i];
                    TestEqual(FString::Printf(TEXT("record %d ref %d frmr"), Index, i), R.Frmr, (int32)RefExp->GetNumberField(TEXT("frmr")));
                    TestEqual(FString::Printf(TEXT("record %d ref %d base_id"), Index, i), R.BaseId, RefExp->GetStringField(TEXT("base_id")));
                    TestEqual(FString::Printf(TEXT("record %d ref %d scale"), Index, i), R.Scale, RefExp->GetNumberField(TEXT("scale")));
                    TestEqual(FString::Printf(TEXT("record %d ref %d has_door"), Index, i), R.bHasDoor, RefExp->GetBoolField(TEXT("has_door")));
                    TestEqual(FString::Printf(TEXT("record %d ref %d deleted"), Index, i), R.bDeleted, RefExp->GetBoolField(TEXT("deleted")));
                    if (Exp->HasField(TEXT("moved_to")) || RefExp->HasField(TEXT("moved_to")))
                    {
                        if (R.MovedTo.IsSet())
                        {
                            TestEqual(FString::Printf(TEXT("record %d ref %d moved_to x"), Index, i), R.MovedTo->X, (int32)RefExp->GetArrayField(TEXT("moved_to"))[0]->AsNumber());
                            TestEqual(FString::Printf(TEXT("record %d ref %d moved_to y"), Index, i), R.MovedTo->Y, (int32)RefExp->GetArrayField(TEXT("moved_to"))[1]->AsNumber());
                        }
                        else
                        {
                            TestTrue(FString::Printf(TEXT("record %d ref %d moved_to unset"), Index, i), true);
                        }
                    }
                }
            }
            if (Exp->HasField(TEXT("cell_env")))
            {
                FMwEsmCellEnv Env = MwEsmCellEnvOf(Rec);
                TSharedPtr<FJsonObject> EnvExp = Exp->GetObjectField(TEXT("cell_env"));
                TestEqual(FString::Printf(TEXT("record %d env ambient x"), Index), Env.Ambient.X, (float)EnvExp->GetNumberField(TEXT("ambient_x")));
                TestEqual(FString::Printf(TEXT("record %d env ambient y"), Index), Env.Ambient.Y, (float)EnvExp->GetNumberField(TEXT("ambient_y")));
                TestEqual(FString::Printf(TEXT("record %d env ambient z"), Index), Env.Ambient.Z, (float)EnvExp->GetNumberField(TEXT("ambient_z")));
                TestEqual(FString::Printf(TEXT("record %d env sunlight x"), Index), Env.Sunlight.X, (float)EnvExp->GetNumberField(TEXT("sunlight_x")));
                TestEqual(FString::Printf(TEXT("record %d env sunlight y"), Index), Env.Sunlight.Y, (float)EnvExp->GetNumberField(TEXT("sunlight_y")));
                TestEqual(FString::Printf(TEXT("record %d env sunlight z"), Index), Env.Sunlight.Z, (float)EnvExp->GetNumberField(TEXT("sunlight_z")));
                TestEqual(FString::Printf(TEXT("record %d env fog x"), Index), Env.FogColor.X, (float)EnvExp->GetNumberField(TEXT("fog_x")));
                TestEqual(FString::Printf(TEXT("record %d env fog y"), Index), Env.FogColor.Y, (float)EnvExp->GetNumberField(TEXT("fog_y")));
                TestEqual(FString::Printf(TEXT("record %d env fog z"), Index), Env.FogColor.Z, (float)EnvExp->GetNumberField(TEXT("fog_z")));
                TestEqual(FString::Printf(TEXT("record %d env fog density"), Index), Env.FogDensity, (float)EnvExp->GetNumberField(TEXT("fog_density")));
                if (Env.WaterHeight.IsSet())
                {
                    TestEqual(FString::Printf(TEXT("record %d env water height"), Index), *Env.WaterHeight, (double)EnvExp->GetNumberField(TEXT("water_height")));
                }
                else
                {
                    TestTrue(FString::Printf(TEXT("record %d env water unset"), Index), !Env.WaterHeight.IsSet());
                }
            }
        }
        if (Type == TEXT("LAND"))
        {
            FMwEsmLand Land;
            bool bRes = MwEsmLandOf(Rec, Land);
            if (Exp->HasField(TEXT("land_exists")))
            {
                TestEqual(FString::Printf(TEXT("record %d land exists"), Index), bRes, Exp->GetBoolField(TEXT("land_exists")));
            }
            else
            {
                TestTrue(FString::Printf(TEXT("record %d land of"), Index), bRes);
            }
            if (bRes && Exp->HasField(TEXT("land_grid")))
            {
                TArray<TSharedPtr<FJsonValue>> Arr = Exp->GetArrayField(TEXT("land_grid"));
                TestEqual(FString::Printf(TEXT("record %d land grid x"), Index), Land.Grid.X, (int32)Arr[0]->AsNumber());
                TestEqual(FString::Printf(TEXT("record %d land grid y"), Index), Land.Grid.Y, (int32)Arr[1]->AsNumber());
            }
        }
        if (Type == TEXT("LTEX"))
        {
            int32 Idx;
            FString Tex;
            bool bRes = MwEsmLandTextureOf(Rec, Idx, Tex);
            TestTrue(FString::Printf(TEXT("record %d land texture"), Index), bRes);
            if (Exp->HasField(TEXT("land_texture_index")))
            {
                TestEqual(FString::Printf(TEXT("record %d land texture index"), Index), Idx, (int32)Exp->GetNumberField(TEXT("land_texture_index")));
            }
            if (Exp->HasField(TEXT("land_texture")))
            {
                TestEqual(FString::Printf(TEXT("record %d land texture"), Index), Tex, Exp->GetStringField(TEXT("land_texture")));
            }
        }
        Index++;
        return true;
    };
    FString ESMPath = FPaths::Combine(MwTest::FixtureDir(), TEXT("esm/parse.esm"));
    bool bRead = MwForEachEsmRecord(ESMPath, Visit, Error);
    TestTrue(TEXT("read parse.esm"), bRead);
    if (Index != ExpectedArr.Num())
    {
        TestTrue(TEXT("record count match"), false);
        bOk = false;
    }
    return bOk;
}
