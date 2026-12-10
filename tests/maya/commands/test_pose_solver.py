"""The RBF pose solver (design/rbf-and-remap.md): the rigPoseSolver and rigFixup nodes a template's `poseSolvers` list
builds, and the pose commands.

Every test builds layout_rig with one solver, fkchainSolver_00_M_CON, driven by layout_00_M_MOD.end and correcting the plug
fkchain_02_L_MOD.start. The plug's fixup is named by joining the module base, the plug and "Fixup".
"""
import json
import os

from maya import cmds

from rigtest import config, fixtures
from rigtest.case import RigTestCase, rig_name

SOLVER = rig_name("fkchainSolver_00_M_CON")
FIXUP = rig_name("fkchainStartFixup_02_L_CON")
TARGET = "fkchain_02_L_MOD.start"
DRIVER = "layout_00_M_MOD.end"

SOLVER_ENTRY = {
    "name": "fkchainSolver_00_M_CON",
    "targets": [TARGET],
    "drivers": [{"source": DRIVER}],
}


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


class CreateRigPoseSolversOutsideARig(RigTestCase):

    def test_the_command_is_registered(self):
        for name in ("createRigPoseSolvers", "saveRigSolverPoses", "loadRigSolverPoses", "mirrorRigSolverPose"):
            self.assertTrue(hasattr(cmds, name), name)
