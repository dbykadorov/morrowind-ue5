#include "Data/MwLegacyImage.h"
#include "Data/MwImage.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwLegacyImageTest, "MorrowindUE.Data.LegacyImage", MW_TEST_FLAGS)

bool FMwLegacyImageTest::RunTest(const FString&)
{
	TSharedPtr<FJsonObject> Expected = MwTest::LoadJson(TEXT("legacy/expected.json"));
	if (!Expected.IsValid())
	{
		AddError(TEXT("Failed to load legacy/expected.json"));
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>& Files = Expected->GetArrayField(TEXT("files"));
	for (const TSharedPtr<FJsonValue>& V : Files)
	{
		const TSharedPtr<FJsonObject> E = V->AsObject();
		FString Filename = E->GetStringField(TEXT("filename"));
		bool FailExpected = E->GetBoolField(TEXT("fail"));
		FString Path = FPaths::Combine(MwTest::FixtureDir(), TEXT("legacy"), Filename);
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *Path))
		{
			AddError(FString::Printf(TEXT("Failed to load %s"), *Filename));
			return false;
		}
		FMwImage Image;
		FString Error;
		bool Ok = false;
		if (Filename.EndsWith(TEXT(".tga")))
		{
			Ok = MwDecodeTga(TConstArrayView<uint8>(Bytes.GetData(), Bytes.Num()), Image, Error);
		}
		else if (Filename.EndsWith(TEXT(".bmp")))
		{
			Ok = MwDecodeBmp(TConstArrayView<uint8>(Bytes.GetData(), Bytes.Num()), Image, Error);
		}
		else
		{
			AddError(FString::Printf(TEXT("Unknown extension for %s"), *Filename));
			return false;
		}
		if (FailExpected)
		{
			TestFalse(TEXT("decode should fail") + Filename, Ok);
			TestFalse(TEXT("error text present") + Filename, Error.IsEmpty());
			continue;
		}
		TestTrue(TEXT("decode succeeds") + Filename, Ok);
		if (!Ok)
		{
			AddError(FString::Printf(TEXT("Decode failed for %s: %s"), *Filename, *Error));
			return false;
		}
		int32 Width = E->GetNumberField(TEXT("width"));
		int32 Height = E->GetNumberField(TEXT("height"));
		TestEqual(TEXT("width") + Filename, Image.Mips[0].Width, Width);
		TestEqual(TEXT("height") + Filename, Image.Mips[0].Height, Height);
		const TArray<TSharedPtr<FJsonValue>>& BgraArr = E->GetArrayField(TEXT("bgra"));
		TestEqual(TEXT("top mip bytes") + Filename, Image.Mips[0].Bgra.Num(), BgraArr.Num());
		for (int32 I = 0; I < FMath::Min(Image.Mips[0].Bgra.Num(), BgraArr.Num()); ++I)
		{
			if (Image.Mips[0].Bgra[I] != uint8(BgraArr[I]->AsNumber()))
			{
				AddError(FString::Printf(TEXT("bgra mismatch %s byte %d"), *Filename, I));
				return false;
			}
		}
		int32 W = Width;
		int32 H = Height;
		int32 ExpectedMipCount = 1;
		while (W > 1 || H > 1)
		{
			W = FMath::Max(1, W / 2);
			H = FMath::Max(1, H / 2);
			++ExpectedMipCount;
		}
		TestEqual(TEXT("mip count") + Filename, Image.Mips.Num(), ExpectedMipCount);
		W = Width;
		H = Height;
		for (int32 M = 0; M < Image.Mips.Num(); ++M)
		{
			TestEqual(TEXT("mip width") + Filename, Image.Mips[M].Width, W);
			TestEqual(TEXT("mip height") + Filename, Image.Mips[M].Height, H);
			W = FMath::Max(1, W / 2);
			H = FMath::Max(1, H / 2);
		}
	}
	return true;
}
