"""Viewport gallery for native curve controls: a manual VP2 check. Not part of the suite.

The suite runs in mayapy, which has no viewport, so how a rig control looks (its curves drawn on top, its RGB color
and alpha, the selection highlight, the shapes of several curves) can only be checked in a GUI session.
run_gallery.py curve_gallery.py starts maya.exe with this script. It builds a rig whose controls are given every
shape in the library (setRigControlShape), beside a -1..1 reference cube, playblasts several views, writes log.txt
and quits.

Environment (set by run_gallery.py; exec gives this script no __file__):
    RIG_GALLERY_PLUGIN  the .mll to load (a copy, so the build output stays unlocked)
    RIG_GALLERY_OUT     the folder for the images and log.txt

What to look for:
    01-04  wireframe, unit scale. Every shape fits the reference cube. Ring shapes (Circle, Square, Triangle,
           PointedCircle, the circle arrows) face +X: edge-on vertical lines in the front and top views. Pointer
           shapes (SingleArrow, FourArrow, CircleStick, ArchedDoubleArrow) point down +X along the red line.
           Axis shows a red, a green and a blue arrow.
    05     smooth shaded, with a solid cube around the first control and a solid ground plane under the grid:
           the controls must still draw on top of the surfaces (alwaysDrawOnTop).
    06     overrideColorA 0.35 on the second row: those controls look fainter than the others.
    07     the Sphere and the Circle selected: the selection highlight shows on the curves.
"""
import json
import os
import traceback

from maya import cmds
import maya.utils

PLUGIN = os.environ["RIG_GALLERY_PLUGIN"]
OUT = os.environ["RIG_GALLERY_OUT"]
LOG = os.path.join(OUT, "log.txt")

CUBE_POINTS = [(-1, -1, -1), (1, -1, -1), (1, 1, -1), (-1, 1, -1), (-1, -1, -1), (-1, -1, 1), (1, -1, 1), (1, 1, 1),
               (-1, 1, 1), (-1, -1, 1), (1, -1, 1), (1, -1, -1), (1, 1, -1), (1, 1, 1), (-1, 1, 1), (-1, 1, -1)]
COLUMNS = 6
SPACING = 4.0


def log(text):
    with open(LOG, "a") as handle:
        handle.write(str(text) + "\n")


def reference(name, position):
    """A -1..1 cube and a +X line, so sizes and axes can be read off the image."""
    cube = cmds.curve(degree=1, point=CUBE_POINTS, name=name)
    axis = cmds.curve(degree=1, point=[(0, 0, 0), (1.6, 0, 0)], name=name + "_x")
    for node, color in ((cube, 2), (axis, 13)):   # dark grey, red
        cmds.setAttr(node + ".overrideEnabled", 1)
        cmds.setAttr(node + ".overrideColor", color)
        cmds.xform(node, translation=position)


def build_rig(shapes):
    """A root joint and one child joint per shape in a grid, built into a rig with an FkHierarchy module. Returns the
    controls in shape order."""
    cmds.select(clear=True)
    root = cmds.joint(name="root_00_M_JNT", position=(0, 0, 0))
    cmds.rigJointMarkup(root, usage="root", side="Center", export=True, skin=True)
    joints = [root]
    for index, shape in enumerate(shapes):
        cmds.select(root, replace=True)
        position = ((index % COLUMNS) * SPACING, -(index // COLUMNS) * SPACING, 0.0)
        joint = cmds.joint(name="s%02d_00_M_JNT" % index, position=position)
        cmds.rigJointMarkup(joint, usage="s%02d" % index, side="Center", export=True, skin=True)
        joints.append(joint)
        reference("ref_%s" % shape, position)
    template = {
        "rigVersion": 1, "rigTemplateName": "CurveGallery", "rigAuthor": "gallery",
        "rigModules": [{"moduleType": "FkHierarchy", "name": "all_00_M_MOD", "shapeType": "Box", "side": "Center",
                        "moduleArgs": {"root": ["Center", "root"]}}],
    }
    path = os.path.join(OUT, "gallery_template.json").replace("\\", "/")
    with open(path, "w") as handle:
        json.dump(template, handle)
    cmds.createRigFromTemplate(*joints, template=path, asset="gallery\\rig", namespace="rig")
    by_usage = {}
    for control in cmds.ls("rig:*", type="transform"):
        if cmds.attributeQuery("controlMarkup", node=control, exists=True):
            by_usage[json.loads(cmds.getAttr(control + ".controlMarkup"))["usage"]] = control
    return [by_usage["s%02d" % index] for index in range(len(shapes))]


def snap(camera, name, appearance="wireframe", frame=True, fit_factor=1.0):
    # playblast captures its own active editor, which need not be the first model panel. Set the camera there.
    editor = cmds.playblast(activeEditor=True)
    cmds.modelEditor(editor, edit=True, camera=camera, displayAppearance=appearance, grid=False,
                     headsUpDisplay=False, selectionHiliteDisplay=True, allObjects=True)
    if frame:
        cmds.viewFit(camera, all=True, fitFactor=fit_factor)
    cmds.refresh(force=True)
    cmds.playblast(completeFilename=os.path.join(OUT, name + ".png"), format="image", compression="png", frame=[1],
                   viewer=False, showOrnaments=False, widthHeight=(1800, 1000), percent=100, offScreen=True,
                   forceOverwrite=True)
    log("wrote " + name)


def run():
    try:
        cmds.loadPlugin(PLUGIN)
        log("renderer: %s" % cmds.modelEditor(cmds.getPanel(type="modelPanel")[0], query=True, rendererName=True))
        cmds.file(new=True, force=True)

        shapes = list(cmds.getRigControlShapeTypes())
        controls = build_rig(shapes)
        for control, shape in zip(controls, shapes):
            cmds.setRigControlShape(control, shapeType=shape)
        # The rig's controls layer hides its members from playblasts, and this check is made with playblasts.
        cmds.setAttr("rig:controlsLayer.hideOnPlayback", False)
        log("controls: %d, curves per control: %s" % (len(controls), [
            len(cmds.listRelatives(c, shapes=True, type="nurbsCurve") or []) for c in controls]))
        snap("front", "01_front")
        snap("side", "02_side")
        snap("persp", "03_persp")
        snap("top", "04_top")

        cube = cmds.polyCube(width=3, height=3, depth=3, name="solid_cube")[0]
        plane = cmds.polyPlane(width=40, height=40, subdivisionsX=1, subdivisionsY=1, name="solid_ground")[0]
        cmds.xform(plane, translation=(10, -0.5, 0))
        cmds.select(clear=True)
        snap("persp", "05_persp_shaded_surfaces", appearance="smoothShaded")
        cmds.delete(cube, plane)

        for control in controls[COLUMNS:2 * COLUMNS]:
            for curve in cmds.listRelatives(control, shapes=True, type="nurbsCurve"):
                cmds.setAttr(curve + ".overrideColorA", 0.35)
        snap("persp", "06_persp_alpha_second_row")

        cmds.select(controls[shapes.index("Sphere")], controls[shapes.index("Circle")])
        snap("persp", "07_persp_selected", frame=False)
        log("done")
    except Exception:
        log(traceback.format_exc())
    finally:
        cmds.quit(force=True)


# Deferred, so the main window and its model panels exist before anything runs.
maya.utils.executeDeferred(run)
