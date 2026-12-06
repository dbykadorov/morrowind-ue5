#pragma once

#include "CoreMinimal.h"

// Material descriptions of the cache and the rules of tools/tes3tool/materials.py and textures.py.
enum class EMwAlpha : uint8
{
	Opaque,
	Mask,
	Blend,
};

struct FMwTextureInfo
{
	double Opaque = 1.0;
	double Clear = 0.0;
	double Partial = 0.0;
};

struct FMwSlotDesc
{
	FString Alpha;
	FString Texture;
	bool bVertexColors = false;
	// NiStencilProperty with drawMode 3: both faces of the shape are drawn.
	bool bTwoSided = false;
};

// "textures\Tx_BC_Bark_02.tga" -> "tx_bc_bark_02"; sub-folders are kept.
FString MwTextureKey(const FString& Name);
EMwAlpha MwAlphaMode(const FString& Alpha, const FMwTextureInfo& Info);
const TCHAR* MwAlphaName(EMwAlpha Mode);
// "MI_<texture key, / -> __>_<mode>" and "_vc" with vertex colours.
FString MwInstanceKey(const FString& TextureKey, EMwAlpha Mode, bool bVertexColors);
// Out is written only on success; a malformed document returns false with Error set.
bool MwParseSlots(const FString& Json, TMap<FName, FMwSlotDesc>& Out, FString& Error);
bool MwParseTextureInfo(const FString& Json, FMwTextureInfo& Out, FString& Error);
