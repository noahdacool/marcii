# marcii: plain POSIX Makefile (SPEC.md § Implementation, OP-44).
#
#   make            release build, producing ./marcii
#   make debug      -O0 -g with AddressSanitizer and UndefinedBehaviorSanitizer,
#                   producing build/debug/marcii
#   make test       every test, run against the debug build
#   make install    copy ./marcii to $(DESTDIR)$(PREFIX)/bin
#   make clean      remove build output
#
# Pick the compiler with CC, for example `make CC=clang`. PREFIX defaults to
# /usr/local, as in `make install PREFIX=$HOME/.local`.

.POSIX:
.SUFFIXES:

CC = cc
AR = ar
CFLAGS = -O2
LDFLAGS =
LDLIBS =
PREFIX = /usr/local
DESTDIR =

# Flags that every build of marcii's own code uses (CLAUDE.md).
STD = -std=c11 -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700
WARN = -Wall -Wextra -Wpedantic -Werror
INCLUDES = -Isrc -Ivendor/libyaml/include

# make debug and make test use these in place of CFLAGS and LDFLAGS.
# OP-70: GCC on macOS has no working AddressSanitizer, so there use
#   make test SANITIZE="-fsanitize=undefined -fno-sanitize-recover=all"
SANITIZE = -fsanitize=address,undefined -fno-sanitize-recover=all
DEBUG_CFLAGS = -O0 -g -fno-omit-frame-pointer $(SANITIZE)
DEBUG_LDFLAGS = $(SANITIZE)

# The object directory and the program. make debug sets both.
B = build/release
PROG = marcii

COMPILE = $(CC) $(STD) $(WARN) $(CFLAGS) $(INCLUDES)

# marcii's objects and headers. A new module adds its object to OBJS, its
# header to HDRS, and a rule below.
OBJS = $(B)/main.o $(B)/standard_flf.o $(B)/arena.o $(B)/args.o \
	$(B)/config.o $(B)/defaults.o $(B)/diag.o $(B)/figfont.o \
	$(B)/fontdb.o $(B)/layout.o $(B)/live.o $(B)/markdown.o \
	$(B)/output.o $(B)/prompt.o $(B)/render.o $(B)/smush.o $(B)/style.o \
	$(B)/term.o $(B)/theme.o $(B)/utf8.o $(B)/yamltree.o
HDRS = src/arena.h src/args.h src/config.h src/defaults.h src/diag.h \
	src/figfont.h src/fontdb.h src/layout.h src/live.h src/markdown.h \
	src/output.h src/prompt.h src/render.h src/smush.h src/style.h \
	src/term.h src/theme.h src/utf8.h src/yamltree.h

# Every object depends on every header, on this file, and on $(B)/flags,
# which changes whenever the compiler or the flags do.
DEPS = Makefile $(B)/flags src/gen/standard_flf.h $(HDRS)

# CC, AR and LDLIBS are passed on explicitly: GNU make 3.81, the make that
# macOS ships, drops the caller's command-line macros when a sub-make gets
# macros of its own.
DEBUG_MAKE = $(MAKE) CC="$(CC)" AR="$(AR)" LDLIBS="$(LDLIBS)" \
	B=build/debug PROG=build/debug/marcii \
	CFLAGS="$(DEBUG_CFLAGS)" LDFLAGS="$(DEBUG_LDFLAGS)"

all: $(PROG)

debug:
	$(DEBUG_MAKE) build/debug/marcii

test:
	$(DEBUG_MAKE) build/debug/marcii build/debug/test_embed \
		build/debug/test_arena build/debug/test_diag build/debug/test_utf8 \
		build/debug/test_figfont build/debug/figfont_dump \
		build/debug/test_yamltree build/debug/test_config \
		build/debug/test_args build/debug/test_markdown \
		build/debug/test_smush build/debug/smush_dump \
		build/debug/test_fontdb build/debug/test_render \
		build/debug/test_theme build/debug/test_style \
		build/debug/test_term build/debug/test_output \
		build/debug/test_prompt build/debug/test_live \
		build/debug/pty_run
	build/debug/test_embed data/standard.flf
	build/debug/test_arena
	build/debug/test_diag
	build/debug/test_utf8
	build/debug/test_figfont data/standard.flf
	build/debug/test_yamltree
	build/debug/test_config tests/default-config.yaml
	build/debug/test_args
	build/debug/test_markdown tests/parser/*.txt
	build/debug/test_smush
	build/debug/test_fontdb
	build/debug/test_render
	build/debug/test_theme
	build/debug/test_style
	build/debug/test_term
	build/debug/test_output
	build/debug/test_prompt
	build/debug/test_live
	sh tests/standard_font.sh data/standard.flf
	sh tests/figlet_fonts.sh build/debug/figfont_dump
	sh tests/figlet_render.sh build/debug/smush_dump tests/figlet_samples.txt
	sh tests/figlet_lines.sh build/debug/marcii build/debug/smush_dump \
		tests/figlet_samples.txt
	sh tests/exit_status.sh build/debug/marcii
	sh tests/config.sh build/debug/marcii tests/default-config.yaml
	sh tests/run.sh build/debug/marcii

install: marcii
	mkdir -p "$(DESTDIR)$(PREFIX)/bin"
	cp marcii "$(DESTDIR)$(PREFIX)/bin/marcii.tmp"
	chmod 755 "$(DESTDIR)$(PREFIX)/bin/marcii.tmp"
	mv -f "$(DESTDIR)$(PREFIX)/bin/marcii.tmp" "$(DESTDIR)$(PREFIX)/bin/marcii"

clean:
	rm -rf build src/gen tests/out marcii

# Rewritten only when its text changes, so that switching CC, CFLAGS or
# SANITIZE rebuilds everything instead of mixing old and new objects.
$(B)/flags: FORCE
	@mkdir -p $(B)
	@echo '$(CC) $(STD) $(WARN) $(CFLAGS) $(LDFLAGS) $(LDLIBS)' > $@.new; \
	if cmp -s $@.new $@; then rm -f $@.new; else mv -f $@.new $@; fi

FORCE:

$(PROG): $(OBJS) $(B)/libyaml.a
	$(CC) $(LDFLAGS) -o $@ $(OBJS) $(B)/libyaml.a $(LDLIBS)

# marcii's own modules.

$(B)/main.o: src/main.c $(DEPS)
	@mkdir -p $(B)
	$(COMPILE) -c src/main.c -o $@

$(B)/arena.o: src/arena.c $(DEPS)
	@mkdir -p $(B)
	$(COMPILE) -c src/arena.c -o $@

$(B)/config.o: src/config.c $(DEPS)
	@mkdir -p $(B)
	$(COMPILE) -c src/config.c -o $@

$(B)/defaults.o: src/defaults.c $(DEPS)
	@mkdir -p $(B)
	$(COMPILE) -c src/defaults.c -o $@

$(B)/diag.o: src/diag.c $(DEPS)
	@mkdir -p $(B)
	$(COMPILE) -c src/diag.c -o $@

$(B)/utf8.o: src/utf8.c $(DEPS)
	@mkdir -p $(B)
	$(COMPILE) -c src/utf8.c -o $@

$(B)/figfont.o: src/figfont.c $(DEPS)
	@mkdir -p $(B)
	$(COMPILE) -c src/figfont.c -o $@

$(B)/smush.o: src/smush.c $(DEPS)
	@mkdir -p $(B)
	$(COMPILE) -c src/smush.c -o $@

$(B)/args.o: src/args.c $(DEPS)
	@mkdir -p $(B)
	$(COMPILE) -c src/args.c -o $@

$(B)/markdown.o: src/markdown.c $(DEPS)
	@mkdir -p $(B)
	$(COMPILE) -c src/markdown.c -o $@

$(B)/yamltree.o: src/yamltree.c $(DEPS)
	@mkdir -p $(B)
	$(COMPILE) -c src/yamltree.c -o $@

$(B)/fontdb.o: src/fontdb.c $(DEPS)
	@mkdir -p $(B)
	$(COMPILE) -c src/fontdb.c -o $@

$(B)/render.o: src/render.c $(DEPS)
	@mkdir -p $(B)
	$(COMPILE) -c src/render.c -o $@

$(B)/theme.o: src/theme.c $(DEPS)
	@mkdir -p $(B)
	$(COMPILE) -c src/theme.c -o $@

$(B)/style.o: src/style.c $(DEPS)
	@mkdir -p $(B)
	$(COMPILE) -c src/style.c -o $@

$(B)/layout.o: src/layout.c $(DEPS)
	@mkdir -p $(B)
	$(COMPILE) -c src/layout.c -o $@

$(B)/output.o: src/output.c $(DEPS)
	@mkdir -p $(B)
	$(COMPILE) -c src/output.c -o $@

$(B)/term.o: src/term.c $(DEPS)
	@mkdir -p $(B)
	$(COMPILE) -c src/term.c -o $@

$(B)/prompt.o: src/prompt.c $(DEPS)
	@mkdir -p $(B)
	$(COMPILE) -c src/prompt.c -o $@

$(B)/live.o: src/live.c $(DEPS)
	@mkdir -p $(B)
	$(COMPILE) -c src/live.c -o $@

# The Standard font, built into the binary (OP-05): tools/embed turns
# data/standard.flf into a C byte array in src/gen/.

$(B)/standard_flf.o: src/gen/standard_flf.c $(DEPS)
	@mkdir -p $(B)
	$(COMPILE) -c src/gen/standard_flf.c -o $@

src/gen/standard_flf.h: data/standard.flf tools/embed.c Makefile
	@mkdir -p $(B) src/gen
	$(CC) $(STD) $(WARN) $(CFLAGS) $(LDFLAGS) -o $(B)/embed tools/embed.c
	$(B)/embed standard_flf data/standard.flf \
		src/gen/standard_flf.c src/gen/standard_flf.h

src/gen/standard_flf.c: src/gen/standard_flf.h

# libyaml, vendored unmodified (vendor/libyaml/VERSION). Its warnings are not
# ours to fix, so it builds without marcii's warning flags.

YAML_DEFS = -DYAML_VERSION_MAJOR=0 -DYAML_VERSION_MINOR=2 \
	-DYAML_VERSION_PATCH=5 -DYAML_VERSION_STRING='"0.2.5"'
YAML_NAMES = api dumper emitter loader parser reader scanner writer
YAML_SRCS = vendor/libyaml/src/api.c vendor/libyaml/src/dumper.c \
	vendor/libyaml/src/emitter.c vendor/libyaml/src/loader.c \
	vendor/libyaml/src/parser.c vendor/libyaml/src/reader.c \
	vendor/libyaml/src/scanner.c vendor/libyaml/src/writer.c
YAML_OBJS = $(B)/libyaml/api.o $(B)/libyaml/dumper.o \
	$(B)/libyaml/emitter.o $(B)/libyaml/loader.o \
	$(B)/libyaml/parser.o $(B)/libyaml/reader.o \
	$(B)/libyaml/scanner.o $(B)/libyaml/writer.o

$(B)/libyaml.a: $(YAML_SRCS) vendor/libyaml/src/yaml_private.h \
		vendor/libyaml/include/yaml.h Makefile $(B)/flags
	@mkdir -p $(B)/libyaml
	for f in $(YAML_NAMES); do \
		$(CC) $(STD) $(CFLAGS) $(YAML_DEFS) -Ivendor/libyaml/include \
			-c vendor/libyaml/src/$$f.c -o $(B)/libyaml/$$f.o || exit 1; \
	done
	rm -f $@
	$(AR) -rcs $@ $(YAML_OBJS)

# Tests. Each unit test program links the modules it tests, and
# tests/unit/unit.c, the helpers they share.

UNIT_DEPS = tests/unit/unit.h $(B)/unit.o $(DEPS)

$(B)/test_embed: tests/unit/test_embed.c $(B)/standard_flf.o $(DEPS)
	$(COMPILE) $(LDFLAGS) -o $@ tests/unit/test_embed.c $(B)/standard_flf.o

$(B)/unit.o: tests/unit/unit.c tests/unit/unit.h $(DEPS)
	@mkdir -p $(B)
	$(COMPILE) -c tests/unit/unit.c -o $@

$(B)/test_arena: tests/unit/test_arena.c $(B)/arena.o $(B)/diag.o \
		$(UNIT_DEPS)
	$(COMPILE) $(LDFLAGS) -o $@ tests/unit/test_arena.c $(B)/unit.o \
		$(B)/arena.o $(B)/diag.o $(LDLIBS)

$(B)/test_diag: tests/unit/test_diag.c $(B)/diag.o $(UNIT_DEPS)
	$(COMPILE) $(LDFLAGS) -o $@ tests/unit/test_diag.c $(B)/unit.o \
		$(B)/diag.o $(LDLIBS)

$(B)/test_utf8: tests/unit/test_utf8.c $(B)/utf8.o $(B)/diag.o $(UNIT_DEPS)
	$(COMPILE) $(LDFLAGS) -o $@ tests/unit/test_utf8.c $(B)/unit.o \
		$(B)/utf8.o $(B)/diag.o $(LDLIBS)

# The font parser and what it uses.
FIGFONT_OBJS = $(B)/figfont.o $(B)/standard_flf.o $(B)/arena.o $(B)/diag.o \
	$(B)/utf8.o

$(B)/test_figfont: tests/unit/test_figfont.c $(FIGFONT_OBJS) $(UNIT_DEPS)
	$(COMPILE) $(LDFLAGS) -o $@ tests/unit/test_figfont.c $(B)/unit.o \
		$(FIGFONT_OBJS) $(LDLIBS)

# tests/figlet_fonts.sh's helper: prints what the parser reads from fonts.
$(B)/figfont_dump: tests/figfont_dump.c $(FIGFONT_OBJS) $(DEPS)
	$(COMPILE) $(LDFLAGS) -o $@ tests/figfont_dump.c $(FIGFONT_OBJS) \
		$(LDLIBS)

# Smushing, and drawing one string in one font.
$(B)/test_smush: tests/unit/test_smush.c $(B)/smush.o $(FIGFONT_OBJS) \
		$(UNIT_DEPS)
	$(COMPILE) $(LDFLAGS) -o $@ tests/unit/test_smush.c $(B)/unit.o \
		$(B)/smush.o $(FIGFONT_OBJS) $(LDLIBS)

# tests/figlet_render.sh's helper: draws strings as figlet does.
$(B)/smush_dump: tests/smush_dump.c $(B)/smush.o $(FIGFONT_OBJS) $(DEPS)
	$(COMPILE) $(LDFLAGS) -o $@ tests/smush_dump.c $(B)/smush.o \
		$(FIGFONT_OBJS) $(LDLIBS)

$(B)/test_args: tests/unit/test_args.c $(B)/args.o $(B)/arena.o \
		$(B)/diag.o $(UNIT_DEPS)
	$(COMPILE) $(LDFLAGS) -o $@ tests/unit/test_args.c $(B)/unit.o \
		$(B)/args.o $(B)/arena.o $(B)/diag.o $(LDLIBS)

$(B)/test_yamltree: tests/unit/test_yamltree.c $(B)/yamltree.o \
		$(B)/arena.o $(B)/diag.o $(B)/libyaml.a $(UNIT_DEPS)
	$(COMPILE) $(LDFLAGS) -o $@ tests/unit/test_yamltree.c $(B)/unit.o \
		$(B)/yamltree.o $(B)/arena.o $(B)/diag.o $(B)/libyaml.a $(LDLIBS)

CONFIG_TEST_OBJS = $(B)/config.o $(B)/defaults.o $(B)/yamltree.o \
	$(B)/arena.o $(B)/diag.o

$(B)/test_config: tests/unit/test_config.c $(CONFIG_TEST_OBJS) \
		$(B)/libyaml.a $(UNIT_DEPS)
	$(COMPILE) $(LDFLAGS) -o $@ tests/unit/test_config.c $(B)/unit.o \
		$(CONFIG_TEST_OBJS) $(B)/libyaml.a $(LDLIBS)

# The font index and the missing-glyph order. test_fontdb reads config
# files with config_load, as marcii does.
$(B)/test_fontdb: tests/unit/test_fontdb.c $(B)/fontdb.o $(FIGFONT_OBJS) \
		$(CONFIG_TEST_OBJS) $(B)/libyaml.a $(UNIT_DEPS)
	$(COMPILE) $(LDFLAGS) -o $@ tests/unit/test_fontdb.c $(B)/unit.o \
		$(B)/fontdb.o $(B)/figfont.o $(B)/standard_flf.o $(B)/utf8.o \
		$(CONFIG_TEST_OBJS) $(B)/libyaml.a $(LDLIBS)

$(B)/test_render: tests/unit/test_render.c $(B)/render.o $(B)/smush.o \
		$(FIGFONT_OBJS) $(UNIT_DEPS)
	$(COMPILE) $(LDFLAGS) -o $@ tests/unit/test_render.c $(B)/unit.o \
		$(B)/render.o $(B)/smush.o $(FIGFONT_OBJS) $(LDLIBS)

# Themes (M8): the theme index, reading themes and choosing one. Themes
# find their folders as fonts do, so fontdb.o comes along.
THEME_OBJS = $(B)/theme.o $(B)/fontdb.o $(FIGFONT_OBJS) $(CONFIG_TEST_OBJS)

$(B)/test_theme: tests/unit/test_theme.c $(THEME_OBJS) $(B)/libyaml.a \
		$(UNIT_DEPS)
	$(COMPILE) $(LDFLAGS) -o $@ tests/unit/test_theme.c $(B)/unit.o \
		$(B)/theme.o $(B)/fontdb.o $(B)/figfont.o $(B)/standard_flf.o \
		$(B)/utf8.o $(CONFIG_TEST_OBJS) $(B)/libyaml.a $(LDLIBS)

# Styles: style keys, font chains and the default font. test_style reads
# blocks with the Markdown parser, as marcii will.
$(B)/test_style: tests/unit/test_style.c $(B)/style.o $(B)/markdown.o \
		$(THEME_OBJS) $(B)/libyaml.a $(UNIT_DEPS)
	$(COMPILE) $(LDFLAGS) -o $@ tests/unit/test_style.c $(B)/unit.o \
		$(B)/style.o $(B)/markdown.o $(B)/theme.o $(B)/fontdb.o \
		$(B)/figfont.o $(B)/standard_flf.o $(B)/utf8.o \
		$(CONFIG_TEST_OBJS) $(B)/libyaml.a $(LDLIBS)

# The terminal: TTY detection, width and color capability. test_term
# measures a pseudo-terminal of its own.
$(B)/test_term: tests/unit/test_term.c $(B)/term.o $(B)/diag.o \
		$(UNIT_DEPS)
	$(COMPILE) $(LDFLAGS) -o $@ tests/unit/test_term.c $(B)/unit.o \
		$(B)/term.o $(B)/diag.o $(LDLIBS)

# Output: rows of cells to plain text and to color, the -o file, and the
# rows a pause prompt takes.
$(B)/test_output: tests/unit/test_output.c $(B)/output.o $(B)/term.o \
		$(B)/utf8.o $(B)/diag.o $(UNIT_DEPS)
	$(COMPILE) $(LDFLAGS) -o $@ tests/unit/test_output.c $(B)/unit.o \
		$(B)/output.o $(B)/term.o $(B)/utf8.o $(B)/diag.o $(LDLIBS)

# The numbered lists and prompts, and live mode, each on a pseudo-terminal
# the test opens itself.
$(B)/test_prompt: tests/unit/test_prompt.c $(B)/prompt.o $(B)/term.o \
		$(B)/utf8.o $(B)/arena.o $(B)/diag.o $(UNIT_DEPS)
	$(COMPILE) $(LDFLAGS) -o $@ tests/unit/test_prompt.c $(B)/unit.o \
		$(B)/prompt.o $(B)/term.o $(B)/utf8.o $(B)/arena.o $(B)/diag.o \
		$(LDLIBS)

$(B)/test_live: tests/unit/test_live.c $(B)/live.o $(B)/term.o \
		$(B)/arena.o $(B)/diag.o $(UNIT_DEPS)
	$(COMPILE) $(LDFLAGS) -o $@ tests/unit/test_live.c $(B)/unit.o \
		$(B)/live.o $(B)/term.o $(B)/arena.o $(B)/diag.o $(LDLIBS)

# tests/run.sh's helper for the golden cases that run on a terminal.
$(B)/pty_run: tests/pty_run.c $(DEPS)
	$(COMPILE) $(LDFLAGS) -o $@ tests/pty_run.c $(LDLIBS)

# The parser tests read their cases from tests/parser/*.txt.
$(B)/test_markdown: tests/unit/test_markdown.c $(B)/markdown.o \
		$(B)/arena.o $(B)/diag.o $(B)/utf8.o $(UNIT_DEPS)
	$(COMPILE) $(LDFLAGS) -o $@ tests/unit/test_markdown.c $(B)/unit.o \
		$(B)/markdown.o $(B)/arena.o $(B)/diag.o $(B)/utf8.o $(LDLIBS)

.PHONY: all debug test install clean FORCE
