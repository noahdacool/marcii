/*
 * Unit tests for src/style.c: style keys, font chains and the default font
 * (SPEC.md § Themes; § Fonts, layout overrides; OP-03, OP-05, OP-09,
 * OP-18, OP-19, OP-20, OP-26, OP-42, OP-47, OP-49, OP-53, OP-56, OP-58,
 * OP-131, OP-134 to OP-137).
 *
 * The fonts are files in one folder, given to the font index as -p gives
 * it: Big, Small, Slant, "Slant Relief", Mini and Term, one row high. There
 * is no Standard font file, so Standard is the built-in font (OP-05). A
 * case reads a theme from text, sets -f and the config's default_font,
 * opens the styles, and prints what it asks for, in a child process so
 * that its warnings are its own:
 *
 *     default font: Big:full
 *     h1.bold -> h1: [Slant Relief, Big:kern] + Big:full, color cyan
 *
 * A chain is its fonts, each with ":layout" when its use gives one, then
 * "+" and the resolved default font with the layout the list's implicit
 * last entry gives it. none is the pseudo-font none (OP-18).
 */
#include <errno.h>
#include <ftw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "args.h"
#include "config.h"
#include "diag.h"
#include "fontdb.h"
#include "markdown.h"
#include "style.h"
#include "theme.h"
#include "unit.h"
#include "utf8.h"

static struct unit u;

/* The temporary folder, and the font folder in it. */
static char tmp[256];
static char font_dir[300];

#define LIST(...) ((const char *const[]){ __VA_ARGS__, NULL })
/* A config whose default_font is the empty list. */
#define EMPTY_CONFIG ((const char *const[]){ NULL })
#define NO_WARNINGS ""
#define W "marcii: warning: "

/* The fonts every case can use. */
static const char *const font_names[] = {
    "Big", "Small", "Slant", "Slant Relief", "Mini", "Term", NULL
};

/* ------------------------------------------------------------------ */
/* Printing.                                                            */

static const char *const layout_names[] = {
    "", "full", "kern", "smush"
};

static void print_font(const struct style_font *f)
{
    if (f->font == NULL) {
        printf("none");
    } else {
        printf("%s", f->font->name);
    }
    if (f->layout != SMUSH_DEFAULT) {
        printf(":%s", layout_names[f->layout]);
    }
}

static void print_chain(const struct style_chain *c)
{
    size_t i;

    printf("[");
    for (i = 0; i < c->count; i++) {
        printf("%s", i > 0 ? ", " : "");
        print_font(&c->fonts[i]);
    }
    printf("] + ");
    print_font(&c->default_font);
}

static const char *const color_names[] = {
    "black", "red", "green", "yellow", "blue", "magenta", "cyan", "white",
    "bright_black", "bright_red", "bright_green", "bright_yellow",
    "bright_blue", "bright_magenta", "bright_cyan", "bright_white"
};

static void print_color(const char *label, const struct theme_color *c)
{
    switch (c->kind) {
    case THEME_COLOR_NAMED:
        printf(", %s %s", label, color_names[c->value]);
        break;
    case THEME_COLOR_INDEX:
        printf(", %s %u", label, (unsigned)c->value);
        break;
    case THEME_COLOR_RGB:
        printf(", %s #%06x", label, (unsigned)c->value);
        break;
    case THEME_COLOR_UNSET:
        break;
    }
}

/* "key: chain" and the style's other fields that are set. */
static void print_style(const struct style *st, int chain)
{
    printf("%s", st->key);
    if (chain) {
        printf(": ");
        print_chain(&st->chain);
    }
    print_color("color", &st->color);
    print_color("background", &st->background);
    if (st->attributes != 0) {
        printf(", attributes %u", st->attributes);
    }
    if (st->pad_above != 0) {
        printf(", pad_above %d", st->pad_above);
    }
    if (st->pad_below != 0) {
        printf(", pad_below %d", st->pad_below);
    }
}

static void print_strings(const struct config_list *l)
{
    size_t i;

    printf("[");
    for (i = 0; i < l->count; i++) {
        printf("%s\"%s\"", i > 0 ? ", " : "", l->items[i]);
    }
    printf("]");
}

/*
 * The style key named s, such as "h1.bold" or "default". An inline kind
 * alone, such as "bold", is the paragraph's, as in a theme (OP-138).
 */
static int key_of(const char *s, enum theme_block *b, enum theme_inline *i)
{
    char name[64];
    int bb;
    int ii;

    for (bb = 0; bb < THEME_BLOCK_COUNT; bb++) {
        for (ii = 0; ii < THEME_INLINE_COUNT; ii++) {
            if (bb == THEME_DEFAULT && ii != THEME_PLAIN) {
                continue;
            }
            if (strcmp(s, theme_key_name((enum theme_block)bb,
                                         (enum theme_inline)ii)) == 0) {
                *b = (enum theme_block)bb;
                *i = (enum theme_inline)ii;
                return 1;
            }
        }
    }
    snprintf(name, sizeof name, "paragraph.%s", s);
    for (ii = THEME_ITALIC; ii < THEME_INLINE_COUNT; ii++) {
        if (strcmp(name, theme_key_name(THEME_PARAGRAPH,
                                        (enum theme_inline)ii)) == 0) {
            *b = THEME_PARAGRAPH;
            *i = (enum theme_inline)ii;
            return 1;
        }
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Cases.                                                               */

struct scase {
    const char *theme;            /* the theme's text; NULL: theme none */
    const char *fonts;            /* -f, as typed: "Big:full,Small"; NULL:
                                     not given */
    const char *const *config;    /* the config's default_font, each entry
                                     in -f's form; NULL: the built-in
                                     default, [Standard] */
    const char *const *markers;   /* the config's list_marker; NULL: the
                                     built-in ["*"] */
    const char *answer;           /* the font -f ask chooses; NULL: none
                                     (OP-161) */
    int no_ask;                   /* no prompt at all */
    const char *const *keys;      /* keys to look up, printing the key only */
    const char *const *styles;    /* keys to look up, printing the style */
    const char *markdown;         /* text whose runs to print styles of */
    int markers_to;               /* print markers of depths 0 to this - 1 */
    int rule;                     /* print the rule */
    int spacing;                  /* print the spacing */
};

/*
 * Parses a list in -f's form, entries separated by commas, each with an
 * optional ":layout", into args (at most max), as args.c would.
 */
static size_t parse_fonts(const char *s, char *buf, size_t bufsize,
                          struct args_font *out, size_t max)
{
    size_t n = 0;
    char *p;

    snprintf(buf, bufsize, "%s", s);
    p = buf;
    while (p != NULL && n < max) {
        char *comma = strchr(p, ',');
        char *colon;

        if (comma != NULL) {
            *comma = '\0';
        }
        colon = strchr(p, ':');
        out[n].layout = ARGS_LAYOUT_UNSET;
        if (colon != NULL) {
            *colon = '\0';
            if (strcmp(colon + 1, "full") == 0) {
                out[n].layout = ARGS_LAYOUT_FULL;
            } else if (strcmp(colon + 1, "kern") == 0) {
                out[n].layout = ARGS_LAYOUT_KERN;
            } else if (strcmp(colon + 1, "smush") == 0) {
                out[n].layout = ARGS_LAYOUT_SMUSH;
            } else if (strcmp(colon + 1, "default") == 0) {
                out[n].layout = ARGS_LAYOUT_DEFAULT;
            }
        }
        out[n++].name = p;
        p = comma != NULL ? comma + 1 : NULL;
    }
    return n;
}

static enum config_layout config_layout_of(enum args_layout l)
{
    switch (l) {
    case ARGS_LAYOUT_FULL:
        return CONFIG_LAYOUT_FULL;
    case ARGS_LAYOUT_KERN:
        return CONFIG_LAYOUT_KERN;
    case ARGS_LAYOUT_SMUSH:
        return CONFIG_LAYOUT_SMUSH;
    case ARGS_LAYOUT_DEFAULT:
        return CONFIG_LAYOUT_DEFAULT;
    case ARGS_LAYOUT_UNSET:
        break;
    }
    return CONFIG_LAYOUT_UNSET;
}

struct asker {
    const char *answer;
};

/*
 * A prompt that answers with the font a case names (OP-42), or with none,
 * after the warning a prompt gives then, as one ended by Ctrl+D (OP-161).
 */
static const char *fake_ask(void *ctx, struct fontdb *db)
{
    struct asker *a = ctx;

    printf("asked: %zu fonts\n", db->count);
    if (a->answer == NULL) {
        diag_warn("no font was chosen; skipping ask");
    }
    return a->answer;
}

static const char *block_name(const struct md_block *b, char *buf,
                              size_t size)
{
    switch (b->type) {
    case MD_HEADING:
        snprintf(buf, size, "h%d", b->level);
        break;
    case MD_PARAGRAPH:
        snprintf(buf, size, "paragraph");
        break;
    case MD_ITEM:
        snprintf(buf, size, "item");
        break;
    case MD_CODE_BLOCK:
        snprintf(buf, size, "code block");
        break;
    case MD_RULE:
        snprintf(buf, size, "rule");
        break;
    case MD_DIRECTIVE:
        snprintf(buf, size, "directive");
        break;
    }
    if (b->depth > 0) {
        size_t n = strlen(buf);

        snprintf(buf + n, size - n, " (depth %d)", b->depth);
    }
    return buf;
}

static void print_markdown(struct styles *s, const char *text)
{
    struct md_options opts = { 2 };
    const struct md_block *b;
    struct md_parser *p;
    struct arena a;

    arena_init(&a);
    p = md_open(&a, text, strlen(text), &opts);
    while ((b = md_next(p)) != NULL) {
        char name[64];
        size_t i;
        size_t j;

        block_name(b, name, sizeof name);
        for (i = 0; i < b->nlines; i++) {
            for (j = 0; j < b->lines[i].nruns; j++) {
                const struct md_run *r = &b->lines[i].runs[j];

                printf("%s '%s' -> ", name, r->text);
                print_style(style_run(s, b, r), 0);
                printf("\n");
            }
        }
    }
    arena_free(&a);
}

static int child(void *arg)
{
    const struct scase *c = arg;
    struct args_font cli[16];
    struct config_font cfg_fonts[16];
    const char *paths[1];
    struct theme *parsed = NULL;
    const struct theme *theme;
    struct config cfg;
    struct fontdb db;
    struct styles s;
    struct asker asker;
    char buf[512];
    char cfg_buf[16][64];
    size_t ncli = 0;
    size_t i;

    unsetenv("HOME");
    unsetenv("XDG_CONFIG_HOME");
    config_load(&cfg, NULL);
    if (c->config != NULL) {
        for (i = 0; c->config[i] != NULL && i < 16; i++) {
            struct args_font one;

            parse_fonts(c->config[i], cfg_buf[i], sizeof cfg_buf[i], &one,
                        1);
            cfg_fonts[i].name = one.name;
            cfg_fonts[i].layout = config_layout_of(one.layout);
        }
        cfg.default_font.items = cfg_fonts;
        cfg.default_font.count = i;
    }
    if (c->markers != NULL) {
        for (i = 0; c->markers[i] != NULL; i++) {
        }
        cfg.list_marker.items = c->markers;
        cfg.list_marker.count = i;
    }
    paths[0] = font_dir;
    fontdb_open(&db, NULL, paths, 1);
    if (c->theme != NULL) {
        parsed = theme_parse(c->theme, strlen(c->theme), "t", "t.yaml");
        if (parsed == NULL) {
            return 125;
        }
        theme = parsed;
    } else {
        theme = theme_none();
    }
    if (c->fonts != NULL) {
        ncli = parse_fonts(c->fonts, buf, sizeof buf, cli, 16);
    }
    asker.answer = c->answer;
    style_open(&s, theme, cli, ncli, &cfg, &db, c->no_ask ? NULL : fake_ask,
               &asker);

    printf("default font: ");
    print_font(&s.default_font);
    printf("\n");
    for (i = 0; c->keys != NULL && c->keys[i] != NULL; i++) {
        enum theme_block b;
        enum theme_inline k;

        if (!key_of(c->keys[i], &b, &k)) {
            return 126;
        }
        style_lookup(theme, b, k, &b, &k);
        printf("%s -> %s\n", c->keys[i], theme_key_name(b, k));
    }
    for (i = 0; c->styles != NULL && c->styles[i] != NULL; i++) {
        enum theme_block b;
        enum theme_inline k;

        if (!key_of(c->styles[i], &b, &k)) {
            return 126;
        }
        printf("%s -> ", c->styles[i]);
        print_style(style_get(&s, b, k), 1);
        printf("\n");
    }
    if (c->markdown != NULL) {
        print_markdown(&s, c->markdown);
    }
    for (i = 0; (int)i < c->markers_to; i++) {
        const struct style_marker *m = style_marker(&s, (int)i);

        printf("marker %zu: level %d, ", i, m->level);
        print_strings(&m->markers);
        printf(", ");
        print_style(&m->style, 1);
        printf("\n");
    }
    if (c->rule) {
        const struct style_rule *r = style_rule(&s);

        printf("rule: ");
        print_strings(&r->pattern);
        printf(", length %d, repeat %d, ", r->length, r->repeat);
        print_style(&r->style, 0);
        printf("\n");
    }
    if (c->spacing) {
        struct style_spacing sp = style_spacing(&s);

        printf("spacing: line %d, paragraph %d, wrapped %d\n", sp.line,
               sp.paragraph, sp.wrapped);
    }
    style_close(&s);
    theme_free(parsed);
    fontdb_free(&db);
    config_free(&cfg);
    return diag_finish();
}

/* Runs case c and checks stdout and stderr. */
static void expect(const char *name, const struct scase *c, const char *out,
                   const char *err)
{
    struct unit_child ch;
    int ok;

    unit_run(&ch, child, (void *)c, 0);
    ok = ch.status == 0 && strcmp(ch.out, out) == 0
         && strcmp(ch.err, err) == 0;
    if (!unit_check(&u, ok, "%s", name)) {
        unit_detail("exit status %d", ch.status);
        unit_detail_string("stdout     ", ch.out);
        unit_detail_string("want stdout", out);
        unit_detail_string("stderr     ", ch.err);
        unit_detail_string("want stderr", err);
    }
    unit_child_free(&ch);
}

/* ------------------------------------------------------------------ */
/* The default font (OP-05, OP-49, OP-53, OP-136).                      */

static void test_default_font(void)
{
    expect("OP-53: with no -f and no theme default, the config's [Standard] "
           "is the built-in Standard font",
           &(struct scase){ .styles = LIST("default") },
           "default font: Standard\n"
           "default -> default: [] + Standard\n",
           NO_WARNINGS);

    expect("Settled: -f overrides the theme's default font",
           &(struct scase){ .fonts = "Big", .theme = "default: [Small]\n",
                            .config = LIST("Slant") },
           "default font: Big\n", NO_WARNINGS);
    expect("Settled: the theme's default font overrides the config's",
           &(struct scase){ .theme = "default: [Small]\n",
                            .config = LIST("Slant") },
           "default font: Small\n", NO_WARNINGS);
    expect("Settled: the config's default font applies when nothing above "
           "gives one",
           &(struct scase){ .theme = "h1: {}\n", .config = LIST("Slant") },
           "default font: Slant\n", NO_WARNINGS);

    expect("OP-49, OP-136: each layer's list ends in default, so a font of "
           "-f that is missing falls to the theme's list, then the config's",
           &(struct scase){ .fonts = "Nope", .theme = "default: [Gone]\n",
                            .config = LIST("Mini") },
           "default font: Mini\n",
           W "font 'Nope' was not found\n"
           W "font 'Gone' was not found\n");

    expect("OP-49: default in -f is the theme's default list; the first "
           "layout found from the top wins",
           &(struct scase){
               .fonts = "default:kern,Big",
               .theme = "default: [{ name: Small, layout: full }]\n" },
           "default font: Small:kern\n", NO_WARNINGS);

    expect("OP-49: default in the theme's default list is the config's "
           "list, and its layout wins over the config entry's",
           &(struct scase){
               .theme = "default: [Gone, { name: default, layout: smush }]\n",
               .config = LIST("Slant:full") },
           "default font: Slant:smush\n",
           W "font 'Gone' was not found\n");

    expect("OP-47, OP-49: with no layout above it, a font takes the layout "
           "its own entry gives",
           &(struct scase){ .config = LIST("Big:full") },
           "default font: Big:full\n", NO_WARNINGS);

    expect("OP-53: default in the config's list is the built-in Standard "
           "font, with the layout found above it",
           &(struct scase){ .fonts = "default:kern",
                            .config = LIST("default:full", "Big") },
           "default font: Standard:kern\n", NO_WARNINGS);

    expect("OP-05, OP-136: when no font on the way loads, the built-in "
           "Standard font, with a warning",
           &(struct scase){ .fonts = "Nope", .config = LIST("Gone") },
           "default font: Standard\n",
           W "font 'Nope' was not found\n"
           W "font 'Gone' was not found\n"
           W "no default font could be loaded; using the built-in Standard "
           "font\n");

    expect("OP-136: an empty default list reaches the built-in font with "
           "no warning, since nothing failed",
           &(struct scase){ .config = EMPTY_CONFIG },
           "default font: Standard\n", NO_WARNINGS);

    expect("OP-135: none in -f makes the default font the pseudo-font none",
           &(struct scase){ .fonts = "none,Big", .styles = LIST("h1") },
           "default font: none\n"
           "h1 -> default: [] + none\n",
           NO_WARNINGS);
    expect("OP-135: so does none in the theme's default list",
           &(struct scase){ .theme = "default: [Gone, none]\n" },
           "default font: none\n",
           W "font 'Gone' was not found\n");

    expect("Settled, OP-42: -f ask asks, and the font chosen takes ask's "
           "layout",
           &(struct scase){ .fonts = "ask:full,Big", .answer = "Small" },
           "asked: 7 fonts\n"
           "default font: Small:full\n",
           NO_WARNINGS);
    expect("OP-161: a prompt that gives no font is skipped, with its own "
           "warning and no other, and the next font is tried",
           &(struct scase){ .fonts = "ask,Big", .answer = NULL },
           "asked: 7 fonts\n"
           "default font: Big\n",
           W "no font was chosen; skipping ask\n");
    expect("OP-42: with no terminal, so no prompt at all, -f ask is skipped "
           "with a warning, like an unavailable font",
           &(struct scase){ .fonts = "ask", .no_ask = 1 },
           "default font: Standard\n",
           W "cannot ask for a font without a terminal; skipping ask\n");
    expect("OP-135: ask is special only in -f; in a theme it is a font name",
           &(struct scase){ .theme = "default: [ask]\n",
                            .answer = "Small" },
           "default font: Standard\n",
           W "font 'ask' was not found\n");
}

/* ------------------------------------------------------------------ */
/* Font chains (OP-03, OP-18, OP-47, OP-49, OP-135).                    */

static void test_chains(void)
{
    /* SPEC.md § Fonts, the OP-49 example. */
    static const char op49[] =
        "h1: { fonts: [Slant Relief, { name: default, layout: kern }] }\n";

    expect("OP-49: with h1: [Slant Relief, { name: default, layout: kern }] "
           "and -f Big:full, an h1 falls back to Big with kern, then to the "
           "implicit default, Big with full",
           &(struct scase){ .theme = op49, .fonts = "Big:full",
                            .styles = LIST("h1") },
           "default font: Big:full\n"
           "h1 -> h1: [Slant Relief, Big:kern] + Big:full\n",
           NO_WARNINGS);
    expect("OP-49: an h1 whose Slant Relief is missing is drawn in Big with "
           "kern, because the h1 entry is the most specific",
           &(struct scase){
               .theme = "h1: { fonts: [Slant Reliefs, { name: default, "
                        "layout: kern }] }\n",
               .fonts = "Big:full", .styles = LIST("h1") },
           "default font: Big:full\n"
           "h1 -> h1: [Big:kern] + Big:full\n",
           W "font 'Slant Reliefs' was not found\n");

    expect("OP-47, OP-49: a layout applies only to that font in that list",
           &(struct scase){
               .theme = "h1: { fonts: [{ name: Big, layout: full }, Small] }\n"
                        "h2: { fonts: [Big, { name: Small, layout: smush "
                        "}] }\n",
               .config = LIST("Big:kern"),
               .styles = LIST("h1", "h2") },
           "default font: Big:kern\n"
           "h1 -> h1: [Big:full, Small] + Big:kern\n"
           "h2 -> h2: [Big, Small:smush] + Big:kern\n",
           NO_WARNINGS);

    expect("OP-49: an explicit layout: default on a default entry wins over "
           "the layers' layouts",
           &(struct scase){
               .theme = "h1: { fonts: [{ name: default, layout: default }] }\n"
                        "h2: { fonts: [default] }\n",
               .fonts = "Big:full", .styles = LIST("h1", "h2") },
           "default font: Big:full\n"
           "h1 -> h1: [Big] + Big:full\n"
           "h2 -> h2: [Big:full] + Big:full\n",
           NO_WARNINGS);

    expect("OP-03, OP-43: a missing font is left out of the chain with a "
           "warning, and the rest keep their order",
           &(struct scase){
               .theme = "h1: { fonts: [Gone, Small, Nope, Mini] }\n",
               .styles = LIST("h1") },
           "default font: Standard\n"
           "h1 -> h1: [Small, Mini] + Standard\n",
           W "font 'Gone' was not found\n"
           W "font 'Nope' was not found\n");

    expect("OP-18, OP-135: none ends a list, since it draws every character",
           &(struct scase){
               .theme = "code: { fonts: [Gone, none, Small] }\n"
                        "h1: { fonts: [Big, { name: none, layout: kern }, "
                        "Small] }\n",
               .styles = LIST("code", "h1") },
           "default font: Standard\n"
           "code -> paragraph.code: [none] + Standard\n"
           "h1 -> h1: [Big, none] + Standard\n",
           W "font 'Gone' was not found\n");
    expect("OP-135: a default entry ends the list when the default font is "
           "none",
           &(struct scase){
               .theme = "default: [none]\nh1: { fonts: [default, Big] }\n",
               .styles = LIST("h1") },
           "default font: none\n"
           "h1 -> h1: [none] + none\n",
           NO_WARNINGS);

    expect("OP-131: a style with no fonts, or fonts: [], is drawn in the "
           "default font alone",
           &(struct scase){
               .theme = "h1: { color: red }\nh2: { fonts: [] }\n",
               .fonts = "Small", .styles = LIST("h1", "h2") },
           "default font: Small\n"
           "h1 -> h1: [] + Small, color red\n"
           "h2 -> h2: [] + Small\n",
           NO_WARNINGS);

    expect("OP-43: a font of an element that is never used is never read",
           &(struct scase){
               .theme = "h1: { fonts: [Gone] }\nh2: { fonts: [Small] }\n",
               .styles = LIST("h2") },
           "default font: Standard\n"
           "h2 -> h2: [Small] + Standard\n",
           NO_WARNINGS);

    expect("OP-10, OP-20: a style carries its colors, attributes and "
           "padding",
           &(struct scase){
               .theme = "h1: { color: 208, background: \"#202020\", "
                        "attributes: [bold, reverse], pad_above: -1, "
                        "pad_below: 2 }\n",
               .styles = LIST("h1", "default") },
           "default font: Standard\n"
           "h1 -> h1: [] + Standard, color 208, background #202020, "
           "attributes 17, pad_above -1, pad_below 2\n"
           "default -> default: [] + Standard\n",
           NO_WARNINGS);
}

/* ------------------------------------------------------------------ */
/* Style keys (OP-09, OP-58, OP-134).                                   */

static void test_lookup(void)
{
    static const char *const every_key[] = {
        "h1", "h1.italic", "h1.bold", "h1.bold_italic", "h1.code",
        "paragraph", "paragraph.italic", "paragraph.bold",
        "paragraph.bold_italic", "paragraph.code",
        "list", "list.bold", "code_block", "code_block.code",
        "default", "bold", NULL
    };

    expect("OP-09, OP-134, OP-138: in a heading, h1.bold, else simply the "
           "h1 style, never bold or italic, which are the paragraph's",
           &(struct scase){
               .theme = "h1: {}\nh1.bold: {}\nbold: {}\nitalic: {}\n",
               .keys = LIST("h1", "h1.bold", "h1.italic", "h1.code") },
           "default font: Standard\n"
           "h1 -> h1\n"
           "h1.bold -> h1.bold\n"
           "h1.italic -> h1\n"
           "h1.code -> h1\n",
           NO_WARNINGS);

    expect("OP-09: a nested style is a case of its own, not a combination: "
           "h1.bold takes nothing from h1",
           &(struct scase){
               .theme = "h1: { fonts: [Big], color: cyan, pad_below: 1 }\n"
                        "h1.bold: { fonts: [Small] }\n",
               .styles = LIST("h1", "h1.bold") },
           "default font: Standard\n"
           "h1 -> h1: [Big] + Standard, color cyan, pad_below 1\n"
           "h1.bold -> h1.bold: [Small] + Standard\n",
           NO_WARNINGS);
    expect("OP-09, OP-131: a key whose mapping is empty, or whose fields "
           "are all invalid, is still defined, so h1.bold does not fall "
           "back to h1",
           &(struct scase){
               .theme = "h1: { color: cyan }\nh1.bold: {}\n"
                        "h1.italic: { color: purple }\n",
               .styles = LIST("h1.bold", "h1.italic") },
           "default font: Standard\n"
           "h1.bold -> h1.bold: [] + Standard\n"
           "h1.italic -> h1.italic: [] + Standard\n",
           W "t.yaml:3:21: 'h1.italic.color' must be a color: a name such as "
           "cyan or bright_cyan, a number from 0 to 255, or #RRGGBB; "
           "ignored\n");

    expect("OP-58: bold and italic together are always bold_italic, a case "
           "of its own",
           &(struct scase){
               .theme = "h1: {}\nh1.bold: {}\nh1.italic: {}\nbold: {}\n",
               .keys = LIST("h1.bold_italic", "paragraph.bold_italic") },
           "default font: Standard\n"
           "h1.bold_italic -> h1\n"
           "paragraph.bold_italic -> default\n",
           NO_WARNINGS);

    expect("OP-134, OP-138: in a paragraph, paragraph.bold, else the "
           "paragraph style; italic and code alone are the paragraph's",
           &(struct scase){
               .theme = "paragraph: {}\nparagraph.bold: {}\nitalic: {}\n",
               .keys = LIST("paragraph", "paragraph.bold",
                            "paragraph.italic", "paragraph.code") },
           "default font: Standard\n"
           "paragraph -> paragraph\n"
           "paragraph.bold -> paragraph.bold\n"
           "paragraph.italic -> paragraph.italic\n"
           "paragraph.code -> paragraph\n",
           NO_WARNINGS);

    expect("OP-58, OP-134: list text the same way: list.bold, else list",
           &(struct scase){
               .theme = "list: {}\nlist.bold: {}\ncode: {}\n",
               .keys = LIST("list", "list.bold", "list.code",
                            "list.italic") },
           "default font: Standard\n"
           "list -> list\n"
           "list.bold -> list.bold\n"
           "list.code -> list\n"
           "list.italic -> list\n",
           NO_WARNINGS);

    expect("OP-134, OP-138: with neither a.b nor a, the default style, "
           "never bold, which is the paragraph's",
           &(struct scase){
               .theme = "default.bold: {}\nitalic: {}\nh1: {}\n",
               .keys = LIST("h3", "h3.bold", "h3.italic", "paragraph",
                            "paragraph.bold", "list.bold", "list.italic") },
           "default font: Standard\n"
           "h3 -> default\n"
           "h3.bold -> default\n"
           "h3.italic -> default\n"
           "paragraph -> default\n"
           "paragraph.bold -> paragraph.bold\n"
           "list.bold -> default\n"
           "list.italic -> default\n",
           NO_WARNINGS);
    expect("OP-09, OP-138: bold and default.bold are paragraph.bold, the "
           "style of bold text in a paragraph",
           &(struct scase){
               .theme = "default.bold: {}\nitalic: {}\n",
               .keys = LIST("bold", "italic", "code", "default") },
           "default font: Standard\n"
           "bold -> paragraph.bold\n"
           "italic -> paragraph.italic\n"
           "code -> default\n"
           "default -> default\n",
           NO_WARNINGS);

    expect("OP-134: a theme may give a.b without a: list.bold styles bold "
           "list text, and other list text takes the default style",
           &(struct scase){
               .theme = "list.bold: { fonts: [Big], color: red }\n",
               .styles = LIST("list", "list.bold", "list.italic") },
           "default font: Standard\n"
           "list -> default: [] + Standard\n"
           "list.bold -> list.bold: [Big] + Standard, color red\n"
           "list.italic -> default: [] + Standard\n",
           NO_WARNINGS);

    expect("OP-131, OP-134: a code block's lines take code_block, else the "
           "default style, never code, which is the paragraph's",
           &(struct scase){
               .theme = "code: {}\n",
               .keys = LIST("code_block", "code_block.code") },
           "default font: Standard\n"
           "code_block -> default\n"
           "code_block.code -> default\n",
           NO_WARNINGS);
    expect("OP-08, OP-51: a code block has a key of its own, apart from "
           "inline code's",
           &(struct scase){
               .theme = "code: {}\ncode_block: {}\n",
               .keys = LIST("code_block", "code_block.code", "code") },
           "default font: Standard\n"
           "code_block -> code_block\n"
           "code_block.code -> code_block\n"
           "code -> paragraph.code\n",
           NO_WARNINGS);

    expect("Settled: with theme none, all text takes the default style",
           &(struct scase){ .keys = every_key },
           "default font: Standard\n"
           "h1 -> default\nh1.italic -> default\nh1.bold -> default\n"
           "h1.bold_italic -> default\nh1.code -> default\n"
           "paragraph -> default\nparagraph.italic -> default\n"
           "paragraph.bold -> default\nparagraph.bold_italic -> default\n"
           "paragraph.code -> default\nlist -> default\n"
           "list.bold -> default\ncode_block -> default\n"
           "code_block.code -> default\ndefault -> default\n"
           "bold -> default\n",
           NO_WARNINGS);

    expect("OP-138: italic, bold, bold_italic and code alone style those "
           "runs in a paragraph, and none in a heading, list or code block",
           &(struct scase){
               .theme = "italic: { color: red }\nbold: { color: red }\n"
                        "bold_italic: { color: red }\ncode: { color: red }\n",
               .markdown = "# H **b**\n"
                           "Body **bold** *it* ***both*** `code`\n"
                           "- item *it*\n"
                           "```\n"
                           "x\n"
                           "```\n" },
           "default font: Standard\n"
           "h1 'H ' -> default\n"
           "h1 'b' -> default\n"
           "paragraph 'Body ' -> default\n"
           "paragraph 'bold' -> paragraph.bold, color red\n"
           "paragraph ' ' -> default\n"
           "paragraph 'it' -> paragraph.italic, color red\n"
           "paragraph ' ' -> default\n"
           "paragraph 'both' -> paragraph.bold_italic, color red\n"
           "paragraph ' ' -> default\n"
           "paragraph 'code' -> paragraph.code, color red\n"
           "item 'item ' -> default\n"
           "item 'it' -> default\n"
           "code block 'x' -> default\n",
           NO_WARNINGS);

    /* SPEC.md § Themes: the reference theme, verbatim. */
    expect("OP-09, OP-131, OP-134, OP-137, OP-138: SPEC.md's reference "
           "theme reads with no warnings, and styles each run of a document",
           &(struct scase){
               .theme =
        "description: Bold headings, quiet body text          # shown by -l "
        "themes (OP-39)\n"
        "default:     [Standard]\n"
        "h1:          { fonts: [{ name: Slant Relief, layout: full }, Slant, "
        "{ name: default, layout: kern }], color: cyan, pad_below: 1 }\n"
        "h1.bold:     { fonts: [Big], color: bright_cyan }     # bold inside "
        "an h1 (OP-09)\n"
        "h2:          { fonts: [Slant], color: blue }\n"
        "paragraph:   { fonts: [default] }\n"
        "italic:      { fonts: [Slant] }                       # italic in a "
        "paragraph: paragraph.italic (OP-138)\n"
        "bold:        { fonts: [Big, Standard], color: bright_white }\n"
        "bold_italic: { fonts: [Slant Relief] }\n"
        "code:        { fonts: [none], color: green }\n"
        "code_block:  { fonts: [none], color: green, background: \"#202020\" "
        "}\n"
        "list:        { fonts: [default] }                     # item text: "
        "all list types and levels (OP-58)\n"
        "list.bold:   { fonts: [Big] }\n"
        "list_marker:                                          # one entry "
        "per level; levels repeat when deeper (OP-58)\n"
        "  - { fonts: [Standard], color: yellow, marker: [\"-->\", \">\"] }\n"
        "  - { fonts: [Small], marker: [\"--\"] }\n"
        "  - { fonts: [Small], marker: [\"\xE2\x80\xA2\", \"*\"] }\n"
        "hr:          { pattern: [\"abc\", \"=\"], length: 8, repeat: 2 }\n"
        "spacing:     { line: 1, paragraph: 3, wrapped: 1 }   # overrides the "
        "config (OP-20, OP-26)\n",
               .styles = LIST("h1", "paragraph.bold", "paragraph.code"),
               .markdown = "# A **b** `c`\n"
                           "## D **e**\n"
                           "### F *g*\n"
                           "Body **bold** *it* ***both*** `code`\n"
                           "\n"
                           "- item **bold** *it*\n"
                           "\n"
                           "  more `text`\n"
                           "  # inner\n"
                           "```\n"
                           "x = 1\n"
                           "```\n",
               .markers_to = 4, .rule = 1, .spacing = 1 },
           "default font: Standard\n"
           "h1 -> h1: [Slant Relief:full, Slant, Standard:kern] + Standard, "
           "color cyan, pad_below 1\n"
           "paragraph.bold -> paragraph.bold: [Big, Standard] + Standard, "
           "color bright_white\n"
           "paragraph.code -> paragraph.code: [none] + Standard, color "
           "green\n"
           "h1 'A ' -> h1, color cyan, pad_below 1\n"
           "h1 'b' -> h1.bold, color bright_cyan\n"
           "h1 ' ' -> h1, color cyan, pad_below 1\n"
           "h1 'c' -> h1, color cyan, pad_below 1\n"
           "h2 'D ' -> h2, color blue\n"
           "h2 'e' -> h2, color blue\n"
           "h3 'F ' -> default\n"
           "h3 'g' -> default\n"
           "paragraph 'Body ' -> paragraph\n"
           "paragraph 'bold' -> paragraph.bold, color bright_white\n"
           "paragraph ' ' -> paragraph\n"
           "paragraph 'it' -> paragraph.italic\n"
           "paragraph ' ' -> paragraph\n"
           "paragraph 'both' -> paragraph.bold_italic\n"
           "paragraph ' ' -> paragraph\n"
           "paragraph 'code' -> paragraph.code, color green\n"
           "item 'item ' -> list\n"
           "item 'bold' -> list.bold\n"
           "item ' ' -> list\n"
           "item 'it' -> list\n"
           "paragraph (depth 1) 'more ' -> list\n"
           "paragraph (depth 1) 'text' -> list\n"
           "h1 (depth 1) 'inner' -> h1, color cyan, pad_below 1\n"
           "code block 'x = 1' -> code_block, color green, background "
           "#202020\n"
           "marker 0: level 0, [\"-->\", \">\"], list_marker: [Standard] + "
           "Standard, color yellow\n"
           "marker 1: level 1, [\"--\"], list_marker: [Small] + Standard\n"
           "marker 2: level 2, [\"\xE2\x80\xA2\", \"*\"], list_marker: "
           "[Small] + Standard\n"
           "marker 3: level 0, [\"-->\", \">\"], list_marker: [Standard] + "
           "Standard, color yellow\n"
           "rule: [\"abc\", \"=\"], length 8, repeat 2, hr\n"
           "spacing: line 1, paragraph 3, wrapped 1\n",
           NO_WARNINGS);
}

/* ------------------------------------------------------------------ */
/* List markers, the rule and spacing (OP-19, OP-20, OP-26, OP-56,      */
/* OP-58).                                                              */

static void test_markers(void)
{
    expect("OP-58: list_marker has one entry per level, and the levels "
           "repeat when a list is nested deeper",
           &(struct scase){
               .theme = "list_marker:\n"
                        "  - { fonts: [Big], color: yellow, marker: "
                        "[\"-->\", \">\"] }\n"
                        "  - { fonts: [Small], marker: [\"--\"] }\n"
                        "  - { marker: [\"\xE2\x80\xA2\", \"*\"] }\n",
               .markers_to = 5 },
           "default font: Standard\n"
           "marker 0: level 0, [\"-->\", \">\"], list_marker: [Big] + "
           "Standard, color yellow\n"
           "marker 1: level 1, [\"--\"], list_marker: [Small] + Standard\n"
           "marker 2: level 2, [\"\xE2\x80\xA2\", \"*\"], list_marker: [] "
           "+ Standard\n"
           "marker 3: level 0, [\"-->\", \">\"], list_marker: [Big] + "
           "Standard, color yellow\n"
           "marker 4: level 1, [\"--\"], list_marker: [Small] + Standard\n",
           NO_WARNINGS);

    expect("OP-56: an entry that gives no marker uses the config's",
           &(struct scase){
               .theme = "list_marker: [{ fonts: [Big] }, "
                        "{ marker: [] }]\n",
               .markers = LIST("+", "o"), .markers_to = 2 },
           "default font: Standard\n"
           "marker 0: level 0, [\"+\", \"o\"], list_marker: [Big] + "
           "Standard\n"
           "marker 1: level 1, [\"+\", \"o\"], list_marker: [] + Standard\n",
           NO_WARNINGS);

    expect("OP-56: with no list_marker, markers are the config's, in the "
           "default font",
           &(struct scase){ .fonts = "Mini", .markers_to = 2 },
           "default font: Mini\n"
           "marker 0: level -1, [\"*\"], default: [] + Mini\n"
           "marker 1: level -1, [\"*\"], default: [] + Mini\n",
           NO_WARNINGS);
}

static void test_rule_spacing(void)
{
    expect("OP-19: the rule's pattern drops empty strings; length and "
           "repeat as given",
           &(struct scase){
               .theme = "hr: { pattern: [\"\", \"abc\", \"\", \"=\"], "
                        "length: 8, repeat: 2, color: red }\n",
               .rule = 1 },
           "default font: Standard\n"
           "rule: [\"abc\", \"=\"], length 8, repeat 2, hr, color red\n",
           NO_WARNINGS);
    expect("OP-19: with no pattern, or only empty strings, the rule is -, "
           "once, to the width",
           &(struct scase){ .theme = "hr: { pattern: [\"\"] }\n", .rule = 1 },
           "default font: Standard\n"
           "rule: [\"-\"], length 0, repeat 1, hr\n",
           NO_WARNINGS);
    expect("OP-19: theme none's rule is -",
           &(struct scase){ .rule = 1 },
           "default font: Standard\n"
           "rule: [\"-\"], length 0, repeat 1, hr\n",
           NO_WARNINGS);

    expect("OP-20, OP-26: a theme overrides the config's spacing, value by "
           "value",
           &(struct scase){
               .theme = "spacing: { paragraph: 5, wrapped: -2 }\n",
               .spacing = 1 },
           "default font: Standard\n"
           "spacing: line 1, paragraph 5, wrapped -2\n",
           NO_WARNINGS);
    expect("OP-20: theme none keeps the config's spacing",
           &(struct scase){ .spacing = 1 },
           "default font: Standard\n"
           "spacing: line 1, paragraph 3, wrapped 1\n",
           NO_WARNINGS);
}

/* ------------------------------------------------------------------ */

static int remove_entry(const char *path, const struct stat *st, int flag,
                        struct FTW *ftw)
{
    (void)st;
    (void)flag;
    (void)ftw;
    return remove(path);
}

/* Makes the temporary folder, and the fonts in it. */
static int make_fonts(void)
{
    const char *base = getenv("TMPDIR");
    size_t len;
    unsigned n;
    int w;
    int i;

    if (base == NULL || base[0] != '/') {
        base = "/tmp";
    }
    len = strlen(base);
    while (len > 1 && base[len - 1] == '/') {
        len--;
    }
    for (n = 0; n < 100; n++) {
        w = snprintf(tmp, sizeof tmp, "%.*s/marcii-style.%ld.%u", (int)len,
                     base, (long)getpid(), n);
        if (w < 0 || (size_t)w >= sizeof tmp) {
            fprintf(stderr, "test_style: $TMPDIR is too long\n");
            return 0;
        }
        if (mkdir(tmp, 0700) == 0) {
            break;
        }
        if (errno != EEXIST) {
            perror(tmp);
            return 0;
        }
    }
    snprintf(font_dir, sizeof font_dir, "%s/fonts", tmp);
    if (mkdir(font_dir, 0700) != 0) {
        perror(font_dir);
        return 0;
    }
    for (i = 0; font_names[i] != NULL; i++) {
        char path[400];
        FILE *f;

        snprintf(path, sizeof path, "%s/%s.flf", font_dir, font_names[i]);
        f = fopen(path, "wb");
        if (f == NULL || fprintf(f, "flf2a$ 1 1 2 0 1\n%s\n $@\n",
                                 font_names[i]) < 0
            || fclose(f) != 0) {
            perror(path);
            return 0;
        }
    }
    return 1;
}

int main(void)
{
    int status;

    utf8_init_locale();
    if (!make_fonts()) {
        return 2;
    }
    unit_begin(&u, "style");
    test_default_font();
    test_chains();
    test_lookup();
    test_markers();
    test_rule_spacing();
    diag_finish();
    status = unit_end(&u);
    nftw(tmp, remove_entry, 16, FTW_DEPTH | FTW_PHYS);
    return status;
}
