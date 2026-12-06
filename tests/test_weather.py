"""weather.py against values worked out by hand from config/fallback.cfg and OpenMW's weather.cpp."""
from pathlib import Path

import math

import pytest

import fallback
import weather

SETTINGS = fallback.load(Path(__file__).resolve().parent.parent / "config" / "fallback.cfg")
TIMES = weather.time_settings(SETTINGS)
TABLE = weather.weather_table(SETTINGS)
# The game setting fStromWindSpeed (assumed value, it lives in Morrowind.esm) and Weather_Precip_Gravity.
STORM_WIND_SPEED = 0.7
RAIN_SPEED = 575.0


def rgb(r, g, b):
    return pytest.approx((r / 255, g / 255, b / 255))


def test_time_settings():
    # Sunrise 6.5 for 1.5 hours, sunset 18.5 for 1.5 hours.
    assert (TIMES["night_end"], TIMES["day_start"], TIMES["day_end"], TIMES["night_start"]) == (6.5, 8.0, 18.5, 20.0)
    assert TIMES["transitions"]["Sky"] == {"pre_sunrise": 0.5, "post_sunrise": 1.0, "pre_sunset": 1.0, "post_sunset": 0.5}
    # Stars: pre-sunrise finish 1.5, post-sunset start 1.0, fading 2.5 hours.
    assert TIMES["transitions"]["Stars"] == {"pre_sunrise": 1.5, "post_sunrise": 1.0, "pre_sunset": 1.0, "post_sunset": 1.5}


def test_table():
    assert [w["name"] for w in TABLE] == list(weather.WEATHERS)
    assert TABLE[0]["cloud_texture"] == "Tx_Sky_Clear.dds"
    assert TABLE[0]["transition_delta"] == 0.02
    assert TABLE[9]["distant_fog_factor"] == 0.16 and TABLE[9]["distant_fog_offset"] == 70.0
    assert TABLE[0]["land_fog_depth"] == (0.6, 0.6, 0.6, 0.7)


def test_ashstorm_and_blight_have_their_own_settings():
    # Their settings are authored in config/fallback.cfg, not copied from any Morrowind.ini.
    assert TABLE[6]["cloud_texture"] == "Tx_Sky_Ashstorm.dds" and TABLE[7]["cloud_texture"] == "Tx_Sky_Blight.dds"
    assert TABLE[6]["transition_delta"] == 0.045 and TABLE[7]["transition_delta"] == 0.05
    assert TABLE[6]["wind_speed"] == 0.82 and TABLE[7]["wind_speed"] == 0.93
    assert TABLE[6]["cloud_speed"] == 5.5 and TABLE[7]["cloud_speed"] == 6.5
    assert TABLE[6]["land_fog_depth"] == (1.2, 1.2, 1.2, 1.35) and TABLE[7]["land_fog_depth"] == (1.15, 1.15, 1.15, 1.3)
    assert TABLE[6]["sky"][1] == rgb(115, 70, 52) and TABLE[7]["sky"][1] == rgb(105, 45, 50)
    assert TABLE[6]["sun"][1] == rgb(215, 140, 105) and TABLE[7]["sun"][1] == rgb(200, 95, 100)
    # They are not Overcast: their own colours and speeds differ from it.
    for index in (6, 7):
        assert TABLE[index]["sky"] != TABLE[3]["sky"] and TABLE[index]["cloud_speed"] != TABLE[3]["cloud_speed"]
    assert TABLE[3]["transition_delta"] > 0
    # A weather without settings is not replaced: it reads as zero.
    none = dict(SETTINGS)
    for key in list(none):
        if key.startswith("weather_blizzard_"):
            del none[key]
    table = weather.weather_table(none)
    assert table[9]["cloud_texture"] == "" and table[9]["transition_delta"] == 0.0 and table[9]["sky"] == ((0.0,) * 3,) * 4


def test_clear_sky_through_the_day():
    sky = lambda hour: weather.result(TABLE, TIMES, 0, hour)["sky"]  # noqa: E731
    assert sky(0.0) == rgb(8, 10, 18)
    assert sky(12.0) == rgb(80, 125, 200)
    # The sky sunrise runs from 6 to 9; its middle 7.5 shows the sunrise colour, the ends night and day.
    assert sky(7.5) == rgb(120, 150, 185)
    assert sky(6.0) == rgb(8, 10, 18)
    assert sky(9.0) == rgb(80, 125, 200)
    # A quarter of the way from the middle to the day end.
    assert sky(7.5 + 1.5 / 2) == rgb((120 + 80) / 2, (150 + 125) / 2, (185 + 200) / 2)
    # The sky sunset runs from 17.5 to 20.5, middle 19.
    assert sky(19.0) == rgb(70, 100, 150)
    assert sky(20.6) == rgb(8, 10, 18)


def test_sun_disc():
    noon = weather.result(TABLE, TIMES, 0, 12.0)
    assert noon["sun_disc"] == (1.0, 1.0, 1.0) and noon["sun_disc_alpha"] == 1.0
    # Sunset: alpha falls with the square of the way from 18.5 to 20.
    assert weather.result(TABLE, TIMES, 0, 19.25)["sun_disc_alpha"] == pytest.approx(0.75)
    assert weather.result(TABLE, TIMES, 0, 20.0)["sun_disc_alpha"] == 0.0
    # Sunrise: alpha is the hours since 6.5, for the first 0.75 hours.
    assert weather.result(TABLE, TIMES, 0, 7.0)["sun_disc_alpha"] == pytest.approx(0.5)
    assert weather.result(TABLE, TIMES, 0, 7.5)["sun_disc_alpha"] == 1.0


def test_night_and_stars():
    assert weather.result(TABLE, TIMES, 0, 12.0)["night"] is False
    assert weather.result(TABLE, TIMES, 0, 5.0)["night"] is True
    # Night after 20 + 1 - 2.5 = 18.5.
    assert weather.result(TABLE, TIMES, 0, 19.0)["night"] is True
    assert weather.result(TABLE, TIMES, 0, 12.0)["night_fade"] == 0.0
    assert weather.result(TABLE, TIMES, 0, 23.0)["night_fade"] == 1.0


def test_transition_result():
    half = weather.transition_result(TABLE, TIMES, 0, 4, 0.5, 12.0)
    clear = weather.result(TABLE, TIMES, 0, 12.0)
    rain = weather.result(TABLE, TIMES, 4, 12.0)
    assert half["sky"] == pytest.approx(tuple((a + b) / 2 for a, b in zip(clear["sky"], rain["sky"])))
    assert half["cloud_texture"] == "Tx_Sky_Clear.dds" and half["next_cloud_texture"] == "Tx_Sky_Rainy.dds"
    assert half["cloud_blend_factor"] == pytest.approx(0.5 / TABLE[4]["clouds_maximum_percent"])
    assert weather.transition_result(TABLE, TIMES, 0, 4, 1.0, 12.0)["fog"] == pytest.approx(rain["fog"])


def test_table_precipitation():
    assert TABLE[4]["rain_effect"] is True
    assert TABLE[4]["rain_max_raindrops"] == 400 and TABLE[4]["rain_entrance_speed"] == 6
    assert TABLE[5]["rain_max_raindrops"] == 600 and TABLE[5]["rain_entrance_speed"] == 8
    assert TABLE[0]["rain_effect"] is False
    assert TABLE[6]["particle_effect"] == "meshes\\ashcloud.nif"
    assert TABLE[4]["rain_threshold"] == 0.55
    assert TABLE[4]["rain_diameter"] == 500 and TABLE[4]["rain_min_height"] == 250
    assert TABLE[4]["rain_max_height"] == 750
    assert TABLE[0]["particle_effect"] == ""


def test_precipitation():
    def storm(index):
        return weather.precipitation(TABLE, index, RAIN_SPEED, STORM_WIND_SPEED)

    # Only a wind speed above 0.7 makes a storm: Ashstorm (0.82) and Blight (0.93) are storms too.
    assert storm(4)["is_storm"] is False and storm(5)["is_storm"] is False
    assert storm(6)["is_storm"] is True and storm(7)["is_storm"] is True
    assert storm(9)["is_storm"] is True
    assert storm(8)["is_storm"] is False
    rain = storm(4)
    assert rain["precipitation_alpha"] == 1.0 and rain["rain_speed"] == 575.0
    assert rain["rain_max_raindrops"] == 400 and rain["rain_entrance_speed"] == 6
    assert rain["particle_effect"] == "" and rain["rain_effect"] is True
    assert storm(6)["particle_effect"] == "meshes\\ashcloud.nif" and storm(6)["rain_effect"] is False


def test_precipitation_transition():
    def step(factor):
        return weather.precipitation_transition(TABLE, 0, 4, factor, RAIN_SPEED, STORM_WIND_SPEED)

    # Rain's threshold is 0.55: below it Clear still shows, at it Rain starts fading in.
    assert step(0.0)["precipitation_alpha"] == 1.0 and step(0.0)["rain_effect"] is False
    assert step(0.3)["precipitation_alpha"] == pytest.approx(1.0 - 0.3 / 0.55) and step(0.3)["rain_effect"] is False
    assert step(0.55)["precipitation_alpha"] == 0.0 and step(0.55)["rain_effect"] is True
    assert step(0.8)["precipitation_alpha"] == pytest.approx((0.8 - 0.55) / 0.45) and step(0.8)["rain_effect"] is True
    assert step(1.0)["precipitation_alpha"] == 1.0 and step(1.0)["rain_effect"] is True
    # A weather with no threshold fades as if it were 0.5.
    table = [dict(w) for w in TABLE]
    table[4]["rain_threshold"] = 0.0
    half = weather.precipitation_transition(table, 0, 4, 0.25, RAIN_SPEED, STORM_WIND_SPEED)
    assert half["precipitation_alpha"] == pytest.approx(0.5) and half["rain_effect"] is False
    assert weather.precipitation_transition(table, 0, 4, 0.5, RAIN_SPEED, STORM_WIND_SPEED)["rain_effect"] is True


def test_rain_rate_and_range():
    assert weather.rain_rate(400, 6) == pytest.approx(1333.333333333, rel=1e-9)
    assert weather.rain_rate(600, 8) == pytest.approx(1500.0)
    assert weather.rain_range(500, 250, 750) == (500, 500, 500)


def test_rain_velocity():
    still = weather.rain_velocity(0, 575)
    assert still["angle"] == 0.0
    assert still["velocity"] == pytest.approx((0.0, 0.0, -575.0))
    windy = weather.rain_velocity(50, 575)
    assert windy["angle"] == pytest.approx(-math.pi / 4)
    assert windy["velocity"] == pytest.approx((0.0, -406.59, -813.17), abs=0.01)


def test_particle_alpha():
    assert weather.particle_alpha(0.5, True) == pytest.approx(0.3)
    assert weather.particle_alpha(0.5, False) == pytest.approx(0.5)


def test_wrap_around():
    extent = (10.0, 10.0, 10.0)
    assert weather.wrap_around((4.0, -4.0, 0.0), extent) == pytest.approx((4.0, -4.0, 0.0))
    # 6 is past the half 5: fmod(6 + 5, 10) - 5 = 1 - 5 = -4.
    assert weather.wrap_around((6.0, 0.0, 0.0), extent) == pytest.approx((-4.0, 0.0, 0.0))
    # -6 is below -5: 5 + fmod(-6 - 5, 10) = 5 - 1 = 4.
    assert weather.wrap_around((-6.0, 0.0, 0.0), extent) == pytest.approx((4.0, 0.0, 0.0))


def test_storm_direction():
    ash = "meshes\\ashcloud.nif"
    blight = "meshes\\blightcloud.nif"
    # From Red Mountain (25000, 70000) to the player: south of it the direction is south, north of it north.
    assert weather.storm_direction(ash, 25000.0, 0.0) == pytest.approx((0.0, -1.0, 0.0))
    assert weather.storm_direction(blight, 25000.0, 140000.0) == pytest.approx((0.0, 1.0, 0.0))
    assert weather.storm_direction(ash, 25000.0, 70000.0) == (0.0, 0.0, 0.0)
    assert weather.storm_direction("meshes\\snow.nif", 0.0, 0.0) == weather.DEFAULT_DIRECTION
    assert weather.storm_direction("", 12345.0, 6789.0) == weather.DEFAULT_DIRECTION


def test_wind():
    assert weather.wind_target(0.5) == pytest.approx(4.0)
    assert weather.wind_target(10.0) == pytest.approx(70.0)
    # A wind of 0.5 aims at 4; a step from 0 starts at that target.
    assert weather.wind_step(0.5, False, 0.0, 0.5) == pytest.approx(4.0)
    assert weather.wind_step(0.5, False, 0.0, 1.0) == pytest.approx(6.0)
    # Rain halves the change: (1 - 0.5) * 0.5 * 4 + 4 = 5.
    assert weather.wind_step(0.5, True, 4.0, 1.0) == pytest.approx(5.0)
    # 9.9 is not below twice the target of 4, so the current speed is kept.
    assert weather.wind_step(0.5, False, 7.9, 1.0) == pytest.approx(7.9)


def test_sun_state():
    # The sun is level at 6.5 and at 20, highest at 13.25.
    assert weather.sun_state(TIMES, 13.25)["position"] == pytest.approx((0.0, -0.268, 1.0), abs=1e-12)
    assert weather.sun_state(TIMES, 6.5)["position"] == pytest.approx((1.0, -0.268, 0.0), abs=1e-12)
    assert weather.sun_state(TIMES, 20.0)["position"] == pytest.approx((-1.0, -0.268, 0.0), abs=1e-12)
    # At night the light comes back along the same arc: 1.25 is the middle of the 10.5 hour night.
    assert weather.sun_state(TIMES, 1.25)["position"] == pytest.approx((0.0, -0.268, 1.0), abs=1e-12)
    assert weather.sun_state(TIMES, 1.0)["is_night"] is True
    assert weather.sun_state(TIMES, 12.0)["is_night"] is False
    assert weather.sun_state(TIMES, 13.25)["glare_fade"] == 1.0
    assert weather.sun_state(TIMES, 9.875)["glare_fade"] == pytest.approx(0.5)
    assert weather.sun_state(TIMES, 3.0)["glare_fade"] == 0.0
    assert weather.sun_state(TIMES, 6.5)["disc_visible"] is False
    assert weather.sun_state(TIMES, 6.6)["disc_visible"] is True


def test_choose_weather():
    bitter_coast = [10, 60, 10, 0, 10, 10, 0, 0, 0, 0]
    assert [weather.choose_weather(bitter_coast, roll) for roll in (1, 10, 11, 70, 71, 80, 81, 90, 91, 100)] == \
        [0, 0, 1, 1, 2, 2, 4, 4, 5, 5]
    # Chances that do not reach the roll give clear weather.
    assert weather.choose_weather([20, 20], 41) == 0
    assert weather.choose_weather([20, 20], 40) == 1


def test_transition_state():
    state = weather.new_transition_state(0)
    assert weather.add_transition(state, 0) == state
    state = weather.add_transition(state, 4)
    assert state == {"current": 0, "next": 4, "queued": -1, "factor": 1.0}
    assert weather.add_transition(state, 4) == state
    state = weather.add_transition(state, 9)
    assert state["queued"] == 9
    # Rain comes at 0.025 per real second: 20 seconds take 0.5 off.
    state = weather.step_transition(state, TABLE, 20.0)
    assert state["factor"] == pytest.approx(0.5) and state["current"] == 0
    # 22 more seconds end it 2 seconds early; the blizzard (0.05 per second) starts with those seconds spent.
    state = weather.step_transition(state, TABLE, 22.0)
    assert (state["current"], state["next"], state["queued"]) == (4, 9, -1)
    assert TABLE[9]["transition_delta"] == 0.05
    assert state["factor"] == pytest.approx(0.9)
    state = weather.step_transition(state, TABLE, 100.0)
    assert state == {"current": 9, "next": -1, "queued": -1, "factor": 0.0}


def test_moons():
    masser = weather.moon_settings(SETTINGS, "Masser")
    assert masser["speed"] == 0.55 and masser["daily_increment"] == 1.1
    # Day 0, midnight: Masser rose yesterday at 16.5 and has turned 7.5 hours at 8.25 degrees per hour.
    state = weather.moon_state(masser, 0, 0.0)
    assert state["angle"] == pytest.approx(61.875) and state["phase"] == 0
    # Today's rise is at 17.6; at 20 it is 2.4 hours up.
    assert weather.moon_state(masser, 0, 20.0)["angle"] == pytest.approx(19.8)
    # Between 9 and 16 the moons fade out for the day.
    assert weather.moon_state(masser, 0, 12.0)["alpha"] == 0.0
    # Fade end 35 and fade start 55 degrees: at 45 the disc is half textured.
    assert weather.moon_state(masser, 0, 20.0)["shadow_blend"] == 0.0
    assert weather.moon_state(masser, 0, 17.6 + 45 / 8.25)["shadow_blend"] == pytest.approx(0.5)
    # Phases change every three days, at moonrise.
    assert weather.moon_state(masser, 2, 23.5)["phase"] == 1
    assert weather.moon_state(masser, 3, 0.0)["phase"] == 1


def test_advance_time():
    start = weather.new_game_time(9.0, 16, 7, 427)
    # Timescale 30: two real minutes are one game hour.
    assert weather.advance_time(start, 120.0, 30.0) == {"hour": 10.0, "day": 16, "month": 7, "year": 427,
                                                        "days_passed": 0}
    late = weather.new_game_time(23.5, 31, 7, 427, 14)
    assert weather.advance_time(late, 60.0, 30.0) == {"hour": 0.0, "day": 1, "month": 8, "year": 427,
                                                      "days_passed": 15}
    new_year = weather.new_game_time(12.0, 31, 11, 427, 100)
    assert weather.advance_time(new_year, 3600.0, 60.0) == {"hour": 0.0, "day": 3, "month": 0, "year": 428,
                                                            "days_passed": 103}
    assert start == {"hour": 9.0, "day": 16, "month": 7, "year": 427, "days_passed": 0}
