"""SingleJoint module: contract tests and what only this module does (a stack of controls whose last one drives one joint).

The numbers are worked by hand. The skeleton has a pelvis at (0, 1, 0) and two spine joints above it at (0, 2, 0) and (0, 3, 0). The template
gives the pelvis a cog control above its own, and hangs the spine from the pelvis socket `end`.
"""
import json
import os

from maya import cmds

import rigmodules.query
from rigtest import jointclips
from rigtest.case import RigTestCase, rig_name
from rigtest.cases import add_pose_cases
from rigtest.module_contract import ModuleContract

JOINTS = ["pelvis_00_M_JNT", "spine_00_M_JNT", "spine_01_M_JNT"]


class SingleJointContract(ModuleContract, RigTestCase):
    TEMPLATE = "single_joint"
    SKELETON = "single_joint_bare"
    MODULE_TYPE = "singleJointModule"
    JOINT_OWNERS = {"pelvis_00_M_JNT": "pelvis_00_M_MOD", "head_00_M_JNT": "head_00_M_MOD"}
    MIRROR_TEMPLATE = "single_joint_mirror"
    MIRROR_SKELETON = "single_joint_mirror"
    LEADS = ("cog", "neckBase", "wrist")

    def _sidecar_for_what_joints_cannot_give(self, root, folder):
        # A joint carries its lead's and its own control's motion together, so it cannot say how they split. A lead has no joint of
        # its own and comes from the sidecar, as the Layout does, and the joint's control then takes the rest.
        path = super()._sidecar_for_what_joints_cannot_give(root, folder)
        saved = os.path.join(folder, "lead_pose.json")
        cmds.saveRigPose(root, file=saved.replace("\\", "/"))
        with open(saved, encoding="utf-8") as handle:
            posed = json.load(handle)["controls"]
        with open(path, encoding="utf-8") as handle:
            sidecar = json.load(handle)
        for side, controls in posed.items():
            for lead in self.LEADS:
                if lead in controls:
                    sidecar["controls"].setdefault(side, {})[lead] = controls[lead]
        return jointclips.write_json(path, sidecar)

    def controls_lost_with_joint(self, root, markup):
        # A source with no head joint also gives no neckBase: both come from the sidecar.
        return [c for c in super().controls_lost_with_joint(root, markup) + [
            c for c in rigmodules.query.get_rig_controls(root) if c.usage == "neckBase"]]


class SingleJointPoses(RigTestCase):
    pass


add_pose_cases(SingleJointPoses, "singlejoint")


def _parent_of(control):
    return (cmds.listRelatives(rig_name(control), parent=True) or [""])[0].split(":")[-1]


class SingleJointBehaviour(RigTestCase):

    def test_controls_stack_under_the_layout_with_the_joint_control_last(self):
        self.build_standard("single_joint_spine", "single_joint")
        self.assertEqual(_parent_of("cog_00_M_CTRL"), "layout_02_M_CTRL")
        self.assertEqual(_parent_of("pelvis_00_M_CTRL"), "cog_00_M_CTRL")
        # The spine hangs from the last control, so the pelvis alone drives it.
        self.assertEqual(_parent_of("spine_00_M_CTRL"), "pelvis_00_M_CTRL")

    def test_every_control_has_a_socket_and_the_last_is_end(self):
        self.build_standard("single_joint_spine", "single_joint")
        module = rig_name("pelvis_00_M_MOD")
        names = [json.loads(cmds.getAttr("%s.socketNames[%d]" % (module, i))) for i in cmds.getAttr(module + ".socketNames", multiIndices=True)]
        self.assertEqual(names, [["index_0", "start"], ["index_1", "end"]])

    def test_only_the_last_control_drives_the_joint(self):
        self.build_standard("single_joint_spine", "single_joint")
        module = rig_name("pelvis_00_M_MOD")
        driven = [i for i in cmds.getAttr(module + ".jointOPM", multiIndices=True)
                  if cmds.listConnections("%s.jointOPM[%d]" % (module, i), source=False, destination=True)]
        self.assertEqual(driven, [1])

    def test_turning_the_cog_turns_the_pelvis_and_the_spine_about_the_pelvis(self):
        # Every control rests at the pelvis (0, 1, 0). A quarter turn about Z there takes the spine's offset (0, 1) to (-1, 0).
        self.build_standard("single_joint_spine", "single_joint")
        cmds.setAttr(rig_name("cog_00_M_CTRL.rotateZ"), 90)
        self.assertWorldTranslation(rig_name("pelvis_00_M_JNT"), [0, 1, 0])
        self.assertWorldTranslation(rig_name("spine_00_M_JNT"), [-1, 1, 0])

    def test_moving_the_pelvis_control_moves_the_joint_and_what_hangs_from_it(self):
        self.build_standard("single_joint_spine", "single_joint")
        cmds.setAttr(rig_name("pelvis_00_M_CTRL.translateX"), 2)
        self.assertWorldTranslation(rig_name("pelvis_00_M_JNT"), [2, 1, 0])
        self.assertWorldTranslation(rig_name("spine_00_M_JNT"), [2, 2, 0])

    def test_lead_controls_default_to_none_so_the_joint_has_one_control(self):
        joints = self.make_skeleton("single_joint")
        template = {
            "rigVersion": 1, "rigAuthor": "tests", "rigTemplateName": "SingleJointNoLeads",
            "rigModules": [{"moduleType": "SingleJoint", "name": "pelvis_00_M_MOD", "shapeType": "Box", "side": "Center",
                            "moduleArgs": {"joint": ["Center", "pelvis"]}}],
        }
        self.build(template, joints)
        module = rig_name("pelvis_00_M_MOD")
        self.assertEqual(cmds.getAttr(module + ".socketNames", multiIndices=True), [0])
        self.assertEqual(_parent_of("pelvis_00_M_CTRL"), "layout_02_M_CTRL")
        self.assertWorldTranslation(rig_name("pelvis_00_M_JNT"), [0, 1, 0])

    def test_a_lead_name_must_be_camel_case(self):
        joints = self.make_skeleton("single_joint")
        template = {
            "rigVersion": 1, "rigAuthor": "tests", "rigTemplateName": "SingleJointBadLead",
            "rigModules": [{"moduleType": "SingleJoint", "name": "pelvis_00_M_MOD", "shapeType": "Box", "side": "Center",
                            "moduleArgs": {"joint": ["Center", "pelvis"], "leadControls": ["Bad_Name"]}}],
        }
        self.assertMayaError(lambda: self.build(template, joints), "Bad_Name", "camelCase")
