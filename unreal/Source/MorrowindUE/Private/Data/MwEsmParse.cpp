#include "Data/MwEsmParse.h"
#include "Data/MwEsmReader.h"
#include "Misc/Paths.h"

static uint32 ReadUint32(const TArray<uint8>& Data, int32 Offset)
{
	if (Offset + 4 > Data.Num())
	{
		return 0;
	}
	uint32 V;
	FMemory::Memcpy(&V, Data.GetData() + Offset, 4);
	return V;
}

static int32 ReadInt32(const TArray<uint8>& Data, int32 Offset)
{
	if (Offset + 4 > Data.Num())
	{
		return 0;
	}
	int32 V;
	FMemory::Memcpy(&V, Data.GetData() + Offset, 4);
	return V;
}

static float ReadFloat(const TArray<uint8>& Data, int32 Offset)
{
	if (Offset + 4 > Data.Num())
	{
		return 0.f;
	}
	float V;
	FMemory::Memcpy(&V, Data.GetData() + Offset, 4);
	return V;
}

// Forward declarations: the definitions live further below, in the items section.
static int32 ReadInt16(const TArray<uint8>& Data, int32 Offset);
static int32 ReadUint16(const TArray<uint8>& Data, int32 Offset);

bool MwEsmObjectOf(const FMwEsmRecord& Rec, FString& OutIdLower, FString& OutModel)
{
	TArray<FMwEsmSub> Subs = MwEsmSubrecords(Rec.Data);
	FString Name;
	FString Model;
	for (const FMwEsmSub& Sub : Subs)
	{
		if (Sub.Type == TEXT("NAME") && Name.IsEmpty())
		{
			Name = MwEsmString(Rec.Data, Sub);
			Name = Name.TrimStartAndEnd();
		}
		if (Sub.Type == TEXT("MODL") && Model.IsEmpty())
		{
			Model = MwEsmString(Rec.Data, Sub);
			Model = Model.TrimStartAndEnd();
		}
	}
	if (Name.IsEmpty())
	{
		return false;
	}
	OutIdLower = Name;
	(void)OutIdLower.ToLower();
	FString CleanModel = Model;
	CleanModel.ReplaceInline(TEXT("\\"), TEXT("/"));
	OutModel = CleanModel;
	return true;
}

bool MwEsmLightOf(const FMwEsmRecord& Rec, FString& OutIdLower, int32& OutRadius, FIntVector& OutColor, int32& OutFlags)
{
	TArray<FMwEsmSub> Subs = MwEsmSubrecords(Rec.Data);
	FString Name;
	bool bFoundLHDT = false;
	for (const FMwEsmSub& Sub : Subs)
	{
		if (Sub.Type == TEXT("NAME") && Name.IsEmpty())
		{
			Name = MwEsmString(Rec.Data, Sub);
			Name = Name.TrimStartAndEnd();
		}
		if (Sub.Type == TEXT("LHDT"))
		{
			if (Sub.Size >= 24)
			{
				// layout: float weight, int, int, int radius
				int32 Off = Sub.Offset;
				// skip weight 4 bytes, then 3 ints
				int32 Radius = ReadInt32(Rec.Data, Off + 4 + 8); // weight 4, int1 4, int2 4 => radius at offset 12+4=16? Let's compute: offset 0 weight, 4 int1, 8 int2, 12 int3 (radius)
				// Actually int3 at offset 12
				// We'll just read at offset +12
				// But we already used Off+4+8 = Off+12
				Radius = ReadInt32(Rec.Data, Off + 12);
				// colour bytes at offset 16
				uint8 R = Rec.Data[Off + 16];
				uint8 G = Rec.Data[Off + 17];
				uint8 B = Rec.Data[Off + 18];
				int32 Flags = ReadInt32(Rec.Data, Off + 20);
				OutRadius = Radius;
				OutColor = FIntVector(R, G, B);
				OutFlags = Flags;
				bFoundLHDT = true;
			}
		}
	}
	if (Name.IsEmpty() || !bFoundLHDT)
	{
		return false;
	}
	OutIdLower = Name;
	(void)OutIdLower.ToLower();
	return true;
}

FMwEsmCellHeader MwEsmCellHeaderOf(const FMwEsmRecord& Rec)
{
	FMwEsmCellHeader Header;
	TArray<FMwEsmSub> Subs = MwEsmSubrecords(Rec.Data);
	FString Name;
	for (const FMwEsmSub& Sub : Subs)
	{
		if (Sub.Type == TEXT("FRMR"))
		{
			break;
		}
		if (Sub.Type == TEXT("DATA") && Sub.Size >= 12)
		{
			int32 Off = Sub.Offset;
			uint32 Flags = ReadUint32(Rec.Data, Off);
			int32 GridX = ReadInt32(Rec.Data, Off + 4);
			int32 GridY = ReadInt32(Rec.Data, Off + 8);
			Header.Flags = Flags;
			Header.Grid = FIntPoint(GridX, GridY);
			Header.bValid = true;
		}
		if (Sub.Type == TEXT("NAME"))
		{
			Name = MwEsmString(Rec.Data, Sub);
			Name = Name.TrimStartAndEnd();
		}
	}
	Header.Name = Name;
	return Header;
}

void MwEsmCellEnvApply(FMwEsmCellEnv& Into, const FMwEsmRecord& Rec)
{
	TArray<FMwEsmSub> Subs = MwEsmSubrecords(Rec.Data);
	uint32 Flags = 0;
	bool bHasFlags = false;
	double WaterValue = 0.0;
	bool bHasWaterValue = false;
	bool bStop = false;
	for (const FMwEsmSub& Sub : Subs)
	{
		if (Sub.Type == TEXT("FRMR"))
		{
			bStop = true;
			break;
		}
		if (Sub.Type == TEXT("DATA") && Sub.Size >= 4)
		{
			Flags = ReadUint32(Rec.Data, Sub.Offset);
			bHasFlags = true;
		}
		if (Sub.Type == TEXT("AMBI") && Sub.Size >= 16)
		{
			int32 Off = Sub.Offset;
			const uint8* P = Rec.Data.GetData() + Off;
			// AMBI replaces the whole ambient block: the ambient, the sunlight, the fog colour and the density.
			Into.Ambient = FVector3f(P[0] / 255.f, P[1] / 255.f, P[2] / 255.f);
			// Three RGBA colours (4 bytes each), then the fog density.
			Into.Sunlight = FVector3f(P[4] / 255.f, P[5] / 255.f, P[6] / 255.f);
			Into.FogColor = FVector3f(P[8] / 255.f, P[9] / 255.f, P[10] / 255.f);
			Into.FogDensity = ReadFloat(Rec.Data, Off + 12);
			Into.bHasAmbi = true;
		}
		if (Sub.Type == TEXT("WHGT") && Sub.Size >= 4)
		{
			WaterValue = ReadFloat(Rec.Data, Sub.Offset);
			bHasWaterValue = true;
		}
		if (Sub.Type == TEXT("INTV") && Sub.Size >= 4 && !bHasWaterValue)
		{
			int32 V = ReadInt32(Rec.Data, Sub.Offset);
			WaterValue = static_cast<double>(V);
			bHasWaterValue = true;
		}
	}
	// The flags of the latest record decide, as OpenMW does (oldcell->mData = cell.mData).
	if (bHasFlags)
	{
		Into.Flags = Flags;
		Into.bHasFlags = true;
	}
	if (Into.Flags & 0x02)
	{
		// WHGT / INTV of this record replace the water level; without them the level of the earlier file stays.
		if (bHasWaterValue)
		{
			Into.WaterHeight = WaterValue;
		}
		else if (!Into.WaterHeight.IsSet())
		{
			Into.WaterHeight = 0.0;
		}
		Into.bHasWater = true;
	}
	else
	{
		Into.WaterHeight = TOptional<double>();
		Into.bHasWater = false;
	}
}

FMwEsmCellEnv MwEsmCellEnvOf(const FMwEsmRecord& Rec)
{
	// One record only: used by the tests and the tools. The content builder merges over the load order.
	FMwEsmCellEnv Env;
	MwEsmCellEnvApply(Env, Rec);
	return Env;
}

// cellref.cpp closes a reference with a rule of its own: "if (cellRef.mLockLevel == 0 && !cellRef.mKey.empty())"
// the lock becomes UnbreakableLock and the trap is dropped - a reference with a key and no lock level is locked
// for good (tools/tes3tool/items.py parse_cell_references keeps the same rule).
static void MwEsmApplyRefLockRule(FMwEsmRef& Ref)
{
	if (Ref.LockLevel == 0 && !Ref.Key.IsEmpty())
	{
		Ref.LockLevel = MwEsmUnbreakableLock;
		Ref.Trap.Empty();
	}
}

TArray<FMwEsmRef> MwEsmCellRefsOf(const FMwEsmRecord& Rec)
{
	TArray<FMwEsmRef> Out;
	TArray<FMwEsmSub> Subs = MwEsmSubrecords(Rec.Data);
	if (Subs.Num() == 0)
	{
		return Out;
	}
	int32 I = 0;
	bool bPendingActive = false;
	uint32 PendingFrMr = 0;
	FIntPoint PendingGrid;
	FMwEsmRef CurRef;
	bool bHasCur = false;
	while (I < Subs.Num())
	{
		const FMwEsmSub& Sub = Subs[I];
		if (Sub.Type == TEXT("FRMR"))
		{
			if (bHasCur)
			{
				MwEsmApplyRefLockRule(CurRef);
				Out.Add(CurRef);
			}
			CurRef = FMwEsmRef();
			bHasCur = true;
			uint32 Frmr = 0;
			if (Sub.Size >= 4)
			{
				Frmr = ReadUint32(Rec.Data, Sub.Offset);
			}
			CurRef.Frmr = Frmr;
			if (bPendingActive && Frmr == PendingFrMr)
			{
				CurRef.MovedTo = PendingGrid;
				bPendingActive = false;
			}
			I++;
			continue;
		}
		if (bHasCur)
		{
			if (Sub.Type == TEXT("NAME"))
			{
				CurRef.BaseId = MwEsmString(Rec.Data, Sub);
				CurRef.BaseId = CurRef.BaseId.TrimStartAndEnd();
			}
			else if (Sub.Type == TEXT("DATA") && Sub.Size >= 24)
			{
				int32 Off = Sub.Offset;
				float X = ReadFloat(Rec.Data, Off);
				float Y = ReadFloat(Rec.Data, Off + 4);
				float Z = ReadFloat(Rec.Data, Off + 8);
				float RX = ReadFloat(Rec.Data, Off + 12);
				float RY = ReadFloat(Rec.Data, Off + 16);
				float RZ = ReadFloat(Rec.Data, Off + 20);
				CurRef.Pos = FVector(X, Y, Z);
				CurRef.Rot = FVector(RX, RY, RZ);
			}
			else if (Sub.Type == TEXT("DODT") && Sub.Size >= 24)
			{
				int32 Off = Sub.Offset;
				float X = ReadFloat(Rec.Data, Off);
				float Y = ReadFloat(Rec.Data, Off + 4);
				float Z = ReadFloat(Rec.Data, Off + 8);
				float RX = ReadFloat(Rec.Data, Off + 12);
				float RY = ReadFloat(Rec.Data, Off + 16);
				float RZ = ReadFloat(Rec.Data, Off + 20);
				CurRef.bHasDoor = true;
				CurRef.DoorPos = FVector(X, Y, Z);
				CurRef.DoorRot = FVector(RX, RY, RZ);
			}
			else if (Sub.Type == TEXT("DNAM"))
			{
				CurRef.DoorCell = MwEsmString(Rec.Data, Sub);
				CurRef.DoorCell = CurRef.DoorCell.TrimStartAndEnd();
			}
			else if (Sub.Type == TEXT("XSCL") && Sub.Size >= 4)
			{
				CurRef.Scale = ReadFloat(Rec.Data, Sub.Offset);
				// cellref.cpp keeps the scale clamped: "cellRef.mScale = std::clamp(cellRef.mScale, 0.5f, 2.0f)".
				// Scale stays the number of the file, which is what the scene code places the reference with.
				CurRef.ScaleClamped = FMath::Clamp(CurRef.Scale, MwEsmScaleMin, MwEsmScaleMax);
			}
			else if (Sub.Type == TEXT("ANAM"))
			{
				CurRef.Owner = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
			}
			else if (Sub.Type == TEXT("BNAM"))
			{
				CurRef.GlobalVariable = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
			}
			else if (Sub.Type == TEXT("XSOL"))
			{
				CurRef.Soul = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
			}
			else if (Sub.Type == TEXT("CNAM"))
			{
				CurRef.Faction = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
			}
			else if (Sub.Type == TEXT("INDX") && Sub.Size >= 4)
			{
				// The faction rank of the CNAM before it (cellref.cpp reads INDX after CNAM).
				CurRef.FactionRank = ReadInt32(Rec.Data, Sub.Offset);
			}
			else if (Sub.Type == TEXT("XCHG") && Sub.Size >= 4)
			{
				CurRef.EnchantCharge = static_cast<double>(ReadFloat(Rec.Data, Sub.Offset));
			}
			else if (Sub.Type == TEXT("INTV") && Sub.Size >= 4)
			{
				// The charge or the count of the reference; the gold of a cell carries it with NAM9.
				CurRef.Charge = ReadInt32(Rec.Data, Sub.Offset);
			}
			else if (Sub.Type == TEXT("NAM9") && Sub.Size >= 4)
			{
				// "This is 5 for Gold_005 references, 100 for Gold_100 and so on" (cellref.cpp).
				CurRef.GoldValue = ReadInt32(Rec.Data, Sub.Offset);
			}
			else if (Sub.Type == TEXT("FLTV") && Sub.Size >= 4)
			{
				// cellref.cpp reads the subrecord named FLTV into an int: the lock level of the file is an int.
				CurRef.LockLevel = ReadInt32(Rec.Data, Sub.Offset);
			}
			else if (Sub.Type == TEXT("KNAM"))
			{
				CurRef.Key = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
			}
			else if (Sub.Type == TEXT("TNAM"))
			{
				CurRef.Trap = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
			}
			else if (Sub.Type == TEXT("SCRI"))
			{
				// The script a cell overrides for one reference; see FMwEsmRef::Script.
				CurRef.Script = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
			}
			else if (Sub.Type == TEXT("UNAM") && Sub.Size >= 1)
			{
				CurRef.ReferenceBlocked = Rec.Data[Sub.Offset];
			}
			else if (Sub.Type == TEXT("DELE"))
			{
				CurRef.bDeleted = true;
			}
			else if (Sub.Type == TEXT("MVRF") && Sub.Size >= 4)
			{
				bPendingActive = true;
				PendingFrMr = ReadUint32(Rec.Data, Sub.Offset);
			}
			else if (Sub.Type == TEXT("CNDT") && Sub.Size >= 8 && bPendingActive)
			{
				int32 X = ReadInt32(Rec.Data, Sub.Offset);
				int32 Y = ReadInt32(Rec.Data, Sub.Offset + 4);
				PendingGrid = FIntPoint(X, Y);
			}
		}
		else
		{
			if (Sub.Type == TEXT("MVRF") && Sub.Size >= 4)
			{
				bPendingActive = true;
				PendingFrMr = ReadUint32(Rec.Data, Sub.Offset);
			}
			else if (Sub.Type == TEXT("CNDT") && Sub.Size >= 8 && bPendingActive)
			{
				int32 X = ReadInt32(Rec.Data, Sub.Offset);
				int32 Y = ReadInt32(Rec.Data, Sub.Offset + 4);
				PendingGrid = FIntPoint(X, Y);
			}
		}
		I++;
	}
	if (bHasCur)
	{
		MwEsmApplyRefLockRule(CurRef);
		Out.Add(CurRef);
	}
	return Out;
}

static void DecodeVHGT(const TArray<uint8>& Data, int32 Offset, int32 Size, TArray<float>& OutHeights)
{
	// expects at least 4 + 4225 bytes
	if (Size < 4 + 65 * 65)
	{
		return;
	}
	float OffsetVal = ReadFloat(Data, Offset);
	const uint8* Ptr = Data.GetData() + Offset + 4;
	TArray<int8> Deltas;
	Deltas.SetNumUninitialized(65 * 65);
	for (int32 i = 0; i < 65 * 65; ++i)
	{
		Deltas[i] = static_cast<int8>(Ptr[i]);
	}
	OutHeights.SetNumUninitialized(65 * 65);
	double RowValue = OffsetVal;
	for (int32 Y = 0; Y < 65; ++Y)
	{
		RowValue += Deltas[Y * 65];
		double Value = RowValue;
		OutHeights[Y * 65] = static_cast<float>(Value * 8.0);
		for (int32 X = 1; X < 65; ++X)
		{
			Value += Deltas[Y * 65 + X];
			OutHeights[Y * 65 + X] = static_cast<float>(Value * 8.0);
		}
	}
}

static void DecodeVNML(const TArray<uint8>& Data, int32 Offset, int32 Size, TArray<FIntVector>& OutNormals)
{
	int32 Count = 65 * 65;
	if (Size < Count * 3)
	{
		return;
	}
	OutNormals.SetNumUninitialized(Count);
	const uint8* Ptr = Data.GetData() + Offset;
	for (int32 i = 0; i < Count; ++i)
	{
		int8 Nx = static_cast<int8>(Ptr[i * 3]);
		int8 Ny = static_cast<int8>(Ptr[i * 3 + 1]);
		int8 Nz = static_cast<int8>(Ptr[i * 3 + 2]);
		OutNormals[i] = FIntVector(Nx, Ny, Nz);
	}
}

static void DecodeVTEX(const TArray<uint8>& Data, int32 Offset, int32 Size, TArray<int32>& OutTex)
{
	if (Size < 256 * 2)
	{
		return;
	}
	OutTex.SetNumUninitialized(256);
	const uint8* Ptr = Data.GetData() + Offset;
	int32 ReadIdx = 0;
	for (int32 Y1 = 0; Y1 < 4; ++Y1)
	{
		for (int32 X1 = 0; X1 < 4; ++X1)
		{
			for (int32 Y2 = 0; Y2 < 4; ++Y2)
			{
				for (int32 X2 = 0; X2 < 4; ++X2)
				{
					uint16 V;
					FMemory::Memcpy(&V, Ptr + ReadIdx * 2, 2);
					int32 Row = Y1 * 4 + Y2;
					int32 Col = X1 * 4 + X2;
					OutTex[Row * 16 + Col] = V;
					ReadIdx++;
				}
			}
		}
	}
}

bool MwEsmLandOf(const FMwEsmRecord& Rec, FMwEsmLand& Out)
{
	TArray<FMwEsmSub> Subs = MwEsmSubrecords(Rec.Data);
	bool bHasIntv = false;
	bool bHasVHGT = false;
	uint32 DataFlags = 0;
	TArray<uint8> VHGTData;
	int32 VHGTOffset = -1;
	int32 VHGTSize = 0;
	TArray<uint8> VCLRData;
	int32 VCLROffset = -1;
	int32 VCLRSize = 0;
	TArray<uint8> VNMLData;
	int32 VNMLOffset = -1;
	int32 VNMLSize = 0;
	TArray<uint8> VTEXData;
	int32 VTEXOffset = -1;
	int32 VTEXSize = 0;
	FIntPoint Grid;
	for (const FMwEsmSub& Sub : Subs)
	{
		if (Sub.Type == TEXT("INTV") && Sub.Size >= 8)
		{
			int32 X = ReadInt32(Rec.Data, Sub.Offset);
			int32 Y = ReadInt32(Rec.Data, Sub.Offset + 4);
			Grid = FIntPoint(X, Y);
			bHasIntv = true;
		}
		if (Sub.Type == TEXT("DATA") && Sub.Size >= 4)
		{
			DataFlags = ReadUint32(Rec.Data, Sub.Offset);
		}
		if (Sub.Type == TEXT("VHGT"))
		{
			bHasVHGT = true;
			VHGTOffset = Sub.Offset;
			VHGTSize = Sub.Size;
		}
		if (Sub.Type == TEXT("VCLR"))
		{
			VCLROffset = Sub.Offset;
			VCLRSize = Sub.Size;
		}
		if (Sub.Type == TEXT("VNML"))
		{
			VNMLOffset = Sub.Offset;
			VNMLSize = Sub.Size;
		}
		if (Sub.Type == TEXT("VTEX"))
		{
			VTEXOffset = Sub.Offset;
			VTEXSize = Sub.Size;
		}
	}
	if (!bHasIntv || !bHasVHGT)
	{
		return false;
	}
	Out.Grid = Grid;
	DecodeVHGT(Rec.Data, VHGTOffset, VHGTSize, Out.Heights);
	// Colors
	if (VCLROffset >= 0 && (DataFlags & 0x02))
	{
		Out.Colors.SetNumUninitialized(65 * 65);
		const uint8* Ptr = Rec.Data.GetData() + VCLROffset;
		for (int32 i = 0; i < 65 * 65; ++i)
		{
			uint8 R = Ptr[i * 3];
			uint8 G = Ptr[i * 3 + 1];
			uint8 B = Ptr[i * 3 + 2];
			Out.Colors[i] = FVector3f(R / 255.f, G / 255.f, B / 255.f);
		}
	}
	else
	{
		Out.Colors.SetNumUninitialized(65 * 65);
		for (int32 i = 0; i < 65 * 65; ++i)
		{
			Out.Colors[i] = FVector3f(0.5f, 0.5f, 0.5f);
		}
	}
	// Normals
	if (VNMLOffset >= 0)
	{
		DecodeVNML(Rec.Data, VNMLOffset, VNMLSize, Out.Normals);
	}
	else
	{
		Out.Normals.SetNumUninitialized(65 * 65);
		for (int32 i = 0; i < 65 * 65; ++i)
		{
			Out.Normals[i] = FIntVector(0, 0, 127);
		}
	}
	// Texture indices
	if (VTEXOffset >= 0)
	{
		DecodeVTEX(Rec.Data, VTEXOffset, VTEXSize, Out.TextureIndices);
	}
	else
	{
		Out.TextureIndices.SetNumUninitialized(256);
		for (int32 i = 0; i < 256; ++i)
		{
			Out.TextureIndices[i] = 0;
		}
	}
	return true;
}

bool MwEsmLandTextureOf(const FMwEsmRecord& Rec, int32& OutIndex, FString& OutTexture)
{
	TArray<FMwEsmSub> Subs = MwEsmSubrecords(Rec.Data);
	bool bHasIntv = false;
	bool bHasData = false;
	int32 Index = -1;
	FString Texture;
	for (const FMwEsmSub& Sub : Subs)
	{
		if (Sub.Type == TEXT("INTV") && Sub.Size >= 4)
		{
			Index = ReadInt32(Rec.Data, Sub.Offset);
			bHasIntv = true;
		}
		if (Sub.Type == TEXT("DATA"))
		{
			Texture = MwEsmString(Rec.Data, Sub);
			Texture = Texture.TrimStartAndEnd();
			bHasData = true;
		}
	}
	if (bHasIntv && bHasData)
	{
		OutIndex = Index;
		OutTexture = Texture;
		return true;
	}
	return false;
}

// The first 32 bytes of a subrecord, cut at the first zero byte (an SNAM sound name).
static FString ReadRegionSoundName(const TArray<uint8>& Data, const FMwEsmSub& Sub)
{
	FMwEsmSub Name;
	Name.Type = Sub.Type;
	Name.Offset = Sub.Offset;
	Name.Size = FMath::Min(Sub.Size, 32);
	return MwEsmString(Data, Name);
}

FMwEsmGlobal MwEsmGlobalOf(const FMwEsmRecord& Rec)
{
	FMwEsmGlobal Out;
	for (const FMwEsmSub& Sub : MwEsmSubrecords(Rec.Data))
	{
		if (Sub.Type == TEXT("NAME"))
		{
			// Python strips the global name.
			Out.Id = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("FNAM") && Sub.Size >= 1)
		{
			Out.Type = static_cast<TCHAR>(Rec.Data[Sub.Offset]);
		}
		else if (Sub.Type == TEXT("FLTV") && Sub.Size >= 4)
		{
			Out.Value = ReadFloat(Rec.Data, Sub.Offset);
		}
	}
	return Out;
}

FMwEsmRegion MwEsmRegionOf(const FMwEsmRecord& Rec)
{
	FMwEsmRegion Out;
	Out.Weather.Init(0, 10);
	for (const FMwEsmSub& Sub : MwEsmSubrecords(Rec.Data))
	{
		if (Sub.Type == TEXT("NAME"))
		{
			Out.Id = MwEsmString(Rec.Data, Sub);
		}
		else if (Sub.Type == TEXT("FNAM"))
		{
			Out.Name = MwEsmString(Rec.Data, Sub);
		}
		else if (Sub.Type == TEXT("BNAM"))
		{
			Out.SleepCreature = MwEsmString(Rec.Data, Sub);
		}
		else if (Sub.Type == TEXT("WEAT"))
		{
			for (int32 i = 0; i < 10; ++i)
			{
				Out.Weather[i] = i < Sub.Size ? Rec.Data[Sub.Offset + i] : 0;
			}
		}
		else if (Sub.Type == TEXT("SNAM") && Sub.Size >= 33)
		{
			FMwEsmRegionSound Sound;
			Sound.Sound = ReadRegionSoundName(Rec.Data, Sub);
			Sound.Chance = Rec.Data[Sub.Offset + 32];
			Out.Sounds.Add(Sound);
		}
	}
	return Out;
}

FString MwEsmCellRegionOf(const FMwEsmRecord& Rec)
{
	for (const FMwEsmSub& Sub : MwEsmSubrecords(Rec.Data))
	{
		if (Sub.Type == TEXT("FRMR"))
		{
			break;
		}
		if (Sub.Type == TEXT("RGNN"))
		{
			// Python strips the region name.
			return MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
	}
	return FString();
}

FMwEsmSound MwEsmSoundOf(const FMwEsmRecord& Rec)
{
	FMwEsmSound Out;
	for (const FMwEsmSub& Sub : MwEsmSubrecords(Rec.Data))
	{
		if (Sub.Type == TEXT("NAME"))
		{
			Out.Id = MwEsmString(Rec.Data, Sub);
		}
		else if (Sub.Type == TEXT("FNAM"))
		{
			Out.File = MwEsmString(Rec.Data, Sub);
		}
		else if (Sub.Type == TEXT("DATA") && Sub.Size >= 3)
		{
			// One unsigned byte each: volume, min range, max range.
			Out.Volume = Rec.Data[Sub.Offset];
			Out.MinRange = Rec.Data[Sub.Offset + 1];
			Out.MaxRange = Rec.Data[Sub.Offset + 2];
		}
	}
	return Out;
}

FMwEsmDoorSounds MwEsmDoorSoundsOf(const FMwEsmRecord& Rec)
{
	FMwEsmDoorSounds Out;
	for (const FMwEsmSub& Sub : MwEsmSubrecords(Rec.Data))
	{
		if (Sub.Type == TEXT("NAME"))
		{
			Out.Id = MwEsmString(Rec.Data, Sub);
		}
		else if (Sub.Type == TEXT("SNAM"))
		{
			Out.Open = MwEsmString(Rec.Data, Sub);
		}
		else if (Sub.Type == TEXT("ANAM"))
		{
			Out.Close = MwEsmString(Rec.Data, Sub);
		}
	}
	return Out;
}

FString MwEsmLightSoundOf(const FMwEsmRecord& Rec)
{
	for (const FMwEsmSub& Sub : MwEsmSubrecords(Rec.Data))
	{
		if (Sub.Type == TEXT("SNAM"))
		{
			return MwEsmString(Rec.Data, Sub);
		}
	}
	return FString();
}

static FString ReadNpcItemId(const TArray<uint8>& Data, const FMwEsmSub& Sub)
{
	// An NPCO subrecord: an int32 count and the 32 byte id of the item.
	FMwEsmSub Id;
	Id.Type = Sub.Type;
	Id.Offset = Sub.Offset + 4;
	Id.Size = 32;
	return MwEsmString(Data, Id).TrimStartAndEnd();
}

FMwEsmNpc MwEsmNpcOf(const FMwEsmRecord& Rec)
{
	FMwEsmNpc Out;
	for (const FMwEsmSub& Sub : MwEsmSubrecords(Rec.Data))
	{
		if (Sub.Type == TEXT("NAME"))
		{
			Out.Id = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("FNAM"))
		{
			Out.Name = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("RNAM"))
		{
			Out.Race = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("CNAM"))
		{
			Out.Class = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("BNAM"))
		{
			Out.Head = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("KNAM"))
		{
			Out.Hair = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("MODL"))
		{
			Out.Model = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("FLAG") && Sub.Size >= 4)
		{
			// Bit 0x0001 of the FLAG int32 marks a female NPC, bit 0x0010 an auto-calculated one; a shorter
			// FLAG leaves both false.
			const uint32 Flag = ReadUint32(Rec.Data, Sub.Offset);
			Out.bFemale = (Flag & 0x0001) != 0;
			Out.bAutoCalc = (Flag & 0x0010) != 0;
		}
		else if (Sub.Type == TEXT("NPDT"))
		{
			// NPDT of loadnpc.hpp: the full 52 byte subrecord (int16 Level, the eight uint8 attributes, the 27
			// uint8 skills, one byte skip, the three uint16 stats, the three uint8 dispositions, one byte skip
			// and the int32 gold), or the 12 byte auto-calc subrecord (int16 Level, the three uint8 dispositions,
			// three skip bytes and the int32 gold; the attributes, the skills and the three stats stay 0).
			if (Sub.Size >= 52)
			{
				Out.Level = ReadInt16(Rec.Data, Sub.Offset);
				for (int32 I = 0; I < 8; ++I)
				{
					Out.Attributes[I] = Rec.Data[Sub.Offset + 2 + I];
				}
				for (int32 I = 0; I < 27; ++I)
				{
					Out.Skills[I] = Rec.Data[Sub.Offset + 10 + I];
				}
				Out.Health = ReadUint16(Rec.Data, Sub.Offset + 38);
				Out.Magicka = ReadUint16(Rec.Data, Sub.Offset + 40);
				Out.Fatigue = ReadUint16(Rec.Data, Sub.Offset + 42);
				Out.Disposition = Rec.Data[Sub.Offset + 44];
				Out.Reputation = Rec.Data[Sub.Offset + 45];
				Out.Rank = Rec.Data[Sub.Offset + 46];
				Out.Gold = ReadInt32(Rec.Data, Sub.Offset + 48);
			}
			else if (Sub.Size >= 12)
			{
				Out.Level = ReadInt16(Rec.Data, Sub.Offset);
				Out.Disposition = Rec.Data[Sub.Offset + 2];
				Out.Reputation = Rec.Data[Sub.Offset + 3];
				Out.Rank = Rec.Data[Sub.Offset + 4];
				Out.Gold = ReadInt32(Rec.Data, Sub.Offset + 8);
			}
		}
		else if (Sub.Type == TEXT("AIDT") && Sub.Size >= 12)
		{
			Out.Fight = Rec.Data[Sub.Offset + 2];
			Out.Services = ReadInt32(Rec.Data, Sub.Offset + 8);
		}
		else if (Sub.Type == TEXT("DODT") && Sub.Size >= 24)
		{
			FMwEsmTravelDest Dest;
			Dest.PosMw = FVector(ReadFloat(Rec.Data, Sub.Offset), ReadFloat(Rec.Data, Sub.Offset + 4), ReadFloat(Rec.Data, Sub.Offset + 8));
			Dest.RotRad = FVector(ReadFloat(Rec.Data, Sub.Offset + 12), ReadFloat(Rec.Data, Sub.Offset + 16), ReadFloat(Rec.Data, Sub.Offset + 20));
			Out.Destinations.Add(Dest);
		}
		else if (Sub.Type == TEXT("DNAM") && Out.Destinations.Num() > 0)
		{
			Out.Destinations.Last().CellName = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("NPCS"))
		{
			const FString Spell = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
			if (!Spell.IsEmpty())
			{
				Out.Spells.Add(Spell);
			}
		}
		else if (Sub.Type == TEXT("NPCO"))
		{
			// actor_survey.py keeps the id of every NPCO of a full 36 byte subrecord; equipment.py
			// parse_npc_inventory keeps the count and the id of every NPCO of at least 8 bytes, an empty id
			// included (merge_inventory drops those later).
			if (Sub.Size >= 36)
			{
				Out.Items.Add(ReadNpcItemId(Rec.Data, Sub));
			}
			if (Sub.Size >= 8)
			{
				FMwEsmNpcItem Item;
				Item.Count = ReadInt32(Rec.Data, Sub.Offset);
				FMwEsmSub Id;
				Id.Type = Sub.Type;
				Id.Offset = Sub.Offset + 4;
				Id.Size = Sub.Size - 4;
				Item.Id = MwEsmString(Rec.Data, Id).TrimStartAndEnd();
				Out.Inventory.Add(MoveTemp(Item));
			}
		}
	}
	return Out;
}

FMwEsmCreature MwEsmCreatureOf(const FMwEsmRecord& Rec)
{
	FMwEsmCreature Out;
	for (const FMwEsmSub& Sub : MwEsmSubrecords(Rec.Data))
	{
		if (Sub.Type == TEXT("NAME"))
		{
			Out.Id = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("FNAM"))
		{
			Out.Name = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("MODL"))
		{
			Out.Model = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("NPDT") && Sub.Size >= 4)
		{
			// NPDT of loadcrea.hpp is 24 ints: mType, mLevel, the nine attributes, the three stats, mSoul, the
			// three generalised skills, the six attack pairs and mGold (tooltips.py parse_actor).
			if (Sub.Size >= 8)
			{
				Out.Level = ReadInt32(Rec.Data, Sub.Offset + 1 * 4);
			}
			if (Sub.Size >= 56)
			{
				Out.Soul = ReadInt32(Rec.Data, Sub.Offset + 13 * 4);
				for (int32 I = 0; I < 8; ++I)
				{
					Out.Attributes[I] = ReadInt32(Rec.Data, Sub.Offset + 2 * 4 + I * 4);
				}
				Out.Health = ReadInt32(Rec.Data, Sub.Offset + 10 * 4);
				Out.Magicka = ReadInt32(Rec.Data, Sub.Offset + 11 * 4);
				Out.Fatigue = ReadInt32(Rec.Data, Sub.Offset + 12 * 4);
			}
			// mGold, the last int of the 24 (runtime step 43: the gold pool of a creature merchant).
			if (Sub.Size >= 96)
			{
				Out.Gold = ReadInt32(Rec.Data, Sub.Offset + 23 * 4);
			}
		}
		else if (Sub.Type == TEXT("NPCS"))
		{
			const FString Spell = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
			if (!Spell.IsEmpty())
			{
				Out.Spells.Add(Spell);
			}
		}
		else if (Sub.Type == TEXT("SCRI"))
		{
			// The script of the creature, the same subrecord an item record has: the locals a result script of a
			// conversation with it reads (Creature::getScript, creature.cpp:491-496).
			Out.Script = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("AIDT") && Sub.Size >= 12)
		{
			Out.Fight = Rec.Data[Sub.Offset + 2];
			Out.Services = ReadInt32(Rec.Data, Sub.Offset + 8);
		}
		else if (Sub.Type == TEXT("DODT") && Sub.Size >= 24)
		{
			FMwEsmTravelDest Dest;
			Dest.PosMw = FVector(ReadFloat(Rec.Data, Sub.Offset), ReadFloat(Rec.Data, Sub.Offset + 4), ReadFloat(Rec.Data, Sub.Offset + 8));
			Dest.RotRad = FVector(ReadFloat(Rec.Data, Sub.Offset + 12), ReadFloat(Rec.Data, Sub.Offset + 16), ReadFloat(Rec.Data, Sub.Offset + 20));
			Out.Destinations.Add(Dest);
		}
		else if (Sub.Type == TEXT("DNAM") && Out.Destinations.Num() > 0)
		{
			Out.Destinations.Last().CellName = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("FLAG") && Sub.Size >= 4)
		{
			// The eight bits of the Flags enum of ESM::Creature (vendor/OpenMW-src/loadcrea.hpp). A shorter
			// FLAG leaves every flag out, the way the Python rule of creature_survey.py does.
			Out.Flags = ReadUint32(Rec.Data, Sub.Offset);
			Out.bBipedal = (Out.Flags & 0x0001) != 0;
			Out.bRespawn = (Out.Flags & 0x0002) != 0;
			Out.bWeapon = (Out.Flags & 0x0004) != 0;
			Out.bBase = (Out.Flags & 0x0008) != 0;
			Out.bSwims = (Out.Flags & 0x0010) != 0;
			Out.bFlies = (Out.Flags & 0x0020) != 0;
			Out.bWalks = (Out.Flags & 0x0040) != 0;
			Out.bEssential = (Out.Flags & 0x0080) != 0;
		}
		else if (Sub.Type == TEXT("NPCO"))
		{
			// The same NPCO subrecord a NPC_ record has (loadcont.hpp reads it for containers too): an int32
			// count and the id of the item or list, copied from the MwEsmNpcOf branch.
			if (Sub.Size >= 8)
			{
				FMwEsmNpcItem Item;
				Item.Count = ReadInt32(Rec.Data, Sub.Offset);
				FMwEsmSub Id;
				Id.Type = Sub.Type;
				Id.Offset = Sub.Offset + 4;
				Id.Size = Sub.Size - 4;
				Item.Id = MwEsmString(Rec.Data, Id).TrimStartAndEnd();
				Out.Inventory.Add(MoveTemp(Item));
			}
		}
	}
	return Out;
}

// The INTV int16 of a leveled entry: the level the entry stands at.
static int32 ReadLeveledEntryLevel(const TArray<uint8>& Data, const FMwEsmSub& Sub)
{
	if (Sub.Offset + 2 > Data.Num())
	{
		return 0;
	}
	int16 V;
	FMemory::Memcpy(&V, Data.GetData() + Sub.Offset, 2);
	return V;
}

FMwEsmLeveledCreature MwEsmLeveledCreatureOf(const FMwEsmRecord& Rec)
{
	FMwEsmLeveledCreature Out;
	// The entries follow the INDX count as a CNAM id and an INTV level, in pairs; an id without the level
	// after it is dropped, as the Python rule of leveled.py drops it.
	FString PendingId;
	for (const FMwEsmSub& Sub : MwEsmSubrecords(Rec.Data))
	{
		if (Sub.Type == TEXT("NAME") && Out.Id.IsEmpty())
		{
			Out.Id = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("DATA") && Sub.Size >= 4)
		{
			Out.Flags = ReadUint32(Rec.Data, Sub.Offset);
		}
		else if (Sub.Type == TEXT("NNAM") && Sub.Size >= 1)
		{
			Out.ChanceNone = Rec.Data[Sub.Offset];
		}
		else if (Sub.Type == TEXT("CNAM"))
		{
			PendingId = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("INTV") && !PendingId.IsEmpty())
		{
			FMwEsmLeveledEntry Entry;
			Entry.Id = PendingId;
			Entry.Level = ReadLeveledEntryLevel(Rec.Data, Sub);
			Out.Entries.Add(MoveTemp(Entry));
			PendingId.Empty();
		}
	}
	return Out;
}

FMwEsmLeveledItem MwEsmLeveledItemOf(const FMwEsmRecord& Rec)
{
	FMwEsmLeveledItem Out;
	// The same header as a LEVC record, with the entries written as an INAM id and an INTV level pair: the
	// entry subrecord of an item list is INAM (ItemLevList::sRecName of loadlevlist.hpp), where a creature
	// list writes CNAM. An id without the level after it is dropped, as the Python rule drops it.
	FString PendingId;
	for (const FMwEsmSub& Sub : MwEsmSubrecords(Rec.Data))
	{
		if (Sub.Type == TEXT("NAME") && Out.Id.IsEmpty())
		{
			Out.Id = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("DATA") && Sub.Size >= 4)
		{
			Out.Flags = ReadUint32(Rec.Data, Sub.Offset);
		}
		else if (Sub.Type == TEXT("NNAM") && Sub.Size >= 1)
		{
			Out.ChanceNone = Rec.Data[Sub.Offset];
		}
		else if (Sub.Type == TEXT("INAM"))
		{
			PendingId = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("INTV") && !PendingId.IsEmpty())
		{
			FMwEsmLeveledEntry Entry;
			Entry.Id = PendingId;
			Entry.Level = ReadLeveledEntryLevel(Rec.Data, Sub);
			Out.Entries.Add(MoveTemp(Entry));
			PendingId.Empty();
		}
	}
	return Out;
}

FMwEsmBodyPart MwEsmBodyPartOf(const FMwEsmRecord& Rec)
{
	FMwEsmBodyPart Out;
	for (const FMwEsmSub& Sub : MwEsmSubrecords(Rec.Data))
	{
		if (Sub.Type == TEXT("NAME"))
		{
			Out.Id = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("MODL"))
		{
			Out.Model = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("FNAM"))
		{
			Out.Race = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("BYDT") && Sub.Size >= 4)
		{
			// The four BYDT bytes: part, vampire, flags (bit 0x01 female, bit 0x02 not playable), type.
			Out.Part = Rec.Data[Sub.Offset];
			Out.bVampire = Rec.Data[Sub.Offset + 1] != 0;
			Out.bFemale = (Rec.Data[Sub.Offset + 2] & 0x01) != 0;
			Out.bNotPlayable = (Rec.Data[Sub.Offset + 2] & 0x02) != 0;
			Out.Type = Rec.Data[Sub.Offset + 3];
		}
	}
	return Out;
}

FMwEsmRace MwEsmRaceOf(const FMwEsmRecord& Rec)
{
	FMwEsmRace Out;
	for (const FMwEsmSub& Sub : MwEsmSubrecords(Rec.Data))
	{
		if (Sub.Type == TEXT("NAME"))
		{
			Out.Id = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("FNAM"))
		{
			Out.Name = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("RADT") && Sub.Size >= 140)
		{
			// The seven pairs of the first 56 bytes: the skill and the bonus of each of the seven skills. A
			// pair with a skill of -1 is not kept.
			for (int32 I = 0; I < 7; ++I)
			{
				const int32 Skill = ReadInt32(Rec.Data, Sub.Offset + I * 8);
				const int32 Bonus = ReadInt32(Rec.Data, Sub.Offset + I * 8 + 4);
				if (Skill != -1)
				{
					Out.SkillBonuses.Add(TPair<int32, int32>(Skill, Bonus));
				}
			}
			// The eight pairs of the next 64 bytes: the eight attributes of the male, then of the female.
			for (int32 I = 0; I < 8; ++I)
			{
				Out.AttributesMale[I] = ReadInt32(Rec.Data, Sub.Offset + 56 + I * 8);
				Out.AttributesFemale[I] = ReadInt32(Rec.Data, Sub.Offset + 56 + I * 8 + 4);
			}
			// The measures of the RADT: the height and the weight of the male, then of the female.
			Out.HeightMale = ReadFloat(Rec.Data, Sub.Offset + 120);
			Out.HeightFemale = ReadFloat(Rec.Data, Sub.Offset + 124);
			Out.WeightMale = ReadFloat(Rec.Data, Sub.Offset + 128);
			Out.WeightFemale = ReadFloat(Rec.Data, Sub.Offset + 132);
			// Bit 0x0001 of the flags marks a playable race, bit 0x0002 a beast race (Argonian, Khajiit).
			const uint32 Flags = ReadUint32(Rec.Data, Sub.Offset + 136);
			Out.bPlayable = (Flags & 0x0001) != 0;
			Out.bBeast = (Flags & 0x0002) != 0;
		}
		else if (Sub.Type == TEXT("NPCS"))
		{
			const FString Spell = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
			if (!Spell.IsEmpty())
			{
				Out.Spells.Add(Spell);
			}
		}
	}
	// A RACE record of Morrowind carries no list of body parts; the parts of a race are its BODY records.
	return Out;
}

// The type names of loadclot.hpp (ESM::Clothing::Type) and loadarmo.hpp (ESM::Armor::Type), by their value.
static const TCHAR* const MwEsmClothingTypes[] = {
	TEXT("Pants"), TEXT("Shoes"), TEXT("Shirt"), TEXT("Belt"), TEXT("Robe"),
	TEXT("RGlove"), TEXT("LGlove"), TEXT("Skirt"), TEXT("Ring"), TEXT("Amulet"),
};
static const TCHAR* const MwEsmArmorTypes[] = {
	TEXT("Helmet"), TEXT("Cuirass"), TEXT("LPauldron"), TEXT("RPauldron"), TEXT("Greaves"), TEXT("Boots"),
	TEXT("LGauntlet"), TEXT("RGauntlet"), TEXT("Shield"), TEXT("LBracer"), TEXT("RBracer"),
};

FString MwEsmClothingTypeName(int32 Type)
{
	return (Type >= 0 && Type < UE_ARRAY_COUNT(MwEsmClothingTypes)) ? FString(MwEsmClothingTypes[Type]) : FString();
}

FString MwEsmArmorTypeName(int32 Type)
{
	return (Type >= 0 && Type < UE_ARRAY_COUNT(MwEsmArmorTypes)) ? FString(MwEsmArmorTypes[Type]) : FString();
}

// The part references of a CLOT or ARMO record (equipment.py parse_part_references): an INDX byte, the part
// reference type of loadarmo.hpp, then the ids of the BODY records it names. Morrowind.esm, Tribunal.esm and
// Bloodmoon.esm write BNAM for the male and CNAM for the female id and never TNAM; an ESP writes TNAM and BNAM.
// A part reference with no id at all is kept: it reserves its part.
static TArray<FMwEsmPartRef> MwEsmPartReferences(const TArray<uint8>& Data, TConstArrayView<FMwEsmSub> Subs)
{
	TArray<FMwEsmPartRef> Parts;
	int32 Index = 0;
	while (Index < Subs.Num())
	{
		if (Subs[Index].Type != TEXT("INDX"))
		{
			++Index;
			continue;
		}
		FMwEsmPartRef Ref;
		if (Subs[Index].Size > 0)
		{
			Ref.Part = static_cast<int32>(Data[Subs[Index].Offset]);
		}
		++Index;
		while (Index < Subs.Num()
			   && (Subs[Index].Type == TEXT("TNAM") || Subs[Index].Type == TEXT("BNAM")
				   || Subs[Index].Type == TEXT("CNAM")))
		{
			const FString Value = MwEsmString(Data, Subs[Index]).TrimStartAndEnd();
			if (Subs[Index].Type == TEXT("TNAM"))
			{
				Ref.Male = Value;
			}
			else if (Subs[Index].Type == TEXT("CNAM"))
			{
				Ref.Female = Value;
			}
			else if (!Ref.Male.IsEmpty())
			{
				// BNAM is the male id of an ESM and the female one of an ESP; the ESP has TNAM, the ESM has not.
				Ref.Female = Value;
			}
			else
			{
				Ref.Male = Value;
			}
			++Index;
		}
		Parts.Add(MoveTemp(Ref));
	}
	return Parts;
}

// The fields a CLOT and an ARMO record have in common: NAME, MODL, FNAM, ITEX, the enchantment and SCRI.
static void MwEsmWearableStrings(const FMwEsmRecord& Rec, TConstArrayView<FMwEsmSub> Subs, FMwEsmWearable& Out)
{
	for (const FMwEsmSub& Sub : Subs)
	{
		const FString Value = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		if (Sub.Type == TEXT("NAME"))
		{
			Out.Id = Value;
		}
		else if (Sub.Type == TEXT("FNAM"))
		{
			Out.Name = Value;
		}
		else if (Sub.Type == TEXT("MODL"))
		{
			Out.Model = Value;
		}
		else if (Sub.Type == TEXT("ITEX"))
		{
			Out.Icon = Value;
		}
		else if (Sub.Type == TEXT("ENAM") || Sub.Type == TEXT("ENCH"))
		{
			// The id of the enchantment: ENCH of an ESP, ENAM in the original ESM files.
			Out.Enchant = Value;
		}
		else if (Sub.Type == TEXT("SCRI"))
		{
			Out.Script = Value;
		}
	}
}

FMwEsmWearable MwEsmClothingOf(const FMwEsmRecord& Rec)
{
	// CTDT of loadclot.hpp: int32 type, float weight, uint16 value, uint16 enchantment charge.
	FMwEsmWearable Out;
	Out.Record = TEXT("CLOT");
	Out.bArmor = false;
	const TArray<FMwEsmSub> Subs = MwEsmSubrecords(Rec.Data);
	MwEsmWearableStrings(Rec, Subs, Out);
	for (const FMwEsmSub& Sub : Subs)
	{
		if (Sub.Type == TEXT("CTDT") && Sub.Size >= 12)
		{
			Out.Type = ReadInt32(Rec.Data, Sub.Offset);
			Out.Weight = static_cast<double>(ReadFloat(Rec.Data, Sub.Offset + 4));
			Out.Value = static_cast<double>(ReadUint32(Rec.Data, Sub.Offset + 8) & 0xFFFF);
		}
	}
	Out.TypeName = MwEsmClothingTypeName(Out.Type);
	Out.Parts = MwEsmPartReferences(Rec.Data, Subs);
	return Out;
}

FMwEsmWearable MwEsmArmorOf(const FMwEsmRecord& Rec)
{
	// AODTstruct of loadarmo.hpp: int32 type, float weight, int32 value, int32 health, int32 enchantment
	// charge and int32 armor rating. equipment.py reads the same 24 bytes.
	FMwEsmWearable Out;
	Out.Record = TEXT("ARMO");
	Out.bArmor = true;
	const TArray<FMwEsmSub> Subs = MwEsmSubrecords(Rec.Data);
	MwEsmWearableStrings(Rec, Subs, Out);
	for (const FMwEsmSub& Sub : Subs)
	{
		if (Sub.Type == TEXT("AODT") && Sub.Size >= 24)
		{
			Out.Type = ReadInt32(Rec.Data, Sub.Offset);
			Out.Weight = static_cast<double>(ReadFloat(Rec.Data, Sub.Offset + 4));
			Out.Value = static_cast<double>(ReadInt32(Rec.Data, Sub.Offset + 8));
			Out.Health = ReadInt32(Rec.Data, Sub.Offset + 12);
			Out.Armor = ReadInt32(Rec.Data, Sub.Offset + 20);
		}
	}
	Out.TypeName = MwEsmArmorTypeName(Out.Type);
	Out.Parts = MwEsmPartReferences(Rec.Data, Subs);
	return Out;
}

// --------------------------------------------------------------------- the items and the containers of stage 3

static int32 ReadInt16(const TArray<uint8>& Data, int32 Offset)
{
	if (Offset + 2 > Data.Num())
	{
		return 0;
	}
	int16 V;
	FMemory::Memcpy(&V, Data.GetData() + Offset, 2);
	return V;
}

static int32 ReadUint16(const TArray<uint8>& Data, int32 Offset)
{
	if (Offset + 2 > Data.Num())
	{
		return 0;
	}
	uint16 V;
	FMemory::Memcpy(&V, Data.GetData() + Offset, 2);
	return V;
}

// The kind name items.py reports for a record type (RECORD_KINDS); an unknown type is its own name in lower
// case, which is what the Python dict falls back to.
static FString MwEsmRecordKind(const FString& Record)
{
	static const TMap<FString, FString> Kinds = {
		{ TEXT("MISC"), TEXT("misc") },
		{ TEXT("WEAP"), TEXT("weapon") },
		{ TEXT("ARMO"), TEXT("armor") },
		{ TEXT("CLOT"), TEXT("clothing") },
		{ TEXT("BOOK"), TEXT("book") },
		{ TEXT("INGR"), TEXT("ingredient") },
		{ TEXT("ALCH"), TEXT("potion") },
		{ TEXT("LIGH"), TEXT("light") },
		{ TEXT("APPA"), TEXT("apparatus") },
		{ TEXT("LOCK"), TEXT("lockpick") },
		{ TEXT("PROB"), TEXT("probe") },
		{ TEXT("REPA"), TEXT("repair") },
		{ TEXT("CONT"), TEXT("container") },
	};
	const FString* Found = Kinds.Find(Record);
	return Found ? *Found : Record.ToLower();
}

// ESM::Weapon::Type of loadweap.hpp. The four negative values are the weapon types an actor can have without
// a weapon record; a WEAP record itself carries 0..13.
static const TCHAR* const MwEsmWeaponTypes[] = {
	TEXT("ShortBladeOneHand"), TEXT("LongBladeOneHand"), TEXT("LongBladeTwoHand"), TEXT("BluntOneHand"),
	TEXT("BluntTwoClose"), TEXT("BluntTwoWide"), TEXT("SpearTwoWide"), TEXT("AxeOneHand"), TEXT("AxeTwoHand"),
	TEXT("MarksmanBow"), TEXT("MarksmanCrossbow"), TEXT("MarksmanThrown"), TEXT("Arrow"), TEXT("Bolt"),
};

FString MwEsmWeaponTypeName(int32 Type)
{
	switch (Type)
	{
	case -4: return TEXT("PickProbe");
	case -3: return TEXT("HandToHand");
	case -2: return TEXT("Spell");
	case -1: return TEXT("None");
	default:
		return (Type >= 0 && Type < UE_ARRAY_COUNT(MwEsmWeaponTypes)) ? FString(MwEsmWeaponTypes[Type])
																	 : FString();
	}
}

// ESM::Apparatus::AppaType of loadappa.hpp.
static const TCHAR* const MwEsmApparatusTypes[] = {
	TEXT("MortarPestle"), TEXT("Alembic"), TEXT("Calcinator"), TEXT("Retort"),
};

FString MwEsmApparatusTypeName(int32 Type)
{
	return (Type >= 0 && Type < UE_ARRAY_COUNT(MwEsmApparatusTypes)) ? FString(MwEsmApparatusTypes[Type])
																	 : FString();
}

// The SkillEnum of loadskil.hpp, which is what the mSkillId of a BKDT names (SKILL_NAMES of items.py).
static const TCHAR* const MwEsmSkills[] = {
	TEXT("Block"), TEXT("Armorer"), TEXT("MediumArmor"), TEXT("HeavyArmor"), TEXT("BluntWeapon"),
	TEXT("LongBlade"), TEXT("Axe"), TEXT("Spear"), TEXT("Athletics"), TEXT("Enchant"), TEXT("Destruction"),
	TEXT("Alteration"), TEXT("Illusion"), TEXT("Conjuration"), TEXT("Mysticism"), TEXT("Restoration"),
	TEXT("Alchemy"), TEXT("Unarmored"), TEXT("Security"), TEXT("Sneak"), TEXT("Acrobatics"), TEXT("LightArmor"),
	TEXT("ShortBlade"), TEXT("Marksman"), TEXT("Mercantile"), TEXT("Speechcraft"), TEXT("HandToHand"),
};

FString MwEsmSkillName(int32 Skill)
{
	return (Skill >= 0 && Skill < UE_ARRAY_COUNT(MwEsmSkills)) ? FString(MwEsmSkills[Skill]) : FString();
}

// The fields every item record has: NAME, FNAM, MODL, ITEX and SCRI. The caller reads the rest.
static void MwEsmItemStrings(const FMwEsmRecord& Rec, TConstArrayView<FMwEsmSub> Subs, FMwEsmItem& Out)
{
	for (const FMwEsmSub& Sub : Subs)
	{
		if (Sub.Type == TEXT("NAME"))
		{
			Out.Id = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("FNAM"))
		{
			Out.Name = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("MODL"))
		{
			Out.Model = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("ITEX"))
		{
			Out.Icon = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("SCRI"))
		{
			Out.Script = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
	}
}

static FMwEsmItem MwEsmItemBase(const TCHAR* Record)
{
	FMwEsmItem Out;
	Out.Record = Record;
	Out.Kind = MwEsmRecordKind(Record);
	return Out;
}

FMwEsmItem MwEsmMiscOf(const FMwEsmRecord& Rec)
{
	// MCDT of loadmisc.hpp: float weight, int value, int isKey.
	FMwEsmItem Out = MwEsmItemBase(TEXT("MISC"));
	const TArray<FMwEsmSub> Subs = MwEsmSubrecords(Rec.Data);
	MwEsmItemStrings(Rec, Subs, Out);
	for (const FMwEsmSub& Sub : Subs)
	{
		if (Sub.Type == TEXT("MCDT") && Sub.Size >= 12)
		{
			Out.Weight = static_cast<double>(ReadFloat(Rec.Data, Sub.Offset));
			Out.Value = static_cast<double>(ReadInt32(Rec.Data, Sub.Offset + 4));
			Out.IsKey = ReadInt32(Rec.Data, Sub.Offset + 8);
		}
	}
	return Out;
}

FMwEsmItem MwEsmWeaponOf(const FMwEsmRecord& Rec)
{
	// WPDT of loadweap.hpp, 32 bytes: float mWeight, int mValue, short mType, unsigned short mHealth,
	// float mSpeed, mReach, unsigned short mEnchant, uchar chop[2], slash[2], thrust[2], int mFlags. The real
	// enchantment points are mEnchant/10.f; the record keeps mEnchant.
	FMwEsmItem Out = MwEsmItemBase(TEXT("WEAP"));
	const TArray<FMwEsmSub> Subs = MwEsmSubrecords(Rec.Data);
	MwEsmItemStrings(Rec, Subs, Out);
	for (const FMwEsmSub& Sub : Subs)
	{
		if (Sub.Type == TEXT("ENAM"))
		{
			Out.Enchant = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("WPDT") && Sub.Size >= 32)
		{
			const int32 Off = Sub.Offset;
			Out.Weight = static_cast<double>(ReadFloat(Rec.Data, Off));
			Out.Value = static_cast<double>(ReadInt32(Rec.Data, Off + 4));
			Out.Type = ReadInt16(Rec.Data, Off + 8);
			Out.Health = ReadUint16(Rec.Data, Off + 10);
			Out.Speed = static_cast<double>(ReadFloat(Rec.Data, Off + 12));
			Out.Reach = static_cast<double>(ReadFloat(Rec.Data, Off + 16));
			Out.EnchantPoints = ReadUint16(Rec.Data, Off + 20);
			Out.ChopMin = Rec.Data[Off + 22];
			Out.ChopMax = Rec.Data[Off + 23];
			Out.SlashMin = Rec.Data[Off + 24];
			Out.SlashMax = Rec.Data[Off + 25];
			Out.ThrustMin = Rec.Data[Off + 26];
			Out.ThrustMax = Rec.Data[Off + 27];
			Out.Flags = static_cast<uint32>(ReadInt32(Rec.Data, Off + 28));
			Out.bMagical = (Out.Flags & 0x01) != 0;
			Out.bSilver = (Out.Flags & 0x02) != 0;
		}
	}
	Out.TypeName = MwEsmWeaponTypeName(Out.Type);
	return Out;
}

FMwEsmItem MwEsmBookOf(const FMwEsmRecord& Rec)
{
	// BKDT of loadbook.hpp: float weight, int value, int isScroll, int skillId, int enchant. The page is TEXT
	// and the enchantment id is ENAM.
	FMwEsmItem Out = MwEsmItemBase(TEXT("BOOK"));
	const TArray<FMwEsmSub> Subs = MwEsmSubrecords(Rec.Data);
	MwEsmItemStrings(Rec, Subs, Out);
	for (const FMwEsmSub& Sub : Subs)
	{
		if (Sub.Type == TEXT("ENAM"))
		{
			Out.Enchant = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("TEXT"))
		{
			Out.Text = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("BKDT") && Sub.Size >= 20)
		{
			Out.Weight = static_cast<double>(ReadFloat(Rec.Data, Sub.Offset));
			Out.Value = static_cast<double>(ReadInt32(Rec.Data, Sub.Offset + 4));
			Out.IsScroll = ReadInt32(Rec.Data, Sub.Offset + 8);
			Out.Skill = ReadInt32(Rec.Data, Sub.Offset + 12);
			Out.EnchantPoints = ReadInt32(Rec.Data, Sub.Offset + 16);
		}
	}
	Out.SkillName = MwEsmSkillName(Out.Skill);
	return Out;
}

// The five effect ids that keep their attribute and the five that keep their skill: the "horrible hack to fix
// broken data in record" at the end of loadingr.cpp.
static bool MwEsmIngredientKeepsAttribute(int32 Effect)
{
	return Effect == 85 || Effect == 22 || Effect == 17 || Effect == 79 || Effect == 74;
}

static bool MwEsmIngredientKeepsSkill(int32 Effect)
{
	return Effect == 89 || Effect == 26 || Effect == 21 || Effect == 83 || Effect == 78;
}

FMwEsmItem MwEsmIngredientOf(const FMwEsmRecord& Rec)
{
	// IRDT of loadingr.hpp, 56 bytes: float weight, int value, then the four effects, the four skills and the
	// four attributes as int32. "effects" keeps the raw numbers and "fixed" the ones the game sees.
	FMwEsmItem Out = MwEsmItemBase(TEXT("INGR"));
	const TArray<FMwEsmSub> Subs = MwEsmSubrecords(Rec.Data);
	MwEsmItemStrings(Rec, Subs, Out);
	for (const FMwEsmSub& Sub : Subs)
	{
		if (Sub.Type != TEXT("IRDT") || Sub.Size < 56)
		{
			continue;
		}
		Out.Weight = static_cast<double>(ReadFloat(Rec.Data, Sub.Offset));
		Out.Value = static_cast<double>(ReadInt32(Rec.Data, Sub.Offset + 4));
		for (int32 I = 0; I < 4; ++I)
		{
			FMwEsmEffect Raw;
			Raw.Effect = ReadInt32(Rec.Data, Sub.Offset + 8 + I * 4);
			Raw.Skill = ReadInt32(Rec.Data, Sub.Offset + 24 + I * 4);
			Raw.Attribute = ReadInt32(Rec.Data, Sub.Offset + 40 + I * 4);
			Out.Effects.Add(Raw);
			FMwEsmEffect Fixed = Raw;
			if (!MwEsmIngredientKeepsSkill(Raw.Effect))
			{
				Fixed.Skill = -1;
			}
			if (!MwEsmIngredientKeepsAttribute(Raw.Effect))
			{
				Fixed.Attribute = -1;
			}
			Out.Fixed.Add(Fixed);
		}
	}
	return Out;
}

// The eight numbers of ESM::ENAMstruct of effectlist.hpp: short effect, signed char skill and attribute, then
// range, area, duration and the two magnitudes as int32.
static FMwEsmEffect MwEsmEffectOf(const TArray<uint8>& Data, const FMwEsmSub& Sub)
{
	FMwEsmEffect Out;
	Out.Effect = ReadInt16(Data, Sub.Offset);
	Out.Skill = static_cast<int8>(Data[Sub.Offset + 2]);
	Out.Attribute = static_cast<int8>(Data[Sub.Offset + 3]);
	Out.Range = ReadInt32(Data, Sub.Offset + 4);
	Out.Area = ReadInt32(Data, Sub.Offset + 8);
	Out.Duration = ReadInt32(Data, Sub.Offset + 12);
	Out.MagnitudeMin = ReadInt32(Data, Sub.Offset + 16);
	Out.MagnitudeMax = ReadInt32(Data, Sub.Offset + 20);
	return Out;
}

FMwEsmItem MwEsmPotionOf(const FMwEsmRecord& Rec)
{
	// ALDT of loadalch.hpp: float weight, int value, int autoCalc. The icon is TEXT, not ITEX ("not ITEX here
	// for some reason" - loadalch.cpp); the Construction Set also writes ITEX, which counts only when no TEXT
	// came before it. Every ENAM is one effect of effectlist.hpp.
	FMwEsmItem Out = MwEsmItemBase(TEXT("ALCH"));
	const TArray<FMwEsmSub> Subs = MwEsmSubrecords(Rec.Data);
	MwEsmItemStrings(Rec, Subs, Out);
	for (const FMwEsmSub& Sub : Subs)
	{
		if (Sub.Type == TEXT("TEXT"))
		{
			Out.Icon = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("ITEX"))
		{
			if (Out.Icon.IsEmpty())
			{
				Out.Icon = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
			}
		}
		else if (Sub.Type == TEXT("ENAM") && Sub.Size >= 24)
		{
			Out.Effects.Add(MwEsmEffectOf(Rec.Data, Sub));
		}
		else if (Sub.Type == TEXT("ALDT") && Sub.Size >= 12)
		{
			Out.Weight = static_cast<double>(ReadFloat(Rec.Data, Sub.Offset));
			Out.Value = static_cast<double>(ReadInt32(Rec.Data, Sub.Offset + 4));
			Out.AutoCalc = ReadInt32(Rec.Data, Sub.Offset + 8);
		}
	}
	return Out;
}

FMwEsmItem MwEsmLightItemOf(const FMwEsmRecord& Rec)
{
	// LHDT of loadligh.hpp, 24 bytes: float mWeight, int mValue, int mTime, int mRadius, unsigned int mColor
	// (RGBA) and int mFlags. Only the light with the Carry flag (0x002, "Can be carried") is an item; the rest
	// are the lamps a cell places. SNAM is the sound.
	FMwEsmItem Out = MwEsmItemBase(TEXT("LIGH"));
	const TArray<FMwEsmSub> Subs = MwEsmSubrecords(Rec.Data);
	MwEsmItemStrings(Rec, Subs, Out);
	for (const FMwEsmSub& Sub : Subs)
	{
		if (Sub.Type == TEXT("SNAM"))
		{
			Out.Sound = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("LHDT") && Sub.Size >= 24)
		{
			const int32 Off = Sub.Offset;
			Out.Weight = static_cast<double>(ReadFloat(Rec.Data, Off));
			Out.Value = static_cast<double>(ReadInt32(Rec.Data, Off + 4));
			Out.Time = ReadInt32(Rec.Data, Off + 8);
			Out.Radius = ReadInt32(Rec.Data, Off + 12);
			Out.Color = FIntVector(Rec.Data[Off + 16], Rec.Data[Off + 17], Rec.Data[Off + 18]);
			const int32 Flags = ReadInt32(Rec.Data, Off + 20);
			Out.Flags = static_cast<uint32>(Flags);
			Out.bDynamic = (Flags & 0x001) != 0;
			Out.bCarryable = (Flags & 0x002) != 0;
			Out.bNegative = (Flags & 0x004) != 0;
			Out.bFlicker = (Flags & 0x008) != 0;
			Out.bFire = (Flags & 0x010) != 0;
			Out.bOffByDefault = (Flags & 0x020) != 0;
			Out.bFlickerSlow = (Flags & 0x040) != 0;
			Out.bPulse = (Flags & 0x080) != 0;
			Out.bPulseSlow = (Flags & 0x100) != 0;
		}
	}
	return Out;
}

FMwEsmItem MwEsmApparatusOf(const FMwEsmRecord& Rec)
{
	// AADT of loadappa.hpp: int mType, float mQuality, float mWeight, int mValue.
	FMwEsmItem Out = MwEsmItemBase(TEXT("APPA"));
	const TArray<FMwEsmSub> Subs = MwEsmSubrecords(Rec.Data);
	MwEsmItemStrings(Rec, Subs, Out);
	for (const FMwEsmSub& Sub : Subs)
	{
		if (Sub.Type == TEXT("AADT") && Sub.Size >= 16)
		{
			Out.Type = ReadInt32(Rec.Data, Sub.Offset);
			Out.Quality = static_cast<double>(ReadFloat(Rec.Data, Sub.Offset + 4));
			Out.Weight = static_cast<double>(ReadFloat(Rec.Data, Sub.Offset + 8));
			Out.Value = static_cast<double>(ReadInt32(Rec.Data, Sub.Offset + 12));
		}
	}
	Out.TypeName = MwEsmApparatusTypeName(Out.Type);
	return Out;
}

// LOCK, PROB and REPA: weight, value and a quality/uses pair, in either order (loadlock.hpp and loadprob.hpp
// write "float mQuality; int mUses;", loadrepa.hpp "int mUses; float mQuality;").
static FMwEsmItem MwEsmToolOf(const FMwEsmRecord& Rec, const TCHAR* Record, const TCHAR* DataSub,
							  bool bUsesFirst)
{
	FMwEsmItem Out = MwEsmItemBase(Record);
	const TArray<FMwEsmSub> Subs = MwEsmSubrecords(Rec.Data);
	MwEsmItemStrings(Rec, Subs, Out);
	for (const FMwEsmSub& Sub : Subs)
	{
		if (Sub.Type != DataSub || Sub.Size < 16)
		{
			continue;
		}
		Out.Weight = static_cast<double>(ReadFloat(Rec.Data, Sub.Offset));
		Out.Value = static_cast<double>(ReadInt32(Rec.Data, Sub.Offset + 4));
		if (bUsesFirst)
		{
			Out.Uses = ReadInt32(Rec.Data, Sub.Offset + 8);
			Out.Quality = static_cast<double>(ReadFloat(Rec.Data, Sub.Offset + 12));
		}
		else
		{
			Out.Quality = static_cast<double>(ReadFloat(Rec.Data, Sub.Offset + 8));
			Out.Uses = ReadInt32(Rec.Data, Sub.Offset + 12);
		}
	}
	return Out;
}

FMwEsmItem MwEsmLockpickOf(const FMwEsmRecord& Rec)
{
	return MwEsmToolOf(Rec, TEXT("LOCK"), TEXT("LKDT"), false);
}

FMwEsmItem MwEsmProbeOf(const FMwEsmRecord& Rec)
{
	return MwEsmToolOf(Rec, TEXT("PROB"), TEXT("PBDT"), false);
}

FMwEsmItem MwEsmRepairOf(const FMwEsmRecord& Rec)
{
	return MwEsmToolOf(Rec, TEXT("REPA"), TEXT("RIDT"), true);
}

bool MwEsmIsItemRecordType(const FString& Type)
{
	static const TArray<FString> Types = {
		TEXT("MISC"), TEXT("WEAP"), TEXT("BOOK"), TEXT("INGR"), TEXT("ALCH"), TEXT("LIGH"), TEXT("APPA"),
		TEXT("LOCK"), TEXT("PROB"), TEXT("REPA"),
	};
	return Types.Contains(Type);
}

bool MwEsmScriptRecordType(const FString& Type)
{
	static const TArray<FString> Types = {
		TEXT("ACTI"), TEXT("ALCH"), TEXT("APPA"), TEXT("ARMO"), TEXT("BOOK"), TEXT("CLOT"), TEXT("CONT"),
		TEXT("CREA"), TEXT("DOOR"), TEXT("INGR"), TEXT("LIGH"), TEXT("LOCK"), TEXT("MISC"), TEXT("NPC_"),
		TEXT("PROB"), TEXT("REPA"), TEXT("STAT"), TEXT("WEAP"),
	};
	return Types.Contains(Type);
}

bool MwEsmItemOf(const FMwEsmRecord& Rec, FMwEsmItem& Out)
{
	if (Rec.Type == TEXT("MISC"))
	{
		Out = MwEsmMiscOf(Rec);
	}
	else if (Rec.Type == TEXT("WEAP"))
	{
		Out = MwEsmWeaponOf(Rec);
	}
	else if (Rec.Type == TEXT("BOOK"))
	{
		Out = MwEsmBookOf(Rec);
	}
	else if (Rec.Type == TEXT("INGR"))
	{
		Out = MwEsmIngredientOf(Rec);
	}
	else if (Rec.Type == TEXT("ALCH"))
	{
		Out = MwEsmPotionOf(Rec);
	}
	else if (Rec.Type == TEXT("LIGH"))
	{
		Out = MwEsmLightItemOf(Rec);
	}
	else if (Rec.Type == TEXT("APPA"))
	{
		Out = MwEsmApparatusOf(Rec);
	}
	else if (Rec.Type == TEXT("LOCK"))
	{
		Out = MwEsmLockpickOf(Rec);
	}
	else if (Rec.Type == TEXT("PROB"))
	{
		Out = MwEsmProbeOf(Rec);
	}
	else if (Rec.Type == TEXT("REPA"))
	{
		Out = MwEsmRepairOf(Rec);
	}
	else
	{
		// Not an item record: what items.py parse_item raises ItemError for. A CLOT or an ARMO record is read
		// by MwEsmClothingOf and MwEsmArmorOf, which items.py reuses for the same two types.
		return false;
	}
	return true;
}

FMwEsmContainer MwEsmContainerOf(const FMwEsmRecord& Rec)
{
	FMwEsmContainer Out;
	for (const FMwEsmSub& Sub : MwEsmSubrecords(Rec.Data))
	{
		if (Sub.Type == TEXT("NAME"))
		{
			Out.Id = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("FNAM"))
		{
			Out.Name = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("MODL"))
		{
			Out.Model = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("SCRI"))
		{
			Out.Script = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("CNDT") && Sub.Size >= 4)
		{
			Out.Capacity = static_cast<double>(ReadFloat(Rec.Data, Sub.Offset));
		}
		else if (Sub.Type == TEXT("FLAG") && Sub.Size >= 4)
		{
			// The FLAG int32 of loadcont.hpp: Organic 0x01, Respawn 0x02 and the bit 0x08 the loader insists
			// on ("Flag 8 not set" makes it fail).
			Out.Flags = ReadUint32(Rec.Data, Sub.Offset);
			Out.bOrganic = (Out.Flags & 0x01) != 0;
			Out.bRespawns = (Out.Flags & 0x02) != 0;
		}
		else if (Sub.Type == TEXT("NPCO") && Sub.Size >= 8)
		{
			// The contents of a container are NPCO lines, not CNTO: loadcont.cpp reads the inventory subrecord
			// of a NPC_ record, the int32 count and the id of the item or of the leveled list.
			FMwEsmNpcItem Item;
			Item.Count = ReadInt32(Rec.Data, Sub.Offset);
			FMwEsmSub Id;
			Id.Type = Sub.Type;
			Id.Offset = Sub.Offset + 4;
			Id.Size = Sub.Size - 4;
			Item.Id = MwEsmString(Rec.Data, Id).TrimStartAndEnd();
			Out.Contents.Add(MoveTemp(Item));
		}
	}
	return Out;
}

FMwEsmGmst MwEsmGmstOf(const FMwEsmRecord& Rec)
{
	FMwEsmGmst Out;
	for (const FMwEsmSub& Sub : MwEsmSubrecords(Rec.Data))
	{
		if (Sub.Type == TEXT("NAME"))
		{
			// esm_reader.py read_gmsts strips the name; the store of OpenMW looks a GMST id up without case,
			// so "sfeet" really is spelled with a lower case f in Morrowind.esm.
			Out.Name = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("FLTV") && Sub.Size >= 4)
		{
			Out.Type = TEXT('f');
			Out.Number = static_cast<double>(ReadFloat(Rec.Data, Sub.Offset));
		}
		else if (Sub.Type == TEXT("INTV") && Sub.Size >= 4)
		{
			Out.Type = TEXT('i');
			Out.Number = static_cast<double>(ReadInt32(Rec.Data, Sub.Offset));
		}
		else if (Sub.Type == TEXT("STRV"))
		{
			Out.Type = TEXT('s');
			Out.Text = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
	}
	return Out;
}

bool MwEsmNamedOf(const FMwEsmRecord& Rec, FMwEsmNamed& Out)
{
	if (Rec.Type != TEXT("DOOR") && Rec.Type != TEXT("ACTI") && Rec.Type != TEXT("STAT"))
	{
		return false;
	}
	Out.Record = Rec.Type;
	for (const FMwEsmSub& Sub : MwEsmSubrecords(Rec.Data))
	{
		if (Sub.Type == TEXT("NAME") && Out.Id.IsEmpty())
		{
			Out.Id = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
			// A STAT record is nothing but its id: Static::getName of static.cpp returns "" and its
			// hasToolTip answers false, so the survey of tooltips.py reads no other subrecord of it.
			if (Rec.Type == TEXT("STAT"))
			{
				break;
			}
		}
		else if (Sub.Type == TEXT("FNAM"))
		{
			Out.Name = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("MODL"))
		{
			Out.Model = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("SCRI"))
		{
			Out.Script = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
	}
	return !Out.Id.IsEmpty();
}

FString MwEsmEnchantmentTypeName(int32 Type)
{
	// ESM::Enchantment::Type of vendor/OpenMW-src/loadench.hpp.
	static const TCHAR* Names[] = { TEXT("CastOnce"), TEXT("WhenStrikes"), TEXT("WhenUsed"),
									TEXT("ConstantEffect") };
	return (Type >= 0 && Type < UE_ARRAY_COUNT(Names)) ? FString(Names[Type]) : FString();
}

FMwEsmEnchantment MwEsmEnchantmentOf(const FMwEsmRecord& Rec)
{
	FMwEsmEnchantment Out;
	for (const FMwEsmSub& Sub : MwEsmSubrecords(Rec.Data))
	{
		if ((Sub.Type == TEXT("EDID") || Sub.Type == TEXT("NAME")) && Out.Id.IsEmpty())
		{
			// NAME in the original ESM files, EDID in the later formats (tooltips.py parse_enchantment).
			Out.Id = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("ENDT") && Sub.Size >= 16)
		{
			Out.Type = ReadInt32(Rec.Data, Sub.Offset);
			Out.Cost = ReadInt32(Rec.Data, Sub.Offset + 4);
			Out.Charge = ReadInt32(Rec.Data, Sub.Offset + 8);
			Out.Flags = ReadUint32(Rec.Data, Sub.Offset + 12);
		}
		else if (Sub.Type == TEXT("ENAM") && Sub.Size >= 24)
		{
			// One ESM::ENAMstruct of effectlist.hpp: short effect, signed char skill and attribute, then
			// range, area, duration and the two magnitudes as int32.
			FMwEsmEffect Effect;
			int16 EffectId;
			FMemory::Memcpy(&EffectId, Rec.Data.GetData() + Sub.Offset, 2);
			Effect.Effect = EffectId;
			Effect.Skill = static_cast<int8>(Rec.Data[Sub.Offset + 2]);
			Effect.Attribute = static_cast<int8>(Rec.Data[Sub.Offset + 3]);
			Effect.Range = ReadInt32(Rec.Data, Sub.Offset + 4);
			Effect.Area = ReadInt32(Rec.Data, Sub.Offset + 8);
			Effect.Duration = ReadInt32(Rec.Data, Sub.Offset + 12);
			Effect.MagnitudeMin = ReadInt32(Rec.Data, Sub.Offset + 16);
			Effect.MagnitudeMax = ReadInt32(Rec.Data, Sub.Offset + 20);
			Out.Effects.Add(Effect);
		}
	}
	Out.TypeName = MwEsmEnchantmentTypeName(Out.Type);
	return Out;
}

FMwEsmClass MwEsmClassOf(const FMwEsmRecord& Rec)
{
	// CLAS: NAME id, FNAM name, CLDT of 60 bytes: int32 Attribute[2]; int32 Specialization (0 Combat, 1 Magic,
	// 2 Stealth); int32 Skills[5][2] (the secondary skill first); int32 IsPlayable (bit 1); int32 Calc.
	FMwEsmClass Out;
	for (const FMwEsmSub& Sub : MwEsmSubrecords(Rec.Data))
	{
		if (Sub.Type == TEXT("NAME"))
		{
			Out.Id = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("FNAM"))
		{
			Out.Name = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("CLDT") && Sub.Size >= 60)
		{
			Out.Attributes[0] = ReadInt32(Rec.Data, Sub.Offset);
			Out.Attributes[1] = ReadInt32(Rec.Data, Sub.Offset + 4);
			Out.Specialization = ReadInt32(Rec.Data, Sub.Offset + 8);
			for (int32 I = 0; I < 5; ++I)
			{
				Out.Minor[I] = ReadInt32(Rec.Data, Sub.Offset + 12 + I * 8);
				Out.Major[I] = ReadInt32(Rec.Data, Sub.Offset + 16 + I * 8);
			}
			const uint32 IsPlayable = ReadUint32(Rec.Data, Sub.Offset + 52);
			Out.bPlayable = (IsPlayable & 0x0001) != 0;
			Out.Services = ReadInt32(Rec.Data, Sub.Offset + 56);
		}
	}
	return Out;
}

FMwEsmBirthsign MwEsmBirthsignOf(const FMwEsmRecord& Rec)
{
	// BSGN: NAME id, FNAM name, NPCS - a spell id (32 bytes, a zero-terminated string), repeated.
	FMwEsmBirthsign Out;
	for (const FMwEsmSub& Sub : MwEsmSubrecords(Rec.Data))
	{
		if (Sub.Type == TEXT("NAME"))
		{
			Out.Id = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("FNAM"))
		{
			Out.Name = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("NPCS"))
		{
			const FString Spell = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
			if (!Spell.IsEmpty())
			{
				Out.Spells.Add(Spell);
			}
		}
	}
	return Out;
}

FMwEsmSkill MwEsmSkillOf(const FMwEsmRecord& Rec)
{
	// SKIL: INDX int32 skill index 0..26; SKDT of 24 bytes: int32 Attribute; int32 Specialization;
	// float UseValue[4].
	FMwEsmSkill Out;
	for (const FMwEsmSub& Sub : MwEsmSubrecords(Rec.Data))
	{
		if (Sub.Type == TEXT("INDX") && Sub.Size >= 4)
		{
			Out.Index = ReadInt32(Rec.Data, Sub.Offset);
		}
		else if (Sub.Type == TEXT("SKDT") && Sub.Size >= 24)
		{
			Out.Attribute = ReadInt32(Rec.Data, Sub.Offset);
			Out.Specialization = ReadInt32(Rec.Data, Sub.Offset + 4);
			for (int32 I = 0; I < 4; ++I)
			{
				Out.UseValues[I] = ReadFloat(Rec.Data, Sub.Offset + 8 + I * 4);
			}
		}
	}
	return Out;
}

FMwEsmSpell MwEsmSpellOf(const FMwEsmRecord& Rec)
{
	// SPEL: NAME id, FNAM name, SPDT of 12 bytes: int32 Type (0 Spell, 1 Ability, 2 Blight, 3 Disease, 4 Curse,
	// 5 Power); int32 Cost; int32 Flags. ENAM of 24 bytes - an effect, repeated.
	FMwEsmSpell Out;
	for (const FMwEsmSub& Sub : MwEsmSubrecords(Rec.Data))
	{
		if (Sub.Type == TEXT("NAME"))
		{
			Out.Id = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("FNAM"))
		{
			Out.Name = MwEsmString(Rec.Data, Sub).TrimStartAndEnd();
		}
		else if (Sub.Type == TEXT("SPDT") && Sub.Size >= 12)
		{
			Out.Type = ReadInt32(Rec.Data, Sub.Offset);
			Out.Cost = ReadInt32(Rec.Data, Sub.Offset + 4);
			Out.Flags = ReadInt32(Rec.Data, Sub.Offset + 8);
		}
		else if (Sub.Type == TEXT("ENAM") && Sub.Size >= 24)
		{
			Out.Effects.Add(MwEsmEffectOf(Rec.Data, Sub));
		}
	}
	return Out;
}

FMwEsmMagicEffect MwEsmMagicEffectOf(const FMwEsmRecord& Rec)
{
	// MGEF: INDX int32 effect index; MEDT of 36 bytes: int32 School; float BaseCost; int32 Flags; the rest
	// is skipped.
	FMwEsmMagicEffect Out;
	for (const FMwEsmSub& Sub : MwEsmSubrecords(Rec.Data))
	{
		if (Sub.Type == TEXT("INDX") && Sub.Size >= 4)
		{
			Out.Index = ReadInt32(Rec.Data, Sub.Offset);
		}
		else if (Sub.Type == TEXT("MEDT") && Sub.Size >= 12)
		{
			Out.School = ReadInt32(Rec.Data, Sub.Offset);
			Out.BaseCost = ReadFloat(Rec.Data, Sub.Offset + 4);
			Out.Flags = ReadInt32(Rec.Data, Sub.Offset + 8);
		}
	}
	return Out;
}
