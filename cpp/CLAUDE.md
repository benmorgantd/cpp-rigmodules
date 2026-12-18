# cpp/: rig architecture, layout and the module gate

Loads when a file in `cpp/` is read. The C++ coding rules (reuse, formatting, naming prefixes, Maya API, attribute lookup, the review checklist) are in `.claude/rules/cpp.md`. **C++ paths here and in includes are relative to `cpp/`**: `maya/shared/RigModule.h` means `cpp/maya/shared/RigModule.h`.

## Architecture

- Custom module nodes are the rig's brain. All transform math happens inside the nodes. `inheritsTransform` is OFF for every control and joint, so DAG parenting does not drive transforms. Never rely on DAG inheritance for results.
- Joints are the main input. A JSON file is the rig template and the main user input. It is read in C++ with nlohmann json. A simple Python command builds the rig from that JSON.
- Module inputs are control world-space matrices and their parent world-space matrices.
- Modules define **child plugs** (child-side attachment inputs) and **sockets** (parent-side attachment outputs). Sockets are world-space matrices, and child plugs are the inputs those matrices connect to. Both are named by the module at creation (for example `start`, `end`).
- The rig is built in two passes:
  1. Create every module separately.
  2. Parent them as defined by the JSON `parentStructure`, which maps child plug to its **DAG parent** socket (D78): a socket with no control fails the build. The optional `matrixParentStructure` names the socket whose matrix a plug follows when that differs, and defaults to the DAG parent. A module hides ik/fk controls through the control's `shown` attribute, never `visibility`, so any control can be a DAG parent.
- **An arm or leg is a TwoBoneIk and an anchored Ribbon (D80, `design/limb-split.md`).** The Ribbon's `start`, `mid` and `end` plugs take the TwoBoneIk's `index_0` to `index_2`, and its `settings` plug hosts its channels on the TwoBoneIk's settings control. The two share no code: the contract between them is the three sockets' worlds and rests and the hosted channel names. The Limb module that did this in one node (D62) was removed in D80 phase 3, and a `"Limb"` entry is a read-phase error that points to the recipe in `docs/modules.md`.
- **ReverseFoot and TwoBoneIk are a coupled pair (D74, `design/reverse-foot.md`).** "The Limb" below, and in the ReverseFoot's code and pages, is the TwoBoneIk the foot is on (the Limb module did the job until D80). The foot hangs from the Limb's `ik` and `end` sockets and feeds its `ikTarget`, so a change to the Limb's blend, sockets, `ikTarget` or inverse changes the foot, and a change to the foot changes where the Limb's end joint reaches. `core/FootSolve` is its math, and `FootSolveTests.cpp` and `test_reverse_foot` hold it. Read `design/reverse-foot.md` and `design/archive/limb.md` section 8 first. The module is built except its perf rig (phase 6): the channels (hosted on the TwoBoneIk's IK handle through the `ik` plug, D85), the toe FK control, the toe and toe tip joints, the plugs, the sockets, the blend from its limb (`ikFkDriver`), and the inverse, which `RigInverse` runs just before the Limb (a pre-pass) for the foot's motion the Limb's handle undoes. A module that follows another's ik/fk blend names it in `ModuleInterface::blendDriver`, and a TwoBoneIk offers `blendSource` (through `TwoBoneIkSolve::makeInterface`).
- Existing modules include Layout, FkChain, FkHierarchy (an FK control for every joint under one root, D71), SingleJoint (a stack of controls whose last drives one joint), Aim, TwoBoneIk, Ribbon and ReverseFoot. Use FkChain and Layout as the reference for new modules. TwoBoneIk is the reference for a module with custom control channels, controls with no joint (derived from the limb joints, D57), an internal child plug (`ModulePlugInfo::followsPlug`) and controls on child plugs that take slot drivers. The Ribbon's ik controls are derived too: `controlCount` of them, spread along its bind joints, with no control joints in the skeleton.
- Mirroring is template data (D28): a `"mirror": true` entry is copied to the other side in the read phase, so modules never see it. A module whose arguments change on the other side (a negated default, say) handles it in `planFromJson` through `ctx.moduleData.isMirror()`, never with a mirror branch in `createModule`.
- Every joint, control, module, constraint and marker is named `<camelCaseName>_##_<L|R|M>_<JNT|CTRL|MOD|CON|MRK>` (D58, D73, `docs/naming.md`). The rules are `core/NamingConvention`: never build or parse a name with string code elsewhere. The layout module is `layout_00_M_MOD`, and a joint outside the convention fails the build. `cmds.renameRigNodes` renames into it.
- A control's animation interface is its keyable, writable channels (D34). A custom channel sets its default to its rest, follows the naming rules in D34, and declares `mirrorCopy` or `mirrorNegate` through `RigPoseScene::setMirrorMode`. `ModuleContract` checks every control's channels.
- Every control carries `controlMarkup` (side, usage), unique per rig (D25). A module's plan declares it in `ModuleInterface::controls` and passes the same values to `createRigControl`. Tools find controls through `RigTraversal`, never by name.
- Control shapes are meshes from a generated library, all fillable (D26). Rings face +X, pointers point down +X, round solids run along +X.

## Gate for new modules

Do not add a new module casually. Before proposing one:

1. State the animator-facing problem it solves.
2. Check whether an existing module, or a small extension of one, already covers it.
3. Write the design (inputs, outputs, child plugs, sockets, attributes, JSON schema impact, export impact, pose/animation library impact, tests) and get sign-off before implementing. The tests are a `ModuleContract` subclass, pose cases and a golden snapshot (see `tests/README.md`).
4. Name what it adds to the long-term maintenance surface.
5. Add many instances of it to the complex performance rig (`tools/perf/perf_scenes.py`, `chain_specs`, `aim_specs` and `limb_specs`) in the same change. Do not run `bench` as part of creating the module: it runs only when the author asks (author, 2026-12-10, D36 amended; never part of the suite). The targets are in `tests/README.md`, "Performance scenes" (D36, amended 2026-11-11: 30 fps for 20 of the complex rig, and within 1.5 times the native floor on the 50-rig scene). Report the fps, and say so when it is below the target. The same goes for a new constraint type.

`module-scaffolder` does the mechanical files once the design is signed off.

## Layout (D13, D22, D23)

```
cpp/                 the C++ root and include root: RigModules.vcxproj + .filters, .clang-format
  core/              Maya-free, flat
  maya/              PluginMain.cpp, ModuleRegistry, CommandRegistry
    modules/         one file pair per module node (FkChain, Layout, SingleJoint, Aim, TwoBoneIk, Ribbon, ReverseFoot)
    commands/        one file pair per MPxCommand (or per closely related set)
    contexts/        interactive tools: an MPxContext with its context and tool command (the skin brush, D65)
    nodes/           every other node: roots, constraint, control
    shared/          code used across those folders: module base, utilities, scene helpers, enums
  include/           vendored third-party headers (nlohmann json)
  x64/Release/       build output (ignored)
```

**Where a new file goes:** no Maya header needed → `core/`. A module node → `maya/modules/`. An interactive tool (an `MPxContext`) → `maya/contexts/`, and the logic it drives goes in `maya/shared/` or `core/` so a script can run it with no mouse. A command → `maya/commands/`, and its node-side logic stays in the node or `shared/` (the command parses flags and delegates, D14). Any other node → `maya/nodes/`. Used by more than one of those folders → `maya/shared/`. A new folder is a layout decision: add it to `SOURCE_FOLDERS` in the layout test and to this map. Every new file is added to `docs/source-map.md`, `cpp/RigModules.vcxproj` and its `.filters`, in the same commit.

**Include rules** (checked by `tests/maya/concepts/test_source_layout.py`):
- `core/` includes only other `core/` headers (by bare name, `"Constants.h"`), the standard library and `<nlohmann/json.hpp>`. Never Maya, never `maya/`. Bare names keep `core/` self-contained if it becomes its own library.
- `maya/` includes every project header by its path from `cpp/` (`"core/Constants.h"`, `"maya/shared/RigModule.h"`), including headers in its own folder. The include line says where the header lives.
- `cpp/` (the project dir) and `cpp/include/` are on the include path. There is no separate core library yet: both folders build into the one `.mll`.

**Build speed (D60):** compiles are parallel (`/MP`) and each of `core/` and `maya/` has a precompiled header (`CorePch.h`, `MayaPch.h`), force-included by the project. A full rebuild takes about 20 s. After editing a PCH header expect its folder to recompile.

## Node types and MTypeIds

`rigRootModule` 0x00218, `fkChainModule` 0x00218B, `layoutModule` 0x00218C, `aimModule` 0x00218D, `rigConstraint` 0x00218E, `twoBoneIkModule` 0x00218F, `lookRoot` 0x002190, `ribbonModule` 0x002191, `fkHierarchyModule` 0x002193, `reverseFootModule` 0x002194, `singleJointModule` 0x002197, `rigGuide` 0x002198, `rigDraw` 0x002199, `rigPoseSolver` 0x00219A, `rigFixup` 0x00219B, `rigRemap` 0x00219C, `rigControlNode` 0x0013B5C0. 0x002195 is `rigCollision`, parked on the `collision` branch (D79): do not reuse it. Check this list before picking an id for a new node. Retired, never reuse: 0x00219 (`assetRootModule`, merged into the rig root by D54) 0x002192 (`limbModule`, removed by D80) and 0x002196 (`rigPushOut`, removed with D102, which reversed D79).

## Commands

Name API functions and commands in verb pairs: get/set for scene data (`getRigControls`, `setControlShape`), save/load for files this system owns (`saveRigControlShapes`, `loadRigControlShapes`), import/export for data going to or from other tools or formats, and `mirror` for copying one side onto the other (`mirrorRigControlShapes`). Every command follows the shape in D14, with `JointMarkupCmd` as the reference. The full command list is in `docs/commands.md`.
