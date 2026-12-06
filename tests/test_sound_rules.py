"""Sound rules against values worked out by hand from the brief (OpenMW 0.48.0, mwsound, weather.cpp, door.cpp, npc.cpp)."""
import pytest

import sound_rules as sr


def test_sound_params():
    got = sr.sound_params(255, 5, 40)
    assert got["volume"] == pytest.approx(1.0)
    assert got["min_distance"] == pytest.approx(100.0)
    assert got["max_distance"] == pytest.approx(2000.0)
    got = sr.sound_params(128, 0, 0)
    assert got["volume"] == pytest.approx(0.146650, abs=1e-6)
    assert got["min_distance"] == pytest.approx(100.0)
    assert got["max_distance"] == pytest.approx(2000.0)
    got = sr.sound_params(0, 0, 255)
    assert got["volume"] == pytest.approx(0.0211836, abs=1e-7)
    assert got["min_distance"] == pytest.approx(1.0)
    assert got["max_distance"] == pytest.approx(12750.0)
    got = sr.sound_params(255, 10, 1)
    assert got["min_distance"] == pytest.approx(200.0)
    assert got["max_distance"] == pytest.approx(200.0)


def test_attenuation():
    for distance, expected in ((50, 1.0), (100, 1.0), (200, 0.5), (2000, 0.05), (2001, 0.0)):
        assert sr.attenuation(distance, 100.0, 2000.0) == pytest.approx(expected)


def test_region_sound_delay():
    assert sr.region_sound_delay(1.0, 5.0, 0.25) == pytest.approx(2.0)


def test_region_sound_tick():
    state = {"time_passed": 0.0, "time_to_next": 0.0}
    state, due = sr.region_sound_tick(state, 0.5, 1.0, 5.0, 0.25)
    assert due
    assert state == {"time_passed": 0.0, "time_to_next": 2.0}
    before = dict(state)
    state, due = sr.region_sound_tick(state, 1.9, 1.0, 5.0, 0.25)
    assert not due
    assert state == {"time_passed": 1.9, "time_to_next": 2.0}
    assert before == {"time_passed": 0.0, "time_to_next": 2.0}
    before = dict(state)
    state, due = sr.region_sound_tick(state, 0.1, 1.0, 5.0, 0.25)
    assert due
    assert state == {"time_passed": 0.0, "time_to_next": 2.0}
    assert before == {"time_passed": 1.9, "time_to_next": 2.0}


def test_region_sound_pick():
    sounds = [("a", 15), ("b", 20)]
    for roll in (0, 14):
        assert sr.region_sound_pick(sounds, roll) == "a"
    for roll in (15, 34):
        assert sr.region_sound_pick(sounds, roll) == "b"
    for roll in (35, 99):
        assert sr.region_sound_pick(sounds, roll) == ""
    sounds = [("a", 80), ("b", 60)]
    assert sr.region_sound_pick(sounds, 79) == "a"
    assert sr.region_sound_pick(sounds, 80) == "b"
    assert sr.region_sound_pick(sounds, 139) == "b"
    assert sr.region_sound_pick([], 0) == ""
    assert sr.region_sound_dice([("a", 15), ("b", 20)]) == 100
    assert sr.region_sound_dice([("a", 80), ("b", 60)]) == 140


def test_weather_loop_sound():
    settings = {"weather_rain_using_precip": "1", "weather_rain_rain_loop_sound_id": "Rain"}
    assert sr.weather_loop_sound(settings, "rain") == "Rain"
    assert sr.weather_loop_sound({"weather_x_using_precip": "1"}, "X") == "rain"
    assert sr.weather_loop_sound({"weather_clear_ambient_loop_sound_id": "None"}, "clear") == ""
    assert sr.weather_loop_sound({"weather_blizzard_ambient_loop_sound_id": " Blizzard"}, "blizzard") == "Blizzard"
    assert sr.weather_loop_sound({}, "Snow") == ""


def test_weather_loop_volume():
    assert sr.weather_loop_volume(0.25, 0.0) == ("current", pytest.approx(0.5))
    assert sr.weather_loop_volume(0.5, 0.0) == ("next", pytest.approx(0.0))
    assert sr.weather_loop_volume(0.75, 0.0) == ("next", pytest.approx(0.5))
    assert sr.weather_loop_volume(0.3, 0.6) == ("current", pytest.approx(0.5))
    assert sr.weather_loop_volume(0.8, 0.6) == ("next", pytest.approx(0.5))


def test_thunder_chance():
    assert sr.thunder_chance(1.0, 0.5, 0.4, 0.6) == pytest.approx(0.0333333, abs=1e-7)
    assert sr.thunder_chance(0.8, 0.5, 0.4, 0.6) == pytest.approx(0.0166667, abs=1e-7)


def test_thunder_step():
    assert sr.thunder_step(1.0, 1.0, 0.1, 0.4, 0.6, 4.0, 0.9, 2) == (pytest.approx(0.6), None)
    assert sr.thunder_step(1.0, 1.0, 0.1, 0.4, 0.6, 4.0, 0.001, 2) == (pytest.approx(1.1), 2)
    assert sr.thunder_step(0.2, 1.0, 0.1, 0.4, 0.6, 4.0, 0.9, 0) == (pytest.approx(0.0), None)
    # Below the threshold of the transition.
    assert sr.thunder_step(1.0, 0.5, 0.1, 0.4, 0.6, 4.0, 0.0, 1) == (pytest.approx(0.0), None)
    # No thunder at all with a frequency of 0.
    assert sr.thunder_step(1.0, 1.0, 0.1, 0.0, 0.6, 4.0, 0.0, 1) == (pytest.approx(0.0), None)


def test_footstep_sound():
    assert sr.footstep_sound(True, True, True, True, True) == ""
    assert sr.footstep_sound(True, False, True, True, True) == "Swim Left"
    assert sr.footstep_sound(False, False, True, True, True) == "Swim Right"
    assert sr.footstep_sound(True, False, False, True, True) == "FootWaterLeft"
    assert sr.footstep_sound(False, False, False, False, True) == "FootBareRight"
    assert sr.footstep_sound(True, False, False, False, False) == ""


def test_steps_due():
    assert sr.steps_due(0.0, 99.0, 100.0) == 0
    assert sr.steps_due(99.0, 100.0, 100.0) == 1
    assert sr.steps_due(50.0, 350.0, 100.0) == 3
    assert sr.steps_due(0.0, 10.0, 0.0) == 0


def test_next_track():
    before = []
    track, new = sr.next_track(before, 3, -1, 1)
    assert (track, new) == (1, [0, 2])
    assert before == []
    before = [0, 2]
    track, new = sr.next_track(before, 3, 1, 0)
    assert (track, new) == (0, [2])
    assert before == [0, 2]
    before = [2]
    track, new = sr.next_track(before, 3, 0, 5)
    assert (track, new) == (2, [])
    assert before == [2]
    # Track 2 was the last played, so the next index is taken.
    before = []
    track, new = sr.next_track(before, 3, 2, 2)
    assert (track, new) == (0, [2, 1])
    assert before == []
    assert sr.next_track([], 0, -1, 0) == (-1, [])


def test_door_sound_offset():
    assert sr.door_sound_offset(True, 0.0) == pytest.approx(0.0)
    assert sr.door_sound_offset(True, 45.0) == pytest.approx(0.5)
    assert sr.door_sound_offset(False, 90.0) == pytest.approx(0.0)
    assert sr.door_sound_offset(False, 30.0) == pytest.approx(0.666667, abs=1e-6)
    assert sr.door_sound_offset(False, 120.0) == pytest.approx(0.0)


def test_underwater():
    assert sr.underwater(1.0, 1.0) == (pytest.approx(0.9), pytest.approx(0.7))
