"""
Pure rules of how sounds are played (OpenMW 0.48.0, apps/openmw/mwsound, mwworld/weather.cpp,
mwclass/door.cpp, mwclass/npc.cpp). Every random number is a parameter: these functions use no randomness.
"""
from __future__ import annotations

import math

# Game settings (GMST) of Morrowind.esm that scale the ranges of a sound.
DEFAULT_MIN_DISTANCE = 5.0       # fAudioDefaultMinDistance
DEFAULT_MAX_DISTANCE = 40.0      # fAudioDefaultMaxDistance
MIN_DISTANCE_MULT = 20.0         # fAudioMinDistanceMult
MAX_DISTANCE_MULT = 50.0         # fAudioMaxDistanceMult
# With the listener under water: gain and pitch of the sounds of the world.
UNDERWATER_GAIN = 0.9
UNDERWATER_PITCH = 0.7


def sound_params(volume: int, min_range: int, max_range: int) -> dict:
    """Gain and distances of a SOUN record given its three bytes."""
    gain = 10.0 ** ((volume / 255.0 * 3348.0 - 3348.0) / 2000.0)
    if min_range == 0 and max_range == 0:
        min_range, max_range = DEFAULT_MIN_DISTANCE, DEFAULT_MAX_DISTANCE
    min_distance = min_range * MIN_DISTANCE_MULT
    max_distance = max_range * MAX_DISTANCE_MULT
    min_distance = max(min_distance, 1.0)
    max_distance = max(min_distance, max_distance)
    return {"volume": gain, "min_distance": min_distance, "max_distance": max_distance}


def attenuation(distance: float, min_distance: float, max_distance: float) -> float:
    """Gain of a sound at a distance: full volume inside the near range, inverse distance beyond it."""
    if distance > max_distance:
        return 0.0
    return min_distance / max(distance, min_distance)


def region_sound_delay(min_time: float, max_time: float, roll: float) -> float:
    """Seconds to the next sound of a region for a roll in 0..1."""
    return min_time + (max_time - min_time) * roll


def region_sound_tick(state: dict, seconds: float, min_time: float, max_time: float, roll: float) -> tuple:
    """One frame of the region sound timer; returns (new_state, due) and does not change the input dict."""
    new_state = {"time_passed": state["time_passed"] + seconds, "time_to_next": state["time_to_next"]}
    if new_state["time_passed"] < new_state["time_to_next"]:
        return (new_state, False)
    new_state["time_to_next"] = region_sound_delay(min_time, max_time, roll)
    new_state["time_passed"] = 0.0
    return (new_state, True)


def region_sound_pick(sounds: list, roll: int) -> str:
    """Sound of a region list chosen by an integer roll (list of (sound_id, chance) in file order)."""
    pos = 0
    for sound_id, chance in sounds:
        if roll - pos < chance:
            return sound_id
        pos += chance
    return ""


def region_sound_dice(sounds: list) -> int:
    """Size of the dice for a region sound roll."""
    return max(sum(chance for _, chance in sounds), 100)


def weather_loop_sound(settings: dict, weather: str) -> str:
    """Looped sound of a weather, taken from the settings of weather_<name>_."""
    p = "weather_" + weather.lower() + "_"
    if (settings.get(p + "using_precip") or "").strip() == "1":
        value = (settings.get(p + "rain_loop_sound_id") or "").strip() or "rain"
    else:
        value = (settings.get(p + "ambient_loop_sound_id") or "").strip()
    if value.lower() == "none":
        return ""
    return value


def weather_loop_volume(factor: float, rain_threshold: float) -> tuple:
    """Which weather loop is heard and with which volume during a change of weather (factor 0..1)."""
    threshold = rain_threshold if rain_threshold > 0 else 0.5
    if factor < threshold:
        return ("current", 1.0 - factor / threshold)
    return ("next", (factor - threshold) / (1.0 - threshold))


def thunder_chance(ratio: float, seconds: float, frequency: float, threshold: float) -> float:
    """Chance of a thunder strike in one frame of a thunderstorm."""
    return (frequency * 10.0 / 60.0) * seconds * ((ratio - threshold) / (1.0 - threshold))


def thunder_step(
    flash: float,
    ratio: float,
    seconds: float,
    frequency: float,
    threshold: float,
    decrement: float,
    roll: float,
    distance: int,
) -> tuple:
    """One frame of a thunderstorm; returns (new_flash, sound_index) or (new_flash, None) without a strike."""
    if ratio >= threshold and frequency > 0:
        flash = 0.0 if decrement * seconds > flash else flash - decrement * seconds
        if roll <= thunder_chance(ratio, seconds, frequency, threshold):
            flash += 1.0 - distance * 0.25
            return (flash, distance)
        return (flash, None)
    return (0.0, None)


def footstep_sound(left: bool, flying: bool, swimming: bool, in_water: bool, on_ground: bool) -> str:
    """Sound of one step of a creature, checked in the order flying, swimming, water, ground."""
    side = "Left" if left else "Right"
    if flying:
        return ""
    if swimming:
        return "Swim " + side
    if in_water:
        return "FootWater" + side
    if on_ground:
        return "FootBare" + side
    return ""


def steps_due(travelled_before: float, travelled_after: float, stride: float) -> int:
    """Number of steps played between two travelled distances."""
    if stride <= 0:
        return 0
    return math.floor(travelled_after / stride) - math.floor(travelled_before / stride)


def next_track(tracklist: list, file_count: int, last_played: int, roll: int) -> tuple:
    """Next music track of a round; returns (track, new_tracklist) and does not change the input list."""
    if file_count <= 0:
        return (-1, [])
    remaining = list(tracklist)
    if not remaining:
        remaining = list(range(file_count))
    i = roll % len(remaining)
    if remaining[i] == last_played:
        i = (i + 1) % len(remaining)
    track = remaining[i]
    remaining[i] = remaining[-1]
    remaining.pop()
    return (track, remaining)


def door_sound_offset(opening: bool, angle_deg: float) -> float:
    """Share 0..1 of a door sound where the playback starts for the given angle."""
    if opening:
        return angle_deg / 90.0
    return max(1.0 - angle_deg / 90.0, 0.0)


def underwater(gain: float, pitch: float) -> tuple:
    """Gain and pitch of a sound heard by a listener under water."""
    return (gain * UNDERWATER_GAIN, pitch * UNDERWATER_PITCH)
