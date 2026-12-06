#include "Data/MwSceneSource.h"
#include "Data/MwCellSource.h"
#include "Data/MwSceneRules.h"
#include "Dom/JsonObject.h"
#include "Misc/SecureHash.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	// Python's tuple order of grids.
	bool GridLess(const FIntPoint& A, const FIntPoint& B)
	{
		return A.X != B.X ? A.X < B.X : A.Y < B.Y;
	}

	// Marker_*.nif doors (prison, divine and temple markers) are no entry (pipeline._is_marker).
	bool IsMarkerDoor(const FString& ModelPath)
	{
		FString File = ModelPath.Replace(TEXT("\\"), TEXT("/"));
		int32 Slash = INDEX_NONE;
		if (File.FindLastChar(TEXT('/'), Slash))
		{
			File.RightChopInline(Slash + 1);
		}
		return File.ToLower().StartsWith(TEXT("marker_"));
	}

	bool ReadStrings(const TSharedPtr<FJsonObject>& Root, const TCHAR* Field, TArray<FString>& Out, FString& Error)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Root->TryGetArrayField(Field, Values))
		{
			return true;
		}
		for (const TSharedPtr<FJsonValue>& Value : *Values)
		{
			FString Text;
			if (!Value.IsValid() || !Value->TryGetString(Text))
			{
				Error = FString::Printf(TEXT("scene file has a %s entry that is not a string"), Field);
				return false;
			}
			Out.Add(Text);
		}
		return true;
	}
}

FString MwInteriorFileName(const FString& Name)
{
	// re.sub(r"[^a-z0-9]+", "_", name.lower()).strip("_")
	FString Readable;
	bool bGap = false;
	for (const TCHAR C : Name.ToLower())
	{
		if ((C >= TEXT('a') && C <= TEXT('z')) || (C >= TEXT('0') && C <= TEXT('9')))
		{
			if (bGap && !Readable.IsEmpty())
			{
				Readable.AppendChar(TEXT('_'));
			}
			bGap = false;
			Readable.AppendChar(C);
		}
		else
		{
			bGap = true;
		}
	}
	const FTCHARToUTF8 Utf8(*Name);
	FSHA1 Sha;
	Sha.Update(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
	Sha.Final();
	uint8 Hash[20];
	Sha.GetHash(Hash);
	return FString::Printf(TEXT("interior/%s_%s.cell.json"), *Readable, *BytesToHex(Hash, 4).ToLower());
}

bool MwSceneFromConfig(const FString& ConfigJson, const FMwContent& Content, FMwSceneDesc& Out, FString& Error)
{
	Out = FMwSceneDesc();
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(ConfigJson), Root) || !Root.IsValid())
	{
		Error = TEXT("scene file is not valid JSON");
		return false;
	}
	FMwSceneDesc Scene;
	if (!Root->TryGetStringField(TEXT("name"), Scene.Name))
	{
		Error = TEXT("scene file has no name");
		return false;
	}

	// Cells: a list of [x, y], or every exterior cell of the content.
	FString AllCells;
	const TArray<TSharedPtr<FJsonValue>>* Cells = nullptr;
	if (Root->TryGetStringField(TEXT("cells"), AllCells))
	{
		if (AllCells != TEXT("all_exterior"))
		{
			Error = TEXT("scene file: cells must be a list of [x, y] or all_exterior");
			return false;
		}
		/* `exterior_files` (runtime step 29): only the exterior grids one of these content files defines. Without the
		   key every exterior of the load order is in the scene, as before. With it, Bloodmoon's Solstheim grids stay
		   out of the vvardenfell scene (owner decision 1), while a later file that changes a grid of the listed files
		   still changes it: the grid is kept and its latest header is used. */
		const TArray<TSharedPtr<FJsonValue>>* ExtFiles = nullptr;
		if (Root->TryGetArrayField(TEXT("exterior_files"), ExtFiles))
		{
			TSet<int32> Keep;
			for (const TSharedPtr<FJsonValue>& Value : *ExtFiles)
			{
				FString File;
				if (!Value->TryGetString(File))
				{
					Error = TEXT("scene file: exterior_files must be a list of content file names");
					return false;
				}
				bool bFound = false;
				for (int32 I = 0; I < Content.Files.Num(); ++I)
				{
					if (FPaths::GetCleanFilename(Content.Files[I]).ToLower() == File.ToLower())
					{
						Keep.Add(I);
						bFound = true;
					}
				}
				if (!bFound)
				{
					Error = FString::Printf(TEXT("scene file: exterior_files names %s, which is not in the load order"), *File);
					return false;
				}
			}
			for (const TPair<FIntPoint, FMwContentCell>& Cell : Content.Exteriors)
			{
				if (Keep.Contains(Cell.Value.DefiningFile))
				{
					Scene.Cells.Add(Cell.Key);
				}
			}
		}
		else
		{
			Content.Exteriors.GetKeys(Scene.Cells);
		}
	}
	else if (Root->TryGetArrayField(TEXT("cells"), Cells))
	{
		for (const TSharedPtr<FJsonValue>& Cell : *Cells)
		{
			const TArray<TSharedPtr<FJsonValue>>* XY = nullptr;
			double X, Y;
			if (!Cell.IsValid() || !Cell->TryGetArray(XY) || XY->Num() < 2 || !(*XY)[0]->TryGetNumber(X) || !(*XY)[1]->TryGetNumber(Y))
			{
				Error = TEXT("scene file has a cells entry that is not an [x, y] array");
				return false;
			}
			const FIntPoint Grid(static_cast<int32>(X), static_cast<int32>(Y));
			if (!Content.Exteriors.Contains(Grid))
			{
				Error = FString::Printf(TEXT("scene file: exterior cell %d,%d not found in the content"), Grid.X, Grid.Y);
				return false;
			}
			Scene.Cells.Add(Grid);
		}
	}
	else
	{
		Error = TEXT("scene file has no cells");
		return false;
	}
	Scene.Cells.Sort(&GridLess);
	Scene.Index.ExteriorGrids.Append(Scene.Cells);

	const TSharedPtr<FJsonObject>* Start = nullptr;
	if (Root->TryGetObjectField(TEXT("player_start"), Start))
	{
		double X, Y, Z;
		if (!(*Start)->TryGetNumberField(TEXT("x"), X) || !(*Start)->TryGetNumberField(TEXT("y"), Y) || !(*Start)->TryGetNumberField(TEXT("z"), Z)
			|| !(*Start)->TryGetNumberField(TEXT("rot_z"), Scene.PlayerRotZ))
		{
			Error = TEXT("scene file has an incomplete player_start (x, y, z, rot_z)");
			return false;
		}
		Scene.PlayerStartMw = FVector(X, Y, Z);
	}
	TArray<FString> Skip, NoCollision;
	if (!ReadStrings(Root, TEXT("skip_models"), Skip, Error) || !ReadStrings(Root, TEXT("no_collision_models"), NoCollision, Error))
	{
		return false;
	}
	for (const FString& Model : Skip)
	{
		Scene.SkipKeys.Add(MwModelKey(Model));
	}
	for (const FString& Model : NoCollision)
	{
		Scene.NoCollisionKeys.Add(MwModelKey(Model));
	}

	// Interiors: a list of names, or every interior of the content; in the order of their names as written.
	TArray<FString> InteriorKeys;
	FString AllInteriors;
	if (Root->TryGetStringField(TEXT("interiors"), AllInteriors))
	{
		if (AllInteriors != TEXT("all"))
		{
			Error = TEXT("scene file: interiors must be a list of cell names or all");
			return false;
		}
		Content.Interiors.GetKeys(InteriorKeys);
	}
	else
	{
		TArray<FString> Names;
		if (!ReadStrings(Root, TEXT("interiors"), Names, Error))
		{
			return false;
		}
		for (const FString& Name : Names)
		{
			if (!Content.Interiors.Contains(Name.ToLower()))
			{
				Error = FString::Printf(TEXT("scene file: interior cell %s not found in the content"), *Name);
				return false;
			}
			InteriorKeys.AddUnique(Name.ToLower());
		}
	}
	InteriorKeys.Sort([&Content](const FString& A, const FString& B)
	{
		return Content.Interiors[A].Name.Compare(Content.Interiors[B].Name, ESearchCase::CaseSensitive) < 0;
	});
	for (const FString& Key : InteriorKeys)
	{
		const FString& Name = Content.Interiors[Key].Name;
		Scene.Index.InteriorFiles.Add(Name.ToLower(), MwInteriorFileName(Name));
		Scene.Index.InteriorDisplayNames.Add(Name.ToLower(), Name);
	}

	// Island names (the first grid by order) and the entry of each interior: the first door that leads into it,
	// island cells by grid, then interiors by name.
	auto TakeDoors = [&Scene](const FMwCellDoc& Doc)
	{
		for (const FMwRef& Ref : Doc.Refs)
		{
			if (Ref.Door.IsSet() && !Ref.Door->Cell.IsEmpty() && !IsMarkerDoor(Ref.ModelPath))
			{
				const FString Key = Ref.Door->Cell.ToLower();
				if (Scene.Index.InteriorFiles.Contains(Key) && !Scene.Index.InteriorEntries.Contains(Key))
				{
					FMwDoorDesc Entry;
					Entry.Pos = Ref.Door->Pos;
					Entry.RotDeg = Ref.Door->RotDeg;
					Scene.Index.InteriorEntries.Add(Key, Entry);
				}
			}
		}
	};
	for (const FIntPoint& Grid : Scene.Cells)
	{
		FMwCellDoc Doc;
		if (!MwCellDocFromContent(Content, Grid, Doc))
		{
			Error = FString::Printf(TEXT("exterior cell %d,%d cannot be read"), Grid.X, Grid.Y);
			return false;
		}
		TakeDoors(Doc);
		if (!Doc.Name.IsEmpty() && !Scene.Index.ExteriorNames.Contains(Doc.Name.ToLower()))
		{
			Scene.Index.ExteriorNames.Add(Doc.Name.ToLower(), Grid);
			Scene.Index.ExteriorDisplayNames.Add(Doc.Name.ToLower(), Doc.Name);
		}
	}
	for (const FString& Key : InteriorKeys)
	{
		FMwCellDoc Doc;
		if (!MwCellDocFromContent(Content, Content.Interiors[Key].Name, Doc))
		{
			Error = FString::Printf(TEXT("interior cell %s cannot be read"), *Content.Interiors[Key].Name);
			return false;
		}
		TakeDoors(Doc);
	}
	if (Scene.Cells.IsEmpty())
	{
		Error = TEXT("the scene has no cells");
		return false;
	}
	Out = MoveTemp(Scene);
	return true;
}

TArray<FString> MwSceneDiff(const FMwSceneDesc& A, const FMwSceneDesc& B)
{
	TArray<FString> Out;
	auto Check = [&Out](bool bSame, const TCHAR* What)
	{
		if (!bSame)
		{
			Out.Add(What);
		}
	};
	Check(A.Name == B.Name, TEXT("name"));
	Check(A.Cells == B.Cells, TEXT("cells"));
	Check(A.PlayerStartMw.Equals(B.PlayerStartMw, 1e-6) && FMath::IsNearlyEqual(A.PlayerRotZ, B.PlayerRotZ, 1e-6), TEXT("player_start"));
	Check(A.SkipKeys.Num() == B.SkipKeys.Num() && A.SkipKeys.Includes(B.SkipKeys), TEXT("skip_models"));
	Check(A.NoCollisionKeys.Num() == B.NoCollisionKeys.Num() && A.NoCollisionKeys.Includes(B.NoCollisionKeys), TEXT("no_collision_models"));
	Check(A.Index.ExteriorGrids.Num() == B.Index.ExteriorGrids.Num() && A.Index.ExteriorGrids.Includes(B.Index.ExteriorGrids), TEXT("exterior grids"));
	Check(A.Index.InteriorFiles.OrderIndependentCompareEqual(B.Index.InteriorFiles), TEXT("interior files"));
	Check(A.Index.InteriorDisplayNames.OrderIndependentCompareEqual(B.Index.InteriorDisplayNames), TEXT("interior names"));
	Check(A.Index.ExteriorNames.OrderIndependentCompareEqual(B.Index.ExteriorNames), TEXT("exterior names"));
	Check(A.Index.ExteriorDisplayNames.OrderIndependentCompareEqual(B.Index.ExteriorDisplayNames), TEXT("exterior display names"));
	int32 EntryDiffs = A.Index.InteriorEntries.Num() != B.Index.InteriorEntries.Num() ? 1 : 0;
	FString FirstEntry;
	for (const TPair<FString, FMwDoorDesc>& Pair : A.Index.InteriorEntries)
	{
		const FMwDoorDesc* Other = B.Index.InteriorEntries.Find(Pair.Key);
		if (!Other || !Other->Pos.Equals(Pair.Value.Pos, 1e-3) || !Other->RotDeg.Equals(Pair.Value.RotDeg, 1e-3))
		{
			if (EntryDiffs++ == 0)
			{
				FirstEntry = Pair.Key;
			}
		}
	}
	if (EntryDiffs)
	{
		Out.Add(FString::Printf(TEXT("interior entries: %d differ (%d vs %d), first %s"), EntryDiffs, A.Index.InteriorEntries.Num(), B.Index.InteriorEntries.Num(), *FirstEntry));
	}
	return Out;
}
