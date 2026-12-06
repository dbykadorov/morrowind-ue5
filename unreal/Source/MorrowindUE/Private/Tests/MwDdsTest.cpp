/* MwDdsTest.cpp */
#include "Data/MwDds.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwDdsTest, "MorrowindUE.Data.Dds", MW_TEST_FLAGS)

bool FMwDdsTest::RunTest(const FString&)
{
    FString Base = MwTest::FixtureDir() + TEXT("/dds/");
    TArray<FString> Files = {
        Base + TEXT("dxt1_12x8.dds"),
        Base + TEXT("dxt3_12x8.dds"),
        Base + TEXT("dxt5_12x8.dds"),
        Base + TEXT("rgba_uncompressed.dds"),
        Base + TEXT("dxt1_5x3.dds")
    };
    TArray<FString> Bad = {
        Base + TEXT("truncated.dds"),
        Base + TEXT("dx10.dds")
    };

    TSharedPtr<FJsonObject> ExpectedRoot = MwTest::LoadJson(TEXT("dds/expected.json"));
    if (!ExpectedRoot)
    {
        AddError(TEXT("Expected json load failed"));
        return false;
    }

    auto FormatFromString = [](const FString& S) -> EMwDdsFormat
    {
        if (S == TEXT("BC1")) return EMwDdsFormat::BC1;
        if (S == TEXT("BC2")) return EMwDdsFormat::BC2;
        if (S == TEXT("BC3")) return EMwDdsFormat::BC3;
        if (S == TEXT("BGRA8")) return EMwDdsFormat::BGRA8;
        if (S == TEXT("RGBA8")) return EMwDdsFormat::RGBA8;
        if (S == TEXT("BGR8")) return EMwDdsFormat::BGR8;
        return EMwDdsFormat::Unsupported;
    };

    auto ParseHex = [](const FString& Hex) -> TArray<uint8>
    {
        TArray<uint8> Out;
        int32 Len = Hex.Len();
        for (int32 i = 0; i + 1 < Len; i += 2)
        {
            int32 Val = 0;
            for (int32 j = 0; j < 2; ++j)
            {
                TCHAR C = Hex[i + j];
                int32 Digit = 0;
                if (C >= '0' && C <= '9') Digit = C - '0';
                else if (C >= 'a' && C <= 'f') Digit = 10 + C - 'a';
                else if (C >= 'A' && C <= 'F') Digit = 10 + C - 'A';
                else Digit = 0;
                Val = Val * 16 + Digit;
            }
            Out.Add(static_cast<uint8>(Val));
        }
        return Out;
    };

    for (auto& File : Files)
    {
        TArray<uint8> Bytes;
        if (!FFileHelper::LoadFileToArray(Bytes, *File))
        {
            AddError(TEXT("Load failed"));
            continue;
        }
        FMwDds Dds;
        FString Error;
        if (!MwParseDds(MakeArrayView(Bytes), Dds, Error))
        {
            AddError(TEXT("Parse failed"));
            continue;
        }

        FString FileName = FPaths::GetCleanFilename(File);
        TSharedPtr<FJsonObject> ExpObj = ExpectedRoot->GetObjectField(*FileName);
        if (!ExpObj)
        {
            AddError(FString::Printf(TEXT("Expected entry missing for %s"), *FileName));
            continue;
        }

        FString ExpFmtStr = ExpObj->GetStringField(TEXT("format"));
        EMwDdsFormat ExpFmt = FormatFromString(ExpFmtStr);
        if (Dds.Format != ExpFmt)
        {
            AddError(FString::Printf(TEXT("%s format mismatch: got %d expected %d"), *FileName, (int)Dds.Format, (int)ExpFmt));
        }

        TArray<TSharedPtr<FJsonValue>> ExpMips = ExpObj->GetArrayField(TEXT("mips"));
        if (Dds.Mips.Num() != ExpMips.Num())
        {
            AddError(FString::Printf(TEXT("%s mip count mismatch"), *FileName));
        }
        int32 MinCount = FMath::Min(Dds.Mips.Num(), ExpMips.Num());
        for (int32 i = 0; i < MinCount; ++i)
        {
            TSharedPtr<FJsonObject> MipObj = ExpMips[i]->AsObject();
            int32 ExpW = MipObj->GetIntegerField(TEXT("width"));
            int32 ExpH = MipObj->GetIntegerField(TEXT("height"));
            if (Dds.Mips[i].Width != ExpW || Dds.Mips[i].Height != ExpH)
            {
                AddError(FString::Printf(TEXT("%s mip %d size mismatch"), *FileName, i));
            }
        }

        TArray<uint8> Out;
        if (!MwDecodeDdsMip(Dds, 0, Out, Error))
        {
            AddError(FString::Printf(TEXT("%s decode failed"), *FileName));
            continue;
        }

        int32 W = Dds.Mips[0].Width;
        int32 H = Dds.Mips[0].Height;
        int32 ExpectedSize = W * H * 4;
        if (Out.Num() != ExpectedSize)
        {
            AddError(FString::Printf(TEXT("%s output size mismatch: got %d expected %d"), *FileName, Out.Num(), ExpectedSize));
        }

        // The top mip matches the Pillow decoding within 1 per channel.
        {
            FString HexStr = ExpObj->GetStringField(TEXT("top_mip_hex"));
            TArray<uint8> ExpectedBytes = ParseHex(HexStr);
            for (int32 i = 0; i < ExpectedSize && i < Out.Num() && i < ExpectedBytes.Num(); ++i)
            {
                int32 Diff = FMath::Abs((int32)Out[i] - (int32)ExpectedBytes[i]);
                if (Diff > 1)
                {
                    int32 Pixel = i / 4;
                    int32 X = Pixel % W;
                    int32 Y = Pixel / W;
                    int32 Channel = i % 4;
                    AddError(FString::Printf(TEXT("%s mismatch at x=%d y=%d channel=%d got %d expected %d"), *FileName, X, Y, Channel, Out[i], ExpectedBytes[i]));
                    break;
                }
            }
        }

        if (FileName == TEXT("dxt1_5x3.dds"))
        {
            if (Out.Num() != 5 * 3 * 4)
            {
                AddError(TEXT("dxt1_5x3 size incorrect"));
            }
        }
    }

    for (auto& File : Bad)
    {
        TArray<uint8> Bytes;
        if (!FFileHelper::LoadFileToArray(Bytes, *File))
        {
            AddError(TEXT("Load bad failed"));
            continue;
        }
        FMwDds Dds;
        FString Error;
        bool Ok = MwParseDds(MakeArrayView(Bytes), Dds, Error);
        if (Ok)
        {
            AddError(FString::Printf(TEXT("Bad file %s accepted"), *FPaths::GetBaseFilename(File)));
        }
        if (Error.IsEmpty())
        {
            AddError(FString::Printf(TEXT("Bad file %s error empty"), *FPaths::GetBaseFilename(File)));
        }
    }

    return true;
}
