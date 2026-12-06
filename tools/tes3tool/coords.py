"""Coordinate contract between Morrowind and Unreal (spec section 5.2)."""
from __future__ import annotations

import math

# 30.48 cm per foot / 21.3333 units per foot (OpenMW components/misc/constants.hpp)
UNITS_TO_CM = 1.42875
CELL_SIZE = 8192.0
# io_scene_mw imports NIF with scale_correction 0.01: one GLB unit is 100 Morrowind units
GLB_UNITS_PER_MW = 0.01

Vec3 = tuple[float, float, float]
Quat = tuple[float, float, float, float]  # x, y, z, w
Mat3 = tuple[Vec3, Vec3, Vec3]


def mw_to_ue_position(p: Vec3) -> Vec3:
    return (p[0] * UNITS_TO_CM, -p[1] * UNITS_TO_CM, p[2] * UNITS_TO_CM)


def ue_to_mw_position(p: Vec3) -> Vec3:
    return (p[0] / UNITS_TO_CM, -p[1] / UNITS_TO_CM, p[2] / UNITS_TO_CM)


def grid_of(mw: Vec3) -> tuple[int, int]:
    """Exterior cell that contains a Morrowind position."""
    return (math.floor(mw[0] / CELL_SIZE), math.floor(mw[1] / CELL_SIZE))


def mw_to_glb(p: Vec3) -> Vec3:
    """Cache GLB convention: what Blender's glTF exporter writes for a Z-up scene."""
    return (p[0] * GLB_UNITS_PER_MW, p[2] * GLB_UNITS_PER_MW, -p[1] * GLB_UNITS_PER_MW)


def glb_to_mw(g: Vec3) -> Vec3:
    return (g[0] / GLB_UNITS_PER_MW, -g[2] / GLB_UNITS_PER_MW, g[1] / GLB_UNITS_PER_MW)


def glb_to_ue(g: Vec3) -> Vec3:
    return mw_to_ue_position(glb_to_mw(g))


def _mul(a: Mat3, b: Mat3) -> Mat3:
    return tuple(
        tuple(sum(a[i][k] * b[k][j] for k in range(3)) for j in range(3)) for i in range(3)
    )  # type: ignore[return-value]


def _rot_x(a: float) -> Mat3:
    c, s = math.cos(a), math.sin(a)
    return ((1.0, 0.0, 0.0), (0.0, c, -s), (0.0, s, c))


def _rot_y(a: float) -> Mat3:
    c, s = math.cos(a), math.sin(a)
    return ((c, 0.0, s), (0.0, 1.0, 0.0), (-s, 0.0, c))


def _rot_z(a: float) -> Mat3:
    c, s = math.cos(a), math.sin(a)
    return ((c, -s, 0.0), (s, c, 0.0), (0.0, 0.0, 1.0))


def mw_rotation_matrix(rot_deg: Vec3) -> Mat3:
    """Column-vector rotation matrix of a Morrowind reference, in Morrowind axes.

    OpenMW components/misc/convert.hpp makeOsgQuat builds
    Quat(z, -Z) * Quat(y, -Y) * Quat(x, -X); OSG applies the left factor first,
    so v' = Rx(-x) * Ry(-y) * Rz(-z) * v.
    """
    rx, ry, rz = (math.radians(a) for a in rot_deg)
    return _mul(_rot_x(-rx), _mul(_rot_y(-ry), _rot_z(-rz)))


def mw_to_ue_rotation_matrix(rot_deg: Vec3) -> Mat3:
    """M * R * M with M = diag(1, -1, 1)."""
    r = mw_rotation_matrix(rot_deg)
    return tuple(
        tuple(r[i][j] * (-1.0 if (i == 1) != (j == 1) else 1.0) for j in range(3)) for i in range(3)
    )  # type: ignore[return-value]


def matrix_to_quat(m: Mat3) -> Quat:
    trace = m[0][0] + m[1][1] + m[2][2]
    if trace > 0.0:
        s = math.sqrt(trace + 1.0) * 2.0
        return ((m[2][1] - m[1][2]) / s, (m[0][2] - m[2][0]) / s, (m[1][0] - m[0][1]) / s, 0.25 * s)
    if m[0][0] > m[1][1] and m[0][0] > m[2][2]:
        s = math.sqrt(1.0 + m[0][0] - m[1][1] - m[2][2]) * 2.0
        return (0.25 * s, (m[0][1] + m[1][0]) / s, (m[0][2] + m[2][0]) / s, (m[2][1] - m[1][2]) / s)
    if m[1][1] > m[2][2]:
        s = math.sqrt(1.0 + m[1][1] - m[0][0] - m[2][2]) * 2.0
        return ((m[0][1] + m[1][0]) / s, 0.25 * s, (m[1][2] + m[2][1]) / s, (m[0][2] - m[2][0]) / s)
    s = math.sqrt(1.0 + m[2][2] - m[0][0] - m[1][1]) * 2.0
    return ((m[0][2] + m[2][0]) / s, (m[1][2] + m[2][1]) / s, 0.25 * s, (m[1][0] - m[0][1]) / s)


def mw_to_ue_quat(rot_deg: Vec3) -> Quat:
    return matrix_to_quat(mw_to_ue_rotation_matrix(rot_deg))


# The engine clamps the reference scale (OpenMW components/esm3/cellref.cpp).
MIN_SCALE, MAX_SCALE = 0.5, 2.0


def clamp_scale(scale: float) -> float:
    return min(max(scale, MIN_SCALE), MAX_SCALE)


def cell_origin_ue(grid_x: int, grid_y: int) -> Vec3:
    """Unreal position of the south-west corner of an exterior cell: where its terrain mesh stands."""
    return mw_to_ue_position((grid_x * CELL_SIZE, grid_y * CELL_SIZE, 0.0))


def player_yaw_ue(rot_z_deg: float) -> float:
    """Unreal yaw of a viewer with Morrowind rotation rot_z: facing (sin z, cos z) in Morrowind axes."""
    return rot_z_deg - 90.0
