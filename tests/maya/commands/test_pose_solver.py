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
        for name in ("createRigPoseSolvers", "saveRigSolverPoses", "loadRigSolverPoses", "mirrorRigSolverPose"):
            self.assertTrue(hasattr(cmds, name), name)
