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

### Two defects found in a GUI session (2026-12-02)

Both are in the view, found by the author testing solomon in Maya. Both were then applied in mayadev (uncommitted there, 2026-12-02): every Space reload goes through one zero-delay timer (`queue_reload_space`), the sections sit in a `QScrollArea`, and the add menu no longer reads `candidate.kind`. The view tests gained a release test and a scroll test.

1. **Crash when a driver slider is released** (twice, on the upper arm's "space" sliders; setting the same weights in the channel box does not
   crash). The Maya crash dump is an access violation inside `Qt6Widgets.dll`, with the `RigModules.mll` plugin loaded but not at the crash
   address, so the plugin is not the crash site. Probable cause, read from the code and not reproduced: `_on_weights_changed`
   (`maya_ui/rigpanel.py` 269-272) runs from the slider's `sliderReleased` signal and calls `reload_space()`, which deletes and rebuilds
   every slider while that signal is still being delivered. The fix is to leave the signal before rebuilding: queue the reload
   (`QTimer.singleShot(0, self.reload_space)`) and take the old widgets out with `deleteLater()`. Any other `reload_*` call made from a
   widget's own signal needs the same. A stack from the dump (WinDbg) would confirm it. A GUI check belongs in the tests: release a
   slider on a three-driver space and expect no crash and the new weights.
2. **The panel is squeezed when the dock is short.** The five collapsible sections sit in one `QVBoxLayout` (`rigpanel.py` 61-70) with no scroll
   area, so Qt shrinks the children to their minimum heights and clips the overflow. Wrap the sections in a `QScrollArea` with
   `setWidgetResizable(True)` (the pattern in `tool_registry_editor.py` 156-157), keep the stretch inside the scrolled widget, and give the dock a
   minimum height.

### Add Driver menu: first pass, needs a rework (author, 2026-12-02)

Found testing solomon in Maya. The add menu is one flat `QMenu` of every `module.name` id. On solomon that is about 400 entries in six columns,
and the menu fills the screen. To adjust later:

- **Search:** a filter field that narrows the list as you type.
- **Grouping:** a scrollable tree, targets grouped by module (`arm_00_L_MOD` and its entries under it), instead of a flat list. The id's
  module part is the group and its name part is the leaf.
- **Size:** a small popup or dialog with a fixed height and its own scroll bar, never a screen-high menu.
- **Noise:** the list carries `index_N`, `bind_N` and `start` / `end` entries of every module. Consider hiding the index and bind entries by
  default, or sorting controls ahead of sockets.

RigModules returns the flat id list and needs no change. This is all in `maya_ui/rigpanel.py` (the add-driver menu code). Nothing is decided.

### Add Driver picker: second pass (proposal, author's notes 2026-12-02, not decided)

Replaces the menu with a picker dialog. Search, then pick from per-rig, per-side trees.

**Layout**

```
[ search...                 ]  [L][C][R]  [Module type v]  [x Hide index/bind]  [ ] Sockets  [Expand][Collapse]
-------------------------------------------------------------------------------------------------
v rig: solomon                                                                        37 of 412
  | Right (red band)      | Center (yellow band)   | Left (blue band)      |
  | v arm_00_R  TwoBoneIk | v spine_00_M  Ribbon   | v arm_00_L  TwoBoneIk |
  |    [] wrist  [] elbow |    [] spine_00 ...     |    [] wrist ...       |
v rig: prop_sword  (collapsed)                                                         3 of 20
-------------------------------------------------------------------------------------------------
Suggested: chest, head, root, (mirror's drivers)         status: 2 selected         [Add 2] [Close]
```

- One search field filters every rig at once. Tokens are AND, case-insensitive, matched against `rig module type side usage name`, so
  `arm L wrist` and `ribbon spine` both work. A module whose name matches shows all its entries, and a module with no match is hidden.
  A rig with no match collapses and shows `0 of N`.
- The side buttons toggle a column's visibility, not a row filter, so a hidden column gives the others the width. The module type
  filter is a multi-select list of the types present.
- One scrolled column of rig sections (collapsible, header with the rig name and a match count). Each section has three trees: Right,
  Center, Left (the order as the animator sees the character). Each tree is module rows (name without the `_MOD` suffix, a type badge)
  with entries under them. Controls sort ahead of sockets, sockets are dimmed with a socket icon.
- Column header carries a colour band. Each entry row has a swatch of its control's colour (a socket has none and shows the side colour).
- Trees take their full height (no inner scroll) so there is one scroll bar, not nested ones. Modules start collapsed, and searching
  expands the matching ones, then restores the previous expansion when the field clears.
- Double-click or Enter adds one driver. Ctrl and Shift select across the trees, `Add N` adds them in order as one undo chunk. The
  dialog stays open so several drivers go in one visit. A target that is already a driver shows a tick and cannot be picked.
  A driver the control cannot take (cycle, own module) is not listed, as now.
- The tooltip on a row is the full id (`rig:module.name`).

**Structure (mayadev)**

| Piece | Where | Holds |
|---|---|---|
| `DriverEntry`, `parse_query`, `matches`, `group_by_rig_side_module` | `bmaya/core/driver_catalog.py`, Maya-free | the search and grouping, tested without Maya |
| `RigPanelSession.driver_entries(control)` | `bmaya/maya/rigpanel.py` | joins the candidate ids with module type, side and colour |
| `DriverPicker` (a `QDialog`, a `QStandardItemModel` per rig, three `QSortFilterProxyModel` per rig) | `bmaya/maya_ui/driver_picker.py` | the view only |

The proxies filter by side (one per column) and share one query. Theme comes from `bmaya.maya_ui.theme`. Nothing rebuilds a model inside a
view signal handler (the slider-release crash above): an add queues its reload, and old widgets go through `deleteLater()`.

**Data: what exists and what does not**

- Exists today with no RigModules change: `get_rig_controls(rig_root)` gives `module`, `module_type`, `side`, `usage` for every control.
  The id's module part gives a socket's module and the node name carries its side. The control colour is read from its shape override.
  Open: a module that has sockets and no controls is not in `get_rig_controls`, so its type needs a module query (check whether one exists).
- Does not exist: **candidates across rigs.** `RigConstraintNode::getCandidates` lists only the control's own rig (`findModuleRigRoot`,
  `Constraints.cpp` 550-560). `resolveSocket` already takes `namespace:module.socket` (`design/attachments.md` 21), so a driver on another
  rig can be created, but nothing lists them and the cycle check does not span rigs (a rig attached to this one, `parent:`, is downstream of it).
  This needs a RigModules change: a candidates flag or command for the scene's rigs, with the cross-rig cycle check, a test, and a
  decision entry. Until then the picker shows the one rig, and the rig sections are already in place for the rest.

**Further search and usability proposals**

1. **Suggested row** above the trees: the drivers the mirror control already has (mirrored), the module's parent-side controls, and the rig's
   root, COG, chest and head. Plus recently used drivers (kept in `QSettings`).
2. **Use selection:** `Add from selection` takes the controls selected in the viewport. Fastest path when the animator can see the target.
3. **Reveal:** selecting a row selects that control in the viewport (a checkbox, default off) so you can confirm which control it is.
4. **Add to mirror too:** a checkbox that gives the mirror control the mirrored driver (`RigControl.mirror`). Public behaviour (it changes a
   second control), so it is off by default and open: how a socket driver mirrors.
5. **Noise:** `index_N`, `bind_N` and `start` / `end` hidden by default behind the "Hide index/bind" box. A "Sockets" box shows or hides
   sockets as a class.
6. **Keyboard:** Ctrl+F or typing focuses the search, Down moves into the first tree, Esc clears the search and then closes.
7. **Remembered state:** dialog size, the side toggles, the type filter and each rig's collapsed state.
8. **Status line:** `37 of 412 shown, 2 selected, 2 rigs`.

**Tests:** core tests for `parse_query` and `matches` (tokens, side, type, a module-name match showing its children), grouping, and the
sort order; a view test with stub entries (three rigs, filter, multi-select adds in order, a driven target is not pickable, an add queues
its reload); a GUI check in Maya for the picker on solomon (the GUI Maya PySide traps in memory: build actions explicitly, no `widget.style()`).

**Author's answers (2026-12-02)**

1. Cross-rig: single rig first. The rig sections are built in, and listing other rigs is a later RigModules change (all rigs, or the
   `parent:` chain, with the cross-rig cycle check) that is not designed here.
2. Metadata: derived in mayadev from `get_rig_controls` and the shape colour. `ConstraintCandidate` stays one-form (D91).
3. First build takes proposals 1 (Suggested row), 2 (Add from selection) and 4 (Add to mirror too, off by default). Proposal 3 (reveal)
   is left out.

**Built in mayadev (2026-12-02, branch `control-constraints-panel`, uncommitted there).** `core/driver_catalog.py`, `maya_ui/driver_picker.py`,
`RigPanelSession.driver_catalog` / `add_drivers` / `selected_controls`, and the panel's Add Driver button opens the dialog (the old menu is
gone). It stays open after an add. Tested: 24 core tests, the picker over a fake session (43 view tests in the file), and the session on a real rig
(57 asset tests in the file), all passing. Not verified: a GUI Maya session on solomon, and the control colours (the test rig's controls have no
colour override, so the swatches there fall back to the side colours). Differences from the proposal: the trees are rebuilt from the core's
groups on each search (debounced) and not filtered by proxy models, and the rig sections' collapsed state and the type filter are not remembered.
Findings:

- A driver's `source` in `getRigConstraints` names a socket by its index entry (`spine_00_M_MOD.index_1`), and the candidates list both that and
  its alias (`end`). A socket driver is therefore marked "already a driver" under its index id only, and `end` still looks addable. A fix is on the
  RigModules side: a candidate that carries its canonical id (not designed here).
- `find_control_space` reports no space for a constraint with a single driver, so the panel's Space section, and with it the Add Driver button,
  is not shown for such a control. Existing behaviour, not changed. The mirror step uses `get_rig_constraints` for that reason.

**Resolved while building:** the dialog stays open. A socket driver mirrors to the same socket of the module its controls mirror into (read from
the controls' mirror links, never from names), and a module with sockets and no controls is Center with no type, so the type filter hides it.

## Tests (mayadev)

Core view test: the stub records `set_weights` and `add_driver`. Asset test: switch by weight, blend, key, add, remove, and a slot
override. GUI check: the sliders move a control and one undo reverts a switch.

## The driver catalog (D91): what else changes

A driver is `module.name`, one form, so a candidate has an `id` and no `kind` (`ConstraintCandidate.id`). A control is a driver as
`module.spine_00_M` (its name without the type suffix), a socket as `module.end`. The template key `socket` inside a driver is now `driver`.
Checked against the mayadev checkout (nothing edited):

| File | Line | Change |
|---|---|---|
| `py/scripts/bmaya/maya_ui/rigpanel.py` | 283 | `candidate.kind` is gone: the menu text is `candidate.id`. If the add menu should still separate sockets from controls, group by whether the id's name is a socket the module lists, or leave one flat list |
| `tests/core/test_maya_rigpanel_view.py` | 78 | `ConstraintCandidate("spine_00_M_MOD.end", "socket")` and `("rig:head_00_M_CTRL", "control")` become one-argument ids: `ConstraintCandidate("spine_00_M_MOD.end")` and `ConstraintCandidate("spine_00_M_MOD.head_00_M")` |
| `tests/core/test_maya_rigpanel_view.py` | 249 | the assertion on the menu text drops the kind |
| `tests/asset/test_maya_asset_tools.py` | 1572 | the template driver key `"socket"` becomes `"driver"` |
| `tests/asset/test_maya_rigpanel.py` | 625 | the extra candidate is now a catalog entry of a module (`fkchain_01_M_MOD.<control>`), not only a socket: the `next(...)` filter still finds one, but check what it expects of the id |
| `docs/rigmodules.md` | 74 | "The drivers a control may be given" stays true: add that an id is `module.name` and has no `kind` |
| `docs/mayadev.md` (this repo) | 18 | `ControlSpace` gains `weights`, and `current` is -1 for a constraint space |

`py/scripts/bmaya/maya/rigpanel.py` needs no change for D91: it passes the ids from `candidates()` back to `add_driver` unchanged.

## Not decided

- Whether slider drags key on release (one key per release) or only with the key checkbox. The proposal follows the old behaviour: the
  checkbox.
- Whether the add menu groups candidates (a flat list of `module.name` ids is what RigModules returns).
