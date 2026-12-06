#include "Data/MwImage.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwImageTest, "MorrowindUE.Data.Image", MW_TEST_FLAGS)

bool FMwImageTest::RunTest(const FString&)
{
	TArray<uint8> Bytes;
	FFileHelper::LoadFileToArray(Bytes, *FPaths::Combine(MwTest::FixtureDir(), TEXT("image.png")));
	FMwImage Image;
	FString Error;
	if (!TestTrue(TEXT("decodes: ") + Error, MwDecodePng(Bytes, Image, Error)))
	{
		return false;
	}
	const TSharedPtr<FJsonObject> Expected = MwTest::LoadJson(TEXT("image_expected.json"));
	const TArray<TSharedPtr<FJsonValue>>& Mips = Expected->GetArrayField(TEXT("mips"));
	TestEqual(TEXT("mip count"), Image.Mips.Num(), Mips.Num());
	for (int32 M = 0; M < FMath::Min(Image.Mips.Num(), Mips.Num()); ++M)
	{
		const TSharedPtr<FJsonObject> E = Mips[M]->AsObject();
		TestEqual(TEXT("width"), Image.Mips[M].Width, int32(E->GetNumberField(TEXT("width"))));
		TestEqual(TEXT("height"), Image.Mips[M].Height, int32(E->GetNumberField(TEXT("height"))));
		const TArray<TSharedPtr<FJsonValue>>& Bgra = E->GetArrayField(TEXT("bgra"));
		TestEqual(TEXT("bytes"), Image.Mips[M].Bgra.Num(), Bgra.Num());
		for (int32 I = 0; I < FMath::Min(Image.Mips[M].Bgra.Num(), Bgra.Num()); ++I)
		{
			if (Image.Mips[M].Bgra[I] != uint8(Bgra[I]->AsNumber()))
			{
				AddError(FString::Printf(TEXT("mip %d byte %d: %d != %d"), M, I, Image.Mips[M].Bgra[I], int32(Bgra[I]->AsNumber())));
				break;
			}
		}
	}
	FMwImage Bad;
	Bad.Mips.AddDefaulted();
	const uint8 NotPng[] = {0, 1, 2};
	TestFalse(TEXT("garbage rejected"), MwDecodePng(NotPng, Bad, Error));
	TestTrue(TEXT("garbage leaves Out untouched"), Bad.Mips.Num() == 1);
	TestFalse(TEXT("garbage gives an error text"), Error.IsEmpty());
	TestFalse(TEXT("empty rejected"), MwDecodePng(TConstArrayView<uint8>(), Bad, Error));
	return true;
}
