#pragma once

#include "CoreMinimal.h"

struct FMwGlbMesh;
struct FMwEsmLand;

/* Runtime step 37 W4 / W4b: the shore foam of the remaster.
   The foam of the Water plugin needs the ground in the water info texture (a landscape) or mesh distance fields
   (W3, W3b: our terrain is a static mesh built at runtime, it has neither). So the foam of the shore is made here:
   a thin band of quads along the line where the LAND grid of a cell crosses the water level, lit by the material
   M_MW_ShoreFoam (tools/ue/shore_foam_material.py), which scrolls a noise pattern along the line.
   The maths part is plain doubles: no engine vector, no transform, no UObject - only the mesh it writes is an
   FMwGlbMesh, so a test can run the iso-line of a slope without a world. */

// One piece of the iso-line height == WaterZ. Its ends are in the local frame of the cell, in UE cm, in the axes
// of the terrain mesh of Data/MwTerrain.cpp: x = the grid x of the LAND record times the step, y = minus the grid y
// times the step (UE y is north, the LAND grid y runs south to north too, but the mesh flips it).
struct FMwFoamSegment
{
    double X0 = 0.0;
    double Y0 = 0.0;
    double X1 = 0.0;
    double Y1 = 0.0;
    // The unit direction from the line towards the water, in the same frame: the side where the land is lower.
    double WaterX = 0.0;
    double WaterY = 0.0;
};

/* The band of foam (W4b): four rows of vertices across it - the water edge, the peak of the foam MwFoamPeakCm
   into the water, the iso-line itself, the land edge - so three quads (MwFoamBandRows) between the rows. The
   vertex colour carries that profile: 0 at the water edge, 1 at the peak, MwFoamLineBand on the line, 0 on the
   land edge. */
constexpr double MwFoamWaterWidthCm = 220.0;   // W4b: the foam spreads into the water (it was 150 cm)
constexpr double MwFoamLandWidthCm = 60.0;
constexpr double MwFoamPeakCm = 40.0;          // the row of the band that is the thickest, measured from the line
constexpr double MwFoamLineBand = 0.6;         // the profile value on the iso-line itself
constexpr double MwFoamLiftCm = 3.0;
constexpr int32 MwFoamBandRows = 3;            // quads across the band; a chain point gets MwFoamBandRows + 1 vertices
constexpr double MwFoamMitreMax = 2.0;         // how far a joint of a chain may reach along its bisector
// UV0.x of a vertex: its world position along the coast in metres (300 cm per unit of UV), so the noise of the
// material lines up across the border of two cells.
constexpr double MwFoamUvCm = 300.0;

// The heights of the LAND record of a cell, in UE cm (MwCoords::UnitsToCm, the same factor Data/MwTerrain.cpp uses).
TArray<double> MwLandHeightsCm(const FMwEsmLand& Land);

/* Marching squares over the square grid of Heights (GridSize x GridSize, row major, in cm) and the level WaterZCm:
   every cell of the grid whose corners straddle the level gives one piece of the iso-line, the crossing points
   interpolated linearly on the edges of the cell. The two ambiguous cases (two opposite corners in) are split by
   the average of the four corners: land at the centre cuts off the two water corners, water at the centre cuts off
   the two land corners. A piece whose gradient is zero (a flat sheet at the level) is left out: it has no water
   side. */
TArray<FMwFoamSegment> MwShoreIsoLines(const TArray<double>& Heights, double StepCm, double WaterZCm);

/* The strip of foam of one cell. The pieces of the iso-line of a cell are joined into chains that share their end
   points (rounded to 1 cm): along a chain the vertices of the band are shared, and at a joint the offset direction
   is the normalised average of the water-side normals of the two pieces (a mitre), its length clamped to
   MwFoamMitreMax. A piece that touches no other piece keeps the old per-segment path. The band is four rows wide:
   0 at the water edge, 1 MwFoamPeakCm into the water, MwFoamLineBand on the line, 0 on the land edge. OriginX /
   OriginY are the world position of the cell origin, only used for the UV. Returns the number of quads written. */
int32 MwBuildShoreFoamMesh(const TArray<FMwFoamSegment>& Segments, double WaterZCm, double OriginX, double OriginY,
    FMwGlbMesh& Out);

// The dynamic material instance of one cell's strip, remembered so the cvars can reach it later.
void MwRegisterShoreFoamMaterial(UMaterialInstanceDynamic* Material);

/* The three knobs of the foam (mw.water.shore_foam, mw.water.foam_breakup, mw.water.foam_sharp): written on every
   foam material instance made so far. Cheap when no number moved; the tick of the weather effects calls it every
   frame. Dead instances are dropped from the list here, so a long flight that loads and unloads cells does not
   carry the list of every cell it ever built. */
void MwApplyShoreFoamParams();
