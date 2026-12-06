// Copyright (c) Morrowind Contributors. See LICENSE.

#include "World/MwWind.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialParameterCollection.h"
#include "MwLog.h"

/* The two ends of the wind scale of the weather (runtime step 38 G2a): a clear day barely moves the crowns, a
   storm bends them. -1 in either cvar turns the wind off. */
static TAutoConsoleVariable<float> GMwWindCalm(TEXT("mw.wind.calm"), 0.15f,
	TEXT("The strength of the wind on a clear day (0..1). -1 turns the wind off."));
static TAutoConsoleVariable<float> GMwWindStorm(TEXT("mw.wind.storm"), 1.0f,
	TEXT("The strength of the wind in a storm (0..1). -1 turns the wind off."));
/* Runtime step 38 G2b: the seconds the wind of the world takes to reach the wind of the weather. The weather steps
   its wind by a random amount every frame (Data/MwEnvironment.cpp, StepWind), so without this the crowns jump. */
static TAutoConsoleVariable<float> GMwWindSmooth(TEXT("mw.wind.smooth"), 2.0f,
	TEXT("Seconds of the exponential approach of the wind of the world to the wind of the weather. 0 is no smoothing."));

namespace
{
	float Strength = 0.f;
	float DirX = 1.f;
	float DirY = 0.f;
	int32 Writes = 0;	// how many times the wind was written to the materials of the world

	/* Runtime step 38 G2c: the dynamic instances of the plants. They carry only the numbers of one plant - Sway,
	   FloraBaseZ, FloraHeight - set once when the plant is registered. The wind itself is no longer written into them:
	   it lives in one Material Parameter Collection, MPC_MW_Wind, that every _Sway material reads. */
	TArray<TWeakObjectPtr<UMaterialInstanceDynamic>> SwayMaterials;

	// The wind collection of the world, loaded once by tools/ue/wind_collection.py.
	UMaterialParameterCollection* WindCollection = nullptr;
	bool bCollectionTried = false;

	UMaterialParameterCollection* EnsureWindCollection()
	{
		if (!bCollectionTried)
		{
			bCollectionTried = true;
			WindCollection = LoadObject<UMaterialParameterCollection>(nullptr,
				TEXT("/Game/World/Materials/MPC_MW_Wind.MPC_MW_Wind"));
			if (WindCollection)
			{
				// Kept in a static across map loads: rooted, or the GC of a travel frees it (step 39 S3).
				WindCollection->AddToRoot();
			}
			if (!WindCollection)
			{
				UE_LOG(LogMw, Warning, TEXT("wind: MPC_MW_Wind is missing, the wind is written into every material instead"));
			}
			else
			{
				UE_LOG(LogMw, Display, TEXT("wind: the world reads MPC_MW_Wind (WindStrength, WindDirX, WindDirY)"));
			}
		}
		return WindCollection;
	}

	// The _Sway parents of /Game/World/Materials, loaded once.
	UMaterialInterface* SwayParents[4] = {nullptr, nullptr, nullptr, nullptr};

	UMaterialInterface* LoadSwayParent(const TCHAR* Name)
	{
		UMaterialInterface* Parent = LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/World/Materials/%s.%s"), Name, Name));
		if (Parent)
		{
			/* The parents live in statics for the whole run. Nothing else holds them after a travel loads a new map, so
			   without a root the GC frees them and the next cell builds from a dangling pointer (the crash of a
			   travel between exterior cells in the remaster, found in step 39 S3). */
			Parent->AddToRoot();
		}
		return Parent;
	}

	// The name of the parent of a material, whatever instance of it is in the slot.
	FString ParentName(UMaterialInterface* Material)
	{
		const UMaterialInterface* Root = Material->GetMaterial();
		return Root ? Root->GetName() : FString();
	}

	void WriteWind(UMaterialInstanceDynamic* Material)
	{
		Material->SetScalarParameterValue(TEXT("WindStrength"), Strength);
		Material->SetScalarParameterValue(TEXT("WindDirX"), DirX);
		Material->SetScalarParameterValue(TEXT("WindDirY"), DirY);
	}

	/* One frame of the wind, one write: the three scalars of MPC_MW_Wind. Returns how many parameter values were
   written this frame (3 when the collection is there, 0 when it is not and the materials are written one by one). */
	int32 WriteWindCollection(UWorld* World)
	{
		UMaterialParameterCollection* Collection = EnsureWindCollection();
		if (!Collection || !World)
		{
			return 0;
		}
		// UKismetMaterialLibrary::SetScalarParameterValue (KismetMaterialLibrary.h:30) takes the world and the
		// collection and finds the instance of that collection in the world.
		UKismetMaterialLibrary::SetScalarParameterValue(World, Collection, TEXT("WindStrength"), Strength);
		UKismetMaterialLibrary::SetScalarParameterValue(World, Collection, TEXT("WindDirX"), DirX);
		UKismetMaterialLibrary::SetScalarParameterValue(World, Collection, TEXT("WindDirY"), DirY);
		return 3;
	}
}

float MwWindStrength(float Wind01, float Calm, float Storm)
{
	if (Calm < 0.f || Storm < 0.f)
	{
		return 0.f;
	}
	const float T = FMath::Clamp(Wind01, 0.f, 1.f);
	return FMath::Clamp(Calm + (Storm - Calm) * T, 0.f, 1.f);
}

float MwSmoothToward(float Current, float Target, float DeltaSeconds, float Tau)
{
	if (DeltaSeconds <= 0.f)
	{
		return Current;
	}
	if (Tau <= 0.f)
	{
		return Target;	// no smoothing: the value of the frame is the value of the weather
	}
	return Current + (Target - Current) * (1.0f - FMath::Exp(-DeltaSeconds / Tau));
}

float MwSwayWeight(float H)
{
	const float Foot = FMath::Clamp((FMath::Clamp(H, 0.f, 1.f) - 0.25f) / 0.75f, 0.f, 1.f);
	return Foot * Foot;
}

void MwWindDirection(float& OutX, float& OutY, double TimeSeconds)
{
	// OpenMW 0.48 gives the weather only a wind speed, not a direction, so the gust of the world turns slowly:
	// one revolution every 60 s.
	const double Angle = TimeSeconds * (2.0 * PI / 60.0);
	OutX = float(FMath::Cos(Angle));
	OutY = float(FMath::Sin(Angle));
}

float MwWindStrengthNow()
{
	return Strength;
}

float MwWindDirectionX()
{
	return DirX;
}

float MwWindDirectionY()
{
	return DirY;
}

void MwSetWind(UWorld* World, float Wind01, float DeltaSeconds)
{
	/* G2b: the weather gives the target and the world moves to it. The random step of StepWind every frame becomes a
   ramp of mw.wind.smooth seconds; the direction is rounded to 0.002, so a wind that has settled writes nothing. While
   the number moves every registered material is written this frame, when it stops the writes stop with it. */
	const float Tau = FMath::Max(GMwWindSmooth.GetValueOnGameThread(), 0.0f);
	const float Want = MwWindStrength(Wind01, GMwWindCalm.GetValueOnGameThread(), GMwWindStorm.GetValueOnGameThread());
	float WantX, WantY;
	MwWindDirection(WantX, WantY, double(FPlatformTime::Seconds()));
	const float Next = MwSmoothToward(Strength, Want, DeltaSeconds, Tau);
	const float NextX = MwSmoothToward(DirX, WantX, DeltaSeconds, Tau);
	const float NextY = MwSmoothToward(DirY, WantY, DeltaSeconds, Tau);
	const float SetX = FMath::RoundToFloat(NextX / 0.002f) * 0.002f;
	const float SetY = FMath::RoundToFloat(NextY / 0.002f) * 0.002f;
	if (FMath::Abs(Next - Strength) < 0.001f && FMath::Abs(SetX - DirX) < 0.001f && FMath::Abs(SetY - DirY) < 0.001f)
	{
		return;	// nothing moved: no write on any material
	}
	const float Previous = Strength;
	Strength = Next;
	DirX = SetX;
	DirY = SetY;
	++Writes;
	const int32 CollectionWrites = WriteWindCollection(World);
	if (CollectionWrites == 0)
	{
		// No collection in this build (the asset of tools/ue/wind_collection.py is missing): the old way, one write per
		// material, so the wind still works.
		for (int32 I = SwayMaterials.Num() - 1; I >= 0; --I)
		{
			UMaterialInstanceDynamic* Material = SwayMaterials[I].Get();
			if (!Material)
			{
				SwayMaterials.RemoveAt(I);
				continue;
			}
			WriteWind(Material);
		}
	}
	UE_LOG(LogMw, Display, TEXT("wind: %0.3f -> %0.3f (weather %0.3f, tau %0.1f s), dir %0.3f %0.3f, %d parameter writes "
		"in MPC_MW_Wind for %d plant materials that hold only their own height"),
		Previous, Strength, Wind01, Tau, DirX, DirY, CollectionWrites, SwayMaterials.Num());
}

bool MwWindCollectionReady()
{
	return EnsureWindCollection() != nullptr;
}

bool MwIsFloraModel(const FString& BaseId)
{
	return BaseId.ToLower().StartsWith(TEXT("flora_"));
}

UMaterialInterface* MwSwayParentOf(UMaterialInterface* Material)
{
	if (!Material)
	{
		return nullptr;
	}
	const FString Name = ParentName(Material);
	if (SwayParents[0] == nullptr && SwayParents[1] == nullptr && SwayParents[2] == nullptr && SwayParents[3] == nullptr)
	{
		SwayParents[0] = LoadSwayParent(TEXT("M_MW_Masked_Sway"));
		SwayParents[1] = LoadSwayParent(TEXT("M_MW_Masked_Pbr_Sway"));
		SwayParents[2] = LoadSwayParent(TEXT("M_MW_Opaque_Sway"));
		SwayParents[3] = LoadSwayParent(TEXT("M_MW_Opaque_Pbr_Sway"));
		if (!SwayParents[0] || !SwayParents[1])
		{
			UE_LOG(LogMw, Warning, TEXT("wind: the sway copies of M_MW_Masked are missing in /Game/World/Materials"));
		}
	}
	if (Name == TEXT("M_MW_Masked"))
	{
		return SwayParents[0];
	}
	if (Name == TEXT("M_MW_Masked_Pbr"))
	{
		return SwayParents[1];
	}
	// The plants of the cache are opaque or blend slots: a trunk with no cutout is drawn by the opaque parent.
	if (Name == TEXT("M_MW_Opaque"))
	{
		return SwayParents[2];
	}
	if (Name == TEXT("M_MW_Opaque_Pbr"))
	{
		return SwayParents[3];
	}
	return nullptr;
}

/* The defect of the first attempt (G1) was here: the instance was made from Base->GetMaterial(), the bare parent
   under the texture instance of the cell, so every parameter that cell had set on the material - the BaseTexture
   above all - was lost and the leaves drew the engine's default material. Here the instance is made from the
   _Sway copy of the parent and the overrides of the original instance are copied onto it whole. */
/* Runtime step 38 G2e: the parent of the groundcover. tools/ue/grass_material.py makes it from M_MW_Masked_Sway
   with the normal of a tuft mixed toward the up of the ground; the tufts of Remiros' Groundcover have vertex
   normals that point down (the Z of the normals of rem_bc_grass_01.nif is -1.00..-0.56), so the sun above the
   island lights nothing of them and the grass reads black. */
UMaterialInterface* MwGrassParent()
{
	static UMaterialInterface* Grass = nullptr;
	static bool bTried = false;
	if (!bTried)
	{
		bTried = true;
		Grass = LoadSwayParent(TEXT("M_MW_Grass_Sway"));
		if (!Grass)
		{
			UE_LOG(LogMw, Warning, TEXT("groundcover: M_MW_Grass_Sway is missing in /Game/World/Materials, "
				"the grass keeps the material of its texture (run tools/ue/grass_material.py)"));
		}
		else
		{
			UE_LOG(LogMw, Display, TEXT("groundcover: the tufts are drawn by %s (the sway copy of M_MW_Masked with "
				"the normal of a blade mixed toward the up of the ground)"), *Grass->GetName());
		}
	}
	return Grass;
}

UMaterialInstanceDynamic* MwMakeSwayMaterialFrom(UMaterialInterface* Original, UMaterialInterface* Parent, double BaseZCm, double HeightCm)
{
	// runtime step 38 G2g: a slot without a material (seen on mw.coc, G2g) must not take the game down.
	if (!Parent || !Original)
	{
		return nullptr;
	}
	const FName Name = MakeUniqueObjectName(GetTransientPackage(), UMaterialInstanceDynamic::StaticClass(),
		FName(*FString::Printf(TEXT("%s_sway"), *Original->GetName())));
	UMaterialInstanceDynamic* Instance = UMaterialInstanceDynamic::Create(Parent, GetTransientPackage(), Name);
	if (UMaterialInstanceDynamic* Source = Cast<UMaterialInstanceDynamic>(Original))
	{
		Instance->CopyParameterOverrides(Source);
	}
	else
	{
		// A slot that still holds the parent itself: the defaults of the copy are the defaults of the parent, only the
		// textures and the surface parameters of the plant have to be taken from it.
		static const TCHAR* TextureNames[] = {TEXT("BaseTexture"), TEXT("NormalTexture"), TEXT("HeightTexture")};
		for (const TCHAR* Parameter : TextureNames)
		{
			UTexture* Value = nullptr;
			if (Original->GetTextureParameterValue(FName(Parameter), Value))
			{
				Instance->SetTextureParameterValue(FName(Parameter), Value);
			}
		}
		static const TCHAR* ScalarNames[] = {TEXT("UseVertexColor"), TEXT("NormalStrength"), TEXT("RoughBase"),
			TEXT("RoughRange"), TEXT("Specular"), TEXT("HeightScale"), TEXT("VSign")};
		for (const TCHAR* Parameter : ScalarNames)
		{
			float Value = 0.f;
			if (Original->GetScalarParameterValue(FName(Parameter), Value))
			{
				Instance->SetScalarParameterValue(FName(Parameter), Value);
			}
		}
	}
	/* G2c: the numbers of this plant only. The wind comes from MPC_MW_Wind, so nothing of it is written here and
	   nothing is written to this instance in a later frame. */
	Instance->SetScalarParameterValue(TEXT("Sway"), 1.f);
	Instance->SetScalarParameterValue(TEXT("FloraBaseZ"), float(BaseZCm));
	Instance->SetScalarParameterValue(TEXT("FloraHeight"), float(FMath::Max(HeightCm, 1.0)));
	SwayMaterials.Add(Instance);
	return Instance;
}

UMaterialInstanceDynamic* MwMakeSwayMaterial(UMaterialInterface* Original, double BaseZCm, double HeightCm)
{
	return MwMakeSwayMaterialFrom(Original, MwSwayParentOf(Original), BaseZCm, HeightCm);
}

int32 MwRegisterFloraGroup(UInstancedStaticMeshComponent* Group, const TArray<UMaterialInterface*>& Materials)
{
	if (!Group || Materials.IsEmpty())
	{
		return 0;
	}
	const UStaticMesh* Mesh = Group ? Group->GetStaticMesh() : nullptr;
	if (!Mesh)
	{
		return 0;
	}
	// The height of the mesh in its own local units: the material measures a vertex against the bottom of the
	// mesh it is drawn on, so a tree on a hill and a tree in the valley sway the same way.
	const FBox Bounds = Mesh->GetBoundingBox();
	const double BaseZ = double(Bounds.Min.Z);
	const double Height = FMath::Max(double(Bounds.Max.Z - Bounds.Min.Z), 1.0);
	/* G2b: a World Position Offset that moves vertices has to write motion vectors, or the temporal AA and TSR see a
     still tree and the sway comes out aliased and jerky. The engine default is on (r.Velocity.EnableVertexDeformation
     = 2 Auto, PrimitiveSceneProxy.cpp:63) and the flag of the component is on by default; both are set and logged
     here so the run says what it actually used. */
	Group->bWorldPositionOffsetWritesVelocity = true;
	static bool bLoggedVelocity = false;
	if (!bLoggedVelocity)
	{
		bLoggedVelocity = true;
		const IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Velocity.EnableVertexDeformation"));
		UE_LOG(LogMw, Display, TEXT("wind: r.Velocity.EnableVertexDeformation = %d, the flora group writes velocity = %d"),
			CVar ? CVar->GetInt() : -1, Group->bWorldPositionOffsetWritesVelocity ? 1 : 0);
		UE_LOG(LogMw, Display, TEXT("wind: the mesh %s is %0.0f cm tall in its own units, the trunk below %0.0f cm does not sway"),
			*Mesh->GetName(), Height, Height * 0.25);
	}
	int32 Replaced = 0;
	for (int32 Slot = 0; Slot < Materials.Num(); ++Slot)
	{
		/* Runtime step 38 G2h: a slot without a material (the NIF of a groundcover tuft has no material record, and
		   mw.coc rebuilds a cell where such a group is registered) reaches here as nullptr. It is skipped, so the
		   sway never takes a null Original into MwMakeSwayMaterialFrom (the guard there stays as a second net).
		   G2g crashed at MwWind.cpp:285 on Original->GetName() of a null material. */
		if (!Materials[Slot])
		{
			UE_LOG(LogMw, Warning, TEXT("wind: slot %d of %s has no material, nothing to sway there"),
				Slot, *Mesh->GetName());
			continue;
		}
		UMaterialInstanceDynamic* Sway = MwMakeSwayMaterial(Materials[Slot], BaseZ, Height);
		if (Sway)
		{
			Group->SetMaterial(Slot, Sway);
			++Replaced;
		}
	}
	return Replaced;
}

int32 MwSwayMaterialCount()
{
	return SwayMaterials.Num();
}

int32 MwWindWrites()
{
	return Writes;
}
