import math

import pytest

import coords


def matmul(a, b):
    return tuple(tuple(sum(a[i][k] * b[k][j] for k in range(3)) for j in range(3)) for i in range(3))


def quat_rotate(q, v):
    x, y, z, w = q

    def cross(a, b):
        return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])

    t = tuple(2.0 * c for c in cross((x, y, z), v))
    u = cross((x, y, z), t)
    return tuple(v[i] + w * t[i] + u[i] for i in range(3))


def test_position_flips_y_and_scales():
    assert coords.mw_to_ue_position((100.0, 200.0, 300.0)) == pytest.approx((142.875, -285.75, 428.625))


def test_siltstrider_reference():
    pos = coords.mw_to_ue_position((-8799.990234375, -70530.578125, -123.5399398803711))
    assert pos == pytest.approx((-12572.986, 100770.563, -176.508), abs=0.01)
    quat = coords.mw_to_ue_quat((0.0, 0.0, 108.86192506730522))
    assert quat == pytest.approx((0.0, 0.0, 0.813415, 0.581683), abs=1e-6)


def test_identity_rotation():
    assert coords.mw_to_ue_quat((0.0, 0.0, 0.0)) == pytest.approx((0.0, 0.0, 0.0, 1.0))


def test_z_rotation_becomes_positive_yaw():
    half = math.radians(45.0) / 2.0
    assert coords.mw_to_ue_quat((0.0, 0.0, 45.0)) == pytest.approx((0.0, 0.0, math.sin(half), math.cos(half)))


def test_x_rotation_of_shack_plank():
    assert coords.mw_to_ue_quat((90.0, 0.0, 0.0)) == pytest.approx((0.707107, 0.0, 0.0, 0.707107), abs=1e-6)


def test_rotation_order_matches_openmw():
    combined = coords.mw_rotation_matrix((10.0, 20.0, 30.0))
    rx = coords.mw_rotation_matrix((10.0, 0.0, 0.0))
    ry = coords.mw_rotation_matrix((0.0, 20.0, 0.0))
    rz = coords.mw_rotation_matrix((0.0, 0.0, 30.0))
    expected = matmul(rx, matmul(ry, rz))
    for i in range(3):
        assert combined[i] == pytest.approx(expected[i])


def test_single_axis_rotations_are_clockwise():
    # Morrowind rotates clockwise: +90 about Z sends +X to -Y
    rz = coords.mw_rotation_matrix((0.0, 0.0, 90.0))
    assert tuple(rz[i][0] for i in range(3)) == pytest.approx((0.0, -1.0, 0.0), abs=1e-12)


@pytest.mark.parametrize("rot", [(10.0, 20.0, 30.0), (348.5, 28.6, 291.2), (180.0, 0.0, 0.0), (0.0, 180.0, 0.0)])
def test_quat_matches_matrix(rot):
    matrix = coords.mw_to_ue_rotation_matrix(rot)
    quat = coords.mw_to_ue_quat(rot)
    assert math.sqrt(sum(c * c for c in quat)) == pytest.approx(1.0)
    for v in ((1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0)):
        by_matrix = tuple(sum(matrix[i][j] * v[j] for j in range(3)) for i in range(3))
        assert quat_rotate(quat, v) == pytest.approx(by_matrix, abs=1e-9)


def test_glb_convention():
    assert coords.mw_to_glb((100.0, 200.0, 300.0)) == pytest.approx((1.0, 3.0, -2.0))
    assert coords.glb_to_mw(coords.mw_to_glb((10.0, 20.0, 30.0))) == pytest.approx((10.0, 20.0, 30.0))
    assert coords.glb_to_ue((1.0, 2.0, 3.0)) == pytest.approx((142.875, 428.625, 285.75))


def hamilton(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (
        aw * bx + ax * bw + ay * bz - az * by,
        aw * by - ax * bz + ay * bw + az * bx,
        aw * bz + ax * by - ay * bx + az * bw,
        aw * bw - ax * bx - ay * by - az * bz,
    )


def axis_quat(axis, degrees):
    half = math.radians(degrees) / 2.0
    q = [0.0, 0.0, 0.0, math.cos(half)]
    q[axis] = math.sin(half)
    return tuple(q)


def independent_ue_quat(rot):
    """The contract derived without the module: OpenMW applies Z, then Y, then X, each
    clockwise; mirroring the Y axis negates the X and Z components of the quaternion."""
    qx, qy, qz = axis_quat(0, -rot[0]), axis_quat(1, -rot[1]), axis_quat(2, -rot[2])
    x, y, z, w = hamilton(qx, hamilton(qy, qz))
    return (-x, y, -z, w)


def test_y_rotation_sign_is_pinned():
    # Clockwise about Y: +X turns up to +Z in Morrowind axes.
    ry = coords.mw_rotation_matrix((0.0, 90.0, 0.0))
    assert tuple(ry[i][0] for i in range(3)) == pytest.approx((0.0, 0.0, 1.0), abs=1e-12)
    assert coords.mw_to_ue_quat((0.0, 90.0, 0.0)) == pytest.approx((0.0, -0.707107, 0.0, 0.707107), abs=1e-6)


def test_x_rotation_sign_is_pinned():
    # Clockwise about X: +Y turns down to -Z in Morrowind axes.
    rx = coords.mw_rotation_matrix((90.0, 0.0, 0.0))
    assert tuple(rx[i][1] for i in range(3)) == pytest.approx((0.0, 0.0, -1.0), abs=1e-12)


@pytest.mark.parametrize(
    "rot",
    [
        (342.81, 28.65, 291.25),  # terrain_rock_bc_17 in Seyda Neen
        (8.48, 12.78, 30.83),  # chargen_plank
        (348.53, 0.0, 165.18),  # flora_bc_mushroom_04
    ],
)
def test_multi_axis_rotation_matches_independent_derivation(rot):
    actual = coords.mw_to_ue_quat(rot)
    expected = independent_ue_quat(rot)
    assert abs(sum(actual[i] * expected[i] for i in range(4))) == pytest.approx(1.0, abs=1e-9)


def test_ue_to_mw_is_the_inverse():
    for p in [(0.0, 0.0, 0.0), (-9295.8, -72851.8, 250.0), (1234.5, -678.25, -91.0)]:
        back = coords.ue_to_mw_position(coords.mw_to_ue_position(p))
        assert all(abs(a - b) < 1e-9 for a, b in zip(back, p))


def test_grid_of_floors_towards_minus_infinity():
    assert coords.grid_of((0.0, 0.0, 0.0)) == (0, 0)
    assert coords.grid_of((8191.9, 8192.0, 0.0)) == (0, 1)
    assert coords.grid_of((-0.1, -8192.0, 0.0)) == (-1, -1)
    assert coords.grid_of((-9295.8, -72851.8, 250.0)) == (-2, -9)
