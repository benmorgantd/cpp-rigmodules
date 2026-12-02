# Control constraints: the mayadev rig panel (phase 5 proposal)

A proposal for the author's go-ahead. Nothing in mayadev is changed. It is a branch of that repo (`control-constraints-panel`), and it
follows `design/control-constraints-implementation.md` section 9 (the panel row). RigModules side: branch `control-constraints-investigation`.

## What broke

The old `find_control_space` returned `current` (an index) for a constraint. It now returns `weights` (one per driver) and `current` is -1 for a
constraint space. `cmds.setRigControlSpace` no longer switches a constraint, and `rigmodules.constraint.set_weights(constraint, weights)` does
(for a slot override the first argument is the control's name). A module-owned space (the TwoBoneIk pole) is unchanged: `module` is set,
`constraint` is "" and `current` is the index.

## Call sites

| File | Line | Change |
|---|---|---|
| `py/scripts/bmaya/maya/rigpanel.py` | 42 | `SpaceState` gains `weights: tuple[float, ...]` and `module: str`; `current` stays for a module-owned space |
| same | 185 | build `SpaceState` from `found.weights` and `found.module` |
| same | 190 | `set_space(label, key)` stays for a module-owned space. A constraint space uses the new `set_weights` |
| same | 205 | `cmds.setRigControlSpace` is called only for a module-owned space |
| `py/scripts/bmaya/maya_ui/rigpanel.py` | 223 | the space combo stays for a pole; a constraint space shows a slider per driver |
| `tests/asset/test_maya_rigpanel.py` | 474, 486, 540-612 | the constraint cases switch with `set_weights`, and the `SpaceState` comparison at 550 gains `weights` |
| `tests/core/test_maya_rigpanel_view.py` | 72, 220, 244 | the stub session gains `set_weights`; the `SpaceState` call at 220 gains `weights` |
| `tests/gui/rigpanel/check.py` | 130 | still valid (`createRigConstraint` with `driver` and `label`); add a weight and a slot override case |
| `docs/rigmodules.md` | 49, 71, 72 | add the new commands and `rigmodules.constraint`, and the changed `find_control_space` shape |

## Presenter (`RigPanelSession`)

- `set_weights(weights: list[float], key: bool = False)`: one undo chunk. With `key`, key the control on the previous frame, call
  `rigmodules.constraint.set_weights(space.constraint or space.control, weights)`, then key the current frame. Raises `RuntimeError` for a
  module-owned space, a wrong length, or a weight outside 0 to 1.
- `set_space(label, key)` for a constraint space becomes a convenience: weight 1 on `label`, 0 on the rest, through `set_weights`.
- `add_driver(driver, label=None)` and `remove_driver()` call `rigmodules.constraint`, then `refresh_space()`. The candidate list is
  `rigmodules.query.get_constraint_candidates(control)`, read when the add menu opens, not on every selection.
- `create_constraint(control, drivers, constraint_type, weights=None)` for a control with none.

## View (`maya_ui/rigpanel.py`)

- The header reads "Current Driver" when one weight is 1 and the rest 0, and "Current Drivers" otherwise. It names the drivers by label.
- One slider (0 to 1) per driver, plus the existing key checkbox. A one-driver constraint shows the weight on the module and no slider (it
  has no channel), so the view shows the driver name only.
- A dropdown switches (weight 1 on the pick, 0 elsewhere).
- Add driver (menu of candidates), and remove last (disabled with one driver).
- A create tool: select a control and its drivers, pick the type, optionally set weights.

## Tests (mayadev)

Core view test: the stub records `set_weights` and `add_driver`. Asset test: switch by weight, blend, key, add, remove, and a slot
override. GUI check: the sliders move a control and one undo reverts a switch.

## Not decided

- Whether slider drags key on release (one key per release) or only with the key checkbox. The proposal follows the old behaviour: the
  checkbox.
- Whether the add menu groups candidates by kind (socket, control).
