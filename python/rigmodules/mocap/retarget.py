"""Retargeting a SourceMotion onto a rig's skeleton, as a JointClip.

The rig's modules only ever match world matrices (design/inverse-solve.md, P2), so a retarget manufactures world
matrices for the rig's own joints and writes them as a JointClip that `animateRigFromJointClip` solves:

    target world rotation = (source rotation since its rest, in world axes) * alignment * (the rig's joint at rest)

* **Rotation only.** The rig's own rest locals give every bone length and joint frame, so differing proportions and
  joint orientations don't matter. Only the root travels: the source's root translation, scaled by the ratio of
  the two skeletons' heights.
* **The bind pose match.** A source rarely rests in the rig's pose (a T-pose against an A-pose). Per mapped joint, the
  shortest world rotation that turns the rig's bone onto the source's bone at rest is stored in a RetargetProfile,
  and the rig is posed with it first. The motion is then applied on top of that pose, so the source's rest and the
  rig's matched pose agree whatever pose either was built in, and a take's first frame never matters.
* **A source joint can drive several rig joints** (a three joint spine, a seven joint one) by a share, from the
  identity at the first to the whole rotation at a share of 1.

The result has the rig's joints, with the rig's markup and rest, so it needs no bone map. Nothing here imports Maya.
"""

from __future__ import annotations

import dataclasses
import json
import os

import rigmodules.mocap.rotations
import rigmodules.mocap.sourcemotion
import rigmodules.mocap.target

MAP_FORMAT_VERSION = 1
PROFILE_FORMAT_VERSION = 1
CLIP_FORMAT_VERSION = 1
_MARKUP_VERSION = 1


@dataclasses.dataclass
class MappedJoint:
    """One rig joint driven by a source joint: `share` of its rotation (cumulative along a distributed chain), and
    the rig joint its bone points at (`aim`, default its farthest child) for the bind pose match."""

    source: str
    target: rigmodules.mocap.target.Markup
    share: float
    aim: rigmodules.mocap.target.Markup | None


@dataclasses.dataclass
class RetargetMap:
    """Which source joint drives which rig joints. The source's root drives the rig's root."""

    name: str
    joints: list[MappedJoint]


@dataclasses.dataclass
class RetargetProfile:
    """What a rig and a source skeleton need stored between takes: the root's scale, the world alignment of the source's
    axes to the rig's, and per rig joint the rotation that matches its bone to the source's at rest."""

    source_name: str
    scale: float
    alignment: rigmodules.mocap.rotations.Quaternion
    match: dict[rigmodules.mocap.target.Markup, rigmodules.mocap.rotations.Quaternion]


def read_map(path: str) -> RetargetMap:
    """Reads a retarget map file. Raises FileNotFoundError and ValueError listing every problem."""
    with open(path, encoding="utf-8") as handle:
        try:
            data = json.load(handle)
        except json.JSONDecodeError as error:
            raise ValueError(f"{path} is not valid JSON: {error}") from error
    problems: list[str] = []
    if not isinstance(data, dict) or data.get("formatVersion") != MAP_FORMAT_VERSION:
        raise ValueError(f"{path}: formatVersion is not {MAP_FORMAT_VERSION}.")
    joints: list[MappedJoint] = []
    seen: set[rigmodules.mocap.target.Markup] = set()
    for index, entry in enumerate(data.get("joints", [])):
        source = entry.get("source")
        if not isinstance(source, str) or not source:
            problems.append(f"joints[{index}].source is missing")
            continue
        for number, item in enumerate(entry.get("targets", [])):
            where = f"joints[{index}].targets[{number}]"
            markup = item.get("markup")
            if not isinstance(markup, list) or len(markup) != 2:
                problems.append(f"{where}.markup must be [side, usage]")
                continue
            share = item.get("share", 1.0)
            if not isinstance(share, (int, float)) or not 0.0 < share <= 1.0:
                problems.append(f"{where}.share must be above 0 and at most 1")
                continue
            aim = item.get("aim")
            if aim is not None and (not isinstance(aim, list) or len(aim) != 2):
                problems.append(f"{where}.aim must be [side, usage]")
                continue
            key = (markup[0], markup[1])
            if key in seen:
                problems.append(f"{where}: {markup} is driven twice")
            seen.add(key)
            joints.append(MappedJoint(source, key, float(share), None if aim is None else (aim[0], aim[1])))
    if problems:
        raise ValueError(f"{path}: " + "; ".join(problems))
    return RetargetMap(str(data.get("name", "")), joints)


def build_profile(
    motion: rigmodules.mocap.sourcemotion.SourceMotion,
    skeleton: rigmodules.mocap.target.TargetSkeleton,
    retarget_map: RetargetMap,
    alignment: rigmodules.mocap.rotations.Quaternion = rigmodules.mocap.rotations.IDENTITY_QUATERNION,
    scale: float | None = None,
) -> RetargetProfile:
    """The bind pose match of a rig to a source skeleton: for each mapped rig joint, the world rotation that turns its
    bone onto the source's at rest. `scale` is the root's, by default the rig's height over the source's (root to
    the lowest joint or bone tip at rest). Raises ValueError for a joint the map names and a skeleton lacks."""
    _check_map(motion, skeleton, retarget_map)
    rig_positions, _ = skeleton.get_rest_world()
    source_positions, _ = motion.get_rest_world()
    match: dict[rigmodules.mocap.target.Markup, rigmodules.mocap.rotations.Quaternion] = {}
    for mapped in retarget_map.joints:
        index = skeleton.index_of(mapped.target)
        aim_index = _get_aim(skeleton, index, mapped)
        source_bone = motion.joints[motion.index_of(mapped.source)].bone
        if aim_index is None or source_bone == (0.0, 0.0, 0.0):
            match[mapped.target] = rigmodules.mocap.rotations.IDENTITY_QUATERNION
            continue
        rig_bone = _subtract(rig_positions[aim_index], rig_positions[index])
        wanted = rigmodules.mocap.rotations.quaternion_rotate(alignment, source_bone)
        match[mapped.target] = rigmodules.mocap.rotations.quaternion_between(rig_bone, wanted)
    if scale is None:
        source_height = motion.get_ground_height()
        scale = skeleton.get_ground_height() / source_height if source_height > 0.0 else 1.0
    return RetargetProfile(retarget_map.name, scale, alignment, match)


def retarget(
    motion: rigmodules.mocap.sourcemotion.SourceMotion,
    skeleton: rigmodules.mocap.target.TargetSkeleton,
    retarget_map: RetargetMap,
    profile: RetargetProfile,
    start_frame: int = 1,
    include_unmapped: bool = True,
) -> dict:
    """The motion on the rig's skeleton as a JointClip (the dict that `write_joint_clip` writes). Frame rate is the
    motion's: resample it first to the scene's.

    The rig's joints the map doesn't drive (ribbon and twist joints, fingers) are in the clip at their rest locals,
    so they follow their parents. With include_unmapped False the clip holds only the joints the map drives, each
    relative to its nearest ancestor in the clip. That is not the default: on solomon the neck's twist joints,
    missing from the clip, came out two million centimeters from where they belong."""
    _check_map(motion, skeleton, retarget_map)
    _check_profile(retarget_map, profile)
    _, source_rest = motion.get_rest_world()
    source_by_name = {joint.name: index for index, joint in enumerate(motion.joints)}
    poses = []
    for frame in range(motion.frame_count):
        _, source_world = rigmodules.mocap.sourcemotion.get_world(motion.joints, motion.rotations[frame], motion.root_translations[frame])
        deltas = {
            name: rigmodules.mocap.rotations.quaternion_multiply(source_world[index], rigmodules.mocap.rotations.quaternion_inverse(source_rest[index]))
            for name, index in source_by_name.items()
        }
        root = tuple(profile.scale * component for component in rigmodules.mocap.rotations.quaternion_rotate(
            profile.alignment, motion.root_translations[frame]))
        poses.append(_get_pose(skeleton, retarget_map, profile, deltas, root))
    _keep_continuous(poses)
    return _build_clip(skeleton, poses, motion.frame_rate, start_frame, _get_included(skeleton, retarget_map, include_unmapped))


def get_bind_pose_clip(
    skeleton: rigmodules.mocap.target.TargetSkeleton, retarget_map: RetargetMap, profile: RetargetProfile, start_frame: int = 1,
    include_unmapped: bool = True, frame_rate: float = 30.0,
) -> dict:
    """The one pose clip that poses the rig like the source's bind pose: every mapped joint turned by its match, the
    root where the rig's root rests. Pose the rig with it (`poseRigFromJointPose`) to see the match."""
    pose = _get_pose(skeleton, retarget_map, profile, {}, skeleton.joints[0].rest_translate)
    return _build_clip(skeleton, [pose], frame_rate, start_frame, _get_included(skeleton, retarget_map, include_unmapped))


def write_joint_clip(clip: dict, path: str) -> None:
    """Writes a JointClip file, compact like rigmodules.jointclip does (that module imports Maya, so this package
    can't share its writer). A failed write leaves an existing file as it was."""
    _write_json(path, clip, separators=(",", ":"))


def write_profile(profile: RetargetProfile, path: str) -> None:
    data = {
        "formatVersion": PROFILE_FORMAT_VERSION,
        "source": profile.source_name,
        "scale": profile.scale,
        "alignment": list(profile.alignment),
        "match": {f"{side}/{usage}": list(rotation) for (side, usage), rotation in sorted(profile.match.items())},
    }
    _write_json(path, data, indent=4)


def read_profile(path: str) -> RetargetProfile:
    """Reads a profile file. Raises FileNotFoundError, and ValueError listing every problem found."""
    with open(path, encoding="utf-8") as handle:
        try:
            data = json.load(handle)
        except json.JSONDecodeError as error:
            raise ValueError(f"{path} is not valid JSON: {error}") from error
    if not isinstance(data, dict) or data.get("formatVersion") != PROFILE_FORMAT_VERSION:
        raise ValueError(f"{path}: formatVersion is not {PROFILE_FORMAT_VERSION}.")
    problems = []

    def is_quaternion(value: object) -> bool:
        return isinstance(value, list) and len(value) == 4 and all(isinstance(item, (int, float)) for item in value)

    if not isinstance(data.get("source"), str):
        problems.append("source is missing or not a string")
    if not isinstance(data.get("scale"), (int, float)) or isinstance(data.get("scale"), bool):
        problems.append("scale is missing or not a number")
    if not is_quaternion(data.get("alignment")):
        problems.append("alignment is not four numbers")
    match_data = data.get("match")
    match: dict[rigmodules.mocap.target.Markup, rigmodules.mocap.rotations.Quaternion] = {}
    if not isinstance(match_data, dict):
        problems.append("match is missing or not an object")
    else:
        for key, rotation in match_data.items():
            side, _, usage = key.partition("/")
            if not side or not usage:
                problems.append(f"match key '{key}' is not 'side/usage'")
            elif not is_quaternion(rotation):
                problems.append(f"match.{key} is not four numbers")
            else:
                match[(side, usage)] = tuple(float(value) for value in rotation)
    if problems:
        raise ValueError(f"{path}: " + "; ".join(problems))
    return RetargetProfile(data["source"], float(data["scale"]), tuple(float(value) for value in data["alignment"]), match)


# ---- internals ----------------------------------------------------------------------------------


def _check_map(motion: rigmodules.mocap.sourcemotion.SourceMotion, skeleton: rigmodules.mocap.target.TargetSkeleton, retarget_map: RetargetMap) -> None:
    problems = []
    names = {joint.name for joint in motion.joints}
    for mapped in retarget_map.joints:
        if mapped.source not in names:
            problems.append(f"the source has no joint '{mapped.source}'")
        if not skeleton.has(mapped.target):
            problems.append(f"the rig has no joint {list(mapped.target)}")
        if mapped.aim is not None and not skeleton.has(mapped.aim):
            problems.append(f"the rig has no joint {list(mapped.aim)}, the aim of {list(mapped.target)}")
    if problems:
        raise ValueError(f"The map '{retarget_map.name}' doesn't fit: " + "; ".join(sorted(set(problems))) + ".")


def _write_json(path: str, data: object, **dump_arguments: object) -> None:
    temp = path + ".tmp"
    with open(temp, "w", encoding="utf-8") as handle:
        json.dump(data, handle, **dump_arguments)
    os.replace(temp, path)


def _check_profile(retarget_map: RetargetMap, profile: RetargetProfile) -> None:
    missing = [list(mapped.target) for mapped in retarget_map.joints if mapped.target not in profile.match]
    if missing:
        raise ValueError(f"The profile has no match for {missing}: build it again for this map.")


def _get_aim(skeleton: rigmodules.mocap.target.TargetSkeleton, index: int, mapped: MappedJoint) -> int | None:
    if mapped.aim is not None:
        return skeleton.index_of(mapped.aim)
    # The farthest child: a joint's bone points at its main child, and a ribbon or twist joint sits at 0.
    children = skeleton.get_children(index)
    if not children:
        return None
    farthest = max(children, key=lambda child: sum(component * component for component in skeleton.joints[child].rest_translate))
    return farthest if any(skeleton.joints[farthest].rest_translate) else None


def _subtract(a: rigmodules.mocap.rotations.Vector, b: rigmodules.mocap.rotations.Vector) -> rigmodules.mocap.rotations.Vector:
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def _get_pose(
    skeleton: rigmodules.mocap.target.TargetSkeleton,
    retarget_map: RetargetMap,
    profile: RetargetProfile,
    deltas: dict[str, rigmodules.mocap.rotations.Quaternion],
    root_translate: rigmodules.mocap.rotations.Vector,
) -> list[tuple[rigmodules.mocap.rotations.Vector, rigmodules.mocap.rotations.Quaternion]]:
    """Every rig joint's local translate and rotate for one frame. `deltas` are the source joints' world rotations
    since rest (empty for the bind pose). A joint the map doesn't drive keeps its rest local, so it follows its
    parent."""
    mapped_by_markup = {mapped.target: mapped for mapped in retarget_map.joints}
    _, rest_world = skeleton.get_rest_world()
    world: list[rigmodules.mocap.rotations.Quaternion] = []
    pose: list[tuple[rigmodules.mocap.rotations.Vector, rigmodules.mocap.rotations.Quaternion]] = []
    for index, joint in enumerate(skeleton.joints):
        mapped = mapped_by_markup.get(joint.markup)
        if mapped is None:
            rotation = joint.rest_rotate if joint.parent is None else rigmodules.mocap.rotations.quaternion_multiply(
                world[joint.parent], joint.rest_rotate)
        else:
            delta = rigmodules.mocap.rotations.quaternion_share(deltas.get(mapped.source, rigmodules.mocap.rotations.IDENTITY_QUATERNION), mapped.share)
            # The world delta turns about world axes, so the alignment carries it from the source's axes to the rig's.
            delta = rigmodules.mocap.rotations.quaternion_multiply(
                rigmodules.mocap.rotations.quaternion_multiply(profile.alignment, delta), rigmodules.mocap.rotations.quaternion_inverse(profile.alignment))
            matched = rigmodules.mocap.rotations.quaternion_multiply(profile.match[mapped.target], rest_world[index])
            rotation = rigmodules.mocap.rotations.quaternion_multiply(delta, matched)
        world.append(rotation)
        if joint.parent is None:
            pose.append((root_translate if index == 0 else joint.rest_translate, rotation))
        else:
            local = rigmodules.mocap.rotations.quaternion_multiply(rigmodules.mocap.rotations.quaternion_inverse(world[joint.parent]), rotation)
            pose.append((joint.rest_translate, local))
    return pose


def _keep_continuous(poses: list[list[tuple[rigmodules.mocap.rotations.Vector, rigmodules.mocap.rotations.Quaternion]]]) -> None:
    """Flips a quaternion to the sign nearest the frame before, so a curve through the frames doesn't flip."""
    for frame in range(1, len(poses)):
        for joint, (translate, rotation) in enumerate(poses[frame]):
            poses[frame][joint] = (translate, rigmodules.mocap.rotations.quaternion_nearest(rotation, poses[frame - 1][joint][1]))


def _get_included(skeleton: rigmodules.mocap.target.TargetSkeleton, retarget_map: RetargetMap, include_unmapped: bool) -> list[int]:
    """The joints of the clip, parents first: every joint, or the ones the map drives."""
    if include_unmapped:
        return list(range(len(skeleton.joints)))
    mapped = {mapped.target for mapped in retarget_map.joints}
    return [index for index, joint in enumerate(skeleton.joints) if joint.markup in mapped]


def _relative_to_ancestor(
    skeleton: rigmodules.mocap.target.TargetSkeleton, index: int, included: set[int],
    locals_: list[tuple[rigmodules.mocap.rotations.Vector, rigmodules.mocap.rotations.Quaternion]],
) -> tuple[int | None, rigmodules.mocap.rotations.Vector, rigmodules.mocap.rotations.Quaternion]:
    """A joint's nearest ancestor in the clip, and its translate and rotation relative to it: the locals of the
    joints between, composed. A joint whose parent is in the clip gets its own local unchanged."""
    chain = [index]
    while skeleton.joints[chain[-1]].parent is not None and skeleton.joints[chain[-1]].parent not in included:
        chain.append(skeleton.joints[chain[-1]].parent)
    ancestor = skeleton.joints[chain[-1]].parent
    translate, rotation = locals_[chain[-1]]
    for link in reversed(chain[:-1]):
        link_translate, link_rotation = locals_[link]
        offset = rigmodules.mocap.rotations.quaternion_rotate(rotation, link_translate)
        translate = (translate[0] + offset[0], translate[1] + offset[1], translate[2] + offset[2])
        rotation = rigmodules.mocap.rotations.quaternion_multiply(rotation, link_rotation)
    return ancestor, translate, rotation


def _build_clip(
    skeleton: rigmodules.mocap.target.TargetSkeleton, poses: list[list[tuple[rigmodules.mocap.rotations.Vector, rigmodules.mocap.rotations.Quaternion]]],
    frame_rate: float, start_frame: int, included: list[int],
) -> dict:
    members = set(included)
    rest_locals = [(joint.rest_translate, joint.rest_rotate) for joint in skeleton.joints]
    paths: dict[int, str] = {}
    joints = []
    for index in included:
        joint = skeleton.joints[index]
        ancestor, rest_translate, rest_rotate = _relative_to_ancestor(skeleton, index, members, rest_locals)
        paths[index] = joint.name if ancestor is None else f"{paths[ancestor]}/{joint.name}"
        joints.append({
            "path": paths[index],
            "markup": json.dumps({
                "markupVersion": _MARKUP_VERSION, "side": joint.markup[0], "usage": joint.markup[1],
                "export": joint.export, "skin": joint.skin}),
            "rest": _transform(rest_translate, rest_rotate, joint.rest_scale),
        })
    clip_poses = []
    for pose in poses:
        clip_pose = []
        for index in included:
            _, translate, rotation = _relative_to_ancestor(skeleton, index, members, pose)
            clip_pose.append(_transform(translate, rotation, skeleton.joints[index].rest_scale))
        clip_poses.append(clip_pose)
    return {"formatVersion": CLIP_FORMAT_VERSION, "frameRate": frame_rate, "startFrame": start_frame, "joints": joints, "poses": clip_poses}


def _transform(translate: rigmodules.mocap.rotations.Vector, rotate: rigmodules.mocap.rotations.Quaternion, scale: rigmodules.mocap.rotations.Vector) -> dict:
    return {"translate": list(translate), "rotate": list(rotate), "scale": list(scale)}
