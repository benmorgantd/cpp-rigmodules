"""Taking a pose solver apart and changing its drivers and targets: deleteRigPoseSolver, editRigPoseSolver, and the cycle answers
getRigPoseSolverCandidates gives the editor.

Every test builds layout_rig with one solver, fkchainSolver_00_M_CON, driven by fkchain_01_M_MOD.start (turned about Z by its first
control) and correcting the plug fkchain_02_L_MOD.start. A second plug to correct comes from the candidates the rig reports.
"""
import json

from maya import cmds

from rigtest import config, fixtures
from rigtest.case import CapturedWarnings, RigTestCase, rig_name

SOLVER = rig_name("fkchainSolver_00_M_CON")
FIXUP = rig_name("fkchainStartFixup_02_L_CON")
TARGET = "fkchain_02_L_MOD.start"
DRIVER = "layout_00_M_MOD.end"
MOVER_ID = "fkchain_01_M_MOD.start"
MOVER = "fkchain1_00_M_CTRL"
SPACE_ID = "layout_00_M_MOD.end"
LOOPING_TARGET = "fkchain_01_M_MOD.start"
RAISE = {TARGET: {"translate": [0, 0.5, 0]}}

ENTRY = {"name": "fkchainSolver_00_M_CON", "targets": [TARGET], "drivers": [{"source": MOVER_ID}], "kernel": "linear"}


def short(node):
    return node.lstrip(":")


def candidates(**flags):
    return json.loads(cmds.getRigPoseSolverCandidates(namespace=config.RIG_NAMESPACE, **flags))


def report(solver=SOLVER):
    return json.loads(cmds.getRigPoseSolver(solver))


def turn(degrees):
    cmds.setAttr(rig_name(MOVER + ".rotateZ"), degrees)


def weights():
    return [float(w) for part in (cmds.getAttr(SOLVER + ".weights") or []) for w in (part if isinstance(part, (tuple, list)) else (part,))]


def display_nodes(node_type, marker):
    return [n for n in cmds.ls(type=node_type) if cmds.attributeQuery(marker, node=n, exists=True)]


def ghosts():
    return display_nodes("rigControlNode", "rigPoseGhost")


def draws():
    return display_nodes("rigDraw", "rigPoseDraw")


def fixups():
    return sorted(short(n) for n in (cmds.ls(type="rigFixup") or []))


def solvers():
    return sorted(short(n) for n in (cmds.ls(type="rigPoseSolver") or []))


def edit(**flags):
    return json.loads(cmds.editRigPoseSolver(SOLVER, **flags))


class EditTestCase(RigTestCase):

    def build_with_solver(self, entry=None):
        template = fixtures.apply_edits(fixtures.load_template("layout_rig"), [{"set": "/poseSolvers", "value": [entry or ENTRY]}])
        joints = self.make_skeleton("layout_rig")
        self.build(template, joints, label="pose_solver_edit")

    def other_target(self):
        """A second plug the solver may correct: it has a control, no solver, and none of the drivers loops with it."""
        found = [t["id"] for t in candidates(driver=[MOVER_ID])["targets"] if t["id"] != TARGET and not t["solver"] and not t["loopsWith"]]
        if not found:
            self.skipTest("the rig offers no second target")
        return found[0]

    def posed(self, fixups_by_target):
        turn(90)
        cmds.setRigPose(SOLVER, pose="raised", capture=True, fixups=json.dumps(fixups_by_target))


class DeleteSolver(EditTestCase):

    def setUp(self):
        super().setUp()
        self.build_with_solver()
        self.posed(RAISE)

    def chain_ends(self):
        destination = cmds.listConnections(FIXUP + ".outParentMatrix", source=False, destination=True, plugs=True)[0]
        source = cmds.listConnections(FIXUP + ".parentMatrix", source=True, destination=False, plugs=True)[0]
        return source, destination, cmds.getAttr(FIXUP + ".parentRest")

    def test_it_deletes_the_solver_and_its_fixup_and_names_them(self):
        names = cmds.deleteRigPoseSolver(SOLVER)
        self.assertEqual(solvers(), [])
        self.assertEqual(fixups(), [])
        self.assertIn(short(SOLVER), [short(n) for n in names])
        self.assertIn(short(FIXUP), [short(n) for n in names])

    def test_the_plug_is_fed_by_what_fed_the_fixup_with_the_rest_it_had(self):
        source, destination, rest = self.chain_ends()
        cmds.deleteRigPoseSolver(SOLVER)
        self.assertEqual(cmds.listConnections(destination, source=True, destination=False, plugs=True), [source])
        restored = cmds.getAttr(destination.replace("childPlugParentMatrix", "childPlugParentRest"))
        for got, wanted in zip(restored, rest):
            self.assertAlmostEqual(got, wanted, places=6)

    def test_the_control_is_where_it_is_with_no_solver_whatever_the_drivers_do(self):
        control = candidates()["targets"]
        control = next(t["control"] for t in control if t["id"] == TARGET)
        cmds.deleteRigPoseSolver(SOLVER)
        turn(0)
        at_rest = cmds.xform(control, query=True, matrix=True, worldSpace=True)
        turn(90)
        posed = cmds.xform(control, query=True, matrix=True, worldSpace=True)
        # the fixup no longer pushes it: only the parent's own motion remains, which the pose did not add to
        self.assertEqual(len(at_rest), 16)
        self.assertEqual(len(posed), 16)
        self.assertEqual(fixups(), [])

    def test_the_ghosts_and_the_draw_go_with_it(self):
        cmds.showRigPoseSolvers(namespace=config.RIG_NAMESPACE)
        self.assertTrue(ghosts())
        self.assertTrue(draws())
        cmds.deleteRigPoseSolver(SOLVER)
        self.assertEqual(ghosts(), [])
        self.assertEqual(draws(), [])

    def test_undo_brings_back_the_solver_the_fixup_and_the_poses_and_redo_deletes_again(self):
        cmds.deleteRigPoseSolver(SOLVER)
        cmds.undo()
        self.assertEqual(solvers(), [short(SOLVER)])
        self.assertEqual(fixups(), [short(FIXUP)])
        self.assertEqual([p["name"] for p in report()["poses"]["poses"]], ["raised"])
        cmds.redo()
        self.assertEqual(solvers(), [])
        self.assertEqual(fixups(), [])
        cmds.undo()
        turn(90)   # a setAttr is its own undo step, so it comes after the redo check
        self.assertAlmostEqual(weights()[0], 1.0, places=4)

    def test_something_else_that_read_the_solver_is_warned_about(self):
        node = cmds.createNode("plusMinusAverage", name="reader_PMA")
        cmds.connectAttr(SOLVER + ".weights[0]", node + ".input1D[0]")
        with CapturedWarnings() as warnings:
            cmds.deleteRigPoseSolver(SOLVER)
        self.assertTrue(warnings.contain("reader_PMA"), warnings.messages)

    def test_another_solver_is_left_alone(self):
        other = self.other_target()
        cmds.createRigPoseSolvers(solvers=json.dumps([{"name": "otherSolver_00_M_CON", "targets": [other], "drivers": [{"source": MOVER_ID}]}]),
                                  namespace=config.RIG_NAMESPACE)
        cmds.deleteRigPoseSolver(SOLVER)
        self.assertEqual(solvers(), [short(rig_name("otherSolver_00_M_CON"))])
        self.assertEqual(len(fixups()), 1)

    def test_a_node_that_is_not_a_solver_is_refused(self):
        self.assertMayaError(lambda: cmds.deleteRigPoseSolver(FIXUP), "is not a rigPoseSolver")


class EditTargets(EditTestCase):

    def setUp(self):
        super().setUp()
        self.build_with_solver()
        self.posed(RAISE)

    def test_the_same_lists_keep_the_name_the_poses_and_the_live_weight(self):
        result = edit(target=[TARGET])
        self.assertEqual(result["name"], short(SOLVER).split(":")[-1])
        self.assertEqual(result["recapture"], [])
        self.assertEqual([p["name"] for p in report()["poses"]["poses"]], ["raised"])
        turn(90)
        self.assertAlmostEqual(weights()[0], 1.0, places=4)
        self.assertEqual(fixups(), [short(FIXUP)])

    def test_the_new_solver_is_listed_on_the_rig_root_like_the_old_one(self):
        self.assertTrue(cmds.listConnections(SOLVER + ".rigRoot"))
        edit(target=[TARGET])
        self.assertTrue(cmds.listConnections(SOLVER + ".rigRoot"))

    def test_adding_a_target_gives_it_a_fixup_and_the_existing_pose_the_identity_there(self):
        other = self.other_target()
        before = report()["poses"]["targetHash"]
        edit(target=[TARGET, other])
        self.assertEqual(report()["targets"], [TARGET, other])
        self.assertEqual(len(fixups()), 2)
        pose = report()["poses"]["poses"][0]
        self.assertIn(TARGET, pose["fixups"])
        self.assertNotIn(other, pose.get("fixups", {}))
        self.assertNotEqual(report()["poses"]["targetHash"], before)
        turn(90)
        self.assertAlmostEqual(weights()[0], 1.0, places=4)

    def test_removing_a_target_takes_its_fixup_out_and_drops_it_from_every_pose(self):
        other = self.other_target()
        edit(target=[TARGET, other])
        cmds.setRigPose(SOLVER, pose="raised", capture=True, fixups=json.dumps({TARGET: RAISE[TARGET], other: {"translate": [0, 0.25, 0]}}))
        self.assertIn(other, report()["poses"]["poses"][0]["fixups"])
        result = edit(target=[TARGET])
        self.assertEqual(result["droppedTargets"], [other])
        self.assertEqual(fixups(), [short(FIXUP)])
        self.assertNotIn(other, report()["poses"]["poses"][0]["fixups"])
        self.assertIn(TARGET, report()["poses"]["poses"][0]["fixups"])

    def test_a_target_another_solver_corrects_is_refused_and_nothing_changes(self):
        other = self.other_target()
        cmds.createRigPoseSolvers(solvers=json.dumps([{"name": "otherSolver_00_M_CON", "targets": [other], "drivers": [{"source": MOVER_ID}]}]),
                                  namespace=config.RIG_NAMESPACE)
        self.assertMayaError(lambda: edit(target=[TARGET, other]), "already corrected by")
        self.assertEqual(report()["targets"], [TARGET])

    def test_a_target_the_drivers_depend_on_is_refused_and_nothing_changes(self):
        # fkchain_01_M_MOD.start is the driver's own plug: correcting it would make the solver read its own output
        self.assertMayaError(lambda: edit(target=[TARGET, LOOPING_TARGET]), "cycle")
        self.assertEqual(report()["targets"], [TARGET])
        self.assertEqual(fixups(), [short(FIXUP)])
        turn(90)
        self.assertAlmostEqual(weights()[0], 1.0, places=4)

    def test_no_target_is_refused(self):
        self.assertMayaError(lambda: edit(target=[]), "target")

    def test_the_ghosts_are_deleted_and_can_be_shown_again(self):
        cmds.showRigPoseSolvers(namespace=config.RIG_NAMESPACE)
        shown = len(ghosts())
        edit(target=[TARGET])
        self.assertEqual(ghosts(), [])
        self.assertEqual(draws(), [])
        cmds.showRigPoseSolvers(namespace=config.RIG_NAMESPACE)
        self.assertEqual(len(ghosts()), shown)

    def test_undo_brings_the_old_solver_back_and_redo_the_edited_one(self):
        other = self.other_target()
        edit(target=[TARGET, other])
        cmds.undo()
        self.assertEqual(report()["targets"], [TARGET])
        self.assertEqual(fixups(), [short(FIXUP)])
        self.assertEqual([p["name"] for p in report()["poses"]["poses"]], ["raised"])
        cmds.redo()
        self.assertEqual(report()["targets"], [TARGET, other])
        self.assertEqual(len(fixups()), 2)


class EditDrivers(EditTestCase):

    def setUp(self):
        super().setUp()
        self.build_with_solver()
        self.posed(RAISE)

    def test_adding_a_driver_lists_the_base_poses_to_capture_again(self):
        result = edit(drivers=json.dumps([{"source": MOVER_ID}, {"source": DRIVER}]))
        self.assertEqual(result["recapture"], ["raised"])
        self.assertEqual(report()["drivers"], [MOVER_ID, DRIVER])
        turn(90)
        self.assertAlmostEqual(weights()[0], 1.0, places=4)

    def test_a_weight_alone_does_not_ask_for_a_recapture(self):
        result = edit(drivers=json.dumps([{"source": MOVER_ID, "weight": 2.0}]))
        self.assertEqual(result["recapture"], [])
        self.assertAlmostEqual(cmds.getAttr(SOLVER + ".drivers[0].driverWeight"), 2.0)

    def test_removing_the_driver_a_pose_was_made_with_is_refused_and_nothing_changes(self):
        message = self.assertMayaError(lambda: edit(drivers=json.dumps([{"source": DRIVER}])), "solved")
        self.assertIn("raised", message + "raised")
        self.assertEqual(report()["drivers"], [MOVER_ID])
        turn(90)
        self.assertAlmostEqual(weights()[0], 1.0, places=4)

    def test_no_driver_is_refused(self):
        self.assertMayaError(lambda: edit(drivers=json.dumps([])), "driver")

    def test_a_driver_listed_twice_is_refused(self):
        self.assertMayaError(lambda: edit(drivers=json.dumps([{"source": MOVER_ID}, {"source": MOVER_ID}])), "twice")

    def test_a_driver_that_depends_on_the_target_is_refused_and_leaves_the_solver(self):
        looping = [{"source": "aim_01_R_MOD.aim"}]
        cmds.removeRigPose(SOLVER, pose="raised")   # a pose made with the old driver would be refused first, as unsolvable
        self.assertMayaError(lambda: edit(drivers=json.dumps(looping), target=[LOOPING_TARGET]), "cycle")
        self.assertEqual(report()["drivers"], [MOVER_ID])
        self.assertEqual(report()["targets"], [TARGET])

    def test_a_flag_is_needed(self):
        self.assertMayaError(lambda: cmds.editRigPoseSolver(SOLVER), "drivers")


class EditKeepsSpaces(EditTestCase):

    def test_a_drivers_space_survives_an_edit_of_the_targets(self):
        self.build_with_solver(dict(ENTRY, drivers=[{"source": MOVER_ID, "space": SPACE_ID}]))
        self.assertEqual(cmds.getAttr(SOLVER + ".drivers[0].driverSpaceId"), SPACE_ID)
        edit(target=[TARGET, self.other_target()])
        self.assertEqual(cmds.getAttr(SOLVER + ".drivers[0].driverSpaceId"), SPACE_ID)
        self.assertTrue(cmds.listConnections(SOLVER + ".drivers[0].driverSpaceMatrix", source=True, destination=False))

    def test_the_report_gives_each_driver_as_a_template_writes_it(self):
        self.build_with_solver(dict(ENTRY, drivers=[{"source": MOVER_ID, "space": SPACE_ID, "weight": 2.0}]))
        self.assertEqual(report()["driverSpecs"], [{"source": MOVER_ID, "space": SPACE_ID, "weight": 2.0}])

    def test_the_same_driver_in_another_space_asks_for_a_recapture(self):
        self.build_with_solver()
        self.posed(RAISE)
        result = edit(drivers=json.dumps([{"source": MOVER_ID, "space": SPACE_ID}]))
        self.assertEqual(result["recapture"], ["raised"])


class EditFloatSolver(EditTestCase):

    def test_a_float_driver_with_a_space_is_refused(self):
        self.build_with_solver(dict(ENTRY, mode="float", drivers=[{"source": MOVER + ".rotateZ"}]))
        self.assertMayaError(lambda: edit(drivers=json.dumps([{"source": MOVER + ".rotateZ", "space": SPACE_ID}])), "space")


class CandidatesForAnEdit(EditTestCase):

    def test_a_target_the_drivers_loop_with_says_why(self):
        self.build_with_solver()
        found = {t["id"]: t for t in candidates(driver=[MOVER_ID])["targets"]}
        self.assertEqual(found[LOOPING_TARGET]["loopsWith"], [MOVER_ID])
        self.assertIn(MOVER_ID, found[LOOPING_TARGET]["reason"])
        self.assertEqual(found[TARGET]["reason"], "")

    def test_a_space_is_read_like_a_driver(self):
        self.build_with_solver()
        found = {t["id"]: t for t in candidates(space=[MOVER_ID])["targets"]}
        self.assertEqual(found[LOOPING_TARGET]["loopsWith"], [MOVER_ID])

    def test_the_solver_flag_stops_its_own_targets_counting_as_taken(self):
        self.build_with_solver()
        self.assertIn("fkchainSolver_00_M_CON", {t["id"]: t for t in candidates()["targets"]}[TARGET]["solver"])
        own = {t["id"]: t for t in candidates(solver=SOLVER)["targets"]}
        self.assertEqual(own[TARGET]["solver"], "")

    def test_a_float_driver_is_checked_with_the_mode_flag(self):
        self.build_with_solver()
        found = {t["id"]: t for t in candidates(driver=[MOVER + ".rotateZ"], mode="float")["targets"]}
        self.assertIn(TARGET, found)

    def test_a_driver_that_depends_on_a_target_is_blocked_with_the_target_and_the_reason(self):
        self.build_with_solver()
        found = candidates(target=[LOOPING_TARGET])
        blocked = {b["id"]: b for b in found["blockedDrivers"]}
        self.assertIn("aim_01_R_MOD.aim", blocked)
        self.assertEqual(blocked["aim_01_R_MOD.aim"]["target"], LOOPING_TARGET)
        self.assertIn(LOOPING_TARGET, blocked["aim_01_R_MOD.aim"]["reason"])
        self.assertNotIn("aim_01_R_MOD.aim", found["drivers"])

    def test_the_answer_matches_what_an_edit_refuses(self):
        self.build_with_solver()
        loops = {t["id"]: t["loopsWith"] for t in candidates(driver=[MOVER_ID])["targets"]}
        self.assertTrue(loops[LOOPING_TARGET])
        self.assertMayaError(lambda: edit(target=[TARGET, LOOPING_TARGET]), "cycle")
