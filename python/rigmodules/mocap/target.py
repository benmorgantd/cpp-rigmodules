"""The target skeleton of a retarget: a rig skeleton's joints at rest, read from its skeleton.json.

A skeleton file (the asset's `skeletons/<name>/skeleton.json`) lists each joint with its markup, its parent's markup
and its local rest matrix (Maya's 16 numbers, row vectors, translation in the last row). A retarget only needs the
rest, so this reads the file without Maya. Names are the file's, never resolved against a scene.
"""

from __future__ import annotations

import dataclasses
import json

import rigmodules.mocap.rotations

SKELETON_FORMAT_VERSION = 1

Markup = tuple[str, str]


@dataclasses.dataclass
class TargetJoint:
    name: str
    markup: Markup                       # (side, usage)
    export: bool
    skin: bool
    parent: int | None
    rest_translate: rigmodules.mocap.rotations.Vector     # local to the parent, centimeters
    rest_rotate: rigmodules.mocap.rotations.Quaternion    # local to the parent
    rest_scale: rigmodules.mocap.rotations.Vector


@dataclasses.dataclass
class TargetSkeleton:
    """The joints, parents first."""

    joints: list[TargetJoint]

    def __post_init__(self) -> None:
        self._index_by_markup = {joint.markup: index for index, joint in enumerate(self.joints)}

    def index_of(self, markup: Markup) -> int:
        try:
            return self._index_by_markup[markup]
        except KeyError:
            raise KeyError(f"The target skeleton has no joint with markup {list(markup)}.") from None

    def has(self, markup: Markup) -> bool:
        return markup in self._index_by_markup

    def get_children(self, index: int) -> list[int]:
        return [child for child, joint in enumerate(self.joints) if joint.parent == index]

    def get_rest_world(self) -> tuple[list[rigmodules.mocap.rotations.Vector], list[rigmodules.mocap.rotations.Quaternion]]:
        positions: list[rigmodules.mocap.rotations.Vector] = []
        orientations: list[rigmodules.mocap.rotations.Quaternion] = []
        for joint in self.joints:
            if joint.parent is None:
                positions.append(joint.rest_translate)
                orientations.append(joint.rest_rotate)
                continue
            offset = rigmodules.mocap.rotations.quaternion_rotate(orientations[joint.parent], joint.rest_translate)
            parent = positions[joint.parent]
            positions.append((parent[0] + offset[0], parent[1] + offset[1], parent[2] + offset[2]))
            orientations.append(rigmodules.mocap.rotations.quaternion_multiply(orientations[joint.parent], joint.rest_rotate))
        return positions, orientations

    def get_ground_height(self) -> float:
        """How high the first root is above the lowest joint at rest."""
        positions, _ = self.get_rest_world()
        return positions[0][1] - min(position[1] for position in positions)


def read_skeleton(path: str) -> TargetSkeleton:
    """Reads a skeleton file. Raises FileNotFoundError, and ValueError for a file that isn't a skeleton of version 1,
    a joint that comes before its parent, two joints with the same markup, or a matrix that isn't 16 numbers."""
    with open(path, encoding="utf-8") as handle:
        try:
            data = json.load(handle)
        except json.JSONDecodeError as error:
            raise ValueError(f"{path} is not valid JSON: {error}") from error
    if not isinstance(data, dict) or data.get("formatVersion") != SKELETON_FORMAT_VERSION:
        raise ValueError(f"{path}: formatVersion is not {SKELETON_FORMAT_VERSION}.")
    entries = data.get("joints")
    if not isinstance(entries, list) or not entries:
        raise ValueError(f"{path} has no joints.")

    # The file is sorted by name, so order the joints parents first by depth.
    by_markup: dict[Markup, dict] = {}
    for entry in entries:
        markup = _get_markup(entry.get("markup"), path)
        if markup in by_markup:
            raise ValueError(f"{path}: two joints have the markup {list(markup)}.")
        by_markup[markup] = entry

    def get_depth(markup: Markup, seen: tuple[Markup, ...] = ()) -> int:
        if markup in seen:
            raise ValueError(f"{path}: {list(markup)} is its own ancestor.")
        parent = by_markup[markup].get("parent")
        if parent is None:
            return 0
        parent_markup = _get_markup(parent, path)
        if parent_markup not in by_markup:
            raise ValueError(f"{path}: {list(markup)} has the parent {list(parent_markup)}, which isn't in the file.")
        return 1 + get_depth(parent_markup, seen + (markup,))

    ordered = sorted(by_markup, key=lambda markup: (get_depth(markup), markup))
    index_by_markup = {markup: index for index, markup in enumerate(ordered)}
    joints: list[TargetJoint] = []
    for markup in ordered:
        entry = by_markup[markup]
        matrix = entry.get("restLocal")
        if not isinstance(matrix, list) or len(matrix) != 16:
            raise ValueError(f"{path}: {list(markup)}.restLocal is not 16 numbers.")
        parent = entry.get("parent")
        rotation, scale = _decompose(matrix)
        joints.append(TargetJoint(
            entry["name"], markup, bool(entry.get("export", True)), bool(entry.get("skin", True)),
            None if parent is None else index_by_markup[_get_markup(parent, path)],
            (float(matrix[12]), float(matrix[13]), float(matrix[14])), rotation, scale))
    return TargetSkeleton(joints)


def _get_markup(value: object, path: str) -> Markup:
    if not isinstance(value, list) or len(value) != 2 or not all(isinstance(item, str) for item in value):
        raise ValueError(f"{path}: a markup must be [side, usage], not {value!r}.")
    return (value[0], value[1])


def _decompose(matrix: list[float]) -> tuple[rigmodules.mocap.rotations.Quaternion, rigmodules.mocap.rotations.Vector]:
    """The rotation and scale of Maya's row-vector matrix: each row is an axis, its length the scale."""
    rows = [matrix[0:3], matrix[4:7], matrix[8:11]]
    scale = tuple(sum(component * component for component in row) ** 0.5 for row in rows)
    unit = [[component / length if length else 0.0 for component in row] for row, length in zip(rows, scale)]
    # A row-vector matrix's rows are the local axes in the parent's frame, which are a column-vector matrix's columns.
    column_matrix = tuple(tuple(unit[column][row] for column in range(3)) for row in range(3))
    return rigmodules.mocap.rotations.matrix_to_quaternion(column_matrix), scale
