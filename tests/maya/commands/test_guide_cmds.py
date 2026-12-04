"""Skeleton guides (design/skeleton-guides.md, phase 2a): createRigGuide, the rigGuide node and its anchors, saveRigGuides,
loadRigGuides, getRigGuides and getRigJointPlanarity.

The solve itself is held by the core tests (tests/core/GuideSolveTests.cpp). These tests check that the scene feeds it right:
the default layouts, that moving a pin moves the joint, that the guides hang under anchors, and that a file round trips.
A default Left chain runs along +X with its pins 5 units apart, so every number below is worked by hand from that.
"""
import json
import os

from maya import cmds

from rigtest import config
from rigtest.case import RigTestCase

TOLERANCE = 1e-4


class GuideTestCase(RigTestCase):

    def setUp(self):
        super().setUp()
        self.path = os.path.join(config.WORK_DIR, "guides.json").replace("\\", "/")
        if os.path.exists(self.path):
            os.remove(self.path)

    def chain(self, name="tail", side="Left", count=4, **kwargs):
        return cmds.createRigGuide(kind="chain", name=name, side=side, jointCount=count, **kwargs)

    def leg(self, name="leg", side="Left", **kwargs):
        return cmds.createRigGuide(kind="limb", name=name, side=side, jointNames=["thigh", "shin", "foot"], **kwargs)

    def world(self, node):
        return cmds.xform(node, query=True, worldSpace=True, translation=True)

    def joint_world(self, guide, joint):
        """The solver's world matrix of one joint."""
        return cmds.getAttr("%s_solver.jointMatrix[%d]" % (guide, joint))

    def assertClose(self, actual, expected, tolerance=TOLERANCE):
        self.assertEqual(len(actual), len(expected))
        for a, e in zip(actual, expected):
            self.assertAlmostEqual(a, e, delta=tolerance, msg="%s != %s" % (actual, expected))

    def guides(self):
        return {entry["name"]: entry for entry in map(json.loads, cmds.getRigGuides())}

    def save(self):
        self.assertTrue(cmds.saveRigGuides(file=self.path))
        with open(self.path, encoding="utf-8") as handle:
            return json.load(handle)


class CreateGuide(GuideTestCase):

    def test_a_chain_has_a_pin_a_roll_pin_an_anchor_and_a_solver_node_per_joint(self):
        first = self.chain()
        self.assertEqual(first, "tail_00_L_GDE")
        self.assertEqual(cmds.nodeType("tail_00_L_GDE_solver"), "rigGuide")
        for pin in ("pin1", "pin2", "pin3", "roll"):
            self.assertExists("tail_00_L_GDE_" + pin)
        for joint in range(4):
            self.assertExists("tail_00_L_GDE_anchor%d" % joint)
        self.assertNotExists("tail_00_L_GDE_anchor4")
        # The first pin hangs under the set's root, and the other pins and the anchors under the first pin.
        self.assertEqual(cmds.listRelatives(first, parent=True), ["guides_00_M_GDE"])
        self.assertEqual(cmds.listRelatives("tail_00_L_GDE_pin2", parent=True), [first])
        self.assertEqual(cmds.listRelatives("tail_00_L_GDE_anchor2", parent=True), [first])

    def test_the_joints_lie_on_the_pins_and_the_anchors_on_the_joints(self):
        self.chain()
        for joint in range(4):
            matrix = self.joint_world("tail_00_L_GDE", joint)
            self.assertClose(matrix[12:15], [5.0 * joint, 0.0, 0.0])
            self.assertClose(self.world("tail_00_L_GDE_anchor%d" % joint), [5.0 * joint, 0.0, 0.0])
        # Rule 1: X points down the chain.
        self.assertClose(self.joint_world("tail_00_L_GDE", 1)[0:3], [1.0, 0.0, 0.0])

    def test_moving_a_pin_moves_the_joint_and_its_anchor(self):
        self.chain()
        cmds.setAttr("tail_00_L_GDE_pin2.translateY", 3.0)
        self.assertClose(self.joint_world("tail_00_L_GDE", 2)[12:15], [10.0, 3.0, 0.0])
        self.assertClose(self.world("tail_00_L_GDE_anchor2"), [10.0, 3.0, 0.0])

    def test_a_center_chain_lies_on_x_zero(self):
        self.chain(name="spine", side="Center")
        for joint in range(4):
            self.assertClose(self.world("spine_00_M_GDE_anchor%d" % joint), [0.0, 5.0 * joint, 0.0])
        self.assertEqual(cmds.getAttr("spine_00_M_GDE_solver.warnings"), "")

    def test_the_global_scale_and_the_guide_scale_carry_the_pins(self):
        self.chain()
        cmds.setAttr("guides_00_M_GDE.scaleX", 2.0)
        cmds.setAttr("guides_00_M_GDE.scaleY", 2.0)
        cmds.setAttr("guides_00_M_GDE.scaleZ", 2.0)
        self.assertClose(self.joint_world("tail_00_L_GDE", 3)[12:15], [30.0, 0.0, 0.0])
        # Joint output stays at unit scale (rule 8): only positions scale.
        self.assertClose(self.joint_world("tail_00_L_GDE", 3)[0:3], [1.0, 0.0, 0.0])

    def test_a_limb_makes_three_joints_in_a_plane_with_no_warning(self):
        self.leg()
        self.assertEqual(cmds.getAttr("leg_00_L_GDE_solver.warnings"), "")
        for pin in ("start", "mid", "end", "pole"):
            if pin != "start":
                self.assertExists("leg_00_L_GDE_" + pin)
        self.assertClose(self.joint_world("leg_00_L_GDE", 2)[12:15], [10.0, 0.0, 0.0])
        # Rule 4: the pole is on the joints' -Y side. The first joint's X points at the mid pin (5, -0.5, 0) and its Y is
        # perpendicular to that in the plane, away from the pole.
        self.assertClose(self.joint_world("leg_00_L_GDE", 0)[0:3], [0.9950372, -0.0995037, 0.0])
        self.assertClose(self.joint_world("leg_00_L_GDE", 0)[4:7], [0.0995037, 0.9950372, 0.0])

    def test_a_limb_with_the_foot_has_five_joints_and_two_more_pins(self):
        cmds.createRigGuide(kind="limb", name="leg", side="Left", footJoints=True,
                            jointNames=["thigh", "shin", "foot", "ball", "toeTip"])
        self.assertExists("leg_00_L_GDE_ball")
        self.assertExists("leg_00_L_GDE_toeTip")
        self.assertExists("leg_00_L_GDE_anchor4")
        self.assertEqual(self.guides()["leg_00_L_GDE"]["jointCount"], 5)

    def test_a_guide_parents_under_a_joint_anchor_and_follows_it(self):
        self.chain()
        hand = cmds.createRigGuide(kind="point", name="hand", side="Left", parent="tail_00_L_GDE.end")
        self.assertEqual(cmds.listRelatives(hand, parent=True), ["tail_00_L_GDE_anchor3"])
        self.assertClose(self.world(hand), [15.0, 0.0, 0.0])
        cmds.setAttr("tail_00_L_GDE_pin3.translateY", 2.0)
        self.assertClose(self.world(hand), [15.0, 2.0, 0.0])
        self.assertEqual(self.guides()["hand_00_L_GDE"]["parent"], ["tail_00_L_GDE", "end"])

    def test_a_joint_with_a_guide_under_it_is_no_longer_a_leaf(self):
        self.leg(endOrient="pin")
        cmds.setAttr("leg_00_L_GDE_end.rotateZ", 40.0)
        # A leaf copies its parent's rotation and so ignores its pin's frame. Once a guide hangs under it, it takes the pin's.
        self.assertClose(self.joint_world("leg_00_L_GDE", 2)[0:3], self.joint_world("leg_00_L_GDE", 1)[0:3])
        cmds.createRigGuide(kind="point", name="foot", side="Left", parent="leg_00_L_GDE.end")
        x = self.joint_world("leg_00_L_GDE", 2)[0:3]
        self.assertClose(x[0:2], [0.7660444, 0.6427876], 1e-4)

    def test_a_clash_with_an_existing_node_fails_and_changes_nothing(self):
        self.chain()
        nodes = len(cmds.ls())
        self.assertMayaError(lambda: self.chain(), "nothing was created")
        self.assertEqual(len(cmds.ls()), nodes)

    def test_bad_flags_are_refused(self):
        self.assertMayaError(lambda: cmds.createRigGuide(kind="chain", name="tail"), "-jointCount")
        self.assertMayaError(lambda: cmds.createRigGuide(kind="spline", name="tail"), "point, chain, limb or marker")
        self.assertMayaError(lambda: cmds.createRigGuide(kind="point", name="tail", parent="nothing.end"), "no guide named")
        self.assertMayaError(lambda: cmds.createRigGuide(kind="marker", name="heel", side="Left"), "nothing was created")
        self.assertMayaError(lambda: cmds.createRigGuide(kind="limb", name="leg", jointNames=["thigh"]), "nothing was created")
        self.assertMayaError(lambda: cmds.createRigGuide(kind="point", name="Bad_Name"), "camelCase")

    def test_undo_removes_the_guide_and_redo_brings_it_back(self):
        self.chain()
        cmds.undo()
        self.assertNotExists("tail_00_L_GDE")
        self.assertNotExists("tail_00_L_GDE_solver")
        cmds.redo()
        self.assertExists("tail_00_L_GDE_solver")
        self.assertClose(self.joint_world("tail_00_L_GDE", 3)[12:15], [15.0, 0.0, 0.0])


class GuideFiles(GuideTestCase):

    def build_scene(self):
        self.chain(name="spine", side="Center", count=3)
        self.leg(parent="spine_00_M_GDE.0", mirror=True)
        cmds.createRigGuide(kind="marker", name="heel", side="Left", parent="leg_00_L_GDE.2")
        cmds.setAttr("spine_00_M_GDE_pin1.translateY", 4.0)
        cmds.setAttr("leg_00_L_GDE_pole.translateZ", 3.0)

    def test_save_writes_the_guides_sorted_with_their_parents(self):
        self.build_scene()
        data = self.save()
        self.assertEqual(data["formatVersion"], 1)
        names = [guide["name"] for guide in data["guides"]]
        self.assertEqual(names, sorted(names))
        by_name = {guide["name"]: guide for guide in data["guides"]}
        self.assertIsNone(by_name["spine_00_M_GDE"]["parent"])
        self.assertEqual(by_name["leg_00_L_GDE"]["parent"], ["spine_00_M_GDE", 0])
        self.assertEqual(by_name["heel_00_L_GDE"]["parent"], ["leg_00_L_GDE", 2])
        self.assertEqual(by_name["leg_00_L_GDE"]["jointNames"], ["thigh", "shin", "foot"])
        self.assertTrue(by_name["leg_00_L_GDE"]["mirror"])
        self.assertEqual(sorted(by_name["spine_00_M_GDE"]["pins"]), ["pin0", "pin1", "pin2", "roll"])

    def test_a_saved_set_loads_into_an_empty_scene_and_saves_the_same(self):
        self.build_scene()
        first = self.save()
        joints = [self.joint_world("leg_00_L_GDE", j) for j in range(3)]
        cmds.file(new=True, force=True)
        loaded = cmds.loadRigGuides(file=self.path)
        self.assertEqual(sorted(loaded), ["heel_00_L_GDE", "leg_00_L_GDE", "spine_00_M_GDE"])
        second = self.save()
        self.assertEqual([g["name"] for g in second["guides"]], [g["name"] for g in first["guides"]])
        for a, b in zip(first["guides"], second["guides"]):
            self.assertEqual(a["parent"], b["parent"])
            for pin in a["pins"]:
                self.assertClose(a["pins"][pin], b["pins"][pin], 1e-6)
        for j in range(3):
            self.assertClose(self.joint_world("leg_00_L_GDE", j), joints[j])

    def test_the_sets_scale_is_kept_when_the_root_is_made_by_the_load(self):
        self.chain()
        cmds.setAttr("guides_00_M_GDE.scaleX", 2.0)
        cmds.setAttr("guides_00_M_GDE.scaleY", 2.0)
        cmds.setAttr("guides_00_M_GDE.scaleZ", 2.0)
        self.assertEqual(self.save()["scale"], 2.0)
        cmds.file(new=True, force=True)
        cmds.loadRigGuides(file=self.path)
        self.assertClose(self.joint_world("tail_00_L_GDE", 3)[12:15], [30.0, 0.0, 0.0])

    def test_a_partial_load_hangs_its_top_guide_under_the_parent_given(self):
        self.build_scene()
        self.save()
        cmds.file(new=True, force=True)
        cmds.createRigGuide(kind="chain", name="arm", side="Left", jointCount=3)
        pins = cmds.loadRigGuides(file=self.path, guides=["leg_00_L_GDE"], parent="arm_00_L_GDE.end")
        self.assertEqual(pins, ["leg_00_L_GDE"])
        self.assertEqual(cmds.listRelatives("leg_00_L_GDE", parent=True), ["arm_00_L_GDE_anchor2"])
        self.assertEqual(self.guides()["leg_00_L_GDE"]["parent"], ["arm_00_L_GDE", "end"])
        self.assertNotExists("spine_00_M_GDE")

    def test_a_partial_load_of_a_guide_and_its_child_keeps_the_pair_together(self):
        self.build_scene()
        self.save()
        cmds.file(new=True, force=True)
        cmds.loadRigGuides(file=self.path, guides=["leg_00_L_GDE", "heel_00_L_GDE"])
        self.assertEqual(self.guides()["heel_00_L_GDE"]["parent"], ["leg_00_L_GDE", 2])
        self.assertEqual(cmds.listRelatives("leg_00_L_GDE", parent=True), ["guides_00_M_GDE"])

    def test_a_preset_name_is_looked_up_in_the_presets_folder(self):
        self.chain()
        self.save()
        folder = os.path.dirname(self.path)
        preset = os.path.join(folder, "tailpreset.json")
        os.replace(self.path, preset)
        cmds.file(new=True, force=True)
        os.environ["RIGMODULES_GUIDES"] = folder
        try:
            self.assertEqual(cmds.loadRigGuides(file="tailpreset"), ["tail_00_L_GDE"])
        finally:
            del os.environ["RIGMODULES_GUIDES"]
            os.remove(preset)

    def test_a_bad_file_or_a_clash_creates_nothing(self):
        self.build_scene()
        self.save()
        nodes = len(cmds.ls())
        self.assertMayaError(lambda: cmds.loadRigGuides(file=self.path), "nothing was loaded")
        self.assertEqual(len(cmds.ls()), nodes)
        with open(self.path, "w", encoding="utf-8") as handle:
            handle.write("{not json")
        self.assertMayaError(lambda: cmds.loadRigGuides(file=self.path), "failed validation")
        self.assertMayaError(lambda: cmds.loadRigGuides(file="nowhere.json"), "guides file")
        self.assertMayaError(lambda: cmds.loadRigGuides(file="nowhere"), "RIGMODULES_GUIDES")
        self.assertEqual(len(cmds.ls()), nodes)

    def test_load_undoes_in_one_step(self):
        self.build_scene()
        self.save()
        cmds.file(new=True, force=True)
        cmds.undoInfo(state=True, infinity=True)
        cmds.loadRigGuides(file=self.path)
        cmds.undo()
        self.assertEqual(cmds.ls("*_GDE*"), [])

    def test_get_rig_guides_lists_each_guide_with_its_warnings(self):
        self.build_scene()
        guides = self.guides()
        self.assertEqual(sorted(guides), ["heel_00_L_GDE", "leg_00_L_GDE", "spine_00_M_GDE"])
        self.assertEqual(guides["spine_00_M_GDE"]["kind"], "chain")
        self.assertEqual(guides["spine_00_M_GDE"]["jointCount"], 3)
        self.assertEqual(guides["leg_00_L_GDE"]["node"], "leg_00_L_GDE_solver")
        # A straight limb is the awkward case the solve warns about.
        cmds.setAttr("leg_00_L_GDE_pole.translateY", 0.0)
        cmds.setAttr("leg_00_L_GDE_pole.translateX", 5.0)
        cmds.setAttr("leg_00_L_GDE_pole.translateZ", 0.0)
        self.assertEqual(len(self.guides()["leg_00_L_GDE"]["warnings"]), 1)
        self.assertIn("pole", self.guides()["leg_00_L_GDE"]["warnings"][0])


class JointPlanarity(GuideTestCase):

    def joints(self):
        cmds.select(clear=True)
        names = []
        for i in range(3):
            names.append(cmds.joint(name="j%d" % i, position=(2.0 * i, 0, 0)))
        return names

    def test_a_joint_that_bends_on_z_only_has_no_x_or_y_angle(self):
        a, b, c = self.joints()
        cmds.setAttr(b + ".rotateZ", 35.0)
        result = cmds.getRigJointPlanarity(a, b, c)
        self.assertClose(result, [0.0, 0.0] * 3)

    def test_the_x_and_y_angles_are_read_in_order(self):
        a, b, c = self.joints()
        cmds.setAttr(b + ".jointOrientX", 30.0)
        cmds.setAttr(c + ".jointOrientY", 20.0)
        result = cmds.getRigJointPlanarity(c, b)
        self.assertClose(result, [0.0, 20.0, 30.0, 0.0], 1e-3)

    def test_a_node_that_is_not_a_joint_is_refused(self):
        group = cmds.group(empty=True)
        self.assertMayaError(lambda: cmds.getRigJointPlanarity(group), "not a joint")
