"""Weather, time of day, sun and moons of Morrowind: the reference for Data/MwWeather and Data/MwGameTime.

The calculations follow OpenMW (tag openmw-0.48.0, apps/openmw/mwworld/weather.cpp); settings come from
fallback.py (config/fallback.cfg or Morrowind.ini). Colours are (r, g, b) floats in 0..1. Not carried over:
thunder and sounds.
"""
from __future__ import annotations

import math

import fallback

WEATHERS = ("Clear", "Cloudy", "Foggy", "Overcast", "Rain", "Thunderstorm", "Ashstorm", "Blight", "Snow", "Blizzard")
# Distant land fog factor and offset per weather (WeatherManager's addWeather calls).
DISTANT_FOG = ((1.0, 0.0), (0.9, 0.0), (0.2, 30.0), (0.7, 0.0), (0.5, 10.0), (0.5, 20.0), (0.2, 50.0), (0.2, 60.0),
               (0.5, 40.0), (0.16, 70.0))
# The particle effect of each weather, empty when it has none.
PARTICLE_EFFECTS = ("", "", "", "", "", "", "meshes\\ashcloud.nif", "meshes\\blightcloud.nif", "meshes\\snow.nif",
                    "meshes\\blizzard.nif")
RAIN_ALPHA_FACTOR = 0.6
# Red Mountain, the source of the ash and blight storms.
RED_MOUNTAIN = (25000.0, 70000.0)
DEFAULT_DIRECTION = (0.0, 1.0, 0.0)
NO_WEATHER = -1
MONTH_DAYS = (31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31)
WHITE = (1.0, 1.0, 1.0)


def lerp(a, b, factor: float):
    """a at factor 0, b at factor 1; numbers or tuples."""
    if isinstance(a, tuple):
        return tuple(x * (1.0 - factor) + y * factor for x, y in zip(a, b))
    return a * (1.0 - factor) + b * factor


def _color(settings: dict, key: str) -> tuple:
    return tuple(v / 255.0 for v in fallback.get_color(settings, key))


def time_settings(settings: dict) -> dict:
    """Hours of the day phases and the transition offsets of Sky, Ambient, Fog, Sun and Stars."""
    get = lambda key: fallback.get_float(settings, key)  # noqa: E731
    sunrise = get("Weather_Sunrise_Time")
    sunset = get("Weather_Sunset_Time")
    out = {
        "sunrise_time": sunrise,
        "sunset_time": sunset,
        "sunrise_duration": get("Weather_Sunrise_Duration"),
        "sunset_duration": get("Weather_Sunset_Duration"),
        "night_start": sunset + get("Weather_Sunset_Duration"),
        "night_end": sunrise,
        "day_start": sunrise + get("Weather_Sunrise_Duration"),
        "day_end": sunset,
        "hours_between_weather_changes": get("Weather_Hours_Between_Weather_Changes"),
        "transitions": {},
    }
    for kind in ("Sky", "Ambient", "Fog", "Sun"):
        out["transitions"][kind] = {
            "pre_sunrise": get("Weather_%s_Pre-Sunrise_Time" % kind),
            "post_sunrise": get("Weather_%s_Post-Sunrise_Time" % kind),
            "pre_sunset": get("Weather_%s_Pre-Sunset_Time" % kind),
            "post_sunset": get("Weather_%s_Post-Sunset_Time" % kind),
        }
    stars_post_sunset = get("Weather_Stars_Post-Sunset_Start")
    stars_pre_sunrise = get("Weather_Stars_Pre-Sunrise_Finish")
    stars_fading = get("Weather_Stars_Fading_Duration")
    out["stars_post_sunset_start"] = stars_post_sunset
    out["stars_fading_duration"] = stars_fading
    out["transitions"]["Stars"] = {
        "pre_sunrise": stars_pre_sunrise,
        "post_sunrise": stars_fading - stars_pre_sunrise,
        "pre_sunset": stars_post_sunset,
        "post_sunset": stars_fading - stars_post_sunset,
    }
    return out


def interpolate(values, hour: float, times: dict, kind: str):
    """The value of (sunrise, day, sunset, night) at a game hour (TimeOfDayInterpolator::getValue)."""
    sunrise_value, day_value, sunset_value, night_value = values
    t = times["transitions"][kind]
    night_end, night_start = times["night_end"], times["night_start"]
    day_start, day_end = times["day_start"], times["day_end"]
    if hour < night_end - t["pre_sunrise"] or hour > night_start + t["post_sunset"]:
        return night_value
    if hour <= day_start + t["post_sunrise"]:
        duration = day_start + t["post_sunrise"] - night_end + t["pre_sunrise"]
        middle = night_end - t["pre_sunrise"] + duration / 2.0
        if hour <= middle:
            factor = (middle - hour) / duration * 2.0 if duration > 0 else 0.0
            return lerp(sunrise_value, night_value, factor)
        factor = (hour - middle) / duration * 2.0 if duration > 0 else 1.0
        return lerp(sunrise_value, day_value, factor)
    if hour < day_end - t["pre_sunset"]:
        return day_value
    duration = night_start + t["post_sunset"] - day_end + t["pre_sunset"]
    middle = day_end - t["pre_sunset"] + duration / 2.0
    if hour <= middle:
        factor = (middle - hour) / duration * 2.0 if duration > 0 else 0.0
        return lerp(sunset_value, day_value, factor)
    factor = (hour - middle) / duration * 2.0 if duration > 0 else 1.0
    return lerp(sunset_value, night_value, factor)


def weather_table(settings: dict) -> list:
    """The ten weathers in id order, each a dict of its settings."""
    table = []
    for index, name in enumerate(WEATHERS):
        prefix = "Weather_%s_" % name
        phases = ("Sunrise", "Day", "Sunset", "Night")
        day_depth = fallback.get_float(settings, prefix + "Land_Fog_Day_Depth")
        table.append({
            "name": name,
            "cloud_texture": settings.get((prefix + "Cloud_Texture").lower(), ""),
            "sky": tuple(_color(settings, prefix + "Sky_%s_Color" % p) for p in phases),
            "fog": tuple(_color(settings, prefix + "Fog_%s_Color" % p) for p in phases),
            "ambient": tuple(_color(settings, prefix + "Ambient_%s_Color" % p) for p in phases),
            "sun": tuple(_color(settings, prefix + "Sun_%s_Color" % p) for p in phases),
            "land_fog_depth": (day_depth, day_depth, day_depth,
                               fallback.get_float(settings, prefix + "Land_Fog_Night_Depth")),
            "sun_disc_sunset": _color(settings, prefix + "Sun_Disc_Sunset_Color"),
            "wind_speed": fallback.get_float(settings, prefix + "Wind_Speed"),
            "cloud_speed": fallback.get_float(settings, prefix + "Cloud_Speed"),
            "glare_view": fallback.get_float(settings, prefix + "Glare_View"),
            "transition_delta": fallback.get_float(settings, prefix + "Transition_Delta"),
            "clouds_maximum_percent": fallback.get_float(settings, prefix + "Clouds_Maximum_Percent"),
            "distant_fog_factor": DISTANT_FOG[index][0],
            "distant_fog_offset": DISTANT_FOG[index][1],
            "rain_effect": fallback.get_float(settings, prefix + "Using_Precip") != 0,
            "rain_entrance_speed": fallback.get_float(settings, prefix + "Rain_Entrance_Speed"),
            "rain_max_raindrops": fallback.get_float(settings, prefix + "Max_Raindrops"),
            "rain_diameter": fallback.get_float(settings, prefix + "Rain_Diameter"),
            "rain_threshold": fallback.get_float(settings, prefix + "Rain_Threshold"),
            "rain_min_height": fallback.get_float(settings, prefix + "Rain_Height_Min"),
            "rain_max_height": fallback.get_float(settings, prefix + "Rain_Height_Max"),
            "particle_effect": PARTICLE_EFFECTS[index],
        })
    return table


def result(table: list, times: dict, weather_id: int, hour: float) -> dict:
    """What the sky and the lights show for one weather at a game hour (WeatherManager::calculateResult)."""
    w = table[weather_id]
    ambient = interpolate(w["ambient"], hour, times, "Ambient")
    out = {
        "cloud_texture": w["cloud_texture"],
        "next_cloud_texture": "",
        "cloud_blend_factor": 0.0,
        "cloud_speed": w["cloud_speed"],
        "glare_view": w["glare_view"],
        "wind_speed": w["wind_speed"],
        "night": hour < times["sunrise_time"]
        or hour > times["night_start"] + times["stars_post_sunset_start"] - times["stars_fading_duration"],
        "fog_depth": interpolate(w["land_fog_depth"], hour, times, "Fog"),
        "fog": interpolate(w["fog"], hour, times, "Fog"),
        "ambient": ambient,
        "sun": interpolate(w["sun"], hour, times, "Sun"),
        "sky": interpolate(w["sky"], hour, times, "Sky"),
        "night_fade": interpolate((0.0, 0.0, 0.0, 1.0), hour, times, "Stars"),
        "distant_fog_factor": w["distant_fog_factor"],
        "distant_fog_offset": w["distant_fog_offset"],
    }
    pre_sunset = times["transitions"]["Sun"]["pre_sunset"]
    day_end, night_end = times["day_end"], times["night_end"]
    if hour >= day_end - pre_sunset:
        factor = (hour - (day_end - pre_sunset)) / pre_sunset if pre_sunset > 0 else 1.0
        factor = min(1.0, factor)
        disc = lerp(WHITE, w["sun_disc_sunset"], factor)
        # Morrowind lit the disc with the ambient term too and clamped the sum.
        disc = tuple(min(1.0, c + c * a) for c, a in zip(disc, ambient))
    else:
        disc = WHITE
    if hour >= day_end:
        fade = min(1.0, (hour - day_end) / (times["night_start"] - day_end))
        alpha = 1.0 - fade * fade
    elif night_end <= hour <= night_end + times["sunrise_duration"] / 2.0:
        alpha = hour - night_end
    else:
        alpha = 1.0
    out["sun_disc"] = disc
    out["sun_disc_alpha"] = alpha
    return out


def transition_result(table: list, times: dict, current_id: int, next_id: int, factor: float, hour: float) -> dict:
    """Two weathers blended; factor 0 is the current one, 1 the next (calculateTransitionResult)."""
    current = result(table, times, current_id, hour)
    other = result(table, times, next_id, hour)
    out = dict(current)
    out["next_cloud_texture"] = other["cloud_texture"]
    # Without the setting the clouds blend as with 1.
    percent = table[next_id]["clouds_maximum_percent"]
    out["cloud_blend_factor"] = factor / percent if percent > 0 else factor
    for key in ("fog", "sun", "sky", "ambient", "sun_disc", "sun_disc_alpha", "fog_depth", "distant_fog_factor",
                "distant_fog_offset", "wind_speed", "cloud_speed", "glare_view", "night_fade"):
        out[key] = lerp(current[key], other[key], factor)
    return out


def precipitation(table: list, weather_id: int, rain_speed: float, storm_wind_speed: float) -> dict:
    """The rain and particle effect of one weather (WeatherManager::calculateResult)."""
    w = table[weather_id]
    return {
        "is_storm": w["wind_speed"] > storm_wind_speed,
        "particle_effect": w["particle_effect"],
        "rain_effect": w["rain_effect"],
        "rain_speed": rain_speed,
        "rain_entrance_speed": w["rain_entrance_speed"],
        "rain_max_raindrops": w["rain_max_raindrops"],
        "rain_diameter": w["rain_diameter"],
        "rain_min_height": w["rain_min_height"],
        "rain_max_height": w["rain_max_height"],
        "precipitation_alpha": 1.0,
    }


def precipitation_transition(table: list, current_id: int, next_id: int, factor: float, rain_speed: float,
                             storm_wind_speed: float) -> dict:
    """Precipitation while turning into a weather; factor 0 is the current one, 1 the next."""
    threshold = table[next_id]["rain_threshold"]
    # A weather without a threshold fades like one at 0.5.
    if threshold <= 0:
        threshold = 0.5
    if factor < threshold:
        out = precipitation(table, current_id, rain_speed, storm_wind_speed)
        out["precipitation_alpha"] = 1.0 - factor / threshold
    else:
        out = precipitation(table, next_id, rain_speed, storm_wind_speed)
        out["precipitation_alpha"] = (factor - threshold) / (1.0 - threshold)
    return out


def rain_rate(max_raindrops: float, entrance_speed: float) -> float:
    """Raindrops born per second (sky.cpp createRain and updateRainParameters)."""
    return max_raindrops / entrance_speed * 20


def rain_range(diameter: float, min_height: float, max_height: float) -> tuple:
    """The box the rain falls in: the diameter wide, the middle of the heights high."""
    return (diameter, diameter, (min_height + max_height) / 2)


def rain_velocity(wind_speed: float, rain_speed: float) -> dict:
    """The velocity of a drop and its tilt, by the wind (sky.cpp updateRainParameters)."""
    angle = -math.atan(wind_speed / 50.0)
    return {"angle": angle, "velocity": (0.0, rain_speed * math.sin(angle), -rain_speed / math.cos(angle))}


def particle_alpha(alpha: float, is_rain: bool) -> float:
    """The alpha of a particle effect; rain is dimmed by RAIN_ALPHA_FACTOR."""
    return alpha * RAIN_ALPHA_FACTOR if is_rain else alpha


def wrap_around(position, wrap_range) -> tuple:
    """Fold a position that left the box -wrap/2..wrap/2 back into it, per axis (sky.cpp WrapAroundOperator).

    math.fmod keeps the sign of the dividend, as C's fmod does, so the two folds are not symmetric.
    """
    out = []
    for pos, extent in zip(position, wrap_range):
        half = extent / 2.0
        if pos < -half:
            pos = half + math.fmod(pos - half, extent)
        elif pos > half:
            pos = math.fmod(pos + half, extent) - half
        out.append(pos)
    return tuple(out)


def storm_direction(particle_effect: str, player_x: float, player_y: float) -> tuple:
    """The direction of a storm (calculateStormDirection): from Red Mountain to the player in the ground plane
    for ash and blight, DEFAULT_DIRECTION otherwise. At the mountain itself it is zero, as osg normalize leaves it.
    """
    if particle_effect in ("meshes\\ashcloud.nif", "meshes\\blightcloud.nif"):
        x = player_x - RED_MOUNTAIN[0]
        y = player_y - RED_MOUNTAIN[1]
        length = math.hypot(x, y)
        if length > 0:
            return (x / length, y / length, 0.0)
        return (0.0, 0.0, 0.0)
    return DEFAULT_DIRECTION


def wind_target(base_wind_speed: float) -> float:
    """The wind speed the wind tries to reach (calculateWindSpeed)."""
    return min(8.0 * base_wind_speed, 70.0)


def wind_step(base_wind_speed: float, has_rain: bool, current_speed: float, roll: float) -> float:
    """The wind speed after one update; roll is the random value in 0..1 the caller drew.

    Rain halves the change, and a step outside half to twice the target is dropped.
    """
    target = wind_target(base_wind_speed)
    if current_speed == 0:
        current_speed = target
    multiplier = 1.0 if not has_rain else 0.5
    updated = (roll - 0.5) * multiplier * target + current_speed
    if updated > 0.5 * target and updated < 2 * target:
        current_speed = updated
    return current_speed


def sun_state(times: dict, hour: float) -> dict:
    """Where the sun stands: a unit-less vector towards it (x east, y north, z up), night flag, glare fade."""
    sunrise = times["sunrise_time"]
    night_start = times["night_start"]
    adjusted_hour = hour + 24.0 if hour < sunrise else hour
    adjusted_night_start = night_start + 24.0 if night_start < sunrise else night_start
    is_night = adjusted_hour >= adjusted_night_start
    day_duration = adjusted_night_start - sunrise
    night_duration = 24.0 - day_duration
    if not is_night:
        theta = math.pi * (adjusted_hour - sunrise) / day_duration
    else:
        theta = math.pi - math.pi * (adjusted_hour - adjusted_night_start) / night_duration
    peak = sunrise + (night_start - sunrise) / 2.0
    if hour < sunrise or hour > night_start:
        glare_fade = 0.0
    elif hour < peak:
        glare_fade = 1.0 - (peak - hour) / (peak - sunrise)
    else:
        glare_fade = 1.0 - (hour - peak) / (night_start - peak)
    return {
        # -0.268 is about tan(-15 degrees): the sun runs east to west at a fixed angle from overhead.
        "position": (math.cos(theta), -0.268, math.sin(theta)),
        "is_night": is_night,
        "disc_visible": not (hour >= night_start or hour <= sunrise),
        "glare_fade": glare_fade,
    }


def choose_weather(chances, roll: int) -> int:
    """The weather of a region for a roll in 1..100; 0 when the chances do not reach the roll."""
    total = 0
    for index, chance in enumerate(chances):
        total += chance
        if roll <= total:
            return index
    return 0


def new_transition_state(weather_id: int = 0) -> dict:
    return {"current": weather_id, "next": NO_WEATHER, "queued": NO_WEATHER, "factor": 0.0}


def add_transition(state: dict, weather_id: int) -> dict:
    result = dict(state)

    is_running = state["next"] != NO_WEATHER
    active_destination = state["next"] if is_running else state["current"]

    if weather_id == active_destination:
        return result

    if not is_running:
        result["next"] = weather_id
        result["factor"] = 1.0
    else:
        result["queued"] = weather_id

    return result


def step_transition(state: dict, table: list, real_seconds: float) -> dict:
    result = dict(state)

    if state["next"] == NO_WEATHER:
        result["queued"] = NO_WEATHER
        return result

    target_delta = table[state["next"]]["transition_delta"]
    remaining_factor = state["factor"] - (real_seconds * target_delta)

    if not remaining_factor <= 0.0:
        result["factor"] = remaining_factor
        return result

    old_next = state["next"]
    old_queued = state["queued"]

    result["current"] = old_next
    result["next"] = old_queued
    result["queued"] = NO_WEATHER

    if old_queued == NO_WEATHER:
        result["factor"] = 0.0
    else:
        leftover_wall_seconds = -(remaining_factor / target_delta)
        queued_delta = table[old_queued]["transition_delta"]
        staged_factor = 1.0 - (leftover_wall_seconds * queued_delta)
        result["factor"] = staged_factor

    return result


def state_result(table: list, times: dict, state: dict, hour: float) -> dict:
    """The result of a transition state at a game hour."""
    if state["next"] == NO_WEATHER:
        return result(table, times, state["current"], hour)
    return transition_result(table, times, state["current"], state["next"], 1.0 - state["factor"], hour)


def moon_settings(settings: dict, name: str) -> dict:
    """Settings of a moon: "Masser" or "Secunda"."""
    get = lambda key: fallback.get_float(settings, "Moons_%s_%s" % (name, key))  # noqa: E731
    return {
        "fade_in_start": get("Fade_In_Start"), "fade_in_finish": get("Fade_In_Finish"),
        "fade_out_start": get("Fade_Out_Start"), "fade_out_finish": get("Fade_Out_Finish"),
        "axis_offset": get("Axis_Offset"),
        # A moon must be able to cross the sky within a day.
        "speed": min(get("Speed"), 180.0 / 23.0),
        "daily_increment": get("Daily_Increment"),
        "fade_start_angle": get("Fade_Start_Angle"), "fade_end_angle": get("Fade_End_Angle"),
        "shadow_early_fade_angle": get("Moon_Shadow_Early_Fade_Angle"),
    }


def _moon_rise_hour(moon: dict, days_passed: int) -> float:
    # The start date of the game is 16 Last Seed.
    return moon["daily_increment"] + math.fmod((days_passed - 1 + 16) * moon["daily_increment"], 24.0)


def _moon_rotation(moon: dict, hours: float) -> float:
    return 15.0 * moon["speed"] * hours


def moon_state(moon: dict, days_passed: int, hour: float) -> dict:
    """Angle above the rise horizon (degrees), phase 0..7, shadow blend and alpha (MoonModel::calculateState)."""
    rise_today = _moon_rise_hour(moon, days_passed)
    angle = 0.0
    if hour < rise_today:
        rise_yesterday = _moon_rise_hour(moon, days_passed - 1)
        if rise_yesterday < 24.0:
            angle_yesterday = _moon_rotation(moon, 24.0 - rise_yesterday)
            if angle_yesterday < 180.0:
                angle = _moon_rotation(moon, hour) + angle_yesterday
    else:
        angle = _moon_rotation(moon, hour - rise_today)
    if angle >= 180.0:
        angle = 0.0
    # A three day phase cycle; before today's rise the moon still shows yesterday's phase.
    phase = (days_passed // 3) % 8 if hour < rise_today else ((days_passed + 1) // 3) % 8

    fade_start, fade_end = moon["fade_start_angle"], moon["fade_end_angle"]
    fade_angle = fade_start - fade_end
    fade_end_2 = 180.0 - fade_end
    fade_start_2 = 180.0 - fade_start
    if fade_end <= angle < fade_start:
        shadow_blend = (angle - fade_end) / fade_angle
    elif fade_start <= angle < fade_start_2:
        shadow_blend = 1.0
    elif fade_start_2 <= angle < fade_end_2:
        shadow_blend = (fade_end_2 - angle) / fade_angle
    else:
        shadow_blend = 0.0

    if moon["fade_out_start"] <= hour < moon["fade_out_finish"]:
        hourly_alpha = (moon["fade_out_finish"] - hour) / (moon["fade_out_finish"] - moon["fade_out_start"])
    elif moon["fade_out_finish"] <= hour < moon["fade_in_start"]:
        hourly_alpha = 0.0
    elif moon["fade_in_start"] <= hour < moon["fade_in_finish"]:
        hourly_alpha = (hour - moon["fade_in_start"]) / (moon["fade_in_finish"] - moon["fade_in_start"])
    else:
        hourly_alpha = 1.0

    early = moon["shadow_early_fade_angle"]
    early_1 = fade_end - early
    early_2 = fade_end_2 + early
    if early_1 <= angle < fade_end:
        early_alpha = (angle - early_1) / early
    elif fade_end <= angle < fade_end_2:
        early_alpha = 1.0
    elif fade_end_2 <= angle < early_2:
        early_alpha = (early_2 - angle) / early
    else:
        early_alpha = 0.0
    return {"angle": angle, "axis_offset": moon["axis_offset"], "phase": phase, "shadow_blend": shadow_blend,
            "alpha": early_alpha * hourly_alpha}


def new_game_time(hour: float, day: int, month: int, year: int, days_passed: int = 0) -> dict:
    """day is 1-based, month 0-based (7 is Last Seed)."""
    return {"hour": hour, "day": day, "month": month, "year": year, "days_passed": days_passed}


def advance_time(time: dict, real_seconds: float, timescale: float) -> dict:
    """Game time after real seconds: timescale game seconds pass per real second."""
    out = dict(time)
    out["hour"] += real_seconds * timescale / 3600.0
    while out["hour"] >= 24.0:
        out["hour"] -= 24.0
        out["days_passed"] += 1
        out["day"] += 1
        if out["day"] > MONTH_DAYS[out["month"] % 12]:
            out["day"] = 1
            out["month"] += 1
            if out["month"] > 11:
                out["month"] = 0
                out["year"] += 1
    return out
