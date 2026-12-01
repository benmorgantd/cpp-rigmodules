"""bakeDeltaMushToSkinCluster.

Builds the three-joint parented FK chain (fkchain_three on fk_three_parented) and skins an 8-sided cylinder along Y
from 0 to 4 with a hard split at y=2 (a below, b at/above 2, c at the tip). Baking Delta Mush weights smooths the
joint transition onto neighboring rings while preserving normalization, locks, max influences and undo.
"""
from maya import cmds

from rigtest import config
from rigtest.case import RigTestCase, rig_name


def make_cylinder(name="body_geo", namespace=config.RIG_NAMESPACE, around=8, along=8):
    cyl = cmds.polyCylinder(
        name=":%s:%s" % (namespace, name) if namespace else name,
        radius=1.0, height=4.0, subdivisionsX=around, subdivisionsHeight=along, subdivisionsCaps=0,
        constructionHistory=False,
    )[0]
    cmds.move(0, 2, 0, cyl)
    cmds.makeIdentity(cyl, apply=True, translate=True)
    return cyl


class BakeDeltaMushCase(RigTestCase):
    """The rig, the skinned cylinder and the weight helpers the bake tests share. Holds no tests."""

    AROUND = 8
    ALONG = 8

    def setUp(self):
        super().setUp()
        self.joints = self.build_standard("fkchain_three", "fk_three_parented")
        self.a, self.b, self.c = (rig_name(n) for n in ("a_00_M_JNT", "b_00_M_JNT", "c_00_M_JNT"))
        self.rig_root = cmds.ls(":%s:*" % config.RIG_NAMESPACE, type="rigRootModule")[0]
        self.mesh = make_cylinder(around=self.AROUND, along=self.ALONG)
        self.cluster = cmds.skinCluster([self.a, self.b, self.c], self.mesh, toSelectedBones=True)[0]
        self.set_hard_split(self.mesh, self.cluster)

    def set_hard_split(self, mesh, cluster):
        count = cmds.polyEvaluate(mesh, vertex=True)
        cmds.setAttr(cluster + ".normalizeWeights", 0)
        for v in range(count):
            y = cmds.pointPosition("%s.vtx[%d]" % (mesh, v), world=True)[1]
            if y < 1.99:
                vals = [(self.a, 1.0), (self.b, 0.0), (self.c, 0.0)]
            elif y < 3.49:
                vals = [(self.a, 0.0), (self.b, 1.0), (self.c, 0.0)]
            else:
                vals = [(self.a, 0.0), (self.b, 0.0), (self.c, 1.0)]
            cmds.skinPercent(cluster, "%s.vtx[%d]" % (mesh, v), normalize=False, transformValue=vals)
        cmds.setAttr(cluster + ".normalizeWeights", 1)

    def rows(self, mesh=None, cluster=None):
        m = mesh or self.mesh
        c = cluster or self.cluster
        count = cmds.polyEvaluate(m, vertex=True)
        return [cmds.skinPercent(c, "%s.vtx[%d]" % (m, v), query=True, value=True) for v in range(count)]


class BakeDeltaMushToSkinCluster(BakeDeltaMushCase):

    def test_bakes_hard_split_and_normalizes_weights(self):
        before = self.rows()
        changed = cmds.bakeDeltaMushToSkinCluster(self.mesh)
        self.assertGreater(changed, 0)
        after = self.rows()
        self.assertNotEqual(after, before)
        for row in after:
            self.assertAlmostEqual(sum(row), 1.0, places=5)
            for w in row:
                self.assertGreaterEqual(w, -1e-6)

    def test_posed_rig_matches_rest_bake(self):
        cmds.bakeDeltaMushToSkinCluster(self.mesh)
        at_rest = self.rows()

        cmds.undo()
        cmds.setAttr(rig_name("a_00_M_CTRL") + ".rotateZ", 45)
        cmds.setAttr(rig_name("b_00_M_CTRL") + ".rotateX", -35)
        cmds.bakeDeltaMushToSkinCluster(self.mesh)
        while_posed = self.rows()

        self.assertEqual(len(while_posed), len(at_rest))
        for r_rest, r_posed in zip(at_rest, while_posed):
            for a, b in zip(r_rest, r_posed):
                self.assertAlmostEqual(a, b, places=5)

    def test_acts_on_selection_when_no_meshes_are_named(self):
        cmds.select(self.mesh)
        changed = cmds.bakeDeltaMushToSkinCluster()
        self.assertGreater(changed, 0)

    def test_explicit_rig_root_flag(self):
        changed = cmds.bakeDeltaMushToSkinCluster(self.mesh, rigRoot=self.rig_root)
        self.assertGreater(changed, 0)

    def test_envelope_half_interpolates_from_original_weights(self):
        before = self.rows()
        cmds.bakeDeltaMushToSkinCluster(self.mesh, envelope=1.0)
        full = self.rows()
        cmds.undo()
        cmds.bakeDeltaMushToSkinCluster(self.mesh, envelope=0.5)
        half = self.rows()
        for r0, r1, rh in zip(before, full, half):
            for w0, w1, wh in zip(r0, r1, rh):
                self.assertAlmostEqual(wh, 0.5 * w0 + 0.5 * w1, places=5)

    def test_respects_locked_influences_and_maintain_max_influences(self):
        cmds.setAttr(self.c + ".lockInfluenceWeights", 1)
        cmds.setAttr(self.cluster + ".maintainMaxInfluences", True)
        cmds.setAttr(self.cluster + ".maxInfluences", 2)
        before_c = [row[2] for row in self.rows()]

        cmds.bakeDeltaMushToSkinCluster(self.mesh)
        after = self.rows()
        self.assertEqual([row[2] for row in after], before_c)
        for row in after:
            self.assertLessEqual(sum(1 for w in row if w > 1e-6), 2)

    def test_undo_and_redo_across_multiple_meshes_in_one_step(self):
        second = make_cylinder(name="second_geo")
        second_cluster = cmds.skinCluster([self.a, self.b, self.c], second, toSelectedBones=True)[0]
        self.set_hard_split(second, second_cluster)

        before_first = self.rows()
        before_second = self.rows(second, second_cluster)

        changed = cmds.bakeDeltaMushToSkinCluster(self.mesh, second)
        self.assertGreater(changed, 0)
        baked_first = self.rows()
        baked_second = self.rows(second, second_cluster)
        self.assertNotEqual(baked_first, before_first)
        self.assertNotEqual(baked_second, before_second)

        cmds.undo()
        self.assertEqual(self.rows(), before_first)
        self.assertEqual(self.rows(second, second_cluster), before_second)

        cmds.redo()
        self.assertEqual(self.rows(), baked_first)
        self.assertEqual(self.rows(second, second_cluster), baked_second)

    def test_errors_leave_weights_unchanged(self):
        before = self.rows()
        bare = cmds.polyCube(name="bare_geo", constructionHistory=False)[0]
        self.assertMayaError(lambda: cmds.bakeDeltaMushToSkinCluster(self.mesh, bare), "bare_geo", "no skinCluster")
        self.assertEqual(self.rows(), before)

        cmds.setAttr(self.cluster + ".skinningMethod", 1)
        self.assertMayaError(lambda: cmds.bakeDeltaMushToSkinCluster(self.mesh), "classic linear")
        cmds.setAttr(self.cluster + ".skinningMethod", 0)

        self.assertMayaError(lambda: cmds.bakeDeltaMushToSkinCluster(self.mesh, smoothingIterations=0), "smoothingIterations")
        self.assertMayaError(lambda: cmds.bakeDeltaMushToSkinCluster(self.mesh, smoothingStep=0.0), "smoothingStep")
        self.assertMayaError(lambda: cmds.bakeDeltaMushToSkinCluster(self.mesh, smoothingStep=1.5), "smoothingStep")
        self.assertMayaError(lambda: cmds.bakeDeltaMushToSkinCluster(self.mesh, envelope=0.0), "envelope")
        self.assertMayaError(lambda: cmds.bakeDeltaMushToSkinCluster(self.mesh, envelope=1.5), "envelope")
        self.assertMayaError(lambda: cmds.bakeDeltaMushToSkinCluster(self.mesh, weightSmoothness=-0.1), "weightSmoothness")
        self.assertMayaError(lambda: cmds.bakeDeltaMushToSkinCluster(self.mesh, weightSmoothness=1.1), "weightSmoothness")
        self.assertMayaError(lambda: cmds.bakeDeltaMushToSkinCluster(self.mesh, poseAngle=0.0), "poseAngle")
        self.assertMayaError(lambda: cmds.bakeDeltaMushToSkinCluster(self.mesh, poseAngle=180.0), "poseAngle")
        self.assertMayaError(lambda: cmds.bakeDeltaMushToSkinCluster(self.a), "not a mesh")
        self.assertMayaError(lambda: cmds.bakeDeltaMushToSkinCluster(self.mesh, rigRoot="missing_root"), "missing_root")

        cmds.select(clear=True)
        self.assertMayaError(lambda: cmds.bakeDeltaMushToSkinCluster(), "needs meshes")

        # Non-rig joints with no -rigRoot fail cleanly.
        cmds.select(clear=True)
        plain_joints = [cmds.joint(name="free_a", position=(0, 0, 0)), cmds.joint(name="free_b", position=(0, 2, 0))]
        plain_cyl = make_cylinder(name="plain_geo", namespace=None)
        cmds.skinCluster(plain_joints, plain_cyl, toSelectedBones=True)
        self.assertMayaError(lambda: cmds.bakeDeltaMushToSkinCluster(plain_cyl), "no rig")
        self.assertEqual(self.rows(), before)


class BakeDeltaMushFidelity(BakeDeltaMushCase):
    """How closely the baked linear skin follows Maya's own deltaMush deformer.

    A second copy of the mesh gets the same starting weights and a real deltaMush on top of its skinCluster: it is the
    ground truth. The test mesh is baked, both are posed in poses the bake never generated, and the vertex distances
    are compared. Lines starting FIDELITY carry the numbers, as a share of the mesh height.
    """

    AROUND = 16
    ALONG = 24
    ITERATIONS = 10
    STEP = 0.5

    # Poses are (control, attribute, degrees) lists, none of them a pose the bake generated (single joint, one axis,
    # 30 degrees), so the error is measured away from the training poses.
    POSES = {
        "bend_b_50": [("b_00_M_CTRL", "rotateX", 50.0)],
        # a is the root, so turning it alone moves the whole mesh rigidly and measures nothing. c is the tip.
        "bend_c_40": [("c_00_M_CTRL", "rotateX", 40.0)],
        "twist_b_70": [("b_00_M_CTRL", "rotateY", 70.0)],
        "compound": [("a_00_M_CTRL", "rotateZ", 40.0), ("b_00_M_CTRL", "rotateX", -35.0)],
        "small_b_12": [("b_00_M_CTRL", "rotateX", 12.0)],
    }

    def setUp(self):
        super().setUp()
        self.reference = make_cylinder(name="reference_geo", around=self.AROUND, along=self.ALONG)
        self.reference_cluster = cmds.skinCluster([self.a, self.b, self.c], self.reference, toSelectedBones=True)[0]
        self.set_hard_split(self.reference, self.reference_cluster)
        cmds.deltaMush(
            self.reference, smoothingIterations=self.ITERATIONS, smoothingStep=self.STEP, envelope=1.0,
        )

    def positions(self, mesh):
        flat = cmds.xform(mesh + ".vtx[*]", query=True, worldSpace=True, translation=True)
        return [(flat[i], flat[i + 1], flat[i + 2]) for i in range(0, len(flat), 3)]

    def pose(self, entries):
        for control, attribute, degrees in entries:
            cmds.setAttr(rig_name(control) + "." + attribute, degrees)

    def clear_pose(self, entries):
        for control, attribute, _ in entries:
            cmds.setAttr(rig_name(control) + "." + attribute, 0.0)

    def errors(self, entries):
        """(mean, max) distance from the reference, over the vertices, as a share of the mesh height (4)."""
        self.pose(entries)
        try:
            truth = self.positions(self.reference)
            actual = self.positions(self.mesh)
        finally:
            self.clear_pose(entries)
        distances = [
            sum((a - t) ** 2 for a, t in zip(p, q)) ** 0.5 for p, q in zip(actual, truth)
        ]
        return sum(distances) / len(distances) / 4.0, max(distances) / 4.0

    def test_rest_pose_is_unchanged_by_the_bake_and_matches_the_reference(self):
        mean, worst = self.errors([])
        self.assertLess(worst, 1e-6)
        cmds.bakeDeltaMushToSkinCluster(self.mesh, smoothingIterations=self.ITERATIONS, smoothingStep=self.STEP)
        mean, worst = self.errors([])
        self.assertLess(worst, 1e-6)

    def test_baked_skin_is_closer_to_deltamush_than_the_starting_weights(self):
        before = {name: self.errors(entries) for name, entries in self.POSES.items()}
        cmds.bakeDeltaMushToSkinCluster(self.mesh, smoothingIterations=self.ITERATIONS, smoothingStep=self.STEP)
        after = {name: self.errors(entries) for name, entries in self.POSES.items()}

        for name in self.POSES:
            print("FIDELITY %-10s before mean %.4f max %.4f | after mean %.4f max %.4f" % (
                name, before[name][0], before[name][1], after[name][0], after[name][1]))
        total_before = sum(mean for mean, _ in before.values())
        total_after = sum(mean for mean, _ in after.values())
        print("FIDELITY total mean before %.4f after %.4f (%.0f%% of the starting error)" % (
            total_before, total_after, 100.0 * total_after / total_before))

        self.assertLess(total_after, total_before)
