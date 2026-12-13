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

int main(void) {
  test_lex_basic();
  test_lex_dot_rules();
  test_lex_strings();
  test_lex_keywords();
  test_parse_program();
  test_parse_expressions();
  test_parse_errors();
  test_parse_control();
  printf("unit: %d checks, %d failures\n", checks, failures);
  return failures ? 1 : 0;
}
