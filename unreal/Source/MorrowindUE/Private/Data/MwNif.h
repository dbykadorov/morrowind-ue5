#pragma once

#include "CoreMinimal.h"

// A NIF of Morrowind (NetImmerse 4.0.0.2), read as the es3 library of the Blender add-on io_scene_mw reads it
// (runtime step 8). Blocks carry no size: every block type of the game's files is read field by field; only the
// fields the mesh needs are kept. Links are block indices, -1 for none.
struct FMwNifBoneData
{
	float Rotation[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
	FVector3f Translation = FVector3f::ZeroVector;
	float Scale = 1.f;
	TArray<TPair<uint16, float>> Weights;
};

// The keys of one channel of a NiKeyframeData (OpenMW's KeyMapT, components/nif/nifkey.hpp). Type is the key
// type of the file: 1 linear, 2 quadratic (the tangents come with it), 3 TCB (its tension, continuity and bias
// are read past: OpenMW 0.48 does not interpolate them), 4 XYZ (the rotation keys only: three float tracks),
// 5 constant. Times are increasing; a quadratic channel keeps the in and the out tangent of every key.
struct FMwNifFloatKeys
{
	int32 Type = 0;
	TArray<float> Times;
	TArray<float> Values;
	TArray<float> InTangents;
	TArray<float> OutTangents;
};

struct FMwNifVectorKeys
{
	int32 Type = 0;
	TArray<float> Times;
	TArray<FVector3f> Values;
	TArray<FVector3f> InTangents;
	TArray<FVector3f> OutTangents;
};

struct FMwNifRotationKeys
{
	int32 Type = 0;
	// The axis order of the XYZ keys (NiKeyframeData::AxisOrder: 0 XYZ, 1 XZY, 2 YZX, 3 YXZ, 4 ZXY, 5 ZYX,
	// 6 XYX, 7 YZY, 8 ZXZ); the three float tracks of those keys.
	int32 AxisOrder = 0;
	TArray<float> Times;
	// The file stores (w, x, y, z); kept as a quaternion.
	TArray<FQuat4f> Values;
	FMwNifFloatKeys X;
	FMwNifFloatKeys Y;
	FMwNifFloatKeys Z;
};

// NiTimeController and its time (components/nif/controller.cpp:20 Controller::read). The extrapolation of the
// keys is in the flags: flags & 6, 0 cycle, 2 reverse, 4 constant (components/nif/base.hpp).
struct FMwNifTimeController
{
	int32 Next = -1;
	uint16 Flags = 0;
	float Frequency = 1.f;
	float Phase = 0.f;
	float StartTime = 0.f;
	float StopTime = 0.f;
	int32 Target = -1;
};

// The keys of a NiColorData channel (components/nif/data.cpp NiColorData, nifkey.hpp KeyMapT::read of the
// colour kind: (time, r, g, b, a) per key). ParticleColorAffector interpolates them over age / lifetime.
struct FMwNifColorKeys
{
	int32 Type = 0;
	TArray<float> Times;
	TArray<FVector4f> Values;
};

// One particle of the initial state of a particle system (components/nif/controller.cpp
// NiParticleSystemController::read: velocity, an unknown vector, lifetime, lifespan, timestamp, an unknown
// short, vertex). OpenMW's handleParticleInitialState turns these into the particles the system starts with.
struct FMwNifParticle
{
	FVector3f Velocity = FVector3f::ZeroVector;
	// The age the file stores for the particle.
	float Age = 0.f;
	// The total life of the particle.
	float Lifespan = 0.f;
	float Timestamp = 0.f;
	int32 Vertex = 0;
};

// NiParticleSystemController and its es3 child NiBSPArrayController (components/nif/controller.cpp:32). es3
// reads the emit flags as two bytes: the first is the "use birth rate" flag OpenMW calls noAutoAdjust, the
// second the "spawn on death" flag. The unknown 16 bytes after the emitter link are not kept.
struct FMwNifParticleSystemController
{
	float Velocity = 0.f;
	float VelocityRandom = 0.f;
	float VerticalDir = 0.f;
	float VerticalAngle = 0.f;
	float HorizontalDir = 0.f;
	float HorizontalAngle = 0.f;
	FVector3f Normal = FVector3f::ZeroVector;
	FVector4f Color = FVector4f(1.f, 1.f, 1.f, 1.f);
	float Size = 1.f;
	float StartTime = 0.f;
	float StopTime = 0.f;
	uint8 Reset = 0;
	float EmitRate = 0.f;
	float Lifetime = 0.f;
	float LifetimeRandom = 0.f;
	uint8 EmitFlags = 0;
	FVector3f OffsetRandom = FVector3f::ZeroVector;
	int32 Emitter = -1;
	// es3 reads three modifier links: the emitter modifier, the particle modifier and the collider.
	int32 EmitterModifier = -1;
	int32 NumParticles = 0;
	int32 ActiveCount = 0;
	TArray<FMwNifParticle> Particles;
	int32 Modifier = -1; // the head of the affector chain
	int32 Collider = -1; // the head of the collider chain
	uint8 DynamicBoundingVolume = 0;
};

// NiParticlesData (components/nif/data.cpp NiParticlesData): the geometry data of the particle node is not
// drawn, it holds the positions the initial particles sit on. Vertices are kept here so the mesh builder
// never sees them.
struct FMwNifParticlesData
{
	int32 NumParticles = 0;
	float Radius = 0.f;
	int32 ActiveCount = 0;
	TArray<float> Sizes;
	TArray<FVector3f> Vertices;
};

// NiGravity (components/nif/controller.cpp NiGravity): type 0 is wind, 1 a point (NifOsg::GravityAffector).
struct FMwNifGravity
{
	int32 Next = -1;
	int32 Controller = -1;
	float Force = 0.f;
	float Decay = 0.f;
	int32 Type = 0;
	FVector3f Position = FVector3f::ZeroVector;
	FVector3f Direction = FVector3f::ZeroVector;
};

// NiParticleGrowFade: the grow and the fade time of the size (NifOsg::GrowFadeAffector).
struct FMwNifGrowFade
{
	int32 Next = -1;
	int32 Controller = -1;
	float Grow = 0.f;
	float Fade = 0.f;
};

// NiParticleColorModifier: the NiColorData it points at carries the keys.
struct FMwNifColorModifier
{
	int32 Next = -1;
	int32 Controller = -1;
	int32 Data = -1;
};

// NiParticleRotation (components/nif/controller.cpp NiParticleModifier): unused by OpenMW, kept as read.
struct FMwNifParticleRotation
{
	int32 Next = -1;
	int32 Controller = -1;
	uint8 RandomInitialAxis = 0;
	FVector3f InitialAxis = FVector3f::ZeroVector;
	float RotationSpeed = 0.f;
};

// NiPlanarCollider (components/nif/controller.cpp NiPlanarCollider): NifOsg::PlanarCollider bounces a particle
// that crosses the plane inside the extents.
struct FMwNifPlanarCollider
{
	int32 Next = -1;
	int32 Controller = -1;
	float BounceFactor = 0.f;
	FVector2f Extents = FVector2f::ZeroVector;
	FVector3f Position = FVector3f::ZeroVector;
	FVector3f XVector = FVector3f::ZeroVector;
	FVector3f YVector = FVector3f::ZeroVector;
	FVector3f PlaneNormal = FVector3f::ZeroVector;
	float PlaneDistance = 0.f;
};

struct FMwNifBlock
{
	FString Type;
	FString Name;
	int32 ExtraData = -1;
	int32 Controller = -1;
	// NiAVObject (and NiProperty: Flags).
	uint16 Flags = 0;
	FVector3f Translation = FVector3f::ZeroVector;
	// Row-major as stored.
	float Rotation[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
	float Scale = 1.f;
	TArray<int32> Properties;
	// NiNode.
	TArray<int32> Children;
	// NiLODNode (NiSwitchNode): the LOD centre and one range per child (X = min, Y = max).
	FVector3f LodCenter = FVector3f::ZeroVector;
	TArray<FVector2f> LodRanges;
	// NiStencilProperty: the stencil data; drawMode 3 draws both faces of the shape.
	uint8 StencilEnabled = 0;
	int32 DrawMode = 0;
	// NiGeometry: its data; NiSkinInstance: its NiSkinData.
	int32 Data = -1;
	int32 Skin = -1;
	// NiGeometryData (the first UV set only).
	TArray<FVector3f> Vertices;
	TArray<FVector3f> Normals;
	TArray<FVector4f> Colors;
	TArray<FVector2f> Uvs;
	// NiTriShapeData: 3 per triangle.
	TArray<uint16> Triangles;
	// NiTexturingProperty: the source of the base texture map.
	int32 BaseTexture = -1;
	// NiSourceTexture with an external file.
	FString FileName;
	// NiAlphaProperty.
	uint8 TestRef = 0;
	// NiMaterialProperty: the colour the file gives the geometry. OpenMW 0.48 nifloader.cpp reads ambient, diffuse,
	// specular, emissive, glossiness and alpha; only the three the particles of portion 4b need are kept.
	FVector3f MaterialDiffuse = FVector3f::OneVector;
	FVector3f MaterialEmissive = FVector3f::ZeroVector;
	float MaterialAlpha = 1.f;
	// NiSkinInstance.
	int32 SkinRoot = -1;
	TArray<int32> Bones;
	// NiSkinData: the skin transform and per bone data.
	TArray<FMwNifBoneData> BoneData;
	// A time controller: its time and the data it drives (NiKeyframeController and its NiKeyframeData, runtime
	// step 17; the other controllers keep their time too).
	FMwNifTimeController TimeController;
	int32 ControllerData = -1;
	// NiKeyframeData: the keys of the channels, as the file stores them.
	FMwNifRotationKeys RotationKeys;
	FMwNifVectorKeys TranslationKeys;
	FMwNifFloatKeys ScaleKeys;
	// NiTextKeyExtraData: (time, text) in the order of the file, the text as the file wrote it.
	TArray<TPair<float, FString>> TextKeys;
	// NiAVObject: the bounding volume the file stores, -1 when it stores none. Kind 0 is a NiSphereBV (its
	// centre and radius), 1 a NiBoxBV (its centre, its axes and its half sizes), 4 a NiUnionBV - the union's
	// children are read past but not kept, no Morrowind mesh uses one.
	int32 BoundKind = -1;
	FVector3f BoundCenter = FVector3f::ZeroVector;
	// Row-major, as stored.
	float BoundAxes[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
	FVector3f BoundExtents = FVector3f::ZeroVector;
	float BoundRadius = 0.f;
	// Particle blocks: the controller of a NiBSParticleNode, the data of a particle node, and the modifiers
	// and colliders the controller chains up (Data/MwParticleSim.h simulates them).
	FMwNifParticleSystemController ParticleController;
	FMwNifParticlesData ParticlesData;
	FMwNifGravity Gravity;
	FMwNifGrowFade GrowFade;
	FMwNifColorModifier ColorModifier;
	FMwNifParticleRotation ParticleRotation;
	FMwNifPlanarCollider PlanarCollider;
	FMwNifColorKeys ColorKeys;
};

struct FMwNif
{
	TArray<FMwNifBlock> Blocks;
	TArray<int32> Roots;
};

bool MwParseNif(TConstArrayView<uint8> Bytes, FMwNif& Out, FString& Error);
