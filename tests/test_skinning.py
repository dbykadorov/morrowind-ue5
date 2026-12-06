"""Skinning rules against values worked out by hand from the brief (OpenMW 0.48.0, riggeometry.cpp)."""
import pytest

import skinning as sk

# A rotation of 90 degrees around Z, stored row by row.
ROT90Z = [0.0, -1.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0]
NO_ROT = [1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0]


def xform(rotation, translation, scale):
    """A transform with the given rotation, translation and scale."""
    return {"rotation": list(rotation), "translation": list(translation), "scale": scale}


def test_apply_identity():
    assert sk.apply(sk.IDENTITY, (1.0, 2.0, 3.0)) == pytest.approx((1.0, 2.0, 3.0), abs=1e-9)


def test_apply_rotation_scale_translation():
    t = xform(ROT90Z, (10.0, 0.0, 0.0), 2.0)
    assert sk.apply(t, (1.0, 0.0, 0.0)) == pytest.approx((10.0, 2.0, 0.0), abs=1e-9)
    assert sk.apply(t, (0.0, 1.0, 0.0)) == pytest.approx((8.0, 0.0, 0.0), abs=1e-9)


def test_compose():
    outer = xform(ROT90Z, (10.0, 0.0, 0.0), 2.0)
    inner = xform(NO_ROT, (1.0, 1.0, 1.0), 3.0)
    v = (1.0, 0.0, 0.0)
    assert sk.apply(sk.compose(outer, inner), v) == pytest.approx((8.0, 8.0, 2.0), abs=1e-9)
    assert sk.apply(sk.compose(outer, inner), v) == pytest.approx(sk.apply(outer, sk.apply(inner, v)), abs=1e-9)
    assert sk.compose(outer, inner)["scale"] == pytest.approx(6.0, abs=1e-9)


def test_node_world():
    nodes = [{"parent": -1, "transform": xform(NO_ROT, (100.0, 0.0, 0.0), 1.0)},
             {"parent": 0, "transform": xform(NO_ROT, (0.0, 10.0, 0.0), 1.0)},
             {"parent": 1, "transform": xform(NO_ROT, (0.0, 0.0, 0.0), 2.0)}]
    assert sk.apply(sk.node_world(nodes, 2), (1.0, 0.0, 0.0)) == pytest.approx((102.0, 10.0, 0.0), abs=1e-9)
    assert sk.apply(sk.node_world(nodes, 0), (1.0, 0.0, 0.0)) == pytest.approx((101.0, 0.0, 0.0), abs=1e-9)


def test_skin_points_one_bone():
    bones = [{"world": xform(NO_ROT, (5.0, 0.0, 0.0), 1.0),
              "inv_bind": xform(NO_ROT, (0.0, -5.0, 0.0), 1.0),
              "weights": [(0, 1.0), (1, 0.5)]}]
    points = [(1.0, 1.0, 1.0), (2.0, 2.0, 2.0), (3.0, 3.0, 3.0)]
    got = sk.skin_points(points, bones)
    assert got[0] == pytest.approx((6.0, -4.0, 1.0), abs=1e-9)
    assert got[1] == pytest.approx((3.5, -1.5, 1.0), abs=1e-9)
    assert got[2] == pytest.approx((3.0, 3.0, 3.0), abs=1e-9)


def test_skin_points_two_bones():
    bones = [{"world": xform(NO_ROT, (5.0, 0.0, 0.0), 1.0),
              "inv_bind": xform(NO_ROT, (0.0, -5.0, 0.0), 1.0),
              "weights": [(0, 1.0), (1, 0.5)]},
             {"world": dict(sk.IDENTITY), "inv_bind": dict(sk.IDENTITY), "weights": [(1, 0.5)]}]
    points = [(1.0, 1.0, 1.0), (2.0, 2.0, 2.0), (3.0, 3.0, 3.0)]
    assert sk.skin_points(points, bones)[1] == pytest.approx((4.5, -0.5, 2.0), abs=1e-9)


def test_weight_totals():
    bones = [{"world": xform(NO_ROT, (5.0, 0.0, 0.0), 1.0),
              "inv_bind": xform(NO_ROT, (0.0, -5.0, 0.0), 1.0),
              "weights": [(0, 1.0), (1, 0.5)]},
             {"world": dict(sk.IDENTITY), "inv_bind": dict(sk.IDENTITY), "weights": [(1, 0.5)]}]
    assert sk.weight_totals(3, bones) == pytest.approx([1.0, 1.0, 0.0], abs=1e-9)


def test_max_distance():
    assert sk.max_distance([(0.0, 0.0, 0.0), (1.0, 1.0, 1.0)], [(0.0, 0.0, 0.0), (1.0, 1.0, 3.0)]) \
        == pytest.approx(2.0, abs=1e-9)
    assert sk.max_distance([], []) == pytest.approx(0.0, abs=1e-9)
    with pytest.raises(ValueError):
        sk.max_distance([(0.0, 0.0, 0.0)], [])


def test_identity_untouched():
    # Nothing above may change IDENTITY.
    assert sk.IDENTITY["rotation"] == [1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0]
    assert sk.IDENTITY["translation"] == [0.0, 0.0, 0.0]
    assert sk.IDENTITY["scale"] == 1.0
