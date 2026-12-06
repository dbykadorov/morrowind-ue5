#include "Data/MwCellSource.h"
#include "Data/MwLight.h"
#include "Data/MwEsmParse.h"
#include "Math/UnrealMathUtility.h"

static double RadiansToDegrees(double Rad)
{
	return Rad * 57.29577951308232;
}

// A reference to a NPC_ record goes into its own list next to the placed ones (runtime step 14): a person is an
// actor, not geometry.
static void AppendNpcRef(const FMwRef& R, FMwCellDoc& Out)
{
	if (R.RecordType != TEXT("NPC_"))
	{
		return;
	}
	FMwNpcRef Npc;
	Npc.Id = R.Id;
	Npc.BaseId = R.BaseId;
	Npc.Pos = R.Pos;
	Npc.RotDeg = R.RotDeg;
	Npc.Scale = R.Scale;
	Out.Npcs.Add(MoveTemp(Npc));
}

// A reference to a CREA or a LEVC record goes into the creature list of the cell the same way (runtime step 15).
// A LEVC reference names the list: Data/MwLeveled.h picks one of its entries when the cell is built.
static void AppendCreatureRef(const FMwRef& R, FMwCellDoc& Out)
{
	if (R.RecordType != TEXT("CREA") && R.RecordType != TEXT("LEVC"))
	{
		return;
	}
	FMwCreatureRef Creature;
	Creature.Id = R.Id;
	Creature.BaseId = R.BaseId;
	Creature.Pos = R.Pos;
	Creature.RotDeg = R.RotDeg;
	Creature.Scale = R.Scale;
	Out.Creatures.Add(MoveTemp(Creature));
}

static FMwLightDesc BuildLight(const FMwContentLight& L)
{
	FMwLightDesc Out;
	Out.Radius = static_cast<double>(L.Radius);
	Out.Color = FLinearColor(float(L.Color.X) / 255.0f, float(L.Color.Y) / 255.0f, float(L.Color.Z) / 255.0f);
	// The cell document keeps only the flags the game uses (extract_cell.light_document); the record has more bits.
	constexpr uint32 Known = MwLight::Negative | MwLight::Flicker | MwLight::OffByDefault | MwLight::FlickerSlow | MwLight::Pulse | MwLight::PulseSlow;
	Out.Flags = static_cast<uint32>(L.Flags) & Known;
	return Out;
}

bool MwCellDocFromContent(const FMwContent& Content, FIntPoint Grid, FMwCellDoc& Out)
{
	const FMwContentCell* CellPtr = Content.Exteriors.Find(Grid);
	if (CellPtr == nullptr)
	{
		return false;
	}
	Out = FMwCellDoc();
	Out.Grid = Grid;
	Out.Name = CellPtr->Name;
	// Land presence
	{
		bool bHasLand = false;
		if (const TPair<int32, FMwEsmRecord>* LandPair = Content.Lands.Find(Grid))
		{
			FMwEsmLand LandOut;
			if (MwEsmLandOf(LandPair->Value, LandOut))
			{
				bHasLand = true;
			}
		}
		Out.bHasLand = bHasLand;
	}
	// Refs
	for (const FMwContentRef& Ref : CellPtr->Refs)
	{
		FMwRef R;
		R.Id = FString::FromInt(Ref.RefNum);
		R.BaseId = Ref.Ref.BaseId;
		FString Key = Ref.Ref.BaseId;
		Key = Key.ToLower();
		const FMwContentObject* Obj = Content.Objects.Find(Key);
		if (Obj != nullptr)
		{
			R.RecordType = Obj->Type;
			R.ModelPath = Obj->Model;
		}
		else
		{
			R.RecordType = FString();
			R.ModelPath = FString();
		}
		R.Pos = Ref.Ref.Pos;
		// Convert radians to degrees
		R.RotDeg = FVector(RadiansToDegrees(Ref.Ref.Rot.X), RadiansToDegrees(Ref.Ref.Rot.Y), RadiansToDegrees(Ref.Ref.Rot.Z));
		R.Scale = Ref.Ref.Scale;
		if (R.RecordType == TEXT("LIGH"))
		{
			const FMwContentLight* Light = Content.Lights.Find(Key);
			if (Light != nullptr)
			{
				R.Light = BuildLight(*Light);
			}
		}
		if (Ref.Ref.bHasDoor)
		{
			FMwDoorDesc Door;
			Door.Pos = Ref.Ref.DoorPos;
			Door.RotDeg = FVector(RadiansToDegrees(Ref.Ref.DoorRot.X), RadiansToDegrees(Ref.Ref.DoorRot.Y), RadiansToDegrees(Ref.Ref.DoorRot.Z));
			Door.Cell = Ref.Ref.DoorCell;
			R.Door = Door;
		}
		Out.Refs.Add(R);
		AppendNpcRef(R, Out);
		AppendCreatureRef(R, Out);
	}
	return true;
}

bool MwCellDocFromContent(const FMwContent& Content, const FString& InteriorName, FMwCellDoc& Out)
{
	FString Key = InteriorName;
	Key = Key.ToLower();
	const FMwContentCell* CellPtr = Content.Interiors.Find(Key);
	if (CellPtr == nullptr)
	{
		return false;
	}
	Out = FMwCellDoc();
	Out.Name = CellPtr->Name;
	// Interior environment
	{
		FMwInteriorEnv Env;
		Env.Name = CellPtr->Name;
		if (CellPtr->HeaderFile >= 0)
		{
			// The environment merged over the load order, not the last header alone (runtime step 30 portion 3b).
			const FMwEsmCellEnv& Parsed = CellPtr->Env;
			Env.Ambient = FLinearColor(Parsed.Ambient.X, Parsed.Ambient.Y, Parsed.Ambient.Z);
			Env.Sunlight = FLinearColor(Parsed.Sunlight.X, Parsed.Sunlight.Y, Parsed.Sunlight.Z);
			Env.FogColor = FLinearColor(Parsed.FogColor.X, Parsed.FogColor.Y, Parsed.FogColor.Z);
			Env.FogDensity = Parsed.FogDensity;
			if (Parsed.WaterHeight.IsSet())
			{
				Env.WaterHeight = Parsed.WaterHeight.GetValue();
			}
		}
		Out.Interior = Env;
	}
	Out.bHasLand = false;
	// Refs
	for (const FMwContentRef& Ref : CellPtr->Refs)
	{
		FMwRef R;
		R.Id = FString::FromInt(Ref.RefNum);
		R.BaseId = Ref.Ref.BaseId;
		FString LKey = Ref.Ref.BaseId;
		LKey = LKey.ToLower();
		const FMwContentObject* Obj = Content.Objects.Find(LKey);
		if (Obj != nullptr)
		{
			R.RecordType = Obj->Type;
			R.ModelPath = Obj->Model;
		}
		else
		{
			R.RecordType = FString();
			R.ModelPath = FString();
		}
		R.Pos = Ref.Ref.Pos;
		R.RotDeg = FVector(RadiansToDegrees(Ref.Ref.Rot.X), RadiansToDegrees(Ref.Ref.Rot.Y), RadiansToDegrees(Ref.Ref.Rot.Z));
		R.Scale = Ref.Ref.Scale;
		if (R.RecordType == TEXT("LIGH"))
		{
			const FMwContentLight* Light = Content.Lights.Find(LKey);
			if (Light != nullptr)
			{
				R.Light = BuildLight(*Light);
			}
		}
		if (Ref.Ref.bHasDoor)
		{
			FMwDoorDesc Door;
			Door.Pos = Ref.Ref.DoorPos;
			Door.RotDeg = FVector(RadiansToDegrees(Ref.Ref.DoorRot.X), RadiansToDegrees(Ref.Ref.DoorRot.Y), RadiansToDegrees(Ref.Ref.DoorRot.Z));
			Door.Cell = Ref.Ref.DoorCell;
			R.Door = Door;
		}
		Out.Refs.Add(R);
		AppendNpcRef(R, Out);
		AppendCreatureRef(R, Out);
	}
	return true;
}

TArray<FString> MwCellDocDiff(const FMwCellDoc& A, const FMwCellDoc& B)
{
	TArray<FString> Out;
	const double FloatTol = 1e-4;
	const double ColorTol = 1e-6;
	auto VecNear = [&](const FVector& A, const FVector& B) -> bool { return FMath::IsNearlyEqual(A.X, B.X, FloatTol) && FMath::IsNearlyEqual(A.Y, B.Y, FloatTol) && FMath::IsNearlyEqual(A.Z, B.Z, FloatTol); };
	auto ColorNear = [&](const FLinearColor& A, const FLinearColor& B) -> bool { return FMath::IsNearlyEqual(A.R, B.R, ColorTol) && FMath::IsNearlyEqual(A.G, B.G, ColorTol) && FMath::IsNearlyEqual(A.B, B.B, ColorTol); };
	if (A.Grid.IsSet() != B.Grid.IsSet())
	{
		Out.Add(TEXT("Grid presence differs"));
	}
	else if (A.Grid.IsSet())
	{
		if (A.Grid.GetValue() != B.Grid.GetValue())
		{
			Out.Add(FString::Printf(TEXT("Grid: %d,%d != %d,%d"), A.Grid.GetValue().X, A.Grid.GetValue().Y, B.Grid.GetValue().X, B.Grid.GetValue().Y));
		}
	}
	if (A.Interior.IsSet() != B.Interior.IsSet())
	{
		Out.Add(TEXT("Interior presence differs"));
	}
	else if (A.Interior.IsSet())
	{
		const FMwInteriorEnv& IA = A.Interior.GetValue();
		const FMwInteriorEnv& IB = B.Interior.GetValue();
		if (IA.Name != IB.Name)
		{
			Out.Add(FString::Printf(TEXT("Interior Name: %s != %s"), *IA.Name, *IB.Name));
		}
		if (!ColorNear(IA.Ambient, IB.Ambient))
		{
			Out.Add(TEXT("Interior Ambient differs"));
		}
		if (!ColorNear(IA.Sunlight, IB.Sunlight))
		{
			Out.Add(TEXT("Interior Sunlight differs"));
		}
		if (!ColorNear(IA.FogColor, IB.FogColor))
		{
			Out.Add(TEXT("Interior FogColor differs"));
		}
		if (!FMath::IsNearlyEqual(IA.FogDensity, IB.FogDensity, FloatTol))
		{
			Out.Add(TEXT("Interior FogDensity differs"));
		}
		if (IA.WaterHeight.IsSet() != IB.WaterHeight.IsSet())
		{
			Out.Add(TEXT("Interior WaterHeight presence differs"));
		}
		else if (IA.WaterHeight.IsSet() && !FMath::IsNearlyEqual(IA.WaterHeight.GetValue(), IB.WaterHeight.GetValue(), FloatTol))
		{
			Out.Add(TEXT("Interior WaterHeight differs"));
		}
	}
	if (A.Name != B.Name)
	{
		Out.Add(FString::Printf(TEXT("Name: %s != %s"), *A.Name, *B.Name));
	}
	if (A.bHasLand != B.bHasLand)
	{
		Out.Add(TEXT("bHasLand differs"));
	}
	if (A.Refs.Num() != B.Refs.Num())
	{
		Out.Add(FString::Printf(TEXT("Refs count: %d != %d"), A.Refs.Num(), B.Refs.Num()));
	}
	int32 Min = FMath::Min(A.Refs.Num(), B.Refs.Num());
	for (int32 I = 0; I < Min; ++I)
	{
		const FMwRef& RA = A.Refs[I];
		const FMwRef& RB = B.Refs[I];
		if (RA.Id != RB.Id)
		{
			Out.Add(FString::Printf(TEXT("Ref %d Id: %s != %s"), I, *RA.Id, *RB.Id));
		}
		if (RA.BaseId != RB.BaseId)
		{
			Out.Add(FString::Printf(TEXT("Ref %d BaseId: %s != %s"), I, *RA.BaseId, *RB.BaseId));
		}
		if (RA.RecordType != RB.RecordType)
		{
			Out.Add(FString::Printf(TEXT("Ref %d RecordType: %s != %s"), I, *RA.RecordType, *RB.RecordType));
		}
		if (RA.ModelPath != RB.ModelPath)
		{
			Out.Add(FString::Printf(TEXT("Ref %d ModelPath: %s != %s"), I, *RA.ModelPath, *RB.ModelPath));
		}
		if (!VecNear(RA.Pos, RB.Pos))
		{
			Out.Add(FString::Printf(TEXT("Ref %d Pos differs"), I));
		}
		if (!VecNear(RA.RotDeg, RB.RotDeg))
		{
			Out.Add(FString::Printf(TEXT("Ref %d RotDeg differs"), I));
		}
		if (!FMath::IsNearlyEqual(RA.Scale, RB.Scale, FloatTol))
		{
			Out.Add(FString::Printf(TEXT("Ref %d Scale differs"), I));
		}
		if (RA.Light.IsSet() != RB.Light.IsSet())
		{
			Out.Add(FString::Printf(TEXT("Ref %d Light presence differs"), I));
		}
		else if (RA.Light.IsSet())
		{
			const FMwLightDesc& LA = RA.Light.GetValue();
			const FMwLightDesc& LB = RB.Light.GetValue();
			if (!FMath::IsNearlyEqual(LA.Radius, LB.Radius, FloatTol))
			{
				Out.Add(FString::Printf(TEXT("Ref %d Light Radius differs"), I));
			}
			if (!ColorNear(LA.Color, LB.Color))
			{
				Out.Add(FString::Printf(TEXT("Ref %d Light Color differs"), I));
			}
			if (LA.Flags != LB.Flags)
			{
				Out.Add(FString::Printf(TEXT("Ref %d Light Flags differs"), I));
			}
		}
		if (RA.Door.IsSet() != RB.Door.IsSet())
		{
			Out.Add(FString::Printf(TEXT("Ref %d Door presence differs"), I));
		}
		else if (RA.Door.IsSet())
		{
			const FMwDoorDesc& DA = RA.Door.GetValue();
			const FMwDoorDesc& DB = RB.Door.GetValue();
			if (!VecNear(DA.Pos, DB.Pos))
			{
				Out.Add(FString::Printf(TEXT("Ref %d Door Pos differs"), I));
			}
			if (!VecNear(DA.RotDeg, DB.RotDeg))
			{
				Out.Add(FString::Printf(TEXT("Ref %d Door RotDeg differs"), I));
			}
			if (DA.Cell != DB.Cell)
			{
				Out.Add(FString::Printf(TEXT("Ref %d Door Cell differs"), I));
			}
		}
	}
	// The people of the cell (runtime step 14).
	if (A.Npcs.Num() != B.Npcs.Num())
	{
		Out.Add(FString::Printf(TEXT("Npcs count: %d != %d"), A.Npcs.Num(), B.Npcs.Num()));
	}
	const int32 MinNpcs = FMath::Min(A.Npcs.Num(), B.Npcs.Num());
	for (int32 I = 0; I < MinNpcs; ++I)
	{
		const FMwNpcRef& NA = A.Npcs[I];
		const FMwNpcRef& NB = B.Npcs[I];
		if (NA.Id != NB.Id)
		{
			Out.Add(FString::Printf(TEXT("Npc %d Id: %s != %s"), I, *NA.Id, *NB.Id));
		}
		if (NA.BaseId != NB.BaseId)
		{
			Out.Add(FString::Printf(TEXT("Npc %d BaseId: %s != %s"), I, *NA.BaseId, *NB.BaseId));
		}
		if (!VecNear(NA.Pos, NB.Pos))
		{
			Out.Add(FString::Printf(TEXT("Npc %d Pos differs"), I));
		}
		if (!VecNear(NA.RotDeg, NB.RotDeg))
		{
			Out.Add(FString::Printf(TEXT("Npc %d RotDeg differs"), I));
		}
		if (!FMath::IsNearlyEqual(NA.Scale, NB.Scale, FloatTol))
		{
			Out.Add(FString::Printf(TEXT("Npc %d Scale differs"), I));
		}
	}
	// The creatures of the cell (runtime step 15).
	if (A.Creatures.Num() != B.Creatures.Num())
	{
		Out.Add(FString::Printf(TEXT("Creatures count: %d != %d"), A.Creatures.Num(), B.Creatures.Num()));
	}
	const int32 MinCreatures = FMath::Min(A.Creatures.Num(), B.Creatures.Num());
	for (int32 I = 0; I < MinCreatures; ++I)
	{
		const FMwCreatureRef& CA = A.Creatures[I];
		const FMwCreatureRef& CB = B.Creatures[I];
		if (CA.Id != CB.Id)
		{
			Out.Add(FString::Printf(TEXT("Creature %d Id: %s != %s"), I, *CA.Id, *CB.Id));
		}
		if (CA.BaseId != CB.BaseId)
		{
			Out.Add(FString::Printf(TEXT("Creature %d BaseId: %s != %s"), I, *CA.BaseId, *CB.BaseId));
		}
		if (!VecNear(CA.Pos, CB.Pos))
		{
			Out.Add(FString::Printf(TEXT("Creature %d Pos differs"), I));
		}
		if (!VecNear(CA.RotDeg, CB.RotDeg))
		{
			Out.Add(FString::Printf(TEXT("Creature %d RotDeg differs"), I));
		}
		if (!FMath::IsNearlyEqual(CA.Scale, CB.Scale, FloatTol))
		{
			Out.Add(FString::Printf(TEXT("Creature %d Scale differs"), I));
		}
	}
	return Out;
}
