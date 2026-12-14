#ifndef POR_COMPILE_H
#define POR_COMPILE_H
/* The POORIA compilation driver: source -> lexer -> parser -> sema ->
 * IR -> bytecode image, with a module graph (imports resolved on demand,
 * cycle detection, dependency-first ordering).
 *
 * A CompileSession owns the arena, the image and the module table; the
 * REPL keeps one session alive across snippets so globals persist.
 */

#include "ast.h"
#include "bc.h"
#include "sema.h"

typedef struct CompileSession {
  Arena a;
  DiagList errs;
  Image img;
  Vec modules;        /* ModuleInfo* in registration (init) order */
  Vec loading;        /* char* keys currently being compiled (cycles) */
  Vec sources;        /* Source* owned by this session (freed in cs_free);
                         diagnostics and AST nodes reference source names */
  int entry_module;   /* index of the main module (-1 yet) */
  int next_global;    /* REPL: next free global slot of the main module */
  char *from_dir;     /* directory for resolving relative imports */
  int repl_print;     /* mark the last top-level expression for printing */
} CompileSession;

void cs_init(CompileSession *cs);
void cs_free(CompileSession *cs);
void cs_clear_errors(CompileSession *cs);

/* Compile a complete program from a file. Returns &cs->img (verified)
 * or NULL with diagnostics in cs->errs and *err set. */
Image *cs_compile_file(CompileSession *cs, const char *path, char **err);

/* Compile a REPL snippet against the session's persistent main module.
 * Returns &cs->img (verified) or NULL. */
Image *cs_compile_snippet(CompileSession *cs, const char *source, char **err);

/* Compile a standalone program from a string (tests). */
Image *cs_compile_string(CompileSession *cs, const char *name,
                         const char *source, char **err);

#endif
