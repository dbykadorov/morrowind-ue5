// Copyright (c) Morrowind Contributors. See LICENSE.

#pragma once

#include "CoreMinimal.h"

class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UWorld;

/* Runtime step 38 G2a: the wind of the world for the trees and the bushes (no grass here - the owner chose the
   grass of a ready mod, that is the next portion).

   One number for the whole world, taken from Wind01 of the weather (World/MwWeatherEffects.cpp), written to every
   material that sways. The leaves and the top of a trunk read it as WindStrength, WindDirX and WindDirY of their
   dynamic instance; the foot of a trunk stays still because the material weights the offset by the height of the
   vertex above the bottom of the mesh (h squared).

   The sway itself lives in the copies of the plant parents made by tools/ue/sway_material.py: M_MW_Masked_Sway,
   M_MW_Masked_Pbr_Sway, M_MW_Opaque_Sway, M_MW_Opaque_Pbr_Sway. The parents themselves are not touched, so the
   classic and every non-plant surface draw exactly as before. */

// The strength of the wind from Wind01 (0 a calm day, 1 a storm) and the two cvars. -1 in either cvar turns the
// wind off and gives 0. Pure: a test can call it with any numbers.
float MwWindStrength(float Wind01, float Calm, float Storm);

// The direction of the gust: a slow drift around the vertical, the same for the whole world.
void MwWindDirection(float& OutX, float& OutY, double TimeSeconds);

/* Runtime step 38 G2b: the wind of the weather steps by a random amount every frame (Data/MwEnvironment.cpp,
   StepWind), so the strength the materials got jumped from frame to frame and the trunks swung in jerks.
   MwSmoothToward moves the current value a fraction of the way to the target every frame - an exponential approach
   with the time constant Tau. Pure: a test can call it with any numbers. */
float MwSmoothToward(float Current, float Target, float DeltaSeconds, float Tau);

/* The weight of the sway of a vertex at the height H of the mesh (0 the foot, 1 the top), the same formula as in the
   World Position Offset of the _Sway materials: the trunk below a quarter of its height does not move at all, above
   it the offset grows with the square of the saturated height. Pure, so a test can check it. */
float MwSwayWeight(float H);

// The wind of this frame: strength 0..1 and its direction.
float MwWindStrengthNow();
float MwWindDirectionX();
float MwWindDirectionY();

/* Set the wind of the world. When one of the three numbers moved it is written once, into the Material Parameter
   Collection MPC_MW_Wind that every _Sway material reads (runtime step 38 G2c); when that collection is not in the
   build the numbers go to the registered materials one by one, as in G2a. Nothing is created here: a classic run
   never calls it and never registers a material. */
void MwSetWind(UWorld* World, float Wind01, float DeltaSeconds = 1.0f);

// Whether MPC_MW_Wind of tools/ue/wind_collection.py is in this build.
bool MwWindCollectionReady();

// A static mesh group of the cell that holds plants: its references come from a record whose base id starts with
// "flora_" (the models of the trees, bushes and grass of Morrowind). Pure, so a test can check it.
bool MwIsFloraModel(const FString& BaseId);

/* The sway parent of a material: the _Sway copy of the parent it is made from (M_MW_Masked -> M_MW_Masked_Sway).
  nullptr when there is no copy, so a group is left exactly as it was. */
UMaterialInterface* MwSwayParentOf(UMaterialInterface* Material);

/* The dynamic instance of a plant material: made from the _Sway copy of the parent of Original, with every
   parameter of Original copied onto it (the textures, the vertex colour switch, the normals and the roughness),
   plus Sway = 1 and the height of the mesh. Returns nullptr when there is no sway parent to copy from. */
UMaterialInstanceDynamic* MwMakeSwayMaterial(UMaterialInterface* Original, double BaseZCm, double HeightCm);

/* Runtime step 38 G2e: the same instance made from a parent named by the caller. The groundcover of a mod does not
   use the parent its texture picked (the Pbr one with a generated normal map): it uses M_MW_Grass_Sway of
   tools/ue/grass_material.py, whose normal points up like the ground. */
UMaterialInterface* MwGrassParent();
UMaterialInstanceDynamic* MwMakeSwayMaterialFrom(UMaterialInterface* Original, UMaterialInterface* Parent,
	double BaseZCm, double HeightCm);

/* The plants of a mesh group get their own dynamic instance of their sway material: only the components whose
   references come from a flora_* record are replaced, so a rock that shares the texture of a bush is not touched.
   Returns how many material slots were replaced. Classic and mw.gfx.wind 0 call nothing at all. */
int32 MwRegisterFloraGroup(UInstancedStaticMeshComponent* Group, const TArray<UMaterialInterface*>& Materials);

// The materials that carry the sway of the flora.
int32 MwSwayMaterialCount();

// How many times the wind was written to the materials of the world (G2b: every write is a line in the log).
int32 MwWindWrites();
