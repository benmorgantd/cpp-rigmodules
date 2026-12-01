"""Reader for the CMU motion capture formats: an ASF skeleton and an AMC take, into a SourceMotion.

ASF is the skeleton: each bone's `direction` and `length` in world axes, its `axis` (the orientation of its channel
frame, the angles applied in the order its `axis` line names) and the `dof` the take drives. AMC is the take: one
line per bone and frame, its dof values in degrees. Lengths are in ASF units, which the file's `:units length` turns
into inches (`length / scale`), so this reader multiplies by 2.54 / scale to get centimeters.

The frame of a bone follows the Maya skeleton the CMU users build from these files (jointOrient = the parent's
axis frame inverted times the bone's, the dof as the joint's rotate in the order its axes name, translate = the
parent's bone vector in the parent's frame), because that skeleton animates correctly and so is the reference this
reader is tested against (tests/maya/fixtures/mocap). It imports no Maya.
"""

from __future__ import annotations

import dataclasses
import math

import rigmodules.mocap.rotations
import rigmodules.mocap.sourcemotion

CENTIMETERS_PER_INCH = 2.54
_ROTATE_ORDERS = {"xyz", "yzx", "zxy", "xzy", "yxz", "zyx"}
_ROOT = "root"


@dataclasses.dataclass
class AsfBone:
    name: str
    direction: rigmodules.mocap.rotations.Vector = (0.0, 0.0, 0.0)
    length: float = 0.0
    axis: tuple[float, float, float] = (0.0, 0.0, 0.0)
    axis_order: str = "xyz"
    dof: list[str] = dataclasses.field(default_factory=list)


@dataclasses.dataclass
class AsfSkeleton:
    angle_is_degrees: bool
    length_scale: float
    root_order: list[str]
    root_axis_order: str
    root_position: rigmodules.mocap.rotations.Vector
    root_orientation: tuple[float, float, float]
    bones: dict[str, AsfBone]
    parents: dict[str, str]
    children: dict[str, list[str]]


def read_asf(path: str) -> AsfSkeleton:
    """Reads an ASF file. Raises ValueError for a file with no bones or a hierarchy that names a bone it lacks."""
    angle_is_degrees = True
    length_scale = 1.0
    root_order = ["tx", "ty", "tz", "rx", "ry", "rz"]
    root_axis_order = "xyz"
    root_position = (0.0, 0.0, 0.0)
    root_orientation = (0.0, 0.0, 0.0)
    bones: dict[str, AsfBone] = {}
    parents: dict[str, str] = {}
    children: dict[str, list[str]] = {}

    section = None
    current: AsfBone | None = None
    with open(path, encoding="utf-8", errors="ignore") as handle:
        for raw in handle:
            line = raw.split("#", 1)[0].strip()
            if not line:
                continue
            if line.startswith(":"):
                section = line[1:].split()[0].lower()
                continue
            tokens = line.split()
            key = tokens[0].lower()
            if section == "units":
                if key == "angle" and len(tokens) > 1:
                    angle_is_degrees = tokens[1].lower().startswith("deg")
                elif key == "length" and len(tokens) > 1:
                    length_scale = float(tokens[1])
            elif section == "root":
                if key == "order":
                    root_order = [token.lower() for token in tokens[1:]]
                elif key == "axis" and len(tokens) > 1:
                    root_axis_order = tokens[1].lower()
                elif key == "position" and len(tokens) >= 4:
                    root_position = (float(tokens[1]), float(tokens[2]), float(tokens[3]))
                elif key == "orientation" and len(tokens) >= 4:
                    root_orientation = (float(tokens[1]), float(tokens[2]), float(tokens[3]))
            elif section == "bonedata":
                if key == "begin":
                    current = AsfBone("")
                elif key == "end":
                    if current is not None and current.name:
                        bones[current.name] = current
                    current = None
                elif current is not None:
                    if key == "name" and len(tokens) > 1:
                        current.name = tokens[1]
                    elif key == "direction" and len(tokens) >= 4:
                        current.direction = (float(tokens[1]), float(tokens[2]), float(tokens[3]))
                    elif key == "length" and len(tokens) >= 2:
                        current.length = float(tokens[1])
                    elif key == "axis" and len(tokens) >= 4:
                        current.axis = (float(tokens[1]), float(tokens[2]), float(tokens[3]))
                        current.axis_order = tokens[4].lower() if len(tokens) > 4 else "xyz"
                    elif key == "dof":
                        current.dof = [token.lower() for token in tokens[1:]]
            elif section == "hierarchy":
                if key in ("begin", "end"):
                    continue
                children[tokens[0]] = tokens[1:]
                for child in tokens[1:]:
                    parents[child] = tokens[0]

    if not bones:
        raise ValueError(f"{path} has no bones.")
    for parent, names in children.items():
        for name in [parent] + names:
            if name != _ROOT and name not in bones:
                raise ValueError(f"{path}: the hierarchy names the bone '{name}', which the file doesn't define.")
    return AsfSkeleton(
        angle_is_degrees, length_scale, root_order, root_axis_order, root_position, root_orientation, bones, parents, children)


def read_amc(path: str) -> tuple[bool, list[dict[str, list[float]]]]:
    """Reads an AMC file: whether its angles are degrees, and per frame each bone's values by name."""
    is_degrees = True
    frames: list[dict[str, list[float]]] = []
    with open(path, encoding="utf-8", errors="ignore") as handle:
        for raw in handle:
            line = raw.split("#", 1)[0].strip()
            if not line:
                continue
            if line.startswith(":"):
                directive = line[1:].split()[0].upper()
                if directive == "RADIANS":
                    is_degrees = False
                elif directive == "DEGREES":
                    is_degrees = True
                continue
            tokens = line.split()
            if len(tokens) == 1 and tokens[0].isdigit():
                frames.append({})
            elif frames:
                frames[-1][tokens[0]] = [float(token) for token in tokens[1:]]
    if not frames:
        raise ValueError(f"{path} has no frames.")
    return is_degrees, frames


def read_cmu(asf_path: str, amc_path: str, frame_rate: float = 120.0) -> rigmodules.mocap.sourcemotion.SourceMotion:
    """The take in amc_path on the skeleton in asf_path as a SourceMotion in centimeters. CMU takes are captured at
    120 frames per second, which the AMC file doesn't say. Raises ValueError for either file's problems."""
    skeleton = read_asf(asf_path)
    amc_is_degrees, frames = read_amc(amc_path)
    to_cm = CENTIMETERS_PER_INCH / skeleton.length_scale

    names = [_ROOT]
    for name in names:
        names.extend(skeleton.children.get(name, []))
    index_of = {name: index for index, name in enumerate(names)}

    frame_matrices = {_ROOT: _axis_frame(skeleton.root_axis_order, skeleton.root_orientation, skeleton.angle_is_degrees)}
    for name in names[1:]:
        bone = skeleton.bones[name]
        frame_matrices[name] = _axis_frame(bone.axis_order, bone.axis, skeleton.angle_is_degrees)

    joints: list[rigmodules.mocap.sourcemotion.SourceJoint] = []
    rest_rotations: list[rigmodules.mocap.rotations.Matrix] = []
    for name in names:
        if name == _ROOT:
            joints.append(rigmodules.mocap.sourcemotion.SourceJoint(
                _ROOT, None, (0.0, 0.0, 0.0), rigmodules.mocap.rotations.matrix_to_quaternion(frame_matrices[_ROOT]), (0.0, 0.0, 0.0)))
            rest_rotations.append(frame_matrices[_ROOT])
            continue
        bone = skeleton.bones[name]
        parent = skeleton.parents[name]
        parent_frame = frame_matrices[parent]
        rest = rigmodules.mocap.rotations.matrix_multiply(rigmodules.mocap.rotations.matrix_transpose(parent_frame), frame_matrices[name])
        # The joint sits at the tip of its parent's bone: the offset is that bone, in the parent's frame.
        if parent == _ROOT:
            offset = (0.0, 0.0, 0.0)
        else:
            parent_bone = skeleton.bones[parent]
            offset = tuple(component * parent_bone.length for component in parent_bone.direction)
        translate = rigmodules.mocap.rotations.matrix_rotate(rigmodules.mocap.rotations.matrix_transpose(parent_frame), offset)
        bone_vector = tuple(component * bone.length * to_cm for component in bone.direction)
        joints.append(rigmodules.mocap.sourcemotion.SourceJoint(
            name, index_of[parent], tuple(component * to_cm for component in translate),
            rigmodules.mocap.rotations.matrix_to_quaternion(rest), bone_vector))
        rest_rotations.append(rest)

    root_dofs = skeleton.root_order
    new_rotations: list[list[rigmodules.mocap.rotations.Quaternion]] = []
    translations: list[rigmodules.mocap.rotations.Vector] = []
    previous: list[rigmodules.mocap.rotations.Quaternion | None] = [None] * len(names)
    for frame in frames:
        row: list[rigmodules.mocap.rotations.Quaternion] = []
        for index, name in enumerate(names):
            dofs = root_dofs if name == _ROOT else skeleton.bones[name].dof
            values = frame.get(name, [])
            turn = _channel_matrix(dofs, values, amc_is_degrees)
            quaternion = rigmodules.mocap.rotations.matrix_to_quaternion(rigmodules.mocap.rotations.matrix_multiply(rest_rotations[index], turn))
            if previous[index] is not None:
                quaternion = rigmodules.mocap.rotations.quaternion_nearest(quaternion, previous[index])
            previous[index] = quaternion
            row.append(quaternion)
        new_rotations.append(row)
        translations.append(_root_translation(root_dofs, frame.get(_ROOT, []), skeleton.root_position, to_cm))
    return rigmodules.mocap.sourcemotion.SourceMotion(joints, frame_rate, new_rotations, translations)


def _to_radians(value: float, is_degrees: bool) -> float:
    return math.radians(value) if is_degrees else value


def _axis_frame(order: str, angles: tuple[float, float, float], is_degrees: bool) -> rigmodules.mocap.rotations.Matrix:
    """The matrix of an `axis` line: each angle about the axis its position in `order` names, in that order."""
    return rigmodules.mocap.rotations.euler_matrix({axis: _to_radians(angle, is_degrees) for axis, angle in zip(order, angles)}, order)


def _channel_matrix(dofs: list[str], values: list[float], is_degrees: bool) -> rigmodules.mocap.rotations.Matrix:
    """The rotation of a bone's rotate channels on one frame. A bone the take doesn't list, or an axis the bone has
    no dof for, doesn't turn. Three rotate axes turn in the order they are listed, any other set in x, y, z order,
    which is how the Maya skeleton the files are checked against sets its rotate order."""
    angles: dict[str, float] = {}
    for dof, value in zip(dofs, values):
        if dof.startswith("r"):
            angles[dof[1]] = _to_radians(value, is_degrees)
    letters = "".join(dof[1] for dof in dofs if dof.startswith("r"))
    return rigmodules.mocap.rotations.euler_matrix(angles, letters if letters in _ROTATE_ORDERS else "xyz")


def _root_translation(dofs: list[str], values: list[float], position: rigmodules.mocap.rotations.Vector, to_cm: float) -> rigmodules.mocap.rotations.Vector:
    translation = list(position)
    for dof, value in zip(dofs, values):
        if dof.startswith("t"):
            translation["xyz".index(dof[1])] = value
    return (translation[0] * to_cm, translation[1] * to_cm, translation[2] * to_cm)
