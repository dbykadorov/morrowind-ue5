#pragma once

#include "CoreMinimal.h"
#include "Data/MwBsa.h"

struct FMwDataFileEntry
{
	FString Path;
	FMwBsa Archive;
};

// One source of data in load order: a Data Files folder or an archive. Files = the names it provides,
// Overridden = how many of them a later source provides too, Wins = the names it actually serves.
struct FMwDataSource
{
	FString Path;
	bool bArchive = false;
	int32 Files = 0;
	int32 Overridden = 0;
	int32 Wins = 0;
};

// The data of the game: several Data Files folders in load order (the Morrowind Data Files folder first,
// a later folder beats an earlier one, a loose file beats an archive) and the archives of the load order
// (a later archive beats an earlier one). Names are compared without case, '\' and '/' are the same.
class FMwDataFiles
{
public:
	bool Open(const TArray<FString>& DataDirs, const TArray<FString>& ArchivePaths, FString& Error);
	// One folder: today's behaviour, kept for the callers that have only -MWData.
	bool Open(const FString& DataDir, const TArray<FString>& ArchivePaths, FString& Error)
	{
		return Open(TArray<FString>{DataDir}, ArchivePaths, Error);
	}
	bool Read(const FString& Name, TArray<uint8>& Out) const;
	// "loose" for the first folder, "loose:<last component of the folder>" for a later one, else the archive name.
	FString SourceOf(const FString& Name) const;
	// Every source that provides the name, the winner first.
	TArray<FString> ChainOf(const FString& Name) const;
	// Every file of a folder of Data Files, the archives and the loose tree together: List("splash", "tga")
	// answers the Splash/ pictures of the loading screen. The names are the ones Read takes.
	TArray<FString> List(const FString& Folder, const FString& Extension) const;

	const TArray<FMwDataSource>& Sources() const { return Sources_; }
	int32 TotalNames() const { return TotalNames_; }
	int32 LooseFiles() const { return Loose_.Num(); }

private:
	TArray<FString> DataDirs_;
	TArray<FMwDataFileEntry> Archives_;
	TArray<FMwDataSource> Sources_;
	TArray<TSet<FString>> SourceNames_;
	// lower case relative name -> full path of the folder that wins for it
	TMap<FString, FString> Loose_;
	// lower case relative name -> "loose" or "loose:<folder>"
	TMap<FString, FString> LooseSource_;
	int32 TotalNames_ = 0;
};
