/*
 * marcii: render Markdown as large ASCII-art text with FIGlet fonts.
 *
 * main follows SPEC.md § Architecture, run sequence: it parses the command
 * line (args.c), runs --init, loads the config (config.c), prints the help
 * and the version, and renders -e's text and the input files as plain
 * text: fonts (fontdb.c), the theme (theme.c) and the styles (style.c) are
 * set up once, then each input goes block by block through the parser
 * (markdown.c), the layout (layout.c) and the output (output.c).
 *
 * The output goes to the terminal, in color when color is on, and to the
 * -o file (output.c); term.c says whether standard output is a terminal,
 * how wide it is and how many colors it shows.
 *
 * Still to come (PLAN.md): -l, the prompts of ask, pause, live mode and
 * standard input (M11).
 */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "arena.h"
#include "args.h"
#include "config.h"
#include "diag.h"
#include "fontdb.h"
#include "layout.h"
#include "markdown.h"
#include "output.h"
#include "style.h"
#include "term.h"
#include "theme.h"
#include "utf8.h"

/*
 * OP-68: --version prints "marcii X.Y.Z". The number follows Semantic
 * Versioning: 0.x while v1 is being built, then 1.0.0 at its release.
 */
#define MARCII_VERSION "0.1.0"

/* Prints text on stdout. A failed write is a runtime error. */
static void print(const char *text)
{
    if (fputs(text, stdout) == EOF || fflush(stdout) != 0) {
        diag_error(DIAG_EXIT_RUNTIME, "write error: %s", strerror(errno));
    }
}

/*
 * Run sequence, step 1. OP-36: an ill-formed argument list prints the help
 * message and exits with code 2. The help goes to stderr, where
 * diagnostics go (OP-43), and diag prints the reason after it, so that the
 * reason is the last line on the screen.
 */
static void usage_error(const char *reason)
{
    fflush(stdout);
    fputs(args_help(), stderr);
    diag_error(DIAG_EXIT_USAGE, "%s", reason);
}

/*
 * Reads the file path into a, setting *len to its size. Returns NULL after
 * reporting an error (exit code 1), such as a file that does not exist.
 */
static char *read_input(struct arena *a, const char *path, size_t *len)
{
    FILE *fp = fopen(path, "rb");
    char *buf = NULL;
    size_t cap = 0;
    size_t n = 0;

    if (fp == NULL) {
        diag_error(DIAG_EXIT_RUNTIME, "%s: %s", path, strerror(errno));
        return NULL;
    }
    for (;;) {
        size_t want;
        size_t got;

        if (n == cap) {
            size_t c = cap == 0 ? 8192 : cap * 2;

            buf = arena_realloc(a, buf, cap, c);
            cap = c;
        }
        want = cap - n;
        got = fread(buf + n, 1, want, fp);
        n += got;
        if (got < want) {
            break;
        }
    }
    if (ferror(fp)) {
        int e = errno;

        fclose(fp);
        diag_error(DIAG_EXIT_RUNTIME, "%s: %s", path, strerror(e));
        return NULL;
    }
    fclose(fp);
    *len = n;
    return buf;
}

/* Lays out one input, text[0..len), block by block (run sequence, step 7). */
static void render_input(struct layout *lay, const struct config *cfg,
                         struct arena *a, const char *text, size_t len)
{
    struct md_options mo;
    struct md_parser *p;
    const struct md_block *b;

    mo.indent_spaces = cfg->indent.spaces;
    p = md_open(a, text, len, &mo);
    layout_input(lay);
    while ((b = md_next(p)) != NULL) {
        layout_block(lay, b);
    }
    layout_input_end(lay);
}

/*
 * The run's wrap setting (§ Wrapping): -w's when it gives a valid one,
 * else the config's. OP-29: an invalid combination is a warning, and the
 * config's setting is used. OP-81: a width alone keeps the config's mode.
 */
static struct config_wrap run_wrap(const struct options *opts,
                                   const struct config *cfg,
                                   struct arena *a)
{
    struct config_wrap w;
    size_t len = 1;
    size_t i;
    char *joined;

    if (opts->wrap_count == 0) {
        return cfg->wrap;
    }
    if (config_parse_wrap(opts->wrap, opts->wrap_count, &w)) {
        if (w.modes == 0) {
            w.modes = cfg->wrap.modes;
        }
        return w;
    }
    for (i = 0; i < opts->wrap_count; i++) {
        len += strlen(opts->wrap[i]) + 1;
    }
    joined = arena_alloc(a, len);
    joined[0] = '\0';
    for (i = 0; i < opts->wrap_count; i++) {
        if (i > 0) {
            strcat(joined, ",");
        }
        strcat(joined, opts->wrap[i]);
    }
    diag_warn("invalid -w value '%s'; using the config's wrap setting",
              joined);
    return cfg->wrap;
}

/*
 * OP-30: the width, 0 for no limit. A width in the wrap setting replaces
 * the one the output would have (§ Wrapping). Otherwise output to a
 * terminal, when tty is 1, takes width.terminal, auto being the
 * terminal's own width, and other output width.other. OP-153: a terminal
 * that reports no width leaves the width unlimited, as when no width
 * applies at all.
 */
static int run_width(const struct config_wrap *w, const struct config *cfg,
                     int tty)
{
    if (w->width > 0) {
        return w->width;
    }
    if (!tty) {
        return cfg->width.other;
    }
    if (cfg->width.terminal != CONFIG_WIDTH_AUTO) {
        return cfg->width.terminal;
    }
    return term_width(STDOUT_FILENO);
}

/*
 * OP-32: whether the terminal output is in color. --color decides, else
 * the config's color key; auto turns color on when standard output is a
 * terminal, when tty is 1, and the environment allows it.
 */
static int run_color(const struct options *opts, const struct config *cfg,
                     int tty)
{
    enum config_color c = cfg->color;

    switch (opts->color) {
    case ARGS_COLOR_UNSET:
        break;
    case ARGS_COLOR_AUTO:
        c = CONFIG_COLOR_AUTO;
        break;
    case ARGS_COLOR_ALWAYS:
        c = CONFIG_COLOR_ALWAYS;
        break;
    case ARGS_COLOR_NEVER:
        c = CONFIG_COLOR_NEVER;
        break;
    }
    return term_color(c, tty);
}

/*
 * Run sequence, steps 5 to 7: indexes the fonts, resolves the theme and the
 * default font, and renders each input.
 */
static void render(const struct options *opts, const struct config *cfg,
                   struct arena *setup)
{
    struct fontdb db;
    struct theme_index themes;
    const struct theme *theme;
    struct styles styles;
    struct config_wrap wrap;
    struct layout_options lo;
    struct layout_sink sink;
    struct layout lay;
    struct output out;
    int tty = term_is_tty(STDOUT_FILENO);
    size_t i;

    if (opts->example && opts->example_text == NULL) {
        diag_error(DIAG_EXIT_RUNTIME, "not built yet: live mode (-e with "
                   "no text)");
        return;
    }

    /*
     * Output always goes to the terminal (Settled), in color when color is
     * on (OP-32), in the colors the terminal shows (OP-10). OP-31, OP-154:
     * the -o file is opened, and emptied, before anything is asked or
     * rendered; when it cannot be, the run stops here.
     */
    output_open(&out, stdout, run_color(opts, cfg, tty), term_depth());
    if (opts->out != NULL
        && !output_file(&out, opts->out, opts->inputs, opts->input_count)) {
        output_close(&out);
        return;
    }

    /* Step 5: only names are read here; fonts are read when used. */
    fontdb_open(&db, &cfg->font_paths, opts->paths, opts->path_count);

    /*
     * Step 6. There is no terminal to ask on until M11 (prompt.c), so ask
     * is skipped with a warning (OP-42).
     */
    theme_index_open(&themes, &cfg->theme_paths);
    theme = theme_resolve(&themes, opts->themes, opts->theme_count, cfg,
                          NULL, NULL);
    style_open(&styles, theme, opts->fonts, opts->font_count, cfg, &db, NULL,
               NULL);

    wrap = run_wrap(opts, cfg, setup);
    lo.width = run_width(&wrap, cfg, tty);
    lo.wrap = wrap.modes;
    lo.indent_columns = cfg->indent.columns;
    lo.align = cfg->align;

    output_sink(&out, &sink);
    layout_open(&lay, &styles, &lo, &sink);

    /* Step 7: each input in turn, in an arena of its own. */
    if (opts->example) {
        struct arena a;

        arena_init(&a);
        render_input(&lay, cfg, &a, opts->example_text,
                     strlen(opts->example_text));
        arena_free(&a);
    }
    for (i = 0; i < opts->input_count && !output_failed(&out); i++) {
        const char *path = opts->inputs[i];
        struct arena a;
        char *text;
        size_t len;

        if (strcmp(path, "-") == 0) {
            diag_error(DIAG_EXIT_RUNTIME, "not built yet: reading standard "
                       "input (-)");
            continue;
        }
        arena_init(&a);
        /* OP-146: an input that cannot be read is an error; the next one is
           still rendered, as cat does. */
        text = read_input(&a, path, &len);
        if (text != NULL) {
            render_input(&lay, cfg, &a, text, len);
        }
        arena_free(&a);
    }

    layout_close(&lay);
    output_close(&out);
    style_close(&styles);
    theme_index_free(&themes);
    fontdb_free(&db);
}

int main(int argc, char **argv)
{
    struct arena setup;
    struct options opts;
    struct config cfg;
    const char *reason;

    /* OP-71: display widths are measured in a UTF-8 locale. */
    utf8_init_locale();
    arena_init(&setup);

    /* Step 1: parse the arguments. */
    reason = args_parse(&opts, argc, (const char *const *)argv, &setup);
    if (reason != NULL) {
        usage_error(reason);
        arena_free(&setup);
        return diag_finish();
    }

    /*
     * Step 2. OP-66: --init creates the config folder and files at the
     * default location. It stands alone (OP-97), so the run then only
     * loads the config, which reports a config.yaml that is invalid.
     */
    if (opts.init) {
        config_init();
    }

    /*
     * Step 3. OP-13, OP-14, OP-83: the built-in defaults, overlaid by
     * config.yaml or by the file --config names. A missing config.yaml is
     * silent; a missing --config file, or a file that is invalid, warns.
     */
    config_load(&cfg, opts.config);

    /*
     * Step 4: -h, --version or -l prints and exits, and a run with --init
     * just ends. -h, --version and --init stand alone (OP-69, OP-97), so
     * nothing else was given with them.
     */
    if (opts.help) {
        print(args_help());
    } else if (opts.version) {
        print("marcii " MARCII_VERSION "\n");
    } else if (opts.list != 0) {
        /* Until M11 builds listing (PLAN.md). */
        diag_error(DIAG_EXIT_RUNTIME, "not built yet: -l");
    } else if (opts.example || opts.input_count > 0) {
        render(&opts, &cfg, &setup);
    }
    config_free(&cfg);
    arena_free(&setup);
    return diag_finish();
}
