#include "Data/MwDataFiles.h"
#include "HAL/FileManager.h"

// The index key: lower case, '/' between the folders, so "Meshes\X\a.NIF" and "meshes/x/a.nif" are the same name.
static FString MwDataKey(const FString& Name)
{
	FString Key = Name.ToLower();
	Key.ReplaceInline(TEXT("\\"), TEXT("/"), ESearchCase::CaseSensitive);
	return Key;
}

bool FMwDataFiles::Open(const TArray<FString>& DataDirs, const TArray<FString>& ArchivePaths, FString& Error)
{
	DataDirs_ = DataDirs;
	Archives_.Empty();
	Sources_.Empty();
	SourceNames_.Empty();
	Loose_.Empty();
	LooseSource_.Empty();
	TotalNames_ = 0;

	for (int32 I = 0; I < DataDirs.Num(); ++I)
	{
		const FString& Dir = DataDirs[I];
		if (Dir.IsEmpty() || !FPaths::DirectoryExists(Dir))
		{
			Error = FString::Printf(TEXT("data folder missing: %s"), *Dir);
			return false;
		}
		// One recursive walk per folder, at open: Read and SourceOf then need no FileExists call.
		TArray<FString> Files;
		IFileManager::Get().FindFilesRecursive(Files, *Dir, TEXT("*"), true, false);
		const FString DirKey = MwDataKey(Dir);
		// The first folder answers "loose"; a later one answers "loose:<its last path component>".
		const FString Label = I == 0 ? TEXT("loose") : FString::Printf(TEXT("loose:%s"), *FPaths::GetCleanFilename(Dir));
		FMwDataSource Source;
		Source.Path = Dir;
		Source.bArchive = false;
		TSet<FString> Names;
		for (const FString& File : Files)
		{
			const FString FileKey = MwDataKey(File);
			FString Key = FileKey;
			if (Key.StartsWith(DirKey))
			{
				Key = Key.Mid(DirKey.Len());
			}
			while (Key.StartsWith(TEXT("/")))
			{
				Key = Key.Mid(1);
			}
			if (Key.IsEmpty())
			{
				continue;
			}
			// A later folder overwrites the entry of an earlier one.
			Loose_.Add(Key, File);
			LooseSource_.Add(Key, Label);
			Names.Add(Key);
		}
		Source.Files = Names.Num();
		Sources_.Add(Source);
		SourceNames_.Add(MoveTemp(Names));
	}

	for (int32 I = 0; I < ArchivePaths.Num(); ++I)
	{
		const FString& Path = ArchivePaths[I];
		FString Err;
		FMwBsa Bsa;
		if (!Bsa.Open(Path, Err))
		{
			Error = Err;
			return false;
		}
		FMwDataFileEntry Entry;
		Entry.Path = Path;
		Entry.Archive = MoveTemp(Bsa);
		FMwDataSource Source;
		Source.Path = Path;
		Source.bArchive = true;
		TSet<FString> Names;
		for (const FString& Name : Entry.Archive.Names())
		{
			Names.Add(MwDataKey(Name));
		}
		Source.Files = Names.Num();
		Archives_.Add(Entry);
		Sources_.Add(Source);
		SourceNames_.Add(MoveTemp(Names));
	}

	// Who wins: a loose file beats an archive, a later folder beats an earlier one, a later archive beats an
	// earlier one. An archive never overrides a folder, so the two walks are separate.
	TSet<FString> LooseAll;
	for (int32 I = 0; I < DataDirs.Num(); ++I)
	{
		for (const FString& Name : SourceNames_[I])
		{
			LooseAll.Add(Name);
		}
	}
	TSet<FString> LaterDirs;
	for (int32 I = DataDirs.Num() - 1; I >= 0; --I)
	{
		for (const FString& Name : SourceNames_[I])
		{
			if (LaterDirs.Contains(Name))
			{
				++Sources_[I].Overridden;
			}
			else
			{
				++Sources_[I].Wins;
			}
			LaterDirs.Add(Name);
		}
	}
	TSet<FString> LaterArchives;
	for (int32 I = Sources_.Num() - 1; I >= DataDirs.Num(); --I)
	{
		for (const FString& Name : SourceNames_[I])
		{
			if (LooseAll.Contains(Name) || LaterArchives.Contains(Name))
			{
				++Sources_[I].Overridden;
			}
			else
			{
				++Sources_[I].Wins;
			}
			LaterArchives.Add(Name);
		}
	}
	TSet<FString> All;
	for (int32 I = 0; I < Sources_.Num(); ++I)
	{
		for (const FString& Name : SourceNames_[I])
		{
			All.Add(Name);
		}
	}
	TotalNames_ = All.Num();
	return true;
}

bool FMwDataFiles::Read(const FString& Name, TArray<uint8>& Out) const
{
	const FString Key = MwDataKey(Name);
	const FString* FoundPath = Loose_.Find(Key);
	if (FoundPath)
	{
		const FString LoosePath = *FoundPath;
		return FFileHelper::LoadFileToArray(Out, *LoosePath);
	}
	// Archives, later beats earlier -> iterate reverse
	for (int32 I = Archives_.Num() - 1; I >= 0; --I)
	{
		const FMwDataFileEntry& Entry = Archives_[I];
		if (Entry.Archive.Contains(Name))
		{
			return Entry.Archive.Read(Name, Out);
		}
	}
	return false;
}

FString FMwDataFiles::SourceOf(const FString& Name) const
{
	const FString Key = MwDataKey(Name);
	const FString* Label = LooseSource_.Find(Key);
	if (Label)
	{
		return *Label;
	}
	// Archives reverse
	for (int32 I = Archives_.Num() - 1; I >= 0; --I)
	{
		const FMwDataFileEntry& Entry = Archives_[I];
		if (Entry.Archive.Contains(Name))
		{
			FString Base = FPaths::GetBaseFilename(Entry.Path);
			FString Ext = FPaths::GetExtension(Entry.Path);
			FString FileName = Base;
			if (!Ext.IsEmpty())
			{
				FileName += TEXT(".");
				FileName += Ext;
			}
			return FileName;
		}
	}
	return TEXT("");
}

TArray<FString> FMwDataFiles::ChainOf(const FString& Name) const
{
	const FString Key = MwDataKey(Name);
	TArray<FString> Chain;
	// A loose file beats an archive, so the folders come first, the later folder first.
	for (int32 I = DataDirs_.Num() - 1; I >= 0; --I)
	{
		if (SourceNames_[I].Contains(Key))
		{
			Chain.Add(FString::Printf(TEXT("dir %d \"%s\""), I + 1, *Sources_[I].Path));
		}
	}
	for (int32 I = Sources_.Num() - 1; I >= DataDirs_.Num(); --I)
	{
		if (SourceNames_[I].Contains(Key))
		{
			Chain.Add(FString::Printf(TEXT("archive %d \"%s\""), I + 1, *Sources_[I].Path));
		}
	}
	return Chain;
}

TArray<FString> FMwDataFiles::List(const FString& Folder, const FString& Extension) const
{
	// The names are the ones Read takes: lower case, '/' between the folders.
	const FString Prefix = Folder.ToLower() + TEXT("/");
	const FString Suffix = FString::Printf(TEXT(".%s"), *Extension.ToLower());
	TSet<FString> Found;
	for (const FMwDataFileEntry& Entry : Archives_)
	{
		for (const FString& Name : Entry.Archive.Names())
		{
			const FString Lower = MwDataKey(Name);
			if (Lower.StartsWith(Prefix) && Lower.EndsWith(Suffix))
			{
				Found.Add(Lower);
			}
		}
	}
	for (const TPair<FString, FString>& Pair : Loose_)
	{
		if (Pair.Key.StartsWith(Prefix) && Pair.Key.EndsWith(Suffix))
		{
			Found.Add(Pair.Key);
		}
	}
	TArray<FString> Result = Found.Array();
	Result.Sort();
	return Result;
}
