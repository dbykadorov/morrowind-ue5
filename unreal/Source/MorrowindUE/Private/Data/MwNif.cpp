#include "Data/MwNif.h"

namespace
{
	const char MwNifHeader[] = "NetImmerse File Format, Version 4.0.0.2\n";
	constexpr uint32 MwNifVersion = 0x4000002;

	// Reads little-endian values; the first read past the end sets Error and every later read returns zeros.
	struct FMwNifReader
	{
		TConstArrayView<uint8> Bytes;
		int64 Pos = 0;
		FString Error;

		bool Ok() const { return Error.IsEmpty(); }

		const uint8* Take(int64 Num)
		{
			if (!Ok() || Num < 0 || Pos + Num > Bytes.Num())
			{
				if (Ok())
				{
					Error = FString::Printf(TEXT("unexpected end at %lld"), Pos);
				}
				return nullptr;
			}
			const uint8* P = Bytes.GetData() + Pos;
			Pos += Num;
			return P;
		}
		void Skip(int64 Num) { Take(Num); }
		template <typename T> T Read()
		{
			T Value{};
			if (const uint8* P = Take(sizeof(T)))
			{
				FMemory::Memcpy(&Value, P, sizeof(T));
			}
			return Value;
		}
		uint8 U8() { return Read<uint8>(); }
		uint16 U16() { return Read<uint16>(); }
		uint32 U32() { return Read<uint32>(); }
		int32 I32() { return Read<int32>(); }
		float F32() { return Read<float>(); }
		bool Bool() { return U32() != 0; }
		int32 Link() { return I32(); }
		FString Str()
		{
			const uint32 Len = U32();
			const uint8* P = Take(Len);
			if (!P)
			{
				return FString();
			}
			// Bytes as Latin-1: names and paths of the game are ASCII.
			FString Out;
			Out.Reserve(Len);
			for (uint32 I = 0; I < Len; ++I)
			{
				Out.AppendChar(static_cast<TCHAR>(P[I]));
			}
			return Out;
		}
		TArray<int32> Links()
		{
			TArray<int32> Out;
			const uint32 Num = U32();
			if (Num > uint32(Bytes.Num()))
			{
				Error = TEXT("bad link count");
				return Out;
			}
			for (uint32 I = 0; I < Num && Ok(); ++I)
			{
				Out.Add(I32());
			}
			return Out;
		}
		void Floats(float* Out, int32 Num)
		{
			for (int32 I = 0; I < Num; ++I)
			{
				Out[I] = F32();
			}
		}
		FVector3f Vec3()
		{
			float V[3];
			Floats(V, 3);
			return FVector3f(V[0], V[1], V[2]);
		}
		void SkipFloats(int64 Num) { Skip(Num * 4); }
	};

	void ReadBoundingVolume(FMwNifReader& R, FMwNifBlock& B, bool bTopLevel)
	{
		const int32 Kind = R.I32();
		if (bTopLevel)
		{
			B.BoundKind = Kind;
		}
		switch (Kind)
		{
		case 0: // sphere: centre, radius
		{
			const FVector3f Center = R.Vec3();
			const float Radius = R.F32();
			if (bTopLevel)
			{
				B.BoundCenter = Center;
				B.BoundRadius = Radius;
			}
			break;
		}
		case 1: // box: centre, axes, extents
		{
			const FVector3f Center = R.Vec3();
			float Axes[9];
			R.Floats(Axes, 9);
			const FVector3f Extents = R.Vec3();
			if (bTopLevel)
			{
				B.BoundCenter = Center;
				FMemory::Memcpy(B.BoundAxes, Axes, sizeof(Axes));
				B.BoundExtents = Extents;
			}
			break;
		}
		case 4: // union of volumes: the children are read past, not kept
		{
			const uint32 Num = R.U32();
			for (uint32 I = 0; I < Num && R.Ok(); ++I)
			{
				ReadBoundingVolume(R, B, false);
			}
			break;
		}
		default:
			R.Error = FString::Printf(TEXT("unknown bounding volume %d"), Kind);
		}
	}

	void ReadObjectNET(FMwNifReader& R, FMwNifBlock& B)
	{
		B.Name = R.Str();
		B.ExtraData = R.Link();
		B.Controller = R.Link();
	}

	void ReadAVObject(FMwNifReader& R, FMwNifBlock& B)
	{
		ReadObjectNET(R, B);
		B.Flags = R.U16();
		B.Translation = R.Vec3();
		R.Floats(B.Rotation, 9);
		B.Scale = R.F32();
		R.SkipFloats(3); // velocity
		B.Properties = R.Links();
		if (R.Bool())
		{
			ReadBoundingVolume(R, B, true);
		}
	}

	void ReadNode(FMwNifReader& R, FMwNifBlock& B)
	{
		ReadAVObject(R, B);
		B.Children = R.Links();
		R.Links(); // effects
	}

	void ReadGeometry(FMwNifReader& R, FMwNifBlock& B)
	{
		ReadAVObject(R, B);
		B.Data = R.Link();
		B.Skin = R.Link();
	}

	// NiGeometryData; the number of vertices for the data that follows.
	int32 ReadGeometryData(FMwNifReader& R, FMwNifBlock& B)
	{
		const int32 NumVertices = R.U16();
		if (R.Bool())
		{
			B.Vertices.SetNum(NumVertices);
			for (FVector3f& V : B.Vertices)
			{
				V = R.Vec3();
			}
		}
		if (R.Bool())
		{
			B.Normals.SetNum(NumVertices);
			for (FVector3f& N : B.Normals)
			{
				N = R.Vec3();
			}
		}
		R.SkipFloats(4); // centre, radius
		if (R.Bool())
		{
			B.Colors.SetNum(NumVertices);
			for (FVector4f& C : B.Colors)
			{
				float V[4];
				R.Floats(V, 4);
				C = FVector4f(V[0], V[1], V[2], V[3]);
			}
		}
		const int32 NumUvSets = R.U16();
		if (R.Bool())
		{
			for (int32 Set = 0; Set < NumUvSets && R.Ok(); ++Set)
			{
				if (Set == 0)
				{
					B.Uvs.SetNum(NumVertices);
					for (FVector2f& Uv : B.Uvs)
					{
						Uv.X = R.F32();
						Uv.Y = R.F32();
					}
				}
				else
				{
					R.SkipFloats(int64(NumVertices) * 2);
				}
			}
		}
		return NumVertices;
	}

	void ReadTriShapeData(FMwNifReader& R, FMwNifBlock& B)
	{
		ReadGeometryData(R, B);
		const int32 NumTriangles = R.U16();
		const uint32 NumPoints = R.U32();
		if (NumTriangles && NumPoints)
		{
			B.Triangles.SetNum(NumTriangles * 3);
			for (uint16& Index : B.Triangles)
			{
				Index = R.U16();
			}
		}
		const int32 NumShared = R.U16();
		for (int32 I = 0; I < NumShared && R.Ok(); ++I)
		{
			R.Skip(int64(R.U16()) * 2);
		}
	}

	// components/nif/data.cpp NiParticlesData: the geometry data of a particle node holds the positions the
	// initial particles sit on (handleParticleInitialState), not a mesh. The vertices move to the particle
	// struct so the mesh builder draws nothing of them.
	void ReadParticlesData(FMwNifReader& R, FMwNifBlock& B, bool bRotating)
	{
		ReadGeometryData(R, B);
		const int32 NumVertices = B.Vertices.Num();
		B.ParticlesData.NumParticles = R.U16();
		B.ParticlesData.Radius = R.F32();
		B.ParticlesData.ActiveCount = R.U16();
		if (R.Bool())
		{
			B.ParticlesData.Sizes.SetNum(NumVertices);
			for (float& Size : B.ParticlesData.Sizes)
			{
				Size = R.F32();
			}
		}
		if (bRotating && R.Bool())
		{
			R.SkipFloats(int64(NumVertices) * 4); // the per particle rotation: unused by OpenMW 0.48
		}
		B.ParticlesData.Vertices = MoveTemp(B.Vertices);
		B.Vertices.Reset();
		B.Normals.Reset();
		B.Colors.Reset();
		B.Uvs.Reset();
	}

	void ReadTimeController(FMwNifReader& R, FMwNifBlock& B)
	{
		B.TimeController.Next = R.Link();
		B.TimeController.Flags = R.U16();
		B.TimeController.Frequency = R.F32();
		B.TimeController.Phase = R.F32();
		B.TimeController.StartTime = R.F32();
		B.TimeController.StopTime = R.F32();
		B.TimeController.Target = R.Link();
	}

	enum EMwKeys { FloatKeys = 0, PosKeys = 1, ColorKeys = 2, RotKeys = 3 };

	// The key types a channel of each kind can hold and the floats one key takes (nifkey.hpp KeyMapT::read):
	// 1 linear, 2 quadratic (value, in tangent, out tangent - a quaternion key has no tangents), 3 TCB (value and
	// three parameters), 5 constant (as linear). 0 marks a type the kind does not have.
	int32 KeySize(int32 Kind, int32 KeyType)
	{
		static const int32 Sizes[4][5] = {
			{2, 4, 5, 0, 2},   // float
			{4, 10, 7, 0, 4},  // position
			{5, 0, 0, 0, 5},   // colour
			{5, 5, 8, 0, 5},   // rotation
		};
		return KeyType >= 1 && KeyType <= 5 ? Sizes[Kind][KeyType - 1] : 0;
	}

	void ReadKeys(FMwNifReader& R, int32 Kind)
	{
		const uint32 NumKeys = R.U32();
		if (!NumKeys)
		{
			return;
		}
		const int32 KeyType = R.I32();
		if (Kind == RotKeys && KeyType == 4)
		{
			R.I32(); // axis order
			for (int32 Axis = 0; Axis < 3 && R.Ok(); ++Axis)
			{
				ReadKeys(R, FloatKeys);
			}
			return;
		}
		const int32 Size = KeySize(Kind, KeyType);
		if (!Size)
		{
			R.Error = FString::Printf(TEXT("unsupported key type %d"), KeyType);
			return;
		}
		R.SkipFloats(int64(NumKeys) * Size);
	}

	// The channels a KF drives are kept, not skipped: the count, the type and every key of the channel.
	void ReadFloatKeys(FMwNifReader& R, FMwNifFloatKeys& Out)
	{
		const uint32 NumKeys = R.U32();
		if (!NumKeys)
		{
			return;
		}
		Out.Type = R.I32();
		if (!KeySize(FloatKeys, Out.Type))
		{
			R.Error = FString::Printf(TEXT("unsupported key type %d"), Out.Type);
			return;
		}
		for (uint32 I = 0; I < NumKeys && R.Ok(); ++I)
		{
			Out.Times.Add(R.F32());
			Out.Values.Add(R.F32());
			if (Out.Type == 2)
			{
				Out.InTangents.Add(R.F32());
				Out.OutTangents.Add(R.F32());
			}
			else if (Out.Type == 3)
			{
				R.SkipFloats(3); // tension, continuity, bias: OpenMW 0.48 reads them and drops them
			}
		}
	}

	void ReadVectorKeys(FMwNifReader& R, FMwNifVectorKeys& Out)
	{
		const uint32 NumKeys = R.U32();
		if (!NumKeys)
		{
			return;
		}
		Out.Type = R.I32();
		if (!KeySize(PosKeys, Out.Type))
		{
			R.Error = FString::Printf(TEXT("unsupported key type %d"), Out.Type);
			return;
		}
		for (uint32 I = 0; I < NumKeys && R.Ok(); ++I)
		{
			Out.Times.Add(R.F32());
			Out.Values.Add(R.Vec3());
			if (Out.Type == 2)
			{
				Out.InTangents.Add(R.Vec3());
				Out.OutTangents.Add(R.Vec3());
			}
			else if (Out.Type == 3)
			{
				R.SkipFloats(3);
			}
		}
	}

	// The rotation keys of a NiKeyframeData: quaternions (w, x, y, z) or, for type 4, the axis order and three
	// float tracks.
	void ReadRotationKeys(FMwNifReader& R, FMwNifRotationKeys& Out)
	{
		const uint32 NumKeys = R.U32();
		if (!NumKeys)
		{
			return;
		}
		Out.Type = R.I32();
		if (Out.Type == 4)
		{
			Out.AxisOrder = R.I32();
			ReadFloatKeys(R, Out.X);
			ReadFloatKeys(R, Out.Y);
			ReadFloatKeys(R, Out.Z);
			return;
		}
		if (!KeySize(RotKeys, Out.Type))
		{
			R.Error = FString::Printf(TEXT("unsupported key type %d"), Out.Type);
			return;
		}
		for (uint32 I = 0; I < NumKeys && R.Ok(); ++I)
		{
			Out.Times.Add(R.F32());
			const float W = R.F32();
			const float X = R.F32();
			const float Y = R.F32();
			const float Z = R.F32();
			Out.Values.Add(FQuat4f(X, Y, Z, W));
			if (Out.Type == 3)
			{
				R.SkipFloats(3);
			}
		}
	}

	bool ReadBlock(FMwNifReader& R, FMwNifBlock& B)
	{
		const FString& T = B.Type;
		if (T == TEXT("NiLODNode") || T == TEXT("NiSwitchNode"))
		{
			// OpenMW 0.48 components/nif/nifnode.cpp: NiSwitchNode = NiNode + the initial index (the switch flags
			// come only from 10.1.0.0, the game's files are 4.0.0.2), NiLODNode adds the LOD centre and one range
			// per child.
			ReadNode(R, B);
			R.U32(); // initialIndex
			if (T == TEXT("NiLODNode"))
			{
				B.LodCenter = R.Vec3();
				const uint32 NumLevels = R.U32();
				for (uint32 I = 0; I < NumLevels && R.Ok(); ++I)
				{
					const float Min = R.F32();
					const float Max = R.F32();
					B.LodRanges.Add(FVector2f(Min, Max));
				}
			}
		}
		else if (T == TEXT("NiCollisionSwitch"))
		{
			// OpenMW 0.48: NiCollisionSwitch is an NiNode with no extra field.
			ReadNode(R, B);
		}
		else if (T == TEXT("NiNode") || T == TEXT("NiBSAnimationNode") || T == TEXT("NiBSParticleNode") ||
			T == TEXT("RootCollisionNode") || T == TEXT("AvoidNode") || T == TEXT("NiBillboardNode"))
		{
			// es3 derives NiBillboardNode from NiNode: the same fields. The walks do not descend into it (the node
			// types io_scene_mw descends into), but its bytes still have to be read to reach the blocks after it.
			ReadNode(R, B);
		}
		else if (T == TEXT("NiTriShape") || T == TEXT("NiRotatingParticles") || T == TEXT("NiAutoNormalParticles"))
		{
			ReadGeometry(R, B);
		}
		else if (T == TEXT("NiTriShapeData"))
		{
			ReadTriShapeData(R, B);
		}
		else if (T == TEXT("NiRotatingParticlesData") || T == TEXT("NiAutoNormalParticlesData"))
		{
			ReadParticlesData(R, B, T == TEXT("NiRotatingParticlesData"));
		}
		else if (T == TEXT("NiSequenceStreamHelper"))
		{
			// The root of a KF: an NiObjectNET and nothing else (es3), the chain of its text keys and of the
			// controllers of its bones hangs on those two links (nifloader.cpp:248 loadKf).
			ReadObjectNET(R, B);
		}
		else if (T == TEXT("NiTexturingProperty"))
		{
			ReadObjectNET(R, B);
			B.Flags = R.U16();
			R.I32(); // apply mode
			const uint32 NumMaps = R.U32();
			for (uint32 I = 0; I < NumMaps && R.Ok(); ++I)
			{
				if (!R.Bool())
				{
					continue;
				}
				const int32 Source = R.Link();
				if (I == 0)
				{
					B.BaseTexture = Source;
				}
				R.I32(); // clamp
				R.I32(); // filter
				R.U32(); // uv set
				R.Skip(2 + 2 + 1 + 1); // ps2 l, k, two bytes
				if (I == 5)
				{
					R.SkipFloats(2 + 4); // bump map: luma scale, offset, 2x2 displacement
				}
			}
		}
		else if (T == TEXT("NiSourceTexture"))
		{
			ReadObjectNET(R, B);
			if (R.U8())
			{
				B.FileName = R.Str();
			}
			else if (R.U8())
			{
				R.Link(); // pixel data
			}
			R.Skip(4 * 3 + 1); // pixel layout, mipmaps, alpha format, static
		}
		else if (T == TEXT("NiMaterialProperty"))
		{
			// components/nif/property.cpp NiMaterialProperty: ambient, diffuse, specular, emissive, glossiness, alpha.
			ReadObjectNET(R, B);
			B.Flags = R.U16();
			R.SkipFloats(3); // ambient
			B.MaterialDiffuse = R.Vec3();
			R.SkipFloats(3); // specular
			B.MaterialEmissive = R.Vec3();
			R.F32(); // glossiness
			B.MaterialAlpha = R.F32();
		}
		else if (T == TEXT("NiAlphaProperty"))
		{
			ReadObjectNET(R, B);
			B.Flags = R.U16();
			B.TestRef = R.U8();
		}
		else if (T == TEXT("NiZBufferProperty") || T == TEXT("NiShadeProperty"))
		{
			// NiProperty and nothing else: the flags.
			ReadObjectNET(R, B);
			B.Flags = R.U16();
		}
		else if (T == TEXT("NiStencilProperty"))
		{
			// OpenMW 0.48 components/nif/property.cpp NiStencilProperty: the flags, then the stencil data.
			ReadObjectNET(R, B);
			B.Flags = R.U16();
			B.StencilEnabled = R.U8();
			R.I32(); // compare function
			R.U32(); // stencil reference
			R.U32(); // stencil mask
			R.I32(); // fail action
			R.I32(); // z fail action
			R.I32(); // z pass action
			B.DrawMode = R.I32();
		}
		else if (T == TEXT("NiDitherProperty") || T == TEXT("NiSpecularProperty"))
		{
			// NiProperty and nothing else: the flags.
			ReadObjectNET(R, B);
			B.Flags = R.U16();
		}
		else if (T == TEXT("NiParticleRotation"))
		{
			// components/nif/controller.cpp NiParticleModifier: the two links, then the rotation. OpenMW 0.48
			// logs the modifier as unused; the fields are kept for the simulation.
			B.ParticleRotation.Next = R.Link(); // next modifier
			B.ParticleRotation.Controller = R.Link(); // controller
			B.ParticleRotation.RandomInitialAxis = R.U8();
			B.ParticleRotation.InitialAxis = R.Vec3();
			B.ParticleRotation.RotationSpeed = R.F32();
		}
		else if (T == TEXT("NiPlanarCollider"))
		{
			// components/nif/controller.cpp NiParticleCollider: the two links, then the plane.
			B.PlanarCollider.Next = R.Link(); // next collider
			B.PlanarCollider.Controller = R.Link(); // controller
			B.PlanarCollider.BounceFactor = R.F32();
			B.PlanarCollider.Extents.X = R.F32();
			B.PlanarCollider.Extents.Y = R.F32();
			B.PlanarCollider.Position = R.Vec3();
			B.PlanarCollider.XVector = R.Vec3();
			B.PlanarCollider.YVector = R.Vec3();
			B.PlanarCollider.PlaneNormal = R.Vec3();
			B.PlanarCollider.PlaneDistance = R.F32();
		}
		else if (T == TEXT("NiPathController"))
		{
			// components_nif_controller.cpp:133 NiPathController: the time controller, the path settings and the
			// two data links; the data blocks themselves are NiPosData / NiFloatData, read by their own type.
			ReadTimeController(R, B);
			R.I32(); // bank direction
			R.F32(); // max bank angle
			R.F32(); // smoothing
			R.U16(); // follow axis
			B.ControllerData = R.Link(); // position data
			R.Link(); // float data
		}
		else if (T == TEXT("NiCamera"))
		{
			// components/nif/niffile.cpp NiCamera: an NiObjectNET and the three clip floats.
			ReadObjectNET(R, B);
			R.SkipFloats(3);
		}
		else if (T == TEXT("NiPixelData"))
		{
			// components/nif/data.cpp NiPixelData of a 4.0.0.2 file: an NiObject (no name, no links), the format,
			// the four colour masks, the bpp, eight bytes of "old fast compare", the palette, the mipmaps and the
			// pixels of one face (the face count comes only with 10.4.0.2). The real files put the palette in four
			// bytes here, so the mipmap table is read after them.
			ReadObjectNET(R, B);
			R.U32(); // format
			R.Skip(16); // colour masks
			R.U32(); // bpp
			R.Skip(8); // old fast compare
			R.Skip(4); // palette (no entries in the game's files)
			const uint32 NumMipmaps = R.U32();
			R.U32(); // bytes per pixel
			R.Skip(int64(NumMipmaps) * 12);
			const uint32 NumPixels = R.U32();
			R.Skip(int64(NumPixels));
		}
		else if (T == TEXT("NiWireframeProperty"))
		{
			// NiProperty and nothing else: the flags of the wireframe.
			ReadObjectNET(R, B);
			B.Flags = R.U16();
		}
		else if (T == TEXT("NiVertexColorProperty"))
		{
			ReadObjectNET(R, B);
			B.Flags = R.U16();
			R.I32();
			R.I32();
		}
		else if (T == TEXT("NiVertWeightsExtraData"))
		{
			// NiExtraData and the weights of the vertices as floats; the skin of the game's files needs none of them.
			R.Link(); // next extra data
			R.U32(); // bytes remaining
			R.SkipFloats(R.U16());
		}
		else if (T == TEXT("NiStringExtraData"))
		{
			B.ExtraData = R.Link(); // next
			R.U32(); // bytes remaining
			B.Name = R.Str(); // the string
		}
		else if (T == TEXT("NiTextKeyExtraData"))
		{
			B.ExtraData = R.Link();
			R.U32();
			const uint32 Num = R.U32();
			for (uint32 I = 0; I < Num && R.Ok(); ++I)
			{
				// The time first and the text after it: Emplace would evaluate its arguments in the order of the
				// compiler, not the order of the file.
				const float Time = R.F32();
				const FString Value = R.Str();
				B.TextKeys.Emplace(Time, Value);
			}
		}
		else if (T == TEXT("NiSkinInstance"))
		{
			B.Data = R.Link();
			B.SkinRoot = R.Link();
			B.Bones = R.Links();
		}
		else if (T == TEXT("NiSkinData"))
		{
			R.Floats(B.Rotation, 9);
			B.Translation = R.Vec3();
			B.Scale = R.F32();
			const uint32 NumBones = R.U32();
			R.Link(); // skin partition
			if (NumBones > uint32(R.Bytes.Num()))
			{
				R.Error = TEXT("bad bone count");
			}
			for (uint32 I = 0; I < NumBones && R.Ok(); ++I)
			{
				FMwNifBoneData& Bone = B.BoneData.AddDefaulted_GetRef();
				R.Floats(Bone.Rotation, 9);
				Bone.Translation = R.Vec3();
				Bone.Scale = R.F32();
				R.SkipFloats(4); // centre, radius
				const int32 NumWeights = R.U16();
				for (int32 W = 0; W < NumWeights && R.Ok(); ++W)
				{
					const uint16 Vertex = R.U16();
					Bone.Weights.Emplace(Vertex, R.F32());
				}
			}
		}
		else if (T == TEXT("NiKeyframeController") || T == TEXT("NiVisController") || T == TEXT("NiAlphaController") ||
			T == TEXT("NiMaterialColorController"))
		{
			ReadTimeController(R, B);
			B.ControllerData = R.Link(); // data
		}
		else if (T == TEXT("NiUVController"))
		{
			ReadTimeController(R, B);
			R.U16();
			R.Link();
		}
		else if (T == TEXT("NiGeomMorpherController"))
		{
			ReadTimeController(R, B);
			R.Link();
			R.U8();
		}
		else if (T == TEXT("NiKeyframeData"))
		{
			ReadRotationKeys(R, B.RotationKeys);
			ReadVectorKeys(R, B.TranslationKeys);
			ReadFloatKeys(R, B.ScaleKeys);
		}
		else if (T == TEXT("NiFloatData"))
		{
			ReadKeys(R, FloatKeys);
		}
		else if (T == TEXT("NiPosData"))
		{
			// NiFloatData with position keys: 4, 10 or 7 floats per key (es3, NiPosData.key_size).
			ReadKeys(R, PosKeys);
		}
		else if (T == TEXT("NiColorData"))
		{
			// The keys a NiParticleColorModifier interpolates over age / lifetime (nifkey.hpp KeyMapT::read of
			// the colour kind: (time, r, g, b, a) per key).
			const uint32 NumKeys = R.U32();
			if (!NumKeys)
			{
				return R.Ok();
			}
			B.ColorKeys.Type = R.I32();
			if (!KeySize(ColorKeys, B.ColorKeys.Type))
			{
				R.Error = FString::Printf(TEXT("unsupported key type %d"), B.ColorKeys.Type);
				return R.Ok();
			}
			for (uint32 I = 0; I < NumKeys && R.Ok(); ++I)
			{
				B.ColorKeys.Times.Add(R.F32());
				const float R0 = R.F32();
				const float G0 = R.F32();
				const float B0 = R.F32();
				const float A0 = R.F32();
				B.ColorKeys.Values.Add(FVector4f(R0, G0, B0, A0));
			}
		}
		else if (T == TEXT("NiUVData"))
		{
			for (int32 I = 0; I < 4 && R.Ok(); ++I)
			{
				ReadKeys(R, FloatKeys);
			}
		}
		else if (T == TEXT("NiVisData"))
		{
			R.Skip(int64(R.U32()) * 5); // (float time, byte visible)
		}
		else if (T == TEXT("NiMorphData"))
		{
			const uint32 NumTargets = R.U32();
			const uint32 NumVertices = R.U32();
			R.U8(); // relative targets
			for (uint32 I = 0; I < NumTargets && R.Ok(); ++I)
			{
				const uint32 NumKeys = R.U32();
				const int32 KeyType = R.I32();
				if (NumKeys)
				{
					const int32 Size = KeySize(FloatKeys, KeyType);
					if (!Size)
					{
						R.Error = FString::Printf(TEXT("unsupported key type %d"), KeyType);
						break;
					}
					R.SkipFloats(int64(NumKeys) * Size);
				}
				R.SkipFloats(int64(NumVertices) * 3);
			}
		}
		else if (T == TEXT("NiParticleSystemController") || T == TEXT("NiBSPArrayController"))
		{
			// es3 derives NiBSPArrayController from NiParticleSystemController and adds no field.
			// components/nif/controller.cpp:32 NiParticleSystemController::read keeps every value of it.
			ReadTimeController(R, B);
			FMwNifParticleSystemController& C = B.ParticleController;
			C.Velocity = R.F32();
			C.VelocityRandom = R.F32();
			C.VerticalDir = R.F32();
			C.VerticalAngle = R.F32();
			C.HorizontalDir = R.F32();
			C.HorizontalAngle = R.F32();
			C.Normal = R.Vec3(); // the initial normal, unused by OpenMW
			{
				float V[4];
				R.Floats(V, 4);
				C.Color = FVector4f(V[0], V[1], V[2], V[3]);
			}
			C.Size = R.F32();
			C.StartTime = R.F32();
			C.StopTime = R.F32();
			C.Reset = R.U8();
			C.EmitRate = R.F32();
			C.Lifetime = R.F32();
			C.LifetimeRandom = R.F32();
			// es3 reads the emit flags as two bytes: use birth rate (OpenMW noAutoAdjust) and spawn on death.
			C.EmitFlags = uint16(R.U8()) | (uint16(R.U8()) << 8);
			C.OffsetRandom = R.Vec3();
			C.Emitter = R.Link();
			R.U16(); // spawn generations
			R.F32(); // spawn percentage
			R.U16(); // spawn multiplier
			R.SkipFloats(2); // spawned speed and direction chaos
			C.NumParticles = R.U16();
			C.ActiveCount = R.U16();
			C.Particles.SetNum(C.NumParticles);
			for (FMwNifParticle& P : C.Particles)
			{
				P.Velocity = R.Vec3();
				R.SkipFloats(3); // unknown
				P.Age = R.F32();
				P.Lifespan = R.F32();
				P.Timestamp = R.F32();
				R.U16(); // unknown
				P.Vertex = R.U16();
			}
			C.EmitterModifier = R.Link();
			C.Modifier = R.Link();
			C.Collider = R.Link();
			C.DynamicBoundingVolume = R.U8();
		}
		else if (T == TEXT("NiParticleGrowFade"))
		{
			// components/nif/controller.cpp NiParticleModifier: the two links, then the grow and the fade time.
			B.GrowFade.Next = R.Link();
			B.GrowFade.Controller = R.Link();
			B.GrowFade.Grow = R.F32();
			B.GrowFade.Fade = R.F32();
		}
		else if (T == TEXT("NiParticleColorModifier"))
		{
			B.ColorModifier.Next = R.Link();
			B.ColorModifier.Controller = R.Link();
			B.ColorModifier.Data = R.Link();
		}
		else if (T == TEXT("NiGravity"))
		{
			// components/nif/controller.cpp NiGravity: force, decay, type (0 wind, 1 point), position, direction.
			B.Gravity.Next = R.Link();
			B.Gravity.Controller = R.Link();
			B.Gravity.Force = R.F32();
			B.Gravity.Decay = R.F32();
			B.Gravity.Type = R.I32();
			B.Gravity.Position = R.Vec3();
			B.Gravity.Direction = R.Vec3();
		}
		else if (T == TEXT("NiTextureEffect"))
		{
			ReadAVObject(R, B);
			R.Skip(int64(R.U32()) * 4); // affected nodes
			R.SkipFloats(9 + 3);
			R.Skip(4 * 4); // filtering, clamping, type, coordinate generation
			R.Link(); // source texture
			R.U8(); // clipping plane enabled
			R.SkipFloats(4);
			R.Skip(2 + 2 + 1 + 1);
		}
		else
		{
			R.Error = FString::Printf(TEXT("unknown block %s"), *T);
		}
		return R.Ok();
	}
}

bool MwParseNif(TConstArrayView<uint8> Bytes, FMwNif& Out, FString& Error)
{
	FMwNifReader R{Bytes};
	const int32 HeaderLen = sizeof(MwNifHeader) - 1;
	const uint8* Header = R.Take(HeaderLen);
	if (!Header || FMemory::Memcmp(Header, MwNifHeader, HeaderLen) != 0 || R.U32() != MwNifVersion)
	{
		Error = TEXT("not a NIF 4.0.0.2");
		return false;
	}
	FMwNif Nif;
	const uint32 NumBlocks = R.U32();
	if (NumBlocks > uint32(Bytes.Num()))
	{
		Error = TEXT("bad block count");
		return false;
	}
	Nif.Blocks.SetNum(NumBlocks);
	for (uint32 I = 0; I < NumBlocks; ++I)
	{
		FMwNifBlock& B = Nif.Blocks[I];
		B.Type = R.Str();
		if (!R.Ok() || !ReadBlock(R, B))
		{
			Error = FString::Printf(TEXT("block %u (%s): %s"), I, *B.Type, *R.Error);
			return false;
		}
	}
	Nif.Roots = R.Links();
	if (!R.Ok())
	{
		Error = FString::Printf(TEXT("roots: %s"), *R.Error);
		return false;
	}
	for (int32& Root : Nif.Roots)
	{
		// As es3: a root that is a child of another block is replaced by that parent.
		for (int32 I = 0; I < Nif.Blocks.Num(); ++I)
		{
			if (Nif.Blocks[I].Children.Contains(Root))
			{
				Root = I;
				break;
			}
		}
	}
	Out = MoveTemp(Nif);
	return true;
}
