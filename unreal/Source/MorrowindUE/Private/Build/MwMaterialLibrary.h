#pragma once

#include "CoreMinimal.h"
#include "Data/MwMaterialDesc.h"
#include "Data/MwMaterialRules.h"
#include "UObject/GCObject.h"

class UMaterialInterface;
class UMaterialInstanceDynamic;
class UTexture2D;

// The parent materials of /Game/World/Materials and one dynamic instance per instance key.
class FMwMaterialLibrary : public FGCObject
{
public:
	bool Initialize(FString& Error);
	UMaterialInterface* Neutral() const { return NeutralMaterial; }
	// nullptr when the parent of the mode is not loaded; the caller falls back to Neutral().
	UMaterialInstanceDynamic* FindOrCreate(const FString& InstanceKey, EMwAlpha Mode, bool bVertexColors, UTexture2D* Texture);
	// The remaster surface of runtime step 33: the parent M_MW_Opaque_Pbr or M_MW_Masked_Pbr with the normal map and the
	// rule. nullptr for Blend or when that parent is not loaded; the caller then uses the classic instance.
	// Height and HeightScale > 0 (runtime step 34): an opaque surface is drawn by the parallax parent M_MW_Opaque_Pom
	// instead of M_MW_Opaque_Pbr; the caller gives such an instance its own key.
	UMaterialInstanceDynamic* FindOrCreatePbr(const FString& InstanceKey, EMwAlpha Mode, bool bVertexColors, UTexture2D* Texture,
		UTexture2D* Normal, const FMwMaterialRule& Rule, UTexture2D* Height = nullptr, float HeightScale = 0.f, float HeightVSign = 1.f);
	bool HasPbr(EMwAlpha Mode) const { return Mode != EMwAlpha::Blend && PbrParents[uint8(Mode)] != nullptr; }
	int32 NumInstances() const { return Instances.Num(); }
	// The instances of the remaster parents, the parallax one included (runtime steps 33 and 34).
	int32 NumPbr() const;
	// The instances of the parallax parent M_MW_Opaque_Pom (runtime step 34).
	int32 NumPom() const;
	// Keeps only the instances with these keys.
	void Retain(const TSet<FString>& Keys);
	// The instances this library holds, for the orphan report of runtime step 39 S4b.
	void CollectHeld(TSet<UObject*>& Out) const
	{
		for (const TPair<FString, TObjectPtr<UMaterialInstanceDynamic>>& Pair : Instances)
		{
			Out.Add(Pair.Value);
		}
	}
	// One instance the cells no longer draw with: out of the library, so the collector takes it and the render
	// resource it owns (runtime step 19, portion 6).
	void Drop(const FString& InstanceKey);

	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override { return TEXT("FMwMaterialLibrary"); }

private:
	TObjectPtr<UMaterialInterface> Parents[3] = {};
	// Opaque and Mask only; optional: a build without them runs the classic materials.
	TObjectPtr<UMaterialInterface> PbrParents[2] = {};
	// The parallax parent of the remaster (runtime step 34); optional like PbrParents: without it nothing has parallax.
	TObjectPtr<UMaterialInterface> PomParent = nullptr;
	TObjectPtr<UMaterialInterface> NeutralMaterial = nullptr;
	TMap<FString, TObjectPtr<UMaterialInstanceDynamic>> Instances;
};
