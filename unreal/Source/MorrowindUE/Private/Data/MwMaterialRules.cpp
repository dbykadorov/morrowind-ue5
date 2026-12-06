#include "Data/MwMaterialRules.h"

// The rules of the remaster materials by texture name (runtime step 33), like MwSkyLook for the sky: a table of
// classes, each named by the substrings of a texture key, checked in order; the first class one of whose substrings
// occurs wins and a key with no match gets the "other" rule.

namespace
{
	// A class of the table: the substrings of the keys that belong to it and its rule.
	struct FMaterialClass
	{
		const TCHAR* Substrings[12];
		int32 Count;
		float NormalStrength;
		float RoughBase;
		float RoughRange;
	};

	// The order matters: metal before stone so that "tx_dwrv_wall" is the metal of a Dwemer wall, not its stone.
	const FMaterialClass Classes[] = {
		{{TEXT("metal"), TEXT("iron"), TEXT("steel"), TEXT("silver"), TEXT("gold"), TEXT("brass"), TEXT("dwrv"),
			TEXT("dwemer"), TEXT("ebony"), TEXT("daedric")}, 10, 0.5f, 0.35f, 0.15f},   // metal
		{{TEXT("tx_b_n_"), TEXT("skin"), TEXT("head"), TEXT("hair")}, 4, 0.3f, 0.6f, 0.1f}, // body
		{{TEXT("cloth"), TEXT("rug"), TEXT("banner"), TEXT("tapestry"), TEXT("robe")}, 5, 0.5f, 0.9f, 0.05f}, // cloth
		{{TEXT("leaf"), TEXT("leaves"), TEXT("grass"), TEXT("bush"), TEXT("flora"), TEXT("fern")}, 6, 0.4f, 0.75f, 0.1f}, // plant
		{{TEXT("wood"), TEXT("bark"), TEXT("plank"), TEXT("crate"), TEXT("barrel"), TEXT("tree")}, 6, 0.8f, 0.7f, 0.2f}, // wood
		{{TEXT("stone"), TEXT("rock"), TEXT("brick"), TEXT("cliff"), TEXT("wall"), TEXT("mh_"), TEXT("vivec"),
			TEXT("velothi"), TEXT("ruin")}, 9, 1.0f, 0.85f, 0.15f} // stone
	};

	// The land: a texture of the ground, named only by the flag, never by a substring of its key.
	const float LandStrength = 0.7f;
	const float LandRoughBase = 0.9f;
	const float LandRoughRange = 0.1f;

	// The rule of a key with no class.
	const FMwMaterialRule OtherRule{0.6f, 0.75f, 0.15f};
}

FMwMaterialRule MwMaterialRuleOf(const FString& TextureKey, bool bTerrain)
{
	if (bTerrain)
	{
		return FMwMaterialRule{LandStrength, LandRoughBase, LandRoughRange};
	}
	const FString Key = TextureKey.ToLower();
	for (const FMaterialClass& Class : Classes)
	{
		for (int32 S = 0; S < Class.Count; ++S)
		{
			if (Key.Contains(Class.Substrings[S]))
			{
				return FMwMaterialRule{Class.NormalStrength, Class.RoughBase, Class.RoughRange};
			}
		}
	}
	return OtherRule;
}

namespace
{
	// The keys that get a parallax (runtime step 34): stone, masonry and pavement. Its own list, with no order, unlike
	// the classes of MwMaterialRuleOf.
	const TCHAR* HeightParallaxSubstrings[] = {
		TEXT("stone"), TEXT("rock"), TEXT("brick"), TEXT("cliff"), TEXT("wall"), TEXT("cobble"), TEXT("pave"),
		TEXT("road"), TEXT("mh_"), TEXT("vivec"), TEXT("velothi"), TEXT("ruin")
	};

	// A key that also names a metal is metal whatever else it names: the wall of a Dwemer structure is metal, so it
	// gets no parallax.
	const TCHAR* HeightMetalSubstrings[] = {
		TEXT("metal"), TEXT("iron"), TEXT("steel"), TEXT("silver"), TEXT("gold"), TEXT("brass"), TEXT("dwrv"),
		TEXT("dwemer"), TEXT("ebony"), TEXT("daedric")
	};

	// The depth of the parallax of a stone surface in cm of the world (M_MW_Opaque_Pom turns it into UV units).
	const float HeightParallaxScale = 3.0f;
}

float MwHeightScaleOf(const FString& TextureKey)
{
	const FString Key = TextureKey.ToLower();
	for (const TCHAR* Metal : HeightMetalSubstrings)
	{
		if (Key.Contains(Metal))
		{
			return 0.0f;
		}
	}
	for (const TCHAR* Sub : HeightParallaxSubstrings)
	{
		if (Key.Contains(Sub))
		{
			return HeightParallaxScale;
		}
	}
	return 0.0f;
}
