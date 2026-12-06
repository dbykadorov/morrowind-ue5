#include "Data/MwMaterialRules.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

// The rules of the remaster materials by texture name: the class a key falls into gives the strength of its built
// normal map and its roughness. The classes are checked in order and the first one whose substring occurs in the key
// wins; a key with no class gets "other"; a land texture always gets "land".

namespace
{
	// The rule of a key against the strength, the rough base and the rough range of its class.
	void CheckRule(FAutomationTestBase& T, const FString& What, const FString& Key, bool bTerrain, double Strength,
		double RoughBase, double RoughRange)
	{
		const FMwMaterialRule Rule = MwMaterialRuleOf(Key, bTerrain);
		T.TestEqual(What + TEXT(" normal strength"), static_cast<double>(Rule.NormalStrength), Strength, 1e-6);
		T.TestEqual(What + TEXT(" rough base"), static_cast<double>(Rule.RoughBase), RoughBase, 1e-6);
		T.TestEqual(What + TEXT(" rough range"), static_cast<double>(Rule.RoughRange), RoughRange, 1e-6);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwMaterialRulesTest, "MorrowindUE.Data.MaterialRules", MW_TEST_FLAGS)

bool FMwMaterialRulesTest::RunTest(const FString&)
{
	// The classes by their substrings, in the order of the table.
	CheckRule(*this, TEXT("tx_metal_strip_01"), TEXT("tx_metal_strip_01"), false, 0.5, 0.35, 0.15);
	CheckRule(*this, TEXT("TX_IRON_X upper case"), TEXT("TX_IRON_X"), false, 0.5, 0.35, 0.15);
	// The body has no metal in its name: "tx_b_n_dark elf_m_head" is skin, not the steel of an elven helm.
	CheckRule(*this, TEXT("tx_b_n_dark elf_m_head"), TEXT("tx_b_n_dark elf_m_head"), false, 0.3, 0.6, 0.1);
	CheckRule(*this, TEXT("tx_wood_brown"), TEXT("tx_wood_brown"), false, 0.8, 0.7, 0.2);
	CheckRule(*this, TEXT("tx_bc_bark_02"), TEXT("tx_bc_bark_02"), false, 0.8, 0.7, 0.2);
	CheckRule(*this, TEXT("tx_mh_wall_01"), TEXT("tx_mh_wall_01"), false, 1.0, 0.85, 0.15);
	CheckRule(*this, TEXT("tx_cloth_red"), TEXT("tx_cloth_red"), false, 0.5, 0.9, 0.05);
	CheckRule(*this, TEXT("tx_leaves_02"), TEXT("tx_leaves_02"), false, 0.4, 0.75, 0.1);
	// "rope" is not "robe": a key with no class keeps the default rule.
	CheckRule(*this, TEXT("tx_rope"), TEXT("tx_rope"), false, 0.6, 0.75, 0.15);
	// The order: metal comes before stone, so a Dwemer wall is metal, not stone.
	CheckRule(*this, TEXT("tx_dwrv_wall"), TEXT("tx_dwrv_wall"), false, 0.5, 0.35, 0.15);
	// A land texture is land whatever its name, before every other class.
	CheckRule(*this, TEXT("tx_stone_01 as land"), TEXT("tx_stone_01"), true, 0.7, 0.9, 0.1);
	CheckRule(*this, TEXT("empty key"), TEXT(""), false, 0.6, 0.75, 0.15);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwHeightScaleTest, "MorrowindUE.Data.HeightScale", MW_TEST_FLAGS)

bool FMwHeightScaleTest::RunTest(const FString&)
{
	// The parallax of runtime step 34: stone, masonry and pavement get a height map of 3.0, everything else none.
	// The match is case insensitive and its own list, with no order; a key that also names a metal is metal.
	auto Check = [](FAutomationTestBase& Test, const FString& Key, double Want)
	{
		Test.TestEqual(FString::Printf(TEXT("the height scale of %s"), *Key), static_cast<double>(MwHeightScaleOf(Key)), Want, 1e-6);
	};
	Check(*this, TEXT("tx_cobblestone_01"), 3.0);
	Check(*this, TEXT("TX_BM_COBBLESTONE_01"), 3.0);
	Check(*this, TEXT("tx_ac_rock_01"), 3.0);
	Check(*this, TEXT("tx_hlaalu_wall"), 3.0);
	Check(*this, TEXT("tx_ashlands_road_01"), 3.0);
	Check(*this, TEXT("tx_dwrv_wall"), 0.0);
	Check(*this, TEXT("tx_wood_brown"), 0.0);
	Check(*this, TEXT("tx_bc_grass"), 0.0);
	Check(*this, TEXT(""), 0.0);
	return true;
}
