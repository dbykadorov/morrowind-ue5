#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Data/MwEsmParse.h"
#include "Tests/MwTestUtil.h"

/* Runtime step 30 portion 3b: a cell re-listed by a later file keeps what the later file does not repeat.
	The records here are built the same way the fixtures of MwEsmParseTest are: fourCC, int32 size, payload. */

namespace
{
	void AddSub(TArray<uint8>& Data, const TCHAR* Type, const TArray<uint8>& Payload)
	{
		for (int32 I = 0; I < 4; ++I)
		{
			Data.Add(static_cast<uint8>(Type[I]));
		}
		int32 Size = Payload.Num();
		Data.Add(static_cast<uint8>(Size & 0xFF));
		Data.Add(static_cast<uint8>((Size >> 8) & 0xFF));
		Data.Add(static_cast<uint8>((Size >> 16) & 0xFF));
		Data.Add(static_cast<uint8>((Size >> 24) & 0xFF));
		for (uint8 B : Payload)
		{
			Data.Add(B);
		}
	}

	TArray<uint8> Dword(uint32 V)
	{
		TArray<uint8> Out;
		Out.Add(static_cast<uint8>(V & 0xFF));
		Out.Add(static_cast<uint8>((V >> 8) & 0xFF));
		Out.Add(static_cast<uint8>((V >> 16) & 0xFF));
		Out.Add(static_cast<uint8>((V >> 24) & 0xFF));
		return Out;
	}

	TArray<uint8> FloatBytes(float V)
	{
		uint32 Bits = 0;
		FMemory::Memcpy(&Bits, &V, 4);
		return Dword(Bits);
	}

	// AMBI: three RGBA colours then the fog density, the bytes of the real Census office record
	// (372d2d00 573a0d00 272f3800 0000403f = ambient 55,45,45 / sun 87,58,13 / fog 39,47,56 / 0.75).
	TArray<uint8> AmbiBytes(int32 Ar, int32 Ag, int32 Ab, int32 Sr, int32 Sg, int32 Sb,
		int32 Fr, int32 Fg, int32 Fb, float Density)
	{
		TArray<uint8> Out;
		Out.Add(static_cast<uint8>(Ar));
		Out.Add(static_cast<uint8>(Ag));
		Out.Add(static_cast<uint8>(Ab));
		Out.Add(0);
		Out.Add(static_cast<uint8>(Sr));
		Out.Add(static_cast<uint8>(Sg));
		Out.Add(static_cast<uint8>(Sb));
		Out.Add(0);
		Out.Add(static_cast<uint8>(Fr));
		Out.Add(static_cast<uint8>(Fg));
		Out.Add(static_cast<uint8>(Fb));
		Out.Add(0);
		Out.Append(FloatBytes(Density));
		return Out;
	}

	FMwEsmRecord MakeCellRecord(const FString& Name, bool bData, uint32 Flags, bool bAmbi, const TArray<uint8>& Ambi,
		bool bWater, double Water)
	{
		FMwEsmRecord Rec;
		Rec.Type = TEXT("CELL");
		TArray<uint8> NamePayload;
		for (int32 I = 0; I < Name.Len(); ++I)
		{
			NamePayload.Add(static_cast<uint8>(Name[I]));
		}
		AddSub(Rec.Data, TEXT("NAME"), NamePayload);
		if (bData)
		{
			AddSub(Rec.Data, TEXT("DATA"), Dword(Flags));
		}
		if (bAmbi)
		{
			AddSub(Rec.Data, TEXT("AMBI"), Ambi);
		}
		if (bWater)
		{
			AddSub(Rec.Data, TEXT("WHGT"), FloatBytes(static_cast<float>(Water)));
		}
		return Rec;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwCellEnvMergeTest, "MorrowindUE.Data.CellEnvMerge", MW_TEST_FLAGS)

bool FMwCellEnvMergeTest::RunTest(const FString&)
{
	const TArray<uint8> FirstAmbi = AmbiBytes(55, 45, 45, 87, 58, 13, 39, 47, 56, 0.75f);
	const TArray<uint8> SecondAmbi = AmbiBytes(10, 20, 30, 40, 50, 60, 70, 80, 90, 0.25f);

	// 1. A later record with NAME and DATA only: the ambient, the fog and the water of the first record stay.
	{
		FMwEsmRecord First = MakeCellRecord(TEXT("Seyda Neen, Census and Excise Office"), true, 0x03, true, FirstAmbi, true, 1024.0);
		FMwEsmRecord Later = MakeCellRecord(TEXT("Seyda Neen, Census and Excise Office"), true, 0x03, false, TArray<uint8>(), false, 0.0);
		FMwEsmCellEnv Env = MwEsmCellEnvOf(First);
		MwEsmCellEnvApply(Env, Later);
		TestTrue(TEXT("later record keeps the ambient"), Env.bHasAmbi);
		TestEqual(TEXT("ambient from the first record"), Env.Ambient, FVector3f(55.f / 255.f, 45.f / 255.f, 45.f / 255.f));
		TestEqual(TEXT("sunlight from the first record"), Env.Sunlight, FVector3f(87.f / 255.f, 58.f / 255.f, 13.f / 255.f));
		TestEqual(TEXT("fog colour from the first record"), Env.FogColor, FVector3f(39.f / 255.f, 47.f / 255.f, 56.f / 255.f));
		TestEqual(TEXT("fog density from the first record"), Env.FogDensity, 0.75f);
		TestTrue(TEXT("water still set"), Env.WaterHeight.IsSet());
		TestEqual(TEXT("water level from the first record"), *Env.WaterHeight, 1024.0);
		TestEqual(TEXT("flags from the latest record"), Env.Flags, 0x03u);
	}

	// 2. A later record with its own AMBI: the later ambient wins.
	{
		FMwEsmRecord First = MakeCellRecord(TEXT("cell"), true, 0x01, true, FirstAmbi, false, 0.0);
		FMwEsmRecord Later = MakeCellRecord(TEXT("cell"), true, 0x01, true, SecondAmbi, false, 0.0);
		FMwEsmCellEnv Env = MwEsmCellEnvOf(First);
		MwEsmCellEnvApply(Env, Later);
		TestEqual(TEXT("ambient from the later record"), Env.Ambient, FVector3f(10.f / 255.f, 20.f / 255.f, 30.f / 255.f));
		TestEqual(TEXT("sunlight from the later record"), Env.Sunlight, FVector3f(40.f / 255.f, 50.f / 255.f, 60.f / 255.f));
		TestEqual(TEXT("fog density from the later record"), Env.FogDensity, 0.25f);
	}

	// 3. A later record with WHGT only: the water comes from it, the ambient from the first record.
	{
		FMwEsmRecord First = MakeCellRecord(TEXT("cell"), true, 0x03, true, FirstAmbi, true, 1024.0);
		FMwEsmRecord Later = MakeCellRecord(TEXT("cell"), true, 0x03, false, TArray<uint8>(), true, 512.0);
		FMwEsmCellEnv Env = MwEsmCellEnvOf(First);
		MwEsmCellEnvApply(Env, Later);
		TestTrue(TEXT("water set"), Env.WaterHeight.IsSet());
		TestEqual(TEXT("water level from the later record"), *Env.WaterHeight, 512.0);
		TestEqual(TEXT("ambient still the first one"), Env.Ambient, FVector3f(55.f / 255.f, 45.f / 255.f, 45.f / 255.f));
	}

	// 4. The flags of the latest record decide: a later record without the water flag drops the water.
	{
		FMwEsmRecord First = MakeCellRecord(TEXT("cell"), true, 0x03, true, FirstAmbi, true, 1024.0);
		FMwEsmRecord Later = MakeCellRecord(TEXT("cell"), true, 0x01, false, TArray<uint8>(), false, 0.0);
		FMwEsmCellEnv Env = MwEsmCellEnvOf(First);
		MwEsmCellEnvApply(Env, Later);
		TestTrue(TEXT("no water after the later record"), !Env.WaterHeight.IsSet());
		TestEqual(TEXT("flags of the latest record"), Env.Flags, 0x01u);
		TestTrue(TEXT("ambient of the first record survives"), Env.bHasAmbi);
	}

	// 5. One record alone behaves as MwEsmCellEnvOf did before.
	{
		FMwEsmRecord Only = MakeCellRecord(TEXT("cell"), true, 0x01, true, FirstAmbi, false, 0.0);
		FMwEsmCellEnv Env = MwEsmCellEnvOf(Only);
		TestEqual(TEXT("ambient of the single record"), Env.Ambient, FVector3f(55.f / 255.f, 45.f / 255.f, 45.f / 255.f));
		TestTrue(TEXT("no water without the flag"), !Env.WaterHeight.IsSet());
	}

	return true;
}
