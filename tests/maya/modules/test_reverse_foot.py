"""ReverseFoot (design/reverse-foot.md): contract tests with their inverse round trips, pose cases from fixtures/poses/reverse_foot,
and what only the foot does: its channels and their mirror modes, the foot control, the plugs and the ankle socket, the markers it
resolves, the loop check, the graph through the Limb's ikTarget, a foot at rest equal to the Limb alone, and the inverse (phase 5): the
gauge, the handle's space, and the match (setRigIkFkBlend): no pop in the ankle with a raised foot, and the toe held both ways. Then
ReverseFootToes (phase 4): the toe and toe tip joints, the toe FK control, the blend the foot takes from its limb (ikFkDriver), the
visibility it drives and the pivot sockets.

The foot is the core test foot (tests/core/FootSolveTests.cpp) at a tenth of its size on the limb_arm hand at (4, 4, 0): a core point
(x, y, z) is the world point (4 + x/10, 3.2 + y/10, 0.6 + z/10), except the toe pivot, which sits at the toe joint (4, 3.3, 1.8), 0.1
above the sole: the roll below the break and the ball channels turn about it, so those numbers are worked here from it, not scaled from
the core table. The toe tip joint is at the toe tip pivot (4, 3.2, 2.4). Both joints have the hand's rest rotation, Rz 90, because they
are its children in the fixture skeleton. The roll below the break turns about the toe pivot, so the hand keeps its rest distance (the
bone, 1.931321) to the planted toe. The pose cases hold the arithmetic in their descriptions, and every other expected number is worked
by hand in the test it is used in. Nothing here is recorded from the rig.

"The Limb" here is the arm the foot is on: a TwoBoneIk (arm_01_L_MOD) and an anchored Ribbon on it, which took the removed Limb
module's place with the same joints and names (design/limb-split.md)."""
import copy
import json
import math
import os
import tempfile

from maya import cmds

import modules.test_ribbon_anchored
import rigmodules.query
from rigtest import config, fixtures, jointclips
from rigtest.case import CapturedWarnings, RigTestCase, rig_controls, rig_name
from rigtest.cases import add_pose_cases
from rigtest.module_contract import ModuleContract, _compute_count


FOOT_MODULE = "foot_00_L_MOD"
LIMB = "arm_01_L_MOD"
HAND = "hand_00_L_JNT"
DUMMY = "dummy_00_L_JNT"
HANDLE = "armIK_00_L_CTRL"
TOE = "toe_00_L_JNT"
TOE_TIP = "toeTip_00_L_JNT"
TOE_FK = "toeFK_00_L_CTRL"
# name -> (rest in degrees, mirror mode): the 11 channels of design section 8, the animator's names.
CHANNELS = {
    "footRoll": (0.0, "copy"), "breakAngle": (30.0, "copy"), "heelRaise": (0.0, "copy"), "heelSwivel": (0.0, "negate"),
    "ballRaise": (0.0, "copy"), "ballSwivel": (0.0, "negate"), "ballRoll": (0.0, "negate"), "bank": (0.0, "negate"),
    "toeRaise": (0.0, "copy"), "toeSwivel": (0.0, "negate"), "toeTap": (0.0, "copy"),
}


def translation(node):
    return cmds.xform(rig_name(node), query=True, worldSpace=True, translation=True)


def world_matrix(node):
    return cmds.xform(rig_name(node), query=True, worldSpace=True, matrix=True)


class ReverseFootContract(modules.test_ribbon_anchored.AnchoredArmRoundTripRules, ModuleContract, RigTestCase):
    TEMPLATE = "reverse_foot"
    SKELETON = "reverse_foot"
    MARKERS = "reverse_foot"
    MODULE_TYPE = "reverseFootModule"
    JOINT_OWNERS = {"toe_00_L_JNT": FOOT_MODULE, "toeTip_00_L_JNT": FOOT_MODULE}   # the ankle is the Limb's
    MIRROR_TEMPLATE = "reverse_foot_mirror"
    MIRROR_SKELETON = "reverse_foot_mirror"
    MIRROR_MARKERS = "reverse_foot_mirror"

    def test_contract_builds_module(self):
        self._build()
        built = sorted(n.split(":")[-1] for n in cmds.ls(rig_name("*"), type=self.MODULE_TYPE) or [])
        self.assertEqual(built, [FOOT_MODULE])

    def test_contract_one_solve_fills_every_output(self):
        """Each output computes for what it reads (no output is solved for another). A channel changes the ankle socket by itself, and
        the controls' offsets and the toe only when the Limb's end moves in answer (they read the ankle plug), so pulling the ankle socket
        computes once. The handle moving changes the control and the ankle socket, so pulling both computes twice."""
        self._build()
        module = rig_name(FOOT_MODULE)
        cmds.evaluationManager(mode="off")
        cmds.getAttr(module + ".controlOPM[0]")
        cmds.getAttr(module + ".ankleSocketMatrix[0]")
        cmds.setAttr(rig_name(HANDLE + ".footRoll"), 7.0)
        cmds.dgtimer(on=True, reset=True)
        cmds.getAttr(module + ".ankleSocketMatrix[0]")
        cmds.dgtimer(off=True)
        self.assertEqual(_compute_count(module), 1, "a channel recomputes the ankle socket and nothing else")

        cmds.setAttr(rig_name(HANDLE + ".translateY"), 0.5)
        cmds.dgtimer(on=True, reset=True)
        cmds.getAttr(module + ".controlOPM[0]")
        cmds.getAttr(module + ".ankleSocketMatrix[0]")
        cmds.dgtimer(off=True)
        self.assertEqual(_compute_count(module), 2, "the handle moves the control and the ankle socket, one compute each")

    def _pose_channels(self, control):
        """The foot's handle is moved, not turned. The gauge (design/reverse-foot.md section 10) puts a handle's pitch and roll in
        footRoll and bank, and the handle takes only the heading, so a turned handle comes back with different channels and a toe the
        channels can't make exactly (about 6e-4 off for a quarter degree on each axis). A Layout's turn stays in the Layout, so the Layout
        is posed whole."""
        posed = super()._pose_channels(control)
        if rigmodules.query.get_control(control).usage == "armIK":
            for name in [n for n in posed if n.startswith("rotate")]:
                cmds.setAttr("%s.%s" % (control, name), 0.0)
                posed.pop(name)
        return posed

    def joints_cannot_give(self, control, channel):
        """The round trip poses every channel with the limb at blend 1. The arm's are test_ribbon_anchored's rules (its ribbon ik
        controls are not posed, its FK controls are hidden). The toe FK control is hidden too: the toe joint is the IK toe, and the inverse
        gives the FK control that matches it. Every foot channel comes back: footRoll, bank and toeTap from the joints (given channels that
        already make the turn are kept), the rest from the sidecar."""
        return control.split(":")[-1].startswith("toeFK") or super().joints_cannot_give(control, channel)


class ReverseFootPoses(RigTestCase):
    pass


add_pose_cases(ReverseFootPoses, "reverse_foot")


class ReverseFootDriverCatalog(RigTestCase):
    """The driver catalog (design/driver-catalog.md): one entry, the toe FK control. The toe and toe tip joints stay sockets only."""

    def _build(self):
        self.build_standard("reverse_foot", "reverse_foot", markers="reverse_foot")

    def _matrix(self, attribute):
        return cmds.getAttr("{}.{}".format(rig_name(FOOT_MODULE), attribute))

    def assertMatricesClose(self, actual, expected, places=4):
        self.assertEqual(len(actual), 16)
        for a, e in zip(actual, expected):
            self.assertAlmostEqual(a, e, places=places)

    def test_the_one_entry_is_named_for_the_toe_fk_control(self):
        self._build()
        module = rig_name(FOOT_MODULE)
        self.assertEqual(cmds.getAttr(module + ".driverName", size=True), 1)
        self.assertEqual(cmds.getAttr(module + ".driverName[0]"), "toeFK_00_L")

    def test_the_entry_is_the_toe_fk_controls_world_at_every_blend(self):
        self._build()
        cmds.setAttr(rig_name(TOE_FK) + ".rotateZ", 25)
        self.assertMatricesClose(self._matrix("driverWorld[0]"), world_matrix(TOE_FK))
        cmds.setAttr(rig_name(HANDLE + ".footRoll"), 20)
        self.assertMatricesClose(self._matrix("driverWorld[0]"), world_matrix(TOE_FK))

    def test_the_entrys_rest_is_the_toe_fk_controls_rest_world(self):
        self._build()
        rest = world_matrix(TOE_FK)
        cmds.setAttr(rig_name(TOE_FK) + ".rotateZ", 25)
        self.assertMatricesClose(self._matrix("driverRest[0]"), rest)


class ReverseFootBehaviour(RigTestCase):

    def _build(self):
        self.build_standard("reverse_foot", "reverse_foot", markers="reverse_foot")

    def test_the_limbs_ik_handle_hosts_the_eleven_channels_with_their_rests_and_mirror_modes(self):
        self._build()
        channels = {c.name: (c.rest, c.mirror) for c in rigmodules.query.get_control_channels(rig_name(HANDLE))}
        for name, expected in CHANNELS.items():
            self.assertIn(name, channels)
            self.assertAlmostEqual(channels[name][0], expected[0], places=4, msg=name)
            self.assertEqual(channels[name][1], expected[1], name)
        module = rig_name(FOOT_MODULE)
        for name in CHANNELS:
            self.assertSource(module + "." + name, rig_name(HANDLE + "." + name))

    def test_the_foot_has_no_control_of_its_own_but_the_toe_fk(self):
        self._build()
        self.assertFalse(cmds.objExists(rig_name("foot_00_L_CTRL")))
        self.assertTrue(cmds.objExists(rig_name(TOE_FK)))
        self.assertEqual([c for c in rig_controls() or [] if "foot" in c.split(":")[-1].lower().split("_")[0]], [])

    def test_the_handle_keeps_translating_and_the_foot_follows_it(self):
        self._build()
        cmds.setAttr(rig_name(HANDLE + ".translateY"), 1.0)
        # The handle's control frame is the hand's, turned 90 about Z, so its local Y is world -X.
        self.assertAlmostEqual(translation(HANDLE)[0], 3.0, places=4)
        cmds.setAttr(rig_name(HANDLE + ".footRoll"), 20)
        self.assertGreater(abs(translation(HAND)[1] - 4.0), 0.1, "the channels on the handle move the foot's ankle")

    def test_a_foot_whose_ik_plug_has_no_control_fails_the_build(self):
        data = copy.deepcopy(fixtures.load_template("reverse_foot"))
        data["rigModules"][1]["parentStructure"]["ik"] = "layout_00_M_MOD.start"
        with CapturedWarnings():
            with self.assertRaises(RuntimeError):
                self.build(data, self.make_skeleton("reverse_foot"), markers="reverse_foot")

    def test_a_roll_of_20_turns_the_hand_20_degrees_about_the_worlds_x(self):
        """The hand is turned 90 about Z at rest: its axes are (0, 1, 0), (-1, 0, 0), (0, 0, 1). The foot's roll turns them 20 about
        world X: y' = y cos - z sin, z' = y sin + z cos, so the rows become (0, c, s), (-1, 0, 0), (0, -s, c)."""
        self._build()
        cmds.setAttr(rig_name(HANDLE + ".footRoll"), 20)
        c, s = math.cos(math.radians(20)), math.sin(math.radians(20))
        expected = [0, c, s, 0, -1, 0, 0, 0, 0, -s, c, 0]
        for got, want in zip(world_matrix(HAND)[:12], expected):
            self.assertAlmostEqual(got, want, places=4)

    def test_the_dummy_hung_from_the_end_socket_rides_the_hand(self):
        self._build()
        cmds.setAttr(rig_name(HANDLE + ".footRoll"), 20)
        hand = translation(HAND)
        dummy = translation(DUMMY)
        for axis in range(3):
            self.assertAlmostEqual(dummy[axis], hand[axis], places=4)

    def test_the_ik_plug_comes_from_the_limbs_handle_sockets_and_the_ankle_plug_from_its_end_socket(self):
        self._build()
        module = rig_name(FOOT_MODULE)
        ik = cmds.listConnections(module + ".childPlugs[0].childPlugParentMatrix", source=True, destination=False, plugs=True)
        self.assertEqual([p.split(":")[-1].split("[")[0] for p in ik], [LIMB + ".handleSocketMatrix"])
        ankle = cmds.listConnections(module + ".anklePlugMatrix", source=True, destination=False, plugs=True)
        self.assertEqual([p.split(":")[-1].split("[")[0] for p in ankle], [LIMB + ".outputSocketMatrix"])
        self.assertTrue(cmds.getAttr(module + ".anklePlugConnected"))
        target = cmds.listConnections(rig_name(LIMB + ".ikTargetMatrix"), source=True, destination=False, plugs=True)
        self.assertEqual([p.split(":")[-1] for p in target], [FOOT_MODULE + ".ankleSocketMatrix[0]"])

    def test_the_foot_module_lists_its_plugs_and_its_socket(self):
        self._build()
        module = rig_name(FOOT_MODULE)
        self.assertEqual(cmds.getAttr(module + ".childPlugs[0].childPlugName"), "ik")
        self.assertEqual(json.loads(cmds.getAttr(module + ".socketNames[0]")), ["ankle"])
        self.assertEqual(cmds.getAttr(module + ".ikFkDriver"), LIMB)

    def test_the_markers_resolve_to_the_pivots_worked_by_hand(self):
        """The hand is the ankle at (4, 4, 0). The pivots are a tenth of the core foot's offsets from it, in the hand's own frame
        (Rz 90: local = (wy, -wx, wz)), so the world position of each is the hand plus its world offset."""
        self._build()
        listed = {tuple(m["markup"]): m["world"][12:15] for m in json.loads(cmds.getRigMarkers(rig_name("layout_00_M_MOD")))}
        expected = {
            ("Left", "heel"): (4, 3.2, -0.4), ("Left", "bankOut"): (4.4, 3.2, 1.6),
            ("Left", "bankIn"): (3.6, 3.2, 1.6), ("Left", "toeTip"): (4, 3.2, 2.4), ("Left", "toe"): (4, 3.3, 1.8),
        }
        for markup, position in expected.items():
            for got, want in zip(listed[markup], position):
                self.assertAlmostEqual(got, want, places=5, msg=str(markup))

    def test_rotated_pivot_markers_are_a_warning_because_only_their_positions_are_read(self):
        """The fixture's markers have an identity offset on the hand, which is turned Rz 90, so none is world aligned. The foot reads
        positions only (its axes come from heel to toe tip and world up), so the build warns once, naming every rotated marker."""
        with CapturedWarnings() as warnings:
            self._build()
        found = [m for m in warnings.messages if "not world aligned" in m]
        self.assertEqual(len(found), 1, warnings.messages)
        for role in ("heel", "bankOut", "bankIn", "toeTip", "toe"):
            self.assertIn("[Left, %s]" % role, found[0])

    def test_world_aligned_pivot_markers_build_without_the_warning(self):
        """The same markers with the offset rotation Rz -90 (rows (0, -1, 0), (1, 0, 0), (0, 0, 1)) undo the hand's Rz 90, so each marker is
        world aligned. The positions do not change: the offset's translation row is what places a marker."""
        data = fixtures.read_json(fixtures.markers_path("reverse_foot"))
        for marker in data["markers"]:
            marker["offsetLocal"][0:3] = [0, -1, 0]
            marker["offsetLocal"][4:7] = [1, 0, 0]
        path = os.path.join(config.WORK_DIR, "reverse_foot_world_aligned_markers.json")
        with open(path, "w", encoding="utf-8") as handle:
            json.dump(data, handle)
        joints = self.make_skeleton("reverse_foot")
        with CapturedWarnings() as warnings:
            cmds.createRigFromTemplate(*joints, template=fixtures.template_path("reverse_foot").replace("\\", "/"), asset=config.ASSET_ID,
                                       namespace=config.RIG_NAMESPACE, markers=path.replace("\\", "/"))
        self.assertFalse(warnings.contain("not world aligned"), warnings.messages)
        self.assertAlmostEqual(translation(TOE_FK)[2], 1.8, places=5)   # the toe FK control still sits at the toe marker

    def test_the_mirrored_right_foots_markers_resolve_through_the_turned_right_hand(self):
        """The right hand is Rx(180) Rz(90): local = (wy, wx, -wz). The right foot's pivots are the left's mirrored across X = 0."""
        self.build_standard("reverse_foot_mirror", "reverse_foot_mirror", markers="reverse_foot_mirror")
        listed = {tuple(m["markup"]): m["world"][12:15] for m in json.loads(cmds.getRigMarkers(rig_name("layout_00_M_MOD")))}
        expected = {
            ("Right", "heel"): (-4, 3.2, -0.4), ("Right", "bankOut"): (-4.4, 3.2, 1.6),
            ("Right", "bankIn"): (-3.6, 3.2, 1.6), ("Right", "toeTip"): (-4, 3.2, 2.4), ("Right", "toe"): (-4, 3.3, 1.8),
        }
        for markup, position in expected.items():
            for got, want in zip(listed[markup], position):
                self.assertAlmostEqual(got, want, places=5, msg=str(markup))

    def test_the_mirrored_foot_follows_the_other_sides_limb(self):
        self.build_standard("reverse_foot_mirror", "reverse_foot_mirror", markers="reverse_foot_mirror")
        driver = cmds.getAttr(rig_name("foot_00_R_MOD.ikFkDriver"))
        self.assertEqual(driver, "arm_00_R_MOD")

    def test_the_graph_has_no_cycle_in_either_evaluation_mode(self):
        """Limb to foot to Limb is acyclic at the plug level: the ik socket never reads ikTarget, and the foot's ankle socket never reads
        its ankle plug (the end socket, which follows the target). Maya reports a real cycle as a warning when it evaluates."""
        self._build()
        mode = cmds.evaluationManager(query=True, mode=True)[0]
        self.addCleanup(cmds.evaluationManager, mode=mode)
        for evaluation in ("off", "parallel"):
            with self.subTest(mode=evaluation):
                cmds.evaluationManager(mode=evaluation)
                with CapturedWarnings() as warnings:
                    cmds.setAttr(rig_name(HANDLE + ".footRoll"), 20 if evaluation == "off" else 25)
                    cmds.dgdirty(allPlugs=True)
                    hand = translation(HAND)
                    cmds.getAttr(rig_name(DUMMY + ".worldMatrix[0]"))
                self.assertFalse(warnings.contain("ycle"), warnings.messages)
                self.assertTrue(abs(hand[1] - 4.0) > 0.1, "the foot's roll moved the hand")

    def test_the_foot_claims_the_toe_joints_and_leaves_the_ankle_to_the_limb(self):
        """The foot's plan claims the toe and the toe tip (a joint two modules drive is an error) and only reads the ankle, which the
        Limb drives. Nothing drives the toe joints until stage 2."""
        self._build()
        hand_sources = cmds.listConnections(rig_name(HAND + ".offsetParentMatrix"), source=True, destination=False) or []
        self.assertEqual([s.split(":")[-1] for s in hand_sources], [LIMB])

    def test_undo_and_redo_rebuild_the_foot(self):
        self._build()
        cmds.undo()
        self.assertEqual(cmds.ls(type="reverseFootModule"), [])
        cmds.redo()
        self.assertTrue(cmds.objExists(rig_name(TOE_FK)))
        self.assertTrue(cmds.getAttr(rig_name(FOOT_MODULE + ".anklePlugConnected")))
        cmds.setAttr(rig_name(HANDLE + ".footRoll"), 20)
        self.assertWorldTranslation(rig_name(HAND), [4.0, 4.573421, 0.347967], 1e-4)   # about the toe pivot, as worked above


class ReverseFootMatchesTheArm(RigTestCase):
    """The pair stays checked (design/reverse-foot.md section 13): a Limb with a foot at rest gives the joints of the same Limb alone, so the foot
    adds nothing until a channel moves. The foot hangs from the handle, so the handle's poses carry it with the limb."""

    LIMB_AND_BINDS = ["upperArm_00_L_JNT", "lowerArm_00_L_JNT", "hand_00_L_JNT"] + ["bind%d_00_L_JNT" % i for i in range(1, 10)]
    POSES = [
        [(HANDLE, "translateY", 1.0)],
        [(HANDLE, "translateY", 2.0), (HANDLE, "rotateZ", 20.0)],
        [(HANDLE, "translateY", 4.0), ("armPole_00_L_CTRL", "translateX", 2.0)],
    ]

    def _worlds(self):
        return {joint: cmds.xform(rig_name(joint), query=True, worldSpace=True, matrix=True) for joint in self.LIMB_AND_BINDS}

    def test_a_foot_at_rest_leaves_the_limb_as_it_is_alone(self):
        results = {}
        for label, template, markers in (("alone", "ribbon_anchored_arm", None), ("foot", "reverse_foot", "reverse_foot")):
            cmds.file(new=True, force=True)
            self.build(template, self.make_skeleton("reverse_foot" if markers else "limb_arm"), markers=markers)
            for pose in self.POSES:
                for control, channel, value in pose:
                    cmds.setAttr("%s.%s" % (rig_name(control), channel), value)
                results.setdefault(label, []).append(self._worlds())
                for control, channel, value in pose:
                    default = cmds.attributeQuery(channel, node=rig_name(control), listDefault=True)[0]
                    cmds.setAttr("%s.%s" % (rig_name(control), channel), default)
        for index in range(len(self.POSES)):
            for joint in self.LIMB_AND_BINDS:
                for x, y in zip(results["alone"][index][joint], results["foot"][index][joint]):
                    self.assertAlmostEqual(x, y, places=5, msg="pose %d %s: the foot at rest changed the limb" % (index, joint))


class ReverseFootInverse(RigTestCase):
    """The foot from the joints (design/reverse-foot.md section 10): the author's gauge for footRoll and bank, the pre-pass
    that gives the Limb's handle the foot's motion, and the match that puts no pop in the ankle. Every expected value is the posed one:
    the ankle and toe come back exactly whatever the channels, so what is checked is which channels the inverse chose."""

    TEMPLATE = "reverse_foot"
    SKELETON = "reverse_foot"

    def _build(self):
        self.build_standard(self.TEMPLATE, self.SKELETON, markers="reverse_foot")

    def _build_and_pose(self, channels, handle=None):
        self._build()
        for name, value in channels.items():
            cmds.setAttr(rig_name(HANDLE + "." + name), value)
        for name, value in (handle or {}).items():
            cmds.setAttr(rig_name(HANDLE + "." + name), value)
        return jointclips.snapshot()

    def _restore(self, posed, sidecar_controls=None):
        """Zeroes the controls and restores them from the posed joints, with a sidecar holding sidecar_controls when given."""
        root = jointclips.rig_root()
        folder = tempfile.mkdtemp()
        cmds.zeroRigControls(root)
        rest_snapshot = jointclips.snapshot()
        clip = jointclips.write_json(os.path.join(folder, "clip.json"), jointclips.clip_data(rest_snapshot, [posed]))
        flags = {"jointPose": clip.replace("\\", "/")}
        if sidecar_controls is not None:
            sidecar = jointclips.write_json(os.path.join(folder, "sidecar.json"), {"formatVersion": 1, "controls": sidecar_controls})
            flags["sidecar"] = sidecar.replace("\\", "/")
        cmds.poseRigFromJointPose(root, **flags)

    def _assert_joints(self, posed):
        for joint, matrix in posed.items():
            after = jointclips.world(joint)
            self.assertTrue(after.isEquivalent(matrix, 1e-4), "%s is off after the restore\n  posed %s\n  after %s" % (joint, list(matrix), list(after)))

    def test_a_clip_without_a_sidecar_gives_footRoll_and_bank_and_the_handle(self):
        # A heel roll with a bank decomposes exactly (the bank turns the ankle before the heel), so the pose comes back as it was made.
        # The handle is only moved: its rest follows the hand, so a turn of it would have a pitch the gauge rightly puts in footRoll (the
        # heading's own case is footGaugePutsPitchInFootRollAndRollInBank in tests/core).
        posed = self._build_and_pose({"footRoll": -20.0, "bank": 8.0, "toeTap": 12.0}, {"translateY": 0.3, "translateZ": -0.2})
        self._restore(posed)
        self._assert_joints(posed)
        restored = {name: cmds.getAttr(rig_name(HANDLE + "." + name)) for name in ("footRoll", "bank", "toeTap")}
        for name, value in (("footRoll", -20.0), ("bank", 8.0), ("toeTap", 12.0)):
            self.assertAlmostEqual(restored[name], value, places=3, msg="%s: restored %s" % (name, restored))
        self.assertAlmostEqual(cmds.getAttr(rig_name(HANDLE + ".translateY")), 0.3, places=3)
        self.assertAlmostEqual(cmds.getAttr(rig_name(HANDLE + ".translateZ")), -0.2, places=3)

    def test_a_tilted_and_scaled_layout_stays_in_the_layout(self):
        # The author's choice (2026-11-25): footRoll and bank are read in the space the Limb's handle hangs in, so a Layout turned off the
        # ground and scaled gives back the foot's own channels, and the handle, which carries the Layout's scale in the scene, puts the
        # ankle and toe back exactly. The Layout has no joints, so the sidecar carries it, as in a real restore. The pre-pass runs after the
        # Layout is solved: in the old order it saw no Layout and put its tilt into footRoll and bank.
        layout = {"rotateX": 15.0, "rotateY": 30.0, "rotateZ": 10.0, "scaleX": 1.2, "scaleY": 1.2, "scaleZ": 1.2}
        self._build()
        for name, value in layout.items():
            cmds.setAttr(rig_name("layout_00_M_CTRL." + name), value)
        for name, value in (("footRoll", -20.0), ("bank", 8.0), ("toeTap", 12.0)):
            cmds.setAttr(rig_name(HANDLE + "." + name), value)
        cmds.setAttr(rig_name(HANDLE + ".translateY"), 0.3)
        posed = jointclips.snapshot()
        self._restore(posed, {"Center": {"layout_0": layout}})
        self._assert_joints(posed)
        for name, value in (("footRoll", -20.0), ("bank", 8.0), ("toeTap", 12.0)):
            self.assertAlmostEqual(cmds.getAttr(rig_name(HANDLE + "." + name)), value, places=3, msg=name)
        self.assertAlmostEqual(cmds.getAttr(rig_name(HANDLE + ".translateY")), 0.3, places=3)

    def test_a_sidecars_raise_is_not_counted_again_in_footRoll(self):
        # The author's gauge (2026-11-25): footRoll takes only the pitch the sidecar's channels miss, and the whole pose comes back.
        posed = self._build_and_pose({"footRoll": 25.0, "ballRaise": 10.0})
        self._restore(posed, {"Left": {"armIK": {"ballRaise": 10.0}}})
        self._assert_joints(posed)
        self.assertAlmostEqual(cmds.getAttr(rig_name(HANDLE + ".footRoll")), 25.0, places=3)
        self.assertAlmostEqual(cmds.getAttr(rig_name(HANDLE + ".ballRaise")), 10.0, places=3)

        # Without the sidecar the raise is folded into footRoll (35). That is past the break, so 5 of it turns the toe tip pivot instead
        # of the toe pivot: the ankle still lands exactly (the handle takes the difference), but the toe points a little differently, because
        # these channels can't make a ball raised past the break.
        self._restore(posed)
        hand = next(joint for joint in posed if joint.endswith(HAND))
        self.assertTrue(jointclips.world(hand).isEquivalent(posed[hand], 1e-4), "the ankle lands exactly")
        self.assertAlmostEqual(cmds.getAttr(rig_name(HANDLE + ".footRoll")), 35.0, places=3)
        self.assertAlmostEqual(cmds.getAttr(rig_name(HANDLE + ".ballRaise")), 0.0, places=3)

    def test_a_match_to_ik_with_a_raised_foot_puts_no_pop_in_the_ankle(self):
        # The open item of design/archive/limb.md section 8: the match places the handle so the foot's motion lands the ankle on the FK one.
        self._build_and_pose({"footRoll": 20.0, "bank": -6.0})
        limb = rig_name(LIMB)
        cmds.setRigIkFkBlend(limb, blend=0)
        cmds.setAttr(rig_name("upperArm_00_L_CTRL.rotateZ"), 15.0)
        before = jointclips.world(rig_name(HAND))
        cmds.setRigIkFkBlend(limb, blend=1)
        after = jointclips.world(rig_name(HAND))
        self.assertTrue(after.isEquivalent(before, 1e-4), "the ankle popped\n  FK %s\n  IK %s" % (list(before), list(after)))
        self.assertAlmostEqual(cmds.getAttr(rig_name(HANDLE + ".footRoll")), 20.0, places=4, msg="the match keeps the foot's channels")

    def _assert_toe_holds(self, before, message):
        for joint in (TOE, TOE_TIP, HAND):
            after = jointclips.world(rig_name(joint))
            self.assertTrue(after.isEquivalent(before[joint], 1e-4), "%s %s\n  before %s\n  after  %s" % (joint, message, list(before[joint]), list(after)))

    def _toe_worlds(self):
        return {joint: jointclips.world(rig_name(joint)) for joint in (TOE, TOE_TIP, HAND)}

    def test_a_match_to_fk_puts_the_toe_fk_control_on_the_toe(self):
        # The toe tapped and the foot rolled in IK: the match to FK writes the toe FK control, so the toe and toe tip hold.
        self._build_and_pose({"footRoll": -15.0, "bank": 5.0, "toeTap": 25.0})
        before = self._toe_worlds()
        with CapturedWarnings() as warnings:
            cmds.setRigIkFkBlend(rig_name(LIMB), blend=0)
        self._assert_toe_holds(before, "popped in the match to FK")
        self.assertEqual(warnings.messages, [])
        cmds.undo()
        self.assertAlmostEqual(cmds.getAttr(rig_name(TOE_FK + ".rotateX")), 0.0, places=6, msg="one undo takes the toe FK control back")
        self.assertAlmostEqual(cmds.getAttr(rig_name(TOE_FK + ".rotateY")), 0.0, places=6)
        self.assertAlmostEqual(cmds.getAttr(rig_name(TOE_FK + ".rotateZ")), 0.0, places=6)

    def test_a_match_to_ik_gives_toeTap_the_fk_toes_pitch(self):
        # Matched to FK, the FK toe holds a toeTap of 20. With toeTap zeroed while in FK (it moves nothing there), the match back to IK
        # solves it from the FK toe: 20 again, with the toe where it was.
        self._build_and_pose({"footRoll": 10.0, "toeTap": 20.0})
        limb = rig_name(LIMB)
        cmds.setRigIkFkBlend(limb, blend=0)
        cmds.setAttr(rig_name(HANDLE + ".toeTap"), 0.0)
        before = self._toe_worlds()
        with CapturedWarnings() as warnings:
            cmds.setRigIkFkBlend(limb, blend=1)
        self._assert_toe_holds(before, "popped in the match to IK")
        self.assertAlmostEqual(cmds.getAttr(rig_name(HANDLE + ".toeTap")), 20.0, places=3)
        self.assertAlmostEqual(cmds.getAttr(rig_name(HANDLE + ".footRoll")), 10.0, places=4, msg="the match keeps the other channels")
        self.assertEqual(warnings.messages, [])

    def test_a_match_to_ik_warns_when_the_fk_toe_is_turned_off_its_pitch(self):
        # A toe FK control turned on all three axes has a roll and a swivel that toeTap's pitch can't hold.
        self._build_and_pose({})
        limb = rig_name(LIMB)
        cmds.setRigIkFkBlend(limb, blend=0)
        for axis in "XYZ":
            cmds.setAttr(rig_name(TOE_FK + ".rotate" + axis), 15.0)
        with CapturedWarnings() as warnings:
            cmds.setRigIkFkBlend(limb, blend=1)
        self.assertTrue(warnings.contain("toeTap can't hold"), warnings.messages)


SETTINGS = "armSettings_00_L_CTRL"
TOE_REST = (4.0, 3.3, 1.8)
BONE = 1.9313208   # |toe - hand| at rest: |(0, -0.7, 1.8)|


class ReverseFootToes(RigTestCase):

    def _build(self):
        self.build_standard("reverse_foot", "reverse_foot", markers="reverse_foot")

    def world(self, node):
        return cmds.xform(rig_name(node), query=True, worldSpace=True, translation=True)

    def assertWorld(self, node, position, tolerance=1e-4):
        actual = self.world(node)
        self.assertTrue(all(abs(a - e) <= tolerance for a, e in zip(actual, position)), "%s: expected %s, got %s" % (node, position, actual))

    def test_the_toe_fk_socket_carries_its_controls_world(self):
        """`toeFk` (outputSocketMatrix element 8) is the toe FK control's world matrix, with the handle moved and the control turned."""
        self._build()
        cmds.setAttr(rig_name(HANDLE + ".translateX"), 1)
        cmds.setAttr(rig_name(TOE_FK + ".rotateX"), 20)
        socket = cmds.getAttr(rig_name(FOOT_MODULE) + ".outputSocketMatrix[8]")
        world = cmds.xform(rig_name(TOE_FK), query=True, worldSpace=True, matrix=True)
        for a, b in zip(socket, world):
            self.assertAlmostEqual(a, b, places=4)

    def test_the_ankle_plugs_dag_parent_places_the_toe_fk_control(self):
        """The ankle plug carries the toe FK control, so the template's dagParent places it: `"ankle": "arm_01_L_MOD.end"` puts it under
        the FK hand (the end socket carries the FK end control's transform). The ik plug has no control. The DAG is organization only (D1)."""
        self._build()
        parents = cmds.listRelatives(rig_name(TOE_FK), parent=True) or []
        self.assertEqual([p.split(":")[-1] for p in parents], ["hand_00_L_CTRL"])

    def test_a_leg_that_cannot_reach_carries_the_foot_with_the_hand_and_keeps_the_bone_length(self):
        """The handle goes 10 up (its local X is the world's Y) with the foot at rest: the toe pivot would be at (4, 13.3, 1.8), far beyond the
        arm's reach of 8. The hand stops short and the whole foot hangs from it: the toe stays one bone length from the hand (the bones only
        turn), and it is nowhere near where the pivot would have been."""
        self._build()
        cmds.setAttr(rig_name(HANDLE + ".translateX"), 10)
        hand = self.world(HAND)
        toe = self.world(TOE)
        self.assertAlmostEqual(math.sqrt(sum((t - h) ** 2 for t, h in zip(toe, hand))), BONE, places=4)
        wanted = (4.0, 13.3, 1.8)
        self.assertGreater(math.sqrt(sum((w - t) ** 2 for w, t in zip(wanted, toe))), 3 * BONE, "the pivot is far from the hand: the limb can't reach")

    def test_the_foot_reads_its_limbs_reach_through_connections_and_no_cycle(self):
        """Pass 2 connects the limb's lengths, soft and stretch and the parent matrices of its start plug to the foot, so the heel lift can read them."""
        self._build()
        foot = rig_name(FOOT_MODULE)
        limb = rig_name(LIMB).lstrip(":")   # listConnections names a plug without the leading colon rig_name gives
        for attribute in ("limbLengths", "soft", "stretch"):
            self.assertEqual(cmds.listConnections(foot + "." + attribute, source=True, destination=False, plugs=True),
                             [limb + "." + attribute], attribute)
        # The hip comes from the socket the limb's start plug hangs from, and not from the limb's controls or sockets, which the foot's own
        # result reaches (a cycle on a leg whose pole follows the foot).
        for attribute, limb_attribute in (("limbHipParent", "childPlugParentMatrix"), ("limbHipParentRest", "childPlugParentRest")):
            from_foot = cmds.listConnections(foot + "." + attribute, source=True, destination=False, plugs=True) or []
            self.assertEqual(from_foot, [limb + ".childPlugs[0]." + limb_attribute], attribute)

    def test_raising_the_hip_past_the_reach_lifts_the_heel_and_keeps_the_toe_planted(self):
        """The limb's start rises until the ankle target is out of reach, with the foot control where it was. The fixture has no hips to raise,
        so the test cuts the foot's two hip connections and sets the hips' motion on the foot itself: the parent socket moved up, its rest
        at the origin. The limb's reach is 8 (lengths 4 and 4) and the ankle target is at (4, 4, 0), so a rise of 3 changes nothing and a rise
        of 12 puts the hip 8.94 away (a rise of 11, 8.06 away, is inside the roll's 1% margin past the reach, so it lifts nothing): the foot rolls
        about the toe pivot (below the break) instead of sliding up unturned. With the same rise
        and the lift switched off (stretch 1) the hand ends lower, and the toe stays at its rest height with the lift on. The numbers are a
        regression pin from a probe of the built rig, not an independent calculation."""
        self._build()
        foot = rig_name(FOOT_MODULE)
        identity = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]
        cmds.disconnectAttr(cmds.listConnections(foot + ".limbHipParent", source=True, destination=False, plugs=True)[0], foot + ".limbHipParent")
        cmds.disconnectAttr(cmds.listConnections(foot + ".limbHipParentRest", source=True, destination=False, plugs=True)[0], foot + ".limbHipParentRest")
        cmds.setAttr(foot + ".limbHipParentRest", identity, type="matrix")

        def raise_hip(height):
            cmds.setAttr(foot + ".limbHipParent", identity[:12] + [0, height, 0, 1], type="matrix")

        raise_hip(0.0)
        rest_toe = self.world(TOE)
        rest_hand = self.world(HAND)
        raise_hip(3.0)
        self.assertAlmostEqual(self.world(HAND)[1], rest_hand[1], places=4, msg="within reach the foot does not roll")

        # The stretch attribute is connected from the limb, so the lift is switched off by cutting that too.
        raise_hip(12.0)
        lifted_toe = self.world(TOE)
        lifted_hand = self.world(HAND)
        cmds.disconnectAttr(cmds.listConnections(foot + ".stretch", source=True, destination=False, plugs=True)[0], foot + ".stretch")
        cmds.setAttr(foot + ".stretch", 1.0)
        plain_hand = self.world(HAND)
        self.assertAlmostEqual(lifted_toe[1], rest_toe[1], delta=0.05, msg="the toe stays on the ground as the heel lifts")
        self.assertGreater(lifted_hand[1], plain_hand[1] + 0.01, "the heel lifted, so the hand ends higher than without the lift")
        self.assertAlmostEqual(math.dist(lifted_hand, lifted_toe), BONE, places=3)

    def test_a_scaled_layout_lifts_the_heel_as_the_unscaled_one_does(self):
        """The limb's lengths are rest lengths, but the hip and the handle are world positions: a reach left unscaled reads the ankle of a
        layout scaled by 2 as out of reach and lifts the heel, folding the knee. The hip is raised past the reach as in the test above, once
        at scale 1 (by 12) and once with the whole rig doubled (hip parent scaled by 2 and raised by 24): the toe and the hand must end at
        twice the unscaled places."""
        self._build()
        foot = rig_name(FOOT_MODULE)
        identity = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]
        cmds.disconnectAttr(cmds.listConnections(foot + ".limbHipParent", source=True, destination=False, plugs=True)[0], foot + ".limbHipParent")
        cmds.disconnectAttr(cmds.listConnections(foot + ".limbHipParentRest", source=True, destination=False, plugs=True)[0], foot + ".limbHipParentRest")
        cmds.setAttr(foot + ".limbHipParentRest", identity, type="matrix")
        cmds.setAttr(foot + ".limbHipParent", identity[:12] + [0, 12.0, 0, 1], type="matrix")
        unscaled = {joint: self.world(joint) for joint in (HAND, TOE)}

        for axis in "XYZ":
            cmds.setAttr(rig_name("layout_00_M_CTRL.scale" + axis), 2.0)
        cmds.setAttr(foot + ".limbHipParent", [2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 2, 0, 0, 24.0, 0, 1], type="matrix")
        for joint, position in unscaled.items():
            self.assertWorld(joint, [2.0 * v for v in position], 1e-3)

    def test_the_blend_hides_the_controls_it_makes_useless(self):
        self._build()

        def visible(control):
            # `shown`, not visibility: visibility inherits through the DAG, and a control can be a DAG parent.
            return cmds.getAttr(rig_name(control + ".shown"))

        # The channels' control is the limb's handle, which the limb hides above blend 0. The foot hides only its toe FK control.
        self.assertEqual((visible(HANDLE), visible(TOE_FK)), (True, False))   # IK: the channels drive and the toe FK control hides
        cmds.setAttr(rig_name(SETTINGS + ".ikFkBlend"), 0.5)
        self.assertEqual((visible(HANDLE), visible(TOE_FK)), (True, True))
        cmds.setAttr(rig_name(SETTINGS + ".ikFkBlend"), 0)
        self.assertEqual((visible(HANDLE), visible(TOE_FK)), (False, True))   # FK: the foot's channels have nothing to move

    def test_the_foot_follows_the_limbs_blend_and_an_animator_cannot_key_it(self):
        self._build()
        module = rig_name(FOOT_MODULE)
        self.assertSource(module + ".ikFkBlend", rig_name(LIMB) + ".ikFkBlend")
        cmds.setAttr(rig_name(SETTINGS + ".ikFkBlend"), 0.25)
        self.assertAlmostEqual(cmds.getAttr(module + ".ikFkBlend"), 0.25)
        self.assertFalse(cmds.getAttr(module + ".ikFkBlend", keyable=True))
        self.assertFalse(cmds.getAttr(module + ".ikFkBlend", channelBox=True))
        self.assertNotIn("ikFkBlend", cmds.listAttr(rig_name(HANDLE), keyable=True))
        self.assertNotIn("ikFkBlend", cmds.listAttr(rig_name(TOE_FK), keyable=True))

    def test_the_mirrored_foot_follows_the_other_sides_limb(self):
        self.build_standard("reverse_foot_mirror", "reverse_foot_mirror", markers="reverse_foot_mirror")
        right = rig_name("foot_00_R_MOD")
        left = rig_name(FOOT_MODULE)
        self.assertEqual(cmds.getAttr(right + ".ikFkDriver"), "arm_00_R_MOD")   # the mirror template's limb is arm_00_L_MOD
        self.assertSource(right + ".ikFkBlend", rig_name("arm_00_R_MOD") + ".ikFkBlend")
        self.assertSource(left + ".ikFkBlend", rig_name("arm_00_L_MOD") + ".ikFkBlend")
        cmds.setAttr(rig_name("armSettings_00_R_CTRL.ikFkBlend"), 0.25)
        self.assertAlmostEqual(cmds.getAttr(right + ".ikFkBlend"), 0.25)
        self.assertAlmostEqual(cmds.getAttr(left + ".ikFkBlend"), 1.0, msg="the left foot keeps following the left limb")

    def test_the_toe_fk_control_turns_and_nothing_else(self):
        self._build()
        self.assertEqual(sorted(a for a in cmds.listAttr(rig_name(TOE_FK), keyable=True) if a != "visibility"), ["rotateX", "rotateY", "rotateZ"])
        markup = json.loads(cmds.getAttr(rig_name(TOE_FK + ".controlMarkup")))
        self.assertEqual((markup["side"], markup["usage"]), ("Left", "toeFK"))

    def test_a_numbered_toe_usage_puts_fk_before_the_number(self):
        """A toe joint marked ball_00 (the solomon asset's) gives the toe FK usage ballFK_00 and the control ballFK_00_L_CTRL. Before the fix
        it gave ball_00FK, which is not camelCase, and the build failed validation."""
        joints = self.make_skeleton("reverse_foot")
        index = [i for i, j in enumerate(joints) if j.endswith(TOE)][0]
        joints[index] = ":" + cmds.rename(joints[index], "skel:ball_00_L_JNT")
        cmds.rigJointMarkup(joints[index], edit=True, usage="ball_00")
        template = copy.deepcopy(fixtures.load_template("reverse_foot"))
        template["rigModules"][1]["moduleArgs"]["joints"][1] = ["Left", "ball_00"]
        self.build(template, joints, markers="reverse_foot")
        control = rig_name("ballFK_00_L_CTRL")
        self.assertTrue(cmds.objExists(control))
        markup = json.loads(cmds.getAttr(control + ".controlMarkup"))
        self.assertEqual((markup["side"], markup["usage"]), ("Left", "ballFK_00"))

    def test_the_pivots_and_the_toes_are_sockets_with_their_worlds(self):
        """The pivot sockets follow the chain order (heel, toeTip, bankOut, bankIn, toe). At a roll of 20 (break 30): the heel does not
        turn, so its socket stays at the heel marker (4, 3.2, -0.4). The toe pivot socket turns 20 about X at the toe pivot (4, 3.3, 1.8).
        The toe tip pivot is before the toe in the chain, so nothing turns it: it stays at (4, 3.2, 2.4), not turned. Past the break (roll 50)
        the toe tip turns 20 about its own position, which does not move it. The roles toe and toeTip are named toePivot and toeTipPivot,
        because toe and toeTip are the bind joints' sockets. There is no ball socket (the ball pivot was removed on 2026-11-25)."""
        self._build()
        cmds.setAttr(rig_name(HANDLE + ".footRoll"), 20)
        module = rig_name(FOOT_MODULE)
        names = [json.loads(cmds.getAttr("%s.socketNames[%d]" % (module, i)))[0] for i in range(9)]
        self.assertEqual(names, ["ankle", "toe", "toeTip", "heel", "toeTipPivot", "bankOut", "bankIn", "toePivot", "toeFk"])
        self.assertEqual(cmds.getAttr(module + ".socketNames", size=True), 9)

        def socket(index):
            matrix = cmds.getAttr("%s.outputSocketMatrix[%d]" % (module, index))
            return matrix[12:15], matrix

        def assertAt(index, expected):
            position, _ = socket(index)
            self.assertTrue(all(abs(a - e) < 1e-4 for a, e in zip(position, expected)), "socket %d: expected %s, got %s" % (index, expected, position))

        assertAt(3, (4.0, 3.2, -0.4))
        self.assertAlmostEqual(socket(3)[1][5], 1.0, places=4, msg="the heel socket is not turned")
        assertAt(7, TOE_REST)
        self.assertAlmostEqual(socket(7)[1][6], math.sin(math.radians(20)), places=4, msg="the toe pivot socket is turned 20 about X")
        assertAt(4, (4.0, 3.2, 2.4))
        self.assertAlmostEqual(socket(4)[1][5], 1.0, places=4, msg="the toe tip pivot socket is not turned below the break")
        cmds.setAttr(rig_name(HANDLE + ".footRoll"), 50)
        assertAt(4, (4.0, 3.2, 2.4))   # past the break the toe tip turns about itself and stays on the ground
        self.assertAlmostEqual(socket(4)[1][6], math.sin(math.radians(20)), places=4, msg="the toe tip pivot socket is turned 20 past the break")
        cmds.setAttr(rig_name(HANDLE + ".footRoll"), 20)
        # The toe and toe tip sockets are the joints' worlds.
        assertAt(1, self.world(TOE))
        assertAt(2, self.world(TOE_TIP))

    def test_the_toe_joints_are_the_foots_and_the_ankle_the_limbs(self):
        self._build()
        for joint in (TOE, TOE_TIP):
            self.assertOpmDrivenBy(rig_name(joint), FOOT_MODULE)
        self.assertOpmDrivenBy(rig_name(HAND), LIMB)

    def test_the_graph_stays_acyclic_with_the_toe_reading_the_end_socket(self):
        """The toe reads the Limb's end socket through the ankle plug, and the ankle socket that feeds the Limb never does: a cold evaluation
        in DG and in parallel mode gives the same toe."""
        self._build()
        for evaluation in ("off", "parallel"):
            cmds.evaluationManager(mode=evaluation)
            cmds.setAttr(rig_name(HANDLE + ".footRoll"), 20)
            cmds.dgdirty(allPlugs=True)
            self.assertWorld(HAND, (4.0, 4.573421, 0.347967))   # worked in the toe_tap_25_with_roll_20 pose case
            self.assertWorld(TOE, TOE_REST)
            cmds.setAttr(rig_name(HANDLE + ".footRoll"), 0)
