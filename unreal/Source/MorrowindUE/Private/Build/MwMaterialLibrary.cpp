#include "Build/MwMaterialLibrary.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

namespace
{
	UMaterialInterface* LoadMaterial(const TCHAR* Name)
	{
		return LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/World/Materials/%s.%s"), Name, Name));
	}
}

bool FMwMaterialLibrary::Initialize(FString& Error)
{
	Parents[uint8(EMwAlpha::Opaque)] = LoadMaterial(TEXT("M_MW_Opaque"));
	Parents[uint8(EMwAlpha::Mask)] = LoadMaterial(TEXT("M_MW_Masked"));
	Parents[uint8(EMwAlpha::Blend)] = LoadMaterial(TEXT("M_MW_Translucent"));
	NeutralMaterial = LoadMaterial(TEXT("M_Neutral"));
	PbrParents[uint8(EMwAlpha::Opaque)] = LoadMaterial(TEXT("M_MW_Opaque_Pbr"));
	PbrParents[uint8(EMwAlpha::Mask)] = LoadMaterial(TEXT("M_MW_Masked_Pbr"));
	PomParent = LoadMaterial(TEXT("M_MW_Opaque_Pom"));
	for (const TObjectPtr<UMaterialInterface>& Parent : Parents)
	{
		if (!Parent)
		{
			Error = TEXT("parent materials not found in /Game/World/Materials");
			return false;
		}
	}
	if (!NeutralMaterial)
	{
		Error = TEXT("M_Neutral not found in /Game/World/Materials");
		return false;
	}
	return true;
}

UMaterialInstanceDynamic* FMwMaterialLibrary::FindOrCreate(const FString& InstanceKey, EMwAlpha Mode, bool bVertexColors, UTexture2D* Texture)
{
	if (TObjectPtr<UMaterialInstanceDynamic>* Found = Instances.Find(InstanceKey))
	{
		return *Found;
	}
	UMaterialInterface* Parent = Parents[uint8(Mode)];
	if (!Parent)
	{
		return nullptr;
	}
	// Several libraries can live in one process (tests, PIE): the instance key alone may already be taken.
	const FName Name = MakeUniqueObjectName(GetTransientPackage(), UMaterialInstanceDynamic::StaticClass(), FName(*InstanceKey));
	UMaterialInstanceDynamic* Instance = UMaterialInstanceDynamic::Create(Parent, GetTransientPackage(), Name);
	Instance->SetTextureParameterValue(TEXT("BaseTexture"), Texture);
	Instance->SetScalarParameterValue(TEXT("UseVertexColor"), bVertexColors ? 1.f : 0.f);
	Instances.Add(InstanceKey, Instance);
	return Instance;
}

UMaterialInstanceDynamic* FMwMaterialLibrary::FindOrCreatePbr(const FString& InstanceKey, EMwAlpha Mode, bool bVertexColors,
	UTexture2D* Texture, UTexture2D* Normal, const FMwMaterialRule& Rule, UTexture2D* Height, float HeightScale, float HeightVSign)
{
	if (TObjectPtr<UMaterialInstanceDynamic>* Found = Instances.Find(InstanceKey))
	{
		return *Found;
	}
	if (!HasPbr(Mode) || !Normal)
	{
		return nullptr;
	}
	// A stone, masonry or pavement surface of the remaster with a height map (runtime step 34) is drawn by the
	// parallax parent; everything else by the parents of runtime step 33.
	const bool bPom = Height && HeightScale > 0.f && Mode == EMwAlpha::Opaque && PomParent;
	const FName Name = MakeUniqueObjectName(GetTransientPackage(), UMaterialInstanceDynamic::StaticClass(), FName(*InstanceKey));
	UMaterialInstanceDynamic* Instance = UMaterialInstanceDynamic::Create(bPom ? PomParent : PbrParents[uint8(Mode)], GetTransientPackage(), Name);
	Instance->SetTextureParameterValue(TEXT("BaseTexture"), Texture);
	Instance->SetScalarParameterValue(TEXT("UseVertexColor"), bVertexColors ? 1.f : 0.f);
	Instance->SetTextureParameterValue(TEXT("NormalTexture"), Normal);
	Instance->SetScalarParameterValue(TEXT("NormalStrength"), Rule.NormalStrength);
	Instance->SetScalarParameterValue(TEXT("RoughBase"), Rule.RoughBase);
	Instance->SetScalarParameterValue(TEXT("RoughRange"), Rule.RoughRange);
	Instance->SetScalarParameterValue(TEXT("Specular"), Rule.Specular);
	if (bPom)
	{
		Instance->SetTextureParameterValue(TEXT("HeightTexture"), Height);
		Instance->SetScalarParameterValue(TEXT("HeightScale"), HeightScale);
		Instance->SetScalarParameterValue(TEXT("VSign"), HeightVSign);
	}
	Instances.Add(InstanceKey, Instance);
	return Instance;
}

int32 FMwMaterialLibrary::NumPbr() const
{
	int32 Count = 0;
	for (const TPair<FString, TObjectPtr<UMaterialInstanceDynamic>>& Pair : Instances)
	{
		const UMaterialInterface* Parent = Pair.Value ? Pair.Value->Parent.Get() : nullptr;
		Count += Parent && (Parent == PbrParents[0] || Parent == PbrParents[1] || Parent == PomParent) ? 1 : 0;
	}
	return Count;
}

int32 FMwMaterialLibrary::NumPom() const
{
	int32 Count = 0;
	for (const TPair<FString, TObjectPtr<UMaterialInstanceDynamic>>& Pair : Instances)
	{
		const UMaterialInterface* Parent = Pair.Value ? Pair.Value->Parent.Get() : nullptr;
		Count += Parent && Parent == PomParent ? 1 : 0;
	}
	return Count;
}

void FMwMaterialLibrary::Retain(const TSet<FString>& Keys)
{
	for (auto It = Instances.CreateIterator(); It; ++It)
	{
		if (!Keys.Contains(It.Key()))
		{
			It.RemoveCurrent();
		}
	}
}

void FMwMaterialLibrary::Drop(const FString& InstanceKey)
{
	Instances.Remove(InstanceKey);
}

void FMwMaterialLibrary::AddReferencedObjects(FReferenceCollector& Collector)
{
	for (TObjectPtr<UMaterialInterface>& Parent : Parents)
	{
		Collector.AddReferencedObject(Parent);
	}
	for (TObjectPtr<UMaterialInterface>& Parent : PbrParents)
	{
		Collector.AddReferencedObject(Parent);
	}
	Collector.AddReferencedObject(PomParent);
	Collector.AddReferencedObject(NeutralMaterial);
	Collector.AddReferencedObjects(Instances);
}
