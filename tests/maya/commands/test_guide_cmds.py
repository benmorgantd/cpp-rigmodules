"""Skeleton guides (design/skeleton-guides.md, phases 2a to 2c): createRigGuide, the rigGuide node and its sockets,
saveRigGuides, loadRigGuides, getRigGuides, getRigJointPlanarity, createRigSkeletonFromGuides, createRigMarkersFromGuides
and the rigDraw node each guide gets.

The solve itself is held by the core tests (tests/core/GuideSolveTests.cpp). These tests check that the scene feeds it right:
the default layouts, that moving a pin moves the joint, that the guides hang under sockets, and that a file round trips.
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

    def test_a_chain_has_a_pin_a_roll_pin_an_socket_and_a_solver_node_per_joint(self):
        first = self.chain()
        self.assertEqual(first, "tail_00_L_GDE")
        self.assertEqual(cmds.nodeType("tail_00_L_GDE_solver"), "rigGuide")
        for pin in ("pin1", "pin2", "pin3", "roll"):
            self.assertExists("tail_00_L_GDE_" + pin)
        for joint in range(4):
            self.assertExists("tail_00_L_GDE_socket%d" % joint)
        self.assertNotExists("tail_00_L_GDE_socket4")
        # The first pin hangs under the set's root, and the other pins and the sockets under the first pin.
        self.assertEqual(cmds.listRelatives(first, parent=True), ["guides_00_M_GDE"])
        self.assertEqual(cmds.listRelatives("tail_00_L_GDE_pin2", parent=True), [first])
        self.assertEqual(cmds.listRelatives("tail_00_L_GDE_socket2", parent=True), [first])

    def test_the_joints_lie_on_the_pins_and_the_sockets_on_the_joints(self):
        self.chain()
        for joint in range(4):
            matrix = self.joint_world("tail_00_L_GDE", joint)
            self.assertClose(matrix[12:15], [5.0 * joint, 0.0, 0.0])
            self.assertClose(self.world("tail_00_L_GDE_socket%d" % joint), [5.0 * joint, 0.0, 0.0])
        # Rule 1: X points down the chain.
        self.assertClose(self.joint_world("tail_00_L_GDE", 1)[0:3], [1.0, 0.0, 0.0])

    def test_moving_a_pin_moves_the_joint_and_its_socket(self):
        self.chain()
        cmds.setAttr("tail_00_L_GDE_pin2.translateY", 3.0)
        self.assertClose(self.joint_world("tail_00_L_GDE", 2)[12:15], [10.0, 3.0, 0.0])
        self.assertClose(self.world("tail_00_L_GDE_socket2"), [10.0, 3.0, 0.0])

    def test_a_center_chain_lies_on_x_zero(self):
        self.chain(name="spine", side="Center")
        for joint in range(4):
            self.assertClose(self.world("spine_00_M_GDE_socket%d" % joint), [0.0, 5.0 * joint, 0.0])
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
        self.assertExists("leg_00_L_GDE_socket4")
        self.assertEqual(self.guides()["leg_00_L_GDE"]["jointCount"], 5)

    def aim(self, name="aim", side="Left", **kwargs):
        return cmds.createRigGuide(kind="aim", name=name, side=side, jointNames=["eye", "eyeTarget", "eyeUp"], **kwargs)

    def test_an_aim_makes_three_joints_at_its_pins_and_aims_the_first_at_the_target(self):
        self.aim()
        self.assertEqual(cmds.getAttr("aim_00_L_GDE_solver.warnings"), "")
        for pin in ("target", "up"):
            self.assertExists("aim_00_L_GDE_" + pin)
        self.assertEqual(self.guides()["aim_00_L_GDE"]["jointCount"], 3)
        cmds.setAttr("aim_00_L_GDE_target.translate", 0.0, 5.0, 0.0)
        # X at the target, Z toward the up pin (0, 0, 5), so Y = Z x X points to -X.
        aim = self.joint_world("aim_00_L_GDE", 0)
        self.assertClose(aim[0:3], [0.0, 1.0, 0.0])
        self.assertClose(aim[4:7], [-1.0, 0.0, 0.0])
        self.assertClose(aim[8:11], [0.0, 0.0, 1.0])
        self.assertClose(self.joint_world("aim_00_L_GDE", 1)[12:15], [0.0, 5.0, 0.0])
        self.assertClose(self.joint_world("aim_00_L_GDE", 2)[12:15], [0.0, 0.0, 5.0])
        # The target and up joints are ends: they take the aim joint's rotation.
        self.assertClose(self.joint_world("aim_00_L_GDE", 1)[0:3], aim[0:3])
        self.assertClose(self.joint_world("aim_00_L_GDE", 2)[0:3], aim[0:3])

    def test_an_aim_with_the_wrong_number_of_joint_names_is_refused(self):
        self.assertMayaError(lambda: cmds.createRigGuide(kind="aim", name="aim", jointNames=["eye"]), "nothing was created")

    def test_an_aim_round_trips_through_the_guide_file(self):
        self.aim()
        saved = self.save()["guides"][0]
        self.assertEqual(saved["kind"], "aim")
        self.assertEqual(sorted(saved["pins"]), ["origin", "target", "up"])
        self.assertEqual(saved["jointNames"], ["eye", "eyeTarget", "eyeUp"])
        cmds.delete("guides_00_M_GDE")
        cmds.loadRigGuides(file=self.path)
        self.assertEqual(self.save()["guides"][0], saved)

    def test_a_guide_parents_under_a_joint_socket_and_follows_it(self):
        self.chain()
        hand = cmds.createRigGuide(kind="point", name="hand", side="Left", parent="tail_00_L_GDE.end")
        self.assertEqual(cmds.listRelatives(hand, parent=True), ["tail_00_L_GDE_socket3"])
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

    def test_a_hand_reparent_updates_the_leaf_and_end_flags_when_the_scene_is_read(self):
        # In a GUI the flags follow on the next idle. A script gets them when it reads the guides (getRigGuides, a save or a
        # build), which is what this checks.
        self.chain()
        hand = cmds.createRigGuide(kind="point", name="hand", side="Left", parent="tail_00_L_GDE.end")
        self.assertTrue(cmds.getAttr("tail_00_L_GDE_solver.jointHasChild[3]"))
        self.assertTrue(cmds.getAttr("hand_00_L_GDE_solver.parentIsEnd"))
        cmds.parent(hand, "tail_00_L_GDE_socket1")
        self.guides()
        self.assertTrue(cmds.getAttr("tail_00_L_GDE_solver.jointHasChild[1]"))
        self.assertFalse(cmds.getAttr("tail_00_L_GDE_solver.jointHasChild[3]"))
        self.assertFalse(cmds.getAttr("hand_00_L_GDE_solver.parentIsEnd"))
        self.assertEqual(self.guides()["hand_00_L_GDE"]["parent"], ["tail_00_L_GDE", 1])

    def test_a_hand_reparent_onto_the_last_joint_does_not_resume_following_the_end(self):
        self.chain()
        hand = cmds.createRigGuide(kind="point", name="hand", side="Left", parent="tail_00_L_GDE.end")
        cmds.parent(hand, "tail_00_L_GDE_socket1")
        self.guides()
        cmds.parent(hand, "tail_00_L_GDE_socket3")
        self.guides()
        # It was moved off the end, so it no longer follows it.
        self.assertFalse(cmds.getAttr("hand_00_L_GDE_solver.parentIsEnd"))
        self.assertTrue(cmds.getAttr("tail_00_L_GDE_solver.jointHasChild[3]"))
        self.assertFalse(cmds.getAttr("tail_00_L_GDE_solver.jointHasChild[1]"))

    def test_a_clash_with_an_existing_node_fails_and_changes_nothing(self):
        self.chain()
        nodes = len(cmds.ls())
        self.assertMayaError(lambda: self.chain(), "nothing was created")
        self.assertEqual(len(cmds.ls()), nodes)

    def test_bad_flags_are_refused(self):
        self.assertMayaError(lambda: cmds.createRigGuide(kind="chain", name="tail"), "-jointCount")
        self.assertMayaError(lambda: cmds.createRigGuide(kind="spline", name="tail"), "point, chain, limb, aim or marker")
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
        self.assertEqual(sorted(by_name["spine_00_M_GDE"]["pins"]), ["pin0", "pin1", "pin2", "roll", "roll0", "roll1", "roll2"])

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
        # The leg is mirrored, so the guide it hangs under must be too.
        cmds.createRigGuide(kind="chain", name="arm", side="Left", jointCount=3, mirror=True)
        pins = cmds.loadRigGuides(file=self.path, guides=["leg_00_L_GDE"], parent="arm_00_L_GDE.end")
        self.assertEqual(pins, ["leg_00_L_GDE"])
        self.assertEqual(cmds.listRelatives("leg_00_L_GDE", parent=True), ["arm_00_L_GDE_socket2"])
        self.assertEqual(self.guides()["leg_00_L_GDE"]["parent"], ["arm_00_L_GDE", "end"])
        self.assertNotExists("spine_00_M_GDE")

    def test_a_partial_load_of_a_guide_and_its_child_keeps_the_pair_together(self):
        self.build_scene()
        self.save()
        cmds.file(new=True, force=True)
        cmds.loadRigGuides(file=self.path, guides=["leg_00_L_GDE", "heel_00_L_GDE"])
        self.assertEqual(self.guides()["heel_00_L_GDE"]["parent"], ["leg_00_L_GDE", 2])
        self.assertEqual(cmds.listRelatives("leg_00_L_GDE", parent=True), ["guides_00_M_GDE"])

    def test_a_partial_save_writes_the_named_guides_and_roots_one_whose_parent_is_left_out(self):
        self.build_scene()
        self.assertEqual(cmds.saveRigGuides(file=self.path, guides=["leg_00_L_GDE", "heel_00_L_GDE"]), 2)
        with open(self.path, encoding="utf-8") as handle:
            saved = {entry["name"]: entry for entry in json.load(handle)["guides"]}
        self.assertEqual(sorted(saved), ["heel_00_L_GDE", "leg_00_L_GDE"])
        self.assertIsNone(saved["leg_00_L_GDE"].get("parent"))
        self.assertEqual(saved["heel_00_L_GDE"]["parent"], ["leg_00_L_GDE", 2])
        self.assertMayaError(lambda: cmds.saveRigGuides(file=self.path, guides=["nowhere_00_L_GDE"]), "nothing was written")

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
        # The runner loads RigModules.mod, which sets the variable, so unset it to test a session without the module file.
        folder = os.environ.pop("RIGMODULES_GUIDES", None)
        try:
            self.assertMayaError(lambda: cmds.loadRigGuides(file="nowhere"), "RIGMODULES_GUIDES")
        finally:
            if folder is not None:
                os.environ["RIGMODULES_GUIDES"] = folder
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


class SkeletonFromGuides(GuideTestCase):
    """createRigSkeletonFromGuides (phase 2b). The names, markup and rests are held by tests/core/GuideBuildTests.cpp. These
    check the scene side: the joints it makes, that a second create keeps the same nodes, and what it leaves alone."""

    def make(self, **kwargs):
        return cmds.createRigSkeletonFromGuides(namespace="skel", **kwargs)

    def query(self):
        return json.loads(cmds.createRigSkeletonFromGuides(namespace="skel", query=True))

    def uuid(self, node):
        return cmds.ls(node, uuid=True)[0]

    def markup(self, joint):
        return json.loads(cmds.getAttr(joint + ".rigMarkup"))

    def marked_joint(self, name, usage, parent=None):
        """A hand-made marked joint in the skel namespace, as a prop joint a guide knows nothing about."""
        cmds.namespace(setNamespace="skel")
        cmds.select(clear=True)
        joint = cmds.joint(name=name)
        cmds.namespace(setNamespace=":")
        if parent:
            joint = cmds.parent(joint, parent)[0]
        if usage:
            cmds.rigJointMarkup(joint, usage=usage, side="Left", export=True, skin=True)
        return joint

    def test_a_ribbon_in_two_chains_numbers_on_and_the_lower_half_hangs_from_the_middle_joint(self):
        # A limb's ribbon: three joints from the start joint and three from the middle one, one run of names, as two chains.
        self.leg_name = cmds.createRigGuide(kind="limb", name="arm", side="Left", jointNames=["shoulder", "elbow", "hand"])
        upper = self.chain(name="armRibbon", count=3, parent="arm_00_L_GDE.0")
        lower = self.chain(name="armRibbon", count=3, parent="arm_00_L_GDE.1", startIndex=2 + 1)
        self.assertEqual((upper, lower), ("armRibbon_00_L_GDE", "armRibbon_03_L_GDE"))
        self.assertEqual(cmds.getAttr(lower + "_solver.startIndex"), 3)
        self.assertEqual(self.guides()[lower]["parent"], ["arm_00_L_GDE", 1])
        joints = self.make()
        ribbon = [joint for joint in joints if "armRibbon" in joint]
        self.assertEqual(ribbon, ["skel:armRibbon_0%d_L_JNT" % i for i in range(6)])
        self.assertEqual(cmds.listRelatives("skel:armRibbon_03_L_JNT", parent=True), ["skel:elbow_00_L_JNT"])
        self.assertEqual(cmds.listRelatives("skel:armRibbon_00_L_JNT", parent=True), ["skel:shoulder_00_L_JNT"])

        saved = self.save()
        by_name = {guide["name"]: guide for guide in saved["guides"]}
        self.assertEqual(by_name[lower]["startIndex"], 3)
        self.assertNotIn("startIndex", by_name[upper])

    def test_a_negative_start_index_is_refused(self):
        self.assertMayaError(lambda: self.chain(startIndex=-1), "startIndex")

    def test_a_chain_makes_its_joints_marked_parented_and_at_rest(self):
        self.chain()
        joints = self.make()
        self.assertEqual(joints, ["skel:tail_0%d_L_JNT" % i for i in range(4)])
        self.assertEqual(self.markup(joints[1])["usage"], "tail_01")
        self.assertEqual(self.markup(joints[1])["side"], "Left")
        self.assertEqual(cmds.listRelatives(joints[1], parent=True), ["skel:tail_00_L_JNT"])
        self.assertEqual(cmds.nodeType(joints[0]), "joint")
        self.assertClose(cmds.getAttr(joints[1] + ".translate")[0], [5.0, 0.0, 0.0])
        self.assertClose(cmds.getAttr(joints[1] + ".rotate")[0], [0.0, 0.0, 0.0])
        self.assertClose(self.world(joints[3]), [15.0, 0.0, 0.0])

    def test_a_guide_under_another_hangs_its_joint_under_the_parent_joint(self):
        self.chain(name="arm", count=3)
        cmds.createRigGuide(kind="point", name="hand", side="Left", parent="arm_00_L_GDE.end")
        joints = self.make()
        self.assertEqual(joints[-1], "skel:hand_00_L_JNT")
        self.assertEqual(cmds.listRelatives(joints[-1], parent=True), ["skel:arm_02_L_JNT"])
        self.assertEqual(self.markup(joints[-1])["usage"], "hand_00")

    def test_a_limb_skins_its_ankle_and_ball_and_an_exception_changes_a_joint(self):
        """The role decides skin and export (an ankle and a ball are skin joints), and setRigGuideJointFlags overrides one joint."""
        leg = cmds.createRigGuide(kind="limb", name="leg", side="Left", footJoints=True, skin=False,
                                  jointNames=["thigh", "shin", "foot", "ball", "toeTip"])
        joints = self.make()
        self.assertEqual([self.markup(joint)["usage"] for joint in joints[:3]], ["thigh_00", "shin_00", "foot_00"])
        skinned = {joint.split(":")[1]: self.markup(joint)["skin"] for joint in joints}
        self.assertEqual(skinned, {"thigh_00_L_JNT": False, "shin_00_L_JNT": False, "foot_00_L_JNT": True,
                                   "ball_00_L_JNT": True, "toeTip_00_L_JNT": False})

        cmds.setRigGuideJointFlags(leg, joint=2, skin=False)
        cmds.setRigGuideJointFlags(leg, joint=1, skin=True, export=False)
        self.make()
        self.assertFalse(self.markup("skel:foot_00_L_JNT")["skin"])
        self.assertTrue(self.markup("skel:shin_00_L_JNT")["skin"])
        self.assertFalse(self.markup("skel:shin_00_L_JNT")["export"])

        cmds.setRigGuideJointFlags(leg, joint=2)
        self.make()
        self.assertTrue(self.markup("skel:foot_00_L_JNT")["skin"])

    def test_joint_flags_are_saved_and_loaded(self):
        leg = self.leg()
        cmds.setRigGuideJointFlags(leg, joint=1, skin=True)
        data = self.save()
        self.assertEqual(data["guides"][0]["jointFlags"], [{"joint": 1, "skin": True}])
        cmds.delete("guides_00_M_GDE", leg + "_solver")
        cmds.loadRigGuides(file=self.path)
        self.assertEqual(json.loads(cmds.getAttr(leg + "_solver.jointFlags")), [{"joint": 1, "skin": True}])

    def test_joint_flags_are_refused_on_a_missing_joint_and_a_follower(self):
        leg = self.leg(mirror=True)
        self.assertMayaError(lambda: cmds.setRigGuideJointFlags(leg, joint=7, skin=True), "joint 7")
        self.assertMayaError(lambda: cmds.setRigGuideJointFlags("leg_00_R_GDE", joint=1, skin=True), "Left guide")
        cmds.setRigGuideJointFlags(leg, joint=1, skin=False)
        cmds.undo()
        self.assertEqual(json.loads(cmds.getAttr(leg + "_solver.jointFlags") or "[]"), [])

    def test_a_second_create_keeps_the_same_nodes_and_moves_only_what_changed(self):
        self.chain()
        self.make()
        uuids = {i: self.uuid("skel:tail_0%d_L_JNT" % i) for i in range(4)}
        self.assertEqual(self.query(), {"created": [], "moved": [], "changed": [], "unguided": []})

        cmds.setAttr("tail_00_L_GDE_pin2.translateY", 3.0)
        report = self.query()
        self.assertIn("tail_02_L_JNT", report["moved"])
        self.assertNotIn("tail_00_L_JNT", report["moved"])
        self.assertEqual(report["created"], [])

        self.make()
        for i in range(4):
            self.assertEqual(self.uuid("skel:tail_0%d_L_JNT" % i), uuids[i])
        self.assertClose(self.world("skel:tail_02_L_JNT"), [10.0, 3.0, 0.0])
        self.assertEqual(self.query(), {"created": [], "moved": [], "changed": [], "unguided": []})

    def test_a_query_reports_what_would_be_created_and_changes_nothing(self):
        self.chain(count=3)
        report = self.query()
        self.assertEqual(report["created"], ["tail_0%d_L_JNT" % i for i in range(3)])
        self.assertNotExists("skel:tail_00_L_JNT")

    def test_a_create_is_undone_whole(self):
        self.chain()
        self.make()
        self.assertExists("skel:tail_03_L_JNT")
        cmds.undo()
        self.assertNotExists("skel:tail_03_L_JNT")
        cmds.redo()
        self.assertExists("skel:tail_03_L_JNT")

    def test_undoing_an_update_puts_the_rest_back(self):
        self.chain()
        self.make()
        cmds.setAttr("tail_00_L_GDE_pin2.translateY", 3.0)
        self.make()
        cmds.undo()
        self.assertClose(self.world("skel:tail_02_L_JNT"), [10.0, 0.0, 0.0])

    def test_a_joint_no_guide_makes_stays_with_its_children_unless_removeUnguided(self):
        self.chain()
        self.make()
        prop = self.marked_joint("prop_00_L_JNT", "prop", parent="skel:tail_01_L_JNT")
        tip = self.marked_joint("propTip_00_L_JNT", None, parent=prop)
        self.assertEqual(self.query()["unguided"], ["prop_00_L_JNT"])

        self.make()
        self.assertExists(prop)
        self.assertExists(tip)

        self.make(removeUnguided=True)
        self.assertNotExists("skel:prop_00_L_JNT")
        self.assertEqual(cmds.listRelatives("skel:propTip_00_L_JNT", parent=True), ["skel:tail_01_L_JNT"])

    def test_two_guides_making_one_side_and_usage_fail_and_change_nothing(self):
        self.leg(name="legA")
        self.leg(name="legB")
        self.assertMayaError(lambda: self.make(), "thigh")
        self.assertNotExists("skel:thigh_00_L_JNT")

    def test_a_joint_holding_a_needed_markup_under_another_name_fails(self):
        self.chain(count=2)
        self.make()
        cmds.rename("skel:tail_01_L_JNT", "skel:moved_00_L_JNT")
        self.assertMayaError(lambda: self.make(), "tail_01")

    def test_a_node_that_is_not_a_joint_with_a_joint_name_fails(self):
        self.chain(count=2)
        cmds.namespace(add="skel")
        cmds.group(empty=True, name="skel:tail_00_L_JNT")
        self.assertMayaError(lambda: self.make(), "not a joint")

    def test_the_optional_object_must_be_the_set_root(self):
        self.chain()
        self.assertMayaError(lambda: cmds.createRigSkeletonFromGuides("tail_00_L_GDE", namespace="skel"), "set's root")
        self.assertTrue(cmds.createRigSkeletonFromGuides("guides_00_M_GDE", namespace="skel"))


class MarkersFromGuides(GuideTestCase):
    """createRigMarkersFromGuides (phase 2b): the locators of the marker guides, on the joints of the namespace."""

    def setUp(self):
        super().setUp()
        self.chain(name="leg", count=3)
        cmds.createRigGuide(kind="marker", name="heel", side="Left", parent="leg_00_L_GDE.end")
        cmds.setAttr("heel_00_L_GDE.translate", 0.0, -1.5, 2.0)
        self.joints = cmds.createRigSkeletonFromGuides(namespace="skel")

    def make(self, **kwargs):
        return cmds.createRigMarkersFromGuides(namespace="skel", **kwargs)

    def test_a_marker_guide_makes_a_marked_locator_at_its_pin(self):
        self.assertEqual(self.make(), ["skel:heel_00_L_MRK"])
        self.assertEqual(cmds.nodeType("skel:heel_00_L_MRK"), "rigControlNode")
        self.assertClose(self.world("skel:heel_00_L_MRK"), self.world("heel_00_L_GDE"))
        markup = json.loads(cmds.getAttr("skel:heel_00_L_MRK.rigMarkerMarkup"))
        self.assertEqual((markup["side"], markup["usage"]), ("Left", "heel"))
        self.assertEqual((markup["jointSide"], markup["jointUsage"]), ("Left", "leg_02"))

    def test_a_marker_whose_joint_is_missing_fails_and_changes_nothing(self):
        cmds.delete("skel:leg_02_L_JNT")
        self.assertMayaError(lambda: self.make(), "leg_02")
        self.assertNotExists("skel:heel_00_L_MRK")

    def test_a_second_create_keeps_the_locator_and_moves_it(self):
        self.make()
        uuid = cmds.ls("skel:heel_00_L_MRK", uuid=True)[0]
        self.assertEqual(json.loads(cmds.createRigMarkersFromGuides(namespace="skel", query=True))["moved"], [])
        cmds.setAttr("heel_00_L_GDE.translateY", -3.0)
        self.assertEqual(json.loads(cmds.createRigMarkersFromGuides(namespace="skel", query=True))["moved"], ["heel_00_L_MRK"])
        self.make()
        self.assertEqual(cmds.ls("skel:heel_00_L_MRK", uuid=True)[0], uuid)
        self.assertClose(self.world("skel:heel_00_L_MRK"), self.world("heel_00_L_GDE"))

    def test_a_locator_no_guide_makes_stays_unless_removeUnguided(self):
        self.make()
        # A copy of the locator with its markup renamed is a locator the guides know nothing about.
        cmds.namespace(setNamespace="skel")
        extra = cmds.duplicate("skel:heel_00_L_MRK", name="extra_00_L_MRK")[0]
        cmds.namespace(setNamespace=":")
        markup = json.loads(cmds.getAttr(extra + ".rigMarkerMarkup"))
        markup["usage"] = "extra"
        cmds.setAttr(extra + ".rigMarkerMarkup", json.dumps(markup), type="string")
        self.assertEqual(json.loads(cmds.createRigMarkersFromGuides(namespace="skel", query=True))["unguided"], ["extra_00_L_MRK"])
        self.make()
        self.assertExists(extra)
        self.make(removeUnguided=True)
        self.assertNotExists(extra)
        self.assertExists("skel:heel_00_L_MRK")

    def test_a_create_is_undone(self):
        self.make()
        cmds.undo()
        self.assertNotExists("skel:heel_00_L_MRK")


class GuideDrawing(GuideTestCase):
    """Each guide gets a rigDraw node fed by its solver (phase 2c). What core/GuideDraw makes is held by
    tests/core/GuideDrawTests.cpp, and nothing here can check the pixels: the draw override runs only in a viewport, so the
    drawing itself is checked in a GUI Maya. These tests check that the node exists, is wired, and carries the solver's lists."""

    def draw(self, guide):
        return guide + "_drawShape"

    def test_a_guide_has_a_draw_node_under_its_first_pin(self):
        first = self.chain()
        self.assertEqual(cmds.nodeType(self.draw(first)), "rigDraw")
        self.assertEqual(cmds.listRelatives(self.draw(first), parent=True), [first + "_draw"])
        self.assertEqual(cmds.listRelatives(first + "_draw", parent=True), [first])

    def test_a_right_guide_draws_under_its_own_root_and_a_mirror_turned_on_later_does_too(self):
        leg = self.leg(mirror=True)
        self.assertEqual(cmds.listRelatives(leg + "_draw", parent=True), [leg])
        self.assertEqual(cmds.listRelatives("leg_00_R_GDE_draw", parent=True), ["leg_00_R_GDE"])
        # The set holds only guides: no draw node sits beside them.
        self.assertEqual(sorted(cmds.listRelatives("guides_00_M_GDE", children=True)), sorted([leg, "leg_00_R_GDE"]))
        other = self.chain(name="hand", count=2)
        cmds.setRigGuideMirror(other, mirror=True)
        self.assertEqual(cmds.listRelatives("hand_00_R_GDE_draw", parent=True), ["hand_00_R_GDE"])

    def test_the_draw_node_takes_a_frame_per_joint_from_the_solver(self):
        first = self.chain(count=3)
        self.assertEqual(cmds.getAttr(self.draw(first) + ".frameMatrix", size=True), 3)
        for joint in range(3):
            self.assertClose(cmds.getAttr("%s.frameMatrix[%d]" % (self.draw(first), joint)), self.joint_world(first, joint))

    def test_moving_a_pin_moves_the_frames_the_draw_node_holds(self):
        first = self.chain(count=3)
        cmds.setAttr(first + "_pin1.translateY", 3.0)
        for joint in range(3):
            self.assertClose(cmds.getAttr("%s.frameMatrix[%d]" % (self.draw(first), joint)), self.joint_world(first, joint))

    def test_each_joint_of_a_chain_hangs_from_the_one_before(self):
        first = self.chain(count=4)
        self.assertEqual(cmds.getAttr(self.draw(first) + ".frameParent"), [-1, 0, 1, 2])
        self.assertEqual(cmds.getAttr(self.draw(first) + ".frameAxesOnly"), [0, 0, 0, 0])

    def test_a_limb_draws_its_plane(self):
        first = self.leg()
        self.assertEqual(cmds.getAttr(self.draw(first) + ".planeSizes"), [3])
        self.assertEqual(cmds.getAttr(self.draw(first) + ".frameParent"), [-1, 0, 1])

    def test_a_marker_is_one_axes_only_frame(self):
        self.leg()
        marker = cmds.createRigGuide(kind="marker", name="heel", side="Left", parent="leg_00_L_GDE.2")
        self.assertEqual(cmds.getAttr(self.draw(marker) + ".frameAxesOnly"), [1])
        self.assertEqual(cmds.getAttr(self.draw(marker) + ".frameParent"), [-1])

    def test_a_guide_with_a_warning_rings_its_first_pin(self):
        first = self.chain(name="spine", side="Center", count=3)
        self.assertFalse(cmds.getAttr(self.draw(first) + ".ringPoints"))
        # Only a Center guide's first pin is held to the X = 0 plane (the others turn with the root): move it off in the world.
        cmds.xform(first, worldSpace=True, translation=(2.0, 0.0, 0.0))   # the guide's own transform is its first pin
        self.assertTrue(cmds.getAttr(self.draw(first) + ".ringPoints"))

    def test_a_center_chain_turned_about_its_root_is_not_flattened_or_warned(self):
        first = self.chain(name="spine", side="Center", count=3)
        cmds.xform(first, worldSpace=True, rotation=(0.0, 0.0, 30.0))
        self.assertFalse(cmds.getAttr(self.draw(first) + ".ringPoints"))
        self.assertTrue(any(abs(cmds.xform(f"{first}_pin{i}", query=True, worldSpace=True, translation=True)[0]) > 0.1
                            for i in (1, 2)))

    def test_the_display_settings_start_at_their_defaults(self):
        draw = self.draw(self.chain())
        self.assertTrue(cmds.getAttr(draw + ".showAxes"))
        self.assertTrue(cmds.getAttr(draw + ".showFills"))
        self.assertAlmostEqual(cmds.getAttr(draw + ".opacity"), 0.6, delta=TOLERANCE)
        self.assertAlmostEqual(cmds.getAttr(draw + ".size"), 1.8, delta=TOLERANCE)

    def test_a_pin_that_only_gives_a_position_is_a_small_white_sphere_and_a_frame_pin_keeps_its_axes(self):
        """The solved joints are the drawing that should stand out, so the pins' axes stay only where the rotation is read."""
        first = self.chain(count=3)
        shape_type = lambda pin: cmds.getAttr(pin + ".shapeType")
        sphere, axis = shape_type(first + "_pin1"), shape_type(first + "_roll")
        self.assertNotEqual(sphere, axis)
        self.assertEqual(shape_type(first + "_pin2"), sphere)
        self.assertEqual(cmds.getAttr(first + "_pin1.wireframeColor")[0], (1.0, 1.0, 1.0))
        leg = self.leg()
        self.assertEqual(shape_type(leg + "_mid"), sphere)
        self.assertEqual(shape_type(leg + "_end"), axis)
        self.assertEqual(shape_type(cmds.createRigGuide(kind="point", name="jaw", side="Center")), axis)

    def test_the_first_pin_of_a_guide_that_makes_joints_is_a_larger_sphere_than_the_other_pins(self):
        """The handle that moves the whole guide has a volume to pick and is bigger than a pin, so it is the one picked where
        the roll pin meets it at the guide's start."""
        first = self.chain(count=3)
        leg = self.leg()
        shape_type = lambda pin: cmds.getAttr(pin + ".shapeType")
        sphere = shape_type(first + "_pin1")
        for handle, pin in ((first, first + "_pin1"), (leg, leg + "_mid")):
            self.assertEqual(shape_type(handle), sphere)
            self.assertGreater(self.shape_matrix(handle)[0], self.shape_matrix(pin)[0])

    def test_the_roll_pin_is_a_shorter_set_of_axes_drawn_out_along_its_own_x(self):
        first = self.chain(count=3)
        scale = self.shape_matrix(first + "_roll")[0]
        self.assertLess(scale, self.shape_matrix(first)[0] * 2.0)
        offset = cmds.getAttr(first + "_roll.shapeTransform")[12]
        self.assertGreater(offset, 0.0, "the axes start away from the handle")

    def test_a_limbs_pole_is_an_orange_diamond_so_the_plane_has_an_obvious_handle(self):
        leg = self.leg()
        shape_type = lambda pin: cmds.getAttr(pin + ".shapeType")
        self.assertNotEqual(shape_type(leg + "_pole"), shape_type(leg + "_mid"))
        self.assertEqual(shape_type(leg + "_pole"), 10)
        self.assertEqual(cmds.getAttr(leg + "_pole.wireframeColor")[0][0], 1.0)
        self.assertLess(cmds.getAttr(leg + "_pole.wireframeColor")[0][2], 0.5)
        self.assertGreater(self.shape_matrix(leg + "_pole")[0], self.shape_matrix(leg + "_mid")[0])

    def shape_matrix(self, pin):
        return cmds.getAttr(pin + ".shapeTransform")

    def test_a_pin_added_by_a_resize_is_drawn_as_a_point(self):
        first = self.chain(count=2)
        sphere = cmds.getAttr(first + "_pin1.shapeType")
        cmds.setRigGuideJointCount(first, jointCount=4)
        self.assertEqual(cmds.getAttr(first + "_pin3.shapeType"), sphere)


class CurveGuides(GuideTestCase):
    """A chain with placement="curve" rides a curve through its shape pins (phase 3b). The curve maths is held by
    tests/core/GuideCurveTests.cpp. A default curve chain of four joints has three shape pins 7.5 apart along X, so its joints
    are 5 apart on a straight line until a pin moves."""

    def curve(self, **kwargs):
        return self.chain(name="tail", side="Left", count=4, placement="curve", **kwargs)

    def test_a_curve_chain_has_shape_pins_a_roll_pin_and_a_joint_per_socket(self):
        first = self.curve()
        for pin in ("pin1", "pin2", "roll"):
            self.assertExists(first + "_" + pin)
        self.assertNotExists(first + "_pin3")
        for joint in range(4):
            self.assertExists("%s_socket%d" % (first, joint))
            self.assertClose(self.joint_world(first, joint)[12:15], [5.0 * joint, 0.0, 0.0])
        self.assertEqual(cmds.getAttr(first + "_solver.placement"), 1)
        self.assertEqual(cmds.getAttr(first + "_solver.shapeCount"), 3)

    def test_stretch_spreads_the_joints_over_the_whole_curve(self):
        first = self.curve(stretch=True)
        cmds.setAttr(first + "_pin2.translateX", 30.0)
        for joint in range(4):
            self.assertClose(self.joint_world(first, joint)[12:15], [10.0 * joint, 0.0, 0.0])

    def test_without_stretch_the_joints_keep_their_segment_lengths(self):
        first = self.curve()
        cmds.setAttr(first + "_pin2.translateX", 30.0)
        for joint in range(4):
            self.assertClose(self.joint_world(first, joint)[12:15], [5.0 * joint, 0.0, 0.0])
        self.assertEqual(json.loads(cmds.getAttr(first + "_solver.segmentLengths")), [5.0, 5.0, 5.0])

    def test_a_curve_longer_than_its_joints_is_drawn_dimmed_past_the_last_one(self):
        first = self.curve()
        cmds.setAttr(first + "_pin2.translateX", 30.0)
        colors = cmds.getAttr(first + "_drawShape.lineColors")
        self.assertTrue(colors)
        self.assertGreater(len(set(map(tuple, colors))), 1)

    def test_fit_stores_the_lengths_that_spread_the_joints_over_the_curve_and_undoes(self):
        first = self.curve()
        cmds.setAttr(first + "_pin2.translateX", 30.0)
        lengths = cmds.fitRigGuideLengths(first)
        self.assertClose(lengths, [10.0, 10.0, 10.0])
        self.assertClose(self.joint_world(first, 3)[12:15], [30.0, 0.0, 0.0])
        cmds.undo()
        self.assertEqual(json.loads(cmds.getAttr(first + "_solver.segmentLengths")), [5.0, 5.0, 5.0])

    def test_fit_refuses_a_guide_that_is_not_a_curve_chain(self):
        first = self.chain()
        self.assertMayaError(lambda: cmds.fitRigGuideLengths(first), "not a curve chain")
        self.assertMayaError(lambda: cmds.fitRigGuideLengths("nothing_00_M_GDE"), "no guide named")

    def test_the_curve_flags_need_the_curve_placement(self):
        self.assertMayaError(lambda: self.chain(shapeCount=4), "need -placement curve")
        self.assertMayaError(lambda: self.chain(placement="spline"), "not pins or curve")
        self.assertMayaError(lambda: self.curve(shapeCount=1), "at least 2")
        self.assertNotExists("tail_00_L_GDE")

    def test_a_joint_roll_survives_fitting_the_lengths(self):
        first = self.chain(name="tail", side="Left", count=5, placement="curve")
        cmds.setAttr(first + "_roll1.rotateX", 90.0)
        cmds.setAttr(first + "_pin2.translateX", 40.0)
        cmds.fitRigGuideLengths(first)
        up = self.joint_world(first, 1)[4:7]
        self.assertClose(up, [0.0, 0.0, 1.0])
        self.assertClose(self.joint_world(first, 2)[4:7], [0.0, 1.0, 0.0])

    def test_a_curve_chain_round_trips_through_a_file(self):
        first = self.curve(shapeCount=4, stretch=True, spacing="ends")
        data = self.save()
        entry = data["guides"][0]
        self.assertEqual((entry["placement"], entry["shapeCount"], entry["stretch"], entry["spacing"]), ("curve", 4, True, "ends"))
        self.assertEqual(len(entry["segmentLengths"]), 3)
        cmds.delete("guides_00_M_GDE", first + "_solver")
        self.assertEqual(cmds.loadRigGuides(file=self.path), [first])
        self.assertEqual(self.save(), data)

    def test_a_cv_fit_makes_the_shape_pins_cvs_the_curve_does_not_pass_through(self):
        first = self.curve(stretch=True, curveFit="cv")
        self.assertEqual(cmds.getAttr(first + "_solver.fit"), 1)
        cmds.setAttr(first + "_pin1.translateY", 10.0)
        self.assertClose(self.joint_world(first, 0)[12:15], [0.0, 0.0, 0.0])
        self.assertClose(self.joint_world(first, 3)[12:15], [15.0, 0.0, 0.0])
        heights = [self.joint_world(first, joint)[13] for joint in range(4)]
        self.assertGreater(max(heights), 1.0)
        self.assertLess(max(heights), 5.5)   # three cvs make a parabola that peaks half way to the middle pin

    def test_a_through_fit_still_passes_through_the_middle_pin(self):
        first = self.curve(stretch=True)
        self.assertEqual(cmds.getAttr(first + "_solver.fit"), 0)
        cmds.setAttr(first + "_pin1.translateY", 10.0)
        self.assertGreater(max(self.joint_world(first, joint)[13] for joint in range(4)), 6.0)

    def test_fit_is_saved_only_when_it_is_cv_and_needs_the_curve_placement(self):
        first = self.curve(curveFit="cv")
        self.assertEqual(self.save()["guides"][0]["fit"], "cv")
        cmds.delete("guides_00_M_GDE", first + "_solver")
        self.assertEqual(cmds.loadRigGuides(file=self.path), [first])
        self.assertEqual(cmds.getAttr(first + "_solver.fit"), 1)
        cmds.setAttr(first + "_solver.fit", 0)
        self.assertNotIn("fit", self.save()["guides"][0])
        self.assertMayaError(lambda: self.chain(name="neck", curveFit="cv"), "need -placement curve")
        self.assertMayaError(lambda: self.curve(curveFit="nurbs"), "not through or cv")

    def test_the_set_scale_scales_the_stored_lengths(self):
        first = self.curve()
        for axis in "XYZ":
            cmds.setAttr("guides_00_M_GDE.scale" + axis, 2.0)
        self.assertClose(self.joint_world(first, 3)[12:15], [30.0, 0.0, 0.0])
        self.assertEqual(json.loads(cmds.getAttr(first + "_solver.segmentLengths")), [5.0, 5.0, 5.0])
        self.assertClose(cmds.fitRigGuideLengths(first), [5.0, 5.0, 5.0])


class ResizeGuides(GuideTestCase):
    """setRigGuideJointCount, insertRigGuidePin and removeRigGuidePin (phase 3c). A default Left chain of four joints has its
    pins at X = 0, 5, 10 and 15."""

    def xs(self, guide, count):
        return [round(self.joint_world(guide, j)[12], 4) for j in range(count)]

    def test_a_longer_pins_chain_keeps_its_length_and_spreads_the_pins_evenly(self):
        first = self.chain(count=3)
        self.assertEqual(cmds.setRigGuideJointCount(first, jointCount=5), 5)
        for pin in ("pin3", "pin4", "roll"):
            self.assertExists(first + "_" + pin)
        self.assertExists(first + "_socket4")
        self.assertEqual(self.xs(first, 5), [0.0, 2.5, 5.0, 7.5, 10.0])
        self.assertEqual(cmds.getAttr(first + "_drawShape.frameMatrix", size=True), 5)

    def test_the_roll_pin_keeps_feeding_the_solver_after_the_count_changes(self):
        first = self.chain(count=3)
        cmds.setRigGuideJointCount(first, jointCount=4)
        self.assertEqual(cmds.listConnections(first + "_solver.pinMatrix[4]", source=True, destination=False), [first + "_roll"])
        cmds.setRigGuideJointCount(first, jointCount=2)
        self.assertEqual(cmds.listConnections(first + "_solver.pinMatrix[2]", source=True, destination=False), [first + "_roll"])

    def test_a_shorter_pins_chain_loses_pins_from_the_end(self):
        first = self.chain(count=4)
        cmds.setRigGuideJointCount(first, jointCount=2)
        self.assertNotExists(first + "_pin2")
        self.assertNotExists(first + "_socket2")
        self.assertExists(first + "_roll")
        self.assertEqual(cmds.getAttr(first + "_drawShape.frameMatrix", size=True), 2)
        self.assertEqual(self.xs(first, 2), [0.0, 15.0])

    def test_a_count_change_spreads_the_joints_by_length_along_a_bent_chain(self):
        first = self.chain(count=3)
        cmds.xform(first + "_pin2", worldSpace=True, translation=[5.0, 5.0, 0.0])   # 0, 0 -> 5, 0 -> 5, 5: length 10
        cmds.setRigGuideJointCount(first, jointCount=5)
        positions = [self.joint_world(first, j)[12:15] for j in range(5)]
        for position, expected in zip(positions, [[0, 0, 0], [2.5, 0, 0], [5, 0, 0], [5, 2.5, 0], [5, 5, 0]]):
            self.assertClose(position, expected)
        cmds.setRigGuideJointCount(first, jointCount=3)
        self.assertClose(self.joint_world(first, 2)[12:15], [5.0, 5.0, 0.0])

    def test_a_count_change_undoes_in_one_step(self):
        first = self.chain(count=3)
        cmds.setRigGuideJointCount(first, jointCount=5)
        cmds.undo()
        self.assertNotExists(first + "_pin3")
        self.assertEqual(cmds.getAttr(first + "_solver.jointCount"), 3)
        cmds.redo()
        self.assertExists(first + "_pin4")
        self.assertEqual(cmds.getAttr(first + "_solver.jointCount"), 5)

    def test_typing_a_joint_count_resizes_the_chain_on_idle(self):
        # In mayapy evalDeferred runs at once, inside the setAttr, so undo of a typed edit can't be tested here: that needs a
        # GUI Maya, where the command runs on a real idle as its own undo step.
        first = self.chain(count=3)
        cmds.setAttr(first + "_solver.jointCount", 5)
        cmds.flushIdleQueue()
        self.assertExists(first + "_pin4")
        self.assertEqual(cmds.getAttr(first + "_solver.jointCount"), 5)
        self.assertEqual(self.xs(first, 5), [0.0, 2.5, 5.0, 7.5, 10.0])

    def test_a_typed_joint_count_that_is_refused_is_put_back(self):
        first = self.chain(count=4, placement="curve", shapeCount=3)
        cmds.setAttr(first + "_solver.jointCount", 1)
        cmds.flushIdleQueue()
        self.assertEqual(cmds.getAttr(first + "_solver.jointCount"), 4)
        self.assertExists(first + "_socket3")

    def test_a_guide_on_the_end_follows_the_last_joint_when_the_count_changes(self):
        first = self.chain(count=3)
        child = cmds.createRigGuide(kind="point", name="hand", side="Left", parent=first + ".end")
        cmds.setRigGuideJointCount(first, jointCount=5)
        self.assertEqual(cmds.listRelatives(child, parent=True), [first + "_socket4"])
        cmds.setRigGuideJointCount(first, jointCount=2)
        self.assertEqual(cmds.listRelatives(child, parent=True), [first + "_socket1"])
        self.assertTrue(cmds.getAttr(first + "_solver.jointHasChild[1]"))

    def test_a_guide_on_a_removed_joint_goes_to_the_new_last_joint(self):
        first = self.chain(count=4)
        child = cmds.createRigGuide(kind="point", name="hand", side="Left", parent=first + ".2")
        cmds.setRigGuideJointCount(first, jointCount=2)
        self.assertEqual(cmds.listRelatives(child, parent=True), [first + "_socket1"])

    def test_insert_splits_the_segment_after_the_joint_and_moves_the_joints_after_it_up(self):
        first = self.chain(count=4)
        child = cmds.createRigGuide(kind="point", name="hand", side="Left", parent=first + ".1")
        self.assertEqual(cmds.insertRigGuidePin(first, index=0), 5)
        self.assertEqual(self.xs(first, 5), [0.0, 2.5, 5.0, 10.0, 15.0])
        # The guide on joint 1 stays on the joint that was at 5, which is joint 2 now.
        self.assertEqual(cmds.listRelatives(child, parent=True), [first + "_socket2"])
        self.assertClose(self.world(child), [5.0, 0.0, 0.0])
        self.assertTrue(cmds.getAttr(first + "_solver.jointHasChild[2]"))
        self.assertFalse(cmds.getAttr(first + "_solver.jointHasChild[1]"))

    def test_remove_drops_a_joint_and_the_ones_after_it_move_down(self):
        first = self.chain(count=4)
        child = cmds.createRigGuide(kind="point", name="hand", side="Left", parent=first + ".1")
        self.assertEqual(cmds.removeRigGuidePin(first, index=1), 3)
        self.assertEqual(self.xs(first, 3), [0.0, 10.0, 15.0])
        # The guide that hung from the removed joint goes to the joint before it.
        self.assertEqual(cmds.listRelatives(child, parent=True), [first + "_socket0"])

    def test_insert_and_remove_undo_in_one_step(self):
        first = self.chain(count=4)
        cmds.insertRigGuidePin(first, index=1)
        cmds.undo()
        self.assertEqual(self.xs(first, 4), [0.0, 5.0, 10.0, 15.0])
        self.assertNotExists(first + "_pin4")
        cmds.removeRigGuidePin(first, index=2)
        cmds.undo()
        self.assertEqual(self.xs(first, 4), [0.0, 5.0, 10.0, 15.0])
        self.assertExists(first + "_pin3")

    def test_the_display_size_resizes_every_pin_and_draw_and_new_guides_take_it(self):
        first = self.chain(count=3)
        self.assertEqual(cmds.setRigGuideDisplaySize(), 2.0)
        self.assertEqual(cmds.setRigGuideDisplaySize(displaySize=10.0), 10.0)
        self.assertAlmostEqual(cmds.getAttr(first + "_drawShape.size"), 9.0)
        self.assertAlmostEqual(self.shape_scale(first + "_pin1"), 2.0)
        second = self.chain(name="other", count=2)
        self.assertAlmostEqual(cmds.getAttr(second + "_drawShape.size"), 9.0)
        cmds.setRigGuideDisplaySize(displaySize=4.0)
        cmds.undo()
        self.assertEqual(cmds.setRigGuideDisplaySize(), 10.0)
        self.assertMayaError(lambda: cmds.setRigGuideDisplaySize(displaySize=0.0), "display size")

    def shape_scale(self, pin):
        return cmds.getAttr(pin + ".shapeTransform")[0]

    def test_a_curve_chain_respreads_its_joints_when_the_count_changes(self):
        first = self.chain(name="tail", side="Left", count=4, placement="curve")
        cmds.setRigGuideJointCount(first, jointCount=6)
        self.assertEqual(self.xs(first, 6), [0.0, 3.0, 6.0, 9.0, 12.0, 15.0])
        self.assertEqual(len(json.loads(cmds.getAttr(first + "_solver.segmentLengths"))), 5)
        self.assertNotExists(first + "_pin3")

    def test_insert_and_remove_on_a_curve_chain_change_its_shape_pins(self):
        first = self.chain(name="tail", side="Left", count=4, placement="curve")
        cmds.insertRigGuidePin(first, index=0)
        self.assertEqual(cmds.getAttr(first + "_solver.shapeCount"), 4)
        self.assertExists(first + "_pin3")
        self.assertClose(self.world(first + "_pin1"), [3.75, 0.0, 0.0])
        self.assertEqual(cmds.getAttr(first + "_solver.jointCount"), 4)
        self.assertEqual(self.xs(first, 4), [0.0, 5.0, 10.0, 15.0])
        cmds.removeRigGuidePin(first, index=1)
        self.assertEqual(cmds.getAttr(first + "_solver.shapeCount"), 3)
        self.assertNotExists(first + "_pin3")

    def test_out_of_range_and_wrong_kinds_are_refused_and_change_nothing(self):
        first = self.chain(count=3)
        self.assertMayaError(lambda: cmds.removeRigGuidePin(first, index=0), "first pin")
        self.assertMayaError(lambda: cmds.removeRigGuidePin(first, index=3), "index must be")
        self.assertMayaError(lambda: cmds.insertRigGuidePin(first, index=2), "no segment")
        self.assertMayaError(lambda: cmds.setRigGuideJointCount(first, jointCount=0), "at least one")
        leg = self.leg()
        self.assertMayaError(lambda: cmds.setRigGuideJointCount(leg, jointCount=4), "not a chain")
        self.assertMayaError(lambda: cmds.setRigGuideJointCount("nothing_00_M_GDE", jointCount=4), "no guide named")
        curve = self.chain(name="tail", side="Right", count=3, placement="curve")
        self.assertMayaError(lambda: cmds.setRigGuideJointCount(curve, jointCount=1), "at least two")
        self.assertEqual(cmds.getAttr(first + "_solver.jointCount"), 3)
        self.assertNotExists(first + "_pin3")


class JointRollPins(GuideTestCase):
    """A non-planar chain has a roll pin per joint under its shared roll pin (design/skeleton-guides.md, section 6). A joint's
    roll pin turns that joint alone, on top of the shared roll. The last joint is a leaf and copies its parent, so these
    chains have five joints and the turns are on the joints before it."""

    def up(self, guide, joint):
        """The joint's Y axis in world space."""
        return self.joint_world(guide, joint)[4:7]

    def test_each_joint_has_a_roll_pin_under_the_shared_one(self):
        first = self.chain(count=5)
        for joint in range(5):
            self.assertEqual(cmds.listRelatives("%s_roll%d" % (first, joint), parent=True), [first + "_roll"])
            self.assertEqual(
                cmds.listConnections("%s_solver.pinMatrix[%d]" % (first, 6 + joint), source=True, destination=False),
                ["%s_roll%d" % (first, joint)],
            )
        self.assertEqual(cmds.listRelatives(first + "_roll", parent=True), [first])

    def test_a_planar_chain_has_no_joint_roll_pins(self):
        first = self.chain(count=3, planar=True)
        self.assertExists(first + "_roll")
        self.assertNotExists(first + "_roll0")

    def test_turning_a_joint_roll_pin_turns_only_that_joint(self):
        first = self.chain(count=5)
        cmds.setAttr(first + "_roll2.rotateX", 90.0)
        self.assertClose(self.up(first, 2), [0.0, 0.0, 1.0])
        for joint in (0, 1, 3, 4):
            self.assertClose(self.up(first, joint), [0.0, 1.0, 0.0])

    def test_a_joint_roll_adds_to_the_shared_roll(self):
        first = self.chain(count=5)
        cmds.setAttr(first + "_roll.rotateX", 90.0)
        cmds.setAttr(first + "_roll1.rotateX", 90.0)
        self.assertClose(self.up(first, 0), [0.0, 0.0, 1.0])
        self.assertClose(self.up(first, 1), [0.0, -1.0, 0.0])
        self.assertClose(self.up(first, 2), [0.0, 0.0, 1.0])

    def test_a_longer_chain_moves_each_offset_to_the_joint_nearest_its_old_place(self):
        # Five joints become seven spread over the same length, so old joint 2 (the middle) is new joint 3 (the middle).
        first = self.chain(count=5)
        cmds.setAttr(first + "_roll2.rotateX", 90.0)
        cmds.setRigGuideJointCount(first, jointCount=7)
        for joint in range(7):
            self.assertEqual(cmds.listRelatives("%s_roll%d" % (first, joint), parent=True), [first + "_roll"])
            self.assertEqual(
                cmds.listConnections("%s_solver.pinMatrix[%d]" % (first, 8 + joint), source=True, destination=False),
                ["%s_roll%d" % (first, joint)],
            )
        self.assertClose(self.up(first, 3), [0.0, 0.0, 1.0])
        for joint in (0, 1, 2, 4, 5, 6):
            self.assertClose(self.up(first, joint), [0.0, 1.0, 0.0])

    def test_a_shorter_chain_loses_the_roll_pins_of_the_joints_it_drops(self):
        first = self.chain(count=5)
        cmds.setAttr(first + "_roll2.rotateX", 90.0)   # the middle joint, which stays the middle of three
        cmds.setRigGuideJointCount(first, jointCount=3)
        self.assertExists(first + "_roll2")
        self.assertNotExists(first + "_roll3")
        self.assertEqual(
            cmds.listConnections(first + "_solver.pinMatrix[4]", source=True, destination=False), [first + "_roll0"]
        )
        self.assertClose(self.up(first, 1), [0.0, 0.0, 1.0])

    def test_an_inserted_pin_has_no_offset_and_the_joints_after_it_keep_theirs(self):
        first = self.chain(count=5)
        cmds.setAttr(first + "_roll2.rotateX", 90.0)
        cmds.insertRigGuidePin(first, index=1)
        self.assertClose(self.up(first, 2), [0.0, 1.0, 0.0])
        self.assertClose(self.up(first, 3), [0.0, 0.0, 1.0])

    def test_a_removed_pin_takes_its_roll_pin_and_the_joints_after_it_keep_theirs(self):
        first = self.chain(count=5)
        cmds.setAttr(first + "_roll2.rotateX", 90.0)
        cmds.removeRigGuidePin(first, index=1)
        self.assertNotExists(first + "_roll4")
        self.assertClose(self.up(first, 1), [0.0, 0.0, 1.0])
        self.assertClose(self.up(first, 2), [0.0, 1.0, 0.0])

    def test_a_resize_with_roll_pins_undoes_in_one_step(self):
        first = self.chain(count=5)
        cmds.setRigGuideJointCount(first, jointCount=6)
        cmds.undo()
        self.assertNotExists(first + "_roll5")
        self.assertExists(first + "_roll4")
        cmds.redo()
        self.assertExists(first + "_roll5")

    def test_the_offsets_round_trip_through_a_file(self):
        first = self.chain(count=5)
        cmds.setAttr(first + "_roll1.rotateX", 30.0)
        data = self.save()
        self.assertIn("roll1", data["guides"][0]["pins"])
        expected = self.joint_world(first, 1)
        cmds.delete("guides_00_M_GDE", first + "_solver")
        self.assertEqual(cmds.loadRigGuides(file=self.path), [first])
        self.assertClose(self.joint_world(first, 1), expected)
        self.assertEqual(cmds.listRelatives(first + "_roll1", parent=True), [first + "_roll"])


class LimbPlane(GuideTestCase):
    """A limb's mid, ball and toeTip pins hang under its plane frame (design/skeleton-guides.md, section 5), so they roll with
    the plane when the pole moves. The default leg runs along +X with its pole at (5, -5, 0)."""

    def foot_leg(self, **kwargs):
        return cmds.createRigGuide(kind="limb", name="leg", side="Left", footJoints=True,
                                   jointNames=["thigh", "shin", "foot", "ball", "toeTip"], **kwargs)

    def test_the_mid_pin_hangs_under_a_plane_frame_under_the_first_pin(self):
        leg = self.leg()
        self.assertEqual(cmds.listRelatives(leg + "_plane", parent=True), [leg])
        for pin in ("mid",):
            self.assertEqual(cmds.listRelatives("%s_%s" % (leg, pin), parent=True), [leg + "_plane"])
        for pin in ("end", "pole"):
            self.assertEqual(cmds.listRelatives("%s_%s" % (leg, pin), parent=True), [leg])
        # The pins that give the plane its frame feed it, and the mid pin does not.
        self.assertEqual(cmds.listConnections(leg + "_solver.planeInput[1]", source=True, destination=False), [leg + "_end"])

    def test_the_foot_pins_hang_under_the_plane_frame_too(self):
        leg = self.foot_leg()
        for pin in ("ball", "toeTip"):
            self.assertEqual(cmds.listRelatives("%s_%s" % (leg, pin), parent=True), [leg + "_plane"])

    def test_moving_the_pole_rolls_the_mid_pin_and_joint_with_the_plane(self):
        leg = self.leg()
        cmds.setAttr(leg + "_pole.translateY", 0.0)
        cmds.setAttr(leg + "_pole.translateZ", -5.0)
        # The plane turned a quarter about the line from the hip to the ankle, and took the pin (5, -0.5, 0) round to (5, 0, -0.5).
        self.assertClose(self.world(leg + "_mid"), [5.0, 0.0, -0.5])
        self.assertClose(self.joint_world(leg, 1)[12:15], [5.0, 0.0, -0.5])
        self.assertEqual(self.guides()[leg]["warnings"], [])

    def test_the_plane_frame_round_trips_through_a_file(self):
        leg = self.leg()
        cmds.setAttr(leg + "_pole.translateY", 0.0)
        cmds.setAttr(leg + "_pole.translateZ", -5.0)
        data = self.save()
        # The file keeps mid relative to the plane frame, which did not change: (5, -0.5, 0).
        self.assertClose(data["guides"][0]["pins"]["mid"][12:15], [5.0, -0.5, 0.0])
        expected = self.joint_world(leg, 1)
        cmds.delete("guides_00_M_GDE", leg + "_solver")
        self.assertEqual(cmds.loadRigGuides(file=self.path), [leg])
        self.assertClose(self.joint_world(leg, 1), expected)
        self.assertEqual(cmds.listRelatives(leg + "_mid", parent=True), [leg + "_plane"])

    def test_show_plane_turns_the_plane_drawing_off_and_on(self):
        leg = self.leg()
        self.assertTrue(cmds.getAttr(leg + "_solver.planeSizes"))
        cmds.setAttr(leg + "_solver.showPlane", False)
        self.assertFalse(cmds.getAttr(leg + "_solver.planeSizes"))
        cmds.setAttr(leg + "_solver.showPlane", True)
        self.assertTrue(cmds.getAttr(leg + "_solver.planeSizes"))

    def test_a_foot_that_breaks_the_plane_draws_its_own(self):
        leg = self.foot_leg(endOrient="pin")
        self.assertEqual(cmds.getAttr(leg + "_solver.planeSizes"), [3, 3])


class LiveMirror(GuideTestCase):
    """mirror on a Left guide makes its Right guide as a follower with no pins, which solves the Left guide's pins mirrored
    (design/skeleton-guides.md, section 7). Turning mirror off bakes the follower into a guide of its own."""

    def assertMirrored(self, left, right, joints):
        """Right joint j is Left joint j reflected across X = 0 with its three axes negated (rule 6)."""
        for j in joints:
            l = self.joint_world(left, j)
            r = self.joint_world(right, j)
            self.assertClose(r[12:15], [-l[12], l[13], l[14]])
            if j < joints[-1]:
                for row in range(3):
                    self.assertClose([r[4 * row], r[4 * row + 1], r[4 * row + 2]],
                                     [l[4 * row], -l[4 * row + 1], -l[4 * row + 2]])

    def test_mirror_makes_a_follower_that_is_the_other_side(self):
        left = self.leg(mirror=True)
        self.assertEqual(left, "leg_00_L_GDE")
        right = "leg_00_R_GDE"
        for node in (right, right + "_solver", right + "_draw", right + "_socket0", right + "_socket2"):
            self.assertExists(node)
        self.assertNotExists(right + "_pole")
        self.assertEqual(cmds.listRelatives(right + "_socket1", parent=True), [right])
        self.assertEqual(cmds.listConnections(right + "_solver.mirrorInput[3]", source=True, destination=False), [left + "_pole"])
        self.assertMirrored(left, right, [0, 1, 2])
        self.assertEqual(self.guides()[left]["warnings"], [])

    def test_moving_a_left_pin_moves_the_right_guide(self):
        left = self.leg(mirror=True)
        cmds.setAttr(left + "_end.translateY", -3.0)
        self.assertMirrored(left, "leg_00_R_GDE", [0, 1, 2])

    def test_a_right_chain_follows_the_joint_rolls_of_the_left_one(self):
        left = self.chain(name="tail", side="Left", count=5, mirror=True)
        cmds.setAttr(left + "_roll2.rotateX", 90.0)
        self.assertMirrored(left, "tail_00_R_GDE", [0, 1, 2, 3, 4])

    def test_the_follower_is_not_saved_and_comes_back_on_load(self):
        left = self.leg(mirror=True)
        data = self.save()
        self.assertEqual([entry["name"] for entry in data["guides"]], [left])
        self.assertTrue(data["guides"][0]["mirror"])
        cmds.delete("guides_00_M_GDE", left + "_solver", "leg_00_R_GDE_solver")
        self.assertEqual(cmds.loadRigGuides(file=self.path), [left])
        self.assertExists("leg_00_R_GDE_socket2")
        self.assertMirrored(left, "leg_00_R_GDE", [0, 1, 2])

    def test_the_skeleton_has_both_sides(self):
        left = self.leg(mirror=True)
        cmds.createRigSkeletonFromGuides(namespace="skel")
        l = self.world("skel:thigh_00_L_JNT")
        r = self.world("skel:thigh_00_R_JNT")
        self.assertClose(r, [-l[0], l[1], l[2]])
        self.assertClose(self.world("skel:foot_00_R_JNT")[1:], self.world("skel:foot_00_L_JNT")[1:])

    def test_mirror_off_bakes_the_follower_into_a_guide_of_its_own(self):
        left = self.leg(mirror=True)
        before = [self.joint_world("leg_00_R_GDE", j) for j in range(3)]
        self.assertEqual(cmds.setRigGuideMirror("leg_00_R_GDE", mirror=False), "leg_00_R_GDE")
        self.assertExists("leg_00_R_GDE_pole")
        self.assertFalse(cmds.getAttr(left + "_solver.mirror"))
        for j in range(3):
            self.assertClose(self.joint_world("leg_00_R_GDE", j), before[j])
        # The two sides are independent now.
        cmds.setAttr("leg_00_R_GDE_end.translateY", -3.0)
        self.assertNotEqual(self.joint_world("leg_00_R_GDE", 2)[13], before[2][13])
        self.assertEqual(sorted(self.guides()), ["leg_00_L_GDE", "leg_00_R_GDE"])
        self.assertEqual(sorted(entry["name"] for entry in self.save()["guides"]), ["leg_00_L_GDE", "leg_00_R_GDE"])

    def test_baking_the_follower_is_one_undo_step(self):
        left = self.leg(mirror=True)
        cmds.setRigGuideMirror(left, mirror=False)
        self.assertExists("leg_00_R_GDE_pole")
        cmds.undo()
        self.assertNotExists("leg_00_R_GDE_pole")
        self.assertTrue(cmds.getAttr(left + "_solver.mirror"))
        self.assertMirrored(left, "leg_00_R_GDE", [0, 1, 2])

    def test_typing_mirror_off_bakes_it_too(self):
        left = self.leg(mirror=True)
        cmds.setAttr(left + "_solver.mirror", False)
        cmds.flushIdleQueue()
        self.assertExists("leg_00_R_GDE_pole")
        self.assertFalse(cmds.getAttr(left + "_solver.mirror"))

    def test_mirror_on_makes_the_follower_and_undo_removes_it(self):
        left = self.leg()
        self.assertNotExists("leg_00_R_GDE_solver")
        self.assertEqual(cmds.setRigGuideMirror(left, mirror=True), "leg_00_R_GDE")
        self.assertMirrored(left, "leg_00_R_GDE", [0, 1, 2])
        cmds.undo()
        self.assertNotExists("leg_00_R_GDE_solver")
        self.assertFalse(cmds.getAttr(left + "_solver.mirror"))

    def test_mirror_is_refused_off_the_left_or_with_the_right_name_taken(self):
        spine = self.chain(name="spine", side="Center", count=3)
        self.assertMayaError(lambda: cmds.setRigGuideMirror(spine, mirror=True), "Left")
        self.leg(name="leg", side="Right")
        left = self.leg()
        self.assertMayaError(lambda: cmds.setRigGuideMirror(left, mirror=True), "Right side would take")

    def test_a_mirrored_guide_hangs_from_the_right_guide_of_its_parent(self):
        arm = self.chain(name="arm", count=4, mirror=True)
        hand = cmds.createRigGuide(kind="point", name="hand", side="Left", parent=arm + ".2", mirror=True)
        self.assertEqual(cmds.listRelatives(hand, parent=True), [arm + "_socket2"])
        self.assertEqual(cmds.listRelatives("hand_00_R_GDE", parent=True), ["arm_00_R_GDE_socket2"])
        self.assertMirrored(hand, "hand_00_R_GDE", [0])

    def test_a_right_guide_can_hang_from_a_follower(self):
        """A prop on the right leg only: its parent is the Right guide the file does not hold (found on the viking horn)."""
        left = self.leg(mirror=True)
        horn = cmds.createRigGuide(kind="point", name="horn", side="Right", parent="leg_00_R_GDE.1")
        self.assertEqual(cmds.listRelatives(horn, parent=True), ["leg_00_R_GDE_socket1"])
        listed = self.guides()
        self.assertEqual(sorted(listed), [horn, left])
        self.assertEqual(listed[horn]["parent"], ["leg_00_R_GDE", 1])
        self.assertEqual(listed[horn]["warnings"], [])

    def test_a_guide_under_a_follower_is_saved_and_loaded_and_built(self):
        left = self.leg(mirror=True)
        horn = cmds.createRigGuide(kind="point", name="horn", side="Right", parent="leg_00_R_GDE.1")
        data = self.save()
        self.assertEqual([entry["name"] for entry in data["guides"]], [horn, left])
        cmds.delete("guides_00_M_GDE", left + "_solver", "leg_00_R_GDE_solver", horn + "_solver")
        self.assertEqual(sorted(cmds.loadRigGuides(file=self.path)), [horn, left])
        self.assertEqual(cmds.listRelatives(horn, parent=True), ["leg_00_R_GDE_socket1"])
        cmds.createRigSkeletonFromGuides(namespace="skel")
        self.assertEqual(cmds.listRelatives("skel:horn_00_R_JNT", parent=True), ["skel:shin_00_R_JNT"])

    def test_mirror_under_a_left_guide_that_is_not_mirrored_is_refused(self):
        arm = self.chain(name="arm", count=4)
        self.assertMayaError(lambda: cmds.createRigGuide(kind="point", name="hand", side="Left", parent=arm + ".2", mirror=True), "parent")

    def test_resizing_a_mirrored_chain_resizes_the_follower(self):
        arm = self.chain(name="arm", count=4, mirror=True)
        hand = cmds.createRigGuide(kind="point", name="hand", side="Left", parent=arm + ".3", mirror=True)
        cmds.setRigGuideJointCount(arm, jointCount=6)
        self.assertExists("arm_00_R_GDE_socket5")
        self.assertMirrored(arm, "arm_00_R_GDE", [0, 1, 2, 3, 4, 5])
        cmds.setRigGuideJointCount(arm, jointCount=3)
        self.assertNotExists("arm_00_R_GDE_socket3")
        self.assertEqual(cmds.listRelatives("hand_00_R_GDE", parent=True), ["arm_00_R_GDE_socket2"])
        cmds.undo()
        self.assertExists("arm_00_R_GDE_socket5")
        # The hand hung from the last joint of four, which the six joints' last joint took over.
        self.assertEqual(cmds.listRelatives("hand_00_R_GDE", parent=True), ["arm_00_R_GDE_socket5"])

    def test_a_follower_has_no_pins_to_resize(self):
        arm = self.chain(name="arm", count=4, mirror=True)
        self.assertMayaError(lambda: cmds.setRigGuideJointCount("arm_00_R_GDE", jointCount=3), "follows")

    def test_baking_keeps_what_hangs_from_the_follower(self):
        arm = self.chain(name="arm", count=4, mirror=True)
        cmds.createRigGuide(kind="point", name="hand", side="Left", parent=arm + ".3", mirror=True)
        cmds.setRigGuideMirror(arm, mirror=False)
        self.assertExists("arm_00_R_GDE_pin1")
        self.assertEqual(cmds.listRelatives("hand_00_R_GDE", parent=True), ["arm_00_R_GDE_socket3"])
        # The Right hand still follows its Left hand.
        self.assertMirrored("hand_00_L_GDE", "hand_00_R_GDE", [0])


class DuplicateGuide(GuideTestCase):

    def test_the_copy_is_under_the_same_joint_with_the_next_free_index(self):
        spine = self.chain(name="spine", side="Center", count=3)
        arm = self.chain(name="arm", count=3, parent=spine + ".1")
        self.assertEqual(cmds.duplicateRigGuide(arm), ["arm_01_L_GDE"])
        self.assertEqual(cmds.listRelatives("arm_01_L_GDE", parent=True), [spine + "_socket1"])
        self.assertClose(self.joint_world("arm_01_L_GDE", 2), self.joint_world(arm, 2))
        # A move of the copy leaves the original.
        cmds.setAttr("arm_01_L_GDE_pin2.translateY", 4.0)
        self.assertNotEqual(self.joint_world("arm_01_L_GDE", 2)[12:15], self.joint_world(arm, 2)[12:15])

    def test_the_copy_brings_everything_under_it_and_a_name_can_be_given(self):
        arm = self.chain(name="arm", count=3)
        cmds.createRigGuide(kind="point", name="hand", side="Left", parent=arm + ".end")
        cmds.createRigGuide(kind="marker", name="grip", side="Left", parent="hand_00_L_GDE.0")
        self.assertEqual(cmds.duplicateRigGuide(arm, name="arm_04_L_GDE"), ["arm_04_L_GDE", "grip_01_L_GDE", "hand_01_L_GDE"])
        self.assertEqual(cmds.listRelatives("hand_01_L_GDE", parent=True), ["arm_04_L_GDE_socket2"])
        self.assertEqual(cmds.listRelatives("grip_01_L_GDE", parent=True), ["hand_01_L_GDE_socket0"])

    def test_a_mirrored_guide_is_copied_with_its_own_right_guide(self):
        leg = self.leg(mirror=True)
        self.assertEqual(cmds.duplicateRigGuide(leg), ["leg_01_L_GDE"])
        self.assertExists("leg_01_R_GDE_socket0")
        self.assertTrue(cmds.getAttr("leg_01_L_GDE_solver.mirror"))

    def test_a_follower_cannot_be_copied(self):
        self.leg(mirror=True)
        self.assertMayaError(lambda: cmds.duplicateRigGuide("leg_00_R_GDE"), "follows")

    def test_one_undo_takes_the_copy_back(self):
        arm = self.chain(name="arm", count=3)
        cmds.duplicateRigGuide(arm)
        cmds.undo()
        self.assertNotExists("arm_01_L_GDE")


class RenameGuide(GuideTestCase):

    def test_every_node_of_the_guide_takes_the_new_name_and_the_children_stay_under_it(self):
        arm = self.chain(name="arm", count=3)
        hand = cmds.createRigGuide(kind="point", name="hand", side="Left", parent=arm + ".end")
        self.assertEqual(cmds.renameRigGuide(arm, name="armB_00_L_GDE"), "armB_00_L_GDE")
        self.assertNotExists(arm)
        for node in ("armB_00_L_GDE", "armB_00_L_GDE_pin1", "armB_00_L_GDE_roll", "armB_00_L_GDE_socket2", "armB_00_L_GDE_solver",
                     "armB_00_L_GDE_draw", "armB_00_L_GDE_drawShape"):
            self.assertExists(node)
        self.assertEqual(cmds.listRelatives(hand, parent=True), ["armB_00_L_GDE_socket2"])
        guides = self.guides()
        self.assertEqual(sorted(guides), ["armB_00_L_GDE", "hand_00_L_GDE"])
        self.assertEqual(guides["hand_00_L_GDE"]["parent"], ["armB_00_L_GDE", "end"])
        self.assertEqual(self.save()["guides"][0]["name"], "armB_00_L_GDE")

    def test_a_mirrored_guide_renames_its_right_guide_too(self):
        leg = self.leg(mirror=True)
        cmds.renameRigGuide(leg, name="legB_00_L_GDE")
        for node in ("legB_00_R_GDE", "legB_00_R_GDE_solver", "legB_00_R_GDE_socket2", "legB_00_R_GDE_draw"):
            self.assertExists(node)
        self.assertNotExists("leg_00_R_GDE")
        self.assertTrue(cmds.getAttr("legB_00_L_GDE_solver.mirror"))
        self.assertEqual(sorted(self.guides()), ["legB_00_L_GDE"])

    def test_a_limb_renames_its_plane_frame(self):
        leg = self.leg()
        cmds.renameRigGuide(leg, name="legB_00_L_GDE")
        self.assertExists("legB_00_L_GDE_plane")
        self.assertNotExists(leg + "_plane")

    def test_a_bad_name_a_taken_name_or_a_follower_is_refused_and_nothing_changes(self):
        arm = self.chain(name="arm", count=3)
        self.chain(name="leg", count=3)
        self.leg(name="foot", mirror=True)
        self.assertMayaError(lambda: cmds.renameRigGuide(arm, name="arm"), "not a name in the form")
        self.assertMayaError(lambda: cmds.renameRigGuide(arm, name="arm_00_R_GDE"), "not a name in the form", "Left")
        self.assertMayaError(lambda: cmds.renameRigGuide(arm, name="leg_00_L_GDE"), "already exists")
        self.assertMayaError(lambda: cmds.renameRigGuide(arm, name=arm), "already named")
        self.assertMayaError(lambda: cmds.renameRigGuide("foot_00_R_GDE", name="boot_00_R_GDE"), "follows")
        self.assertMayaError(lambda: cmds.renameRigGuide("nothing_00_L_GDE", name="a_00_L_GDE"), "no guide named")
        self.assertExists(arm + "_solver")

    def test_one_undo_takes_the_names_back(self):
        arm = self.chain(name="arm", count=3)
        cmds.renameRigGuide(arm, name="armB_00_L_GDE")
        cmds.undo()
        self.assertExists(arm + "_solver")
        self.assertNotExists("armB_00_L_GDE")
        self.assertEqual(sorted(self.guides()), [arm])


class DeleteGuide(GuideTestCase):

    def test_a_guide_is_deleted_whole_and_the_others_stay(self):
        spine = cmds.createRigGuide(kind="chain", name="spine", side="Center", jointCount=3)
        arm = self.chain(name="arm", count=3, parent=spine + ".1")
        self.assertEqual(cmds.deleteRigGuide(arm), [arm])
        for node in (arm, arm + "_pin1", arm + "_socket0", arm + "_solver", arm + "_draw", arm + "_drawShape"):
            self.assertNotExists(node)
        self.assertEqual(sorted(self.guides()), [spine])
        self.assertFalse(self.guides()[spine]["warnings"])

    def test_the_guides_under_it_and_its_right_guide_go_with_it(self):
        leg = self.leg(mirror=True)
        cmds.createRigGuide(kind="marker", name="heel", side="Left", parent=leg + ".end")
        cmds.createRigGuide(kind="marker", name="heel", side="Right", parent="leg_00_R_GDE.end")
        deleted = cmds.deleteRigGuide(leg)
        self.assertEqual(sorted(deleted), sorted([leg, "leg_00_R_GDE", "heel_00_L_GDE", "heel_00_R_GDE"]))
        self.assertEqual(self.guides(), {})
        for node in ("leg_00_R_GDE_draw", "heel_00_L_GDE_draw", "heel_00_R_GDE_draw", "leg_00_R_GDE_solver"):
            self.assertNotExists(node)

    def test_a_right_guide_that_follows_cannot_be_deleted_alone(self):
        self.leg(mirror=True)
        self.assertMayaError(lambda: cmds.deleteRigGuide("leg_00_R_GDE"), "follows")
        self.assertMayaError(lambda: cmds.deleteRigGuide("nothing_00_L_GDE"), "no guide named")

    def test_deleting_the_pins_by_hand_leaves_nothing_and_the_name_is_free_again(self):
        first = self.chain(name="tail", count=3)
        cmds.delete(first)
        for node in (first + "_draw", first + "_drawShape", first + "_solver", first + "_socket0"):
            self.assertNotExists(node)
        self.assertMayaError(lambda: cmds.deleteRigGuide(first), "no guide named")
        self.assertEqual(self.chain(name="tail", count=3), first)

    def test_one_undo_brings_the_guide_back(self):
        arm = self.chain(name="arm", count=3)
        cmds.deleteRigGuide(arm)
        cmds.undo()
        self.assertExists(arm + "_solver")
        self.assertEqual(sorted(self.guides()), [arm])


class GuideEdits(GuideTestCase):

    def test_deleting_a_guide_leaves_the_others_and_the_scene_readable(self):
        cmds.createRigGuide(kind="chain", name="spine", side="Center", jointCount=3)
        arm = self.chain(name="arm", count=3, parent="spine_00_M_GDE.1")
        cmds.createRigGuide(kind="point", name="hand", side="Left", parent=arm + ".end")
        # The arm's pins, sockets and the hand under them go with it. Its solver, a node of its own, goes with them here.
        cmds.delete(arm, arm + "_solver")
        self.assertEqual(sorted(self.guides()), ["spine_00_M_GDE"])
        self.assertEqual(self.save()["guides"][0]["name"], "spine_00_M_GDE")
        self.assertFalse(self.guides()["spine_00_M_GDE"]["warnings"])

    def test_a_guides_children_solver_and_draw_node_go_with_its_pins(self):
        first = self.chain(name="tail", count=3)
        cmds.createRigGuide(kind="point", name="hand", side="Left", parent=first + ".end")
        cmds.delete(first)
        self.assertNotExists("hand_00_L_GDE")
        self.assertNotExists(first + "_solver")
        self.assertNotExists(first + "_draw")
        self.assertEqual(self.guides(), {})
        self.assertEqual(self.chain(name="tail", count=3), first)
        self.assertEqual(set(cmds.listConnections(first + "_drawShape", source=True, destination=False, type="rigGuide")), {first + "_solver"})

    def test_turning_planar_on_for_an_existing_chain_makes_it_bend_on_z_only(self):
        first = self.chain(count=4)
        cmds.setAttr(first + "_pin2.translateY", 4.0)
        cmds.setAttr(first + "_pin2.translateZ", 3.0)
        cmds.setAttr(first + "_solver.planar", True)
        # The joints are projected onto the plane the first joint makes, so no joint leaves it.
        normal = self.joint_world(first, 0)[8:11]
        for joint in range(4):
            point = self.joint_world(first, joint)[12:15]
            self.assertAlmostEqual(sum(a * b for a, b in zip(point, normal)), 0.0, delta=1e-3)
        data = self.save()
        self.assertTrue(data["guides"][0]["planar"])

    def test_turning_planar_off_for_a_planar_chain_is_reported_and_turning_it_back_on_recovers(self):
        # A planar chain has no joint roll pins and nothing makes them when the attribute is typed off, so the scene is
        # reported unreadable, naming the missing pins, until it is planar again. A chain made non-planar stays so.
        first = self.chain(count=3, planar=True)
        cmds.setAttr(first + "_solver.planar", False)
        self.assertMayaError(lambda: cmds.getRigGuides(), "roll0", "not connected to a pin transform")
        cmds.setAttr(first + "_solver.planar", True)
        self.assertEqual(self.guides()[first]["jointCount"], 3)
        self.assertTrue(self.save()["guides"][0]["planar"])


class GuidesFromSkeleton(GuideTestCase):
    """tools/guides_from_skeleton.py: reads a skeleton file's rest worlds and places guides' pins on them."""

    def write_skeleton(self):
        def joint(name, markup, parent, y, skin=True):
            matrix = [1.0, 0, 0, 0, 0, 1.0, 0, 0, 0, 0, 1.0, 0, 0.0, y, 0.0, 1.0]
            return {"name": name, "markup": markup, "parent": parent, "restLocal": matrix, "skin": skin}

        joints = [joint("pelvis_00_M_JNT", ["pelvis", "Center"], None, 100.0)]
        previous = ["pelvis", "Center"]
        for i in range(5):
            markup = ["spine%d" % i, "Center"]
            joints.append(joint("spine_%02d_M_JNT" % i, markup, previous, 10.0))
            previous = markup
        joints.append(joint("neck_00_M_JNT", ["neck", "Center"], previous, 10.0))
        joints.append(joint("head_00_M_JNT", ["head0", "Center"], ["neck", "Center"], 10.0))
        joints.append(joint("head_01_M_JNT", ["head1", "Center"], ["head0", "Center"], 20.0))
        path = os.path.join(config.WORK_DIR, "skeleton.json").replace("\\", "/")
        with open(path, "w", encoding="utf-8") as handle:
            json.dump({"joints": joints}, handle)
        return path

    def test_it_makes_the_guides_whose_joints_the_skeleton_has_and_skips_the_rest(self):
        import sys
        tools = os.path.join(config.REPO_DIR, "tools")
        if tools not in sys.path:
            sys.path.insert(0, tools)
        import guides_from_skeleton
        made = guides_from_skeleton.build(self.write_skeleton())
        self.assertEqual(made, ["pelvis_00_M_GDE", "spine_00_M_GDE", "neck_00_M_GDE", "head_00_M_GDE"])
        self.assertEqual(sorted(self.guides()), sorted(made))
        # The pins sit on the joints' rest positions: the spine's joints are at 110 to 150, the neck at 160, the head at 170.
        self.assertClose(self.world("spine_00_M_GDE_pin2"), [0.0, 130.0, 0.0])
        self.assertClose(self.joint_world("spine_00_M_GDE", 4)[12:15], [0.0, 150.0, 0.0])
        self.assertClose(self.world("neck_00_M_GDE"), [0.0, 160.0, 0.0])
        self.assertClose(self.world("head_00_M_GDE_pin1"), [0.0, 190.0, 0.0])
        self.assertEqual(cmds.listRelatives("spine_00_M_GDE", parent=True), ["pelvis_00_M_GDE_socket0"])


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
