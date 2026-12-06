#include "Data/MwScene.h"
#include "Data/MwSceneRules.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	bool ReadXyz(const TSharedPtr<FJsonObject>& O, FVector& Out)
	{
		double X, Y, Z;
		if (!O->TryGetNumberField(TEXT("x"), X) || !O->TryGetNumberField(TEXT("y"), Y) || !O->TryGetNumberField(TEXT("z"), Z))
		{
			return false;
		}
		Out = FVector(X, Y, Z);
		return true;
	}
}

bool MwParseScene(const FString& Json, FMwSceneDesc& Out, FString& Error)
{
	Out = FMwSceneDesc();
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
	{
		Error = TEXT("scene description is not valid JSON");
		return false;
	}
	int32 Version = 0;
	if (!Root->TryGetNumberField(TEXT("format_version"), Version) || Version != 3)
	{
		Error = TEXT("scene description has a missing or unknown format_version: run pipeline.py extract");
		return false;
	}
	FMwSceneDesc Scene;
	if (!Root->TryGetStringField(TEXT("name"), Scene.Name))
	{
		Error = TEXT("scene description has no name");
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Cells = nullptr;
	if (!Root->TryGetArrayField(TEXT("cells"), Cells))
	{
		Error = TEXT("scene description has no cells array");
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Cell : *Cells)
	{
		const TArray<TSharedPtr<FJsonValue>>* XY = nullptr;
		if (!Cell.IsValid() || !Cell->TryGetArray(XY) || XY->Num() < 2)
		{
			Error = TEXT("scene description has a cells entry that is not an [x, y] array");
			return false;
		}
		double X, Y;
		if (!(*XY)[0]->TryGetNumber(X) || !(*XY)[1]->TryGetNumber(Y))
		{
			Error = TEXT("scene description has a cells entry with non-numeric coordinates");
			return false;
		}
		Scene.Cells.Add(FIntPoint(int32(X), int32(Y)));
		Scene.Index.ExteriorGrids.Add(FIntPoint(int32(X), int32(Y)));
	}
	const TSharedPtr<FJsonObject>* Start = nullptr;
	if (Root->TryGetObjectField(TEXT("player_start"), Start))
	{
		if (!ReadXyz(*Start, Scene.PlayerStartMw) || !(*Start)->TryGetNumberField(TEXT("rot_z"), Scene.PlayerRotZ))
		{
			Error = TEXT("scene description has an incomplete player_start (x, y, z, rot_z)");
			return false;
		}
	}
	const TArray<TSharedPtr<FJsonValue>>* Skip = nullptr;
	if (Root->TryGetArrayField(TEXT("skip_models"), Skip))
	{
		for (const TSharedPtr<FJsonValue>& Model : *Skip)
		{
			FString Path;
			if (!Model.IsValid() || !Model->TryGetString(Path))
			{
				Error = TEXT("scene description has a skip_models entry that is not a string");
				return false;
			}
			Scene.SkipKeys.Add(MwModelKey(Path));
		}
	}
	const TArray<TSharedPtr<FJsonValue>>* NoCollision = nullptr;
	if (Root->TryGetArrayField(TEXT("no_collision_models"), NoCollision))
	{
		for (const TSharedPtr<FJsonValue>& Model : *NoCollision)
		{
			FString Path;
			if (!Model.IsValid() || !Model->TryGetString(Path))
			{
				Error = TEXT("scene description has a no_collision_models entry that is not a string");
				return false;
			}
			Scene.NoCollisionKeys.Add(MwModelKey(Path));
		}
	}
	const TSharedPtr<FJsonObject>* Index = nullptr;
	if (!Root->TryGetObjectField(TEXT("index"), Index))
	{
		Error = TEXT("scene description has no index");
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Interiors = nullptr;
	if (!(*Index)->TryGetArrayField(TEXT("interiors"), Interiors))
	{
		Error = TEXT("scene description index has no interiors array");
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : *Interiors)
	{
		const TSharedPtr<FJsonObject>* O = nullptr;
		FString Name, File;
		if (!Value.IsValid() || !Value->TryGetObject(O) || !(*O)->TryGetStringField(TEXT("name"), Name) || !(*O)->TryGetStringField(TEXT("file"), File))
		{
			Error = TEXT("scene description index has an interiors entry without name and file");
			return false;
		}
		Scene.Index.InteriorFiles.Add(Name.ToLower(), File);
		Scene.Index.InteriorDisplayNames.Add(Name.ToLower(), Name);
		// entry is optional; if present and object, parse pos and rot
		const TSharedPtr<FJsonObject>* EntryObj = nullptr;
		if ((*O)->TryGetObjectField(TEXT("entry"), EntryObj))
		{
			FMwDoorDesc Entry;
			const TSharedPtr<FJsonObject>* PosObj = nullptr;
			const TSharedPtr<FJsonObject>* RotObj = nullptr;
			if (EntryObj && (*EntryObj)->TryGetObjectField(TEXT("pos"), PosObj) && (*EntryObj)->TryGetObjectField(TEXT("rot"), RotObj))
			{
				FVector Pos, Rot;
				if (ReadXyz(*PosObj, Pos) && ReadXyz(*RotObj, Rot))
				{
					Entry.Pos = Pos;
					Entry.RotDeg = Rot;
					Scene.Index.InteriorEntries.Add(Name.ToLower(), Entry);
				}
			}
		}
	}
	const TArray<TSharedPtr<FJsonValue>>* Names = nullptr;
	if (!(*Index)->TryGetArrayField(TEXT("exterior_names"), Names))
	{
		Error = TEXT("scene description index has no exterior_names array");
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : *Names)
	{
		const TSharedPtr<FJsonObject>* O = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* XY = nullptr;
		FString Name;
		double X, Y;
		if (!Value.IsValid() || !Value->TryGetObject(O) || !(*O)->TryGetStringField(TEXT("name"), Name) || !(*O)->TryGetArrayField(TEXT("grid"), XY)
			|| XY->Num() < 2 || !(*XY)[0]->TryGetNumber(X) || !(*XY)[1]->TryGetNumber(Y))
		{
			Error = TEXT("scene description index has an exterior_names entry without name and grid [x, y]");
			return false;
		}
		Scene.Index.ExteriorNames.Add(Name.ToLower(), FIntPoint(int32(X), int32(Y)));
		Scene.Index.ExteriorDisplayNames.Add(Name.ToLower(), Name);
	}
	Out = MoveTemp(Scene);
	return true;
}

FMwCellLookup MwFindCell(const FMwCellIndex& Index, const FString& NameOrGrid)
{
	FMwCellLookup Result;
	const FString Text = NameOrGrid.TrimStartAndEnd();
	TArray<FString> Parts;
	Text.Replace(TEXT(","), TEXT(" ")).ParseIntoArrayWS(Parts);
	int32 X, Y;
	if (Parts.Num() == 2 && LexTryParseString(X, *Parts[0]) && LexTryParseString(Y, *Parts[1]))
	{
		if (Index.ExteriorGrids.Contains(FIntPoint(X, Y)))
		{
			Result.Kind = EMwCellKind::Exterior;
			Result.Grid = FIntPoint(X, Y);
		}
		return Result;
	}
	const FString Key = Text.ToLower();
	if (const FString* File = Index.InteriorFiles.Find(Key))
	{
		Result.Kind = EMwCellKind::Interior;
		Result.Name = Index.InteriorDisplayNames.FindRef(Key);
		Result.File = *File;
	}
	else if (const FIntPoint* Grid = Index.ExteriorNames.Find(Key))
	{
		Result.Kind = EMwCellKind::Exterior;
		Result.Name = Index.ExteriorDisplayNames.FindRef(Key);
		Result.Grid = *Grid;
	}
	return Result;
}
