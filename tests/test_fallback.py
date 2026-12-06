from pathlib import Path

import fallback

CFG_TEXT = "\n".join([
    "fallback=Weather_Clear_Sky_Day_Color,095,135,203",
    "fallback=Weather_Sunrise_Time,6",
    "fallback=LightAttenuation_UseConstant",
    "fallback=,EmptyKey",
    "Weather_Sunrise_Time,6",
    "fallback=Weather_Sunrise_Time,7",
])

# Hand-written: the colour line keeps its commas, the last Sunrise_Time line wins, the other three are ignored.
CFG_EXPECTED = {
    "weather_clear_sky_day_color": "095,135,203",
    "weather_sunrise_time": "7",
}

INI_TEXT = "\n".join([
    "; a comment",
    "BeforeAnySection=ignored",
    "[Weather Clear]",
    "Sky Day Color=095,135,203",
    "[General]",
    "Sunrise Time=6",
    "Test Value=a=b",
])

INI_EXPECTED = {
    "weather_clear_sky_day_color": "095,135,203",
    "general_sunrise_time": "6",
    "general_test_value": "a=b",
}


def test_fallback_cfg_lines():
    assert fallback.parse_fallback_cfg(CFG_TEXT) == CFG_EXPECTED


def test_morrowind_ini_sections():
    assert fallback.parse_morrowind_ini(INI_TEXT) == INI_EXPECTED


def test_merged_override_wins_and_base_is_not_changed():
    base = {"weather_sunrise_time": "6", "weather_clear_sky_day_color": "095,135,203"}
    override = {"weather_sunrise_time": "7", "general_sunrise_time": "6"}
    assert fallback.merged(base, override) == {
        "weather_sunrise_time": "7",
        "weather_clear_sky_day_color": "095,135,203",
        "general_sunrise_time": "6",
    }
    assert base == {"weather_sunrise_time": "6", "weather_clear_sky_day_color": "095,135,203"}


def test_get_float():
    settings = {"weather_sunrise_time": "6", "fhalf": ".5", "bad": "abc"}
    assert fallback.get_float(settings, "fHALF") == 0.5
    assert fallback.get_float(settings, "WEATHER_SUNRISE_TIME") == 6.0
    assert fallback.get_float(settings, "MISSING") == 0.0
    assert fallback.get_float(settings, "BAD", 1.5) == 1.5


def test_get_color():
    settings = {
        "weather_clear_sky_day_color": "095,135,203",
        "spaced": " 95 , 135 , 203 ",
        "two_parts": "1,2",
        "bad_part": "1,x,3",
    }
    assert fallback.get_color(settings, "Weather_Clear_Sky_Day_Color") == (95, 135, 203)
    assert fallback.get_color(settings, "spaced") == (95, 135, 203)
    assert fallback.get_color(settings, "two_parts") == (0, 0, 0)
    assert fallback.get_color(settings, "bad_part", (1, 2, 3)) == (1, 2, 3)
    assert fallback.get_color(settings, "missing") == (0, 0, 0)


def test_load_cfg_file_alone(tmp_path):
    cfg = tmp_path / "fallback.cfg"
    cfg.write_text(CFG_TEXT, encoding="utf-8")
    assert fallback.load(cfg) == CFG_EXPECTED
    # An ini path that does not exist leaves the cfg dict alone
    assert fallback.load(cfg, tmp_path / "Morrowind.ini") == CFG_EXPECTED


def test_load_ini_replaces_one_key(tmp_path):
    cfg = tmp_path / "fallback.cfg"
    ini = tmp_path / "Morrowind.ini"
    cfg.write_text(CFG_TEXT, encoding="utf-8")
    ini.write_text("[Weather Clear]\nSky Day Color=100,140,210\n", encoding="latin-1")
    assert fallback.load(cfg, ini) == {
        "weather_clear_sky_day_color": "100,140,210",
        "weather_sunrise_time": "7",
    }


def test_real_config_fallback_cfg():
    path = Path(__file__).resolve().parent.parent / "config" / "fallback.cfg"
    settings = fallback.load(path)
    assert len(settings) > 300
    assert fallback.get_color(settings, "Weather_Clear_Sky_Day_Color") == (80, 125, 200)
    assert fallback.get_float(settings, "Weather_Sunrise_Time") == 6.5
