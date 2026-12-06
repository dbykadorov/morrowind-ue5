/* The model of the item grid (UI/MwUiItemGrid.h): the icon path of a record, the categories and the order of
   OpenMW's SortFilterItemModel, the 42x42 column-major layout of its ItemView, and the two moves of a stack
   between the player and an opened container. All of it runs without a viewport: the model is plain data, and
   the world state is a subsystem the test drives on a game instance of its own.

   The records come from tests/fixtures/runtime/items.json, the fixture of tests/runtime_fixtures.py that
   Tests/MwWorldStateTest.cpp and Tests/MwItemsTest.cpp read the same way. */
#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Data/MwEsmParse.h"
#include "Data/MwItems.h"
#include "Data/MwTooltip.h"
#include "Dom/JsonValue.h"
#include "Engine/GameInstance.h"
#include "Misc/AutomationTest.h"
#include "Tests/MwTestUtil.h"
#include "UI/MwUiItemGrid.h"
#include "UI/MwUiWindowCommands.h"
#include "World/MwWorldState.h"

namespace MwGridTest
{
	// The content of the fixture: the same maps MwLoadContent fills for the game.
	void LoadFixtureContent(FMwContent& Content)
	{
		const TSharedPtr<FJsonObject> Json = MwTest::LoadJson(TEXT("items.json"));
		if (!Json.IsValid())
		{
			return;
		}
		auto Records = [&Json](const TCHAR* Field) -> const TArray<TSharedPtr<FJsonValue>>*
		{
			static const TArray<TSharedPtr<FJsonValue>> None;
			const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
			return Json->TryGetArrayField(Field, Values) ? Values : &None;
		};
		for (const TSharedPtr<FJsonValue>& Value : *Records(TEXT("items")))
		{
			const TSharedPtr<FJsonObject> Obj = Value->AsObject();
			FMwEsmRecord Rec;
			// The item records of the fixture keep their own four character code: MISC, WEAP, BOOK, ALCH, LIGH.
			Rec.Type = Obj->GetStringField(TEXT("record"));
			Rec.Data = MwTest::HexToBytes(Obj->GetStringField(TEXT("hex")));
			FMwEsmItem Item;
			if (MwEsmItemOf(Rec, Item))
			{
				Content.Items.Add(Item.Id.ToLower(), Item);
				// MwLeveled::FItemStore names an item by the Objects map, not by Items: without this a line of a
				// container that rolls an item is not known to the store and adds nothing.
				FMwContentObject Object;
				Object.Type = Item.Record;
				Object.Model = Item.Model;
				Content.Objects.Add(Item.Id.ToLower(), Object);
			}
		}
		for (const TSharedPtr<FJsonValue>& Value : *Records(TEXT("clothing")))
		{
			FMwEsmRecord Rec;
			Rec.Type = TEXT("CLOT");
			Rec.Data = MwTest::HexToBytes(Value->AsObject()->GetStringField(TEXT("hex")));
			const FMwEsmWearable Wearable = MwEsmClothingOf(Rec);
			Content.Wearables.Add(Wearable.Id.ToLower(), Wearable);
			FMwContentObject Object;
			Object.Type = TEXT("CLOT");
			Object.Model = Wearable.Model;
			Content.Objects.Add(Wearable.Id.ToLower(), Object);
		}
		for (const TSharedPtr<FJsonValue>& Value : *Records(TEXT("armor")))
		{
			FMwEsmRecord Rec;
			Rec.Type = TEXT("ARMO");
			Rec.Data = MwTest::HexToBytes(Value->AsObject()->GetStringField(TEXT("hex")));
			const FMwEsmWearable Wearable = MwEsmArmorOf(Rec);
			Content.Wearables.Add(Wearable.Id.ToLower(), Wearable);
			FMwContentObject Object;
			Object.Type = TEXT("ARMO");
			Object.Model = Wearable.Model;
			Content.Objects.Add(Wearable.Id.ToLower(), Object);
		}
		for (const TSharedPtr<FJsonValue>& Value : *Records(TEXT("containers")))
		{
			FMwEsmRecord Rec;
			Rec.Type = TEXT("CONT");
			Rec.Data = MwTest::HexToBytes(Value->AsObject()->GetStringField(TEXT("hex")));
			const FMwEsmContainer Container = MwEsmContainerOf(Rec);
			Content.Containers.Add(Container.Id.ToLower(), Container);
		}
		// The leveled lists the NPCO lines of a container name: without them the barrel of the fixture would
		// roll its cups as the list itself, the way Data/MwLeveled.h does for a list the store does not have.
		for (const TSharedPtr<FJsonValue>& Value : *Records(TEXT("lists")))
		{
			FMwEsmRecord Rec;
			Rec.Type = TEXT("LEVI");
			Rec.Data = MwTest::HexToBytes(Value->AsObject()->GetStringField(TEXT("hex")));
			const FMwEsmLeveledItem List = MwEsmLeveledItemOf(Rec);
			Content.LeveledItems.Add(List.Id.ToLower(), List);
		}
	}

	FString IdsOf(const TArray<MwItemGrid::FCell>& Cells)
	{
		TArray<FString> Ids;
		for (const MwItemGrid::FCell& Cell : Cells)
		{
			Ids.Add(Cell.Id);
		}
		return FString::Join(Ids, TEXT(","));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwUiItemGridTest, "MorrowindUE.UI.ItemGrid", MW_TEST_FLAGS)

bool FMwUiItemGridTest::RunTest(const FString&)
{
	// ------------------------------------------------------------------ the icon path of a record

	// ESM::Record::calculateIconPath: "icons\" and the ITEX field, all lower cased. Morrowind.esm names the
	// file with its extension, as the fixture does.
	TestEqual(TEXT("the icon of a record"), MwItemGrid::IconPath(TEXT("m\\Tx_Gold_001.tga")),
		FString(TEXT("icons/m/tx_gold_001.tga")));
	TestEqual(TEXT("a lower case name stays"), MwItemGrid::IconPath(TEXT("i\\l\\iron_longsword.tga")),
		FString(TEXT("icons/i/l/iron_longsword.tga")));
	TestEqual(TEXT("no icon is no path"), MwItemGrid::IconPath(FString()), FString());

	// ------------------------------------------------------------------ the categories and the order

	// getTypeOrder of sortfilteritemmodel.cpp.
	TestEqual(TEXT("weapon first"), MwItemGrid::TypeOrder(TEXT("WEAP")), 0);
	TestEqual(TEXT("armour second"), MwItemGrid::TypeOrder(TEXT("ARMO")), 1);
	TestEqual(TEXT("clothing third"), MwItemGrid::TypeOrder(TEXT("CLOT")), 2);
	TestEqual(TEXT("probe last"), MwItemGrid::TypeOrder(TEXT("PROB")), 11);
	// The switch of filterAccepts, and the numbers of sortfilteritemmodel.hpp.
	TestEqual(TEXT("weapon"), MwItemGrid::CategoryOf(TEXT("WEAP"), false), static_cast<uint32>(MwItemGrid::Weapon));
	TestEqual(TEXT("armour is apparel"), MwItemGrid::CategoryOf(TEXT("ARMO"), false),
		static_cast<uint32>(MwItemGrid::Apparel));
	TestEqual(TEXT("clothing is apparel"), MwItemGrid::CategoryOf(TEXT("CLOT"), false),
		static_cast<uint32>(MwItemGrid::Apparel));
	TestEqual(TEXT("potion is magic"), MwItemGrid::CategoryOf(TEXT("ALCH"), false),
		static_cast<uint32>(MwItemGrid::Magic));
	TestEqual(TEXT("ingredient is magic"), MwItemGrid::CategoryOf(TEXT("INGR"), false),
		static_cast<uint32>(MwItemGrid::Magic));
	TestEqual(TEXT("cup is misc"), MwItemGrid::CategoryOf(TEXT("MISC"), false), static_cast<uint32>(MwItemGrid::Misc));
	TestEqual(TEXT("book is misc"), MwItemGrid::CategoryOf(TEXT("BOOK"), false), static_cast<uint32>(MwItemGrid::Misc));
	TestEqual(TEXT("light is misc"), MwItemGrid::CategoryOf(TEXT("LIGH"), false), static_cast<uint32>(MwItemGrid::Misc));
	// "if (item.mFlags & ItemStack::Flag_Enchanted) category |= Category_Magic;"
	TestEqual(TEXT("an enchanted weapon is magic too"), MwItemGrid::CategoryOf(TEXT("WEAP"), true),
		static_cast<uint32>(MwItemGrid::Weapon | MwItemGrid::Magic));
	TestEqual(TEXT("All has every bit"), static_cast<uint32>(MwItemGrid::All), 255u);

	// ------------------------------------------------------------------ the layout of ItemView

	// "int rows = maxHeight/42; rows = std::max(rows, 1);" and the y += 42 / x += 42 of the layout.
	TestEqual(TEXT("336 px is eight rows"), MwItemGrid::RowsFor(336.0f), 8);
	TestEqual(TEXT("a short view is one row"), MwItemGrid::RowsFor(10.0f), 1);
	TestEqual(TEXT("the first cell"), MwItemGrid::CellPosition(0, 8), FIntPoint(0, 0));
	TestEqual(TEXT("the eighth cell is still the first column"), MwItemGrid::CellPosition(7, 8), FIntPoint(0, 7));
	TestEqual(TEXT("the ninth cell starts the second column"), MwItemGrid::CellPosition(8, 8), FIntPoint(1, 0));
	TestEqual(TEXT("the tenth cell"), MwItemGrid::CellPosition(9, 8), FIntPoint(1, 1));
	TestEqual(TEXT("nine cells need two columns"), MwItemGrid::ColumnsFor(9, 8), 2);
	TestEqual(TEXT("no cells need none"), MwItemGrid::ColumnsFor(0, 8), 0);

	// ------------------------------------------------------------------ the model over the fixture

	FMwContent Content;
	MwGridTest::LoadFixtureContent(Content);
	if (!TestTrue(TEXT("the fixture has items"), Content.Items.Num() > 0))
	{
		return false;
	}

	TArray<MwItemGrid::FStack> Stacks;
	const TCHAR* Wanted[] =
	{
		TEXT("ex_ebony_dagger_of_fire"),	// WEAP, enchanted: Weapon and Magic
		TEXT("ex_iron_longsword"),		// WEAP
		TEXT("ex_iron_boots"),			// ARMO
		TEXT("ex_cloth_shirt"),			// CLOT
		TEXT("ex_ring_keley"),			// CLOT
		TEXT("ex_potion_cure_common"),	// ALCH
		TEXT("ex_book_lor_01_02_01"),	// BOOK, enchanted
		TEXT("ex_light_c_01"),			// LIGH
		TEXT("ex_misc_wood_cup"),		// MISC
	};
	for (const TCHAR* Id : Wanted)
	{
		MwItemGrid::FStack Stack;
		Stack.Id = Id;
		Stack.Count = 2;
		Stacks.Add(Stack);
	}
	// A stack of an id the records do not have is not drawn, and an empty stack is not one.
	MwItemGrid::FStack Unknown;
	Unknown.Id = TEXT("ex_no_such_item");
	Unknown.Count = 3;
	Stacks.Add(Unknown);
	MwItemGrid::FStack Empty;
	Empty.Id = TEXT("ex_misc_wood_cup");
	Empty.Count = 0;
	Stacks.Add(Empty);

	const MwTooltip::FSettings Settings = MwTooltip::DefaultSettings();
	const TArray<MwItemGrid::FCell> All = MwItemGrid::Build(Stacks, Content, MwItemGrid::All, Settings);
	if (!TestEqual(TEXT("the unknown and the empty stack are not cells"), All.Num(), 9))
	{
		AddError(FString::Printf(TEXT("the cells were: %s"), *MwGridTest::IdsOf(All)));
		return false;
	}
	// The order of Compare: the record type first, then the name. The names of the fixture are the FNAMs, so
	// "Ebony Dagger of Fire" comes before "Iron Longsword" inside the weapons and "Common Shirt" before
	// "Engraved Ring of Healing" inside the clothing.
	TestEqual(TEXT("the order of the cells"), MwGridTest::IdsOf(All),
		FString(TEXT("ex_ebony_dagger_of_fire,ex_iron_longsword,ex_iron_boots,ex_cloth_shirt,")
			TEXT("ex_ring_keley,ex_potion_cure_common,ex_book_lor_01_02_01,ex_light_c_01,ex_misc_wood_cup")));

	// The keys of the order, read from the records.
	TestEqual(TEXT("the count of a stack"), All[8].Count, 2);
	TestEqual(TEXT("the name of a cell"), All[0].Name, FString(TEXT("Ebony Dagger of Fire")));
	TestEqual(TEXT("the icon of a cell"), All[1].Icon, FString(TEXT("i\\l\\iron_longsword.tga")));
	TestEqual(TEXT("the weight of a cell"), All[1].Weight, 5.0);
	TestEqual(TEXT("the value of a cell"), All[1].Value, 100);
	TestEqual(TEXT("a sword has a condition"), All[1].Health, 200);
	TestEqual(TEXT("a cup has none"), All[8].Health, -1);
	TestEqual(TEXT("a candle keeps its time"), All[7].UsageTime, 600);
	TestEqual(TEXT("an enchanted dagger is enchanted"), All[0].bEnchanted, true);
	TestEqual(TEXT("a plain sword is not"), All[1].bEnchanted, false);
	// The tooltip of the cell: the lines of Data/MwTooltip.h, the same the label under the crosshair shows. The
	// fixture has no GMST records, so the prefixes are still the #{sName} tokens of the tooltip.
	TestTrue(TEXT("the tooltip of a sword has its condition"),
		All[1].ToolTip.Contains(TEXT("sCondition")) && All[1].ToolTip.Contains(TEXT("200/200")));
	TestTrue(TEXT("the tooltip of a candle has its weight"), All[7].ToolTip.Contains(TEXT("sWeight")));

	// The tabs of the inventory window.
	const TArray<MwItemGrid::FCell> Weapons = MwItemGrid::Build(Stacks, Content, MwItemGrid::Weapon, Settings);
	TestEqual(TEXT("two weapons"), MwGridTest::IdsOf(Weapons),
		FString(TEXT("ex_ebony_dagger_of_fire,ex_iron_longsword")));
	const TArray<MwItemGrid::FCell> Apparel = MwItemGrid::Build(Stacks, Content, MwItemGrid::Apparel, Settings);
	TestEqual(TEXT("three pieces of apparel"), MwGridTest::IdsOf(Apparel),
		FString(TEXT("ex_iron_boots,ex_cloth_shirt,ex_ring_keley")));
	const TArray<MwItemGrid::FCell> Magic = MwItemGrid::Build(Stacks, Content, MwItemGrid::Magic, Settings);
	// The potion by its own type, the enchanted dagger and the enchanted book by the flag of the item.
	TestEqual(TEXT("the magic tab"), MwGridTest::IdsOf(Magic),
		FString(TEXT("ex_ebony_dagger_of_fire,ex_potion_cure_common,ex_book_lor_01_02_01")));
	const TArray<MwItemGrid::FCell> Misc = MwItemGrid::Build(Stacks, Content, MwItemGrid::Misc, Settings);
	TestEqual(TEXT("the misc tab"), MwGridTest::IdsOf(Misc),
		FString(TEXT("ex_book_lor_01_02_01,ex_light_c_01,ex_misc_wood_cup")));

	// ------------------------------------------------------------------ moving stacks

	// The two windows move the whole stack (spec 3.3): MwItemGrid::TakeStack and PutStack over the state of
	// the world, which is the one place the changes live.
	UGameInstance* Instance = NewObject<UGameInstance>(GetTransientPackage());
	UMwWorldState* State = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	if (!TestNotNull(TEXT("the world state"), State))
	{
		return false;
	}
	State->Clear();
	const FString CellKey = TEXT("-2,-9");
	const uint32 BarrelRef = 0x0002a333;
	const MwItems::FContents* Rolled = State->OpenContainer(CellKey, BarrelRef, TEXT("ex_barrel_ring"), Content);
	if (!TestNotNull(TEXT("the barrel of the fixture is opened"), Rolled))
	{
		return false;
	}
	// What the barrel holds before anything moves: the ring and the two cups the leveled list of its NPCO line
	// rolled, the contents tests/fixtures/runtime/items.json expects for this reference.
	if (TestEqual(TEXT("the barrel starts with two stacks"), Rolled->Items.Num(), 2))
	{
		TestEqual(TEXT("the ring of the barrel"), Rolled->Items[0].Id, FString(TEXT("ex_ring_keley")));
		TestEqual(TEXT("the cups of the barrel"), Rolled->Items[1].Id, FString(TEXT("ex_misc_wood_cup")));
		TestEqual(TEXT("two cups"), Rolled->Items[1].Count, 2);
	}
	TestTrue(TEXT("give the player two cups"), State->Give(TEXT("ex_misc_wood_cup"), 2));
	TestTrue(TEXT("put the stack in the barrel"),
		MwItemGrid::PutStack(*State, CellKey, BarrelRef, TEXT("ex_misc_wood_cup")));
	TestEqual(TEXT("the player has none left"), State->Count(TEXT("ex_misc_wood_cup")), 0);
	if (const MwItems::FContents* Contents = State->ContainerContents(CellKey, BarrelRef))
	{
		// The stack joined the one the barrel already had: a ContainerStore stacks by id.
		TestEqual(TEXT("the barrel still has two stacks"), Contents->Items.Num(), 2);
		for (const MwLeveled::FInventoryEntry& Entry : Contents->Items)
		{
			if (Entry.Id == TEXT("ex_misc_wood_cup"))
			{
				TestEqual(TEXT("four cups in the barrel"), Entry.Count, 4);
			}
		}
	}
	TestTrue(TEXT("take the stack back"),
		MwItemGrid::TakeStack(*State, CellKey, BarrelRef, TEXT("ex_misc_wood_cup")));
	TestEqual(TEXT("the player has the four cups again"), State->Count(TEXT("ex_misc_wood_cup")), 4);
	if (const MwItems::FContents* Contents = State->ContainerContents(CellKey, BarrelRef))
	{
		TestEqual(TEXT("only the ring is left in the barrel"), Contents->Items.Num(), 1);
	}
	// A click on a stack the store does not have moves nothing.
	TestFalse(TEXT("nothing to take"),
		MwItemGrid::TakeStack(*State, CellKey, BarrelRef, TEXT("ex_iron_longsword")));
	TestFalse(TEXT("nothing to put"),
		MwItemGrid::PutStack(*State, CellKey, BarrelRef, TEXT("ex_iron_longsword")));
	// "Take all" of the container window: every stack of the barrel to the player, the barrel empty.
	TestTrue(TEXT("give the player a shirt"), State->Give(TEXT("ex_cloth_shirt"), 1));
	TestTrue(TEXT("put the shirt in"), State->Put(CellKey, BarrelRef, TEXT("ex_cloth_shirt"), 1));
	TestEqual(TEXT("the player has no shirt left"), State->Count(TEXT("ex_cloth_shirt")), 0);
	TestTrue(TEXT("take all"), State->TakeAllFrom(CellKey, BarrelRef));
	TestEqual(TEXT("the player carries the shirt again"), State->Count(TEXT("ex_cloth_shirt")), 1);
	TestEqual(TEXT("and the ring of the barrel"), State->Count(TEXT("ex_ring_keley")), 1);
	if (const MwItems::FContents* Contents = State->ContainerContents(CellKey, BarrelRef))
	{
		TestEqual(TEXT("the barrel is empty"), Contents->Items.Num(), 0);
	}
	// An empty store makes an empty grid.
	const TArray<MwItemGrid::FCell> None = MwItemGrid::Build(TArray<MwItemGrid::FStack>(), Content,
		MwItemGrid::All, Settings);
	TestEqual(TEXT("no stacks, no cells"), None.Num(), 0);

	// ------------------------------------------------------------------ the reference of mw.container

	// The ref= of the command: the cell key of MwLeveled::CellKey and the FRMR number after the last colon. The
	// cell key may be written with ';' because the comma separates the commands of -ExecCmds.
	FString Cell;
	uint32 RefNum = 0;
	TestTrue(TEXT("the barrel of character creation"), MwUiParseContainerRef(TEXT("-2,-9:172851"), Cell, RefNum));
	TestEqual(TEXT("its cell"), Cell, FString(TEXT("-2,-9")));
	TestEqual(TEXT("its reference"), static_cast<int32>(RefNum), 172851);
	TestTrue(TEXT("the same with a semicolon"), MwUiParseContainerRef(TEXT("-2;-9:172851"), Cell, RefNum));
	TestEqual(TEXT("still the cell of the barrel"), Cell, FString(TEXT("-2,-9")));
	TestTrue(TEXT("the name of an interior, which holds a comma"),
		MwUiParseContainerRef(TEXT("Seyda Neen, Foyada Manor:4096"), Cell, RefNum));
	TestEqual(TEXT("the name is the key"), Cell, FString(TEXT("Seyda Neen, Foyada Manor")));
	TestFalse(TEXT("no colon, no reference"), MwUiParseContainerRef(TEXT("-2,-9"), Cell, RefNum));
	TestFalse(TEXT("a reference of 0 is no reference"), MwUiParseContainerRef(TEXT("-2,-9:0"), Cell, RefNum));
	return true;
}
