#pragma once

#include "CoreMinimal.h"

// The look of a surface of the remaster by its texture (runtime step 33): the strength of the built normal map and the
// roughness.
struct FMwMaterialRule
{
	float NormalStrength = 0.6f;
	float RoughBase = 0.75f;
	float RoughRange = 0.15f;
	// The specular of the remaster parents; the classic parents have 0.2.
	float Specular = 0.35f;
};

// TextureKey is a lower case key like "tx_bc_bark_02" or "a/b"; the match is case insensitive anyway.
// bTerrain: a land texture; it always gets the "land" class.
FMwMaterialRule MwMaterialRuleOf(const FString& TextureKey, bool bTerrain);

// The depth of the parallax of a surface of the remaster by its texture key (runtime step 34), in cm of the world: 3 for stone, masonry
// and pavement, 0 (no parallax) for everything else.
float MwHeightScaleOf(const FString& TextureKey);
