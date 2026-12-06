/* MwTextureSourceTest.cpp */
#include "Data/MwTextureSource.h"
#include "Data/MwDataFiles.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwTextureSourceTest, "MorrowindUE.Data.TextureSource", MW_TEST_FLAGS)

bool FMwTextureSourceTest::RunTest(const FString&)
{
	FString Base = MwTest::FixtureDir() + TEXT("/texsource/");
	FString DataDir = Base + TEXT("data");
	FString ArchivePath = Base + TEXT("t.bsa");
	TSharedPtr<FJsonObject> ExpectedRoot = MwTest::LoadJson(TEXT("texsource/expected.json"));
	if (!ExpectedRoot.IsValid())
	{
		AddError(TEXT("Failed to load expected.json"));
		return false;
	}
	FMwDataFiles Files;
	FString OpenErr;
	if (!Files.Open(DataDir, TArray<FString>{ArchivePath}, OpenErr))
	{
		AddError(FString::Printf(TEXT("Open failed: %s"), *OpenErr));
		return false;
	}
	TArray<FString> Names;
	Names.Add(TEXT("a.tga"));
	Names.Add(TEXT("b"));
	Names.Add(TEXT("textures\\c.tga"));
	Names.Add(TEXT("d.bmp"));
	Names.Add(TEXT("missing.dds"));
	for (const FString& Name : Names)
	{
		TSharedPtr<FJsonObject> Obj = ExpectedRoot->GetObjectField(*Name);
		if (!Obj.IsValid())
		{
			AddError(FString::Printf(TEXT("Missing expected entry for %s"), *Name));
			continue;
		}
		bool ExpectFound = Obj->GetBoolField(TEXT("found"));
		FString ExpectSource = Obj->GetStringField(TEXT("source"));
		FString ExpectKind = Obj->GetStringField(TEXT("kind"));
		int32 ExpectMipCount = Obj->GetIntegerField(TEXT("mip_count"));
		TArray<TSharedPtr<FJsonValue>> SizeArr = Obj->GetArrayField(TEXT("top_mip_size"));
		int32 ExpectW = SizeArr[0]->AsNumber();
		int32 ExpectH = SizeArr[1]->AsNumber();
		TSharedPtr<FJsonObject> AlphaObj = Obj->GetObjectField(TEXT("alpha"));
		double ExpectOpaque = AlphaObj->GetNumberField(TEXT("opaque"));
		double ExpectClear = AlphaObj->GetNumberField(TEXT("clear"));
		double ExpectPartial = AlphaObj->GetNumberField(TEXT("partial"));
		FMwLoadedTexture Out;
		FString Err;
		bool Ok = MwLoadTexture(Files, Name, Out, Err);
		if (ExpectFound)
		{
			TestTrue(FString::Printf(TEXT("%s found"), *Name), Ok);
			if (!Ok)
			{
				AddError(FString::Printf(TEXT("%s failed: %s"), *Name, *Err));
				continue;
			}
			TestEqual(FString::Printf(TEXT("%s source"), *Name), Out.Source, ExpectSource);
			if (ExpectKind == TEXT("bc"))
			{
				TestTrue(FString::Printf(TEXT("%s is bc"), *Name), Out.Format == PF_DXT1 || Out.Format == PF_DXT3 || Out.Format == PF_DXT5);
				TestFalse(FString::Printf(TEXT("%s unpacked"), *Name), Out.bUnpacked);
				TestEqual(FString::Printf(TEXT("%s mip count"), *Name), Out.Blocks.Num(), ExpectMipCount);
				if (Out.Blocks.Num() > 0)
				{
					TestEqual(FString::Printf(TEXT("%s top width"), *Name), Out.Blocks[0].Width, ExpectW);
					TestEqual(FString::Printf(TEXT("%s top height"), *Name), Out.Blocks[0].Height, ExpectH);
				}
			}
			else if (ExpectKind == TEXT("unpacked"))
			{
				TestTrue(FString::Printf(TEXT("%s unpacked"), *Name), Out.bUnpacked);
				TestEqual(FString::Printf(TEXT("%s mip count"), *Name), Out.Image.Mips.Num(), ExpectMipCount);
				if (Out.Image.Mips.Num() > 0)
				{
					TestEqual(FString::Printf(TEXT("%s top width"), *Name), Out.Image.Mips[0].Width, ExpectW);
					TestEqual(FString::Printf(TEXT("%s top height"), *Name), Out.Image.Mips[0].Height, ExpectH);
				}
			}
			else if (ExpectKind == TEXT("rgba"))
			{
				TestFalse(FString::Printf(TEXT("%s unpacked"), *Name), Out.bUnpacked);
				TestEqual(FString::Printf(TEXT("%s mip count"), *Name), Out.Image.Mips.Num(), ExpectMipCount);
				if (Out.Image.Mips.Num() > 0)
				{
					TestEqual(FString::Printf(TEXT("%s top width"), *Name), Out.Image.Mips[0].Width, ExpectW);
					TestEqual(FString::Printf(TEXT("%s top height"), *Name), Out.Image.Mips[0].Height, ExpectH);
				}
			}
			else
			{
				AddError(FString::Printf(TEXT("%s unknown kind"), *Name));
			}
			double DiffOpaque = FMath::Abs(Out.Info.Opaque - ExpectOpaque);
			double DiffClear = FMath::Abs(Out.Info.Clear - ExpectClear);
			double DiffPartial = FMath::Abs(Out.Info.Partial - ExpectPartial);
			const double Eps = 1e-9;
			if (DiffOpaque > Eps || DiffClear > Eps || DiffPartial > Eps)
			{
				AddError(FString::Printf(TEXT("%s alpha mismatch: got %.9f/%.9f/%.9f expected %.9f/%.9f/%.9f"), *Name, Out.Info.Opaque, Out.Info.Clear, Out.Info.Partial, ExpectOpaque, ExpectClear, ExpectPartial));
			}
		}
		else
		{
			TestFalse(FString::Printf(TEXT("%s not found"), *Name), Ok);
			if (Ok)
			{
				AddError(FString::Printf(TEXT("%s unexpectedly found"), *Name));
			}
		}
	}
	return true;
}
