#!/usr/bin/env bash
# Spec-conformance suite for docs/language-spec.md (Phase 1).
#
# Every case cites the normative section it exercises. Positive cases
# must run with exit 0 and byte-exact stdout; "must-reject" cases are
# compile-time errors (`por check` non-zero); "must-fault" cases are
# runtime errors (exit 1, pattern on stderr). Expectations were taken
# from the specification and verified against the implementation — if a
# case fails, the spec and the compiler must be reconciled, never the
# test weakened.
set -u
POR=${POR:-./por}
if [ ! -x "$POR" ]; then echo "spec: $POR not built" >&2; exit 2; fi
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
pass=0; fail=0

# run_ok SECTION EXPECTED_STDOUT SOURCE
run_ok() {
  local sec="$1" want="$2" src="$3"
  printf '%s\n' "$src" > "$TMP/case.por"
  local got rc
  got=$("$POR" run "$TMP/case.por" 2>&1); rc=$?
  if [ "$rc" -eq 0 ] && [ "$got" = "$want" ]; then
    pass=$((pass+1))
  else
    fail=$((fail+1))
    echo "FAIL run [$sec] rc=$rc"
    printf '  want: %s\n  got:  %s\n' "$want" "$got"
  fi
}

# run_match SECTION GREP_PATTERN SOURCE  (exit 0 and stdout+stderr match)
run_match() {
  local sec="$1" pat="$2" src="$3"
  printf '%s\n' "$src" > "$TMP/case.por"
  local out rc
  out=$("$POR" run "$TMP/case.por" 2>&1); rc=$?
  if [ "$rc" -eq 0 ] && printf '%s' "$out" | grep -qF -- "$pat"; then
    pass=$((pass+1))
  else
    fail=$((fail+1))
    echo "FAIL match [$sec] rc=$rc pattern '$pat'"
    printf '  got: %s\n' "$out"
  fi
}

# reject SECTION SOURCE  — must be a compile error
reject() {
  local sec="$1" src="$2"
  printf '%s\n' "$src" > "$TMP/bad.por"
  if "$POR" check "$TMP/bad.por" >/dev/null 2>&1; then
    fail=$((fail+1))
    echo "FAIL reject [$sec]: accepted but must be rejected"
  else
    pass=$((pass+1))
  fi
}

# reject_msg SECTION STDERR_PATTERN SOURCE — compile error matching pattern
reject_msg() {
  local sec="$1" pat="$2" src="$3"
  printf '%s\n' "$src" > "$TMP/bad.por"
  local err rc
  err=$("$POR" check "$TMP/bad.por" 2>&1 >/dev/null); rc=$?
  if [ "$rc" -ne 0 ] && printf '%s' "$err" | grep -qF -- "$pat"; then
    pass=$((pass+1))
  else
    fail=$((fail+1))
    echo "FAIL reject_msg [$sec] rc=$rc pattern '$pat'"
    printf '  err: %s\n' "$err"
  fi
}

# fault_msg SECTION STDERR_PATTERN SOURCE — runs, exits 1, pattern on stderr
fault_msg() {
  local sec="$1" pat="$2" src="$3"
  printf '%s\n' "$src" > "$TMP/fault.por"
  local err rc
  err=$("$POR" run "$TMP/fault.por" 2>&1 >/dev/null); rc=$?
  if [ "$rc" -eq 1 ] && printf '%s' "$err" | grep -qF -- "$pat"; then
    pass=$((pass+1))
  else
    fail=$((fail+1))
    echo "FAIL fault [$sec] rc=$rc pattern '$pat'"
    printf '  err: %s\n' "$err"
  fi
}

# --- §2.5 literals: `5.5` is Num, `5.` is Int --------------------------
run_ok "2.5" "Num
Int" 'let a be 5.5.
let b be 5.
print(type_of(a)).
print(type_of(b)).'

# --- §5.2/§5.3 compatibility and widening ------------------------------
run_ok "5.3" "Num" 'let n as Num be 42.
print(type_of(n)).'
reject "5.3 nil->Text" 'let x as Text be nil.'
reject "5.3 Num->Int" 'let x as Int be 1.5.'
reject "5.3 List[Int]<-[1,2.5]" 'let l as List[Int] be [1, 2.5].'
run_ok "5.2 literal join" "List" 'print(type_of([1, 2.5])).'
run_ok "5.2 empty list" "List" 'print(type_of([])).'

# --- §5.7 numeric behavior (checked overflow, truncation, signs) --------
run_ok "5.7" "3
-3
-1
1
-1" 'print(7 / 2).
print(-7 / 2).
print(-7 % 3).
print(7 % -3).
print(-7 % -3).'
run_ok "5.7 overflow caught" "fault: integer overflow in +" 'attempt
  let big as Int be 9223372036854775807.
  let x be big + 1.
rescue e as Error
  print(e.kind + ": " + e.message).
end'
run_ok "5.7 div by zero caught" "fault: division by zero" 'attempt
  let x be 1 / 0.
rescue e as Error
  print(e.kind + ": " + e.message).
end'
run_ok "5.7 mod by zero caught" "fault: modulo by zero" 'attempt
  let x be 1 % 0.
rescue e as Error
  print(e.kind + ": " + e.message).
end'
run_ok "5.7 INT64_MIN/-1" "fault: integer overflow in /" 'attempt
  let min as Int be -9223372036854775807 - 1.
  let x be min / -1.
rescue e as Error
  print(e.kind + ": " + e.message).
end'

# --- §5.5 Text indexing is code-point based ----------------------------
run_ok "5.5 text index" "5
é" 'let t be "héllo".
print(len(t)).
print(t[1]).'
run_ok "5.5 text OOB" "fault: text index 5 out of bounds (length 2)" 'attempt
  let t be "ab".
  let c be t[5].
rescue e as Error
  print(e.kind + ": " + e.message).
end'
run_ok "5.5 list OOB" "fault: index 2 out of bounds (length 2)" 'attempt
  let l be [1, 2].
  let x be l[2].
rescue e as Error
  print(e.kind + ": " + e.message).
end'

# --- §5.6 truthiness: conditions must be exactly Bool -------------------
reject "5.6 if cond Int" 'if 1 then
  print("x").
end'
reject "5.6 while cond Text" 'while "yes" do
  break.
end'

# --- §5.8 scope: closures capture by reference --------------------------
run_ok "5.8 closure by ref" "3" 'function make() as Func
  let n be 0.
  return function() as Int
    set n to n + 1.
    return n.
  end.
end
let f be make().
f().
f().
print(to_text(f())).'

# --- §4.2 signatures hoisted; mutual recursion --------------------------
run_ok "4.2 mutual recursion" "true
true" 'function is_even(n as Int) as Bool
  if n == 0 then
    return true.
  end
  return is_odd(n - 1).
end
function is_odd(n as Int) as Bool
  if n == 0 then
    return false.
  end
  return is_even(n - 1).
end
print(to_text(is_even(10))).
print(to_text(is_odd(7))).'

# --- §4 declarations are enforced ---------------------------------------
reject "4.1 fix assignment" 'fix x be 1.
set x to 2.'
reject "4.1 undeclared set" 'set nope to 1.'
reject_msg "4.2 wrong arity" "expects 1 argument" 'function f(a as Int) as Int
  return a.
end
print(to_text(f())).'
reject "4.2 fall off non-Void" 'function f() as Int
  print("x").
end'
reject_msg "4.3 unknown field" "y" 'type P { x as Int }
let p be P { x: 1 }.
print(to_text(p.y)).'

# --- §6 control flow -----------------------------------------------------
run_ok "6.2 range inclusive" "1
2
3" 'for i from 1 to 3 do
  print(to_text(i)).
end'
run_ok "6.2 range by -1" "3
2
1" 'for i from 3 to 1 by -1 do
  print(to_text(i)).
end'
run_ok "6.2 by 0 is an error" "error: loop step cannot be zero" 'attempt
  for i from 1 to 3 by 0 do
    print("x").
  end
rescue e as Error
  print(e.kind + ": " + e.message).
end'
run_ok "6.3 break/continue" "8" 'let total be 0.
for i from 1 to 10 do
  if i == 2 then
    continue.
  end
  if i == 5 then
    break.
  end
  set total to total + i.
end
print(to_text(total)).'
run_ok "6 else-if single end" "B" 'let n be 2.
if n == 1 then
  print("A").
else if n == 2 then
  print("B").
else
  print("C").
end'
run_ok "6.4 raise Text wraps" "error: boom" 'attempt
  raise "boom".
rescue e as Error
  print(e.kind + ": " + e.message).
end'

# --- §7.1 prelude assert -------------------------------------------------
run_ok "7.1 assert passes" "ok" 'assert(1 + 1 == 2, "math works").
print("ok").'
run_ok "7.1 assert caught" "assertion
assertion failed: msg" 'attempt
  assert(false, "msg").
rescue e as Error
  print(e.kind).
  print(e.message).
end'
fault_msg "7.1 assert uncaught" "assertion failed: uncaught message" 'assert(false, "uncaught message").'

# --- §7.2 precedence -----------------------------------------------------
run_ok "7.2 precedence" "false
7
true" 'print(to_text(not true and false)).
print(to_text(1 + 2 * 3)).
print(to_text(not false or true)).'

# --- §7.4 short circuit --------------------------------------------------
run_ok "7.4 short circuit" "false
true" 'function boom() as Bool
  raise "boom".
end
let r1 be false and boom().
let r2 be true or boom().
print(to_text(r1)).
print(to_text(r2)).'

# --- §7.5 evaluation order ----------------------------------------------
run_ok "7.5 left to right" "12" 'let log be "".
function note(t as Text) as Text
  set log to log + t.
  return t.
end
let a be note("1") + note("2").
print(log).'
run_ok "7.5 record decl order" "AB" 'let log be "".
function note(t as Text) as Text
  set log to log + t.
  return t.
end
type Pair { a as Text, b as Text }
let p be Pair { b: note("B"), a: note("A") }.
print(log).'

# --- §8 modules ----------------------------------------------------------
run_ok "8 qualified module call" "2.0" 'use Math.
print(Math.sqrt(4.0)).'
reject "8 unresolved name" 'print(to_text(undefined_name)).'

# --- §9 depth-limited formatting (self-referential value) ---------------
run_match "9 depth limit" "[...]" 'use Collections.
let a be [].
Collections.push(a, a).
print(to_text(a)).'

# --- §12 stdlib contracts ------------------------------------------------
run_ok "12.2 Strings" "HI" 'use Strings.
print(Strings.upper("hi")).'
run_ok "12.1 Math" "4.0" 'use Math.
print(to_text(Math.pow(2.0, 2.0))).'

# --- §5.4 inference and operator typing errors ---------------------------
reject "5.4 mixed add" 'print(to_text(1 + "a")).'
reject "5.5 and on non-Bool" 'print(to_text(1 and true)).'
reject "5.4 annotation mismatch" 'let x as Int be "text".'

echo "spec: $pass passed, $fail failed"
[ "$fail" -eq 0 ]
