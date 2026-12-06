// Copyright (c) Morrowind Contributors. See LICENSE.

#pragma once

#include "CoreMinimal.h"

class UInstancedStaticMeshComponent;
class UMaterialInterface;
struct FMwContent;

/* Runtime step 38 G2d: the groundcover of the remaster comes from a mod, not from our own meshes - the owner chose
   Remiros' Groundcover (runtime step 38, design 6). OpenMW 0.48 reads such a plugin as `groundcover=` in openmw.cfg:
   its references are plants that are drawn as instances of the mesh of the reference, without collision, without
   shadow and faded away at a distance. The same rule is used here: config/mods.cfg gets a `groundcover=` line,
   scripts/game.py passes those plugins to the game as -MWGroundcover=, and every reference of a cell whose record
   comes from such a plugin goes to a group of its own (Data/MwCellPlan.h, MeshesGroundcover) instead of the
   colliding groups. A classic run never gets a groundcover plugin, so it has no grass at all.

   The sway of the grass is the sway of the trees (World/MwWind.cpp): the _Sway copies of the plant parents, with the
   wind of MPC_MW_Wind and the height of the tuft, plus the distance fade of the same copies (tools/ue/sway_material.py).

   Runtime step 38 G2e: the tufts were almost black. The reason is the normals of the meshes themselves - tools/ue/
   grass_normals.py reads the NIFs of the mod and prints them: the vertex normals of a tuft point down (the Z of
   rem_bc_grass_01.nif is -1.00..-0.56). A single sided blade with a normal into the ground gets NdotL 0 from the sun,
   so only the ambient of Lumen lights it. The grass now uses one parent of its own, M_MW_Grass_Sway
   (tools/ue/grass_material.py): the masked sway parent, the two sided foliage shading model where the engine has it,
   and a normal that is 0.2 of the plane of the blade and 0.8 of the up of the ground. It is not the Pbr parent the
   generated normal map of a grass texture would have chosen (cause c: PBR on a blade of grass only makes it darker).
   mw.grass.up_mix sets the mix, 0.8 by default. */

// Whether a file of the load order is one of the groundcover plugins of -MWGroundcover=. Pure, so the content
// loader and a test can both ask it.
bool MwGroundcoverPlugin(const FString& FilePathOrName);

/* Is this reference of a cell groundcover? A STAT record defined by a groundcover plugin, or a model that lives in
   the grass folder of such a plugin (meshes/grass/...). Pure: a test can call it with any strings. */
bool MwIsGroundcoverRef(const FString& RecordType, const FString& ModelPath, const FString& BaseId, const FMwContent* Content);

// The distance in cm at which the grass is gone (mw.grass.distance, 6500 by default since runtime step 38 G2i;
// 0 turns the grass off).
float MwGrassDistanceCm();

/* Runtime step 38 G2i: write the cvar into every grass material and every grass component registered so far.
   Returns the number of materials touched. */
int32 MwApplyGrassDistance();

// Whether the grass casts a shadow (mw.grass.shadows, 0 by default - the price was measured in step 20).
bool MwGrassShadows();

/* Runtime step 38 G2e: the share of the up of the ground in the normal of a blade (mw.grass.up_mix, 0.8 by default,
   clamped to 0..1). The vertex normals of the tufts of Remiros' Groundcover point down, so without this the sun
   above the island lights nothing of them and the grass is black. */
float MwGrassUpMix();

/* The material of one grass group: the sway copy of the material of the cell, with the height of the tuft and the
   fade distance of this run. Returns the number of slots replaced; 0 when the material has no sway copy. */
int32 MwRegisterGrassGroup(UInstancedStaticMeshComponent* Group, const TArray<UMaterialInterface*>& Materials);

// How many grass groups and how many grass instances the cells of this run have built.
int32 MwGrassGroups();
int32 MwGrassInstances();
