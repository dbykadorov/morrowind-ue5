#include "Build/MwTextureBuilder.h"
#include "Engine/Texture2D.h"
#include "Misc/AutomationTest.h"
#include "Tests/MwTestUtil.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwCompressedTextureTest, "MorrowindUE.Build.CompressedTexture", MW_TEST_FLAGS)

bool FMwCompressedTextureTest::RunTest(const FString&)
{
	// 8x8 with mips 4x4, 2x2, 1x1: four, then one block per mip (sizes below a block still take one block).
	const EPixelFormat Formats[] = {PF_DXT1, PF_DXT3, PF_DXT5};
	for (const EPixelFormat Format : Formats)
	{
		TArray<FMwCompressedMip> Mips;
		for (int32 Size = 8; Size >= 1; Size /= 2)
		{
			FMwCompressedMip Mip;
			Mip.Width = Mip.Height = Size;
			Mip.Blocks.Init(uint8(Size), int32(FMwTextureBuilder::CompressedMipSize(Format, Size, Size)));
			Mips.Add(MoveTemp(Mip));
		}
		const FString Name = GPixelFormats[Format].Name;
		UTexture2D* Texture = FMwTextureBuilder::BuildCompressed(Format, Mips, TEXT("probe_") + Name);
		if (!TestNotNull(Name + TEXT(" texture"), Texture))
		{
			continue;
		}
		TestEqual(Name + TEXT(" format"), int32(Texture->GetPixelFormat()), int32(Format));
		TestEqual(Name + TEXT(" mips"), Texture->GetPlatformData()->Mips.Num(), Mips.Num());
		TestEqual(Name + TEXT(" size"), Texture->GetSizeX(), 8);
		// A mip whose data has the wrong size is refused.
		Mips[1].Blocks.Pop();
		TestNull(Name + TEXT(" bad mip refused"), FMwTextureBuilder::BuildCompressed(Format, Mips, TEXT("bad_") + Name));
	}
	TestEqual(TEXT("DXT1 5x3 is one row of two blocks"), FMwTextureBuilder::CompressedMipSize(PF_DXT1, 5, 3), int64(16));
	return true;
}
