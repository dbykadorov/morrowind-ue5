"""Pure rules of how the sky is drawn (OpenMW 0.48.0, apps/openmw/mwrender/skyutil.cpp)."""
from __future__ import annotations

import math

# Moon phases in id order (the phase number of weather.moon_state).
PHASES = ("full", "three_wan", "half_wan", "one_wan", "new", "one_wax", "half_wax", "three_wax")
# The sun and the moons are quads this far from the camera, in sky units.
BODY_DISTANCE = 1000.0
# The side of the sun's quad, in sky units; a moon's is this times its size setting / 125.
BODY_SIZE = 450.0

MOONS = ("Masser", "Secunda")
MOON_CIRCLE_TEXTURES = {"Masser": "textures/tx_mooncircle_full_m.dds", "Secunda": "textures/tx_mooncircle_full_s.dds"}


def vertex_alpha(kind: str, index: int, original_red=None) -> float:
    """Alpha of vertex number index of a sky mesh."""
    if kind == "atmosphere":
        # Every second vertex is on the bottom row.
        return 0.0 if index % 2 else 1.0
    if kind == "clouds":
        if 49 <= index <= 64:
            return 0.0
        if 33 <= index <= 48:
            return 0.25098
        return 1.0
    if kind == "stars":
        if original_red is None:
            # The mesh has no vertex colours.
            return 1.0
        return 1.0 if original_red == 1.0 else 0.0
    raise ValueError("unknown sky mesh kind: %r" % kind)


def moon_texture(moon: str, phase: int) -> str:
    """Texture file of a moon in the given phase."""
    if moon.lower() not in [m.lower() for m in MOONS]:
        raise ValueError("unknown moon: %r" % moon)
    if not 0 <= phase <= 7:
        raise ValueError("phase out of range: %r" % phase)
    return "textures/tx_%s_%s.dds" % (moon.lower(), PHASES[phase])


def moon_circle_texture(moon: str) -> str:
    """Texture file of the halo drawn around a moon."""
    key = next((m for m in MOONS if m.lower() == moon.lower()), None)
    if key is None:
        raise ValueError("unknown moon: %r" % moon)
    return MOON_CIRCLE_TEXTURES[key]


def moon_direction(angle_deg: float, axis_offset_deg: float) -> tuple:
    """Unit vector towards a moon (x east, y north, z up)."""
    a = math.radians(angle_deg)
    b = math.radians(axis_offset_deg)
    # (0, 1, 0) turned around X by a, then around Z by b.
    return (-math.cos(a) * math.sin(b), math.cos(a) * math.cos(b), math.sin(a))


def moon_size(size_setting: float) -> float:
    """Side of a moon's quad for the given size setting."""
    return BODY_SIZE * size_setting / 125.0


def body_angular_size_deg(size: float) -> float:
    """Angle in degrees covered by a quad of side size at BODY_DISTANCE."""
    return math.degrees(2 * math.atan(size / 2 / BODY_DISTANCE))


def cloud_scroll(timer: float, real_seconds: float, cloud_speed: float) -> float:
    """Cloud animation timer after real seconds (the V texture coordinate is shifted by minus it)."""
    return timer + real_seconds * cloud_speed * 0.003


def stars_roll(roll_rad: float, real_seconds: float, timescale: float) -> float:
    """Roll of the star dome around the up axis after real seconds."""
    return roll_rad + timescale * real_seconds * 2 * math.pi / (3600 * 96)


def cloud_color(fog: tuple) -> tuple:
    """Cloud colour: each fog component plus 0.13, not clamped."""
    return tuple(c + 0.13 for c in fog)
