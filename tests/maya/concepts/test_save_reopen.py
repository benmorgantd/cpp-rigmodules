"""A saved and reopened rig scene must give the same joint worlds as the scene that was saved.

Found on the viking character (2026-12): feet and FkHierarchy chains twisted after a save and reopen. Each case builds a
fixture rig, records every joint's world matrix, saves, reopens, and compares. A rig is checked at rest and posed, since
a value that is only stored when it differs from its default shows up in one and not the other.
"""
import os
import tempfile

from maya import cmds

from rigtest.case import RigTestCase

# (template, skeleton, markers). Add a row for any module type that stores state the build computed.
CASES = [
    ("reverse_foot", "reverse_foot", "reverse_foot"),
    ("reverse_foot_mirror", "reverse_foot_mirror", "reverse_foot_mirror"),
    ("fk_hierarchy", "fk_hierarchy", None),
    ("fk_hierarchy_mirror", "fk_hierarchy_mirror", None),
    # Every other module type. Several have a joint at the world origin with an identity rest, whose array elements a saved scene
    # drops, so a module that sizes a loop from an array's element count reads the wrong count after the reopen.
    ("layout_rig", "layout_rig", None),
    ("single_joint_spine", "single_joint", None),
    ("aim_basic", "aim_basic", None),
    ("twoboneik_basic", "twoboneik_basic", None),
    ("twoboneik_offplane", "twoboneik_offplane", None),
    ("ribbon_basic", "ribbon_basic", None),
    ("ribbon_five", "ribbon_five", None),
    ("ribbon_arm", "ribbon_arm", None),
]
TOLERANCE = 1e-4


def joint_worlds():
    return {joint: cmds.xform(joint, query=True, worldSpace=True, matrix=True) for joint in cmds.ls(type="joint", long=True)}


def pose_every_control():
    """Turns and moves every settable control channel, so every stored rest and offset is exercised."""
    for control in cmds.ls(type="rigControlNode", long=True) or []:
        for channel in ("rotateX", "rotateY", "rotateZ", "translateY"):
            plug = "%s.%s" % (control, channel)
            if cmds.getAttr(plug, settable=True):
                cmds.setAttr(plug, 12.0 if channel.startswith("rotate") else 0.5)


class SaveReopen(RigTestCase):

    def _save_and_reopen(self):
        path = os.path.join(tempfile.mkdtemp(), "reopen.ma")
        cmds.file(rename=path)
        cmds.file(save=True, type="mayaAscii")
        cmds.file(path, open=True, force=True)

    def _assert_same(self, before, after, label):
        self.assertEqual(sorted(before), sorted(after), "%s: the joints differ" % label)
        # Every joint that differs is listed, since which joints differ says which node failed to restore.
        differing = []
        for joint, matrix in before.items():
            worst = max(abs(a - b) for a, b in zip(matrix, after[joint]))
            if worst > TOLERANCE:
                differing.append("%s (largest difference %.4f)" % (joint.split("|")[-1], worst))
        self.assertEqual(differing, [], "%s: %d joints differ after the reopen" % (label, len(differing)))

    def test_a_reopened_rig_at_rest_matches_the_saved_one(self):
        for template, skeleton, markers in CASES:
            with self.subTest(template=template):
                cmds.file(new=True, force=True)
                self.build_standard(template, skeleton, markers=markers)
                before = joint_worlds()
                self._save_and_reopen()
                self._assert_same(before, joint_worlds(), "%s at rest" % template)

    def test_a_reopened_posed_rig_matches_the_saved_one(self):
        for template, skeleton, markers in CASES:
            with self.subTest(template=template):
                cmds.file(new=True, force=True)
                self.build_standard(template, skeleton, markers=markers)
                pose_every_control()
                before = joint_worlds()
                self._save_and_reopen()
                self._assert_same(before, joint_worlds(), "%s posed" % template)
