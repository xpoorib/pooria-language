# POORIA — Final Engineering Audit

**Status:** authoritative consolidated audit · **Date:** 2026-12-14 ·
**Method:** fresh inspection of source, spec, docs, tests and CI at
`443f39d` (post Phase 1–2), cross-checked against the executed evidence
in `docs/ENGINEERING_AUDIT.md` (historical sections F-1..F-9, P/T/S/D/W
addenda, Phases 0–2). Every finding below was verified in this session
by reading the cited code or by running the cited command.

Scale: ~15.2k lines C11 (`src/`), ~2.3k lines of tests (`tests/`),
64 commits, 9 merged PRs, 4 CI workflows (5 jobs).

---

## 1. Architecture (as implemented)

```
source → lexer (327) → parser (816, error recovery ≤10 errors)
      → sema (1311, hoisted top-level signatures, spec §4.2/§5.3)
      → lower (147) → codegen (566) → Image (bytecode + const pool)
      → verify (430, structural + stack/type effects) → pbc serialize
      → VM (1041, tagged values) ⇄ GC mark-sweep (116)
```

- **CompileSession** owns a persistent arena, a **per-round arena**
  (REPL reclaims sources/AST each snippet — Phase 1 M-7), module table
  and one shared `Image`.
- **REPL**: one session/VM for the whole conversation; declarations
  persist; bounded per-round growth (unit-tested invariant:
  `sources.len==0`, `a_round.head==NULL`).
- **Package manager** (`pkgman` 1120 + manifest/lockfile/zip/registry/
  resolver/http): manifest + semver ranges + lockfile + SHA-256 +
  offline cache + local/remote registries; `docs/package-security.md`
  documents the threat model (zip-slip, traversal, checksums).
- **VS Code extension** (`vscode/`): real architecture —
  `client/` + `server/` (own TypeScript LSP: diagnostics, completion,
  hover, definition, references, symbols, snippets) + `shared/`
  bridging to the **real `por` CLI** for compiler diagnostics
  (`por check`), plus a structural analyzer for navigation.
  89 tests, own CI job incl. generated-stdlib sync check.

## 2. Component status

| Component | Status | Evidence |
|---|---|---|
| Lexer/parser/AST | **implemented** | unit battery; multi-error recovery (spec §9); examples gate |
| Semantic analysis | **implemented** | 425 unit checks; hoisting (PR #9); 51-probe type battery (Phase 2) |
| Type system | **implemented, spec-aligned** | §5 matrix probed; T-1 soundness caveat → `DESIGN-generics.md` (owner decision pending) |
| Bytecode + verifier | **implemented** | pbc round-trip + negative battery (bad magic/version/length/checksum/truncation) |
| VM + runtime errors | **implemented** | overflow/div-zero/stack-limit/bounds faults verified (spec §9) |
| GC | **implemented** | mark-sweep, roots documented in `gc.c`; ASan+leak detection green; gc-stress integration test |
| Stdlib (6 modules) | **implemented** | Math/Strings/Collections/IO/Files/Time embedded from `lib/*.por`; spec §12 edge semantics tested |
| Modules/imports | **implemented** | qualified access, cycle detection, dependency-first init, quoted-path imports |
| Package manager | **implemented** | 149 unit + 69 E2E checks; security doc; local+remote registry support |
| CLI | **partial** | run/build/check/dis/repl/version + 10 pkg commands ✅; `fmt`/`test` honest stubs (exit 2); **`lint`/`doc`/`clean` not dispatched** (fall through to file-arg → confusing "cannot read" error) |
| REPL | **implemented** | multiline, recovery, bounded growth; history/readline absent (documented) |
| VS Code extension | **implemented** | 89 tests + CI; no debugger integration |
| LSP standalone (`por lsp`) | **stub** | extension has its own TS server; no compiler-side LSP binary |
| Formatter (`por fmt`) | **stub** | no formatter core exists (`src/format.c` is the **.pbc reader**, despite its name) |
| Test runner (`por test`) | **stub** | golden/integration tests exist in shell; no user-facing runner |
| Linter | **missing** | not even dispatched by the CLI |
| Debugger | **stub** | no DAP, no VM debug hooks; line info exists in `.pbc` |
| Fuzzing | **missing** | no harness/corpus/CI job (lexer/parser/pbc/json/zip all reachable by fuzzer) |
| CI | **implemented** | Ubuntu build+test, ASan/UBSan, Windows MSYS2, VS Code job — 5/5 green on `5a69e2d` |
| Cross-platform | **partial** | Linux + Windows proven in CI; **macOS untested**; **clang untested** (GCC only); MSVC unsupported (documented) |
| Docs | **partial** | spec/architecture/pkg docs strong; missing installation guide, tutorial, CLI reference, changelog, troubleshooting, language comparison; **3 stale claims fixed this PR** (§3) |
| Examples | **implemented** | 3 examples + README snippet gated in `make test`/CI |
| Benchmarks | **implemented** | `make bench`, 9 cases, honesty rules in `bench/README.md` |

## 3. Findings (this audit)

### Fixed in this PR (doc-vs-reality)
| ID | Finding |
|---|---|
| F-1 | `README.md` feature table claimed "LSP, VS Code extension ❌ not yet" — the extension **ships** (89 tests, CI). Row split: extension ✅, standalone LSP/debugger/networking ❌ |
| F-2 | `README.md` test-count row stale (226/36) — actual 425 unit + 149 pkg + 38 integration + 69 E2E + 8 examples |
| F-3 | `spec/POORIA.md` §10 listed **"a package manager"** as reserved — it shipped (PR #4 era, README ✅ row). Removed from the reserved list; `fmt`/`test`/debugger/LSP remain reserved (still true) |
| F-4 | `ROADMAP.md` said "VS Code extension: planned" and "language server: planned" — extension shipped; accurate status recorded (embedded TS server works; standalone `por lsp` planned) |
| F-5 | TextMate grammar lacked the built-in type names `List`/`Map` (spec §5.1) — added to the type rule (no invented syntax) |

### Open
| ID | Severity | Finding |
|---|---|---|
| O-1 | ~~high~~ **RESOLVED 2026-12-14** | T-1: literal element join (spec §5.2) implemented — `[1,2.5]` is `List[Num]` and rejected by `List[Int]`; rule-2 `Any` edge kept as a documented dynamic escape hatch (stdlib `List[Any]` polymorphism depends on it); decision recorded in `docs/DESIGN-generics.md` |
| O-2 | ~~medium~~ **PARTIAL** | `por lint`/`por doc`/`por clean` now honest exit-2 stubs (no more misleading file-read error); real implementations = Phase 3 |
| O-3 | medium | No fuzzing infra for lexer/parser/`.pbc`/JSON/zip (Phase 9) |
| O-4 | medium | macOS + clang CI absent (Phase 10) — macOS remains "expected, unverified" |
| O-5 | medium | Docs set incomplete: installation, getting started, CLI reference, changelog, troubleshooting, comparison (Phase 11/13) |
| O-6 | medium | No user-facing test runner (`por test`) despite golden-test infrastructure (Phase 5) |
| O-7 | low | REPL has no persistent history/readline (documented) |
| O-8 | low | `-Wformat-truncation` notes at `-O1` (5 benign sites; default `-O2` clean) |
| O-9 | low | `src/format.c` naming misleading (it is the `.pbc` reader) — rename candidate with call-site sweep |

### Security posture (verified earlier + re-checked)
- zip-slip/path traversal, JSON depth/limits, pbc corruption, package
  checksums: previously fixed with regression tests (`tests/pkg.c`,
  negative pbc battery) — still green under ASan+LSan.
- Untrusted-input surfaces (lexer, parser, pbc loader, JSON, zip) all
  have negative tests but **no fuzzing** (O-3).
- No secrets/credentials in repo; workflows least-privilege
  (`permissions: contents: read`); tests need no tokens (pkg E2E uses
  local mock registries).

## 4. Executed evidence (this session)

| Gate | Result |
|---|---|
| `make` (gcc 12.2 `-O2`) | 0 warnings |
| `make test` | unit **432/0**, pkg **149/0**, integration **39/39**, package **69/69**, examples **10/10** (post T-1) |
| `make test-asan` | exit 0, 0 findings (leak detection on) |
| `vscode` `npm test` | **89 passing**; grammar tests included |
| CI (`5a69e2d`, pre-merge of PR #9) | 5/5 jobs green (Ubuntu, ASan, Windows, VS Code) |
| Type probe battery (Phase 2) | 51 probes classified: 46 first-run matches, 2 bugs fixed, 1 pending approval, 4 wrong expectations |
| Linguist `languages.yml` (upstream @ `main`) | fetched and searched — see §5 |

## 5. GitHub Linguist recognition (Part 16) — audit result

Full status: `docs/GITHUB_LINGUIST_SUPPORT.md`. Summary:

- **Grammar:** `vscode/syntaxes/pooria.tmLanguage.json` exists
  (`source.poria`, 14 patterns + 14 repository rules, all 31 spec
  keywords, comments/strings/numbers, 29 grammar tests). F-5 gap fixed.
- **Extension conflict:** `.por` is **already registered to Portugol**
  in upstream `languages.yml` (language_id 832391833). Shared
  extensions are permitted but require ≥2 samples per language plus a
  disambiguation heuristic.
- **Hard blocker:** Linguist's published usage requirement is **≥2000
  indexed `.por` files in the last year (excluding forks)** for
  multi-occurrence extensions. POORIA currently has **26 `.por` files
  in one repository** (plus its own forks, which are excluded by
  policy). Upstream explicitly closes PRs for very new/hobby languages.
- **Disposition:** contribution package prepared (entry draft, sample
  plan, grammar); **upstream PR deliberately NOT opened** — it would be
  closed per policy. No artificial usage will be manufactured. Track in
  `docs/GITHUB_LINGUIST_SUPPORT.md`.

## 6. Honest maturity assessment

Reliable core (compiler/VM/GC/tests/CI on two OSes) with a real
package manager and a working editor extension; the tooling layer
(fmt/lint/test-runner/debugger), fuzzing, macOS coverage, standalone
LSP, and the documentation set are the gaps between here and a
professional release. T-1's soundness decision and Linguist's usage
bar are the two items that cannot be closed by engineering alone.
