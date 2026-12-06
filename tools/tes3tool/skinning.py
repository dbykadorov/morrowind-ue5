"""Pure rules of how a skinned NIF shape places its vertices (OpenMW 0.48.0,
components/sceneutil/riggeometry.cpp, components/nifosg/nifloader.cpp).

A transform is a dict {"rotation": [r0..r8], "translation": [tx, ty, tz], "scale": s}; the rotation is a
3x3 matrix stored row by row and it maps a point v to R v * s + T.
"""
from __future__ import annotations

import math

# The transform that changes nothing; no function below modifies it or any transform it is given.
IDENTITY = {"rotation": [1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0],
            "translation": [0.0, 0.0, 0.0],
            "scale": 1.0}


def _rotation(t: dict) -> list:
    """The nine numbers of a transform's rotation, identity when it has none."""
    return [float(c) for c in t.get("rotation", IDENTITY["rotation"])]


def _translation(t: dict) -> tuple:
    """A transform's translation as a tuple of three floats."""
    return tuple(float(c) for c in t.get("translation", IDENTITY["translation"]))


def _scale(t: dict) -> float:
    """A transform's uniform scale."""
    return float(t.get("scale", IDENTITY["scale"]))


def apply(t: dict, v: tuple) -> tuple:
    """The point v mapped by the transform t."""
    r = _rotation(t)
    s = _scale(t)
    tx, ty, tz = _translation(t)
    x, y, z = v
    return (((r[0] * x + r[1] * y + r[2] * z) * s + tx),
            ((r[3] * x + r[4] * y + r[5] * z) * s + ty),
            ((r[6] * x + r[7] * y + r[8] * z) * s + tz))


def compose(outer: dict, inner: dict) -> dict:
    """The transform that applies inner first and then outer."""
    ri = _rotation(inner)
    ro = _rotation(outer)
    # R = Ro * Ri, row by row.
    rotation = [sum(ro[row * 3 + k] * ri[k * 3 + col] for k in range(3)) for row in range(3) for col in range(3)]
    return {"rotation": rotation,
            "translation": apply(outer, _translation(inner)),
            "scale": _scale(outer) * _scale(inner)}


def node_world(nodes: list, index: int) -> dict:
    """The transform from node index to the space of the root's parent (nodes: {"parent", "transform"})."""
    chain = []
    seen = set()
    while index != -1:
        if index in seen:
            raise ValueError("parent cycle at node: %r" % index)
        seen.add(index)
        chain.append(nodes[index])
        index = nodes[index].get("parent", -1)
    world = IDENTITY
    for node in reversed(chain):  # the root's transform ends up outermost
        world = compose(world, node.get("transform", IDENTITY))
    return world


def skin_points(points: list, bones: list) -> list:
    """The vertices of a shape after every bone that weights them has moved them (weights not normalised)."""
    # None marks a vertex that no bone lists; it keeps its own point.
    skinned = [None] * len(points)
    for bone in bones:
        world, inv_bind = bone["world"], bone["inv_bind"]
        for vertex, weight in bone["weights"]:
            moved = apply(world, apply(inv_bind, points[vertex]))
            if skinned[vertex] is None:
                skinned[vertex] = tuple(weight * c for c in moved)
            else:
                skinned[vertex] = tuple(skinned[vertex][c] + weight * moved[c] for c in range(3))
    return [tuple(s) if s is not None else tuple(float(c) for c in point) for s, point in zip(skinned, points)]


def weight_totals(count: int, bones: list) -> list:
    """The sum of the weights each vertex 0..count-1 gets from all the bones."""
    totals = [0.0] * count
    for bone in bones:
        for vertex, weight in bone["weights"]:
            totals[vertex] += weight
    return totals


def max_distance(a: list, b: list) -> float:
    """The largest distance between the matching points of the two lists."""
    if len(a) != len(b):
        raise ValueError("point lists of different length: %d and %d" % (len(a), len(b)))
    largest = 0.0
    for p, q in zip(a, b):
        d = math.sqrt(sum((p[c] - q[c]) ** 2 for c in range(3)))
        if d > largest:
            largest = d
    return largest
