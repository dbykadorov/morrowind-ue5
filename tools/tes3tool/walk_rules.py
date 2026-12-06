"""
Walk rules transcribed from MOVEMENT.md (OpenMW 0.48).
All lengths in Morrowind units, speeds in u/s.
"""
from __future__ import annotations

import math

# Constants from brief
GRAVITY = 8.96 * 69.99125109  # components/misc/constants.hpp:22, movementsolver.cpp:404
STEP_UP = 34.0  # components/misc/constants.hpp:39
STEP_DOWN = 62.0  # apps/openmw/mwphysics/constants.hpp:6
MAX_SLOPE_DEG = 46.0  # components/misc/constants.hpp:40
EYE_HEIGHT = 124.0  # apps/openmw/mwrender/camera.cpp:64
CAPSULE_RADIUS = 29.28  # player collision
CAPSULE_HALF_HEIGHT = 66.5  # player collision


def fatigue_term(g, cur, mx):
    # apps/openmw/mwmechanics/creaturestats.cpp:42-56
    norm = 1.0 if math.floor(mx) == 0 else max(0.0, cur / mx)
    return g["fFatigueBase"] - g["fFatigueMult"] * (1.0 - norm)


def walk_speed(g, speed_attr, norm_enc, sneaking):
    # apps/openmw/mwclass/npc.cpp:1471-1487
    w = g["fMinWalkSpeed"] + 0.01 * speed_attr * (g["fMaxWalkSpeed"] - g["fMinWalkSpeed"])
    w *= 1.0 - g["fEncumberedMoveEffect"] * norm_enc
    w = max(0.0, w)
    if sneaking:
        w *= g["fSneakSpeedMultiplier"]
    return w


def run_speed(g, speed_attr, athletics, norm_enc, sneaking=False):
    # apps/openmw/mwclass/npc.cpp:1489-1495
    ws = walk_speed(g, speed_attr, norm_enc, sneaking)
    return ws * (0.01 * athletics * g["fAthleticsRunBonus"] + g["fBaseRunMultiplier"])


def swim_speed(g, speed_attr, athletics, norm_enc, running, swift_swim=0.0, sneaking=False):
    # apps/openmw/mwclass/npc.cpp:1497-1508
    base = run_speed(g, speed_attr, athletics, norm_enc, sneaking) if running else walk_speed(g, speed_attr, norm_enc, sneaking)
    return base * (1.0 + 0.01 * swift_swim) * (g["fSwimRunBase"] + 0.01 * athletics * g["fSwimRunAthleticsMult"])


def jump_velocity(g, acrobatics, norm_enc, run_stance, fat_term, jump_effect=0.0):
    acrobatics_base = g["fJumpAcrobaticsBase"]
    acro_multiplier = g["fJumpAcroMultiplier"]
    encumbrance_base = g["fJumpEncumbranceBase"]
    encumbrance_multiplier = g["fJumpEncumbranceMultiplier"]

    curve_acrobatics = min(acrobatics, 50)
    curve_input = curve_acrobatics / 15.0

    above_cap_contribution = max(0, acrobatics - 50) * 3 * acro_multiplier

    curve_contribution = curve_input ** acro_multiplier
    jump_effect_contribution = jump_effect * 64.0

    raw_impulse = (
        acrobatics_base
        + curve_contribution
        + above_cap_contribution
        + jump_effect_contribution
    )

    load_factor = encumbrance_base + encumbrance_multiplier * (1 - norm_enc)
    loaded_impulse = raw_impulse * load_factor

    stance_factor = g["fJumpRunMultiplier"] if run_stance else 1.0
    stance_impulse = loaded_impulse * stance_factor

    final_impulse = stance_impulse * fat_term

    return (final_impulse + GRAVITY) / 3.0


def air_control_factor(g, acrobatics):
    # apps/openmw/mwmechanics/character.cpp:2068-2080
    return min(1.0, g["fJumpMoveBase"] + g["fJumpMoveMult"] * acrobatics / 100.0)


def default_player(gmst):
    # Default player: Speed 50, Athletics 30, Acrobatics 30, encumbrance 0, full fatigue, not sneaking, no SwiftSwim
    speed_attr = 50
    athletics = 30
    acrobatics = 30
    norm_enc = 0.0
    sneaking = False
    cur_fat = 100.0
    max_fat = 100.0
    fat_term = fatigue_term(gmst, cur_fat, max_fat)
    walk = walk_speed(gmst, speed_attr, norm_enc, sneaking)
    run = run_speed(gmst, speed_attr, athletics, norm_enc, sneaking)
    swim_walk = swim_speed(gmst, speed_attr, athletics, norm_enc, running=False, swift_swim=0.0, sneaking=False)
    swim_run = swim_speed(gmst, speed_attr, athletics, norm_enc, running=True, swift_swim=0.0, sneaking=False)
    jump_z = jump_velocity(gmst, acrobatics, norm_enc, run_stance=True, fat_term=fat_term, jump_effect=0.0)
    moving_jump_z = jump_z * 0.707  # apps/openmw/mwmechanics/character.cpp:2091
    ac_factor = air_control_factor(gmst, acrobatics)
    return {
        "walk_speed": walk,
        "run_speed": run,
        "swim_walk_speed": swim_walk,
        "swim_run_speed": swim_run,
        "jump_velocity": jump_z,
        "moving_jump_vertical": moving_jump_z,
        "moving_jump_horizontal": moving_jump_z,
        "air_control_factor": ac_factor,
        "gravity": GRAVITY,
        "step_up": STEP_UP,
        "step_down": STEP_DOWN,
        "max_slope_deg": MAX_SLOPE_DEG,
        "eye_height": EYE_HEIGHT,
        "capsule_radius": CAPSULE_RADIUS,
        "capsule_half_height": CAPSULE_HALF_HEIGHT,
    }
