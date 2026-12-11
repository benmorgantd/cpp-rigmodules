"""The RBF pose solver (design/rbf-and-remap.md): the rigPoseSolver and rigFixup nodes a template's `poseSolvers` list
builds, and the pose commands.

Every test builds layout_rig with one solver, fkchainSolver_00_M_CON, driven by layout_00_M_MOD.end and correcting the plug
fkchain_02_L_MOD.start. The plug's fixup is named by joining the module base, the plug and "Fixup".
"""
import json
import os

from maya import cmds

from rigtest import config, fixtures
from rigtest.case import CapturedWarnings, RigTestCase, rig_name
from rigtest.jointclips import SolveTestCase, values_of

SOLVER = rig_name("fkchainSolver_00_M_CON")
FIXUP = rig_name("fkchainStartFixup_02_L_CON")
TARGET = "fkchain_02_L_MOD.start"
DRIVER = "layout_00_M_MOD.end"

SOLVER_ENTRY = {
    "name": "fkchainSolver_00_M_CON",
    "targets": [TARGET],
    "drivers": [{"source": DRIVER}],
}


# A driver the tests can move: fkchain_01_M_MOD's first control. The target's module is a child of it, so the solver reads what the
# plug's own parent does. A linear kernel makes a weight the plain ratio of the distance travelled to the distance to the pose.
MOVER_ID = "fkchain_01_M_MOD.start"
MOVER = "fkchain1_00_M_CTRL"
LIVE_ENTRY = dict(SOLVER_ENTRY, drivers=[{"source": MOVER_ID}], kernel="linear")
FLOAT_ENTRY = dict(SOLVER_ENTRY, mode="float", drivers=[{"source": MOVER + ".rotateZ"}], kernel="linear")
RAISE = {TARGET: {"translate": [0, 0.5, 0]}}


def solver_report(solver=SOLVER):
    return json.loads(cmds.getRigPoseSolver(solver))


class PoseSolverTestCase(RigTestCase):

    def build_with_solver(self, entry=None):
        template = fixtures.apply_edits(fixtures.load_template("layout_rig"),
                                        [{"set": "/poseSolvers", "value": [entry or SOLVER_ENTRY]}])
        joints = self.make_skeleton("layout_rig")
        self.build(template, joints, label="pose_solver")


class PoseSolverBuild(PoseSolverTestCase):

    def test_the_build_creates_one_solver_and_one_fixup_per_plug(self):
        self.build_with_solver()
        self.assertEqual([n.lstrip(":") for n in cmds.ls(SOLVER, type="rigPoseSolver")], [SOLVER.lstrip(":")])
        self.assertEqual([n.lstrip(":") for n in cmds.ls(FIXUP, type="rigFixup")], [FIXUP.lstrip(":")])
        self.assertEqual(len(cmds.ls(type="rigFixup")), 1)

    def test_the_report_names_the_drivers_targets_and_a_status_without_a_pose_file(self):
        self.build_with_solver()
        report = solver_report()
        self.assertEqual(report["drivers"], [DRIVER])
        self.assertEqual(report["targets"], [TARGET])
        self.assertEqual(report["mode"], "matrix")
        self.assertEqual(report["poses"]["poses"], [])

    def test_a_missing_pose_file_fails_the_build_with_nothing_built(self):
        entry = dict(SOLVER_ENTRY, poseFile="poses/nothing_here.rigposes.json")
        self.assertMayaError(lambda: self.build_with_solver(entry), "nothing_here.rigposes.json")
        self.assertNothingBuilt()


class PoseSolverCommands(PoseSolverTestCase):

    def setUp(self):
        super().setUp()
        self.build_with_solver()

    def test_setRigPose_adds_an_undefined_pose_and_removeRigPose_removes_it(self):
        self.assertEqual(cmds.setRigPose(SOLVER, pose="raised"), "raised")
        self.assertEqual([p["name"] for p in solver_report()["poses"]["poses"]], ["raised"])
        cmds.removeRigPose(SOLVER, pose="raised")
        self.assertEqual(solver_report()["poses"]["poses"], [])

    def test_a_duplicate_pose_name_is_refused(self):
        cmds.setRigPose(SOLVER, pose="raised")
        self.assertMayaError(lambda: cmds.setRigPose(SOLVER, pose="raised"), "already has a pose")

    def test_renameRigPose_renames_the_pose(self):
        cmds.setRigPose(SOLVER, pose="raised")
        cmds.renameRigPose(SOLVER, pose="raised", name="lifted")
        self.assertEqual([p["name"] for p in solver_report()["poses"]["poses"]], ["lifted"])

    def test_capturing_a_pose_while_the_drivers_are_at_rest_is_refused(self):
        fixups = json.dumps({TARGET: {"translate": [0, 0.5, 0]}})
        self.assertMayaError(lambda: cmds.setRigPose(SOLVER, pose="raised", capture=True, fixups=fixups), "is at rest")
        self.assertEqual(solver_report()["poses"]["poses"], [])

    def test_fixups_without_capture_is_refused(self):
        self.assertMayaError(lambda: cmds.setRigPose(SOLVER, pose="raised", fixups="{}"), "need -capture")

    def test_a_pose_file_round_trips_and_stamps_the_id_hash(self):
        cmds.setRigPose(SOLVER, pose="raised")
        path = os.path.join(config.WORK_DIR, "solver.rigposes.json").replace("\\", "/")
        cmds.saveRigSolverPoses(SOLVER, file=path)
        with open(path, encoding="utf-8") as handle:
            saved = json.load(handle)
        self.assertEqual(saved["version"], 1)
        self.assertTrue(saved["idHash"])

        cmds.removeRigPose(SOLVER, pose="raised")
        self.assertEqual(cmds.loadRigSolverPoses(SOLVER, file=path), "ok")
        self.assertEqual([p["name"] for p in solver_report()["poses"]["poses"]], ["raised"])

    def test_a_file_stamped_for_other_ids_loads_with_an_id_mismatch(self):
        path = os.path.join(config.WORK_DIR, "other.rigposes.json").replace("\\", "/")
        with open(path, "w", encoding="utf-8") as handle:
            json.dump({"version": 1, "idHash": "0000000000000000", "poses": [{"name": "sketch"}]}, handle)
        self.assertEqual(cmds.loadRigSolverPoses(SOLVER, file=path), "idMismatch")
        self.assertEqual([p["name"] for p in solver_report()["poses"]["poses"]], ["sketch"])

    def test_undo_restores_the_poses(self):
        cmds.setRigPose(SOLVER, pose="raised")
        cmds.undo()
        self.assertEqual(solver_report()["poses"]["poses"], [])
        cmds.redo()
        self.assertEqual(len(solver_report()["poses"]["poses"]), 1)


class PoseSolverChain(PoseSolverTestCase):

    def test_the_fixup_sits_between_the_plug_and_what_it_feeds(self):
        self.build_with_solver()
        sources = cmds.listConnections(FIXUP, source=True, destination=False, plugs=True) or []
        self.assertTrue(sources, "the fixup has no inputs")
        destinations = cmds.listConnections(FIXUP, source=False, destination=True) or []
        self.assertTrue(destinations, "the fixup feeds nothing")


def turn(degrees):
    cmds.setAttr(rig_name(MOVER + ".rotateZ"), degrees)


def capture(pose, fixups=None):
    return cmds.setRigPose(SOLVER, pose=pose, capture=True, fixups=json.dumps(fixups or RAISE))


def weights():
    # getAttr on an array of numbers gives a list with the whole array as one tuple in it, and [()] when it is empty.
    return [float(w) for part in (cmds.getAttr(SOLVER + ".weights") or []) for w in (part if isinstance(part, (tuple, list)) else (part,))]


def fixup_translation():
    return cmds.getAttr(SOLVER + ".fixupMatrices[0]")[12:15]


class PoseSolverLive(PoseSolverTestCase):
    """The live evaluation, with weights worked out by hand. A linear kernel with the rest as the only other sample gives a
    weight of (distance from rest) / (distance of the pose from rest): 0 at rest, 1 at the pose and 0.5 halfway."""

    def setUp(self):
        super().setUp()
        self.build_with_solver(LIVE_ENTRY)
        turn(90)
        capture("raised")

    def test_the_weight_is_0_at_rest_1_at_the_pose_and_half_way_between(self):
        turn(0)
        self.assertAlmostEqual(weights()[0], 0.0, places=4)
        turn(90)
        self.assertAlmostEqual(weights()[0], 1.0, places=4)
        turn(45)
        self.assertAlmostEqual(weights()[0], 0.5, delta=0.06)

    def test_the_fixup_is_the_identity_at_rest_and_the_authored_value_at_the_pose(self):
        turn(0)
        for got in fixup_translation():
            self.assertAlmostEqual(got, 0.0, places=5)
        turn(90)
        for got, wanted in zip(fixup_translation(), (0.0, 0.5, 0.0)):
            self.assertAlmostEqual(got, wanted, places=4)

    def test_the_fixup_node_moves_what_it_feeds_by_the_authored_length(self):
        out = FIXUP + ".outParentMatrix"
        turn(0)
        at_rest = cmds.getAttr(out)
        turn(90)
        posed = cmds.getAttr(out)
        offset = [a - b for a, b in zip(posed[12:15], at_rest[12:15])]
        self.assertAlmostEqual(sum(v * v for v in offset) ** 0.5, 0.5, places=3)

    def test_adding_a_pose_while_live_re_solves_with_one_more_weight(self):
        self.assertEqual(len(weights()), 1)
        turn(-90)
        capture("lowered", {TARGET: {"translate": [0, -0.5, 0]}})
        self.assertEqual(len(weights()), 2)
        turn(-90)
        self.assertAlmostEqual(weights()[1], 1.0, places=4)
        self.assertAlmostEqual(weights()[0], 0.0, places=4)
        turn(90)
        self.assertAlmostEqual(weights()[0], 1.0, places=4)
        self.assertAlmostEqual(weights()[1], 0.0, places=4)

    def test_removing_a_pose_while_live_returns_the_fixup_to_the_identity(self):
        cmds.removeRigPose(SOLVER, pose="raised")
        turn(90)
        self.assertEqual(weights(), [])
        for got in fixup_translation():
            self.assertAlmostEqual(got, 0.0, places=5)


class PoseSolverFloatMode(PoseSolverTestCase):
    """A float solver reads a control channel as a plain number."""

    def test_the_weight_follows_the_channel(self):
        self.build_with_solver(FLOAT_ENTRY)
        turn(30)
        capture("raised")
        turn(0)
        self.assertAlmostEqual(weights()[0], 0.0, places=4)
        turn(15)
        self.assertAlmostEqual(weights()[0], 0.5, places=3)
        turn(30)
        self.assertAlmostEqual(weights()[0], 1.0, places=4)
        for got, wanted in zip(fixup_translation(), (0.0, 0.5, 0.0)):
            self.assertAlmostEqual(got, wanted, places=4)


class PoseSolverCycle(PoseSolverTestCase):

    def test_a_driver_that_depends_on_the_corrected_plug_is_refused_and_builds_nothing(self):
        # aim_01_R_MOD sits under fkchain_01_M_MOD.start, so correcting that plug from the aim's socket would loop through the solver.
        # The module graph check in validation refuses it before createFixup's own check (a second guard) is reached.
        entry = {"name": "loopSolver_00_M_CON", "targets": ["fkchain_01_M_MOD.start"], "drivers": [{"source": "aim_01_R_MOD.aim"}]}
        self.assertMayaError(lambda: self.build_with_solver(entry), "cycle through")
        self.assertNothingBuilt()


class PoseSolverInverse(SolveTestCase):
    """The inverse runs the fixup forward: the joints a fixup corrected come back from the driver's control alone, and the
    corrected control is not asked to absorb the correction."""

    def build_posed(self, entry):
        template = fixtures.apply_edits(fixtures.load_template("layout_rig"), [{"set": "/poseSolvers", "value": [entry]}])
        self.build(template, self.make_skeleton("layout_rig"), label="pose_solver_inverse")
        turn(90)
        capture("raised")
        turn(0)

    def test_a_matrix_driver_reproduces_the_corrected_joints_without_moving_the_corrected_control(self):
        self.build_posed(LIVE_ENTRY)
        _rest, posed_joints, controls = self.round_trip({MOVER + ".rotateZ": 90})
        self.assertJointsAt(posed_joints, tolerance=1e-3)
        corrected = [c for c in controls if "fkchain4" in c]
        self.assertTrue(corrected)
        for control in corrected:
            self.assertAlmostEqual(values_of(control).get("translateY", 0.0), 0.0, places=3)

    def test_the_inverse_reproduces_a_fixup_that_moves_the_corrected_joints_by_exactly_the_authored_length(self):
        # Worked by hand: RAISE translates the plug's frame by 0.5, and a rigid move of a frame moves every joint under it by 0.5
        # whatever the frame's orientation. So the posed joints sit 0.5 from where they sit with the pose removed (the solver then
        # outputs the identity), and the joints outside the corrected plug do not move. The inverse must land on the posed joints.
        self.build_posed(LIVE_ENTRY)
        _rest, posed_joints, _controls = self.round_trip({MOVER + ".rotateZ": 90})
        self.assertJointsAt(posed_joints, tolerance=1e-3)
        cmds.removeRigPose(SOLVER, pose="raised")
        shifts = []
        for joint, matrix in posed_joints.items():
            now = cmds.xform(joint, query=True, worldSpace=True, translation=True)
            shifts.append(sum((now[i] - matrix[12 + i]) ** 2 for i in range(3)) ** 0.5)
        self.assertAlmostEqual(max(shifts), 0.5, places=3)
        for shift in shifts:
            self.assertTrue(abs(shift) < 1e-3 or abs(shift - 0.5) < 1e-3, shift)

    def test_a_float_solver_warns_that_the_pose_may_not_be_reproduced(self):
        self.build_posed(FLOAT_ENTRY)
        with CapturedWarnings() as warnings:
            self.round_trip({MOVER + ".rotateZ": 90})
        self.assertTrue(warnings.contain("is driven by control channels"), warnings.messages)


class PoseSolverMirror(RigTestCase):
    """"mirror": true builds the solver for the other side and reflects the shared pose file across X on read: a translate loses
    the sign of x, and a rotate (XYZ degrees) loses the sign of y and z. The pose file is fixtures/solver_poses/pose_solver_mirror.
    The L solver's file holds one pose, shrug, with the L clavicle rotated [0, 10, 45] and the L arm's plug corrected by
    translate [0.5, 0.25, 0.125] and rotate [0, 10, 20]."""

    LEFT = rig_name("armPose_00_L_CON")
    RIGHT = rig_name("armPose_00_R_CON")

    def setUp(self):
        super().setUp()
        template = fixtures.load_template("pose_solver_mirror")
        template["poseSolvers"][0]["poseFile"] = os.path.join(
            config.FIXTURES_DIR, "solver_poses", "pose_solver_mirror.rigposes.json").replace("\\", "/")
        self.build(template, self.make_skeleton("mirror_arms"), label="pose_solver_mirror")

    def shrug(self, solver):
        poses = solver_report(solver)["poses"]["poses"]
        self.assertEqual([p["name"] for p in poses], ["shrug"])
        return poses[0]

    def test_the_mirror_builds_a_solver_and_a_fixup_for_the_other_side(self):
        self.assertEqual(len(cmds.ls(type="rigPoseSolver")), 2)
        self.assertEqual(len(cmds.ls(type="rigFixup")), 2)
        self.assertTrue(cmds.ls(rig_name("armStartFixup_00_L_CON"), type="rigFixup"))
        self.assertTrue(cmds.ls(rig_name("armStartFixup_00_R_CON"), type="rigFixup"))
        right = solver_report(self.RIGHT)
        self.assertEqual(right["drivers"], ["clavicle_00_R_MOD.end"])
        self.assertEqual(right["targets"], ["arm_00_R_MOD.start"])

    def test_the_left_solver_reads_the_file_as_written(self):
        pose = self.shrug(self.LEFT)
        self.assertEqual(pose["drivers"]["clavicle_00_L_MOD.end"]["rotate"], [0, 10, 45])
        fixup = pose["fixups"]["arm_00_L_MOD.start"]
        self.assertEqual(fixup["translate"], [0.5, 0.25, 0.125])
        self.assertEqual(fixup["rotate"], [0, 10, 20])

    def test_the_right_solver_reads_it_reflected_across_x(self):
        pose = self.shrug(self.RIGHT)
        self.assertEqual(pose["drivers"]["clavicle_00_R_MOD.end"]["rotate"], [0, -10, -45])
        fixup = pose["fixups"]["arm_00_R_MOD.start"]
        self.assertEqual(fixup["translate"], [-0.5, 0.25, 0.125])
        self.assertEqual(fixup["rotate"], [0, -10, -20])


class PoseSolverMirrorLive(RigTestCase):
    """A pose authored on the left, mirrored to the right with mirrorRigSolverPose, fires on the right side's own motion. Which way
    the right clavicle turns for the mirror of a left turn depends on the rig's mirror setup, so the test finds the turn that
    reaches the pose and checks that exactly one of the two does, with the fixup reflected."""

    LEFT = rig_name("armPose_00_L_CON")
    RIGHT = rig_name("armPose_00_R_CON")
    LEFT_CLAVICLE = rig_name("clavicle_00_L_CTRL")
    RIGHT_CLAVICLE = rig_name("clavicle_00_R_CTRL")

    def setUp(self):
        super().setUp()
        template = fixtures.load_template("pose_solver_mirror")   # no pose file: both solvers start empty
        self.build(template, self.make_skeleton("mirror_arms"), label="pose_solver_mirror_live")
        cmds.setAttr(self.LEFT_CLAVICLE + ".rotateZ", 30)
        fixups = {"arm_00_L_MOD.start": {"translate": [0.5, 0.25, 0.125]}}
        cmds.setRigPose(self.LEFT, pose="up", capture=True, fixups=json.dumps(fixups))
        # A second pose the other way: with one pose and the rest a linear kernel only sees the distance, so +30 and -30 would
        # both read as the pose.
        cmds.setAttr(self.LEFT_CLAVICLE + ".rotateZ", -30)
        cmds.setRigPose(self.LEFT, pose="down", capture=True, fixups=json.dumps({"arm_00_L_MOD.start": {"translate": [0, 0, 0.3]}}))
        cmds.setAttr(self.LEFT_CLAVICLE + ".rotateZ", 0)
        for pose in ("up", "down"):
            self.assertEqual(cmds.mirrorRigSolverPose(self.LEFT, pose=pose, toSolver=self.RIGHT), pose)

    def right_state(self, degrees):
        """The weights of (up, down) and the fixup translation with the right clavicle turned."""
        cmds.setAttr(self.RIGHT_CLAVICLE + ".rotateZ", degrees)
        flat = [float(w) for part in cmds.getAttr(self.RIGHT + ".weights") for w in (part if isinstance(part, (tuple, list)) else (part,))]
        return flat, cmds.getAttr(self.RIGHT + ".fixupMatrices[0]")[12:15]

    def test_one_right_turn_reaches_the_mirrored_up_pose_with_the_fixup_reflected(self):
        hits = []
        for degrees in (30, -30):
            weights_now, translation = self.right_state(degrees)
            if abs(weights_now[0] - 1.0) < 1e-3 and abs(weights_now[1]) < 1e-3:
                hits.append((degrees, translation))
        self.assertEqual(len(hits), 1, hits)
        for got, wanted in zip(hits[0][1], (-0.5, 0.25, 0.125)):
            self.assertAlmostEqual(got, wanted, places=3)

    def test_the_right_solver_is_at_rest_at_rest(self):
        weights_now, translation = self.right_state(0)
        self.assertEqual([round(w, 4) for w in weights_now], [0.0, 0.0])
        for got in translation:
            self.assertAlmostEqual(got, 0.0, places=5)


class PoseSolverFloatMirror(RigTestCase):
    """A float pose mirrors by each channel's category: a mirrorCopy channel keeps its value and a mirrorNegate channel changes sign."""

    LEFT = rig_name("armFloat_00_L_CON")
    RIGHT = rig_name("armFloat_00_R_CON")

    def setUp(self):
        super().setUp()
        self.build(fixtures.load_template("mirror_arms"), self.make_skeleton("mirror_arms"), label="pose_solver_float_mirror")
        for side in "LR":
            control = rig_name("clavicle_00_%s_CTRL" % side)
            cmds.addAttr(control, longName="lean", keyable=True, attributeType="double", category="mirrorNegate")
            cmds.addAttr(control, longName="curl", keyable=True, attributeType="double", category="mirrorCopy")
        solvers = [{"name": "armFloat_00_%s_CON" % side, "mode": "float", "targets": ["arm_00_%s_MOD.start" % side],
                    "drivers": [{"source": "clavicle_00_%s_CTRL.lean" % side}, {"source": "clavicle_00_%s_CTRL.curl" % side}]}
                   for side in "LR"]
        cmds.createRigPoseSolvers(solvers=json.dumps(solvers), namespace=config.RIG_NAMESPACE)

    def test_the_mirrored_pose_negates_the_negate_channel_and_copies_the_copy_channel(self):
        control = rig_name("clavicle_00_L_CTRL")
        cmds.setAttr(control + ".lean", 0.5)
        cmds.setAttr(control + ".curl", 2.0)
        fixups = {"arm_00_L_MOD.start": {"translate": [0.5, 0, 0]}}
        cmds.setRigPose(self.LEFT, pose="grip", capture=True, fixups=json.dumps(fixups))
        cmds.mirrorRigSolverPose(self.LEFT, pose="grip", toSolver=self.RIGHT)
        pose = solver_report(self.RIGHT)["poses"]["poses"][0]
        self.assertAlmostEqual(pose["drivers"]["clavicle_00_R_CTRL.lean"], -0.5, places=5)
        self.assertAlmostEqual(pose["drivers"]["clavicle_00_R_CTRL.curl"], 2.0, places=5)
        self.assertAlmostEqual(pose["fixups"]["arm_00_R_MOD.start"]["translate"][0], -0.5, places=5)


class PoseSolverCommandCycle(RigTestCase):
    """createFixup's own guard, reached through the command on a rig already in the scene."""

    def test_a_driver_that_depends_on_the_corrected_plug_is_refused_and_leaves_nothing(self):
        self.build(fixtures.load_template("layout_rig"), self.make_skeleton("layout_rig"), label="pose_solver_cycle")
        solvers = [{"name": "loopSolver_00_M_CON", "targets": ["fkchain_01_M_MOD.start"], "drivers": [{"source": "aim_01_R_MOD.aim"}]}]
        self.assertMayaError(lambda: cmds.createRigPoseSolvers(solvers=json.dumps(solvers), namespace=config.RIG_NAMESPACE), "cycle")
        self.assertEqual(cmds.ls(type="rigPoseSolver"), [])
        self.assertEqual(cmds.ls(type="rigFixup"), [])


class CreateRigPoseSolversOutsideARig(RigTestCase):

    def test_the_command_is_registered(self):
        for name in ("createRigPoseSolvers", "saveRigSolverPoses", "loadRigSolverPoses", "mirrorRigSolverPose",
                     "showRigPoseSolvers", "hideRigPoseSolvers"):
            self.assertTrue(hasattr(cmds, name), name)


def display_nodes(node_type, marker):
    return [n for n in cmds.ls(type=node_type) if cmds.attributeQuery(marker, node=n, exists=True)]


def ghosts():
    return display_nodes("rigControlNode", "rigPoseGhost")


def draws():
    return display_nodes("rigDraw", "rigPoseDraw")


class PoseSolverGhosts(PoseSolverTestCase):
    """The authoring display (design/rbf-and-remap.md section 8): a ghost per target that the animator moves, read by a capture."""

    def setUp(self):
        super().setUp()
        self.build_with_solver(LIVE_ENTRY)
        turn(90)
        cmds.setRigPose(SOLVER, pose="raised")

    def show(self):
        return cmds.showRigPoseSolvers(namespace=config.RIG_NAMESPACE)

    def test_show_makes_one_ghost_per_target_and_hide_deletes_them_and_undo_brings_them_back(self):
        self.assertEqual(ghosts(), [])
        self.show()
        self.assertEqual(len(ghosts()), 1)
        cmds.hideRigPoseSolvers(namespace=config.RIG_NAMESPACE)
        self.assertEqual(ghosts(), [])
        self.assertEqual(cmds.ls(type="multMatrix"), [])
        cmds.undo()
        self.assertEqual(len(ghosts()), 1)

    def test_undo_of_show_removes_the_display_and_redo_makes_it_again(self):
        capture("raised")
        self.show()
        self.assertEqual((len(ghosts()), len(draws())), (1, 1))
        cmds.undo()
        self.assertEqual((ghosts(), draws()), ([], []))
        cmds.redo()
        self.assertEqual((len(ghosts()), len(draws())), (1, 1))

    def test_showing_twice_keeps_the_ghost_where_it_was_left(self):
        self.show()
        cmds.setAttr(ghosts()[0] + ".translateY", 0.3)
        self.show()
        self.assertEqual(len(ghosts()), 1)
        self.assertAlmostEqual(cmds.getAttr(ghosts()[0] + ".translateY"), 0.3, places=5)

    def test_the_ghost_sits_on_the_target_frame_and_follows_the_live_fixup(self):
        capture("raised")
        self.show()
        turn(0)
        rest = cmds.xform(ghosts()[0], query=True, worldSpace=True, translation=True)
        turn(90)
        posed = cmds.xform(ghosts()[0], query=True, worldSpace=True, translation=True)
        # At the pose the fixup moves the frame by RAISE's 0.5 in the control's Y, and the arm's own turn moves it too: the
        # ghost is not where it was at rest.
        self.assertGreater(sum((a - b) ** 2 for a, b in zip(rest, posed)) ** 0.5, 0.1)

    def test_a_capture_reads_the_ghost_offset_and_puts_the_ghost_back(self):
        self.show()
        cmds.setAttr(ghosts()[0] + ".translateY", 0.5)
        cmds.setRigPose(SOLVER, pose="raised", capture=True)
        for got, wanted in zip(fixup_translation(), (0.0, 0.5, 0.0)):
            self.assertAlmostEqual(got, wanted, places=4)
        self.assertAlmostEqual(cmds.getAttr(ghosts()[0] + ".translateY"), 0.0, places=6)
        turn(0)
        for got in fixup_translation():
            self.assertAlmostEqual(got, 0.0, places=5)

    def test_a_capture_leaves_the_ghost_where_it_was_dragged_in_the_world_and_zeroes_only_its_offset(self):
        # The pose is at full weight, so the fixup now carries the dragged offset and the ghost's frame moved to it: the offset is
        # zero again but the ghost has not visibly jumped back.
        self.show()
        cmds.setAttr(ghosts()[0] + ".translateY", 0.5)
        dragged = cmds.xform(ghosts()[0], query=True, worldSpace=True, translation=True)
        cmds.setRigPose(SOLVER, pose="raised", capture=True)
        for channel in ("translateX", "translateY", "translateZ", "rotateX", "rotateY", "rotateZ"):
            self.assertAlmostEqual(cmds.getAttr(ghosts()[0] + "." + channel), 0.0, places=6)
        after = cmds.xform(ghosts()[0], query=True, worldSpace=True, translation=True)
        for got, wanted in zip(after, dragged):
            self.assertAlmostEqual(got, wanted, places=4)

    def test_a_second_capture_moves_from_the_live_fixup_not_from_the_rest(self):
        self.show()
        cmds.setAttr(ghosts()[0] + ".translateY", 0.5)
        cmds.setRigPose(SOLVER, pose="raised", capture=True)
        cmds.setAttr(ghosts()[0] + ".translateY", 0.25)
        cmds.setRigPose(SOLVER, pose="raised", capture=True)
        for got, wanted in zip(fixup_translation(), (0.0, 0.75, 0.0)):
            self.assertAlmostEqual(got, wanted, places=4)

    def test_a_capture_with_the_ghost_unmoved_leaves_the_fixup_alone(self):
        capture("raised")
        self.show()
        cmds.setRigPose(SOLVER, pose="raised", capture=True)
        for got, wanted in zip(fixup_translation(), (0.0, 0.5, 0.0)):
            self.assertAlmostEqual(got, wanted, places=4)

    def test_fixups_given_win_over_the_ghosts(self):
        self.show()
        cmds.setAttr(ghosts()[0] + ".translateY", 0.9)
        capture("raised")
        for got, wanted in zip(fixup_translation(), (0.0, 0.5, 0.0)):
            self.assertAlmostEqual(got, wanted, places=4)

    def test_a_capture_without_ghosts_stores_the_location_only(self):
        cmds.setRigPose(SOLVER, pose="raised", capture=True)
        pose = solver_report()["poses"]["poses"][0]
        self.assertEqual(pose.get("fixups", {}), {})
        self.assertIn(MOVER_ID, pose["drivers"])

    def test_a_capture_stores_the_channels_of_the_driver_controls(self):
        cmds.setRigPose(SOLVER, pose="raised", capture=True)
        control_pose = solver_report()["poses"]["poses"][0]["controlPose"]
        self.assertIn(MOVER, control_pose)
        self.assertAlmostEqual(control_pose[MOVER]["rotateZ"], 90.0, places=3)

    def test_an_explicit_control_pose_replaces_the_snapshot(self):
        cmds.setRigPose(SOLVER, pose="raised", capture=True, controlPose=json.dumps({MOVER: {"rotateZ": 12}}))
        self.assertEqual(solver_report()["poses"]["poses"][0]["controlPose"], {MOVER: {"rotateZ": 12}})

    def test_undo_of_a_ghost_capture_restores_the_pose_and_the_ghost_offset(self):
        self.show()
        cmds.setAttr(ghosts()[0] + ".translateY", 0.5)
        cmds.setRigPose(SOLVER, pose="raised", capture=True)
        cmds.undo()
        self.assertEqual(solver_report()["poses"]["poses"][0].get("fixups", {}), {})
        self.assertAlmostEqual(cmds.getAttr(ghosts()[0] + ".translateY"), 0.5, places=5)


class PoseSolverFloatGhosts(PoseSolverTestCase):
    """A float solver is captured from a ghost the same way a matrix solver is."""

    def test_a_ghost_offset_becomes_the_fixup(self):
        self.build_with_solver(FLOAT_ENTRY)
        turn(30)
        cmds.setRigPose(SOLVER, pose="raised")
        cmds.showRigPoseSolvers(namespace=config.RIG_NAMESPACE)
        cmds.setAttr(ghosts()[0] + ".translateY", 0.5)
        cmds.setRigPose(SOLVER, pose="raised", capture=True)
        for got, wanted in zip(fixup_translation(), (0.0, 0.5, 0.0)):
            self.assertAlmostEqual(got, wanted, places=4)
        self.assertAlmostEqual(cmds.getAttr(ghosts()[0] + ".translateY"), 0.0, places=6)


def candidates(**flags):
    return json.loads(cmds.getRigPoseSolverCandidates(namespace=config.RIG_NAMESPACE, **flags))


def target_control():
    return next(t["control"] for t in candidates()["targets"] if t["id"] == TARGET)


def stored_fixups(pose=0):
    return solver_report()["poses"]["poses"][pose].get("fixups", {})


class PoseSolverFromControls(PoseSolverTestCase):
    """setRigPose(capture=True, fromControls=True): the target's own control, posed by its channels, is read as the fixup and then put
    back to rest."""

    def setUp(self):
        super().setUp()
        self.build_with_solver(LIVE_ENTRY)
        turn(90)
        cmds.setRigPose(SOLVER, pose="raised")
        self.control = target_control()

    def from_controls(self):
        return cmds.setRigPose(SOLVER, pose="raised", capture=True, fromControls=True)

    def world(self):
        return cmds.xform(self.control, query=True, worldSpace=True, translation=True)

    def test_a_moved_control_becomes_the_fixup_and_goes_back_to_rest_without_moving_in_the_world(self):
        cmds.setAttr(self.control + ".translateY", 0.5)
        posed = self.world()
        self.from_controls()
        for got, wanted in zip(fixup_translation(), (0.0, 0.5, 0.0)):
            self.assertAlmostEqual(got, wanted, places=4)
        for channel in ("translateX", "translateY", "translateZ", "rotateX", "rotateY", "rotateZ"):
            self.assertAlmostEqual(cmds.getAttr(self.control + "." + channel), 0.0, places=6)
        for got, wanted in zip(self.world(), posed):
            self.assertAlmostEqual(got, wanted, places=4)
        self.assertEqual(cmds.getAttr(self.control + ".scaleY"), 1.0)
        turn(0)
        for got in fixup_translation():
            self.assertAlmostEqual(got, 0.0, places=5)

    def test_a_rotated_control_stores_the_same_fixup_as_the_same_move_of_the_ghost(self):
        cmds.showRigPoseSolvers(namespace=config.RIG_NAMESPACE)
        cmds.setAttr(ghosts()[0] + ".translateY", 0.4)
        cmds.setAttr(ghosts()[0] + ".rotateZ", 20)
        cmds.setRigPose(SOLVER, pose="raised", capture=True)
        by_ghost = stored_fixups()
        cmds.removeRigPose(SOLVER, pose="raised")
        cmds.setRigPose(SOLVER, pose="raised")
        cmds.setAttr(self.control + ".translateY", 0.4)
        cmds.setAttr(self.control + ".rotateZ", 20)
        self.from_controls()
        by_control = stored_fixups()
        self.assertEqual(by_ghost.keys(), by_control.keys())
        for part in ("translate", "rotate", "scale"):
            for got, wanted in zip(by_control[TARGET].get(part, []), by_ghost[TARGET].get(part, [])):
                self.assertAlmostEqual(got, wanted, places=4)

    def test_a_second_capture_moves_from_the_live_fixup_not_from_the_rest(self):
        cmds.setAttr(self.control + ".translateY", 0.5)
        self.from_controls()
        cmds.setAttr(self.control + ".translateY", 0.25)
        self.from_controls()
        for got, wanted in zip(fixup_translation(), (0.0, 0.75, 0.0)):
            self.assertAlmostEqual(got, wanted, places=4)

    def test_a_control_at_rest_leaves_the_fixup_alone(self):
        capture("raised")
        self.from_controls()
        for got, wanted in zip(fixup_translation(), (0.0, 0.5, 0.0)):
            self.assertAlmostEqual(got, wanted, places=4)

    def test_undo_puts_the_control_and_the_pose_back_in_one_step(self):
        cmds.setAttr(self.control + ".translateY", 0.5)
        self.from_controls()
        cmds.undo()
        self.assertEqual(stored_fixups(), {})
        self.assertAlmostEqual(cmds.getAttr(self.control + ".translateY"), 0.5, places=5)

    def test_a_keyed_channel_that_is_off_its_rest_is_refused_and_nothing_changes(self):
        cmds.setAttr(self.control + ".translateY", 0.5)
        cmds.setKeyframe(self.control, attribute="translateY")
        self.assertMayaError(self.from_controls, "keyed")
        self.assertEqual(stored_fixups(), {})
        self.assertAlmostEqual(cmds.getAttr(self.control + ".translateY"), 0.5, places=5)

    def test_a_locked_channel_that_is_off_its_rest_is_refused(self):
        cmds.setAttr(self.control + ".translateY", 0.5)
        cmds.setAttr(self.control + ".translateY", lock=True)
        self.assertMayaError(self.from_controls, "locked")
        self.assertEqual(stored_fixups(), {})

    def test_a_keyed_control_that_is_at_rest_is_not_a_problem(self):
        cmds.setKeyframe(self.control, attribute="translateY")
        self.from_controls()
        self.assertEqual(stored_fixups(), {})

    def test_a_moved_ghost_and_a_moved_control_on_one_target_are_refused(self):
        cmds.showRigPoseSolvers(namespace=config.RIG_NAMESPACE)
        cmds.setAttr(ghosts()[0] + ".translateY", 0.3)
        cmds.setAttr(self.control + ".translateY", 0.2)
        self.assertMayaError(self.from_controls, "both")
        self.assertEqual(stored_fixups(), {})

    def test_a_moved_ghost_alone_is_still_read_with_the_flag(self):
        cmds.showRigPoseSolvers(namespace=config.RIG_NAMESPACE)
        cmds.setAttr(ghosts()[0] + ".translateY", 0.5)
        self.from_controls()
        for got, wanted in zip(fixup_translation(), (0.0, 0.5, 0.0)):
            self.assertAlmostEqual(got, wanted, places=4)

    def test_the_flag_needs_capture_and_does_not_go_with_fixups(self):
        self.assertMayaError(lambda: cmds.setRigPose(SOLVER, pose="other", fromControls=True), "fromControls")
        self.assertMayaError(lambda: cmds.setRigPose(SOLVER, pose="raised", capture=True, fromControls=True, fixups=json.dumps(RAISE)),
                             "fromControls")


class PoseSolverFromControlsCombo(PoseSolverTestCase):
    """A control posed at a combination gives the residual the ghost would."""

    ENTRY = dict(FLOAT_ENTRY, drivers=[{"source": MOVER + ".rotateZ"}, {"source": MOVER + ".rotateY"}])

    def test_the_combo_residual_is_the_same_from_a_control_and_a_ghost(self):
        self.build_with_solver(self.ENTRY)
        control = target_control()
        for pose, (z, y) in (("z", (30, 0)), ("y", (0, 30))):
            cmds.setAttr(rig_name(MOVER + ".rotateZ"), z)
            cmds.setAttr(rig_name(MOVER + ".rotateY"), y)
            cmds.setRigPose(SOLVER, pose=pose, capture=True)
        cmds.setAttr(rig_name(MOVER + ".rotateZ"), 30)
        cmds.setAttr(rig_name(MOVER + ".rotateY"), 30)
        cmds.setRigPose(SOLVER, pose="both")
        cmds.showRigPoseSolvers(namespace=config.RIG_NAMESPACE)
        cmds.setAttr(ghosts()[0] + ".translateY", 0.4)
        cmds.setRigPose(SOLVER, pose="both", capture=True, combo=["z", "y"])
        by_ghost = stored_fixups(2)
        cmds.removeRigPose(SOLVER, pose="both")
        cmds.setRigPose(SOLVER, pose="both")
        cmds.setAttr(control + ".translateY", 0.4)
        cmds.setRigPose(SOLVER, pose="both", capture=True, combo=["z", "y"], fromControls=True)
        by_control = stored_fixups(2)
        self.assertEqual(by_ghost.keys(), by_control.keys())
        self.assertTrue(by_control, "the combo stored no fixup")
        for got, wanted in zip(by_control[TARGET].get("translate", []), by_ghost[TARGET].get("translate", [])):
            self.assertAlmostEqual(got, wanted, places=4)


class PoseSolverCandidates(PoseSolverTestCase):

    def test_the_targets_are_the_plugs_with_a_control_and_name_their_solver(self):
        self.build_with_solver()
        targets = {t["id"]: t for t in candidates()["targets"]}
        self.assertIn(TARGET, targets)
        self.assertIn("fkchainSolver_00_M_CON", targets[TARGET]["solver"])
        self.assertTrue(cmds.objExists(targets[TARGET]["control"]))
        other = next(t for t in targets.values() if t["id"] != TARGET)
        self.assertEqual(other["solver"], "")
        self.assertNotIn("drivers", candidates())

    def test_a_driver_that_depends_on_a_plug_is_listed_against_it_and_is_not_a_driver_candidate(self):
        self.build_with_solver()
        looping = "aim_01_R_MOD.aim"
        targets = {t["id"]: t for t in candidates(driver=[looping])["targets"]}
        self.assertEqual(targets["fkchain_01_M_MOD.start"]["loopsWith"], [looping])
        drivers = candidates(target=["fkchain_01_M_MOD.start"])["drivers"]
        self.assertNotIn(looping, drivers)
        self.assertIn(DRIVER, drivers)


class PoseSolverSpaceDriver(PoseSolverTestCase):
    """A matrix driver measured in a space's frame is captured, weighed and drawn like one with no space."""

    SPACE_ENTRY = dict(LIVE_ENTRY, drivers=[{"source": MOVER_ID, "space": DRIVER}])

    def test_the_weight_is_1_at_the_pose_and_0_at_rest_and_the_draw_follows(self):
        self.build_with_solver(self.SPACE_ENTRY)
        turn(90)
        capture("raised")
        cmds.showRigPoseSolvers(namespace=config.RIG_NAMESPACE)
        self.assertAlmostEqual(weights()[0], 1.0, places=4)
        turn(0)
        self.assertAlmostEqual(weights()[0], 0.0, places=4)
        self.assertEqual(len(draws()), 1)
        self.assertEqual(cmds.getAttr(draws()[0] + ".frameLabel"), ["raised"])


class PoseSolverDrawFollowsDriver(PoseSolverTestCase):
    """A driver with no space is solved in the world, so its labels sit at the driver's live world position."""

    # aim_01_R_MOD.aim is a child of the control MOVER, 2 units off its pivot, so turning MOVER carries the driver around it.
    AIM_ENTRY = dict(LIVE_ENTRY, drivers=[{"source": "aim_01_R_MOD.aim"}])

    def test_the_label_follows_the_driver_when_its_parent_moves(self):
        self.build_with_solver(self.AIM_ENTRY)
        turn(90)
        capture("raised")
        cmds.showRigPoseSolvers(namespace=config.RIG_NAMESPACE)
        draw = draws()[0]
        driver_plug = SOLVER + ".drivers[0].driverMatrix"
        at_pose = cmds.getAttr(driver_plug)[12:15]
        for angle in (30, -45, 90):
            turn(angle)
            driver = cmds.getAttr(driver_plug)[12:15]
            if angle != 90:
                self.assertGreater(sum((a - b) ** 2 for a, b in zip(at_pose, driver)), 1.0, "the driver did not move with its parent")
            for got, wanted in zip(cmds.getAttr(draw + ".frameMatrix[0]")[12:15], driver):
                self.assertAlmostEqual(got, wanted, places=4)


class PoseSolverDraw(PoseSolverTestCase):
    """The rigDraw pose display: a labelled frame per matrix pose, dimmed by the live weight."""

    def setUp(self):
        super().setUp()
        self.build_with_solver(LIVE_ENTRY)
        turn(90)
        capture("raised")
        cmds.showRigPoseSolvers(namespace=config.RIG_NAMESPACE)

    def test_the_draw_has_a_labelled_frame_at_the_driver_where_the_pose_was_captured(self):
        self.assertEqual(len(draws()), 1)
        draw = draws()[0]
        self.assertEqual(cmds.getAttr(draw + ".frameLabel"), ["raised"])
        frame = cmds.getAttr(draw + ".frameMatrix[0]")
        driver = cmds.getAttr(SOLVER + ".drivers[0].driverMatrix")
        for got, wanted in zip(frame, driver):
            self.assertAlmostEqual(got, wanted, places=4)

    def test_the_frame_is_dimmed_by_the_live_weight(self):
        draw = draws()[0]
        turn(0)
        self.assertAlmostEqual(cmds.getAttr(draw + ".frameWeight[0]"), 0.0, places=4)
        turn(90)
        self.assertAlmostEqual(cmds.getAttr(draw + ".frameWeight[0]"), 1.0, places=4)

    def test_showing_again_after_a_new_pose_draws_it_too(self):
        turn(-90)
        capture("lowered", {TARGET: {"translate": [0, -0.5, 0]}})
        cmds.showRigPoseSolvers(namespace=config.RIG_NAMESPACE)
        self.assertEqual(len(draws()), 1)
        self.assertEqual(cmds.getAttr(draws()[0] + ".frameLabel"), ["raised", "lowered"])

    def test_hide_deletes_the_draw_and_its_utility_nodes(self):
        cmds.hideRigPoseSolvers(namespace=config.RIG_NAMESPACE)
        self.assertEqual(draws(), [])
        self.assertEqual(ghosts(), [])
        self.assertEqual(cmds.ls(type="multMatrix"), [])


class PoseSolverFloatDraw(PoseSolverTestCase):

    def test_a_float_pose_is_a_bar_on_its_control(self):
        self.build_with_solver(FLOAT_ENTRY)
        turn(90)
        capture("raised")
        cmds.showRigPoseSolvers(namespace=config.RIG_NAMESPACE)
        draw = draws()[0]
        self.assertEqual(cmds.getAttr(draw + ".frameAxesOnly"), [2])
        self.assertEqual(cmds.getAttr(draw + ".frameLabel"), ["raised"])
