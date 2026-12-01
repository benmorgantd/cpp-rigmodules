"""Motion capture onto a rig: readers, a retarget, and the JointClip it writes. Nothing here imports Maya.

    import rigmodules.mocap.asfamc
    import rigmodules.mocap.retarget
    import rigmodules.mocap.sourcemotion
    import rigmodules.mocap.target

    motion = rigmodules.mocap.asfamc.read_cmu(asf, amc)                  # a SourceMotion at 120 fps, centimeters
    motion = rigmodules.mocap.sourcemotion.resample(motion, 30.0)
    skeleton = rigmodules.mocap.target.read_skeleton(skeleton_json)
    retarget_map = rigmodules.mocap.retarget.read_map(rigmodules.mocap.MAPS["cmu_asf"])
    profile = rigmodules.mocap.retarget.build_profile(motion, skeleton, retarget_map)
    clip = rigmodules.mocap.retarget.retarget(motion, skeleton, retarget_map, profile)
    rigmodules.mocap.retarget.write_joint_clip(clip, clip_path)          # then animateRigFromJointClip

The design is in design/mocap-retarget.md.
"""

import os

_MAPS_FOLDER = os.path.join(os.path.dirname(__file__), "maps")

# The retarget maps that ship with the package, by name.
MAPS = {"cmu_asf": os.path.join(_MAPS_FOLDER, "cmu_to_standard.json")}
