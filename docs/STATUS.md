# POORIA — Authoritative Status

**This file is the single source of truth for project status.** Other
documents are scoped as follows:

| document | role |
|---|---|
| **`docs/STATUS.md` (this file)** | current status, exact test counts, feature matrix |
| `docs/FINAL_ROADMAP.md` | phase tracker (plan + per-phase evidence) |
| `docs/FINAL_ENGINEERING_AUDIT.md` | consolidated findings register |
| `docs/GITHUB_LINGUIST_SUPPORT.md` | Linguist upstream status + blocker |
| `docs/ENGINEERING_AUDIT.md`, `docs/ENGINEERING_ROADMAP.md` | **HISTORICAL** — Phase 0–2 records, kept for provenance; their test counts are dated snapshots, not current |
| `ROADMAP.md` (root) | feature/version ladder (user-facing) |
| `docs/language-spec.md` | language definition (what the implementation must do); `spec/POORIA.md` is a pointer stub |

Last updated: **2026-12-16**, on branch `arena/e7904d41-pooria-language`
(binary/persistence milestone; PRs #15/#16 owner-merged, next PR opens
from this branch).

## Test results (exact, from executed runs)

| suite | result | command |
|---|---|---|
| language unit | **650 / 0 failures** | `make test` → `./tests/unit` |
| package unit | **149 / 0 failures** | `./tests/pkg` |
| integration | **113 / 113** | `bash tests/integration.sh` |
| package-manager E2E | **69 / 69** | `bash tests/package.sh` |
| examples gate | **25 / 25** (incl. database-readiness) | `bash tests/examples.sh` |
| spec suite | **99 / 99** | `bash tests/spec.sh` |
| fuzz smoke | **8 targets × 3000 iters** (default seed), incl. `binrec` | `make fuzz-smoke` (in `make test`, POSIX) |
| ASan/UBSan + leaks | **0 findings** over all of the above + ASan fuzz smoke | `make test-asan` |
| VS Code extension | **89 passing** (12 modules / 234 symbols) | `cd vscode && npm test` |

Fuzz validation beyond smoke: 7 targets × 6000 iters × seeds
{1, 42, 987654321} under ASan/UBSan = **126k executions, 0 findings**
(2026-12-14). The 8th target (`binrec`, binary/records/base64) runs in
the smoke suite and the libFuzzer CI job (2026-12-16).

**GC stress mode:** `POR_GC_STRESS=1` makes the collector run before
*every* allocation; the integration suite runs a closures/records/maps/
errors program in both modes and requires identical output. This found
(and now guards) three real root-tracking defects (unrooted module
objects, message/kind strings, raise paths).

## Feature matrix (implemented · tested · partial · stub · blocked · missing)

| area | status | evidence / note |
|---|---|---|
| front end (lex/parse/sema, recovery, diagnostics) | **tested** | unit suite (650 checks); 51-probe type battery; hoisting (spec §4.2) |
| type system incl. T-1 literal join | **tested** | spec §5.2 join rule; rule-2 `Any` edge documented as bounded (`DESIGN-generics.md`) |
| bytecode verifier | **tested** | structural + jump + stack dataflow; 3 new rules (capture count, init upvalues, frame bounds); negative `.pbc` battery + fuzz `pbc` target |
| VM execution | **tested** | overflow/div-zero/bounds/stack faults graceful; cycle-safe printing (depth 64) |
| garbage collector | **tested** | **fixed 2026-12-14**: previously never freed (G-1); now iterative mark + exact accounting; long-run probe 30M allocs under 400 MB passes |
| stdlib (Math/Strings/Collections/IO/Files/Time/JSON/Conversion/Net/HTTP/Binary/Encoding) | **tested** | spec §12 tests; `lib/*.por` (12 modules, 234 symbols); integration json/files/net/http/binary/encoding checks |
| binary I/O + byte buffers (spec §12.10/§12.11) | **tested** | handle lifecycle/use-after-close faults, seek/tell/truncate/sync, endian encode/decode, CRC-32, RFC 4648 base64 (strict), buffer ops; unit+integration+spec; ASan clean |
| database readiness example | **tested** | `examples/database-readiness/`: versioned records, KV+index+tx+WAL recovery, cross-process persistence (`db-persist-*`), corruption detection; gated by examples+integration |
| package manager | **mostly complete** | manifest/semver/lockfile/SHA-256/offline/local+remote registries; 149+69 tests; remote-registry policy = approval-gated |
| `por` CLI: run/check/build/dis/repl/version/help/pkg | **tested** | integration + package suites |
| `por test` | **tested** | recursive `*_test.por` discovery, per-file pass/fail with stage + timing, `--json`, `--verbose`; exit 0/1/2; integration suite |
| `por fmt` | **tested** | AST printer, `#`-comments preserved, idempotent (`--check` = exit 1), syntax errors refuse (exit 2, file untouched); unit + integration suites |
| `por lint` | **tested** | compiler diagnostics + CRLF/trailing-whitespace/tab hygiene + `por fmt` drift; exit 0/1/2; integration suite |
| `por doc` | **tested** | signature-level Markdown (module comments, imports, function/native/type) to stdout or `-o`; integration suite |
| `por clean` | **tested** | recursive `*.pbc` removal only - sources/manifests untouched, symlinks not followed; integration suite |
| `por lsp/dbg` | **stub (honest)** | exit 2 + ROADMAP pointer; **not functional** |
| VS Code extension | **tested** | own TS server, 89 tests, CI job |
| standalone `por lsp` | **missing** | must not fork a second LS implementation (§10) |
| debugger / DAP | **missing** | no claims until it works on real programs |
| fuzzing | **tested (smoke)** | 8 targets (incl. `binrec`), corpus, repro docs — *smoke/differential, no coverage claims*; `zip_extract`-to-disk explicitly not fuzzed (documented) |
| CI: Ubuntu gcc, ASan, Windows MSYS2, VS Code, **Clang, libFuzzer, macOS** | **tested** | `.github/workflows/ci.yml` (7 jobs); MSVC unsupported (documented); macOS claims only if job green |
| GitHub Linguist | **blocked (upstream policy)** | ≥2000 files/yr usage rule; actual POORIA files ≈ 0 — `GITHUB_LINGUIST_SUPPORT.md` |
| self-hosting | **not started** | assessment-only phase pending |
| release engineering | **partial** | `release.yml` exists; `CHANGELOG.md` present (Unreleased/PR #15, evidence-linked); install/versioning docs still thin; no releases published |

## Known limitations (honest list)

- `zip_extract` end-to-end extraction is not fuzzed (filesystem writes
  during runs) — read-only parsing and `zip_path_safe` are fuzzed;
  extraction is covered by package tests. Explicitly incomplete.
- `por lsp` and `por dbg` are honest stubs; claims stop at exit code 2.
  (`por lint`, `por doc`, `por clean`, `por fmt` and `por test` are real
  and tested — see the CLI table above.)
- No coverage measurement exists; none is claimed.
- Pre-existing GCC -O1 false-positive warnings on nonnull-by-convention
  error helpers (zero warnings at the -O2 used by CI).
- macOS: claims allowed only while the macOS CI job is green.

## Reproducing everything

```sh
make && make test          # all suites + fuzz smoke
make test-asan             # sanitizer pass over everything
cd vscode && npm test      # extension
bash fuzz/libfuzzer.sh     # libFuzzer pass (needs clang)
```
