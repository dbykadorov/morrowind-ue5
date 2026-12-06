#include "Data/MwGlb.h"
#include "Data/MwCoords.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	// Array element as an object, or null when it is missing or not an object.
	TSharedPtr<FJsonObject> ObjectAt(const TArray<TSharedPtr<FJsonValue>>& Array, int32 Index)
	{
		const TSharedPtr<FJsonObject>* Obj = nullptr;
		if (Array.IsValidIndex(Index) && Array[Index].IsValid() && Array[Index]->TryGetObject(Obj) && Obj && Obj->IsValid())
		{
			return *Obj;
		}
		return nullptr;
	}

	struct FGlbDoc
	{
		TSharedPtr<FJsonObject> Json;
		const uint8* Bin = nullptr;
		int64 BinSize = 0;

		// Accessor as floats, Components per element; normalized integers become 0..1.
		bool Read(int32 Index, int32 Components, TArray<float>& Out) const
		{
			const TArray<TSharedPtr<FJsonValue>>* Accessors = nullptr;
			const TArray<TSharedPtr<FJsonValue>>* Views = nullptr;
			if (!Json->TryGetArrayField(TEXT("accessors"), Accessors) || !Json->TryGetArrayField(TEXT("bufferViews"), Views))
			{
				return false;
			}
			const TSharedPtr<FJsonObject> Acc = ObjectAt(*Accessors, Index);
			int32 ViewIndex = 0, Count = 0, Type = 0;
			if (!Acc.IsValid() || !Acc->TryGetNumberField(TEXT("bufferView"), ViewIndex)
				|| !Acc->TryGetNumberField(TEXT("count"), Count) || !Acc->TryGetNumberField(TEXT("componentType"), Type))
			{
				return false;
			}
			const TSharedPtr<FJsonObject> View = ObjectAt(*Views, ViewIndex);
			if (!View.IsValid())
			{
				return false;
			}
			bool bNorm = false;
			Acc->TryGetBoolField(TEXT("normalized"), bNorm);
			int64 ViewOffset = 0, AccOffset = 0;
			View->TryGetNumberField(TEXT("byteOffset"), ViewOffset);
			Acc->TryGetNumberField(TEXT("byteOffset"), AccOffset);
			const int64 Offset = ViewOffset + AccOffset;
			const int32 Size = (Type == 5126 || Type == 5125) ? 4 : (Type == 5123 || Type == 5122) ? 2 : 1;
			int32 Stride = Size * Components;
			View->TryGetNumberField(TEXT("byteStride"), Stride);
			if (Count <= 0 || Stride < Size * Components || Offset < 0 || Offset + int64(Stride) * (Count - 1) + Size * Components > BinSize
				|| int64(Count) * Components > MAX_int32)
			{
				return false;
			}
			Out.SetNumUninitialized(Count * Components);
			for (int32 I = 0; I < Count; ++I)
			{
				const uint8* P = Bin + Offset + int64(Stride) * I;
				for (int32 C = 0; C < Components; ++C)
				{
					float V;
					switch (Type)
					{
					case 5126: FMemory::Memcpy(&V, P + C * 4, 4); break;
					case 5125: { uint32 U; FMemory::Memcpy(&U, P + C * 4, 4); V = float(U); break; }
					case 5123: { uint16 U; FMemory::Memcpy(&U, P + C * 2, 2); V = bNorm ? U / 65535.f : float(U); break; }
					case 5121: V = bNorm ? P[C] / 255.f : float(P[C]); break;
					default: return false;
					}
					Out[I * Components + C] = V;
				}
			}
			return true;
		}
	};

	bool Attribute(const FGlbDoc& Glb, const TSharedPtr<FJsonObject>& Attributes, const TCHAR* Name, int32 Components, TArray<float>& Out)
	{
		int32 Index;
		return Attributes->TryGetNumberField(Name, Index) && Glb.Read(Index, Components, Out);
	}
}

bool MwParseGlb(TConstArrayView<uint8> Bytes, FMwGlbMesh& Out, FString& Error)
{
	if (Bytes.Num() < 28 || FMemory::Memcmp(Bytes.GetData(), "glTF", 4) != 0)
	{
		Error = TEXT("not a GLB file");
		return false;
	}
	uint32 JsonLen;
	FMemory::Memcpy(&JsonLen, Bytes.GetData() + 12, 4);
	const int64 BinChunk = 20 + int64(JsonLen);
	if (BinChunk + 8 > Bytes.Num())
	{
		Error = TEXT("GLB is truncated");
		return false;
	}
	FGlbDoc Glb;
	const FUTF8ToTCHAR Text(reinterpret_cast<const ANSICHAR*>(Bytes.GetData() + 20), JsonLen);
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(FString::ConstructFromPtrSize(Text.Get(), Text.Length())), Glb.Json) || !Glb.Json.IsValid())
	{
		Error = TEXT("GLB JSON chunk is not valid");
		return false;
	}
	uint32 BinLen;
	FMemory::Memcpy(&BinLen, Bytes.GetData() + BinChunk, 4);
	Glb.Bin = Bytes.GetData() + BinChunk + 8;
	Glb.BinSize = FMath::Min<int64>(BinLen, Bytes.Num() - BinChunk - 8);

	const TArray<TSharedPtr<FJsonValue>>* Materials = nullptr;
	Glb.Json->TryGetArrayField(TEXT("materials"), Materials);
	const TArray<TSharedPtr<FJsonValue>>* Meshes = nullptr;
	if (!Glb.Json->TryGetArrayField(TEXT("meshes"), Meshes) || Meshes->Num() == 0)
	{
		Error = TEXT("GLB has no mesh");
		return false;
	}
	const TSharedPtr<FJsonObject> Mesh = ObjectAt(*Meshes, 0);
	const TArray<TSharedPtr<FJsonValue>>* Primitives = nullptr;
	if (!Mesh.IsValid() || !Mesh->TryGetArrayField(TEXT("primitives"), Primitives))
	{
		Error = TEXT("GLB mesh has no primitives");
		return false;
	}
	FMwGlbMesh Result;
	for (int32 PrimIndex = 0; PrimIndex < Primitives->Num(); ++PrimIndex)
	{
		const TSharedPtr<FJsonObject> Prim = ObjectAt(*Primitives, PrimIndex);
		const TSharedPtr<FJsonObject>* AttributesPtr = nullptr;
		if (!Prim.IsValid() || !Prim->TryGetObjectField(TEXT("attributes"), AttributesPtr) || !AttributesPtr || !AttributesPtr->IsValid())
		{
			Error = TEXT("GLB primitive is malformed or has no attributes");
			return false;
		}
		const TSharedPtr<FJsonObject>& A = *AttributesPtr;
		TArray<float> P, N, T, C, I;
		int32 IndicesAccessor;
		if (!Attribute(Glb, A, TEXT("POSITION"), 3, P) || !Prim->TryGetNumberField(TEXT("indices"), IndicesAccessor) || !Glb.Read(IndicesAccessor, 1, I))
		{
			Error = TEXT("GLB primitive without readable positions or indices");
			return false;
		}
		const int32 Count = P.Num() / 3;
		const bool bN = Attribute(Glb, A, TEXT("NORMAL"), 3, N) && N.Num() == Count * 3;
		const bool bT = Attribute(Glb, A, TEXT("TEXCOORD_0"), 2, T) && T.Num() == Count * 2;
		const bool bC = Attribute(Glb, A, TEXT("COLOR_0"), 4, C) && C.Num() == Count * 4;

		FMwGlbSection& S = Result.Sections.AddDefaulted_GetRef();
		int32 MatIndex = INDEX_NONE;
		FString MatName;
		S.Slot = FName(TEXT("none"));
		if (Materials && Prim->TryGetNumberField(TEXT("material"), MatIndex))
		{
			const TSharedPtr<FJsonObject> Mat = ObjectAt(*Materials, MatIndex);
			if (Mat.IsValid() && Mat->TryGetStringField(TEXT("name"), MatName))
			{
				S.Slot = FName(MatName);
			}
		}
		S.Positions.SetNumUninitialized(Count);
		S.UVs.SetNumZeroed(Count);
		S.Colors.Init(FVector4f(1, 1, 1, 1), Count);
		if (bN)
		{
			S.Normals.SetNumUninitialized(Count);
		}
		for (int32 V = 0; V < Count; ++V)
		{
			S.Positions[V] = MwCoords::GlbToUe(FVector3f(P[V * 3], P[V * 3 + 1], P[V * 3 + 2]));
			if (bN)
			{
				S.Normals[V] = MwCoords::GlbDirToUe(FVector3f(N[V * 3], N[V * 3 + 1], N[V * 3 + 2]));
			}
			if (bT)
			{
				S.UVs[V] = FVector2f(T[V * 2], T[V * 2 + 1]);
			}
			if (bC)
			{
				S.Colors[V] = FVector4f(C[V * 4], C[V * 4 + 1], C[V * 4 + 2], C[V * 4 + 3]);
			}
		}
		S.Indices.Reserve(I.Num());
		for (float Index : I)
		{
			if (Index < 0 || Index >= Count)
			{
				Error = TEXT("GLB index out of range");
				return false;
			}
			S.Indices.Add(uint32(Index));
		}
	}
	Out = MoveTemp(Result);
	return true;
}
