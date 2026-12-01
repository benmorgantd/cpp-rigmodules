# tests/: when to run tests and when to write them

Loads when a file in `tests/` is read. How to run the suite, the tiers, the case-file formats and where each kind of test goes are in `tests/README.md` (search it by heading: it is about 40 KB). This file holds only when tests are written and run (author, 2026-12-01).

- **Runs go through `maya-runner`** with a self-contained brief: the filter, or "full suite before push". The hook blocks MSBuild and `RigTests` in the main session.
- **At commit:** the build and the suite filtered to the changed area (`RigTests.cmd <filter>`). The commit message's "Tests:" bullet names the tests still to write.
- **At push or a merge into main:** write the tests the branch's "Tests:" bullets list (`git log main..HEAD`), following "Adding tests" in `tests/README.md`, then run the full suite. Main only gets work whose tests exist and pass. A new module's tests are a `ModuleContract` subclass, pose cases and a golden snapshot. A new or changed worked example in the docs gets a test in `tests/maya/concepts/test_docs_examples.py`.
- **Probes** (root `CLAUDE.md`: a check worth keeping starts as a suite test): any probe check left at push follows "Temp probes become tests" in `tests/README.md`.
- **Bug fix:** the failing test comes first, in the same commit as the fix, since it proves the fix.
- The Maya-free C++ tests of `core/` are in `tests/core` (D20); `core/FootSolve` is held by `FootSolveTests.cpp` and `test_reverse_foot`.
