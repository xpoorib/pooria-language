/* POORIA unit tests: lexer, parser, sema, verifier, VM pieces. */
#include "common.h"
#include "source.h"
#include "lexer.h"
#include "parser.h"
#include "ast.h"

static int failures = 0, checks = 0;

#define CHECK(cond, ...) do { \
    checks++; \
    if (!(cond)) { \
      failures++; \
      printf("FAIL %s:%d: ", __FILE__, __LINE__); \
      printf(__VA_ARGS__); \
      printf("\n"); \
    } \
  } while (0)

/* ---- lexer tests ------------------------------------------------------ */

static void test_lex_basic(void) {
  Source *s = source_from_string("<t>", "let x be 42. # comment\nset x to 1.5.");
  DiagList errs; diags_init(&errs);
  Lexer lx; lexer_init(&lx, s, &errs);
  TokenKind want[] = {
    TK_LET, TK_IDENT, TK_BE, TK_INT, TK_DOT_END,
    TK_SET, TK_IDENT, TK_TO, TK_FLOAT, TK_DOT_END, TK_EOF
  };
  for (int i = 0; ; i++) {
    Token t = lexer_next(&lx);
    CHECK(t.kind == want[i], "token %d: got %s want %s", i,
          token_kind_name(t.kind), token_kind_name(want[i]));
    if (t.kind == TK_INT) CHECK(t.i == 42, "int value %lld", (long long)t.i);
    if (t.kind == TK_FLOAT) CHECK(t.n == 1.5, "float value %f", t.n);
    int done = (t.kind == TK_EOF || t.kind == TK_ERROR);
    token_free(&t);
    if (done) break;
  }
  CHECK(errs.len == 0, "unexpected lexer errors: %d", errs.len);
  diags_free(&errs);
  source_free(s);
}

static void test_lex_dot_rules(void) {
  /* '.' before identifier = member; otherwise = statement end */
  Source *s = source_from_string("<t>", "a.b a. b 5.5 5.");
  DiagList errs; diags_init(&errs);
  Lexer lx; lexer_init(&lx, s, &errs);
  TokenKind want[] = {
    TK_IDENT, TK_DOT, TK_IDENT, TK_IDENT, TK_DOT_END, TK_IDENT,
    TK_FLOAT, TK_INT, TK_DOT_END, TK_EOF
  };
  for (int i = 0; ; i++) {
    Token t = lexer_next(&lx);
    CHECK(t.kind == want[i], "dot token %d: got %s want %s", i,
          token_kind_name(t.kind), token_kind_name(want[i]));
    if (t.kind == TK_FLOAT) CHECK(t.n == 5.5, "float %f", t.n);
    if (t.kind == TK_INT) CHECK(t.i == 5, "int %lld", (long long)t.i);
    int done = (t.kind == TK_EOF || t.kind == TK_ERROR);
    token_free(&t);
    if (done) break;
  }
  CHECK(errs.len == 0, "lexer errors: %d", errs.len);
  diags_free(&errs);
  source_free(s);
}

static void test_lex_strings(void) {
  Source *s = source_from_string("<t>", "\"hi\\n\\t\\\"there\" 0xFF 1_000 2e10");
  DiagList errs; diags_init(&errs);
  Lexer lx; lexer_init(&lx, s, &errs);
  Token t = lexer_next(&lx);
  CHECK(t.kind == TK_STRING, "want string got %s", token_kind_name(t.kind));
  CHECK(t.s && strcmp(t.s, "hi\n\t\"there") == 0, "string content: %s", t.s ? t.s : "(null)");
  token_free(&t);
  t = lexer_next(&lx);
  CHECK(t.kind == TK_INT && t.i == 255, "hex literal");
  token_free(&t);
  t = lexer_next(&lx);
  CHECK(t.kind == TK_INT && t.i == 1000, "underscore literal");
  token_free(&t);
  t = lexer_next(&lx);
  CHECK(t.kind == TK_FLOAT && t.n == 20000000000.0, "exponent literal got %f", t.kind == TK_FLOAT ? t.n : 0);
  token_free(&t);
  CHECK(errs.len == 0, "lexer errors: %d", errs.len);
  diags_free(&errs);
  source_free(s);
}

static void test_lex_keywords(void) {
  Source *s = source_from_string("<t>", "use type function native as let fix be set to if then else while do for in from by return break continue raise attempt rescue end and or not true false nil");
  DiagList errs; diags_init(&errs);
  Lexer lx; lexer_init(&lx, s, &errs);
  int n = 0;
  for (;;) {
    Token t = lexer_next(&lx);
    n++;
    if (t.kind == TK_EOF || t.kind == TK_ERROR) { token_free(&t); break; }
    CHECK(t.kind >= TK_USE && t.kind <= TK_NIL, "keyword %d got %s", n, token_kind_name(t.kind));
    token_free(&t);
  }
  CHECK(n == 33, "keyword count %d want 33", n); /* 32 keywords + EOF */
  CHECK(errs.len == 0, "lexer errors: %d", errs.len);
  diags_free(&errs);
  source_free(s);
}

/* ---- parser tests ----------------------------------------------------- */

static Node *parse_str(Arena *a, DiagList *errs, const char *src) {
  Source *s = source_from_string("<t>", src);
  Parser p;
  parser_init(&p, s, a, errs);
  Node *n = parse_program(&p);
  source_free(s);
  return n;
}

static void test_parse_program(void) {
  Arena a; arena_init(&a);
  DiagList errs; diags_init(&errs);
  const char *src =
    "use Math.\n"
    "type Point { x as Int, y as Int }\n"
    "function add(a as Int, b as Int) as Int\n"
    "  return a + b.\n"
    "end\n"
    "let p be Point { x: 1, y: 2 }.\n"
    "set p.x to add(p.x, 10).\n"
    "if p.x > 5 then print(\"big\"). else print(\"small\"). end\n";
  Node *prog = parse_str(&a, &errs, src);
  CHECK(prog != NULL, "parse failed: %s", errs.len ? errs.items[0].msg : "?");
  if (prog) {
    CHECK(prog->n_items == 6, "item count %d want 6", prog->n_items);
    CHECK(prog->items[0]->kind == N_USE, "item0 use");
    CHECK(prog->items[1]->kind == N_TYPEDECL, "item1 type");
    CHECK(prog->items[1]->n_items == 2, "type has 2 fields");
    CHECK(prog->items[2]->kind == N_FUNCDECL, "item2 func");
    CHECK(prog->items[2]->n_items == 2, "func has 2 params");
    CHECK(prog->items[2]->ret != NULL, "func return type");
    CHECK(prog->items[3]->kind == N_LET, "item3 let");
    CHECK(prog->items[3]->a->kind == N_RECLIT, "record literal");
    CHECK(prog->items[4]->kind == N_SET, "item4 set");
    CHECK(prog->items[4]->a->kind == N_MEMBER, "set member lvalue");
    CHECK(prog->items[5]->kind == N_IF, "item5 if");
    CHECK(prog->items[5]->c != NULL, "else branch");
  }
  CHECK(errs.len == 0, "parse errors: %s", errs.len ? errs.items[0].msg : "");
  diags_free(&errs);
  arena_free(&a);
}

static void test_parse_expressions(void) {
  Arena a; arena_init(&a);
  DiagList errs; diags_init(&errs);
  Node *prog = parse_str(&a, &errs,
    "let x be 1 + 2 * 3 - -4.\n"
    "let y be not true and false or 1 < 2.\n"
    "let z be xs[0].field(1, \"two\")[3].\n"
    "let l be [1, 2, 3].\n"
    "let m be { \"a\": 1, \"b\": 2 }.\n"
    "let f be function(n as Int) as Int\n return n.\n end.\n");
  CHECK(prog != NULL, "parse failed: %s", errs.len ? errs.items[0].msg : "?");
  if (prog) {
    CHECK(prog->n_items == 6, "items %d", prog->n_items);
    CHECK(prog->items[0]->a->kind == N_BINARY, "arith tree");
    CHECK(prog->items[2]->a->kind == N_INDEX, "postfix chain top is index");
    CHECK(prog->items[4]->a->kind == N_MAPLIT, "map literal");
    CHECK(prog->items[5]->a->kind == N_FUNCEXPR, "function expression");
  }
  CHECK(errs.len == 0, "parse errors: %s", errs.len ? errs.items[0].msg : "");
  diags_free(&errs);
  arena_free(&a);
}

static void test_parse_errors(void) {
  Arena a; arena_init(&a);
  DiagList errs; diags_init(&errs);
  Node *prog = parse_str(&a, &errs, "let x be 1\n"); /* missing '.' */
  CHECK(prog == NULL, "missing dot must fail");
  CHECK(errs.len == 1, "one error got %d", errs.len);
  diags_free(&errs);
  arena_free(&a);

  arena_init(&a);
  diags_init(&errs);
  prog = parse_str(&a, &errs, "set x = 5.\n"); /* '=' is illegal in POORIA */
  CHECK(prog == NULL, "'=' must fail");
  diags_free(&errs);
  arena_free(&a);
}

static void test_parse_control(void) {
  Arena a; arena_init(&a);
  DiagList errs; diags_init(&errs);
  Node *prog = parse_str(&a, &errs,
    "while ready do break. end\n"
    "for i from 1 to 10 by 2 do continue. end\n"
    "for item in items do print(item). end\n"
    "attempt\n risky().\nrescue e as Error\n print(e.message).\nend\n"
    "fix N be 3.\n"
    "native sqrt(x as Num) as Num.\n");
  CHECK(prog != NULL, "parse failed: %s", errs.len ? errs.items[0].msg : "?");
  if (prog) {
    CHECK(prog->n_items == 6, "items %d want 6", prog->n_items);
    CHECK(prog->items[0]->kind == N_WHILE, "while");
    CHECK(prog->items[1]->kind == N_FORRANGE, "for-range");
    CHECK(prog->items[1]->c != NULL, "has step");
    CHECK(prog->items[2]->kind == N_FORIN, "for-in");
    CHECK(prog->items[3]->kind == N_ATTEMPT, "attempt");
    CHECK(prog->items[3]->name && strcmp(prog->items[3]->name, "e") == 0, "rescue name");
    CHECK(prog->items[4]->kind == N_FIX, "fix");
    CHECK(prog->items[5]->kind == N_NATIVEDECL, "native");
  }
  CHECK(errs.len == 0, "parse errors: %s", errs.len ? errs.items[0].msg : "");
  diags_free(&errs);
  arena_free(&a);
}


/* ---- sema tests -------------------------------------------------------- */
#include "sema.h"

typedef struct { const char *src; int want_ok; const char *want_err_sub; } SemaCase;

static int sema_run(const char *src, DiagList *errs, Node **out_prog, Arena *a) {
  Source *s = source_from_string("<t>", src);
  Parser p;
  parser_init(&p, s, a, errs);
  Node *prog = parse_program(&p);
  source_free(s);
  if (!prog) return 0;
  if (out_prog) *out_prog = prog;
  static int rec_idx;
  SemaEnv env;
  memset(&env, 0, sizeof env);
  env.a = a;
  env.errs = errs;
  env.next_record_idx = &rec_idx;
  static ModuleInfo mod;
  memset(&mod, 0, sizeof mod);
  mod.name = "main";
  return sema_analyze(&env, prog, &mod, ".", POR_N_PRELUDE);
}

static void test_sema_ok(void) {
  const char *cases[] = {
    "let x be 1.\nset x to x + 2.\n",
    "let s be \"hi\".\nlet t be s + \" there\".\n",
    "function f(a as Int, b as Int) as Int\n return a * b.\nend\nlet r be f(2, 3).\n",
    "type P { x as Int }\nlet p be P { x: 1 }.\nset p.x to 9.\n",
    "let xs be [1, 2, 3].\nlet a be xs[0].\nset xs[1] to 5.\n",
    "let m be { \"a\": 1 }.\nlet v be m[\"a\"].\n",
    "if 1 < 2 then let a be 1. end\nwhile false do break. end\n",
    "for i from 1 to 3 do let s be i. end\n",
    "for x in [1,2] do let y be x. end\n",
    "attempt\n raise \"boom\".\nrescue e as Error\n let m be e.message.\nend\n",
    "let f be function(n as Int) as Int\n return n + 1.\nend.\nlet g be f(1).\n",
    "function fact(n as Int) as Int\n if n <= 1 then return 1.\n end\n return n * fact(n - 1).\nend\n",
    "let x as Num be 3.\n",             /* Int -> Num widening */
    "let e be 1 / 0.\n",                /* arithmetic type-wise fine */
    "fix PI be 3.\n",
    "let b be not (1 < 2) and true or false.\n",
    "native sq(x as Num) as Num.\nlet y be sq(2.0).\n",
  };
  for (int i = 0; i < (int)(sizeof cases / sizeof cases[0]); i++) {
    Arena a; arena_init(&a);
    DiagList errs; diags_init(&errs);
    int ok = sema_run(cases[i], &errs, NULL, &a);
    CHECK(ok, "sema case %d should pass: %s", i, errs.len ? errs.items[0].msg : "");
    diags_free(&errs);
    arena_free(&a);
  }
}

static void test_sema_errors(void) {
  SemaCase cases[] = {
    {"let x be 1.\nset y to 2.\n", 0, "undeclared"},
    {"let x be 1.\nx = 2.\n", 0, NULL},              /* parser error on '=' */
    {"let x be 1 + true.\n", 0, "requires two Int"},
    {"let x be 1.\nset x to \"s\".\n", 0, "cannot assign"},
    {"function f() as Int\nend\n", 0, "without returning"},
    {"function f() as Int\n return \"s\".\nend\n", 0, "cannot assign"},
    {"if 1 then let x be 1. end\n", 0, "must be Bool"},
    {"let x be undefined_name.\n", 0, "undefined"},
    {"type P { x as Int }\nlet p be P { y: 1 }.\n", 0, "no field 'y'"},
    {"type P { x as Int }\nlet p be P { x: \"s\" }.\n", 0, "expected Int"},
    {"fix k be 1.\nset k to 2.\n", 0, "fix"},
    {"break.\n", 0, "outside of a loop"},
    {"return 1.\n", 0, "outside of a function"},
    {"let x be 1.\nlet x be 2.\n", 0, "already declared"},
    {"let a be 1.\nlet b be a(1).\n", 0, "not callable"},
    {"let n be 1 + 1.5.\n", 0, "requires two Int"},
    {"let t be \"a\" < \"b\". let u be \"a\" < 1.\n", 0, "cannot order"},
    {"let xs be [1].\nlet v be xs[\"a\"].\n", 0, "index must be Int"},
    {"let x be 5.\n", 1, NULL},  /* sanity: valid */
    {"let l be [].\nlet x be l[0].\n", 1, NULL},
    {"while 1 do end\n", 0, "must be Bool"},
    {"let x be nil.\n", 0, "cannot infer"},
    {"let x as Any be nil.\n", 1, NULL},
    {"attempt\n let x be 1.\nrescue\n let y be 2.\nend\n", 1, NULL},
    {"let x be 1.\nset x to 2.\nset x to 3.\n", 1, NULL},
  };
  for (int i = 0; i < (int)(sizeof cases / sizeof cases[0]); i++) {
    Arena a; arena_init(&a);
    DiagList errs; diags_init(&errs);
    int ok = sema_run(cases[i].src, &errs, NULL, &a);
    CHECK(ok == cases[i].want_ok, "sema error-case %d: ok=%d want=%d (%s)",
          i, ok, cases[i].want_ok, errs.len ? errs.items[0].msg : "no error");
    if (!ok && cases[i].want_err_sub) {
      int found = 0;
      for (int j = 0; j < errs.len; j++)
        if (strstr(errs.items[j].msg, cases[i].want_err_sub)) found = 1;
      CHECK(found, "sema error-case %d: want substring '%s' in: %s",
            i, cases[i].want_err_sub, errs.len ? errs.items[0].msg : "(none)");
    }
    diags_free(&errs);
    arena_free(&a);
  }
}

static void test_sema_closures(void) {
  const char *src =
    "function outer() as Int\n"
    "  let counter be 0.\n"
    "  function bump() as Void\n"
    "    set counter to counter + 1.\n"
    "  end\n"
    "  bump().\n"
    "  bump().\n"
    "  return counter.\n"
    "end\n"
    "let n be outer().\n";
  Arena a; arena_init(&a);
  DiagList errs; diags_init(&errs);
  int ok = sema_run(src, &errs, NULL, &a);
  CHECK(ok, "closure sema failed: %s", errs.len ? errs.items[0].msg : "");
  diags_free(&errs);
  arena_free(&a);
}

int main(void) {
  test_lex_basic();
  test_lex_dot_rules();
  test_lex_strings();
  test_lex_keywords();
  test_parse_program();
  test_parse_expressions();
  test_parse_errors();
  test_parse_control();
  test_sema_ok();
  test_sema_errors();
  test_sema_closures();
  printf("unit: %d checks, %d failures\n", checks, failures);
  return failures ? 1 : 0;
}
