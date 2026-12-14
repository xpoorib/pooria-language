#!/usr/bin/env bash
# Build and run every fuzz target under Clang's libFuzzer + ASan/UBSan.
#
#   bash fuzz/libfuzzer.sh [runs]     # default 20000 runs per target
#
# Used by the CI "fuzz" job; requires clang.  Failures are real findings
# (crash/hang/OOM) and fail the job.  No coverage numbers are claimed.
set -u
cd "$(dirname "$0")/.."

RUNS="${1:-20000}"
CC_BIN="${FUZZ_CC:-clang}"
OUT=fuzz/build
mkdir -p "$OUT"

CORE="src/common.c src/source.c src/lexer.c src/type.c src/parser.c src/sema.c src/codegen.c src/lower.c src/bc.c src/format.c src/verify.c src/value.c src/gc.c src/vm.c src/natives.c src/stdlib_gen.c src/compile.c src/disasm.c"
PKG="src/fs.c src/sha256.c src/json.c src/semver.c src/manifest.c src/lockfile.c src/zip.c src/http.c src/registry.c src/resolver.c src/pkgman.c src/publish.c src/cmd_pkg.c"

fail=0
for t in lexer parser sema pbc json zip manifest; do
  case "$t" in
    lexer|parser|sema) corpus=fuzz/corpus/src ;;
    pbc) corpus=fuzz/corpus/pbc ;;
    json) corpus=fuzz/corpus/json ;;
    zip) corpus=fuzz/corpus/zip ;;
    manifest) corpus=fuzz/corpus/manifest ;;
  esac
  bin="$OUT/lf-$t"
  echo "== libFuzzer target: $t"
  # shellcheck disable=SC2086
  if ! "$CC_BIN" -std=c11 -O1 -g -Isrc -fsanitize=fuzzer,address,undefined \
       -DFUZZ_LIBFUZZER "-DFUZZ_TARGET=\"$t\"" \
       fuzz/targets.c $CORE $PKG -lm -o "$bin"; then
    echo "  build failed"
    fail=1
    continue
  fi
  if ! "$bin" "$corpus" -runs="$RUNS" -max_len=8192 -timeout=2 \
       -artifact_prefix="fuzz/crashes/$t-"; then
    echo "  FINDING in $t (artifact in fuzz/crashes/)"
    fail=1
  fi
done
exit $fail
