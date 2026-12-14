# POORIA — Final Roadmap

**Status board for the autonomous engineering mission.** Authoritative
phase tracker; supersedes `docs/ENGINEERING_ROADMAP.md` (kept as the
Phase 0–2 historical record). `ROADMAP.md` at the root remains the
feature/version ladder.

Status vocabulary: `NOT STARTED` · `IN PROGRESS` · `BLOCKED` ·
`IMPLEMENTED` · `TESTED` · `PR OPEN` · `APPROVED` · `COMPLETED`.

Branching: work ships as sequential PRs from
`arena/e7904d41-pooria-language` (workspace constraint), one open PR
per phase batch, owner merges.

## Phase board

| # | Phase | Status | Notes / evidence |
|---|---|---|---|
| 0 | Full repository audit | **COMPLETED** | `docs/FINAL_ENGINEERING_AUDIT.md` (+ historical `ENGINEERING_AUDIT.md`) |
| 1 | Compiler & language core | **COMPLETED** | multi-error parse, recovery, diagnostics; hoisting + Any-arithmetic (PR #9); 51-probe battery |
| 2 | Type system | **COMPLETED** | spec §5 fully probed; **T-1 resolved** (literal element join, spec §5.2; rule-2 `Any` edge documented as bounded); enums/optional/ownership: not in 0.1 by spec (§10) |
| 3 | Runtime & VM | **IN PROGRESS** | verifier negatives, overflow/div-zero/stack/bounds, GC stress + ASan all green; remaining: fuzz-grade malformed-input coverage (shares Phase 9) |
| 4 | Standard library | **IN PROGRESS** | 6 modules shipped & spec-§12-tested (Math/Strings/Collections/IO/Files/Time); gaps: env vars, path helpers, text formatting, user-facing networking (§10-reserved), Date/time richer API |
| 5 | Developer experience | **NOT STARTED** (partially queued) | CLI partial (audit F-2/O-2: `lint`/`doc`/`clean` not dispatched); `por fmt` needs a formatter core (none exists — `format.c` is the pbc reader); `por test` runner next; REPL history = later |
| 6 | LSP & VS Code | **PARTIAL** | extension ✅ (own TS server: diagnostics/completion/hover/def/refs/symbols, 89 tests, CI); standalone `por lsp` missing; rename/code-actions/formatting via LSP = later |
| 7 | Debugger | **NOT STARTED** | needs VM debug hooks (break/step/inspect) + DAP adapter; `.pbc` line info exists; must not ship fake controls |
| 8 | Package manager | **MOSTLY COMPLETE** | manifest/semver/lockfile/SHA-256/offline/local+remote registries + security doc + 149/69 tests; remaining: dependency-conflict diagnostics polish, remote-registry policy (no public registry ops without approval) |
| 9 | Testing & security | **PARTIAL** | 425+149+38+69+8 checks, ASan/UBSan CI, negative pbc/zip/json batteries; **missing: fuzzing** (lexer/parser/pbc/json/zip + corpus + docs), static analysis pass |
| 10 | Cross-platform | **PARTIAL** | Linux + Windows CI green; **macOS job missing** (untested — no claims allowed); **clang job missing**; MSVC unsupported (documented) |
| 11 | Documentation | **PARTIAL** | spec/architecture/pkg docs strong; missing: installation, getting started, CLI reference, changelog, troubleshooting, language comparison; all doc examples must run through the examples gate |
| 12 | Self-hosting | **NOT STARTED** | evaluate expressiveness first; staged bootstrap (C11 stage-0 → POORIA compiler → stage-2); blockers to be listed honestly, no claims before reproducible success |
| 13 | Release engineering | **PARTIAL** | `release.yml` workflow exists; missing: CHANGELOG, versioning/migration policy doc, install instructions, reproducible-build notes; **no stable 1.0 until quality bar met** |
| L | GitHub Linguist recognition | **BLOCKED (upstream policy)** | grammar + entry + samples prepared; **≥2000 files/yr usage requirement not met** (26 files, 1 repo) — PR deliberately held; see `GITHUB_LINGUIST_SUPPORT.md` |
| R | Final project report | **NOT STARTED** | `docs/FINAL_PROJECT_REPORT.md` when phases conclude |

## Execution order (mission §18, adjusted for dependencies)

1. ~~Audit~~ → 2. critical bugs (done through Phase 2) →
3. runtime hardening (Phase 3 remainder = fuzz feeders) →
4. stdlib gaps (Phase 4) → 5. CLI + formatter + linter + `por test`
(Phase 5; unblocks docs examples) → 6. standalone LSP polish
(Phase 6) → 7. debugger feasibility spike (Phase 7) → 8. pkg polish
(Phase 8) → 9. fuzzing + CI expansion (Phase 9/10 in parallel:
macOS/clang jobs) → 10. docs set (Phase 11) → 11. self-hosting
evaluation (Phase 12) → 12. Linguist re-check when usage qualifies
(Phase L) → 13. release engineering (Phase 13) → final report (R).

## Decision register (owner)

- **T-1 (CLOSED 2026-12-14):** Option A adopted (literal element
  join, spec §5.2); rule-2 `Any` element flow kept and documented
  (stdlib `List[Any]` polymorphism depends on it); B/C remain future
  options — `DESIGN-generics.md` §3/§7.
- Public registry publishing, releases, breaking spec changes:
  approval required each time (mission rules).
