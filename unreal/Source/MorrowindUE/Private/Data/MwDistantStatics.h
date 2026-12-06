// Copyright (c) Morrowind Contributors. See LICENSE.

#pragma once

#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Data/MwGlb.h"

/* The statics beyond the ring of loaded cells (runtime step 35 P3c): the models that the cells the streamer does
   not build in full would put on the island, as data only - no UObject, no mesh, no component. The next portion
   draws them as instanced silhouettes in the same haze as the distant land of Data/MwDistantLand.cpp, so all that
   is needed here is one key, one place and one cell per instance. */

// One static the full cells would place: the GLB key of its model, the transform the plan of its cell gives it
// (world UE units, cm) and the cell grid it stands in. The cell travels with it because the material hides a
// silhouette by the cell of the instance, not by the pixel: a building whose ref stands in a loaded cell is never
// drawn as a silhouette, even where it reaches beyond the ring.
struct FMwDistantStaticRef
{
	FString GlbKey;
	FTransform Transform;
	FIntPoint Cell;
};

/* Every STAT/ACTI/DOOR... instance the full cells would place, for all exterior cells of the content: for each
   exterior cell grid of the content (Content.Exteriors, the way Data/MwCellSource.cpp finds a cell; the LAND
   records of Content.Lands are what Data/MwDistantLand.cpp walks for the ground), MwCellDocFromContent(Content,
   Grid, Doc) then MwPlanCell(Doc, {}, {}, &Content), and every instance of Plan.Meshes and Plan.MeshesNoCollision
   - not Plan.MeshesNoShadow, which is the models of lights, and there is nothing to haze there. The key of the
   group is the GLB key and the cell is the grid of the cell. The cells are walked in grid order and the groups of
   a cell in key order, so the list is the same every run. */
TArray<FMwDistantStaticRef> MwDistantStaticRefs(const FMwContent& Content);

// Half the diagonal of the axis aligned box of all section positions of a parsed GLB (the positions are in cm,
// Data/MwGlb.h); 0 for an empty mesh.
float MwGlbRadiusCm(const FMwGlbMesh& Mesh);

// One model and all the places it stands: Transforms and Cells are parallel arrays, one entry per ref kept.
struct FMwDistantStaticGroup
{
	FString GlbKey;
	// The radius of the model itself, at scale 1, in cm; never negative here (an unknown model is dropped).
	float ModelRadiusCm = 0;
	TArray<FTransform> Transforms;
	TArray<FIntPoint> Cells;
};

/* Groups the refs by GlbKey, keeping a ref only when ModelRadiusCm(GlbKey) times the largest absolute scale axis of
   its transform reaches MinRadiusCm: a small model far away is a pixel, and drawing it costs as much as a big one.
   ModelRadiusCm < 0 means the model is unknown (no GLB in the cache, or one that does not parse): its refs are
   dropped. The function asks for the radius once per distinct key and caches the answer. The groups come out sorted
   by GlbKey; inside a group the refs keep the order they came in. */
TArray<FMwDistantStaticGroup> MwSelectDistantStatics(const TArray<FMwDistantStaticRef>& Refs,
	TFunctionRef<float(const FString&)> ModelRadiusCm, float MinRadiusCm);
