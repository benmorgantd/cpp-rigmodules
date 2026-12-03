# The driver catalog: every module publishes what a constraint may follow

**Status:** Built 2026-12-02 (rollout steps 1 to 4: every module publishes a catalog, an FkChain, FkHierarchy or TwoBoneIk (FK lower and end) control may follow an earlier control of its own module, the inverse follows it). Decision: D91. Amends D90. Follows `control-constraints-implementation.md`.

## 1. What this changes and why

D90 says a driver is "a socket or any control", written `module.socket` or a `[side, usage]` selector. That has three costs:

- A driver is a **parent socket**, the module-hierarchy word (D78), so a constraint reads the hierarchy's outputs. Joints that are not sockets, and controls, need their own paths.
- A control driver is read from the control's `worldMatrix`, so a control on the target's own module is refused (a DG cycle), and the controls of a module can never constrain each other.
- Control drivers never reached the template, and joints were scoped out (`control-constraints-implementation.md` 4.3).

D91 replaces the driver reference with a **catalog** each module publishes. Parent sockets and child plugs keep their one meaning (the hierarchy). A driver and a target are constraint words.

## 2. The catalog

Every module has three parallel output arrays, written in the same compute that writes its other outputs:

| Attribute | Type | Holds |
|---|---|---|
| `driverName` | string array, static (written at build) | The entry's name, owned by the module |
| `driverWorld` | matrix array, output | The entry's world matrix this evaluation, after the module's own overrides |
| `driverRest` | matrix array, output | The entry's rest world matrix |

An entry is **every control of the module, every bind joint that has no control of the module's own to stand for it, and every parent socket the module exposes**. A driver is written `module.name`, one form, in the template (`"driver"`), in `createRigConstraint` and `addRigConstraintDriver`, and in `getRigConstraintCandidates`.

- **Names** come from one shared function, never from module code (author, 2026-12-02): a control or joint entry is the node's `<name>_<number>_<side>`, its name without the type suffix (`spine_00_M` for `spine_00_M_CTRL`, `a_00_L` and `a_00_R` for a module with both sides; side kept, author 2026-12-02), and a socket entry is the socket's own name (`end`). A name is unique within the module, and one that appears twice is a build error. Names are public API (D32): a rename of a control or joint renames its entry.
- **One entry for a control and its joint** (author, 2026-12-02): in an FK module a control and its joint hold the same matrix, so the entry is the control's. A joint with no control standing for it (a bound joint a module derives, a twist joint) is its own entry.
- **Sockets stay drivers** (author, 2026-12-02), so `layout_00_M_MOD.end` stays valid and every existing driver string and fixture keeps working. The `socket` key in a template driver becomes `driver`.
- **As built in step 1b (departure from the list above):** the catalog arrays hold controls only. Parent sockets stay on `outputSocketMatrix` and are not copied into `driverWorld`, so a socket has one source. A driver `module.name` resolves the catalog name first, then the socket name. `getRigConstraintCandidates` lists the module's sockets, then its catalog entries, each as `module.name`, with no `kind`. A report's `source` is `module.name`; a socket with several names reports its first. The inverse reads catalog entry `i` as socket `i`, which holds while entry `i` is slot `i` (FkChain, FkHierarchy, Layout, SingleJoint). Every module publishes entries after step 3.
- **As built in step 3, TwoBoneIk:** six entries in slot order (the three FK controls, then the IK handle, pole and settings), each the control's own world and rest. An FK entry is the FK control's world, which at blend 1 differs from the blended limb joint that socket `index_N` carries, so the two are not the same driver. The inverse reads a limb FK entry as no motion and warns, since it reads a catalog entry as the socket of the same index everywhere else. The IK handle, pole and settings entries equal their sockets.
- **As built in step 3, Ribbon:** one entry per control in slot order (ik, tweakers, then fk for fkStyle), each the control's own world and rest. An anchored ribbon has its interior ik controls and tweakers. At the ends of a plain or fkStyle ribbon the socket follows the first and last bind joint, so entries 0 and last are not those sockets: the inverse reads them as no motion, as it does the TwoBoneIk limb FK entries.
- **As built in step 3, Aim:** three entries in part order: the aim joint, the target control, the up control. The aim joint has no control, so by the rule above it is its own entry, and it holds the solved joint world. The target and up entries are their controls' worlds. Entry `i` is socket `i`, so the inverse needs no exception.
- **As built in step 3, ReverseFoot:** one entry, the toe FK control (`toeFK_00_L`), written with the toe stage's outputs from the same solve. The toe and toe tip joints stay sockets only: the toe is a blend of the FK and IK toes and has no control of its own, so a constraint reads it as `toe` and `toeTip`. The foot's other controls are the TwoBoneIk's handle, which hosts its channels, so the foot has no control without a child plug and no slot override. The entry is the `toeFk` socket's world, not socket 0 (the ankle), so the inverse reads this entry as that socket.
- **Shared compute paths.** `computeChainOutputs` already has the world of every slot in hand (`writeSolvedSlot` writes it as the joint OPM and the socket). The catalog adds one more write per slot from the same value, and `driverRest` copies the rest worlds the module already reads as inputs. No second solve. For a module whose controls and joints differ (TwoBoneIk, Ribbon, Aim), each module writes its own entries in its own solve. That is why the rollout is one module per commit (section 6).
- **Cost** is accepted and not designed around (author, 2026-12-02): an extra matrix write per entry per evaluation. One `bench` when the first module lands.

## 3. A module constraining its own controls

A control with no child plug already takes drivers on its module (`slotDrivers`, phase 4a). Today a driver on the same module is refused, because it would connect the module's output to its own input. With a catalog:

- **A same-module driver is not a connection.** It names an entry of the module's own catalog and is resolved inside the compute, from the worlds the module has just solved. Maya's graph never sees it, so there is no DG loop.
- **Order.** The shared override step applies slot overrides in dependency order. A driver entry's value is the world after its own override, so a chain of overrides works.
- **Cycle check, in `core/`, Maya-free.** The module declares, per control, its natural parent control (an FkChain control's parent is the control before it). A slot override adds an edge from each of its same-module drivers to the target. A cycle, or a driver that is a descendant of its target, is refused at template validation and in the commands. This is a small graph over one module's slots, in place of phase 4b's whole-rig graph.
- **As built in step 2 (simpler than the graph above):** both modules solve their controls in slot order and a control's parent always has a lower slot, so "solved before" is "has a lower slot". A slot driver names an entry with a lower slot than its target, or the template and the commands refuse it. That one comparison covers a cycle and a descendant (a descendant always has a higher slot), so there is no graph and no reordering. Refused too: a sibling with a higher slot, which a graph could have ordered first. An own-module driver is stored as `slotDriverInternal` (the entry's index) on its element, with `slotDriverMatrix` and `slotDriverRest` left alone. Compute fills its motion from the worlds it has solved (`SlotOverrideSolve::setInternalMotion`). The commands read it from `driverWorld` and `driverRest`. **As built in step 4:** the inverse follows it. `ModuleInverse::solveChain` keeps each control's solved motion and fills an own-module driver's motion from it, as compute does, so the controls come back through the override with no warning. The joint entries a driver can name from another module stay as they were: a TwoBoneIk limb FK entry and a plain or fkStyle Ribbon end entry are a control's world that the joints don't carry (the FK control is hidden in IK, the end control is derived), so they read as no motion and the solve warns.
- **No control depends on its children (author, 2026-12-02).** In an FkChain, `fk_2` is a child of `fk_1`, so `fk_1` cannot be driven by `fk_2`. The check above refuses it. The spine case, a middle control that shares its neighbours' space, is an IK control driven by the two around it (Ribbon or TwoBoneIk controls, which are derived and arrive in section 6).
- **External drivers** (another module's entry) connect as today: `driverWorld[i]` and `driverRest[i]` of the other module into the `slotDrivers` elements. The phase 3 loop check (`DownstreamPlugs`) is kept for them.
- **Refused, accepted (author, 2026-12-02):** a control **with** a child plug and a same-module driver. Its constraint is a separate node, so the driver would be a connection from its own module back into the module's plug. That control is the root of its module (everything else on the module is itself or downstream of it), so for FkChain, FkHierarchy, SingleJoint and a single-control module the driver would be a real cycle, not only a graph-level one. A control that has a child plug is still constrained from other modules, as now. The one case lost is a module with several child plugs where one plug's control could follow a sibling that does not depend on it (a TwoBoneIk handle following its own start control). It would need the plug path moved into the module's compute, and nothing needs it.

## 4. What is rewritten

| Where | Change |
|---|---|
| `ModuleInterface` (core) | lists its driver names, from the controls, bind joints and sockets it already declares |
| Template validation | a driver is `module.name` checked against that list. `socket` is replaced by `driver`. The control selector form (never built) is dropped |
| `RigModuleWithControlsNode` | the three attributes, with `attributeAffects` from every control input, child plug input and `slotDrivers` to `driverWorld` and `driverRest` |
| `computeChainOutputs`, `writeSolvedSlot` | write `driverWorld` and `driverRest` from the worlds the solve already has |
| `SlotOverrideSolve::read`, `apply` | a same-module driver reads the module's in-memory worlds, in dependency order |
| `SlotOverrideScene`, `Constraints.cpp` | resolve `module.name` to `driverWorld[i]` and `driverRest[i]`, or to an internal reference |
| `getRigConstraintCandidates`, `getRigConstraints` | candidates from the catalog. `ConstraintDriver.kind` and the candidate `kind` go (the id is one form) |
| Inverse (`RigInverse`) | a joint or socket entry is followed, since the inverse has the joint pose. A control entry from another module still reads as no motion and warns. A same-module driver is solved in dependency order |

## 5. Public names

Added: `driverName`, `driverWorld`, `driverRest` on every module, the template key `driver`. Removed: the template key `socket` inside a driver, and the control name as a driver id (a driver is `module.name`, so a control is `module.spine_00_M`). **Impact:** templates, `createRigConstraint` callers (including mayadev's `rigmodules.constraint` and the panel's candidate kinds), saved poses (none, no control or channel name changes). Nothing is migrated (author: no backward compatibility).

## 6. Rollout

1. **Catalog on FkChain, FkHierarchy, Layout and SingleJoint,** `driver` key, `module.name` in the commands and the template, candidates from the catalog. The existing constraint and slot-override tests move to the new key.
2. **Same-module drivers** on FkChain and FkHierarchy: the `core/` graph, the dependency-ordered apply, template validation.
3. **The other modules, one commit each:** TwoBoneIk, Ribbon (its ik controls), Aim, ReverseFoot. A module that also has controls with no child plug gets slot overrides then (the deferred 4c).
4. **Inverse** for same-module drivers and joint entries.
5. **Docs, mayadev proposal** (candidate ids, no `kind`), one `bench`.

## 7. Open questions

Answered by the author on 2026-12-02: names are `<name>_<number>_<side>` and unique within the module (section 2), sockets stay entries, a control and its joint are one entry (the control), and the same-module refusal for a control with a child plug is accepted (section 3).

**Still open:**
1. ~~Controls on both sides~~ Answered 2026-12-02: the side stays in the name (`a_00_L`, `a_00_R`), so such a module has no collision. A driver is `module.spine_00_M`, and a control's own name minus its type suffix.
2. **Attribute-level loops.** Two modules that each drive a control of the other, through different elements, may still form a Maya loop (a graph is checked per attribute). Step 1 of the rollout probes it. If it loops, the catalog splits into a pre-override array and a final array, as the ReverseFoot's outputs did.
