#include "Data/MwDataFiles.h"
#include "Data/MwNif.h"
#include "Data/MwNifMesh.h"
#include "Data/MwParticleModel.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/MwTestUtil.h"
#include "World/MwCellParticles.h"

// The particle models of the NIFs the cells place (runtime step 31 portion 4b): what MwBuildParticleModel reads
// out of a file, and the rules the component of the cell uses to draw it.

namespace
{
	// The Data Files of the game, opened the way the ashcloud test of MwParticleSimTest.cpp opens them.
	bool OpenDataFiles(FMwDataFiles& Files)
	{
		FString DataDir;
		const FString PathsPath = FPaths::Combine(FPaths::ProjectDir(), TEXT(".."), TEXT("config"), TEXT("paths.json"));
		FString PathsText;
		if (FFileHelper::LoadFileToString(PathsText, *PathsPath))
		{
			TSharedPtr<FJsonObject> Json;
			if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(PathsText), Json) && Json.IsValid())
			{
				DataDir = Json->GetStringField(TEXT("morrowind_data_path"));
			}
		}
		if (DataDir.IsEmpty())
		{
			return false;
		}
		FString Error;
		return Files.Open(DataDir, TArray<FString>{ FPaths::Combine(DataDir, TEXT("Morrowind.bsa")) }, Error);
	}

	bool ReadNif(const FMwDataFiles& Files, const FString& Name, FMwNif& Nif, FString& Error)
	{
		TArray<uint8> Bytes;
		if (!Files.Read(Name, Bytes))
		{
			Error = TEXT("not in the archive: ") + Name;
			return false;
		}
		return MwParseNif(Bytes, Nif, Error);
	}

	bool ModelNear(float A, float B)
	{
		return FMath::Abs(A - B) <= 0.01f;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwParticleModelTest, "MorrowindUE.Data.ParticleModel", MW_TEST_FLAGS)

bool FMwParticleModelTest::RunTest(const FString&)
{
	FMwDataFiles Files;
	if (!OpenDataFiles(Files))
	{
		AddWarning(TEXT("the Data Files did not open: the particle model check is skipped"));
		return true;
	}

	auto Report = [&](const FString& Name, const FMwNif& Nif)
	{
		const TSharedPtr<const FMwParticleModel> Model = MwBuildParticleModel(Nif);
		if (!Model.IsValid())
		{
			AddInfo(FString::Printf(TEXT("%s: no particle model"), *Name));
			return Model;
		}
		for (const FMwParticleModelSystem& System : Model->Systems)
		{
			AddInfo(FString::Printf(TEXT("%s: texture=%s additive=%d emissive=%.2f,%.2f,%.2f diffuse=%.2f,%.2f,%.2f "
				"material_alpha=%.2f local=%d autoplay=%d"),
				*Name, *System.Texture, MwParticleBlendIsAdditive(System.AlphaFlags) ? 1 : 0,
				System.Emissive.X, System.Emissive.Y, System.Emissive.Z,
				System.Diffuse.X, System.Diffuse.Y, System.Diffuse.Z,
				System.MaterialAlpha, System.Proto.GetDesc().bLocalSpace ? 1 : 0,
				System.Proto.GetDesc().bAutoPlay ? 1 : 0));
		}
		return Model;
	};

	FString Error;

	// The flame of a light: several systems, one of them the additive fire texture.
	FMwNif Fire;
	if (ReadNif(Files, TEXT("meshes/l/light_fire.nif"), Fire, Error))
	{
		const TSharedPtr<const FMwParticleModel> Model = Report(TEXT("light_fire"), Fire);
		if (!TestTrue(TEXT("light_fire has a particle model"), Model.IsValid()))
		{
			AddError(Error);
		}
		else
		{
			TestTrue(TEXT("light_fire has at least two systems"), Model->Systems.Num() >= 2);
			bool bFire = false;
			for (const FMwParticleModelSystem& System : Model->Systems)
			{
				if (System.Texture.ToLower().Contains(TEXT("tx_firealpha10.tga"))
					&& MwParticleBlendIsAdditive(System.AlphaFlags)
					&& ModelNear(System.Emissive.X, 1.f) && ModelNear(System.Emissive.Y, 1.f) && ModelNear(System.Emissive.Z, 1.f))
				{
					bFire = true;
				}
			}
			TestTrue(TEXT("one system is the additive fire with an emissive of 1,1,1"), bFire);
		}
	}
	else
	{
		AddWarning(FString::Printf(TEXT("light_fire.nif: %s"), *Error));
	}

	// The steam of a volcano: one system, the steam texture, not additive, emissive 0.65, local space, auto play.
	FMwNif Steam;
	if (ReadNif(Files, TEXT("meshes/x/ex_volcano_steam.nif"), Steam, Error))
	{
		const TSharedPtr<const FMwParticleModel> Model = Report(TEXT("ex_volcano_steam"), Steam);
		if (!TestTrue(TEXT("ex_volcano_steam has a particle model"), Model.IsValid()))
		{
			AddError(Error);
		}
		else
		{
			TestEqual(TEXT("ex_volcano_steam systems"), Model->Systems.Num(), 1);
			const FMwParticleModelSystem& System = Model->Systems[0];
			TestEqual(TEXT("the steam texture"), System.Texture.ToLower(), FString(TEXT("tx_alpha_steam00.tga")));
			TestFalse(TEXT("the steam is not additive"), MwParticleBlendIsAdditive(System.AlphaFlags));
			TestTrue(TEXT("the steam emissive is 0.65"), ModelNear(System.Emissive.X, 0.65f) && ModelNear(System.Emissive.Y, 0.65f)
				&& ModelNear(System.Emissive.Z, 0.65f));
			TestTrue(TEXT("the steam system is in local space"), System.Proto.GetDesc().bLocalSpace);
			TestTrue(TEXT("the steam system auto plays"), System.Proto.GetDesc().bAutoPlay);
		}
	}
	else
	{
		AddWarning(FString::Printf(TEXT("ex_volcano_steam.nif: %s"), *Error));
	}

	// The mist of a fountain: the material alpha of the geometry is half.
	FMwNif Mist;
	if (ReadNif(Files, TEXT("meshes/f/furn_mist256.nif"), Mist, Error))
	{
		const TSharedPtr<const FMwParticleModel> Model = Report(TEXT("furn_mist256"), Mist);
		if (!TestTrue(TEXT("furn_mist256 has a particle model"), Model.IsValid()))
		{
			AddError(Error);
		}
		else
		{
			bool bHalf = false;
			for (const FMwParticleModelSystem& System : Model->Systems)
			{
				bHalf |= ModelNear(System.MaterialAlpha, 0.5f);
			}
			TestTrue(TEXT("the mist material alpha is 0.5"), bHalf);
		}
	}
	else
	{
		AddWarning(FString::Printf(TEXT("furn_mist256.nif: %s"), *Error));
	}

	// A model with no particle system at all gives no model. meshes/f/furn_de_basket_01.nif is not in the Data
	// Files of this install, so a plain bookshelf stands for it.
	FMwNif Basket;
	if (ReadNif(Files, TEXT("meshes/f/furn_de_bookshelf_01.nif"), Basket, Error))
	{
		TestNull(TEXT("a NIF without particles has no particle model"), MwBuildParticleModel(Basket).Get());
	}
	else
	{
		AddWarning(FString::Printf(TEXT("furn_de_bookshelf_01.nif: %s"), *Error));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwNifMarkerTest, "MorrowindUE.Data.NifMarker", MW_TEST_FLAGS)

bool FMwNifMarkerTest::RunTest(const FString&)
{
	FMwDataFiles Files;
	if (!OpenDataFiles(Files))
	{
		AddWarning(TEXT("the Data Files did not open: the marker check is skipped"));
		return true;
	}
	FString Error;

	// The volcano steam: its only shape is Tri EditorMarker, so there is no mesh to build.
	FMwNif Steam;
	if (ReadNif(Files, TEXT("meshes/x/ex_volcano_steam.nif"), Steam, Error))
	{
		FMwGlbMesh Mesh;
		TMap<FName, FMwSlotDesc> Slots;
		if (MwNifToMesh(Steam, Mesh, Slots, Error))
		{
			AddError(TEXT("ex_volcano_steam.nif built a mesh, but its only shape is an editor marker"));
		}
		else
		{
			TestEqual(TEXT("the marker is the only shape"), Error, FString(TEXT("no visible mesh objects")));
		}
	}
	else
	{
		AddWarning(FString::Printf(TEXT("ex_volcano_steam.nif: %s"), *Error));
	}

	// The chimney smoke: Tri Box02 stands under the marker node and is not a marker, so the mesh is built.
	FMwNif Smoke;
	if (ReadNif(Files, TEXT("meshes/chimney_smoke02.nif"), Smoke, Error))
	{
		FMwGlbMesh Mesh;
		TMap<FName, FMwSlotDesc> Slots;
		if (!TestTrue(TEXT("chimney_smoke02.nif builds a mesh"), MwNifToMesh(Smoke, Mesh, Slots, Error)))
		{
			AddError(Error);
		}
	}
	else
	{
		AddWarning(FString::Printf(TEXT("chimney_smoke02.nif: %s"), *Error));	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwCellParticleRulesTest, "MorrowindUE.World.CellParticleRules", MW_TEST_FLAGS)

bool FMwCellParticleRulesTest::RunTest(const FString&)
{
	// Back to front: the farthest instance first, by the location of its transform.
	TArray<FMwParticleInstance> Instances;
	for (float Distance : {10.f, 30.f, 20.f})
	{
		FMwParticleInstance& Inst = Instances.AddDefaulted_GetRef();
		Inst.Transform = FTransform(FVector(Distance, 0.0, 0.0));
	}
	MwSortParticlesBackToFront(Instances, FVector::ZeroVector);
	TestEqual(TEXT("the farthest first"), Instances[0].Transform.GetLocation().X, 30.0);
	TestEqual(TEXT("then the middle"), Instances[1].Transform.GetLocation().X, 20.0);
	TestEqual(TEXT("then the nearest"), Instances[2].Transform.GetLocation().X, 10.0);

	// The tint of a system: its emissive light plus its diffuse colour under the light of the cell.
	const FLinearColor Full = MwWorldParticleTint(FVector3f(1.f, 1.f, 1.f), FVector3f(1.f, 1.f, 1.f),
		FLinearColor(0.5f, 0.5f, 0.5f, 1.f));
	TestEqual(TEXT("the emissive alone saturates"), Full.R, 1.f);
	TestEqual(TEXT("the saturated green"), Full.G, 1.f);
	TestEqual(TEXT("the saturated blue"), Full.B, 1.f);

	const FLinearColor OnlyLight = MwWorldParticleTint(FVector3f::ZeroVector, FVector3f(1.f, 1.f, 1.f),
		FLinearColor(0.25f, 0.5f, 0.75f, 1.f));
	TestEqual(TEXT("without emissive the light shows through"), OnlyLight.R, 0.25f);
	TestEqual(TEXT("the green of the light"), OnlyLight.G, 0.5f);
	TestEqual(TEXT("the blue of the light"), OnlyLight.B, 0.75f);

	const FLinearColor Mixed = MwWorldParticleTint(FVector3f(0.65f, 0.65f, 0.65f), FVector3f(1.f, 1.f, 1.f),
		FLinearColor(0.1f, 0.1f, 0.1f, 1.f));
	TestEqual(TEXT("0.65 plus 0.1"), Mixed.R, 0.75f);
	TestEqual(TEXT("the alpha of a tint is 1"), Mixed.A, 1.f);

	// A light over 1 is clamped, and nothing goes negative.
	const FLinearColor Clamped = MwWorldParticleTint(FVector3f(0.f, 0.f, 0.f), FVector3f(1.f, 1.f, 1.f),
		FLinearColor(2.f, -1.f, 0.5f, 1.f));
	TestEqual(TEXT("clamped to 1"), Clamped.R, 1.f);
	TestEqual(TEXT("clamped to 0"), Clamped.G, 0.f);
	return true;
}
