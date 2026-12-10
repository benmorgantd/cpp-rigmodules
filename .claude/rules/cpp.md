---
paths:
  - "cpp/**"
  - "tools/generate_control_shapes.py"
---

# C++ rules: reuse, formatting, naming, Maya API

Loaded when working under `cpp/`. The architecture, layout, include rules and module gate are in `cpp/CLAUDE.md`. The C++ review checklist is at the end of this file.

## Reuse and complexity control

Complexity grows through duplication and one-off special cases. Resist both.

### Look before you write

1. Before writing any helper, search `maya/shared/Utilities.h`, `maya/shared/RigModule.h` and `core/` (and their implementations) for existing functionality.
2. If something close exists, **reuse it**. If it nearly fits, **make a small, backward-compatible edit** (new overload, optional parameter, clearer name) instead of writing a parallel version.
3. Only write a new shared function when nothing close exists. Put it in the right shared location, not inside a module.
4. When you reuse or edit a shared function, check its other callers so you do not change their behavior.
5. In your change summary, state what existing code you reused or extended and why a new function was needed, if one was added.
6. **Shareable helpers are shared when written, not after their third copy** (author, 2026-11-09). A helper that isn't about one feature's own concepts goes straight into the shared layer, even with one caller: finding nodes, joints or meshes, namespaces, DAG and history walks, components, file IO, flag parsing, report display. It goes in `maya/shared/Utilities.h` under the class for its topic (`DagUtils`, `MeshUtils`, `CommandUtils`, ...), or in the shared file that owns the topic (`JointMarkupScene` for joints by markup, `RigTraversal` for walking a rig), or `core/` if it needs no Maya. Only logic about the feature itself (a skinCluster's undo state, a module's math) stays file-local. Before finishing, list every anonymous-namespace helper the change added and say why each one isn't shareable.

### Structural practices

- **Rule of three, for feature logic only.** Logic about one feature may be duplicated twice before it is extracted. Scene and utility helpers never are: see step 6 above. Do not invent shared APIs nobody calls.
- **One home per concept.** Each piece of logic, constant, and string lives in exactly one place. Shared code goes in the shared layer. Module-specific code stays in the module.
- **Modules stay thin.** A module declares its attributes, child plugs, and sockets, then delegates to shared code for common behavior. If two modules share behavior, move it up to `maya/shared/RigModule.h` or `maya/shared/Utilities.h` (or `core/` when it needs no Maya) instead of copying.
- **Prefer composition and data over inheritance and branching.** Avoid deep class hierarchies and long `if (moduleType == ...)` chains. Extend through shared helpers and the `ModuleRegistry`.
- **Consistent patterns.** A new module should look like the existing ones (FkChain, Layout). If you need to break the pattern, say why. If the pattern itself is wrong, propose changing it everywhere rather than diverging once.
- **Small, single-purpose functions** with clear inputs and outputs. Avoid functions that need many flags to behave differently.
- **Minimize surface area.** Keep things private or file-local by default. Every new public function, attribute, or JSON key is a long-term commitment.
- **No dead or speculative code.** No unused parameters, "just in case" options, or commented-out blocks. Delete what is not used.
- **Avoid new dependencies** unless they clearly pay for themselves. Ask first.
- **Document why, not what.** Comment non-obvious decisions, invariants, and Maya quirks. Do not narrate obvious code.
- **Comments explain themselves** (author, 2026-11-26). Say the reason in the comment, in a sentence or two, so a reader never has to open `design/` to follow the code. Never cite a decision id (`D52`) as the reason: an id means nothing without the page. If the full history matters, name the design page (`design/limb.md`) after the reason. Decision ids belong in commit messages and `design/`.
- **Refactor with the change, not after.** If adding a feature exposes duplication or awkward structure, fix the structure in the same effort or flag it explicitly. Do not leave it for "later."

### Complexity checks

When a change adds notable complexity, call it out and justify it: a new shared function, a new attribute on an existing module, a new JSON key, or a new special case. If a simpler path exists, take it or present it as an alternative.

## Code conventions

### Formatting
Every curly bracket goes on its own new line (Allman), with no exceptions. This includes functions, control flow, namespaces, classes, lambdas, empty bodies (`X::X()` then `{` and `}` on their own lines), and multi-line initializer blocks. A braced init list that fits on one line is a value, not a block, and stays inline: `int v{ 1 }`, `foo(a, {}, b)`, `{ attr, 0.0 }`. `test_source_layout.py` checks this.

Indentation is tabs. `cpp/.clang-format` encodes these rules (Allman, tabs, a parameter list that doesn't fit on one line goes one parameter per line, sorted includes).

**Includes** are grouped in blank-line-separated blocks: the file's own header first, then project headers, the standard library and Maya, in whatever groups the file already uses. Each block is sorted alphabetically, ignoring case. `test_source_layout.py` checks the order. Select the include lines and run Format Selection to sort them. Do not run it over whole files yet: it would also re-align hand-formatted code. Use it on new code or a selection.

```cpp
if (status != MS::kSuccess)
{
    return status;
}
```

### Naming

| Kind | Convention | Example |
|---|---|---|
| `MObject` | `o` prefix | `oMyName` |
| `MPlug` | `p` prefix | `pMyPlug` |
| `MFn*` function sets | `fn` prefix | `fnMyMfn` |
| Module attributes | `a` prefix | `aMyAttributeName` |
| Module files and classes | `<Name>Module.h/.cpp`, class `<Name>ModuleNode` (D53). The template `moduleType` stays `<Name>`. | `AimModule.cpp`, `AimModuleNode`, `"Aim"` |

### Maya API rules

- **Pass lvalue MObjects to non-const `MObject&` parameters.** `MPlug::child(MObject& attr, MStatus*)` does not accept a temporary, so `pElement.child(fnModule.attribute("name"))` fails with E0304. Look the attribute up on its own line into a named `oAttrName` variable, then pass that variable. This applies to any Maya API function taking a non-const `MObject&`, including the result of `fnNode.attribute(...)` and `MFnAttribute::create(...)`. Check the header signature before nesting a call as an argument.
- Always capture and check `MStatus`. Use the project's existing error-handling macros or patterns rather than inventing new ones.
- **Short flag names:** `MSyntax::addFlag` rejects a short name longer than 3 letters, and the flag then silently never registers. Wrap each `addFlag` in `CHECK_MSTATUS`.
- In `initialize()`, every attribute needs create, add, and `attributeAffects` handled together. Missing `attributeAffects` is a common silent bug, so check it on every new attribute.
- In `compute()`, group plug reads and writes by purpose and avoid re-querying the same plug.
- Keep `compute()` free of allocations and string lookups. Resolve plugs and attributes outside the hot path where possible.

### MEL (author, 2026-12-10)

No MEL anywhere (code, docs, `design/`, comments, tests, command examples, commit messages, replies), with one exception: an **Attribute Editor template**.
- Maya finds a template only as the global MEL procedure `AE<nodeType>Template`, so it ships as a real file, `scripts/AE<nodeType>Template.mel`, which `RigModules.mod` puts on `MAYA_SCRIPT_PATH`. Never embed MEL in C++ or Python.
- A Python route to a template has not been confirmed to exist (no search was made): look before adding a second template.
- MEL cannot read `RigAttr` or `RemapAttr`, so a template writes its attribute names out, and a test in `tests/maya/concepts` holds them to the constants (`test_remap_template.py` is the example).

### Shared constants and attribute lookup

- Shared attribute names are string constants in `core/Constants.h` (namespace `RigAttr`). Node type names live in the `NodeCreateCommands` namespace.
- Maya's own attributes: use the API's static `MObject` where one exists (`MPxTransform::translate`, `MPxTransform::offsetParentMatrix`, `MPxNode::message`). Joint attributes with none are in `MayaAttr`. The attributes of a node type that one scene file owns (display layer, object set, skinCluster) are file-local constants there.
- Module-level code uses the module's own static `MObject` attributes. Shared rigmodule code looks attributes up by name (`findAttr`) and uses string-based `findPlug`.
- Do not duplicate attribute name strings. Add them to `RigAttr`.
- Structured data in a string attribute is JSON, read and written with `JsonUtils`. Do not invent delimited formats.
- Open question: whether node creation names should live only in the `ModuleRegistry`. Do not move them without asking.

## Structure: Maya-free core plus thin plugin layer

Studio-style split, matching how the author structures their Python code. The folders exist (D13); the rest of the split is still planned.

- **Core (`core/`, no Maya headers):** JSON parsing and validation, joint markup, shared constants. Still to move here: child plug and socket resolution, `parentStructure` ordering, matrix math. Meant to be testable with GoogleTest and no Maya install (no harness yet).
- **Plugin layer (`maya/`, Maya API):** nodes, attribute definitions, plug I/O, and the commands that bridge to the core.
- **Python:** the package in `python/rigmodules` (`.claude/rules/mayadev-boundary.md`).

Rule: if logic can live in the core, it goes in `core/`. The plugin layer should be thin adapters. A new file goes in `core/` when it needs no Maya header, including through what it includes.

## Review checklist (C++)

`convention-reviewer` runs this at push. The general items (names, simplicity, tests, docs, verification) are the push gate in root `CLAUDE.md`.

- [ ] Allman braces everywhere
- [ ] `o` / `p` / `fn` / `a` naming followed
- [ ] No temporaries passed to non-const `MObject&` parameters
- [ ] New attributes have create, add, and `attributeAffects`
- [ ] Attribute name strings come from `RigAttr`, not literals
- [ ] `MStatus` checked on Maya API calls
- [ ] Pure logic placed in `core/`, not the plugin layer; new files placed by dependency
- [ ] Searched `maya/shared/Utilities.h`, `maya/shared/RigModule.h` and `core/` first; reused or minimally extended existing code
- [ ] Every new file-local helper is about this feature only; anything shareable went to the shared layer
- [ ] No duplicated logic, constants, or strings
- [ ] Complexity added by this change is stated and justified

