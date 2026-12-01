"""Records the Maya skeleton of cmu_maya_import.py as the reference for the plain Python CMU reader.

Run it with mayapy (through python/mayalaunch, never by hand-built command lines):

    mayapy tools/mocap/make_oracle.py <asf> <amc> <output.json> [frame ...]

It builds the skeleton, keys the take and writes, for each chosen AMC frame (1 based), every joint's world matrix
(Maya's 16 numbers, in the ASF's own units, the end tip joints left out). tests/maya/concepts/test_mocap.py compares
`rigmodules.mocap.asfamc` with the file, so the reader is checked against a skeleton that is known to animate right.
"""

import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "python"))

import mayalaunch.standalone  # noqa: E402

mayalaunch.standalone.start_standalone()

import maya.cmds as cmds  # noqa: E402

import cmu_maya_import  # noqa: E402

DEFAULT_FRAMES = [1, 2, 40, 120, 200, 343]


def main() -> None:
    asf, amc, output = sys.argv[1:4]
    requested = [int(value) for value in sys.argv[4:]] or DEFAULT_FRAMES
    cmu_maya_import.create_skeleton_from_asf(asf)
    cmu_maya_import.animate_skeleton_from_amc(amc)
    last = int(cmds.playbackOptions(query=True, maxTime=True))
    joints = [joint for joint in cmds.ls(type="joint", long=True) if not joint.endswith("_end")]
    joints.sort(key=lambda joint: (joint.count("|"), joint))
    frames = {}
    for frame in [frame for frame in requested if frame <= last]:
        frames[str(frame)] = {
            joint.split("|")[-1]: cmds.getAttr(joint + ".worldMatrix[0]", time=frame) for joint in joints
        }
    with open(output, "w", encoding="utf-8") as handle:
        json.dump({"asf": os.path.basename(asf), "amc": os.path.basename(amc), "frames": frames}, handle, separators=(",", ":"))


try:
    main()
finally:
    mayalaunch.standalone.finish_standalone(0)
