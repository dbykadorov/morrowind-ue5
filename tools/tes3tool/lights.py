"""OpenMW light rules for Morrowind point lights: attenuation, falloff and flicker/pulse.

Attenuation and intensity are carried over from OpenMW (ADR 0002), tag openmw-0.48.0; the C++ twin is
unreal/Source/MorrowindUE/Private/Data/MwLight.cpp and tests/runtime_fixtures.py writes the shared golden file.
The flicker/pulse animation is a smooth, bounded procedural design: a gentle pulse and a layered flicker
that stay within the compatibility ceiling below.
"""
from __future__ import annotations

import math

from esm_reader import LIGHT_FLAGS

# files/openmw.cfg:18-28 (fallback= LightAttenuation_*): the Morrowind.ini defaults. Linear only, method 1.
USE_CONSTANT = False
USE_LINEAR = True
USE_QUADRATIC = False
CONSTANT_VALUE = 0.0
LINEAR_VALUE = 3.0
QUADRATIC_VALUE = 16.0
LINEAR_RADIUS_MULT = 1.0
QUADRATIC_RADIUS_MULT = 1.0
LINEAR_METHOD = 1
QUADRATIC_METHOD = 2
OUT_QUAD_IN_LIN = False

# files/settings-default.cfg:470 "light bounds multiplier = 1.65": scales the CPU culling bound of a light
# (components/sceneutil/lightmanager.cpp:1149). It does not shape the brightness falloff.
BOUNDS_MULTIPLIER = 1.65
# files/shaders/lighting.glsl:32 and lighting_util.glsl:80,83: the shader drops a light beyond 2 * radius,
# where the smooth cutoff has reached zero.
CUTOFF_RADIUS_FACTOR = 2.0

# Compatibility ceiling for the procedural flicker/pulse curves; actual peaks are lower
# (flicker peaks at 1.02, pulse at 1.0).
MAX_BRIGHTNESS = 1.1

FLICKER = LIGHT_FLAGS["flicker"]
FLICKER_SLOW = LIGHT_FLAGS["flicker_slow"]
PULSE = LIGHT_FLAGS["pulse"]
PULSE_SLOW = LIGHT_FLAGS["pulse_slow"]


def attenuation(radius: float, is_exterior: bool = False) -> tuple[float, float, float]:
    """Constant, linear, quadratic attenuation of a light of the given radius.

    components/sceneutil/lightutil.cpp:46-86 (configureLight). Method 1 divides the value by the radius,
    method 2 by its square; method 0 uses the value as is; a zero radius gives 0.01.
    """
    constant = linear = quadratic = 0.0
    if USE_CONSTANT:
        constant = CONSTANT_VALUE
    if USE_LINEAR:
        linear = LINEAR_VALUE if LINEAR_METHOD == 0 else 0.01
        r = radius * LINEAR_RADIUS_MULT
        if r and LINEAR_METHOD in (1, 2):
            linear = LINEAR_VALUE / r ** LINEAR_METHOD
    if USE_QUADRATIC and (not OUT_QUAD_IN_LIN or is_exterior):
        quadratic = QUADRATIC_VALUE if QUADRATIC_METHOD == 0 else 0.01
        r = radius * QUADRATIC_RADIUS_MULT
        if r and QUADRATIC_METHOD in (1, 2):
            quadratic = QUADRATIC_VALUE / r ** QUADRATIC_METHOD
    return constant, linear, quadratic


def _quickstep(x: float) -> float:
    """files/shaders/lighting_util.glsl:1-7."""
    x = min(max(x, 0.0), 1.0)
    x = 1.0 - x * x
    return 1.0 - x * x


def intensity_at(radius: float, distance: float) -> float:
    """Share of the light's brightness at a distance (Morrowind units).

    files/shaders/lighting.glsl:32-37 (nothing beyond 2 * radius) and lighting_util.glsl:76-83:
    clamp(1 / (c + l*d + q*d*d), 0, 1) * (1 - quickstep(d / radius - 1)).
    """
    if radius <= 0.0 or distance > radius * CUTOFF_RADIUS_FACTOR:
        return 0.0
    c, l, q = attenuation(radius)
    denominator = c + l * distance + q * distance * distance
    # 1 / 0 is +inf in GLSL and clamps to 1
    illumination = 1.0 if denominator <= 0.0 else min(max(1.0 / denominator, 0.0), 1.0)
    return illumination * (1.0 - _quickstep(distance / radius - 1.0))


def _light_type(flags: int) -> int:
    """components/sceneutil/lightutil.cpp:130-137: later flags override earlier ones. 0 steady, else the flag."""
    kind = 0
    for bit in (FLICKER, FLICKER_SLOW, PULSE, PULSE_SLOW):
        if flags & bit:
            kind = bit
    return kind


class LightFlicker:
    """Procedural flicker/pulse state of one light: a smooth, bounded animation.

    `phase` is the fractional phase (0 for non-finite input). Time never runs backwards: an earlier or
    non-finite time leaves the latest time unchanged.
    """

    def __init__(self, flags: int, phase: float):
        self.kind = _light_type(flags)
        self.phase = phase % 1.0 if math.isfinite(phase) else 0.0
        self.latest = 0.0

    def advance(self, time_s: float) -> float:
        """Brightness multiplier at time_s seconds since the light appeared; steady lights give 1.0."""
        if math.isfinite(time_s) and time_s > self.latest:
            self.latest = time_s
        if self.kind == 0:
            return 1.0
        t = math.fmod(self.latest * (0.5 if self.kind in (FLICKER_SLOW, PULSE_SLOW) else 1.0), 10.0)
        if self.kind in (PULSE, PULSE_SLOW):
            return 0.80 + 0.20 * math.cos(math.tau * (t + self.phase))
        return (
            0.82
            + 0.11 * math.cos(math.tau * (1.7 * t + self.phase))
            + 0.06 * math.cos(math.tau * (3.7 * t + 2.0 * self.phase + 0.17))
            + 0.03 * math.cos(math.tau * (7.3 * t + 3.0 * self.phase + 0.41))
        )


def brightness(flags: int, time_s: float, phase: float) -> float:
    """Sample the light multiplier at time_s with the supplied phase."""
    return LightFlicker(flags, phase).advance(time_s)
