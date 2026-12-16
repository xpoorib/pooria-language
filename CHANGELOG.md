# Changelog

All notable changes to POORIA are recorded here. The project is
pre-1.0 (`por --version` → `pooria 0.1.0`); there are **no published
releases**, and the compatibility policy for the pre-1.0 period is
spec §13. History before this pull request lives in merged PRs
#1–#14 and is summarized in `docs/PHASE_TRACKER.md`.

Format: [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).
Entries are only written once a change is verified by the test suites
(`make test`, `make test-asan`) and by CI on all three platform
families.

## [Unreleased] — open as PR #16

### Added

- **Binary module** (spec §12.10): byte buffers as validated
  `List[Int]`, random-access file handles (`open/read/read_at/
  write/write_at/seek/tell/truncate/flush/sync/size/close`) with
  use-after-close faults, explicit-endian `encode/decode` for
  signed/unsigned 1/2/4/8-byte integers and f32/f64, CRC-32 (IEEE
  vector verified), strict UTF-8 bytes/text conversion, and hex.
  Bounds: 4 MiB/read, 64 MiB/write, 64 handles. New `Binary`
  stdlib module (11th); `src/binio.{h,c}`. ASan caught and fixed a
  `str_new` literal overrun in `to_hex`.
- **Database readiness example** (`examples/database-readiness/`):
  slotted 4 KiB pages with CRC, length-prefixed records, persistent
  key-value store, 64-bucket hash index, transactions with
  commit/rollback (index ops stashed transactionally), append-only
  WAL with redo recovery + torn-tail truncation, integrity scan that
  detects injected corruption. 8 POORIA modules; the demo prints all
  proofs and is asserted byte-exact by integration `db-readiness`
  (integration 98 → 106).
- **Ecosystem readiness audit**:
  `docs/POORIA_ECOSYSTEM_READINESS_AUDIT.md` — verified status,
  risks, and prioritized plan for the framework/database/API
  readiness mission.
- **Filesystem expansion** (`6c00f3b`): `Files.copy/move/rmdir/
  normalize/temp_file/temp_dir/cwd/mtime` (+14 natives, `lib/Files.por`,
  spec §12.5 rewritten). Temp dirs are `0700` under `$TMPDIR`/`TEMP`.
- **JSON module** (`3f28f31`): `JSON.parse/stringify/
  stringify_pretty/valid`, `Conversion.expect_list/expect_map`, and
  dynamic reads through `Any` (spec §12.8; unit 506 → 523).
- **TCP + HTTP client** (`496ae73`): `Net.tcp_listen/connect/accept/
  send/recv/close/set_timeout/local_port` and `HTTP.get/post/put/
  delete`/`http_request` (spec §12.9; `src/net.c`, `src/http.c`).
  Blocking sockets with millisecond timeouts; scheme allow-list
  (`http`, `https`, `file`); curl argv never passes through a shell.
- **`Conversion.expect_func`** (`47ea7cf`, spec §12.7) enabling
  typed callback tables.
- **Framework-readiness PoC** (`47ea7cf`):
  `examples/framework-readiness/` — config, router, middleware,
  handlers, and app in pure POORIA; live-verified (200/201/400/404/
  405, middleware header, config precedence, clean exit).
- **Real CLI tools** (`bbcdba4`): `por lint` (diagnostics + CRLF/
  trailing whitespace/tabs + fmt drift, exit 0/1/2), `por doc`
  (signature Markdown, stdout/`-o`), `por clean` (recursive `*.pbc`
  only, symlinks never followed).
- **Generic declarations** (spec §5.9): `type Box[T] { … }` and
  `function f[T](…) …` with unification-based inference for record
  literals and calls, substituted member/field typing, invariant
  type arguments for mutable records, and full runtime erasure
  (bytecode unchanged). Parser rejects reserved/duplicate parameter
  names; formatter round-trips `[T]` lists. Unit 555 → **589**,
  integration 88 → **93**, spec 66 → **75**. Not in 0.1: constraints,
  explicit call-site arguments, generic anonymous functions (§10).
- **Security documentation** (`8b6e85a`): root `SECURITY.md` with a
  threat model, evidence-linked enforced properties, and explicit
  non-claims.
- **Framework evidence set** (`54b8a1f`, `88fa739`):
  `docs/FRAMEWORK_READINESS_AUDIT.md` (32 subsystems classified) and
  `docs/FRAMEWORK_COMPATIBILITY.md` (15 capabilities; every example
  `por check`-verified against this tree).

### Fixed

- **Milestone-2 hardening** (`e139090`): symlink-safe directory
  walks for `fmt`/`test`, atomic `fmt` writes, bounded `.pbc` reads
  (`POR_PBC_MAX_FILE`), safe bytecode loading guards, and
  `test_fs_io_safety`.
- **`por doc` heap-buffer-overflow** (`bbcdba4`): line splitter did
  not NUL-terminate its `por_alloc` buffer (found by ASan).
- **Windows CRT build** (`8b9e934`): `fsync`/`fchmod` shims
  (`_commit` / no-op) — atomic writes never compiled on MSYS2 before.
- **Windows `fs_normalize`** (`ef6601c`): the backslash-folding loop
  omitted the NUL terminator, parsing stack garbage into results
  (10 failing checks on MSYS2; POSIX path unaffected).
- **macOS suite check** (`add088a`): BSD `wc -l` pads with spaces —
  stripped before comparison in `fmt-atomic-readonly`.
- **Unit test cases** (`ec1aaba`): two `sema_ok` cases glued by a
  missing comma split into self-contained cases (unit 554 → 555).
- **VS Code fixtures** (`6b02b96`): regenerated `vscode/lib/` and
  `stdlib.json` after `lib/*.por` expansion (10 modules / 172
  symbols).

### Changed

- **CI visibility** (`1e9e107`, `364b4d6`, `5f6ace4`): Windows Build
  and macOS Build/Tests steps now emit `::error::` annotations from
  the **last 8 lines** of each suite log (GitHub caps annotations at
  10 per step), so platform failures are diagnosable from the API.
- **Test instrumentation** (`ec1aaba`, `94da176`): unit stdout is
  unbuffered with a `RUN()` marker per test and sub-case markers in
  the hardening suite — a platform failure names its test.

### Documentation

- Spec updates: §12.5 (Files), §12.7 (`expect_func`), §12.8 (JSON),
  §12.9 (Networking); `docs/STATUS.md` and
  `docs/IMPLEMENTATION_STATUS.md` rows synced with shipped tools;
  `docs/PHASE_TRACKER.md` session log through this batch.

### Test results at this revision (local, `make test` rc=0)

unit **589/0** · pkg **149/0** · integration **93/93** · package
**69/69** · examples **15/15** · spec **75/75** · fuzz 7/7 ·
`make test-asan` rc=0 (leaks on) · VS Code `npm test` 89 passing ·
CI 7/7 (Ubuntu GCC, Ubuntu Clang, Windows MSYS2 UCRT64, macOS,
ASan/UBSan+leaks, libFuzzer, VS Code).

[Unreleased]: https://github.com/xpoorib/pooria-language/compare/main...arena/e7904d41-pooria-language
