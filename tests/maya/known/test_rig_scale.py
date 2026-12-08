"""Scaling a layout control must scale the whole rig with it. A known bug (D94): this is an expected failure until the fix lands,
then it moves to concepts/ and loses its decorator.

Found on the viking character (2026-12): scaling the layout control left the ribbons wrong. Each case builds a fixture rig,
scales one layout control uniformly, and compares every joint's world matrix with the rest world scaled about that control's
origin (positions and axes both scale). The message of a failure names each joint that is off, so the joints say which
module does not follow its parent's scale.
"""
import unittest

from maya import cmds
import maya.api.OpenMaya as om

from rigtest.case import RigTestCase, rig_name

# (template, skeleton, markers): one rig per module type, and the anchored arm ribbon the viking rig uses.
CASES = [
    ("layout_rig", "layout_rig", None),
    ("fk_hierarchy", "fk_hierarchy", None),
    ("single_joint_spine", "single_joint", None),
    ("aim_basic", "aim_basic", None),
    ("twoboneik_basic", "twoboneik_basic", None),
    ("reverse_foot", "reverse_foot", "reverse_foot"),
    ("ribbon_basic", "ribbon_basic", None),
    ("ribbon_five", "ribbon_five", None),
    ("ribbon_arm", "ribbon_arm", None),
]
SCALE = 2.0
TOLERANCE = 1e-3
LAYOUT_CONTROLS = ["layout_00_M_CTRL", "layout_01_M_CTRL", "layout_02_M_CTRL"]


def joint_worlds():
    return {joint: om.MMatrix(cmds.xform(joint, query=True, worldSpace=True, matrix=True)) for joint in cmds.ls(type="joint", long=True)}


def scaled_about(matrix, pivot, factor):
    """The world matrix of a child of a parent scaled by factor about pivot (row vectors: the parent's matrix comes last)."""
    to_origin = om.MMatrix([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -pivot[0], -pivot[1], -pivot[2], 1])
    scale = om.MMatrix([factor, 0, 0, 0, 0, factor, 0, 0, 0, 0, factor, 0, 0, 0, 0, 1])
    back = om.MMatrix([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, pivot[0], pivot[1], pivot[2], 1])
    return matrix * to_origin * scale * back


class RigScale(RigTestCase):

    def _joints_off(self, control, rest):
        pivot = cmds.xform(control, query=True, worldSpace=True, translation=True)
        for axis in "XYZ":
            cmds.setAttr("%s.scale%s" % (control, axis), SCALE)
        off = []
        for joint, matrix in joint_worlds().items():
            expected = scaled_about(rest[joint], pivot, SCALE)
            worst = max(abs(a - b) for a, b in zip(matrix, expected))
            if worst > TOLERANCE:
                off.append("%s (%.3f)" % (joint.split("|")[-1], worst))
        return off

    def _set_blend(self, blend):
        """Sets ikFkBlend on every control that has it. Returns how many did."""
        found = 0
        for control in cmds.ls(rig_name("*"), type="rigControlNode"):
            if cmds.attributeQuery("ikFkBlend", node=control, exists=True):
                cmds.setAttr(control + ".ikFkBlend", blend)
                found += 1
        return found

    @unittest.expectedFailure
    def test_scaling_a_layout_control_scales_every_joint(self):
        for template, skeleton, markers in CASES:
            for layout in LAYOUT_CONTROLS:
                for blend in (None, 0.0, 1.0):
                    with self.subTest(template=template, layout=layout, blend=blend):
                        cmds.file(new=True, force=True)
                        self.build_standard(template, skeleton, markers=markers)
                        control = rig_name(layout)
                        if not cmds.objExists(control):
                            continue
                        if blend is not None and not self._set_blend(blend):
                            continue   # nothing in this rig blends between ik and fk
                        off = self._joints_off(control, joint_worlds())
                        self.assertEqual(off, [], "%s, %s, ikFkBlend %s, scaled by %g: %d joints are off: %s" % (
                            template, layout, blend, SCALE, len(off), ", ".join(off)))
