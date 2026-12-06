#include "Data/MwDataFiles.h"
#include "Data/MwBsa.h"
#include "Tests/MwTestUtil.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"

// Runtime step 30 portion 1a: several Data Files folders (-MWDataDirs), the later one wins, a loose file beats
// an archive, names are compared without case and '\' is the same as '/'.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwDataFilesTest, "MorrowindUE.Data.DataFiles", MW_TEST_FLAGS)

bool FMwDataFilesTest::RunTest(const FString&)
{
	const FString Base = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("MwDataFilesTest"));
	const FString DirA = FPaths::Combine(Base, TEXT("Alpha"));
	const FString DirB = FPaths::Combine(Base, TEXT("Beta"));
	const FString DirC = FPaths::Combine(Base, TEXT("Gamma"));

	auto BytesToString = [](const TArray<uint8>& Bytes)
	{
		FString Text;
		for (uint8 Byte : Bytes)
		{
			Text += TCHAR(Byte);
		}
		return Text;
	};
	auto Write = [](const FString& Path, const FString& Text)
	{
		FFileHelper::SaveStringToFile(Text, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	};
	Write(DirA / TEXT("meshes/a/Mesh.NIF"), TEXT("A1"));
	Write(DirA / TEXT("textures/tex.dds"), TEXT("A2"));
	Write(DirA / TEXT("Splash/Load.TGA"), TEXT("A3"));
	Write(DirB / TEXT("Meshes/A/mesh.nif"), TEXT("B1"));
	Write(DirB / TEXT("meshes/b/other.nif"), TEXT("B2"));
	Write(DirC / TEXT("Textures/TEX.dds"), TEXT("C1"));

	FString Error;
	FMwDataFiles Files;
	const TArray<FString> Dirs = {DirA, DirB, DirC};
	const bool bOpen = Files.Open(Dirs, {}, Error);
	TestTrue(TEXT("open three folders"), bOpen);
	if (!bOpen)
	{
		return false;
	}

	// A later folder wins, whatever the case or the separator of the name asked for.
	TArray<uint8> Data;
	TestTrue(TEXT("read the later mesh"), Files.Read(TEXT("meshes/a/mesh.nif"), Data));
	TestEqual(TEXT("later folder content"), BytesToString(Data), FString(TEXT("B1")));
	TestTrue(TEXT("read with backslash and mixed case"), Files.Read(TEXT("Meshes\\A\\MESH.NIF"), Data));
	TestEqual(TEXT("backslash content"), BytesToString(Data), FString(TEXT("B1")));
	TestTrue(TEXT("read the last folder texture"), Files.Read(TEXT("textures/tex.dds"), Data));
	TestEqual(TEXT("last folder content"), BytesToString(Data), FString(TEXT("C1")));

	// SourceOf: "loose" for the first folder, "loose:<last component>" for a later one.
	TestEqual(TEXT("source of the first folder"), Files.SourceOf(TEXT("splash/load.tga")), FString(TEXT("loose")));
	TestEqual(TEXT("source of the second folder"), Files.SourceOf(TEXT("meshes/a/mesh.nif")), FString(TEXT("loose:Beta")));
	TestEqual(TEXT("source of the third folder"), Files.SourceOf(TEXT("textures/tex.dds")), FString(TEXT("loose:Gamma")));
	TestEqual(TEXT("no source for an unknown name"), Files.SourceOf(TEXT("meshes/a/missing.nif")), FString(TEXT("")));

	// List merges the folders without duplicates: Mesh.NIF in Alpha and mesh.nif in Beta are one name.
	const TArray<FString> Meshes = Files.List(TEXT("meshes"), TEXT("nif"));
	TestEqual(TEXT("meshes merged"), Meshes.Num(), 2);
	TestTrue(TEXT("meshes list has the mesh"), Meshes.Contains(TEXT("meshes/a/mesh.nif")));
	TestTrue(TEXT("meshes list has the other mesh"), Meshes.Contains(TEXT("meshes/b/other.nif")));
	TestEqual(TEXT("splash list"), Files.List(TEXT("Splash"), TEXT("tga")).Num(), 1);

	// The chain of one name: every folder that has it, the winner first.
	TestEqual(TEXT("chain of the overridden mesh"), Files.ChainOf(TEXT("meshes/a/mesh.nif")).Num(), 2);

	// A missing folder is an error naming it.
	FMwDataFiles Bad;
	FString BadError;
	const bool bBad = Bad.Open({DirA, FPaths::Combine(Base, TEXT("Nope"))}, {}, BadError);
	TestTrue(TEXT("a missing folder fails Open"), !bBad);
	TestTrue(TEXT("the error names the folder"), BadError.Contains(TEXT("Nope")));

	// A loose file beats a BSA entry: the fixture archives of MwBsaTest with a later folder on top of them.
	const FString FixtureData = FPaths::Combine(MwTest::FixtureDir(), TEXT("bsa"), TEXT("data"));
	const FString Archive = FPaths::Combine(MwTest::FixtureDir(), TEXT("bsa"), TEXT("a.bsa"));
	FMwBsa Bsa;
	if (Bsa.Open(Archive, Error) && Bsa.Names().Num() > 0)
		{
			const FString Name = Bsa.Names()[0];
			Write(DirC / Name, TEXT("LOOSE"));
			FMwDataFiles WithArchive;
			const bool bArchiveOpen = WithArchive.Open({FixtureData, DirC}, {Archive}, Error);
			TestTrue(TEXT("open with an archive"), bArchiveOpen);
			if (bArchiveOpen)
			{
				TestEqual(TEXT("the loose file wins over the archive"), WithArchive.SourceOf(Name), FString(TEXT("loose:Gamma")));
				TArray<uint8> LooseData;
				TestTrue(TEXT("read the loose file"), WithArchive.Read(Name, LooseData));
				TestEqual(TEXT("loose content"), BytesToString(LooseData), FString(TEXT("LOOSE")));
				// A name only in the archive still answers the archive file name.
				FString ArchiveOnly;
				for (const FString& Candidate : Bsa.Names())
				{
					if (!FPaths::FileExists(FixtureData / Candidate) && !FPaths::FileExists(DirC / Candidate))
					{
						ArchiveOnly = Candidate;
						break;
					}
				}
				if (!ArchiveOnly.IsEmpty())
				{
					TestEqual(TEXT("the archive answers its own name"), WithArchive.SourceOf(ArchiveOnly), FString(TEXT("a.bsa")));
					TestEqual(TEXT("the chain of an archive name"), WithArchive.ChainOf(ArchiveOnly).Num(), 1);
				}
			}
		}
	else
	{
		TestTrue(TEXT("fixture a.bsa usable for the loose vs archive case"), false);
	}

	TestEqual(TEXT("total names of the three folders"), Files.TotalNames(), 4);
	TestEqual(TEXT("loose files in the index"), Files.LooseFiles(), 4);

	IFileManager::Get().DeleteDirectory(*Base, false, true);
	return true;
}
