// Copyright (c) Morrowind UE5 Contributors. See LICENSE.

using UnrealBuildTool;

public class MorrowindUE : ModuleRules
{
	public MorrowindUE(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine" });
		PrivateDependencyModuleNames.AddRange(new[]
		{
			"Json", "ImageWrapper", "ImageCore", "RenderCore", "RHI", "MeshDescription", "StaticMeshDescription",
			"PhysicsCore", "Water", "EnhancedInput", "InputCore", "Slate", "SlateCore", "AudioExtensions",
			// The cpu way of skinning an actor (runtime step 13): UProceduralMeshComponent.
			"ProceduralMeshComponent",
		});
		// minimp3 (public domain): the MP3 decoder of the music, runtime step 12.
		// Runtime step 19 adds Data/MwEquipment.h/.cpp (the clothes and armour rule of an NPC_ inventory) and
		// Tests/MwEquipmentTest.cpp, and Data/MwEsmParse.h/.cpp and Data/MwContent.h/.cpp read CLOT, ARMO and the
		// NPCO inventory; this line is touched so the build picks the new files up.
		// Runtime step 15 adds Data/MwLeveled.h and Data/MwLeveled.cpp (the leveled creature rule of a cell
		// reference) and Tests/MwLeveledTest.cpp; runtime step 18 adds Tests/MwSectionMergeTest.cpp (the shapes of one
		// material joined into one section) and changes Build/MwSkeletalMeshBuilder.h/.cpp; runtime step 19 adds the
		// leveled item rule to Data/MwLeveled.h/.cpp, FMwEsmLeveledItem to MwEsmParse and Tests/MwLeveledItemsTest.cpp;
		// portion 4 of step 19 dresses the people: Data/MwEquipment.h/.cpp grows DressNpc (the inventory of one
		// reference rolled by its seed, autoEquip, updateParts), World/MwNpcBuilder.h/.cpp builds a person from those
		// parts instead of the parts of its race, and Tests/MwNpcDressTest.cpp checks a fixture NPC whose shirt
		// replaces the skin of its chest; roadmap stage 3 adds Data/MwItems.h/.cpp (the contents of a container
		// reference) and Tests/MwItemsTest.cpp, and Data/MwEsmParse.h/.cpp grows the MISC, WEAP, BOOK, INGR, ALCH,
		// LIGH, APPA, LOCK, PROB, REPA and CONT records and the cellref fields of a cell reference; this line is
		// touched so the build picks the new files up.
		// Runtime step 21: Data/MwBitmapFont.h/.cpp (the .fnt and .tex of Data Files/Fonts and the layout of a
		// string over them), UI/MwUiAssets.h/.cpp (the interface textures and the font atlas, kept rooted) and
		// UI/SMwText.h/.cpp (the Slate leaf widget that draws a string with a bitmap font); Tests/MwBitmapFontTest.cpp
		// compares the layout with the fixture tools/tes3tool/fonts.py lays out. mw.ui_text_shot frames the widget.
		// Runtime step 22 portion 1: Data/MwTooltip.h/.cpp (the lines of the look label and of the item tooltip,
		// ported from tools/tes3tool/tooltips.py and compared with tests/fixtures/runtime/tooltips.json by
		// Tests/MwTooltipTest.cpp), the GMST, DOOR/ACTI/STAT and ENCH records of Data/MwEsmParse.h/.cpp and the
		// Gmsts, Named and Enchantments maps of Data/MwContent.h/.cpp, and World/MwWorldState.h/.cpp (the taken
		// references, the containers once opened and the inventory of the player, driven by mw.inv and mw.give and
		// compared with the fixture by Tests/MwWorldStateTest.cpp).
		// Portion 2 adds UI/MwUiScale.h/.cpp (the scale rule and mw.UI.Scale), UI/MwUiTheme.h/.cpp (the brushes and
		// the FontColor colours of the game's skins), UI/MwUiWidgets.h/.cpp (the piece frame of a skin, the button,
		// the bar, the tooltip, the list with the scrollbar of the game, the tx_cursor pointer), UI/MwUiWindow.h/.cpp
		// (MW_Window: the thick border, the head block of the title, the drag) and UI/MwUiSubsystem.h/.cpp (the layer
		// over the viewport, the stack of windows, the input mode); Game/MwCellListWidget.cpp is the F2 window on
		// those elements and mw.ui_shot frames one. Tests/MwUiTest.cpp checks the scale rule, that the engine's own
		// scale of the game UI layer is 1.0 (unreal/Config/DefaultEngine.ini, a flat UIScaleCurve) and the stack.
		// Runtime step 22 portion 3 (the windows): UI/MwUiItemGrid.h/.cpp (the icon grid of OpenMW's ItemView - the
		// 42x42 cell, the count in the corner, the categories and the order of SortFilterItemModel, the tooltip of the
		// hovered cell), UI/MwUiItemWindows.h/.cpp (the inventory window with its five filter tabs and its weight
		// line, the container window with "Take all" and "Close"), UI/MwUiWindowCommands.h/.cpp (mw.inventory and
		// mw.container); UI/MwUiSubsystem.h/.cpp grows OpenInventory, ToggleInventory, OpenContainer and IsWindowOpen,
		// UI/MwUiWidgets.h/.cpp grows the selected state of a button, and mw.ui_shot frames window=inventory and
		// window=container. Tests/MwUiItemGridTest.cpp checks the model - the icon path, the tabs, the order, the
		// layout and the moving of stacks - without a viewport.
		// Roadmap stage 4 groundwork: Data/MwDialogue.h/.cpp (the DIAL and INFO records of an ESM and the
		// speaker/player part of the dialogue filter of OpenMW 0.48) and Tests/MwDialogueTest.cpp, which compares
		// them with the synthetic records of tests/fixtures/runtime/esm/dialogue.esm. The module picks the new files
		// up on its own; this line is touched so the note says so.
		// Runtime step 22 portion 2: Data/MwCellPlan.h/.cpp picks the references the player can activate (items, containers,
		// named activators) out of a cell plan and leaves the taken ones out; World/MwActivatableComponent.h/.cpp and
		// World/MwActorColliderComponent.h/.cpp are their components (AMwCell::AddActivatable, AddActorCollider);
		// Game/MwDoorLook.h/.cpp traces them and writes the label of the HUD, Game/MwActivate.h/.cpp is what Space does,
		// and Tests/MwActivatableTest.cpp checks the choice of the plan and the taken references without a viewport.
		// Runtime step 24 portion 1: Data/MwScript.h/.cpp (the scanner, the parser and the tree dump of
		// tools/tes3tool/mwscript.py, which is the compiler of OpenMW 0.48 read out: scanner.cpp, lineparser.cpp,
		// declarationparser.cpp, controlparser.cpp, exprparser.cpp and extensions0.cpp) and Tests/MwScriptTest.cpp,
		// which ports the parsing cases of tests/test_mwscript.py and compares the dump of every result script of
		// Morrowind.esm with runtime/cache/reports/mwscript_parse.json. The module picks the new files up on its own;
		// this line is touched so the note says so.
		// Runtime step 24 portion 2: World/MwScriptRunner.h/.cpp (the tree walker of tools/tes3tool/mwinterp.py
		// over an IWorld: the values carry their type as the union of interp_runtime.cpp does, arithmetic is
		// integer unless an operand is float, the test of an if is read as an integer, and an unknown
		// instruction is counted with its arguments still evaluated and the script going on) and
		// Tests/MwScriptRunnerTest.cpp, which runs every result script of Morrowind.esm over a fake world and
		// compares the action log with runtime/cache/reports/mwinterp_actions.json. Data/MwScript.h grows the
		// FormatFloat the tree dump and the action log share. This line is touched so the build picks them up.
		// Runtime step 24 portion 3: World/MwScriptWorld.h/.cpp (the real IWorld of the runner over UMwWorldState
		// and the content of the load order: the GLOB records with their type character, the store of the player
		// and of every person a script touches - seeded from the NPCO lines of the NPC_ record, with the leveled
		// lines left out and named - the journal of the load order with the entries its INFOs identify, the base
		// disposition of mwscript_statsextensions.cpp, the explicit reference of `id->` refused when the world has
		// no such person, and the GMST lines of OpenMW for an item that moves and an entry that is new) and
		// Tests/MwScriptWorldTest.cpp, which runs the ring quest of Fargoth over that world. UMwWorldState grows
		// the journal and the stores of the people. This line is touched so the build picks them up.
		// Runtime step 25 portion 2: World/MwScriptFrame.h/.cpp (the frame model of mwinterp.py in C++: the
		// references with their script instances and the three activation flags of RefData, the world clock, menu
		// mode and cell changed, the sounds of a reference, the global scripts in the order of OpenMW's std::map,
		// the deterministic roll of World.roll, and the instructions and functions of decision 5 run through
		// MwScriptRunner::FInterpreter when it is given an IFrameWorld), Tests/MwScriptFakeWorld.h (the fake world
		// of Tests/MwScriptRunnerTest.cpp, moved out of it and grown into the fake frame world both tests use),
		// Tests/MwScriptFrameTest.cpp (every SCPT of Morrowind.esm and the 25 scripts of the Seyda Neen cells run
		// for three frames against runtime/cache/reports/mwinterp_object_survey*.json, plus the six scenarios of
		// tests/test_mwinterp_frames.py), and the three reference fixes of stage 1: Data/MwScript.cpp ends an
		// argument the way Scanner::scan does (scanner.cpp:590-594), so a number written after a 'c' argument is a
		// number, and MwScriptFrame.cpp maps the 'c' axis of Rotate / SetAngle / GetAngle / GetStartingAngle to
		// x / y / z. This line is touched so the build picks them up.
		// Runtime step 25 portion 3: World/MwScriptGameWorld.cpp (the frame world of the game: FMwScriptWorld as
		// the IFrameWorld of MwScriptFrame.h - the clock, the active cells, the references the loader built and
		// their script instances, the global scripts with Main started at the start, the SCPT trees parsed once
		// from the sources the content now keeps, the sounds and the roll), Data/MwContent.h/.cpp grows Scripts
		// (the SCRI subrecord of an object record) and ScriptSources (the SCTX of a SCPT record), Data/MwEsmParse
		// grows the SCRI of a reference and MwEsmScriptRecordType, Data/MwCoords grows ToMwRotation, UMwWorldState
		// holds the frame world and seeds CharGenState = -1 with the globals, and UMwWorldSubsystem runs the frame
		// in Tick, collects the references with a script and says what they cost.
		// Runtime step 25 portion 4: World/MwScriptProfile.h/.cpp (the named cycle-counter scopes of the script
		// frame - collect, begin, sync, commit, tree, instance copy, interpreter, variable, binary, call, note,
		// findref - printed by the 10 s script summary), and mw.script_profile in World/MwDevCommands.cpp turns
		// them on. This line is touched so the build picks the new files up.
		// Runtime step 26 portion 1: Data/MwStartState.h/.cpp (config/start_after_chargen.json: the state the CharGen
		// chain of Morrowind.esm leaves - the items, the journal, the globals, the script locals, the topics, the
		// disabled references and the place the exit door of the office puts the player), UMwWorldState grows
		// StartAfterCharGen / SeedAfterCharGen, and AMwGameMode seeds the world before the first cell is built and
		// starts the pawn at the door's position. This line is touched so the build picks the new files up.
		// Runtime step 27 portion 1: Data/MwJournal.h/.cpp (the model of MWDialogue::Journal - the quests with
		// their index, finished flag and QSTN name, the stamped quest entries of Journal::mJournal, the topic
		// entries with the name of the actor, the "already heard" and restart rules of Journal::addEntry - and the
		// views of JournalViewModelImpl as plain data: the journal sections with their date line, the topic index,
		// the topic page, the quest list and the quest page) and Tests/MwJournalTest.cpp, which runs the scenario
		// of runtime/cache/reports/journal_reference.json on it. UMwWorldState owns the journal and the clock the
		// entries are stamped with; FMwDialogueSession writes the entry of an answered topic. This line is touched
		// so the build picks the new files up.
		// Runtime step 27 portion 3: Data/MwBookTypesetter.h/.cpp (the BookTypesetter of bookpage.cpp in C++: the
		// partial buffers of writeImpl, add_partial_text, append_run, lineBreak, sectionBreak, setSectionAlignment
		// and complete, so the pages -> lines -> runs of a journal view come out as tools/tes3tool/journal.py
		// writes them), UI/MwJournalWindow.h/.cpp (the book of openmw_journal.layout: tx_menubook, the two pages,
		// Prev/Next, the topic links, the A-Z index, the quest list, Cancel) and the J key of the pawns.
		// Runtime step 28 portion 2: World/MwQuestRun.h/.cpp (the executor of the routes of quest_routes.json:
		// mw.quest_run and mw.quest_batch) and UMwWorldState::ResetToWorldStart. This line is touched so the build
		// picks the new files up.
		PrivateIncludePaths.Add(System.IO.Path.Combine(ModuleDirectory, "ThirdParty"));
	}
}
