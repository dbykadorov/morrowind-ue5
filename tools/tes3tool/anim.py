"""The data of a KF animation: the keys of every bone, the groups of its text keys and the pose of a bone at time t.

An animation of Morrowind is a separate file: for meshes/x.nif the game loads meshes/x.kf (OpenMW 0.48,
mwrender/animation.cpp:617 addAnimSource). A KF is a NIF whose only root is a NiSequenceStreamHelper: its extra
data chain starts with the NiTextKeyExtraData of the group markers ("Idle: Start", "Idle: Stop", ...) and then
pairs a NiStringExtraData (the name of a bone) with a NiKeyframeController whose NiKeyframeData holds the keys
(nifloader.cpp:248 loadKf).

Which reader reads the keys: the es3 library of io_scene_mw - the one tools/tes3tool/nif_reference.py and
skeleton_reference.py use - reads them all (NiKeyframeData with its key types, NiKeyframeController with its
frequency, phase, start and stop and flags, NiTextKeyExtraData), so the reference of the game's files is made
with Blender's interpreter:

  vendor/blender/3.6/python/bin/python.exe tools/tes3tool/anim.py <data dir> <out.json> <kf>... [--group idle] [--samples 8]

anim.py also has a reader of its own (read_kf_bytes, plain struct, no numpy): the synthetic KF of
tests/runtime_fixtures.py has no es3 to read it in a venv, and it is what the C++ MwNif and Data/MwAnim.cpp are
checked against. Both readers fill the same structures below.

The rule of the pose, exactly as OpenMW 0.48 evaluates it:

* keys (components/nif/nifkey.hpp): type 1 linear (time, value), 2 quadratic (time, value, in tangent, out
  tangent - a quaternion key has no tangents), 3 TCB (time, value, tension, continuity, bias - read and dropped,
  "FIXME: Implement TBC interpolation"), 4 XYZ (rotations only: an axis order int and three linear float tracks
  for X, Y and Z), 5 constant.
* ValueInterpolator::interpKey (components/nifosg/controller.hpp): no keys -> the default; a time at or before
  the first key -> the first value; otherwise the keys around the time, fraction = (t - a.time)/(b.time - a.time);
  past the last key -> the last value. interpolate(): constant -> fraction > 0.5 ? b : a; quadratic -> a cubic
  Hermite with a's out tangent and b's in tangent; linear, TCB and XYZ -> the lerp; quaternions -> osg::Quat::slerp
  (quadratic and TCB are not implemented for them).
* KeyframeController::operator() (nifosg/controller.cpp): the rotation from the quaternion keys, or from the XYZ
  keys (getXYZRotation, in the file's axis order), or the node's own rotation; the scale and the translation only
  when their keys exist.
* ControllerFunction::calculate: time = frequency * value + phase, used as it is inside [start, stop] and
  extrapolated otherwise by the flags (components/nif/base.hpp: flags & 6, 0 cycle, 2 reverse, 4 constant).
* the groups (nifloader.cpp:169 extractTextKeys, animation.cpp:863 reset): a text key is split on new lines,
  trimmed and lower cased; a group runs from "name: start" to "name: stop", searched from the end, and repeats
  between its last "name: loop start" and "name: loop stop" (animation.cpp:171 calcAnimVelocity).

Quaternions are (x, y, z, w) here and in the JSON; the NIF file stores them (w, x, y, z). A channel's value is
always a list of one, three or four numbers.
"""
from __future__ import annotations

import math
import sys

# The key types of NiKeyframeData (nifkey.hpp).
KEY_UNKNOWN, KEY_LINEAR, KEY_QUADRATIC, KEY_TCB, KEY_XYZ, KEY_CONSTANT = 0, 1, 2, 3, 4, 5

# The axis orders of the XYZ keys (NiKeyframeData::AxisOrder).
AXIS_ORDERS = ("XYZ", "XZY", "YZX", "YXZ", "ZXY", "ZYX", "XYX", "YZY", "ZXZ")

# The extrapolation of a controller (components/nif/base.hpp: flags & 6).
EXTRAPOLATION_CYCLE, EXTRAPOLATION_REVERSE, EXTRAPOLATION_CONSTANT = 0, 2, 4

# The floats a key holds by channel kind and type (nifkey.hpp KeyMapT::read); the time is the first.
KEY_WIDTH = {"float": {KEY_LINEAR: 1, KEY_QUADRATIC: 3, KEY_TCB: 4, KEY_CONSTANT: 1},
             "pos": {KEY_LINEAR: 3, KEY_QUADRATIC: 9, KEY_TCB: 6, KEY_CONSTANT: 3},
             "rot": {KEY_LINEAR: 4, KEY_QUADRATIC: 4, KEY_TCB: 7, KEY_CONSTANT: 4}}
# The components of a value by channel kind.
VALUE_WIDTH = {"float": 1, "pos": 3, "rot": 4}


def track(key_type: int = KEY_LINEAR, times=(), values=(), in_tans=(), out_tans=()) -> dict:
    """One channel of a NiKeyframeData: the keys of one type, in the order of the file."""
    return {"type": int(key_type), "times": [float(t) for t in times], "values": [list(v) for v in values],
            "in_tans": [list(v) for v in in_tans], "out_tans": [list(v) for v in out_tans]}


def controller(flags: int = 0x000C, frequency: float = 1.0, phase: float = 0.0, start: float = 0.0,
               stop: float = 0.0) -> dict:
    """The NiKeyframeController of a bone (components/nif/controller.cpp:20 Controller::read)."""
    return {"flags": int(flags), "frequency": float(frequency), "phase": float(phase), "start": float(start),
            "stop": float(stop)}


def bone(name: str, ctrl: dict, rotations: dict, translations: dict, scales: dict, euler=None,
         axis_order: int = 0) -> dict:
    """A bone a KF animates: its controller and the channels of its NiKeyframeData."""
    return {"name": name, "controller": ctrl, "rotations": rotations, "translations": translations,
            "scales": scales, "euler": euler, "axis_order": int(axis_order)}


# --- the quaternion rule of osg::Quat -----------------------------------------------------------------------

def quat_identity() -> list:
    return [0.0, 0.0, 0.0, 1.0]


def quat_normalize(q) -> list:
    n = math.sqrt(sum(float(c) * float(c) for c in q))
    if n <= 0.0:
        return quat_identity()
    return [float(c) / n for c in q]


def quat_mul(a, b) -> list:
    """osg::Quat::operator* (the Hamilton product of (x, y, z, w))."""
    ax, ay, az, aw = (float(c) for c in a)
    bx, by, bz, bw = (float(c) for c in b)
    return [aw * bx + ax * bw + ay * bz - az * by,
            aw * by + ay * bw + az * bx - ax * bz,
            aw * bz + az * bw + ax * by - ay * bx,
            aw * bw - ax * bx - ay * by - az * bz]


def quat_from_angle_axis(angle: float, axis) -> list:
    """osg::Quat(angle, axis) and makeRotate: (sin(angle/2) * axis, cos(angle/2)), normalised."""
    x, y, z = (float(c) for c in axis)
    s, c = math.sin(float(angle) * 0.5), math.cos(float(angle) * 0.5)
    return quat_normalize([s * x, s * y, s * z, c])


def quat_slerp(t: float, a, b) -> list:
    """osg::Quat::slerp(t, a, b), in double as OSG does: the short way round, the linear path when the two
    quaternions are very close (cos omega > 0.9995), and the result normalised."""
    a = [float(c) for c in a]
    b = [float(c) for c in b]
    t = float(t)
    cosomega = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]
    if cosomega < 0.0:
        cosomega = -cosomega
        b = [-c for c in b]
    if cosomega > 0.9995:
        scale0, scale1 = 1.0 - t, t
    else:
        omega = math.acos(cosomega)
        sinomega = math.sin(omega)
        scale0 = math.sin((1.0 - t) * omega) / sinomega
        scale1 = math.sin(t * omega) / sinomega
    return quat_normalize([scale0 * a[i] + scale1 * b[i] for i in range(4)])


# --- the key rule of nifosg/controller.hpp ------------------------------------------------------------------

def controller_time(ctrl: dict, value: float) -> float:
    """NifOsg::ControllerFunction::calculate: the time of the keys for an animation time."""
    time = float(ctrl["frequency"]) * float(value) + float(ctrl["phase"])
    start, stop = float(ctrl["start"]), float(ctrl["stop"])
    if start <= time <= stop:
        return time
    mode = int(ctrl["flags"]) & 6
    delta = stop - start
    if mode == EXTRAPOLATION_CYCLE:
        if delta <= 0:
            return start
        cycles = (time - start) / delta
        return start + (cycles - math.floor(cycles)) * delta
    if mode == EXTRAPOLATION_REVERSE:
        if delta <= 0:
            return start
        cycles = (time - start) / delta
        remainder = (cycles - math.floor(cycles)) * delta
        if int(abs(math.floor(cycles))) % 2 == 0:
            return start + remainder
        return stop - remainder
    return min(max(time, start), stop)


def _around(times: list, time: float):
    """The indices interpKey works with: (a, b) around time, a == b at or before the first key and at or after
    the last one."""
    if time <= times[0]:
        return 0, 0
    if time >= times[-1]:
        return len(times) - 1, len(times) - 1
    low, high = 0, len(times) - 1  # lower_bound(time): the first key at or after time
    while high - low > 1:
        mid = (low + high) // 2
        if times[mid] >= time:
            high = mid
        else:
            low = mid
    return low, high


def _hermite(fraction: float, a_value, b_value, a_out_tan, b_in_tan) -> list:
    """The cubic Hermite of interpolate() for InterpolationType_Quadratic."""
    t = float(fraction)
    t2, t3 = t * t, t * t * t
    b1, b2 = 2 * t3 - 3 * t2 + 1, -2 * t3 + 3 * t2
    b3, b4 = t3 - 2 * t2 + t, t3 - t2
    return [a_value[i] * b1 + b_value[i] * b2 + a_out_tan[i] * b3 + b_in_tan[i] * b4
            for i in range(len(a_value))]


def interp(keys: dict, time: float):
    """ValueInterpolator::interpKey of a float, position or TCB channel: None when it has no keys."""
    if not keys or not keys["times"]:
        return None
    times = keys["times"]
    low, high = _around(times, float(time))
    values = keys["values"]
    if low == high:
        return list(values[low])
    a, b = values[low], values[high]
    span = times[high] - times[low]
    fraction = (float(time) - times[low]) / span if span else 0.0
    kind = int(keys["type"])
    if kind == KEY_CONSTANT:
        return list(b if fraction > 0.5 else a)
    if kind == KEY_QUADRATIC and keys["in_tans"] and keys["out_tans"]:
        return _hermite(fraction, a, b, keys["out_tans"][low], keys["in_tans"][high])
    return [a[i] + (b[i] - a[i]) * fraction for i in range(len(a))]


def interp_quat(keys: dict, time: float):
    """The same for a quaternion channel: osg::Quat::slerp instead of the lerp (quadratic and TCB are not
    implemented for quaternions in OpenMW 0.48)."""
    if not keys or not keys["times"]:
        return None
    times = keys["times"]
    low, high = _around(times, float(time))
    values = keys["values"]
    if low == high:
        return list(values[low])
    a, b = values[low], values[high]
    span = times[high] - times[low]
    fraction = (float(time) - times[low]) / span if span else 0.0
    if int(keys["type"]) == KEY_CONSTANT:
        return list(b if fraction > 0.5 else a)
    return quat_slerp(fraction, a, b)


def xyz_rotation(euler, axis_order: int, time: float):
    """NifOsg::KeyframeController::getXYZRotation: three float tracks, multiplied in the file's axis order."""
    angles = []
    for channel in euler:
        value = interp(channel, time)
        angles.append(value[0] if value else 0.0)
    factors = {"X": quat_from_angle_axis(angles[0], (1, 0, 0)),
               "Y": quat_from_angle_axis(angles[1], (0, 1, 0)),
               "Z": quat_from_angle_axis(angles[2], (0, 0, 1))}
    order = AXIS_ORDERS[int(axis_order)] if 0 <= int(axis_order) < len(AXIS_ORDERS) else "XYZ"
    result = quat_identity()
    for axis in order:
        result = quat_mul(result, factors[axis])
    return result


def bone_pose(b: dict, value: float) -> dict:
    """The pose a KF gives a bone at the animation time `value`: None where the KF has no keys, so that the node
    keeps its own transform (KeyframeController::operator())."""
    time = controller_time(b["controller"], value)
    rotation = interp_quat(b["rotations"], time)
    if rotation is None and any(channel and channel["times"] for channel in (b["euler"] or ())):
        rotation = xyz_rotation(b["euler"], b["axis_order"], time)
    translation = interp(b["translations"], time)
    scale = interp(b["scales"], time)
    return {"time": time, "rotation": rotation, "translation": translation,
            "scale": scale[0] if scale else None}


# --- the text keys and the groups ---------------------------------------------------------------------------

def text_key_lines(text: str) -> list:
    """nifloader.cpp:169 extractTextKeys: one text key can hold several lines; they are trimmed, lower cased
    and empty ones dropped."""
    return [line.strip().lower() for line in str(text).splitlines() if line.strip()]


def groups(text_keys) -> dict:
    """(time, text) pairs -> {name: {"start", "stop", "loop_start", "loop_stop"}}.

    animation.cpp:863 reset takes the last "name: start" and the last "name: stop" (the stop text can have
    garbage after it - the Scrib's Idle3 ends with a full stop); the loop of a group is its last
    "name: loop start" and "name: loop stop" (animation.cpp:171 calcAnimVelocity picks the last ones too), and
    a group without them repeats over its whole range."""
    keys = []
    for time, text in text_keys:
        for line in text_key_lines(text):
            keys.append((float(time), line))
    keys.sort(key=lambda key: key[0])
    names = []
    for _, line in keys:
        head, separator, _rest = line.partition(": ")
        if separator and head and head not in names:
            names.append(head)
    out = {}
    for name in names:
        start = stop = loop_start = loop_stop = None
        for time, line in keys:  # the last of each wins, as the reverse search of reset does
            if line == f"{name}: start":
                start = time
            elif line.startswith(f"{name}: stop"):
                stop = time
            elif line == f"{name}: loop start":
                loop_start = time
            elif line == f"{name}: loop stop":
                loop_stop = time
        if start is None or stop is None or start > stop:
            continue
        out[name] = {"start": start, "stop": stop,
                     "loop_start": start if loop_start is None else loop_start,
                     "loop_stop": stop if loop_stop is None else loop_stop}
    return out


def group_samples(group: dict, count: int = 8) -> list:
    """`count` times evenly over the group: start + (stop - start) * i / count."""
    start, stop = float(group["start"]), float(group["stop"])
    return [start + (stop - start) * i / float(count) for i in range(count)]


# --- the layers an actor is animated by ---------------------------------------------------------------------

def kf_file_of(model: str) -> str:
    """The KF of a model, named the way the game names it.

    Animation::addAnimSource (animation.cpp:617) only changes the suffix of the model to .kf. The model of an
    actor is the x-prefixed file when the archives have one (Misc::ResourceHelpers::correctActorModelPath), and
    every actor KF of Morrowind is named after that one: meshes/base_anim.nif -> meshes/xbase_anim.kf.
    """
    path = str(model or "").replace("\\", "/").strip().lower()
    if not path:
        return ""
    head, slash, name = path.rpartition("/")
    stem = name[:-4] if name.endswith(".nif") else name
    if not stem.startswith("x"):
        stem = "x" + stem
    return f"{head}/{stem}.kf" if slash else f"{stem}.kf"


def resolve_group(layers, group: str):
    """The group of a name over the layers of one model: the last layer that has it wins.

    An actor has one source per KF (bodies.npc_anim_sources), and animation.cpp:815 play and animation.cpp:1093
    getVelocity both walk the sources backwards - "Look in reverse; last-inserted source has priority" - and only
    the source that owns the group gets its controllers put on the bones (Animation::resetActiveGroups). So the
    pose of a group comes from one layer, never from two mixed together.

    `layers` is the list of the group maps of the sources, in the order addAnimSource added them; the answer is
    (index, group) or (None, None) when no layer has the group."""
    name = str(group).strip().lower()
    for index in range(len(layers or ()) - 1, -1, -1):
        found = (layers[index] or {}).get(name)
        if found is not None:
            return index, found
    return None, None


# --- the KF as a file, read without es3 ---------------------------------------------------------------------

class KfError(Exception):
    pass


class _Bytes:
    def __init__(self, data: bytes):
        self.data, self.pos = data, 0

    def take(self, num: int) -> bytes:
        if num < 0 or self.pos + num > len(self.data):
            raise KfError(f"unexpected end at {self.pos}")
        out = self.data[self.pos:self.pos + num]
        self.pos += num
        return out

    def uint(self) -> int:
        return int.from_bytes(self.take(4), "little")

    def link(self) -> int:
        """A block link: signed, -1 for none (es3's read_link, MwNif's Link)."""
        return int.from_bytes(self.take(4), "little", signed=True)

    def ushort(self) -> int:
        return int.from_bytes(self.take(2), "little")

    def floats(self, num: int) -> list:
        import struct

        if not num:
            return []
        return list(struct.unpack("<%df" % num, self.take(4 * num)))

    def str(self) -> str:
        return self.take(self.uint()).decode("latin-1")


def _read_keys(r: _Bytes, kind: str) -> dict:
    """A key channel of NiKeyframeData (nifkey.hpp KeyMapT::read); kind is "float", "pos" or "rot"."""
    num = r.uint()
    if not num:
        # The file writes no key type at all when there is no key: the channel is empty, not linear.
        return track(KEY_UNKNOWN)
    key_type = r.uint()
    if kind == "rot" and key_type == KEY_XYZ:
        # NiRotData.load: the axis order of the euler rotation is written before the three float tracks.
        return {"axis_order": r.uint(), **track(KEY_XYZ)}
    if key_type not in KEY_WIDTH[kind]:
        raise KfError(f"unsupported key type {key_type}")
    step = 1 + KEY_WIDTH[kind][key_type]
    flat = r.floats(num * step)
    width = VALUE_WIDTH[kind]
    times, values, in_tans, out_tans = [], [], [], []
    for i in range(num):
        key = flat[i * step:(i + 1) * step]
        times.append(key[0])
        values.append(key[1:1 + width])
        if key_type == KEY_QUADRATIC and step >= 1 + 3 * width:  # a quaternion key has no tangents
            in_tans.append(key[1 + width:1 + 2 * width])
            out_tans.append(key[1 + 2 * width:1 + 3 * width])
    if kind == "rot":
        # The file stores (w, x, y, z); here and in the JSON a quaternion is (x, y, z, w).
        values = [[v[1], v[2], v[3], v[0]] for v in values]
    return track(key_type, times, values, in_tans, out_tans)


def read_keyframe_data(r: _Bytes) -> dict:
    """One NiKeyframeData block: the rotations (quaternions or XYZ), the translations and the scales."""
    rotations = _read_keys(r, "rot")
    euler, axis_order = None, rotations.get("axis_order", 0)
    if rotations["type"] == KEY_XYZ:
        euler = (_read_keys(r, "float"), _read_keys(r, "float"), _read_keys(r, "float"))
        rotations = track(KEY_XYZ)
    return {"rotations": rotations, "translations": _read_keys(r, "pos"), "scales": _read_keys(r, "float"),
            "euler": euler, "axis_order": axis_order}


def read_kf_bytes(data: bytes) -> dict:
    """A KF as the game's reader reads it (the fields MwNif.cpp keeps): {"bones": [...], "text_keys": [...]}."""
    r = _Bytes(data)
    header = b"NetImmerse File Format, Version 4.0.0.2\n"
    if r.take(len(header)) != header or r.uint() != 0x4000002:
        raise KfError("not a NIF 4.0.0.2")
    blocks = []
    for _ in range(r.uint()):
        kind = r.str()
        if kind == "NiSequenceStreamHelper":
            r.str()  # the name of the sequence
            blocks.append({"type": kind, "extra": r.link(), "controller": r.link()})
        elif kind == "NiTextKeyExtraData":
            next_link = r.link()  # the next extra data
            r.uint()  # bytes remaining
            keys = [(r.floats(1)[0], r.str()) for _ in range(r.uint())]
            blocks.append({"type": kind, "next": next_link, "keys": keys})
        elif kind == "NiStringExtraData":
            next_link = r.link()
            r.uint()
            blocks.append({"type": kind, "next": next_link, "string": r.str()})
        elif kind == "NiKeyframeController":
            next_link = r.link()
            flags = r.ushort()
            frequency, phase, start, stop = r.floats(4)
            r.link()  # the target
            blocks.append({"type": kind, "next": next_link,
                           "controller": controller(flags, frequency, phase, start, stop), "data": r.link()})
        elif kind == "NiKeyframeData":
            blocks.append({"type": kind, **read_keyframe_data(r)})
        else:
            raise KfError(f"KF block {kind} is not read here")
    roots = [r.link() for _ in range(r.uint())]
    text_keys, bones = [], []
    for root in roots:
        block = blocks[root]
        extras, controllers = [], []
        extra = block.get("extra")
        while extra is not None and extra >= 0:
            extras.append(blocks[extra])
            extra = blocks[extra].get("next")
        link = block.get("controller")
        while link is not None and link >= 0:
            controllers.append(blocks[link])
            link = blocks[link].get("next")
        for entry in extras:
            if entry["type"] == "NiTextKeyExtraData":
                text_keys.extend(entry["keys"])
        # loadKf pairs every extra data after the text keys with a controller, both in the order of the chain.
        for entry, ctrl in zip(extras[1:], controllers):
            if entry["type"] != "NiStringExtraData" or ctrl["type"] != "NiKeyframeController":
                continue
            keys = blocks[ctrl["data"]]
            bones.append(bone(entry["string"], ctrl["controller"], keys["rotations"], keys["translations"],
                              keys["scales"], keys["euler"], keys["axis_order"]))
    return {"bones": bones, "text_keys": text_keys}


# --- the KF as es3 reads it ---------------------------------------------------------------------------------

def _es3_track(data) -> dict:
    """NiFloatData, NiPosData or NiRotData -> a track; the (w, x, y, z) of the file becomes (x, y, z, w)."""
    from es3 import nif

    key_type = int(data.key_type)
    rows = data.keys
    if not len(rows):
        # An empty channel has no type in the file; an XYZ rotation has no rows of its own, its keys are in the
        # three euler tracks, so its type stays 4.
        return track(KEY_XYZ if key_type == KEY_XYZ else KEY_UNKNOWN)
    times = [float(row[0]) for row in rows]
    if isinstance(data, nif.NiRotData):  # (time, w, x, y, z[, tension, continuity, bias])
        values = [[float(row[2]), float(row[3]), float(row[4]), float(row[1])] for row in rows]
        return track(key_type, times, values)
    if isinstance(data, nif.NiPosData):  # (time, x, y, z[, in tangent, out tangent])
        values = [[float(row[1]), float(row[2]), float(row[3])] for row in rows]
        in_tans = [[float(row[4]), float(row[5]), float(row[6])] for row in rows] if key_type == KEY_QUADRATIC else []
        out_tans = [[float(row[7]), float(row[8]), float(row[9])] for row in rows] if key_type == KEY_QUADRATIC else []
        return track(key_type, times, values, in_tans, out_tans)
    # NiFloatData: (time, value[, in tangent, out tangent])
    values = [[float(row[1])] for row in rows]
    in_tans = [[float(row[2])] for row in rows] if key_type == KEY_QUADRATIC else []
    out_tans = [[float(row[3])] for row in rows] if key_type == KEY_QUADRATIC else []
    return track(key_type, times, values, in_tans, out_tans)


def read_kf_es3(path) -> dict:
    """A KF read by the es3 library of io_scene_mw (Blender's interpreter): the structures of read_kf_bytes."""
    from es3 import nif

    stream = nif.NiStream()
    stream.load(str(path))
    roots = [root for root in stream.roots if isinstance(root, nif.NiSequenceStreamHelper)]
    if not roots:
        raise KfError("no NiSequenceStreamHelper root")
    text_keys, bones = [], []
    for root in roots:
        extras = list(root.extra_datas)
        controllers = list(root.controllers)
        for entry in extras:
            if isinstance(entry, nif.NiTextKeyExtraData):
                for time, text in entry.keys.tolist():
                    text_keys.append((float(time), str(text)))
        # loadKf pairs the extra data after the text keys with the controllers, both in the order of the chain.
        for entry, ctrl in zip(extras[1:], controllers):
            if not isinstance(entry, nif.NiStringExtraData) or not isinstance(ctrl, nif.NiKeyframeController):
                continue
            data = ctrl.data
            if data is None:
                continue
            rotations = _es3_track(data.rotations)
            euler, axis_order = None, int(data.rotations.euler_axis_order)
            if rotations["type"] == KEY_XYZ:
                euler = tuple(_es3_track(channel) for channel in data.rotations.euler_data)
                rotations = track(KEY_XYZ)
            bones.append(bone(entry.string_data,
                              controller(ctrl.flags, ctrl.frequency, ctrl.phase, ctrl.start_time, ctrl.stop_time),
                              rotations, _es3_track(data.translations), _es3_track(data.scales), euler,
                              axis_order))
    return {"bones": bones, "text_keys": text_keys}


# --- the reference of a KF ----------------------------------------------------------------------------------

def _track_record(keys: dict) -> dict:
    """What mw.verify_anim compares of a channel without shipping every key: its type, its count, the times of
    its ends and the sums of its times and values (a different key read shows up in a sum)."""
    width = len(keys["values"][0]) if keys["values"] else 0
    return {"type": int(keys["type"]), "count": len(keys["times"]),
            "first": round(keys["times"][0], 6) if keys["times"] else None,
            "last": round(keys["times"][-1], 6) if keys["times"] else None,
            "time_sum": round(sum(keys["times"]), 3),
            "value_sum": [round(sum(v[c] for v in keys["values"]), 3) for c in range(width)]}


def kf_reference(kf: dict, group: str = "idle", samples: int = 8) -> dict:
    """The reference of one KF: its text keys, its groups, the keys of every bone and the pose of every bone at
    `samples` times evenly over `group`."""
    text_keys = [[time, text] for time, text in kf["text_keys"]]
    found = groups(kf["text_keys"])
    out = {"text_keys": [[round(time, 6), text] for time, text in text_keys],
           "groups": {name: {key: round(value, 6) for key, value in group_data.items()}
                      for name, group_data in sorted(found.items())},
           "bones": {}}
    for b in kf["bones"]:
        out["bones"][b["name"]] = {
            "controller": {key: round(float(value), 6) if key != "flags" else int(value)
                           for key, value in b["controller"].items()},
            "rotations": _track_record(b["rotations"]),
            "translations": _track_record(b["translations"]),
            "scales": _track_record(b["scales"]),
            "axis_order": int(b["axis_order"]),
            "euler": None if not b["euler"] else [_track_record(channel) for channel in b["euler"]],
        }
    out["group"] = group
    out["poses"] = []
    if group in found:
        for time in group_samples(found[group], samples):
            poses = {}
            for b in kf["bones"]:
                pose = bone_pose(b, time)
                poses[b["name"]] = {
                    "time": round(pose["time"], 6),
                    "rotation": None if pose["rotation"] is None else [round(c, 6) for c in pose["rotation"]],
                    "translation": None if pose["translation"] is None else [round(c, 6) for c in pose["translation"]],
                    "scale": None if pose["scale"] is None else round(pose["scale"], 6)}
            out["poses"].append({"time": round(time, 6), "bones": poses})
    else:
        out["error"] = f"no group {group}"
    return out


def es3_lib_dir(repo=None) -> "Path | None":
    """Where the es3 library of io_scene_mw is: the vendor folder of the repository, or the one
    config/paths.json points at (a worktree has no vendor folder)."""
    import json
    from pathlib import Path

    repo = Path(repo) if repo is not None else Path(__file__).resolve().parents[2]
    candidates = [repo / "vendor" / "blender" / "3.6" / "scripts" / "addons" / "io_scene_mw" / "lib"]
    try:
        blender = json.loads((repo / "config" / "paths.json").read_text(encoding="utf-8")).get("blender_path", "")
    except (OSError, ValueError):
        blender = ""
    if blender:
        path = Path(blender)
        candidates.append(path.parent if path.suffix else path)
    for root in candidates:
        lib = root / "3.6" / "scripts" / "addons" / "io_scene_mw" / "lib"
        if (lib / "es3").is_dir():
            return lib
    return None


def main(argv=None) -> int:
    """The reference of KF files: run with Blender's interpreter, whose es3 library reads the keys."""
    import argparse
    import json
    import tempfile
    from pathlib import Path

    sys.path.insert(0, str(Path(__file__).resolve().parent))
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("data_dir", help="the Data Files folder")
    parser.add_argument("out", help="the JSON to write")
    parser.add_argument("kf", nargs="+", help='a KF under it, e.g. "meshes\\xbase_anim.kf"')
    parser.add_argument("--group", default="idle", help='the group to sample (default idle)')
    parser.add_argument("--samples", type=int, default=8, help="poses evenly over the group (default 8)")
    parser.add_argument("--bytes", action="store_true", dest="own", help="read the KF with anim.py's own reader "
                        "instead of es3: the same keys, and no Blender needed; it is how the two readers are checked")
    args = parser.parse_args(argv)

    from datafiles import DataFiles

    lib = es3_lib_dir()
    if lib is None and not args.own:
        print("anim: the es3 library of io_scene_mw is not found: run this with Blender's interpreter", file=sys.stderr)
        return 1
    if lib is not None:
        sys.path.insert(0, str(lib))
    files = DataFiles(Path(args.data_dir))
    result = {}
    with tempfile.TemporaryDirectory() as tmp:
        for name in args.kf:
            key = name.replace("\\", "/").lower()
            data = files.read(name.replace("/", "\\")) or files.read(name)
            if data is None:
                result[key] = {"error": "not found"}
                continue
            path = Path(tmp) / "anim.kf"
            path.write_bytes(data)
            try:
                kf = read_kf_bytes(data) if args.own else read_kf_es3(path)
                result[key] = kf_reference(kf, args.group.lower(), args.samples)
            except Exception as error:  # noqa: BLE001 - any failure of the reference is reported per file
                result[key] = {"error": str(error)}
    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(result), encoding="utf-8")
    print(f"anim_reference files={len(result)} errors={sum(1 for v in result.values() if 'error' in v)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
