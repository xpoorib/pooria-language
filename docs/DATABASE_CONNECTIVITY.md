# Database connectivity — blocked, not implemented

**Status: Missing (environment-blocked).** No database driver,
SQL API, or connection type exists in POORIA. This document records
the blocker, the decision still open, and the API contract a future
implementation must meet. Nothing here is a claim of support.

## The blocker (verified in this environment)

A SQLite-first driver needs the SQLite library. Probes on the build
machine found:

- no `/usr/include/sqlite3.h` (no development headers),
- no `sqlite3` binary,
- no `pkg-config`.

So the system-library route is unavailable here, and CI would be
equally unable to rely on a preinstalled SQLite on the three platform
families without adding a dependency the project does not control.

## Decision still open (tracked in `docs/PHASE_TRACKER.md`)

1. **Vendor the amalgamation** — drop `sqlite3.c`/`sqlite3.h`
   (public-domain amalgamation, e.g. from the official or PyPI
   sdist) into the tree, build it with the toolchain, expose a
   narrow native surface. Cost: a large generated C file in-repo,
   build-time increase, and a maintenance cadence for upstream
   drops. Benefit: zero external dependency, hermetic tests.
2. **Documented-blocked** — ship the driver interface + docs with
   the feature marked Missing until an environment provides SQLite
   (system package or vendored later). Cost: a framework that needs
   SQL cannot be built on POORIA yet. Benefit: no vendored blob, no
   fake support.

Neither option is implemented yet; choosing silently is not allowed
— the choice will be recorded here and in the readiness audit when
made.

## Contract a future implementation must satisfy

- **Driver interface first**: connect/exec/query/close (or the
  equivalent POORIA shape) with a documented error kind, so other
  engines could implement the same interface later.
- **Parameter binding only** — user data never reaches SQL by
  string concatenation (the same rule as
  `docs/package-security.md` applies to queries).
- **Every API implemented + tested** before it appears in any
  capability list; spec section, `lib/` module, natives, unit +
  integration tests, and regenerated VS Code fixtures land together.
- Coverage must include: open/prepare/bind/step/finalize paths,
  error propagation as catchable faults, type mapping (Int/Num/
  Text/nil), and an end-to-end round-trip test on all CI platforms.

## What to use today

- **JSON files + `Files`/`JSON`** for configuration and small
  persistence (the pattern used by the framework PoC and the
  package manager's own manifest/lockfile formats).
- External stores over **HTTP** (`HTTP.*`) or **TCP** (`Net.*`)
  when a real datastore is required — with the limits in
  `docs/NETWORKING.md`.

Related: `docs/FRAMEWORK_READINESS_AUDIT.md` row 19,
`docs/FRAMEWORK_COMPATIBILITY.md` (no DB capability is listed),
root `SECURITY.md`.
