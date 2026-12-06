"""The frame model of step 25: object scripts and global scripts run frame by frame.

The scripts of the scenarios are the text of the SCPT records of Morrowind.esm, copied into this file so the
tests run without the Data Files; `test_the_copied_text_is_the_text_of_the_file` reads the records back and
compares, so a copy cannot drift.

Each scenario is a few frames of a world: the clock, the events (OnActivate, CellChanged, MenuMode) and what
the world wrote in its log.
"""
import pytest

import mwinterp
from mwinterp import World

DT = 1.0 / 60.0


def frame_world(**fields) -> World:
    """A world of the frame model: the frame-only names are installed, the log carries the frame number."""
    fields.setdefault("globals", {})
    world = World(frame_model=True, **fields)
    world.globals.setdefault("chargenstate", {"id": "CharGenState", "type": "f", "value": -1.0})
    return world


def run(source, world=None, name="t", locals_=None, self_ref="dummy", frames=1, **frame_fields):
    """Run one script on a frame world for `frames` frames, attached to a reference called `dummy`."""
    world = world if world is not None else frame_world()
    world.add_script(name, source, locals_ or [])
    if not any(ref.script == name for ref in world.refs.values()):
        world.add_ref("dummy", script=name, cell="town")
    reports = [world.frame(DT, **frame_fields) for _ in range(frames)]
    return world, reports


def kinds(world: World) -> list:
    return [entry["kind"] for entry in world.log]


def entries(world: World, kind: str) -> list:
    return [entry for entry in world.log if entry["kind"] == kind]


# --------------------------------------------------------------------------- the text of the file

CHAR_GEN_DISABLE = """begin CharGenDisable

;goes on objects to disable in CharGen

if ( CharGenState >= 0 )
	return
else
	disable
endif

end"""

MAIN = """begin Main
;*****************************************************
;*
;*    this script starts when the game is run
;*
;*****************************************************

if ( MenuMode == 0 )
	Set Random100 to Random, 101
endif

;start character generation

if  ( CharGenState == 1 )				;the game sets CharGenState to 1 when NEW GAME is selected

	StartScript Startup
	StartScript VampireCheck	
	
	if ( ScriptRunning, CharGen == 0 )
		StartScript CharGen
	endif

endif

;*****************************************************
;*
;*    section for sleeping
;*
;*****************************************************

;if ( GetPCSleep == 1 )
	
	
;endif


;**********************************************************************
;
;				Crime Stuff
;
;**********************************************************************


end"""

TREESTUMP_SCRIPT = """Begin treestumpScript

short setonce

if ( OnActivate == 0 )
	return
endif

if ( GetJournalIndex "MS_Lookout" >= 20 )
	if ( GetJournalIndex "MS_Lookout" < 40 )
		if ( fargothwalk >= 2 )
			if ( setonce == 0 )
				Journal "MS_Lookout" 40
				set setonce to -1
			endif
		endif
	endif
endif

Activate

End treestumpScript"""

BED_STANDARD = """begin Bed_Standard

;used for standard beds the player can activate and sleep in

if ( MenuMode == 0)

	if ( OnActivate == 1 )

		ShowRestMenu

	endif

endif

end"""

SIGN_ROTATE = """begin SignRotate

float 	  timer
float    swingTime
float    swingSpeed
float	startAngle

DontSaveObject

set startAngle to GetStartingAngle, y

if ( MenuMode == 1 )
	return
endif

if ( GetDistance, Player > 2000 )
	return
endif

	set swingTime to 1
	;set swingSpeed to 30

	set timer to ( timer + GetSecondsPassed )

	;rotate forward 
	if ( timer < swingTime )

		Rotate	y, 2

	;rotate backward 
	elseif ( timer < (swingTime * 3)  )

                 Rotate	y, -2
                
	;forward again 
	elseif ( timer < (swingTime * 4 ) )
                     Rotate	y, 2

	;reset timer back to zero
	else
           set timer to 0
           SetAngle, y, GetStartingAngle, y
	endif

end SignRotate"""

SOUND_BOAT_CREAK = """begin Sound_Boat_Creak

if ( CellChanged == 0 )
	if ( GetSoundPlaying "Boat Creak" == 0 )
		PlayLoopSound3DVP "Boat Creak" 0.4, 1.0
	endif
endif

end"""

COPIED_TEXT = {
    "CharGenDisable": CHAR_GEN_DISABLE,
    "Main": MAIN,
    "treestumpScript": TREESTUMP_SCRIPT,
    "Bed_Standard": BED_STANDARD,
    "SignRotate": SIGN_ROTATE,
    "Sound_Boat_Creak": SOUND_BOAT_CREAK,
}


@pytest.mark.data
def test_the_copied_text_is_the_text_of_the_file(data_dir):
    """The scenarios use the real SCPT text: compare it with the record, ignoring the CR of the file."""
    import mwinterp as reference

    scripts = {script["id"].lower(): script
               for script in reference.scpt_records(data_dir / "Morrowind.esm")}
    for name, text in COPIED_TEXT.items():
        assert name.lower() in scripts, name
        assert scripts[name.lower()]["text"].replace("\r\n", "\n").strip() == text.strip()


# --------------------------------------------------------------------------- the clock and the events


def test_chargendisable_disables_the_object_at_chargenstate_minus_one():
    """Decision 1: a new game that skips character generation sets CharGenState to -1, and the 22 objects
    of the creation (CharGenDisable) take themselves out of the world on the first frame."""
    world, _ = run(CHAR_GEN_DISABLE, name="CharGenDisable", frames=3)
    assert world.globals["chargenstate"]["value"] == -1.0
    assert kinds(world) == ["disable", "disable_noop", "disable_noop"]
    assert world.refs["dummy"].disabled is True
    assert world.disabled == {"dummy": True}


def test_chargendisable_returns_when_chargenstate_is_not_negative():
    world = frame_world(globals={"chargenstate": {"id": "CharGenState", "type": "f", "value": 0.0}})
    world, reports = run(CHAR_GEN_DISABLE, world=world, name="CharGenDisable", frames=2)
    assert reports[0]["local"][0]["returned"] is True
    assert kinds(world) == []
    assert world.refs["dummy"].disabled is False


def test_a_frame_moves_the_clock_and_numbers_the_log():
    world, reports = run("short n\nset n to n + 1\n", frames=3)
    assert [one["frame"] for one in reports] == [0, 1, 2]
    assert [entry["frame"] for entry in entries(world, "set_local")] == [0, 1, 2]
    assert mwinterp.action_text(world).startswith("set_local frame=0 ")


def test_getsecondspassed_is_the_duration_of_the_frame_and_a_float():
    world, _ = run("float f\nset f to GetSecondsPassed\n", frames=1)
    assert world.refs["dummy"].instance.values["f"] == pytest.approx(DT)


def test_a_reference_of_an_inactive_cell_does_not_run():
    world = frame_world(active_cells={"town"})
    world.add_script("t", "short n\nset n to n + 1\n")
    world.add_ref("here", script="t", cell="town")
    world.add_ref("there", script="t", cell="far away")
    world.frame(DT)
    assert kinds(world) == ["set_local"]
    assert world.refs["there"].instance is None


def test_a_disabled_reference_keeps_running():
    # World::disable (mwworld_worldimp.cpp:872-899) only takes the reference out of the scene.
    world, _ = run("short n\nset n to n + 1\n", frames=2)
    world.refs["dummy"].disabled = True
    world.frame(DT)
    assert kinds(world) == ["set_local", "set_local", "set_local"]


def test_the_locals_of_a_reference_live_between_frames():
    world, _ = run("short state\nset state to state + 1\n", frames=4)
    assert world.refs["dummy"].instance.values["state"] == 4


def test_return_ends_the_script_and_the_rest_of_it_does_not_run():
    world, reports = run("short n\nset n to 1\nreturn\nset n to 2\n", frames=2)
    assert world.refs["dummy"].instance.values["n"] == 1
    assert reports[0]["local"][0]["returned"] is True
    assert reports[0]["local"][0]["steps"] == 3


# --------------------------------------------------------------------------- MenuMode, CellChanged


def test_menumode_answers_whether_a_window_is_open():
    world, _ = run("short m\nset m to MenuMode\n", frames=1)
    assert world.refs["dummy"].instance.values["m"] == 0
    world, _ = run("short m\nset m to MenuMode\n", frames=1, menu_mode=True)
    assert world.refs["dummy"].instance.values["m"] == 1


def test_cellchanged_is_the_flag_of_one_frame_only():
    source = "short c\nset c to CellChanged\n"
    world, _ = run(source, frames=1, cell_changed=True)
    assert world.refs["dummy"].instance.values["c"] == 1
    world.frame(DT)
    assert world.refs["dummy"].instance.values["c"] == 0   # the flag belongs to the frame it was set for
    assert world.cell_changed is False


# --------------------------------------------------------------------------- OnActivate and Activate


def test_onactivate_is_read_once_and_reading_it_suppresses_the_default_action():
    world, _ = run(TREESTUMP_SCRIPT, name="treestumpScript", frames=1)
    ref = world.refs["dummy"]
    assert ref.activate_suppressed is True          # RefData::onActivate sets it
    assert ref.on_activate is False
    # the first activation is not suppressed yet, so the reference does its default action
    assert world.press_activate(ref) is False       # suppression is on from the frame that read it
    assert kinds(world) == ["activate_deferred"]


def test_treestumpscript_writes_the_journal_and_activates_at_index_20():
    world = frame_world(globals={"fargothwalk": {"id": "fargothwalk", "type": "s", "value": 2}},
                        journal={"ms_lookout": 20},
                        journal_data={"ms_lookout": {20, 40}})
    world.add_script("treestumpScript", TREESTUMP_SCRIPT, ["setonce"])
    stump = world.add_ref("flora_treestump_unique", script="treestumpScript", cell="Fargoth's Cellar")
    world.frame(DT)                                  # OnActivate is 0: the script returns
    assert kinds(world) == []
    world.press_activate(stump)                      # suppressed: the activation goes to the script
    world.frame(DT)
    assert world.journal["ms_lookout"] == 40
    assert world.journal_entries == [{"topic": "MS_Lookout", "index": 40,
                                      "actor": "flora_treestump_unique"}]
    assert kinds(world) == ["activate_deferred", "journal_entry", "set_local", "activate_default"]
    assert stump.instance.values["setonce"] == -1
    world.frame(DT)                                  # nothing is activated again
    assert kinds(world)[-1] == "activate_default"


def test_treestumpscript_only_activates_below_index_20():
    world = frame_world(globals={"fargothwalk": {"id": "fargothwalk", "type": "s", "value": 2}},
                        journal={"ms_lookout": 10}, journal_data={"ms_lookout": {20, 40}})
    world.add_script("treestumpScript", TREESTUMP_SCRIPT, ["setonce"])
    stump = world.add_ref("flora_treestump_unique", script="treestumpScript", cell="Fargoth's Cellar")
    world.frame(DT)
    world.press_activate(stump)
    world.frame(DT)
    assert world.journal["ms_lookout"] == 10
    assert kinds(world) == ["activate_deferred", "activate_default"]


def test_the_first_activation_of_a_scripted_reference_does_its_default_action():
    # World::activate (mwworld_worldimp.cpp:3831-3841) before any script has read OnActivate: nothing is
    # suppressed, so the reference does its default action and the OnActivate flag stays clear.
    world = frame_world()
    world.add_script("t", "short a\nset a to OnActivate\n")
    ref = world.add_ref("door_01", script="t", cell="town")
    assert world.press_activate(ref) is True
    assert kinds(world) == ["activate_default"]
    world.frame(DT)
    assert ref.instance.values["a"] == 0
    assert ref.activate_suppressed is True
    # from here on the activation goes to the script, and the script reads it once
    assert world.press_activate(ref) is False
    world.frame(DT)
    assert ref.instance.values["a"] == 1
    assert [entry["kind"] for entry in world.log if entry["kind"].startswith("activate")] == [
        "activate_default", "activate_deferred"]


def test_bed_standard_gives_its_menu_path_to_the_missing_rest_menu():
    world = frame_world()
    world.add_script("Bed_Standard", BED_STANDARD)
    bed = world.add_ref("bed_standard_01", script="Bed_Standard", cell="Seyda Neen, Fargoth's Cellar")
    world.frame(DT)                                  # nothing is activated
    assert kinds(world) == []
    world.press_activate(bed)
    world.frame(DT)
    assert kinds(world) == ["activate_deferred", "unsupported"]
    assert world.log[1]["name"] == "showrestmenu"
    assert world.unsupported["showrestmenu"] == 1


# --------------------------------------------------------------------------- the global scripts


def test_main_sets_random100_every_frame_and_starts_nothing_at_chargenstate_minus_one():
    world = frame_world(globals={"random100": {"id": "Random100", "type": "s", "value": 0}})
    world.add_script("Main", MAIN)
    world.add_startup(["Main"])
    for _ in range(3):
        world.frame(DT)
    assert kinds(world) == ["start_script", "set_global", "set_global", "set_global"]
    assert world.log[0]["name"] == "main" and world.log[0]["known"] == 1
    values = [entry["value"] for entry in entries(world, "set_global")]
    assert all(isinstance(value, int) and 0 <= value <= 100 for value in values)
    assert world.global_scripts["main"].running is True


def test_main_at_chargenstate_1_starts_startup_vampirecheck_and_chargen():
    world = frame_world(globals={"random100": {"id": "Random100", "type": "s", "value": 0},
                                 "chargenstate": {"id": "CharGenState", "type": "f", "value": 1.0}})
    for name in ("Main", "Startup", "VampireCheck", "CharGen"):
        world.add_script(name, COPIED_TEXT.get(name, f"begin {name}\nend"))
    world.add_startup(["Main"])
    world.frame(DT)
    started = [entry["name"] for entry in entries(world, "start_script")]
    assert started == ["main", "startup", "vampirecheck", "chargen"]
    assert world.script_running("CharGen")
    # the second frame: Startup and VampireCheck are already running, and CharGen is not started twice
    world.frame(DT)
    assert [entry["name"] for entry in entries(world, "start_script")][4:] == ["startup", "vampirecheck"]
    assert world.script_running("CharGen")


def test_global_scripts_run_in_the_order_of_openmw_s_map():
    # GlobalScripts::run (mwscript_globalscripts.cpp:185-196) walks mScripts, a std::map keyed by the
    # lower-cased name (mwscript_globalscripts.hpp:53): the order is the byte order of the name, not the
    # order the scripts were started in. `Main` starts `Zeta` and `Alpha` on the first frame, so the second
    # frame runs them as alpha, main, zeta.
    world = frame_world()
    world.add_script("Main", 'StartScript, "Zeta"\nStartScript, "Alpha"\nAddTopic, "main"\n')
    world.add_script("Zeta", 'AddTopic, "zeta"\n')
    world.add_script("Alpha", 'AddTopic, "alpha"\n')
    world.add_startup(["Main"])
    world.frame(DT)
    assert [entry["topic"] for entry in entries(world, "addtopic")] == ["main"]
    world.frame(DT)
    assert [entry["topic"] for entry in entries(world, "addtopic")][1:] == ["alpha", "main", "zeta"]


def test_startscript_of_a_name_with_no_record_is_only_a_log_line():
    world, _ = run("StartScript NoSuchScript\n", frames=1)
    assert kinds(world) == ["start_script"]
    assert world.log[0]["known"] == 0
    assert world.global_scripts == {}


def test_stopscript_keeps_the_locals_and_scriptrunning_sees_both():
    source = """begin t

short n

if ( ScriptRunning, other == 0 )
	StartScript other
else
	StopScript other
endif

set n to n + 1

end"""
    world = frame_world()
    world.add_script("t", source, ["n"])
    world.add_script("other", "short m\nset m to m + 1\n", ["m"])
    world.add_ref("dummy", script="t", cell="town")
    world.frame(DT)                                  # t starts other; it is not in this frame's list
    assert world.script_running("other")
    assert world.global_scripts["other"].instance.values["m"] == 0
    world.frame(DT)                                  # other runs, then t stops it
    assert world.script_running("other") is False
    assert world.global_scripts["other"].instance.values["m"] == 1
    world.frame(DT)                                  # started again, with the locals it had
    assert world.script_running("other") is True
    assert world.global_scripts["other"].instance.values["m"] == 1
    world.frame(DT)                                  # it runs again, and is stopped again
    assert world.global_scripts["other"].instance.values["m"] == 2
    assert [entry["name"] for entry in entries(world, "start_script")] == ["other", "other"]
    assert [entry["name"] for entry in entries(world, "stop_script")] == ["other", "other"]


def test_a_global_script_that_stops_running_is_not_run_again():
    world = frame_world()
    world.add_script("t", "set g to 1\nset g to 1 / 0\n")
    world.globals["g"] = {"id": "g", "type": "s", "value": 0}
    world.add_startup(["t"])
    world.frame(DT)
    world.frame(DT)
    assert world.global_scripts["t"].running is False
    assert len(entries(world, "set_global")) == 1


# --------------------------------------------------------------------------- the rest of decision 5


def test_getdistance_is_the_distance_to_the_named_reference_or_the_player():
    world = frame_world(player_pos=(0.0, 0.0, 0.0))
    world.add_script("t", "float d\nset d to GetDistance, target\n")
    world.add_ref("dummy", script="t", cell="town")
    world.add_ref("target", pos=(30.0, 40.0, 0.0), cell="town")
    world.frame(DT)
    assert world.refs["dummy"].instance.values["d"] == pytest.approx(50.0)
    world.player_pos = (0.0, 0.0, 10.0)
    world.add_script("p", "float d\nset d to GetDistance, player\n")
    world.add_ref("other", script="p", cell="town", pos=(0.0, 0.0, 0.0))
    world.frame(DT)
    assert world.refs["other"].instance.values["d"] == pytest.approx(10.0)


def test_getdistance_of_a_reference_the_world_does_not_know_is_logged_and_zero():
    world, _ = run("float d\nset d to GetDistance, nowhere\n", frames=1)
    assert kinds(world) == ["unknown_reference", "set_local"]
    assert world.refs["dummy"].instance.values["d"] == 0.0


def test_getdisabled_reads_the_flag_of_the_reference():
    world, _ = run("short d\nset d to GetDisabled\n", frames=1)
    assert world.refs["dummy"].instance.values["d"] == 0
    world.refs["dummy"].disabled = True
    world.frame(DT)
    assert world.refs["dummy"].instance.values["d"] == 1


def test_disable_of_a_reference_of_the_frame_world_moves_its_flag():
    world, _ = run("disable\n", frames=1)
    assert world.refs["dummy"].disabled is True
    assert kinds(world) == ["disable"]


def test_random_is_between_zero_and_the_limit_and_repeats_for_the_same_state():
    first = frame_world()
    second = frame_world()
    second.rng_state = first.rng_state
    for world in (first, second):
        world.add_script("t", "short r\nset r to Random, 101\n")
        world.add_ref("dummy", script="t", cell="town")
        world.frame(DT)
    assert first.refs["dummy"].instance.values["r"] == second.refs["dummy"].instance.values["r"]
    assert 0 <= first.refs["dummy"].instance.values["r"] <= 100


def test_random_with_a_negative_limit_ends_the_script():
    world, reports = run("short r\nset r to Random, -1\nset r to 5\n", frames=1)
    assert reports[0]["local"][0]["errors"] == ["random_argument_out_of_range"]
    assert world.refs["dummy"].instance.values["r"] == 0


def test_unlock_writes_a_world_entry():
    world = frame_world()
    world.add_script("t", 'if ( GetLocked == 1 )\nendif\nUnlock\n')
    world.add_ref("door_01", script="t", cell="town")
    world.frame(DT)
    assert [entry for entry in kinds(world) if entry == "unlock"] == ["unlock"]
    assert world.unsupported["getlocked"] == 1


def test_getstandingpc_answers_zero_and_saydone_answers_one():
    world, _ = run("short a\nshort b\nset a to GetStandingPC\nset b to SayDone\n", frames=1)
    assert world.refs["dummy"].instance.values["a"] == 0
    assert world.refs["dummy"].instance.values["b"] == 1


def test_rotate_and_setangle_move_the_angle_of_the_reference():
    world = frame_world()
    world.add_script("t", "Rotate, 0, 2\nRotate, 0, -2\nSetAngle, 0, 7\n")
    sign = world.add_ref("sign", script="t", cell="town")
    world.frame(DT)
    assert sign.rot == pytest.approx((7.0, 0.0, 0.0))
    assert [entry["kind"] for entry in world.log if entry["kind"] in ("rotate", "setangle")] == [
        "rotate", "rotate", "setangle"]


def test_getstartingangle_reads_the_axis_of_the_c_argument():
    world = frame_world()
    # The axis is a 'c' (id) argument - extensions0.cpp:548 and 567 register GetAngle and GetStartingAngle
    # as 'f' "c" - so `GetStartingAngle, y` reaches the runner as the text "y" (ExprParser::parseArguments,
    # exprparser.cpp:632-642) and the runner maps it to the second angle of ESM::Position::rot.
    world.add_script("t", "float a\nset a to GetStartingAngle, y\nfloat b\nset b to GetAngle, z\n")
    world.add_ref("sign", script="t", cell="town", rot=(20.0, 30.0, 40.0))
    world.frame(DT)
    assert world.refs["sign"].start_rot == (20.0, 30.0, 40.0)
    assert world.refs["sign"].instance.values["a"] == 30.0
    assert world.refs["sign"].instance.values["b"] == 40.0
    # nothing was read as a name that is not one
    assert not world.unknown_names


def test_rotate_and_setangle_take_the_axis_as_a_name():
    world = frame_world()
    world.add_script("t", "Rotate, x, 1\nRotate, y, 2\nRotate, z, 3\nSetAngle, y, 40\n")
    world.add_ref("sign", script="t", cell="town", rot=(0.0, 0.0, 0.0))
    world.frame(DT)
    assert world.refs["sign"].rot == (1.0, 40.0, 3.0)
    assert [(entry["axis"], entry["angle"]) for entry in entries(world, "rotate")] == [(0, 1.0), (1, 2.0),
                                                                                       (2, 3.0)]
    assert [(entry["axis"], entry["angle"]) for entry in entries(world, "setangle")] == [(1, 40.0)]


def test_a_number_after_a_c_argument_is_a_number():
    # "cff" (extensions0.cpp:376): Scanner::scan clears the expect-name mode at the end of every argument
    # (scanner.cpp:590-594), so the `0.4` after the sound id goes to scanInt and scanFloat (scanner.cpp:
    # 131-139, 172-174) and is the volume, and `1.0` is the pitch.
    world = frame_world()
    world.add_script("t", 'PlayLoopSound3DVP "Boat Creak" 0.4, 1.0\n')
    world.add_ref("boat", script="t", cell="town")
    world.frame(DT)
    played = entries(world, "sound_play")
    assert len(played) == 1
    assert played[0]["sound"] == "boat creak" and played[0]["loop"] == 1
    assert played[0]["volume"] == pytest.approx(0.4)
    assert played[0]["pitch"] == pytest.approx(1.0)


def test_signrotate_swings_while_the_player_is_near_and_returns_while_he_is_far():
    world = frame_world(player_pos=(0.0, 0.0, 0.0))
    world.add_script("SignRotate", SIGN_ROTATE,
                     {"timer": "float", "swingTime": "float", "swingSpeed": "float",
                      "startAngle": "float"})
    sign = world.add_ref("sign_01", script="SignRotate", cell="Seyda Neen", rot=(0.0, 0.0, 0.0))
    for _ in range(50):
        world.frame(DT)
    assert sign.instance.values["timer"] == pytest.approx(50 * DT)
    assert [entry["angle"] for entry in entries(world, "rotate")] == [2.0] * 50
    # `Rotate, y, 2` swings the yaw: the axis is the 'c' argument "y", the second of ESM::Position::rot.
    assert sign.rot[1] == pytest.approx(100.0)
    assert sign.rot[0] == pytest.approx(0.0)
    # far away: the script returns before the timer moves
    world.player_pos = (0.0, 0.0, 5000.0)
    before = sign.instance.values["timer"]
    world.frame(DT)
    assert sign.instance.values["timer"] == pytest.approx(before)


def test_signrotate_swings_back_after_swing_time_and_resets_after_four():
    world = frame_world(player_pos=(0.0, 0.0, 0.0))
    world.add_script("SignRotate", SIGN_ROTATE,
                     {"timer": "float", "swingTime": "float", "swingSpeed": "float",
                      "startAngle": "float"})
    sign = world.add_ref("sign_01", script="SignRotate", cell="Seyda Neen")
    for _ in range(241):                              # timer passes swingTime, then swingTime * 4
        world.frame(DT)
    angles = [entry["angle"] for entry in entries(world, "rotate")]
    assert angles[0] == 2.0                           # forward while timer < swingTime
    assert angles[100] == -2.0                        # back while timer < swingTime * 3
    assert angles[200] == 2.0                         # forward again while timer < swingTime * 4
    resets = entries(world, "setangle")
    assert resets and resets[-1]["angle"] == 0.0      # SetAngle, y, GetStartingAngle, y
    assert sign.instance.values["timer"] < 1.0        # the timer went back to zero


def test_sound_boat_creak_starts_its_loop_sound_after_a_cell_change():
    world = frame_world()
    world.add_script("Sound_Boat_Creak", SOUND_BOAT_CREAK)
    world.add_ref("boat_01", script="Sound_Boat_Creak", cell="Seyda Neen, Balmora Longwood")
    world.frame(DT, cell_changed=True)                # CellChanged != 0: nothing
    assert kinds(world) == []
    world.frame(DT)                                   # the loop starts
    assert kinds(world) == ["sound_play"]
    sound = world.log[0]
    assert (sound["ref"], sound["sound"], sound["loop"]) == ("boat_01", "boat creak", 1)
    world.frame(DT)                                   # GetSoundPlaying is 1 now
    assert len(entries(world, "sound_play")) == 1


def test_playsound3d_is_not_a_loop_and_stopsound_clears_one():
    world, _ = run('PlaySound3D "door creak"\n', frames=1)
    assert kinds(world) == ["sound_play"]
    assert world.log[0]["loop"] == 0
    assert world.sounds == {}
    world, _ = run('PlayLoopSound3D "wind"\nStopSound "wind"\n', frames=1)
    assert kinds(world) == ["sound_play", "sound_stop"]
    assert world.sounds == {"dummy": set()}


def test_say_writes_a_world_entry_and_saydone_is_one():
    world, _ = run('Say "Fargoth, what are you doing" 0\n', frames=1)
    assert kinds(world) == ["say"]
    assert world.log[0]["ref"] == "dummy"
    assert world.log[0]["text"] == "Fargoth, what are you doing"


# --------------------------------------------------------------------------- decision 4: the once rule


def test_an_ai_instruction_is_written_once_but_counted_every_frame():
    world, _ = run("Fargoth->AiTravel -1, -2, 3\n", frames=3)
    assert kinds(world).count("unsupported") == 1
    assert world.unsupported["aitravel"] == 3


def test_getaipackagedone_answers_one_and_xbox_zero():
    world, _ = run("short a\nshort b\nset a to Fargoth->GetAiPackageDone\nset b to Xbox\n", frames=2)
    assert world.refs["dummy"].instance.values["a"] == 1
    assert world.refs["dummy"].instance.values["b"] == 0
    assert world.unsupported["getaipackagedone"] == 2
    assert world.unsupported["xbox"] == 2
    assert kinds(world).count("unsupported") == 2


def test_an_unsupported_name_outside_the_once_sets_is_still_written_every_time():
    world, _ = run("short a\nif ( GetHealth < 1 )\nset a to 1\nendif\n", frames=3)
    assert kinds(world).count("unsupported") == 3
    assert world.unsupported["gethealth"] == 3


# --------------------------------------------------------------------------- the step-24 behaviour stands


def test_a_world_that_is_not_a_frame_world_does_not_install_the_frame_names():
    world = World()
    report = mwinterp.run_source("short m\nset m to MenuMode\nshort o\nset o to OnActivate\n", world)
    assert report["completed"]
    assert sorted(report["unsupported"]) == ["menumode", "onactivate"]
    assert "frame" not in world.log[0]


def test_the_frame_number_is_not_written_for_a_result_script_run():
    world = World()
    mwinterp.run_source("short n\nset n to 1\n", world)
    assert mwinterp.action_text(world) == "set_local script=\"\" name=\"n\" value=1"
