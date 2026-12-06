// Copyright (c) Morrowind Contributors. See LICENSE.

#include "World/MwGroundcover.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Data/MwContent.h"
#include "Data/MwCoords.h"
#include "Data/MwSceneRules.h"
#include "Engine/StaticMesh.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "UObject/Package.h"
#include "MwLog.h"
#include "World/MwWind.h"

/* The switches of the groundcover (runtime step 38 G2d). mw.gfx.grass is the preset switch and lives with the other
   mw.gfx.* cvars in World/MwGfx.cpp; these two are the price of the grass itself. */
static TAutoConsoleVariable<int32> GMwGrassShadows(TEXT("mw.grass.shadows"), 0,
	TEXT("Does the grass of a groundcover plugin cast a shadow? 0 no (the default), 1 yes."));
/* Runtime step 38 G2i: the owner saw the fade of the tufts end in a line about 40 m ahead in motion. The distance is
   6500 cm now; GrassFar is that distance and GrassNear 0.4 of it (runtime step 38 G2j: the owner accepted the look of
   the grass and the wind, only the dissolve band at the far edge had to be softer), both written into the material of
   every group from the cvar, never from the default of the material asset. */
static TAutoConsoleVariable<float> GMwGrassDistance(TEXT("mw.grass.distance"), 6500.f,
	TEXT("The distance in cm at which the grass of a groundcover plugin has faded away (default 6500, runtime step 38 G2i). "
		"GrassFar is this number, GrassNear 0.4 of it (runtime step 38 G2j)."));
/* Runtime step 38 G2e: how much of the normal of a tuft is the up of the ground. The vertex normals of the meshes
   of Remiros' Groundcover point down (see tools/ue/grass_normals.py), so with 0 the sun above the island lights
   nothing of the blade and the grass is black; 0.8 is the mix that OpenMW's groundcover shading comes closest to. */
static TAutoConsoleVariable<float> GMwGrassUpMix(TEXT("mw.grass.up_mix"), 0.8f,
	TEXT("0 the normal of a blade as the NIF wrote it, 1 straight up. The share of the up in the normal of the grass (default 0.8)."));

namespace
{
	/* The plugins of -MWGroundcover=, read once. The argument is a list of names or paths separated by ';' or ',',
	   as game.py writes it (scripts/game.py, -MWGroundcover=). A file is a groundcover plugin when its name, or the
	   path itself, is in that list. */
	TArray<FString> GroundcoverNames;
	bool bNamesRead = false;

	const TArray<FString>& GroundcoverList()
	{
		if (!bNamesRead)
		{
			bNamesRead = true;
			FString Value;
			if (FParse::Value(FCommandLine::Get(), TEXT("-MWGroundcover="), Value, false))
			{
				TArray<FString> Parts;
				Value.ParseIntoArray(Parts, TEXT(";"));
				for (FString& Part : Parts)
				{
					TArray<FString> More;
                    Part.ParseIntoArray(More, TEXT(","));
                    for (const FString& One : More)
                    {
                        const FString Trimmed = One.TrimStartAndEnd().ToLower();
                        if (!Trimmed.IsEmpty())
                        {
                            GroundcoverNames.Add(Trimmed);
                        }
                    }
                }
                UE_LOG(LogMw, Display, TEXT("groundcover: %d plugin(s) of -MWGroundcover=: %s"),
                    GroundcoverNames.Num(), *FString::Join(GroundcoverNames, TEXT(", ")));
            }
            else
            {
                UE_LOG(LogMw, Display, TEXT("groundcover: no -MWGroundcover=, the cells have no grass of a mod"));
            }
        }
        return GroundcoverNames;
    }

    int32 Groups = 0;
    int32 GrassInstances = 0;

    /* Runtime step 38 G2i: everything the groundcover registered. mw.grass.distance can change while the game runs
       (a dev command, a cvar of the ini), and then every material and every component of every cell must take the new
       number, not the one it was built with. */
    TArray<TWeakObjectPtr<UMaterialInstanceDynamic>> GrassMaterials;
    TArray<TWeakObjectPtr<UInstancedStaticMeshComponent>> GrassGroups;
    float AppliedGrassDistance = -1.f;
}

bool MwGroundcoverPlugin(const FString& FilePathOrName)
{
    const FString Key = MwModelKey(FilePathOrName);
    for (const FString& Name : GroundcoverList())
    {
        if (Key == Name || Key.EndsWith(Name))
        {
            return true;
        }
    }
    return false;
}

bool MwIsGroundcoverRef(const FString& RecordType, const FString& ModelPath, const FString& BaseId, const FMwContent* Content)
{
    if (RecordType != TEXT("STAT"))
    {
        return false;
    }
    if (Content != nullptr && Content->GroundcoverObjects.Contains(BaseId.ToLower()))
    {
        return true;
    }
    // The meshes of Remiros' Groundcover all live in meshes/grass/ of the plugin; a reference that names one of
    // them is groundcover even when the record itself came from another file.
    return MwModelKey(ModelPath).Contains(TEXT("grass/"));
}

/* Runtime step 38 G2j: the dissolve band at the far edge is made softer - the fade now starts at 0.4 of the distance
   instead of 0.6, so a tuft thins out over 3900 cm rather than 2600 cm. GrassFar is still the cvar (6500 cm). */
static const float MwGrassNearFraction = 0.4f;

float MwGrassDistanceCm()
{
    return FMath::Max(GMwGrassDistance.GetValueOnGameThread(), 0.f);
}

bool MwGrassShadows()
{
    return GMwGrassShadows.GetValueOnGameThread() != 0;
}

/* Runtime step 38 G2i/G2j: write mw.grass.distance into every grass material (GrassFar, GrassNear = 0.4 * it, GrassFade)
   and move the instance cull and the draw distance of every grass component to it. Called when a group is registered
   and once per frame while the number differs from the one applied. Returns the number of materials touched. */
int32 MwApplyGrassDistance()
{
    const float Distance = MwGrassDistanceCm();
    if (Distance == AppliedGrassDistance)
    {
        // Nothing changed since the last call: the materials and the components already hold this number.
        return 0;
    }
    const double CellDiagonalCm = 8192.0 * MwCoords::UnitsToCm * 1.41421356;
    const float DrawDistance = float(Distance + CellDiagonalCm);
    int32 Materials = 0;
    int32 Components = 0;
    for (const TWeakObjectPtr<UMaterialInstanceDynamic>& Weak : GrassMaterials)
    {
        UMaterialInstanceDynamic* Sway = Weak.Get();
        if (!Sway)
        {
            continue;
        }
        Sway->SetScalarParameterValue(TEXT("GrassFade"), Distance > 0.f ? 1.f : 0.f);
        Sway->SetScalarParameterValue(TEXT("GrassFar"), Distance);
        Sway->SetScalarParameterValue(TEXT("GrassNear"), Distance * MwGrassNearFraction);
        ++Materials;
    }
    for (const TWeakObjectPtr<UInstancedStaticMeshComponent>& Weak : GrassGroups)
    {
        UInstancedStaticMeshComponent* Group = Weak.Get();
        if (!Group)
        {
            continue;
        }
        Group->CachedMaxDrawDistance = DrawDistance;
        Group->LDMaxDrawDistance = DrawDistance;
        Group->InstanceStartCullDistance = 0.f;
        Group->InstanceEndCullDistance = Distance;
        ++Components;
    }
    if (Distance != AppliedGrassDistance)
    {
        AppliedGrassDistance = Distance;
        UE_LOG(LogMw, Display, TEXT("groundcover: mw.grass.distance %0.0f cm written into %d grass material(s) "
            "(GrassFar %0.0f, GrassNear %0.0f) and %d grass component(s) (InstanceEndCullDistance %0.0f, "
            "CachedMaxDrawDistance %0.0f = GrassFar + cell diagonal %0.0f)"),
            Distance, Materials, Distance, Distance * MwGrassNearFraction, Components, Distance, DrawDistance, CellDiagonalCm);
    }
    return Materials;
}

float MwGrassUpMix()
{
    return FMath::Clamp(GMwGrassUpMix.GetValueOnGameThread(), 0.f, 1.f);
}

    /* Runtime step 38 G2f: a tuft gets an instance of its own material M_MW_Grass_Sway (tools/ue/grass_material.py),
       built from scratch, not copied from a plant parent. Only BaseTexture is carried over, by name:
       CopyParameterOverrides would drag the parameters of the plant parents (NormalTexture, HeightTexture, RoughBase,
       Specular) into an instance of a material that has none of them, and that is how the tufts of G2e were shaded by
       a normal map built from the luminance of the grass texture. UseVertexColor stays 0: the vertex colours of the
       tufts are (0,0,~100) at the root and at the tip (tools/ue/grass_material.py reads them from the NIFs), so
       multiplying the texture by them kills the green. */
    UMaterialInstanceDynamic* MwMakeGrassMaterial(UMaterialInterface* Original, UMaterialInterface* Parent,
        double BaseZCm, double HeightCm)
    {
        if (!Original || !Parent)
        {
            return nullptr;
        }
        const FName Name = MakeUniqueObjectName(GetTransientPackage(), UMaterialInstanceDynamic::StaticClass(),
            FName(*FString::Printf(TEXT("%s_grass"), *Original->GetName())));
        UMaterialInstanceDynamic* Instance = UMaterialInstanceDynamic::Create(Parent, GetTransientPackage(), Name);
        UTexture* Base = nullptr;
        if (Original->GetTextureParameterValue(TEXT("BaseTexture"), Base) && Base)
        {
            Instance->SetTextureParameterValue(TEXT("BaseTexture"), Base);
        }
        Instance->SetScalarParameterValue(TEXT("UseVertexColor"), 0.f);
        Instance->SetScalarParameterValue(TEXT("Sway"), 1.f);
        Instance->SetScalarParameterValue(TEXT("FloraBaseZ"), float(BaseZCm));
        Instance->SetScalarParameterValue(TEXT("FloraHeight"), float(HeightCm));
        return Instance;
    }

int32 MwRegisterGrassGroup(UInstancedStaticMeshComponent* Group, const TArray<UMaterialInterface*>& Materials)
{
    if (!Group || Materials.IsEmpty())
    {
        return 0;
    }
    const UStaticMesh* Mesh = Group->GetStaticMesh();
    if (!Mesh)
    {
        return 0;
    }
    const FBox Bounds = Mesh->GetBoundingBox();
    const double Height = FMath::Max(double(Bounds.Max.Z - Bounds.Min.Z), 1.0);
    const float Distance = MwGrassDistanceCm();
    /* Runtime step 38 G2f: the tufts do not use the sway copy of the parent their texture picked (that was G2e). A
       grass texture gets a normal map built from its own luminance (step 33), so the slot goes through M_MW_Masked_Pbr
       and the blade is shaded by a normal that points down into the ground. M_MW_Grass_Sway of tools/ue/grass_material.py
       is built from scratch: BaseColor = BaseTexture.rgb, Opacity Mask = the alpha of the same texture against a
       threshold and the distance fade, Normal = the up of the ground in world space, WPO = the wind of MPC_MW_Wind. */
    UMaterialInterface* GrassParent = MwGrassParent();
    int32 Replaced = 0;
    FString FirstTexture;
    for (int32 Slot = 0; Slot < Materials.Num(); ++Slot)
    {
        /* Runtime step 38 G2h: the slot of a tuft can be empty. The NIF of Remiros' grass carries no material
           record, Build/MwMeshBuilder.cpp leaves the slot without one, and mw.coc rebuilds a cell where such a
           group is the first one registered - that is where the null Original of G2g came from. An empty slot is
           skipped here and logged, instead of reaching MwMakeSwayMaterialFrom with a null material. */
        if (!Materials[Slot])
        {
            UE_LOG(LogMw, Warning, TEXT("groundcover: slot %d of %s has no material, it keeps the default of the mesh"),
                Slot, *Group->GetStaticMesh()->GetName());
            continue;
        }
        UMaterialInstanceDynamic* Sway = GrassParent
            ? MwMakeGrassMaterial(Materials[Slot], GrassParent, double(Bounds.Min.Z), Height)
            : MwMakeSwayMaterial(Materials[Slot], double(Bounds.Min.Z), Height);
        if (!Sway)
        {
            continue;
        }
        UTexture* Base = nullptr;
        if (Sway->GetTextureParameterValue(TEXT("BaseTexture"), Base) && Base && FirstTexture.IsEmpty())
        {
            FirstTexture = Base->GetName();
        }
        Sway->SetScalarParameterValue(TEXT("GrassUp"), MwGrassUpMix());
        /* A tuft of grass is a hand high: the sway of a tree (28 cm at the top of the crown) would tear it off. The
           amplitude is a fraction of the height of the mesh, and the fade of the material ends it at the distance of
           the cvar. */
        Sway->SetScalarParameterValue(TEXT("SwayAmount"), float(FMath::Clamp(Height * 0.12, 2.0, 12.0)));
        Sway->SetScalarParameterValue(TEXT("SwayFreq"), 2.4f);
        Sway->SetScalarParameterValue(TEXT("GrassFade"), Distance > 0.f ? 1.f : 0.f);
        Sway->SetScalarParameterValue(TEXT("GrassFar"), Distance);
        Sway->SetScalarParameterValue(TEXT("GrassNear"), Distance * MwGrassNearFraction);
        Group->SetMaterial(Slot, Sway);
        GrassMaterials.Add(Sway);
        ++Replaced;
        ++Replaced;
    }
    if (Replaced > 0)
    {
        /* Runtime step 38 G2i: the tufts are out of the virtual shadow map completely, not only by CastShadow.
           A non-Nanite mesh that covers a large area of the shadow map fills the marking job queue of VSM
           ("[VSM] Non-Nanite Marking Job Queue overflow"), and thousands of hand-high tufts of a cell are exactly
           that. CastShadow 0 alone does not take a component out of bCastDynamicShadow, bAffectDynamicIndirectLighting
           or bAffectDistanceFieldLighting, so all four are set here when mw.grass.shadows is 0. */
        if (!MwGrassShadows())
        {
            Group->SetCastShadow(false);
            Group->bCastDynamicShadow = false;
            Group->bAffectDynamicIndirectLighting = false;
            Group->bAffectDistanceFieldLighting = false;
            Group->SetVisibleInRayTracing(false);
        }
        GrassGroups.Add(Group);
        MwApplyGrassDistance();
        Group->bWorldPositionOffsetWritesVelocity = true;
        ++Groups;
        GrassInstances += Group->GetInstanceCount();
        static bool bLogged = false;
        if (!bLogged)
        {
            bLogged = true;
            UE_LOG(LogMw, Display, TEXT("groundcover: the grass of a mod sways and fades at %0.0f cm, %d material slot(s) "
                "of the first group, the tuft is %0.0f cm tall, %s: BaseColor=BaseTexture.rgb, OpacityMask=BaseTexture.a "
                "(threshold 0.33) times the fade, Normal=up of the ground, WPO=MPC_MW_Wind, texture %s"),
                Distance, Replaced, Height, GrassParent ? *GrassParent->GetName() : TEXT("the sway copy"),
                FirstTexture.IsEmpty() ? TEXT("none") : *FirstTexture);
        }
    }
    return Replaced;
}

int32 MwGrassGroups()
{
    return Groups;
}

int32 MwGrassInstances()
{
    return GrassInstances;
}
