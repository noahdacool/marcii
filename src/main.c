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
 * The interactive parts (§ Interactive behavior): -l prints the numbered
 * lists of fonts and themes that the prompts of ask show (prompt.c); the
 * prompts, the keys that end a pause and live mode (live.c) read the
 * terminal, /dev/tty (term.c); a pause waits on a terminal unless
 * --static is given (output.c); and "-" reads standard input (OP-22).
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
#include "live.h"
#include "markdown.h"
#include "output.h"
#include "prompt.h"
#include "style.h"
#include "term.h"
#include "theme.h"
#include "utf8.h"

/*
 * OP-68: --version prints "marcii X.Y.Z". The number follows Semantic
 * Versioning: 0.x while v1 is being built, then 1.0.0 at its release.
 */
#define MARCII_VERSION "0.1.0"

/*
 * Prints text on stdout. A failed write is a runtime error. Returns 1, or
 * 0 after reporting the error.
 */
static int print(const char *text)
{
    if (fputs(text, stdout) == EOF || fflush(stdout) != 0) {
        diag_error(DIAG_EXIT_RUNTIME, "write error: %s", strerror(errno));
        return 0;
    }
    return 1;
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
 * OP-22: reads standard input, "-", to its end into a, setting *len to its
 * size, so that Ctrl+C ends the wait when the input comes from a terminal.
 * Returns NULL after reporting an error (exit code 1), named "-" as the
 * input was named (OP-146).
 */
static char *read_stdin(struct arena *a, size_t *len)
{
    char *buf = NULL;
    size_t cap = 0;
    size_t n = 0;

    for (;;) {
        long got;

        if (n == cap) {
            size_t c = cap == 0 ? 8192 : cap * 2;

            buf = arena_realloc(a, buf, cap, c);
            cap = c;
        }
        got = term_read(STDIN_FILENO, buf + n, cap - n);
        if (got == 0) {
            break;
        }
        /* OP-74: Ctrl+C ends the run at once with code 130. */
        if (got == TERM_INTERRUPTED) {
            diag_exit_interrupted();
        }
        if (got < 0) {
            diag_error(DIAG_EXIT_RUNTIME, "-: %s", strerror(errno));
            return NULL;
        }
        n += (size_t)got;
    }
    *len = n;
    return buf;
}

/*
 * Reads the file path into a, setting *len to its size; "-" is standard
 * input (OP-22). Returns NULL after reporting an error (exit code 1), such
 * as a file that does not exist.
 */
static char *read_input(struct arena *a, const char *path, size_t *len)
{
    FILE *fp;
    char *buf = NULL;
    size_t cap = 0;
    size_t n = 0;

    if (strcmp(path, "-") == 0) {
        return read_stdin(a, len);
    }
    fp = fopen(path, "rb");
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
        /*
         * OP-74: Ctrl+C while rendering ends the run at once with code
         * 130; a pause has handled its own.
         */
        if (diag_interrupted()) {
            diag_exit_interrupted();
        }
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

/* ------------------------------------------------------------------ */
/* Numbered lists: -l and the prompts (OP-39, OP-42, OP-50, OP-55).     */

static const char *font_name(void *ctx, size_t i)
{
    struct fontdb *db = ctx;

    return db->entries[i].name;
}

/*
 * OP-77: a font's description is its first comment line with a letter or
 * digit in it. OP-162: the font is read for it, as using it would.
 */
static const char *font_description(void *ctx, size_t i)
{
    struct fontdb *db = ctx;
    const struct figfont *f = fontdb_find(db, db->entries[i].name);

    return f != NULL ? f->description : NULL;
}

static void font_list(struct fontdb *db, struct prompt_list *list)
{
    list->count = db->count;
    list->ctx = db;
    list->name = font_name;
    list->description = font_description;
}

static const char *theme_name(void *ctx, size_t i)
{
    struct theme_index *idx = ctx;

    return idx->entries[i].name;
}

/* OP-39: a theme's description, from the theme file, which is read. */
static const char *theme_description(void *ctx, size_t i)
{
    struct theme_index *idx = ctx;
    const struct theme *t = theme_index_load(idx, &idx->entries[i]);

    return t != NULL ? t->description : NULL;
}

static void theme_list(struct theme_index *idx, struct prompt_list *list)
{
    list->count = idx->count;
    list->ctx = idx;
    list->name = theme_name;
    list->description = theme_description;
}

/*
 * Prints list on stdout, one line per entry, chopped at width (OP-39), after
 * heading when it is not NULL. Returns 0 when a write fails.
 */
static int print_list(const char *heading, const struct prompt_list *list,
                      int width)
{
    struct prompt_columns cols;
    size_t i;

    if (heading != NULL && (!print(heading) || !print("\n"))) {
        return 0;
    }
    prompt_columns(list, &cols);
    for (i = 0; i < list->count; i++) {
        struct arena a;
        const char *d = list->description(list->ctx, i);
        int ok;

        arena_init(&a);
        ok = print(prompt_line(list, &cols, i, d, width, &a)) && print("\n");
        arena_free(&a);
        if (!ok) {
            return 0;
        }
    }
    return 1;
}

/*
 * Run sequence, step 4: -l (OP-39, OP-162, OP-163). Lists the fonts of the
 * search path, -p's when it is given, and the themes of the config's
 * theme_paths, each numbered as the prompts number them (OP-42). With both,
 * the fonts come first, under headings. Each line is chopped at the width
 * rendering would take: -w's, else the config's, else the output's
 * (OP-30, OP-163).
 */
static void list(const struct options *opts, const struct config *cfg,
                 struct arena *setup)
{
    struct config_wrap wrap = run_wrap(opts, cfg, setup);
    int width = run_width(&wrap, cfg, term_is_tty(STDOUT_FILENO));
    int both = (opts->list & ARGS_LIST_FONTS)
               && (opts->list & ARGS_LIST_THEMES);
    struct prompt_list pl;
    int ok = 1;

    if (opts->list & ARGS_LIST_FONTS) {
        struct fontdb db;

        fontdb_open(&db, &cfg->font_paths, opts->paths, opts->path_count);
        font_list(&db, &pl);
        ok = print_list(both ? "Fonts:" : NULL, &pl, width);
        fontdb_free(&db);
    }
    if (ok && (opts->list & ARGS_LIST_THEMES)) {
        struct theme_index idx;

        theme_index_open(&idx, &cfg->theme_paths);
        theme_list(&idx, &pl);
        if (!both || print("\n")) {
            print_list(both ? "Themes:" : NULL, &pl, width);
        }
        theme_index_free(&idx);
    }
}

/* What the prompts need (OP-42). */
struct asker {
    struct term_tty *tty;
    const struct config *cfg;
};

/*
 * Settled, OP-42: asks for a theme, for ask. OP-161: a prompt with nothing
 * to choose from, or ended by Ctrl+D, gives no theme, with a warning, and
 * the next entry of the list is tried; Ctrl+C ends the run (OP-74).
 */
static const struct theme_entry *ask_theme(void *ctx,
                                           struct theme_index *idx)
{
    struct asker *ak = ctx;
    struct prompt_list pl;
    size_t choice = 0;

    theme_list(idx, &pl);
    switch (prompt_ask(ak->tty, "Themes:", "Theme number", &pl,
                       ak->cfg->list_limit.themes, &choice)) {
    case PROMPT_CHOSEN:
        return &idx->entries[choice];
    case PROMPT_EMPTY:
        diag_warn("there is no theme to ask for; skipping ask");
        return NULL;
    case PROMPT_ENDED:
        diag_warn("no theme was chosen; skipping ask");
        return NULL;
    case PROMPT_INTERRUPTED:
        diag_exit_interrupted();
    }
    return NULL;
}

/* Settled, OP-42: asks for a font, for -f ask, as ask_theme does. */
static const char *ask_font(void *ctx, struct fontdb *db)
{
    struct asker *ak = ctx;
    struct prompt_list pl;
    size_t choice = 0;

    font_list(db, &pl);
    switch (prompt_ask(ak->tty, "Fonts:", "Font number", &pl,
                       ak->cfg->list_limit.fonts, &choice)) {
    case PROMPT_CHOSEN:
        return db->entries[choice].name;
    case PROMPT_EMPTY:
        diag_warn("there is no font to ask for; skipping ask");
        return NULL;
    case PROMPT_ENDED:
        diag_warn("no font was chosen; skipping ask");
        return NULL;
    case PROMPT_INTERRUPTED:
        diag_exit_interrupted();
    }
    return NULL;
}

/* ------------------------------------------------------------------ */
/* Rendering.                                                           */

/* What each batch of live mode is rendered with. */
struct live_render {
    struct layout *lay;
    const struct config *cfg;
    struct output *out;
};

/*
 * § Architecture, live mode: each batch becomes a new input, in an arena of
 * its own, and shows as soon as it is rendered.
 */
static int live_batch(void *ctx, const char *text, size_t len)
{
    struct live_render *lr = ctx;
    struct arena a;

    arena_init(&a);
    render_input(lr->lay, lr->cfg, &a, text, len);
    arena_free(&a);
    output_flush(lr->out);
    return !output_failed(lr->out);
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
    struct term_tty tty;
    struct asker ak;
    int tty_out = term_is_tty(STDOUT_FILENO);
    int live = opts->example && opts->example_text == NULL;
    size_t i;

    /*
     * OP-74: from here on, Ctrl+C ends a wait, and the run goes on to end
     * with 130, or with 0 when it leaves live mode (OP-40).
     */
    term_catch_interrupt();
    /* OP-42: the terminal that prompts, pauses and live mode read. */
    term_tty_open(&tty);

    /*
     * Output always goes to the terminal (Settled), in color when color is
     * on (OP-32), in the colors the terminal shows (OP-10). OP-31, OP-154:
     * the -o file is opened, and emptied, before anything is asked or
     * rendered; when it cannot be, the run stops here.
     */
    output_open(&out, stdout, run_color(opts, cfg, tty_out), term_depth());
    if (opts->out != NULL
        && !output_file(&out, opts->out, opts->inputs, opts->input_count)) {
        output_close(&out);
        term_tty_close(&tty);
        return;
    }
    /* OP-24, OP-64: pauses wait on a terminal, unless --static. */
    output_pauses(&out, &tty, opts->static_mode);

    /* OP-165: live mode reads the terminal; without one, it cannot run. */
    if (live && tty.fd < 0) {
        diag_error(DIAG_EXIT_RUNTIME, "cannot start live mode without a "
                   "terminal");
        output_close(&out);
        return;
    }

    /* Step 5: only names are read here; fonts are read when used. */
    fontdb_open(&db, &cfg->font_paths, opts->paths, opts->path_count);

    /*
     * Step 6: the theme, then the default font, each asking on the
     * terminal for ask (Settled: the theme prompt comes first). OP-42:
     * with no terminal at all, ask is skipped with a warning.
     */
    ak.tty = &tty;
    ak.cfg = cfg;
    theme_index_open(&themes, &cfg->theme_paths);
    theme = theme_resolve(&themes, opts->themes, opts->theme_count, cfg,
                          tty.fd >= 0 ? ask_theme : NULL, &ak);
    style_open(&styles, theme, opts->fonts, opts->font_count, cfg, &db,
               tty.fd >= 0 ? ask_font : NULL, &ak);

    wrap = run_wrap(opts, cfg, setup);
    lo.width = run_width(&wrap, cfg, tty_out);
    lo.wrap = wrap.modes;
    lo.indent_columns = cfg->indent.columns;
    lo.align = cfg->align;

    output_sink(&out, &sink);
    layout_open(&lay, &styles, &lo, &sink);

    /* Step 7: each input in turn, in an arena of its own. */
    if (live) {
        /* OP-40, OP-41: each batch typed is an input of its own. */
        struct live_render lr;

        lr.lay = &lay;
        lr.cfg = cfg;
        lr.out = &out;
        live_run(&tty, live_batch, &lr);
    } else if (opts->example) {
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
    term_tty_close(&tty);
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
        list(&opts, &cfg, &setup);
    } else if (opts.example || opts.input_count > 0) {
        render(&opts, &cfg, &setup);
    }
    config_free(&cfg);
    arena_free(&setup);
    return diag_finish();
}
