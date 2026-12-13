# POORIA build
CC      ?= gcc
CFLAGS  ?= -std=c11 -Wall -Wextra -O2 -g
CFLAGS  += -Isrc
LDFLAGS ?= -lm

CORE_SRC = src/common.c src/source.c src/lexer.c src/type.c src/parser.c \
           src/sema.c src/ir.c src/codegen.c src/lower.c src/bc.c \
           src/format.c src/verify.c src/value.c src/gc.c src/vm.c \
           src/natives.c src/stdlib_gen.c src/compile.c src/disasm.c

CLI_SRC  = src/cli.c src/repl.c

HDRS     = $(wildcard src/*.h)

all: por

# embedded standard-library sources (generated from lib/*.por)
src/stdlib_gen.c: lib/*.por tools/embed.py
	python3 tools/embed.py lib src/stdlib_gen.c

src/stdlib_gen.h: src/stdlib_gen.c
	@touch src/stdlib_gen.h

por: $(CORE_SRC) $(CLI_SRC) $(HDRS) src/stdlib_gen.c
	$(CC) $(CFLAGS) -o $@ $(CORE_SRC) $(CLI_SRC) $(LDFLAGS)

tests/unit: $(CORE_SRC) tests/unit.c $(HDRS) src/stdlib_gen.c
	$(CC) $(CFLAGS) -o $@ $(CORE_SRC) tests/unit.c $(LDFLAGS)

test: por tests/unit
	./tests/unit
	bash tests/integration.sh

clean:
	rm -f por tests/unit src/stdlib_gen.c

.PHONY: all test clean
