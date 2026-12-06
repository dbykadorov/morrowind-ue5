#include "Data/MwCellDoc.h"
#include "Data/MwLight.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	bool ReadXyz(const TSharedPtr<FJsonObject>& Parent, const TCHAR* Field, FVector& Out)
	{
		const TSharedPtr<FJsonObject>* O = nullptr;
		if (!Parent->TryGetObjectField(Field, O))
		{
			return false;
		}
		double X, Y, Z;
		if (!(*O)->TryGetNumberField(TEXT("x"), X) || !(*O)->TryGetNumberField(TEXT("y"), Y) || !(*O)->TryGetNumberField(TEXT("z"), Z))
		{
			return false;
		}
		Out = FVector(X, Y, Z);
		return true;
	}

	bool ReadColor(const TSharedPtr<FJsonObject>& Parent, const TCHAR* Field, FLinearColor& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
		double R, G, B;
		if (!Parent->TryGetArrayField(Field, A) || A->Num() != 3 || !(*A)[0]->TryGetNumber(R) || !(*A)[1]->TryGetNumber(G) || !(*A)[2]->TryGetNumber(B))
		{
			return false;
		}
		Out = FLinearColor(float(R), float(G), float(B));
		return true;
	}

	bool ReadLight(const TSharedPtr<FJsonObject>& O, FMwLightDesc& Out)
	{
		const TSharedPtr<FJsonObject>* Flags = nullptr;
		if (!O->TryGetNumberField(TEXT("radius"), Out.Radius) || !ReadColor(O, TEXT("color"), Out.Color) || !O->TryGetObjectField(TEXT("flags"), Flags))
		{
			return false;
		}
		const struct { const TCHAR* Name; uint32 Bit; } Bits[] = {
			{TEXT("negative"), MwLight::Negative}, {TEXT("flicker"), MwLight::Flicker}, {TEXT("flicker_slow"), MwLight::FlickerSlow},
			{TEXT("pulse"), MwLight::Pulse}, {TEXT("pulse_slow"), MwLight::PulseSlow}, {TEXT("off_by_default"), MwLight::OffByDefault}};
		for (const auto& Bit : Bits)
		{
			bool bOn = false;
			if ((*Flags)->TryGetBoolField(Bit.Name, bOn) && bOn)
			{
				Out.Flags |= Bit.Bit;
			}
		}
		return true;
	}

	bool ReadDoor(const TSharedPtr<FJsonObject>& O, FMwDoorDesc& Out)
	{
		if (!ReadXyz(O, TEXT("pos"), Out.Pos) || !ReadXyz(O, TEXT("rot"), Out.RotDeg))
		{
			return false;
		}
		// "cell": a name, or null for the exterior
		return !O->HasField(TEXT("cell")) || O->HasTypedField<EJson::Null>(TEXT("cell")) || O->TryGetStringField(TEXT("cell"), Out.Cell);
	}

	// One entry of the npcs array (runtime step 14): a person who stands in the cell.
	bool ReadNpcRef(const TSharedPtr<FJsonObject>& O, FMwNpcRef& Out)
	{
		if (!O->TryGetStringField(TEXT("id"), Out.Id) || !O->TryGetStringField(TEXT("base_id"), Out.BaseId))
		{
			return false;
		}
		if (!ReadXyz(O, TEXT("pos"), Out.Pos) || !ReadXyz(O, TEXT("rot"), Out.RotDeg))
		{
			return false;
		}
		O->TryGetNumberField(TEXT("scale"), Out.Scale);
		return true;
	}

	// One entry of the creatures array (runtime step 15): a creature of its own, or a leveled creature list.
	bool ReadCreatureRef(const TSharedPtr<FJsonObject>& O, FMwCreatureRef& Out)
	{
		if (!O->TryGetStringField(TEXT("id"), Out.Id) || !O->TryGetStringField(TEXT("base_id"), Out.BaseId))
		{
			return false;
		}
		if (!ReadXyz(O, TEXT("pos"), Out.Pos) || !ReadXyz(O, TEXT("rot"), Out.RotDeg))
		{
			return false;
		}
		O->TryGetNumberField(TEXT("scale"), Out.Scale);
		return true;
	}

	bool ReadInterior(const TSharedPtr<FJsonObject>& O, FMwInteriorEnv& Out)
	{
		if (!O->TryGetStringField(TEXT("name"), Out.Name) || !ReadColor(O, TEXT("ambient"), Out.Ambient) || !ReadColor(O, TEXT("sunlight"), Out.Sunlight)
			|| !ReadColor(O, TEXT("fog_color"), Out.FogColor) || !O->TryGetNumberField(TEXT("fog_density"), Out.FogDensity))
		{
			return false;
		}
		double Water;
		if (O->TryGetNumberField(TEXT("water_height"), Water))
		{
			Out.WaterHeight = Water;
		}
		return true;
	}
}

bool MwParseCellDoc(const FString& Json, FMwCellDoc& Out, FString& Error)
{
	Out = FMwCellDoc();
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
	{
		Error = TEXT("cell cache is not valid JSON");
		return false;
	}
	int32 Version = 0;
	if (!Root->TryGetNumberField(TEXT("format_version"), Version) || Version != 3)
	{
		Error = TEXT("cell cache has a missing or old format_version: run pipeline.py extract");
		return false;
	}
	FMwCellDoc Doc;
	// Island cell: grid {x, y}, interior null. Interior: grid null, interior {...}.
	const TSharedPtr<FJsonObject>* Grid = nullptr;
	const TSharedPtr<FJsonObject>* Env = nullptr;
	if (Root->TryGetObjectField(TEXT("grid"), Grid))
	{
		int32 GX, GY;
		if (!(*Grid)->TryGetNumberField(TEXT("x"), GX) || !(*Grid)->TryGetNumberField(TEXT("y"), GY))
		{
			Error = TEXT("cell cache has no grid {x, y}");
			return false;
		}
		Doc.Grid = FIntPoint(GX, GY);
	}
	else if (!Root->HasTypedField<EJson::Null>(TEXT("grid")) || !Root->TryGetObjectField(TEXT("interior"), Env))
	{
		Error = TEXT("cell cache has neither a grid {x, y} nor an interior");
		return false;
	}
	if (Env != nullptr)
	{
		FMwInteriorEnv Interior;
		if (!ReadInterior(*Env, Interior))
		{
			Error = TEXT("cell cache has an incomplete interior (name, ambient, sunlight, fog_color, fog_density)");
			return false;
		}
		Doc.Interior = MoveTemp(Interior);
	}
	Root->TryGetStringField(TEXT("cell_name"), Doc.Name);
	const TArray<TSharedPtr<FJsonValue>>* Refs = nullptr;
	if (!Root->TryGetArrayField(TEXT("refs"), Refs))
	{
		Error = TEXT("cell cache has no refs array");
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : *Refs)
	{
		const TSharedPtr<FJsonObject>* R = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(R))
		{
			Error = TEXT("cell cache has a refs entry that is not an object");
			return false;
		}
		FMwRef Ref;
		if (!(*R)->TryGetStringField(TEXT("id"), Ref.Id) || !(*R)->TryGetStringField(TEXT("base_id"), Ref.BaseId)
			|| !(*R)->TryGetStringField(TEXT("record_type"), Ref.RecordType) || !(*R)->TryGetStringField(TEXT("model_path"), Ref.ModelPath))
		{
			Error = TEXT("cell cache has a ref without id, base_id, record_type or model_path");
			return false;
		}
		if (!ReadXyz(*R, TEXT("pos"), Ref.Pos) || !ReadXyz(*R, TEXT("rot"), Ref.RotDeg))
		{
			Error = FString::Printf(TEXT("cell cache ref '%s' has no complete pos or rot {x, y, z}"), *Ref.Id);
			return false;
		}
		(*R)->TryGetNumberField(TEXT("scale"), Ref.Scale);
		const TSharedPtr<FJsonObject>* Extra = nullptr;
		if ((*R)->HasField(TEXT("light")) && !(*R)->HasTypedField<EJson::Null>(TEXT("light")))
		{
			FMwLightDesc Light;
			if (!(*R)->TryGetObjectField(TEXT("light"), Extra) || !ReadLight(*Extra, Light))
			{
				Error = FString::Printf(TEXT("cell cache ref '%s' has an incomplete light (radius, color, flags)"), *Ref.Id);
				return false;
			}
			Ref.Light = Light;
		}
		if ((*R)->HasField(TEXT("door")) && !(*R)->HasTypedField<EJson::Null>(TEXT("door")))
		{
			FMwDoorDesc Door;
			if (!(*R)->TryGetObjectField(TEXT("door"), Extra) || !ReadDoor(*Extra, Door))
			{
				Error = FString::Printf(TEXT("cell cache ref '%s' has an incomplete door (pos, rot, cell)"), *Ref.Id);
				return false;
			}
			Ref.Door = Door;
		}
		Doc.Refs.Add(MoveTemp(Ref));
	}
	// The people of the cell: an optional array, a cache written before runtime step 14 has none.
	const TArray<TSharedPtr<FJsonValue>>* Npcs = nullptr;
	Doc.bHasNpcsField = Root->HasField(TEXT("npcs"));
	if (Root->TryGetArrayField(TEXT("npcs"), Npcs))
	{
		for (const TSharedPtr<FJsonValue>& Value : *Npcs)
		{
			const TSharedPtr<FJsonObject>* N = nullptr;
			FMwNpcRef Npc;
			if (!Value.IsValid() || !Value->TryGetObject(N) || !ReadNpcRef(*N, Npc))
			{
				Error = TEXT("cell cache has an npcs entry without id, base_id and complete pos and rot {x, y, z}");
				return false;
			}
			Doc.Npcs.Add(MoveTemp(Npc));
		}
	}
	// The creatures of the cell: the same optional array, for a cache written before runtime step 15.
	const TArray<TSharedPtr<FJsonValue>>* Creatures = nullptr;
	Doc.bHasCreaturesField = Root->HasField(TEXT("creatures"));
	if (Root->TryGetArrayField(TEXT("creatures"), Creatures))
	{
		for (const TSharedPtr<FJsonValue>& Value : *Creatures)
		{
			const TSharedPtr<FJsonObject>* C = nullptr;
			FMwCreatureRef Creature;
			if (!Value.IsValid() || !Value->TryGetObject(C) || !ReadCreatureRef(*C, Creature))
			{
				Error = TEXT("cell cache has a creatures entry without id, base_id and complete pos and rot {x, y, z}");
				return false;
			}
			Doc.Creatures.Add(MoveTemp(Creature));
		}
	}
	Doc.bHasLand = Root->HasTypedField<EJson::Object>(TEXT("land"));
	Out = MoveTemp(Doc);
	return true;
}
