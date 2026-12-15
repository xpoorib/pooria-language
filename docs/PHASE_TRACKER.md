# POORIA — Phase Tracker (12-phase execution plan)

Living progress ledger. Update this file at the end of every work session
so the next session can resume without context loss. Status values:
`NOT STARTED` / `IN PROGRESS` / `BLOCKED` / `COMPLETED`.
A phase is COMPLETED only when its acceptance criteria in
`docs/IMPLEMENTATION_STATUS.md` §5 are met with evidence.

Baseline for all entries: commit `b6845b7` (main after PR #13).
Current suites: unit 496/0 · pkg 149/0 · integration 49/49 ·
package 69/69 · examples 10/10 · fuzz-smoke 7/7 · VS Code 89 ·
CI 7/7 (run 49503495775) · `make` 0 warnings.

---

## Phase 0 — Repository audit and planning
**Status: COMPLETED** (2026-12-13)

- **Implemented**: full audit of source, spec, docs, CI and tests at
  `b6845b7`; deliverables `docs/IMPLEMENTATION_STATUS.md` (capabilities,
  missing capabilities, known bugs, technical debt, per-phase completion
  criteria, test evidence) and this tracker.
- **Files changed**: `docs/IMPLEMENTATION_STATUS.md`, `docs/PHASE_TRACKER.md`.
- **Tests executed**: `make` (0 warnings); `make test` — unit 496/0,
  pkg 149/0, integration 49/49, package 69/69, examples 10/10,
  fuzz-smoke 7/7; CI PR #13 7/7 (incl. ASan and VS Code 89).
- **Known limitations**: audit is a snapshot; must be refreshed when
  phases land (update §1/§2/§6 of IMPLEMENTATION_STATUS).
- **Remaining**: none for Phase 0.
- **Evidence**: this file + IMPLEMENTATION_STATUS §6 table.

## Phase 1 — Language specification
**Status: IN PROGRESS**

- **Implemented so far (foundation)**: `spec/POORIA.md` — 12 sections
  covering design identity, lexical structure, program structure,
  declarations, type system, statements, expressions, modules, execution
  model, reserved scope, EBNF grammar summary and stdlib contracts;
  spec-cited regression tests inside `tests/unit.c` (e.g. T-1 typing:
  `[1,2.5]`→`List[Num]`, `List[Int]` rejection, `[]`→`List[Any]`).
- **Files changed**: (pending — see session log below).
- **Tests executed**: baseline suites above (green throughout).
- **Known limitations**: the required canonical file
  `docs/language-spec.md` does not exist yet; no dedicated
  spec-conformance suite; no compatibility policy document.
- **Remaining work**:
  1. Decide/migrate canonical spec location: make `docs/language-spec.md`
     the canonical spec (content audited from `spec/POORIA.md`), leave
     `spec/POORIA.md` as a pointer stub so old links keep working; update
     references (README, docs, tests that cite `spec/POORIA.md`).
  2. Audit every spec statement against compiler behavior; fix drift.
  3. Write language compatibility policy (what may change before 1.0,
     what freezes at 1.0).
  4. Build a spec-conformance suite (spec examples + normative rules as
     executable tests).
- **Evidence**: (pending).

## Phase 2 — Compiler architecture
**Status: IN PROGRESS**

- **Implemented so far**: diagnostics with `file:line:col` (lexer, parse,
  sema, verify); parse error recovery (≤10 errors, panic-sync); sema
  poison-type cascade suppression; bytecode verifier + load-time
  validation; deterministic compilation; parser depth limits
  (expr 12000 / block 10000) with ASan-validated margins; stable public
  entry points (`compile.h`, `parse_program`, `vm_run_program`).
- **Files changed**: historical — `src/lexer.c`, `src/parser.c`,
  `src/sema.c`, `src/verify.c`, `src/compile.c` (PRs #1–#13).
- **Tests executed**: unit 496 (parser/sema/verify sections), fuzz
  smoke 7 targets, ASan CI green.
- **Known limitations**: optimization passes minimal; constant evaluation
  coverage incomplete; internal interfaces lack a written stability
  contract.
- **Remaining**: inventory optimization/const-eval gaps; add missing
  passes or document deliberately-unoptimized status; error-message
  quality tests; document internal interfaces (`docs/compiler-internals.md`
  is Phase 12's file — draft earlier if needed).
- **Evidence**: (pending audit during execution).

## Phase 3 — Language completeness
**Status: IN PROGRESS**

- **Implemented so far**: full control flow; closures and first-class
  functions; records; `List`/`Map`; module system (`use`); error handling
  (`attempt/rescue/raise`, prelude `assert`); recursion; `for ... in`
  iteration; numeric ops; string ops via `Strings`.
- **Files changed**: historical (language work across PRs #1–#13).
- **Tests executed**: unit/integration/examples green (see baseline).
- **Known limitations**: no string interpolation; no visibility/access
  control; no pattern matching; generics limited to `List`/`Map`
  (`docs/DESIGN-generics.md` design-only); no iterator protocol.
- **Remaining**: evaluate each missing feature → implement with
  spec+tests+examples OR record an explicit written decision not to
  (per mission: no silent skips, no unnecessary complexity).
- **Evidence**: (pending).

## Phase 4 — Runtime and virtual machine
**Status: IN PROGRESS**

- **Implemented so far**: iterative mark GC with exact roots (Phase-3
  fixes R-1..R-12 incl. broken GC); `POR_GC_STRESS` + GC stress test;
  temp-root rooting fixes; safe frames; reliable unwinding; runtime
  bounds checks; stack-depth limits; bytecode validation hardened by
  fuzz target `pbc`; frame-bomb and malformed-bytecode regression tests;
  `no_trace` diagnostics path; ASan/UBSan CI job.
- **Files changed**: historical — `src/gc.c`, `src/vm.c`, `src/verify.c`,
  `src/bc.c` (PR #12 etc.).
- **Tests executed**: unit 496, fuzz-smoke 7/7, ASan CI pass, GC stress
  integration test green.
- **Known limitations**: resource limits not exhaustively documented;
  closure-lifetime dedicated stress only partially covered by GC stress;
  no coverage measurement.
- **Remaining**: run the Phase 4 stress checklist (deep recursion, large
  collections, memory pressure, repeated allocation, closure lifetime,
  invalid bytecode, stack overflow, runtime errors) as explicit named
  tests where not already present; document resource limits with tests.
- **Evidence**: (pending checklist audit).

## Phase 5 — Standard library
**Status: IN PROGRESS**

- **Implemented so far**: Core prelude (`print`, `to_text`, `assert`,
  …), Math, Strings, Collections, IO, Files, Time — spec §12 contracts,
  unit + spec tests, examples.
- **Files changed**: `lib/*.por`, `src/natives.c`, spec §12.
- **Tests executed**: baseline suites (green).
- **Known limitations**: JSON, regex, random, env, paths, encoding,
  process, networking, crypto all absent; no per-module doc pages
  (`docs/standard-library.md` missing).
- **Remaining**: prioritize modules by usefulness (JSON and random/paths
  likely first); each with API + errors + docs + tests + examples; or
  explicit deferral notes.
- **Evidence**: (pending).

## Phase 6 — Package manager and ecosystem
**Status: IN PROGRESS**

- **Implemented so far**: `init/install/remove/update/list/search/info/
  verify/publish/validate`; manifest + semver + lockfile; SHA-256
  integrity; offline cache; local + remote registries; safe zip
  (traversal prevention, no install scripts); metadata validation;
  docs `package-manager.md`, `registry.md`, `package-format.md`,
  `package-security.md`; tests pkg 149 + package 69; dedicated CI
  `package-validation.yml`.
- **Files changed**: historical — `src/pkg*.c`, `tests/pkg.c`,
  `tests/package.sh`, `docs/*`.
- **Tests executed**: pkg 149/0, package 69/69 (baseline).
- **Known limitations**: bare `por pkg` stub inconsistency (bug #1);
  malicious-metadata fuzz corpus depth to re-verify; registry sync
  workflow behavior only partially exercised without a live registry
  (tests must not need live network — by design).
- **Remaining**: per-criterion audit against Phase 6 acceptance list;
  fix `por pkg` surface; re-verify each security requirement maps to a
  named test.
- **Evidence**: (pending audit).

## Phase 7 — Developer experience
**Status: IN PROGRESS**

- **Implemented so far**: `build/run/check/test/fmt/dis/repl/version`
  + package commands; formatter (comments preserved, idempotent,
  `--check`); test runner (JSON, verbose, exit codes); CLI usage text
  honest about stubs; VS Code extension 89 tests (own TS server —
  interim single-LS).
- **Files changed**: `src/fmt.c`, `src/cmd_test.c`, `src/cli.c`,
  `vscode/` (PR #13).
- **Tests executed**: unit 496 (incl. 38 fmt), integration 49 (incl.
  runner + fmt blocks), VS Code 89, CI 7/7.
- **Known limitations**: `por doc`, `por clean`, `por lint`, `por lsp`,
  `por dbg` are exit-2 stubs; no completions/hover/definition/references/
  rename yet; extension server must migrate to `por lsp` (no fork).
- **Remaining**: implement lint/doc/clean; standalone LSP with full
  feature set; extension migration; CLI reference doc.
- **Evidence**: PR #13 (fmt/test), baseline suites.

## Phase 8 — Debugging and diagnostics
**Status: NOT STARTED**

- **Implemented**: nothing (honest stub `por dbg`, no DAP).
- **Remaining**: everything in Phase 8 criteria — source breakpoints,
  step into/over/out, variable/stack inspection bound to real execution
  state, runtime error locations, debug symbols, stack traces,
  integration tests.
- **Evidence**: (none — no claims made anywhere in docs).

## Phase 9 — Security, reliability, performance
**Status: IN PROGRESS**

- **Implemented so far**: 7 fuzz smoke targets + corpora + seeds;
  ASan/UBSan CI; malformed-bytecode and frame-bomb regressions; package
  threat model (`package-security.md`); real benchmarks (`bench/`, 8
  programs, methodology README); resource-limit checks in parser/VM.
- **Files changed**: historical — `fuzz/`, `src/verify.c`, CI jobs.
- **Tests executed**: fuzz 7/7, ASan CI pass, bench numbers recorded
  (startup 2524 µs, fib(26) 42499 µs, … — see bench/README).
- **Known limitations**: no static-analysis pass; no coverage
  measurement (none claimed); `zip_extract`-to-disk not fuzzed;
  benchmarks not CI-tracked.
- **Remaining**: static analysis (e.g. compiler warnings config +
  clang-tidy in CI where available); zip-to-disk fuzzing or written
  deferral; memory benchmark documentation; keep correctness first.
- **Evidence**: (pending).

## Phase 10 — Cross-platform and release engineering
**Status: IN PROGRESS**

- **Implemented so far**: CI covering Ubuntu gcc/Clang, ASan, Windows
  MSYS2 UCRT64, macOS, libFuzzer, VS Code (7 jobs); `release.yml`
  exists; platform claims restricted to CI-proven ones; MSVC documented
  unsupported.
- **Files changed**: `.github/workflows/*`.
- **Tests executed**: CI 7/7 (run 49503495775).
- **Known limitations**: no `CHANGELOG.md`, no versioning policy doc,
  no installation doc, no checksums flow verified, no upgrade notes,
  **no LICENSE file**, no root `SECURITY.md`; release never published
  (authorization required).
- **Remaining**: the whole Phase 10 release-engineering checklist;
  verify `release.yml` end-to-end in a dry run (no actual publish
  without approval).
- **Evidence**: (pending).

## Phase 11 — Self-hosting and bootstrap
**Status: NOT STARTED**

- **Implemented**: nothing (assessment-only to date).
- **Remaining**: full Phase 11 chain — language/library readiness audit
  first (must not skip foundations), then frontend in POORIA, IR/backend,
  compile-with-C-compiler, compile-the-POORIA-compiler, verify output,
  reproducible bootstrap, output comparison, regression tests,
  `docs/self-hosting.md`. **Not complete until the POORIA compiler
  compiles its own implementation**; C compiler remains the fallback.
- **Evidence**: (none — no self-hosting claims are made in any doc).

## Phase 12 — Final stabilization and 1.0
**Status: NOT STARTED**

- **Implemented**: nothing (correctly — no release activity without
  explicit authorization).
- **Remaining**: everything in the Final Acceptance Criteria: stable
  spec + compatibility guarantees, zero critical defects, full doc set
  (README, CHANGELOG, CONTRIBUTING, LICENSE, SECURITY, ROADMAP,
  language-spec, architecture, installation, tutorial, standard-library,
  package-manager, compiler-internals, self-hosting, release-process),
  full regression + cross-platform + security review + benchmark report +
  installation tests, bootstrap validation, changelog, and **authorized**
  `1.0.0` publish.
- **Evidence**: (none).

---

## Session log (append-only)

- **2026-12-13 (Phase 0)**: adopted main `b6845b7` (PR #13 merged by
  owner); rebuilt (0 warnings); full suite green (496/49/149/69/10/7);
  audited source/spec/docs/CI; wrote `docs/IMPLEMENTATION_STATUS.md`
  and this tracker; committed as the Phase 0 unit.
- **Next actions**: execute Phase 1 (canonical `docs/language-spec.md`
  migration + drift audit + compatibility policy + spec-conformance
  suite), then Phase 2 audit; after each unit: full `make test`, commit,
  push, open PR (one open PR at a time), update this tracker.
