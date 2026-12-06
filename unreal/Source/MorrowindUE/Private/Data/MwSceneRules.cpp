#include "Data/MwSceneRules.h"

FString MwModelKey(const FString& ModelPath)
{
	return ModelPath.Replace(TEXT("\\"), TEXT("/")).TrimStartAndEnd().ToLower();
}

FString MwGlbKey(const FString& ModelKey)
{
	int32 Slash = INDEX_NONE;
	ModelKey.FindLastChar(TEXT('/'), Slash);
	int32 Dot = INDEX_NONE;
	ModelKey.FindLastChar(TEXT('.'), Dot);
	// pathlib: a leading dot of the file name is not a suffix
	const bool bHasSuffix = Dot > Slash + 1;
	return (bHasSuffix ? ModelKey.Left(Dot) : ModelKey) + TEXT(".glb");
}

FString MwTerrainKey(FIntPoint Grid)
{
	return FString::Printf(TEXT("terrain/terrain_%d_%d.glb"), Grid.X, Grid.Y);
}

EMwSkip MwSkipReason(const FString& RecordType, const FString& ModelPath, const TSet<FString>& SkipKeys)
{
	if (RecordType.IsEmpty())
	{
		return EMwSkip::UnknownObject;
	}
	static const TSet<FString> Actors = {TEXT("NPC_"), TEXT("CREA"), TEXT("LEVC"), TEXT("LEVI"), TEXT("BODY")};
	if (Actors.Contains(RecordType))
	{
		return EMwSkip::Actor;
	}
	if (ModelPath.IsEmpty())
	{
		// a light without a mesh still lights the cell
		return RecordType == TEXT("LIGH") ? EMwSkip::None : EMwSkip::NoModel;
	}
	const FString Key = MwModelKey(ModelPath);
	FString File = Key;
	int32 Slash;
	if (Key.FindLastChar(TEXT('/'), Slash))
	{
		File = Key.Mid(Slash + 1);
	}
	if (File.StartsWith(TEXT("editormarker")) || File.StartsWith(TEXT("marker_")))
	{
		return EMwSkip::Marker;
	}
	return SkipKeys.Contains(Key) ? EMwSkip::SkipList : EMwSkip::None;
}

const TCHAR* MwSkipName(EMwSkip Reason)
{
	switch (Reason)
	{
	case EMwSkip::UnknownObject: return TEXT("unknown_object");
	case EMwSkip::Actor: return TEXT("actor");
	case EMwSkip::NoModel: return TEXT("no_model");
	case EMwSkip::Marker: return TEXT("marker");
	case EMwSkip::SkipList: return TEXT("skip_list");
	default: return TEXT("");
	}
}

bool MwHasCollision(const FString& RecordType, const FString& ModelPath, const TSet<FString>& NoCollisionKeys)
{
	static const TSet<FString> CollisionTypes = {TEXT("STAT"), TEXT("DOOR"), TEXT("ACTI"), TEXT("CONT")};
	if (!CollisionTypes.Contains(RecordType))
	{
		return false;
	}
	if (ModelPath.IsEmpty())
	{
		return false;
	}
	const FString Key = MwModelKey(ModelPath);
	if (NoCollisionKeys.Contains(Key))
	{
		return false;
	}
	return true;
}

bool MwTerrainGridOfKey(const FString& Key, FIntPoint& OutGrid)
{
	static const FString Prefix = TEXT("terrain/terrain_");
	static const FString Suffix = TEXT(".glb");
	if (!Key.StartsWith(Prefix) || !Key.EndsWith(Suffix))
	{
		return false;
	}
	FString X, Y;
	const FString Middle = Key.Mid(Prefix.Len(), Key.Len() - Prefix.Len() - Suffix.Len());
	return Middle.Split(TEXT("_"), &X, &Y) && LexTryParseString(OutGrid.X, *X) && LexTryParseString(OutGrid.Y, *Y);
}
