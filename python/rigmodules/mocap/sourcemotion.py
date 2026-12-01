"""SourceMotion: what every mocap reader produces and the retarget consumes.

A joint tree at rest and, per frame, each joint's rotation local to its parent plus the root's translation. It holds
no Maya objects, no file format and no names from a rig: a reader (asfamc, later BVH) turns its file into this, and
`retarget` turns this into a JointClip for a rig. Lengths are centimeters and rotations are unit quaternions
(x, y, z, w), local to the parent as a JointClip stores them.
"""

from __future__ import annotations

import dataclasses

import rigmodules.mocap.rotations


@dataclasses.dataclass
class SourceJoint:
    """One joint of the source skeleton. The tree is stored parents first."""

    name: str
    parent: int | None
    rest_translate: rigmodules.mocap.rotations.Vector   # local to the parent, in the parent's joint space
    rest_rotate: rigmodules.mocap.rotations.Quaternion  # local to the parent
    bone: rigmodules.mocap.rotations.Vector             # the segment this joint turns, world axes at rest, from the joint to its tip


@dataclasses.dataclass
class SourceMotion:
    """A source skeleton and its animation. rotations[frame][joint] is the joint's local rotation on that frame,
    root_translations[frame] the root's translation (the root has no parent, so this is its world position)."""

    joints: list[SourceJoint]
    frame_rate: float
    rotations: list[list[rigmodules.mocap.rotations.Quaternion]]
    root_translations: list[rigmodules.mocap.rotations.Vector]

    @property
    def frame_count(self) -> int:
        return len(self.rotations)

    def index_of(self, name: str) -> int:
        for index, joint in enumerate(self.joints):
            if joint.name == name:
                return index
        raise KeyError(f"The source skeleton has no joint '{name}'.")

    def get_rest_world(self) -> tuple[list[rigmodules.mocap.rotations.Vector], list[rigmodules.mocap.rotations.Quaternion]]:
        """Each joint's world position and rotation at rest."""
        return get_world(self.joints, [joint.rest_rotate for joint in self.joints], self.joints[0].rest_translate)

    def get_ground_height(self) -> float:
        """How high the root is above the lowest point of the skeleton at rest: a joint or a bone's tip. The
        retarget scales the root's travel by the ratio of two skeletons' heights."""
        positions, _ = self.get_rest_world()
        tips = [position[1] + joint.bone[1] for position, joint in zip(positions, self.joints)]
        return positions[0][1] - min([position[1] for position in positions] + tips)


def get_world(
    joints: list[SourceJoint], local_rotations: list[rigmodules.mocap.rotations.Quaternion], root_translate: rigmodules.mocap.rotations.Vector,
) -> tuple[list[rigmodules.mocap.rotations.Vector], list[rigmodules.mocap.rotations.Quaternion]]:
    """World positions and rotations of joints (parents first) from their local rotations, each joint's rest
    translation and the root's translation."""
    positions: list[rigmodules.mocap.rotations.Vector] = []
    orientations: list[rigmodules.mocap.rotations.Quaternion] = []
    for joint, local in zip(joints, local_rotations):
        if joint.parent is None:
            positions.append(root_translate)
            orientations.append(local)
            continue
        parent_position, parent_orientation = positions[joint.parent], orientations[joint.parent]
        offset = rigmodules.mocap.rotations.quaternion_rotate(parent_orientation, joint.rest_translate)
        positions.append((parent_position[0] + offset[0], parent_position[1] + offset[1], parent_position[2] + offset[2]))
        orientations.append(rigmodules.mocap.rotations.quaternion_multiply(parent_orientation, local))
    return positions, orientations


def resample(motion: SourceMotion, frame_rate: float) -> SourceMotion:
    """The motion at another frame rate. Rotations slerp and the root translation interpolates linearly between the
    two source frames around each new one, and the last source frame is kept. Dropping frames instead would skip
    the fast ones."""
    if frame_rate <= 0.0:
        raise ValueError(f"The frame rate must be above 0, not {frame_rate}.")
    if motion.frame_count == 0:
        raise ValueError("The motion has no frames.")
    duration = (motion.frame_count - 1) / motion.frame_rate
    count = int(duration * frame_rate + 1e-9) + 1
    new_rotations: list[list[rigmodules.mocap.rotations.Quaternion]] = []
    new_translations: list[rigmodules.mocap.rotations.Vector] = []
    for index in range(count):
        position = min(index / frame_rate * motion.frame_rate, motion.frame_count - 1)
        before = int(position)
        after = min(before + 1, motion.frame_count - 1)
        blend = position - before
        new_rotations.append([
            rigmodules.mocap.rotations.quaternion_slerp(a, b, blend)
            for a, b in zip(motion.rotations[before], motion.rotations[after])
        ])
        a, b = motion.root_translations[before], motion.root_translations[after]
        new_translations.append(tuple(a[axis] + (b[axis] - a[axis]) * blend for axis in range(3)))
    return SourceMotion(motion.joints, frame_rate, new_rotations, new_translations)
