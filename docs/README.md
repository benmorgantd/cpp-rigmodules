# Documentation

What each RigModules page covers. `README.md` and `docs/` describe what the system does now, for people using it. `design/` records why it is built this way, for people changing it (D21). How the docs are kept current is in [`CLAUDE.md`](CLAUDE.md) in this folder.

| Page | Covers |
|---|---|
| [`../README.md`](../README.md) | What the project is, requirements, build, quick start, repo layout, links |
| [`templates.md`](templates.md) | Template file format: every key, required or optional, defaults, allowed values, `parentStructure`, constraints, mirroring, validation rules |
| [`naming.md`](naming.md) | The naming convention for joints, controls, modules and constraints, where each name comes from, and how to rename into it |
| [`commands.md`](commands.md) | Every Maya command: syntax, flags, objects, behaviour, undo, errors |
| [`modules.md`](modules.md) | Every module: `moduleType`, `moduleArgs`, joints, controls, child plugs, sockets, behaviour |
| [`controls.md`](controls.md) | What every control carries: markup, shapes and the axis convention, the shape file format, mirroring shapes |
| [`skinning.md`](skinning.md) | Skin weight files: what they match on (joint markup, `meshId`, topology), how loading works, the file format |
| [`skin-brush.md`](skin-brush.md) | The skin weight brushes: layers, one stroke step by step, undo, the `smooth`, `restDelta` and `restEdge` operations, limits, tests, adding a brush |
| [`looks.md`](looks.md) | Looks: `setRigLook`, the `lookRoot` node, what a swap deletes, the report and the fallbacks when weights no longer fit (D70) |
| [`attachments.md`](attachments.md) | Attachments: `parent:` ids in a template, `parentRig`, what a rig that follows another rig does, and what the animator sees |
| [`skeletons.md`](skeletons.md) | Skeleton files: what makes two skeletons the same, the skeleton hash, the file format |
| [`guides.md`](guides.md) | Skeleton guides: the pins, joints and nodes of a guide set, the guide kinds, the orientation rules, naming, making a skeleton and markers from guides, the guide file, presets |
| [`markers.md`](markers.md) | Markers: the file, the markers hash and what it stamps, authoring on locators, mirroring, how a build uses them |
| [`push-out.md`](push-out.md) | Push out: the `collisions` list, the capsule, what the solve does, the mirror and the inverse, and the show, get and hide display commands |
| [`pose-solver.md`](pose-solver.md) | Pose solver: the `poseSolvers` list, the `rigPoseSolver` and `rigFixup` nodes, poses and combos, the pose file, mirror, the inverse and authoring poses with ghosts |
| [`remap.md`](remap.md) | Remap: the `remaps` list, the `rigRemap` node, channels, curve interpolation, how outputs are wired, and `getRigRemap` |
| [`library.md`](library.md) | The pose and animation library: control data vs skeleton data, the folders, the ControlAnim file, the paths to the engine |
| [`architecture.md`](architecture.md) | The code: layers, source map, plugin startup, the module node layers, the two-phase build, evaluation, the command shape, file format versioning, the inverse solve, and recipes for adding a module, command or format |
| [`source-map.md`](source-map.md) | Every file in `core/` and `maya/`, the Python package, the `design/` pages and the tools, one row each. Search it before searching the repo |
| [`python.md`](python.md) | The `rigmodules` Python package: installing it with `RigModules.mod`, and every function |
| [`mayadev.md`](mayadev.md) | The sibling mayadev repo as a consumer: which commands and `rigmodules` functions it calls, how to find its call sites, what to check before changing a name it uses |
| [`../tests/README.md`](../tests/README.md) | Running tests, case-file formats, where new tests go |
| [`../design/README.md`](../design/README.md) | Which design page to read, and its state |
| [`../design/decisions.md`](../design/decisions.md) | Design decisions and their reasons: the Index, and the entries in `design/decisions/` |
