"""The whole retarget from files to a JointClip file, for a tool that has paths and no need of the steps between.

A new source format adds a reader that returns a SourceMotion (rigmodules.mocap.asfamc.read_cmu is the model) and a function here that
calls it, and the rest is shared. Paths come from the caller (D24): this module never resolves an asset id.
"""

from __future__ import annotations

import os

import rigmodules.mocap
import rigmodules.mocap.asfamc
import rigmodules.mocap.retarget
import rigmodules.mocap.sourcemotion
import rigmodules.mocap.target


def retarget_cmu(
    asf_path: str,
    amc_path: str,
    skeleton_path: str,
    clip_path: str,
    frame_rate: float = 30.0,
    start_frame: int = 1,
    profile_path: str | None = None,
    bind_pose_path: str | None = None,
    map_path: str | None = None,
) -> rigmodules.mocap.retarget.RetargetProfile:
    """Writes the CMU take as a JointClip file for the rig whose skeleton file is skeleton_path. frame_rate is the
    scene's (the solve refuses a clip at another rate). With profile_path, an existing profile is used and a missing
    one is made and written there, so a rig keeps one match for all its takes. With bind_pose_path, the one pose clip
    that poses the rig like the source's bind pose is written too (`poseRigFromJointPose` it first). map_path
    defaults to the CMU map that ships with the package. Returns the profile."""
    motion = rigmodules.mocap.sourcemotion.resample(rigmodules.mocap.asfamc.read_cmu(asf_path, amc_path), frame_rate)
    skeleton = rigmodules.mocap.target.read_skeleton(skeleton_path)
    retarget_map = rigmodules.mocap.retarget.read_map(map_path or rigmodules.mocap.MAPS["cmu_asf"])
    if profile_path and os.path.isfile(profile_path):
        profile = rigmodules.mocap.retarget.read_profile(profile_path)
    else:
        profile = rigmodules.mocap.retarget.build_profile(motion, skeleton, retarget_map)
        if profile_path:
            rigmodules.mocap.retarget.write_profile(profile, profile_path)
    rigmodules.mocap.retarget.write_joint_clip(rigmodules.mocap.retarget.retarget(motion, skeleton, retarget_map, profile, start_frame), clip_path)
    if bind_pose_path:
        bind = rigmodules.mocap.retarget.get_bind_pose_clip(skeleton, retarget_map, profile, start_frame)
        bind["frameRate"] = frame_rate
        rigmodules.mocap.retarget.write_joint_clip(bind, bind_pose_path)
    return profile
