#include "Data/MwEsmReader.h"
#include "HAL/FileManager.h"

bool MwForEachEsmRecord(const FString& Path, TFunctionRef<bool(const FMwEsmRecord&)> Visit, FString& Error)
{
	TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*Path));
	if (!Reader)
	{
		Error = FString::Printf(TEXT("%s: cannot open"), *Path);
		return false;
	}
	int64 Total = Reader->TotalSize();
	int64 Offset = 0;
	while (Offset + 16 <= Total)
	{
		Reader->Seek(Offset);
		uint8 TypeBuf[4];
		Reader->Serialize(TypeBuf, 4);
		uint32 DataSize = 0;
		Reader->Serialize(&DataSize, 4);
		uint32 Header1 = 0;
		Reader->Serialize(&Header1, 4);
		uint32 Flags = 0;
		Reader->Serialize(&Flags, 4);
		FString Type;
		for (int32 i = 0; i < 4; ++i) { Type.AppendChar((TCHAR)TypeBuf[i]); }
		int64 DataStart = Offset + 16;
		int64 DataEnd = DataStart + DataSize;
		if (DataEnd > Total)
		{
			Error = FString::Printf(TEXT("%s: record at offset %lld runs past the end"), *Path, Offset);
			return false;
		}
		TArray<uint8> Data;
		if (DataSize > 0)
		{
			Data.SetNumUninitialized(DataSize);
			Reader->Serialize(Data.GetData(), DataSize);
		}
		FMwEsmRecord Rec;
		Rec.Type = Type;
		Rec.Flags = Flags;
		Rec.Data = MoveTemp(Data);
		Rec.Offset = Offset;
		if (!Visit(Rec))
		{
			break;
		}
		Offset = DataEnd;
	}
	return true;
}

TArray<FMwEsmSub> MwEsmSubrecords(const TArray<uint8>& Data)
{
	TArray<FMwEsmSub> Out;
	int32 Offset = 0;
	int32 DataNum = Data.Num();
	while (Offset + 8 <= DataNum)
	{
		// type 4 bytes
		FString Type;
		for (int32 i = 0; i < 4; ++i) { Type.AppendChar((TCHAR)Data[Offset + i]); }
		uint32 Size = 0;
		memcpy(&Size, &Data[Offset + 4], 4);
		int32 PayloadOffset = Offset + 8;
		int64 Available = DataNum - PayloadOffset;
		int64 ActualSize = FMath::Min<int64>(Size, Available);
		FMwEsmSub Sub;
		Sub.Type = Type;
		Sub.Offset = PayloadOffset;
		Sub.Size = (int32)ActualSize;
		Out.Add(Sub);
		int64 NextOffset = PayloadOffset + ActualSize;
		if (ActualSize < Size)
		{
			break;
		}
		Offset = (int32)NextOffset;
	}
	return Out;
}

FString MwEsmString(const TArray<uint8>& Data, const FMwEsmSub& Sub)
{
	FString Result;
	int32 Start = Sub.Offset;
	int32 End = FMath::Min<int32>(Start + Sub.Size, Data.Num());
	for (int32 i = Start; i < End; ++i)
	{
		uint8 Byte = Data[i];
		if (Byte == 0)
		{
			break;
		}
		Result.AppendChar((TCHAR)Byte);
	}
	return Result;
}
