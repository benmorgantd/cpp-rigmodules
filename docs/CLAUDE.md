# docs/: how the documentation is kept current

Loads when a file in `docs/` is read. The page list is in `docs/README.md`. This file holds the rules for writing and updating the docs (D21).

## Two homes, two audiences

`README.md` and `docs/` are for people using the system (template authors, riggers, tool writers). They say what it does and how to use it, in the present tense. `design/` is for people changing the system: why it is built this way and what was rejected, as history with dates (see `design/CLAUDE.md`).

User docs never explain history ("this used to..."), and the decision log is never the only place a user-facing rule is written down. When a decision changes behaviour, the decision entry says why and the owning page says what.

**One owning page per topic.** The table in `docs/README.md` names it, and a new page gets a row there. Other pages link to it instead of repeating it. The README's summaries (modules table, quick start) are the one allowed exception, and they must stay consistent with the owning page.

## When docs are written (author, 2026-12-01)

- **At push, not per commit.** The docs pass runs once over the branch, before `git push` or a merge into main, over `main..HEAD`. Each commit message carries a "Docs:" bullet naming the pages to update and how, so the pass starts from `git log main..HEAD` and `git diff --stat main..HEAD`, not the whole diff. `docs-auditor` checks the result.
- **With the commit:** the docs that cut searching. That is a file's row in `docs/source-map.md` when it is added, moved or changes what it holds, the `CLAUDE.md` files and `.claude/` rules, and a decision's entry and Index row (`design/CLAUDE.md`).
- Internal changes (refactors, compute changes with the same results, test-only changes) need no user doc change.

## The docs pass

1. List what the branch touches that a user or maintainer can see: a command or flag, a template key, a module, its `moduleArgs`, child plugs, sockets or controls, a validation rule, a build or test step, the repo layout.
2. Update the owning page for each:
   - A command, flag, or flag's behaviour → `commands.md`
   - A template key, default, allowed value, or validation rule → `templates.md`
   - A module, its `moduleArgs`, child plugs, sockets, controls or behaviour → `modules.md` and the README modules table
   - Control markup, a shape, or the shape file format → `controls.md`
   - The weight file format, `meshId`, or how weights load → `skinning.md`
   - A skin brush operation, its settings, or how a stroke is picked, dabbed or undone → `skin-brush.md`, and `commands.md` for flags
   - The skeleton file format or what the skeleton hash covers → `skeletons.md`
   - The markers file format, the markers hash or the marker commands → `markers.md`, and `commands.md` for flags
   - A push out, the `collisions` list or the capsule display → `push-out.md`, and `commands.md` for flags
   - A look, the `lookRoot` node or the look swap → `looks.md`
   - A function in the `rigmodules` Python package, or `RigModules.mod` → `python.md`
   - The pose or animation library: its folders, the ControlAnim file or how data reaches the engine → `library.md`
   - Build steps, requirements, or the repo layout → `README.md`
   - The code's structure: a new file or folder, a base class, the build phases, a registry, a file format's core files, a new recipe step → `architecture.md` and, for a file added or changed, its row in `source-map.md`
   - A command, flag, return shape or `rigmodules` function that mayadev calls, or a new one meant for it → `mayadev.md`, and tell the author to update mayadev's `docs/rigmodules.md`
   - Running or writing tests → `tests/README.md`
   - An instruction for Claude → the `CLAUDE.md` or rules file that owns it (root `CLAUDE.md`, "Where new rules go")
3. **New things get docs, not just changed things.** A new module, command, template key or workflow is not done until it is documented on the page that owns its topic. If no page fits, add a page, a row in the table in `docs/README.md`, and a link in the README's documentation list.
4. **Search for stale mentions.** After a rename or behaviour change, search every page for the old name or behaviour, including examples, and fix each one. A change to a golden snapshot (a public name changed) always has a docs change, because those names appear in `modules.md`.
5. A new or changed worked example gets a test (see "Tested examples").
6. In the push summary, list the docs updated or added, or say why none were needed.

## Writing rules

- **Describe the code, not the plan.** Document what is built. Planned features go in `design/`, or under a clearly marked "Not built yet" note if users need to know.
- **The code wins.** When a page and the code disagree, fix the page, and say so in the change summary.
- **Use the code's names exactly**: child plug, socket, `moduleArgs`, long flag names (`namespace`, never `ns`).
- **Command examples** follow root `CLAUDE.md` (Python `maya.cmds`, long flag names as keywords, a list for a multi-use flag): `cmds.createRigConstraint("hero_body:arm_00_L_CTRL", driver=["layout_00_M_MOD.end", "spine_00_M_MOD.end"])`. Flag tables name the keyword without a leading `-`.
- **Show, then list.** A short example first, then the full reference table.
- **Plain Markdown in the repo.** No doc generator, so the docs are reviewed in the same diff as the code.
- **Large pages are read by section.** `commands.md`, `modules.md` and `source-map.md` are 60 to 90 KB: search them, then read with an offset and limit.

## Tested examples

The README quick start is a test: `tests/maya/concepts/test_docs_examples.py` reads its template straight from `README.md`, builds it on the `readme_quick_start` skeleton fixture and runs the space switch. The shape file example in `controls.md` and the weight file example in `skinning.md` are loaded by the same file. If you change any of them, keep the test in step. A worked example added elsewhere in the docs gets a test in the same file.
