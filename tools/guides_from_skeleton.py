"""Make skeleton guides from any skeleton.json that uses the standard biped joint names.

A helper, not part of the system: guides are one way (design/skeleton-guides.md), so this reads the skeleton's rest world
positions once and places the guides' pins on them. Run it in Maya with RigModules.mll loaded, with the tools folder on
sys.path:

    import guides_from_skeleton
    guides_from_skeleton.build(r"C:/assets/hero/skeletons/default/skeleton.json")

The guides it makes are the CENTER and LEFT tables below (pelvis, spine, neck, head, clavicle, arm, fingers, leg and their
ribbons). Edit the tables for another naming. A guide whose joints the skeleton lacks is skipped with a note, and one whose
parent guide was skipped is made with no parent. Only the Left side is made, each guide with mirror=True, so the Right side
is its live mirror (setRigGuideMirror(guide, mirror=False) bakes one into a guide of its own). Orientation is not read: the
guides derive it from the pins and the default roll, so check each joint's axes before making the skeleton.
"""

import json
import math

import maya.cmds as cmds

# (kind, base name, joint base names, parent as <guide>.<joint or end>, extra createRigGuide flags). A parent must come before
# its children. Center guides are on X = 0; the Left guides below are mirrored.
CENTER = [
    ("point", "pelvis", ["pelvis"], None, {}),
    ("chain", "spine", ["spine"] * 5, "pelvis_00_M_GDE.0", {}),
    ("point", "neck", ["neck"], "spine_00_M_GDE.end", {}),
    ("chain", "head", ["head"] * 2, "neck_00_M_GDE.0", {}),
    ("chain", "neckTwist", ["neckTwist"] * 3, "neck_00_M_GDE.0", {}),
]
LEFT = [
    ("point", "clavicle", ["clavicle"], "spine_00_M_GDE.end", {}),
    ("limb", "arm", ["shoulder", "elbow", "hand"], "clavicle_00_L_GDE.0", {}),
    # The skeleton hangs armRibbon_00 to 02 from the shoulder and armRibbon_03 to 05 from the elbow: two chains, the second numbered
    # on from 3 (startIndex), each following its own limb joint.
    ("chain", "armRibbon", ["armRibbon"] * 3, "arm_00_L_GDE.0", {}),
    ("chain", "armRibbon", ["armRibbon"] * 3, "arm_00_L_GDE.1", {"startIndex": 3}),
    ("chain", "thumb", ["thumb"] * 4, "arm_00_L_GDE.2", {}),
    ("chain", "index", ["index"] * 4, "arm_00_L_GDE.2", {}),
    ("chain", "mid", ["mid"] * 4, "arm_00_L_GDE.2", {}),
    ("chain", "ring", ["ring"] * 4, "arm_00_L_GDE.2", {}),
    ("chain", "pinky", ["pinky"] * 4, "arm_00_L_GDE.2", {}),
    ("limb", "leg", ["hip", "knee", "ankle", "ball", "toeTip"], "pelvis_00_M_GDE.0", {"footJoints": True}),
    ("chain", "legRibbon", ["legRibbon"] * 3, "leg_00_L_GDE.0", {}),
    ("chain", "legRibbon", ["legRibbon"] * 3, "leg_00_L_GDE.1", {"startIndex": 3}),
]
SIDE_TOKEN = {"Center": "M", "Left": "L", "Right": "R"}
POLE_DISTANCE_FRACTION = 0.5  # of the start-to-end length
DISPLAY_HEIGHT_FRACTION = 0.04  # of the pelvis-to-head height: the pin spheres and axes read at the skeleton's scale


def read_worlds(path):
    """Rest world matrix of every joint, by name, with its skin flag: {name: (matrix, skin)}."""
    with open(path, encoding="utf-8") as handle:
        joints = json.load(handle)["joints"]
    by_markup = {tuple(joint["markup"]): joint for joint in joints}

    def multiply(a, b):
        return [sum(a[r * 4 + k] * b[k * 4 + c] for k in range(4)) for r in range(4) for c in range(4)]

    worlds = {}

    def world(joint):
        name = joint["name"]
        if name not in worlds:
            parent = by_markup.get(tuple(joint["parent"])) if joint["parent"] else None
            worlds[name] = multiply(joint["restLocal"], world(parent)) if parent else list(joint["restLocal"])
        return worlds[name]

    return {joint["name"]: (world(joint), joint["skin"]) for joint in joints}


def position(joints, base, index, side):
    """Rest world position of `<base>_<index>_<side>_JNT`."""
    name = "%s_%02d_%s_JNT" % (base, index, SIDE_TOKEN[side])
    if name not in joints:
        raise KeyError("the skeleton has no joint '%s'" % name)
    return joints[name][0][12:15]


def pole_position(start, mid, end):
    """A pole on the side the mid bends toward, in the plane of the three: mid plus its offset from the start-end line."""
    axis = [e - s for s, e in zip(start, end)]
    length = math.sqrt(sum(v * v for v in axis))
    axis = [v / length for v in axis]
    along = sum((m - s) * a for m, s, a in zip(mid, start, axis))
    offset = [m - s - a * along for m, s, a in zip(mid, start, axis)]
    size = math.sqrt(sum(v * v for v in offset))
    if size < 1e-3:
        raise ValueError("the mid joint lies on the start-end line, so the bend side is unknown")
    return [m + o / size * length * POLE_DISTANCE_FRACTION for m, o in zip(mid, offset)]


def place_pins(guide, kind, positions, has_foot):
    """Move the pins to their world positions. The first pin goes first because the others hang from it, and a limb's mid, ball
    and toeTip go after its start, end and pole because they sit in the frame those make."""
    if kind == "limb":
        order = ["start", "end", "pole", "mid"] + (["ball", "toeTip"] if has_foot else [])
        for name in order:
            node = guide if name == "start" else "%s_%s" % (guide, name)
            cmds.xform(node, worldSpace=True, translation=positions[name])
    else:
        for index, point in enumerate(positions):
            node = guide if index == 0 else "%s_pin%d" % (guide, index)
            cmds.xform(node, worldSpace=True, translation=point)


def make_guide(joints, entry, side, size=None):
    kind, base, joint_bases, parent, extra = entry
    count = len(joint_bases)
    # A guide skins when most of its joints do (the skin flag is per guide, not per joint).
    first = extra.get("startIndex", 0)
    skins = [joints["%s_%02d_%s_JNT" % (b, first + joint_bases[:i].count(b), SIDE_TOKEN[side])][1] for i, b in enumerate(joint_bases)]
    flags = dict(kind=kind, name=base, side=side, skin=sum(skins) * 2 >= len(skins), export=True)
    if parent:
        flags["parent"] = parent
    if side == "Left":
        flags["mirror"] = True
    if kind == "chain":
        flags["jointCount"] = count
    if kind == "limb":
        flags["jointNames"] = joint_bases[:3] + (["ball", "toeTip"] if extra.get("footJoints") else [])
    flags.update(extra)
    if size:
        flags["displaySize"] = size
    if any(skins) and not all(skins):
        print("note: %s_00_%s_GDE skins %d of its %d joints; the guide gets one flag" % (base, SIDE_TOKEN[side], sum(skins), len(skins)))

    guide = cmds.createRigGuide(**flags)
    if kind == "limb":
        has_foot = bool(extra.get("footJoints"))
        names = ["start", "mid", "end"] + (["ball", "toeTip"] if has_foot else [])
        # Joint j of the limb is its j-th joint name, which is also its index in the skeleton's names.
        limb_joints = flags["jointNames"]
        located = [position(joints, limb_joints[i], 0, side) for i in range(len(limb_joints))]
        positions = dict(zip(names, located))
        positions["pole"] = pole_position(positions["start"], positions["mid"], positions["end"])
    else:
        seen = {}
        positions = []
        for b in joint_bases:
            index = seen.get(b, first)
            seen[b] = index + 1
            positions.append(position(joints, b, index, side))
    if side == "Center":
        # A Center guide lies on X = 0.
        if isinstance(positions, dict):
            positions = {k: [0.0] + v[1:] for k, v in positions.items()}
        else:
            positions = [[0.0] + p[1:] for p in positions]
    place_pins(guide, kind, positions, bool(extra.get("footJoints")))
    return guide


def joint_names(entry, side):
    """Every skeleton joint name a table entry needs."""
    kind, base, joint_bases, parent, extra = entry
    if kind == "limb":
        return ["%s_00_%s_JNT" % (b, SIDE_TOKEN[side]) for b in joint_bases]
    first = extra.get("startIndex", 0)
    return ["%s_%02d_%s_JNT" % (b, first + joint_bases[:i].count(b), SIDE_TOKEN[side]) for i, b in enumerate(joint_bases)]


def display_size(joints):
    """A display size for the skeleton's scale, from its pelvis-to-head height, or None when it has neither joint."""
    if "pelvis_00_M_JNT" not in joints or "head_00_M_JNT" not in joints:
        return None
    pelvis, head = joints["pelvis_00_M_JNT"][0][12:15], joints["head_00_M_JNT"][0][12:15]
    return math.dist(pelvis, head) * DISPLAY_HEIGHT_FRACTION


def build(path):
    """Make the guides for the skeleton at `path`. Returns the guide names made."""
    joints = read_worlds(path)
    size = display_size(joints)
    made = []
    for side, entries in (("Center", CENTER), ("Left", LEFT)):
        for entry in entries:
            missing = [name for name in joint_names(entry, side) if name not in joints]
            if missing:
                print("skipped %s: the skeleton has no %s" % (entry[1], ", ".join(missing)))
                continue
            guide_parent = entry[3].rsplit(".", 1)[0] if entry[3] else None
            if guide_parent and guide_parent not in made:
                print("note: %s has no parent, '%s' was not made" % (entry[1], guide_parent))
                entry = entry[:3] + (None,) + entry[4:]
            made.append(make_guide(joints, entry, side, size))
    for guide in made:
        warnings = cmds.getAttr(guide + "_solver.warnings")
        if warnings:
            print("%s: %s" % (guide, warnings))
    print("made %d guides (and the Right side of the %d mirrored)" % (len(made), len(LEFT)))
    return made


if __name__ == "__main__":
    import sys

    build(sys.argv[1])
