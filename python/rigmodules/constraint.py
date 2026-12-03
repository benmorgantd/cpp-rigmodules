"""Constraints on a built rig: make one on a control, add a driver, take the last driver off, set the weights. Each
function calls a RigModules command, so each is one undo step. The template is not changed: a rebuild drops them."""

from __future__ import annotations

import maya.cmds as cmds


def create(
    control: str,
    drivers: list[str],
    labels: list[str] | None = None,
    weights: list[float] | None = None,
    constraint_type: str = "Parent",
    name: str | None = None,
) -> str:
    """Makes a constraint on the control and returns the rigConstraint node (the control's name for one with no child plug). A driver
    is "module.name": a module's socket ("layout_00_M_MOD.end") or a control of it ("fkchain_01_M_MOD.a_00_M"). labels and weights each have one entry per driver, or are left out: a label then is the driver's name,
    and the first driver weighs 1 and the rest 0. Two or more drivers make a space_<label> channel per driver on the control."""
    flags: dict[str, object] = {"driver": drivers, "type": constraint_type}
    if labels is not None:
        flags["label"] = labels
    if weights is not None:
        flags["weight"] = weights
    if name is not None:
        flags["name"] = name
    return cmds.createRigConstraint(control, **flags)


def add_driver(control: str, driver: str, label: str | None = None, weight: float = 0.0) -> str:
    """Adds a driver to the control's constraint and returns the constraint. At weight 0 nothing moves. Raises
    RuntimeError for a control with no constraint, a driver on the control's own module, or a label whose channel exists."""
    flags: dict[str, object] = {"driver": driver, "weight": weight}
    if label is not None:
        flags["label"] = label
    return cmds.addRigConstraintDriver(control, **flags)


def remove_driver(control: str) -> str:
    """Removes the control's last driver and returns the constraint. Only the last can go. Raises RuntimeError when it is
    the only one."""
    return cmds.removeRigConstraintDriver(control)


def set_weights(constraint: str, weights: list[float]) -> None:
    """Sets every driver's weight (one per driver, in order, 0 to 1) and keeps the control where it is. Sets no keys."""
    cmds.setRigConstraintWeights(constraint, weight=weights)
