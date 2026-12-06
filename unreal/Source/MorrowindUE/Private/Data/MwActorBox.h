#pragma once

#include "CoreMinimal.h"

struct FMwNif;

// The collision box of an actor (runtime step 15), as OpenMW 0.48 builds it from a mesh. The vendored sources
// are vendor/OpenMW-src/bulletnifloader.cpp (components/nifbullet) and vendor/OpenMW-src/actor.cpp
// (apps/openmw/mwphysics); this worktree's vendor/ holds only an empty libs/, so they live in the main checkout.
//
// bulletnifloader.cpp:262-286, findBoundingBox: walked depth first from every root of the file, a node that has
// a bounding volume and whose NiBoundingVolume is a BOX_BV stores
//
//	mShape->mCollisionBox.mExtents = node.bounds.box.extents;
//	mShape->mCollisionBox.mCenter  = node.bounds.box.center;
//
// - the numbers of the NiBoxBV as the file has them. No transform is applied: not the translation or the scale
// of that node, not those of its parents (the getWorldTransform of line 26 is only used for the triangle meshes
// of handleNode), and the three axes the box stores are not used either. A later BOX_BV overwrites what an
// earlier one stored. Still inside the hasBounds test, `if (node.hasBBoxCollision()) return true;` ends the
// whole search: the box it stops with is the last BOX_BV the walk read, which need not be the flagged node's own
// (a flagged node carrying a NiSphereBV stops the walk with the box of an earlier node).
//
// bulletnifloader.cpp:199-213: with such a box the mesh's collision shape is one btBoxShape at that centre and
// nothing else; when no root answers yes the loader builds the shape from the meshes instead, but mCollisionBox
// keeps the last box the search stored, and actor.cpp:26 reads it all the same.
//
// actor.cpp: when the half extents are all zero and the actor is not a NPC they come from the bounds of the
// mesh's collision shape and the box centre moves to (0, 0, half z) (actor.cpp:34-48); the shape is the
// CollisionShapeType setting when the centre has no x and no y offset and the half extents x and y differ by
// less than 2.2, and a rotating box otherwise (actor.cpp:61-88).
//
// What is assumed here: the bit hasBBoxCollision() tests. Its definition is in components/nif/node.hpp, which
// is not vendored - the vendored bulletnifloader.cpp only calls it. Taken as BBoxCollisionFlag below, the
// "has BBox collision" bit of the NiAVObject flags (0x0200 bounding sphere, 0x0400 bounding box are the two
// next to it). Measured over the 51 creature models and the NPC skeletons of Morrowind.esm it changes nothing
// about the box: every one of those models stores exactly one NiBoxBV, on a node whose flags are 0x0002 or
// 0x0004, so the walk never stops and the box it leaves in mCollisionBox is that one box either way. The default
// of CollisionShapeType is not assumed: settings-default.cfg has `actor collision shape type = 0`, Aabb.
// tools/tes3tool/actor_box.py is the Python reference of the same rule and says the same there.
enum class EMwActorCollisionShape : uint8
{
	// A box that does not turn with the actor (btBoxShape, rotationally invariant).
	Aabb,
	// A box that turns with the actor (btBoxShape).
	RotatingBox,
	// A cylinder along z (btCylinderShapeZ), rotationally invariant.
	Cylinder,
};

namespace MwActorBoxRules
{
	// actor.cpp:62: how close the half extents x and y must be for the shape to follow the setting.
	constexpr double XyTolerance = 2.2;
	// settings-default.cfg: "actor collision shape type = 0".
	constexpr EMwActorCollisionShape DefaultShape = EMwActorCollisionShape::Aabb;
	// The NiAVObject flag bulletnifloader.cpp:282 reads as node.hasBBoxCollision(); see the comment above.
	constexpr uint16 BBoxCollisionFlag = 0x0100;
	// How close to the actor's feet the bottom of the box has to sit to count as standing on the ground.
	constexpr double GroundTolerance = 0.1;

	// bulletnifloader.cpp:282: does this node's flags ask for the box to be its collision?
	bool HasBBoxCollision(uint16 Flags);

	// "aabb", "rotating_box", "cylinder": the names tools/tes3tool/actor_box.py writes.
	const TCHAR* ShapeName(EMwActorCollisionShape Shape);
	// The other way round; false for a name none of the three answers to.
	bool ShapeOf(const FString& Name, EMwActorCollisionShape& Out);

	// actor.cpp:61-88: the shape of a box, and whether it turns with the actor.
	EMwActorCollisionShape PickShape(const FVector& Center, const FVector& Half, EMwActorCollisionShape Configured,
		bool& OutInvariant);
}

struct FMwActorBox
{
	// Where the box came from: "nibv" (a node with the BBox collision flag ended the walk), "nibv_unflagged"
	// (no node did: the walk left the last NiBoxBV in mCollisionBox, which actor.cpp still reads),
	// "mesh_bounds" (the fallback of actor.cpp:34-48) or "none" (a zero box: a NPC with no NiBoxBV, or a mesh
	// with no shape to take bounds from).
	FString Source;
	// The node the NiBoxBV hangs on, empty for a box that did not come from one.
	FString Node;
	// Morrowind units and axes, in the space of the shape: the centre and the half sizes of the NiBoxBV, with no
	// node transform applied. The actor's own scale is not in it either (see MwActorBoxScaled).
	FVector Center = FVector::ZeroVector;
	FVector Half = FVector::ZeroVector;
	// The same box in Unreal: cm, and the axes of MwCoords (x, -y, z). A box aligned to the Morrowind axes
	// stays aligned, so only the unit and the sign of y change.
	FVector CenterUe = FVector::ZeroVector;
	FVector HalfUe = FVector::ZeroVector;
	EMwActorCollisionShape Shape = MwActorBoxRules::DefaultShape;
	bool bRotationallyInvariant = false;
	// What the box was built with: the CollisionShapeType setting and Ptr::getClass().isNpc().
	EMwActorCollisionShape ConfiguredShape = MwActorBoxRules::DefaultShape;
	bool bIsNpc = false;
	// What the mesh holds: how many NiBoxBV and NiSphereBV it stores, and whether it has a RootCollisionNode
	// (the shape OpenMW's fallback reads bounds from).
	int32 BoxNodes = 0;
	int32 SphereNodes = 0;
	int32 RootCollisionNodes = 0;
	// Did a node with the BBox collision flag end the walk, or did the box come along as the last NiBoxBV?
	bool bWalkStopped = false;
	// The flags of the node the box hangs on, and where that node hangs: bulletnifloader.cpp uses none of it
	// for the box, it is kept to report what the file looks like.
	int32 NodeFlags = 0;
	FVector NodeTranslation = FVector::ZeroVector;
	double NodeScale = 1.0;
	// The bounds of the drawn shapes (the bind pose), which is what the fallback of this project reads.
	FVector MeshCenter = FVector::ZeroVector;
	FVector MeshHalf = FVector::ZeroVector;
	int32 MeshVertices = 0;

	// The bottom of the box: 0.0 is the ground the actor stands on.
	double BottomZ() const { return Center.Z - FMath::Abs(Half.Z); }
	bool StandsOnTheGround() const { return FMath::Abs(BottomZ()) <= MwActorBoxRules::GroundTolerance; }
};

struct FMwActorBoxOptions
{
	// Ptr::getClass().isNpc(): only an actor that is not a NPC falls back to the bounds of the mesh.
	bool bIsNpc = false;
	// The CollisionShapeType setting.
	EMwActorCollisionShape ConfiguredShape = MwActorBoxRules::DefaultShape;
};

// The box of one NIF: the mesh of a creature (its own skeleton, runtime step 13) or the skeleton of a NPC.
// A NIF with no box and no shape is not an error: the box is then zero, as it is in OpenMW.
void MwActorBoxOf(const FMwNif& Nif, const FMwActorBoxOptions& Options, FMwActorBox& Out);

// The box of a scaled actor: actor.cpp updateScale multiplies the half extents and the box offset by the actor
// scale (the reference XSCL, and for a NPC the race scale of the rendering only), component by component.
FMwActorBox MwActorBoxScaled(const FMwActorBox& Box, const FVector& Scale);
