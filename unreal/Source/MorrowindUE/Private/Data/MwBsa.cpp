#include "Data/MwBsa.h"
#include "HAL/FileManager.h"

FString MwBsaNormalize(const FString& Name)
{
	FString Out = Name;
	Out.ReplaceInline(TEXT("/"), TEXT("\\"), ESearchCase::CaseSensitive);
	Out = Out.ToLower();
	return Out;
}

bool FMwBsa::Open(const FString& Path, FString& Error)
{
	Path_ = Path;
	TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*Path));
	if (!Reader)
	{
		Error = FString::Printf(TEXT("%s: cannot open"), *Path);
		return false;
	}
	int64 Total = Reader->TotalSize();
	if (Total < 12)
	{
		Error = FString::Printf(TEXT("%s: too short for a BSA header"), *Path);
		return false;
	}
	uint32 Version = 0;
	uint32 HashOffset = 0;
	uint32 Count = 0;
	Reader->Serialize(&Version, 4);
	Reader->Serialize(&HashOffset, 4);
	Reader->Serialize(&Count, 4);
	if (Version != 0x100)
	{
		Error = FString::Printf(TEXT("%s: not a TES3 BSA"), *Path);
		return false;
	}
	int64 tablesSize = (int64)12 * Count;
	int64 namesSize = (int64)HashOffset - tablesSize;
	if (namesSize < 0)
	{
		Error = FString::Printf(TEXT("%s: corrupt or truncated BSA header"), *Path);
		return false;
	}
	if (Total < 12 + tablesSize + namesSize)
	{
		Error = FString::Printf(TEXT("%s: corrupt or truncated BSA header"), *Path);
		return false;
	}
	TArray<uint32> Sizes;
	TArray<uint32> Offsets;
	TArray<uint32> NameOffsets;
	Sizes.SetNumUninitialized(Count);
	Offsets.SetNumUninitialized(Count);
	NameOffsets.SetNumUninitialized(Count);
	for (uint32 I = 0; I < Count; ++I)
	{
		uint32 Size = 0;
		uint32 OffsetRel = 0;
		Reader->Serialize(&Size, 4);
		Reader->Serialize(&OffsetRel, 4);
		Sizes[I] = Size;
		Offsets[I] = OffsetRel;
	}
	for (uint32 I = 0; I < Count; ++I)
	{
		uint32 NameOff = 0;
		Reader->Serialize(&NameOff, 4);
		NameOffsets[I] = NameOff;
	}
	TArray<uint8> NamesBlock;
	if (namesSize > 0)
	{
		NamesBlock.SetNumUninitialized(namesSize);
		Reader->Serialize(NamesBlock.GetData(), namesSize);
	}
	int64 dataStart = 12 + HashOffset + 8 * Count;
	for (uint32 I = 0; I < Count; ++I)
	{
		uint32 nameOff = NameOffsets[I];
		if (nameOff >= (uint32)namesSize)
		{
			Error = FString::Printf(TEXT("%s: corrupt or truncated BSA header"), *Path);
			return false;
		}
		FString Name;
		int64 Pos = nameOff;
		while (Pos < namesSize && NamesBlock[Pos] != 0)
		{
			Name.AppendChar((TCHAR)NamesBlock[Pos]);
			++Pos;
		}
		FString Norm = MwBsaNormalize(Name);
		int64 actualOffset = dataStart + Offsets[I];
		Entries_.Add(Norm, TPair<int64, int32>(actualOffset, Sizes[I]));
	}
	return true;
}

TArray<FString> FMwBsa::Names() const
{
	TArray<FString> Out;
	Out.Reserve(Entries_.Num());
	for (const auto& Pair : Entries_)
	{
		Out.Add(Pair.Key);
	}
	Out.Sort();
	return Out;
}

bool FMwBsa::Contains(const FString& Name) const
{
	FString Norm = MwBsaNormalize(Name);
	return Entries_.Find(Norm) != nullptr;
}

bool FMwBsa::Read(const FString& Name, TArray<uint8>& Out) const
{
	FString Norm = MwBsaNormalize(Name);
	const TPair<int64, int32>* Found = Entries_.Find(Norm);
	if (!Found)
	{
		return false;
	}
	int64 Offset = Found->Key;
	int32 Size = Found->Value;
	TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*Path_));
	if (!Reader)
	{
		return false;
	}
	int64 Total = Reader->TotalSize();
	if (Offset < 0 || Offset + Size > Total)
	{
		return false;
	}
	Reader->Seek(Offset);
	Out.SetNumUninitialized(Size);
	Reader->Serialize(Out.GetData(), Size);
	return true;
}
