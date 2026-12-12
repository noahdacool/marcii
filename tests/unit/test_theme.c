/*
 * Unit tests for src/theme.c: the theme index, reading themes and choosing
 * the run's theme (SPEC.md § Themes; § Rendering and layout, theme
 * resolution; OP-07 to OP-12, OP-39, OP-42, OP-50, OP-52, OP-54, OP-58,
 * OP-85, OP-86, OP-122, OP-130 to OP-133).
 *
 * Reading cases parse a theme from text, in a child process so that its
 * warnings are its own, and compare a dump of the theme with what they
 * expect. The dump is YAML's flow style, one key a line, in the order of
 * the style table, with only what the theme gives:
 *
 *     description: Bold headings
 *     default: [Standard]
 *     h1: { fonts: [{ name: Slant, layout: full }], color: cyan }
 *
 * Index and resolution cases make a tree of folders and theme files in a
 * folder of their own, load a config file that lists the theme folders,
 * then index them, look themes up and choose one, printing what they got.
 * '@' stands for the case's folder, in the output and in the warnings.
 */
#include <errno.h>
#include <ftw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "config.h"
#include "diag.h"
#include "theme.h"
#include "unit.h"
#include "utf8.h"

static struct unit u;

/* The temporary folder; each case has a folder in it. */
static char tmp[256];
static unsigned case_count;

/* Whether utf8_init_locale found a UTF-8 locale (OP-71). */
static int utf8_locale;

#define LIST(...) ((const char *const[]){ __VA_ARGS__, NULL })
#define NO_WARNINGS ""
#define W "marcii: warning: "

/* ------------------------------------------------------------------ */
/* Dumping a theme.                                                     */

static const char *const layout_names[] = {
    "", "full", "kern", "smush", "default"
};

static const char *const color_names[] = {
    "black", "red", "green", "yellow", "blue", "magenta", "cyan", "white",
    "bright_black", "bright_red", "bright_green", "bright_yellow",
    "bright_blue", "bright_magenta", "bright_cyan", "bright_white"
};

static const char *const attribute_names[] = {
    "bold", "dim", "italic", "underline", "reverse"
};

static void print_fonts(const struct config_font_list *l)
{
    size_t i;

    printf("[");
    for (i = 0; i < l->count; i++) {
        const struct config_font *f = &l->items[i];

        if (i > 0) {
            printf(", ");
        }
        if (f->layout == CONFIG_LAYOUT_UNSET) {
            printf("%s", f->name);
        } else {
            printf("{ name: %s, layout: %s }", f->name,
                   layout_names[f->layout]);
        }
    }
    printf("]");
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

static void print_color(const struct theme_color *c)
{
    switch (c->kind) {
    case THEME_COLOR_NAMED:
        printf("%s", color_names[c->value]);
        break;
    case THEME_COLOR_INDEX:
        printf("%u", (unsigned)c->value);
        break;
    case THEME_COLOR_RGB:
        printf("\"#%06x\"", (unsigned)c->value);
        break;
    case THEME_COLOR_UNSET:
        printf("(unset)");
        break;
    }
}

/* Starts one field of a flow mapping. */
static void field(int *n, const char *name)
{
    printf("%s%s: ", *n == 0 ? "{ " : ", ", name);
    (*n)++;
}

static void print_style(const struct theme_style *st,
                        const struct theme_marker *m,
                        const struct theme_rule *r)
{
    int n = 0;
    int k;

    if (st->has_fonts) {
        field(&n, "fonts");
        print_fonts(&st->fonts);
    }
    if (st->color.kind != THEME_COLOR_UNSET) {
        field(&n, "color");
        print_color(&st->color);
    }
    if (st->background.kind != THEME_COLOR_UNSET) {
        field(&n, "background");
        print_color(&st->background);
    }
    if (st->attributes != 0) {
        int first = 1;

        field(&n, "attributes");
        printf("[");
        for (k = 0; k < 5; k++) {
            if (st->attributes & (1u << k)) {
                printf("%s%s", first ? "" : ", ", attribute_names[k]);
                first = 0;
            }
        }
        printf("]");
    }
    if (st->pad_above != 0) {
        field(&n, "pad_above");
        printf("%d", st->pad_above);
    }
    if (st->pad_below != 0) {
        field(&n, "pad_below");
        printf("%d", st->pad_below);
    }
    if (m != NULL && m->has_marker) {
        field(&n, "marker");
        print_strings(&m->marker);
    }
    if (r != NULL && r->has_pattern) {
        field(&n, "pattern");
        print_strings(&r->pattern);
    }
    if (r != NULL && r->length != 0) {
        field(&n, "length");
        printf("%d", r->length);
    }
    if (r != NULL && r->repeat != 0) {
        field(&n, "repeat");
        printf("%d", r->repeat);
    }
    printf(n == 0 ? "{}" : " }");
}

static void dump(const struct theme *t)
{
    const struct theme_spacing *sp = &t->spacing;
    int b;
    int i;
    size_t k;

    if (t->description != NULL) {
        printf("description: %s\n", t->description);
    }
    if (t->default_fonts.count > 0) {
        printf("default: ");
        print_fonts(&t->default_fonts);
        printf("\n");
    }
    for (b = 0; b < THEME_BLOCK_COUNT; b++) {
        for (i = 0; i < THEME_INLINE_COUNT; i++) {
            const struct theme_style *st = &t->styles[b][i];

            if (st->defined) {
                printf("%s: ", theme_key_name((enum theme_block)b,
                                              (enum theme_inline)i));
                print_style(st, NULL, NULL);
                printf("\n");
            }
        }
    }
    if (t->marker_count > 0) {
        printf("list_marker: [");
        for (k = 0; k < t->marker_count; k++) {
            printf("%s", k > 0 ? ", " : "");
            print_style(&t->markers[k].style, &t->markers[k], NULL);
        }
        printf("]\n");
    }
    if (t->rule.style.defined) {
        printf("hr: ");
        print_style(&t->rule.style, NULL, &t->rule);
        printf("\n");
    }
    if (sp->has_line || sp->has_paragraph || sp->has_wrapped) {
        int n = 0;

        printf("spacing: ");
        if (sp->has_line) {
            field(&n, "line");
            printf("%d", sp->line);
        }
        if (sp->has_paragraph) {
            field(&n, "paragraph");
            printf("%d", sp->paragraph);
        }
        if (sp->has_wrapped) {
            field(&n, "wrapped");
            printf("%d", sp->wrapped);
        }
        printf(" }\n");
    }
}

/* ------------------------------------------------------------------ */
/* Reading themes from text.                                            */

static int parse_child(void *arg)
{
    const char *text = arg;
    struct theme *t = theme_parse(text, strlen(text), "t", "t.yaml");

    if (t == NULL) {
        printf("(invalid)\n");
    } else {
        dump(t);
        theme_free(t);
    }
    return diag_finish();
}

/*
 * Parses text as the theme t, from the file t.yaml, and checks the dump on
 * stdout and the warnings on stderr.
 */
static void expect_parse(const char *name, const char *text, const char *out,
                         const char *err)
{
    struct unit_child ch;
    int ok;

    unit_run(&ch, parse_child, (void *)text, 0);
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

/* SPEC.md § Themes: the reference format, as the spec writes it. */
static const char reference_theme[] =
    "description: Bold headings, quiet body text          # shown by -l "
    "themes (OP-39)\n"
    "default:     [Standard]\n"
    "h1:          { fonts: [{ name: Slant Relief, layout: full }, Slant, "
    "{ name: default, layout: kern }], color: cyan, pad_below: 1 }\n"
    "h1.bold:     { fonts: [Big], color: bright_cyan }     # bold inside an "
    "h1 (OP-09)\n"
    "h2:          { fonts: [Slant], color: blue }\n"
    "paragraph:   { fonts: [default] }\n"
    "italic:      { fonts: [Slant] }                       # italic in a "
    "paragraph: paragraph.italic (OP-138)\n"
    "bold:        { fonts: [Big, Standard], color: bright_white }\n"
    "bold_italic: { fonts: [Slant Relief] }\n"
    "code:        { fonts: [none], color: green }\n"
    "code_block:  { fonts: [none], color: green, background: \"#202020\" }\n"
    "list:        { fonts: [default] }                     # item text: all "
    "list types and levels (OP-58)\n"
    "list.bold:   { fonts: [Big] }\n"
    "list_marker:                                          # one entry per "
    "level; levels repeat when deeper (OP-58)\n"
    "  - { fonts: [Standard], color: yellow, marker: [\"-->\", \">\"] }\n"
    "  - { fonts: [Small], marker: [\"--\"] }\n"
    "  - { fonts: [Small], marker: [\"\xE2\x80\xA2\", \"*\"] }\n"
    "hr:          { pattern: [\"abc\", \"=\"], length: 8, repeat: 2 }\n"
    "spacing:     { line: 1, paragraph: 3, wrapped: 1 }   # overrides the "
    "config (OP-20, OP-26)\n";

static void test_reading(void)
{
    expect_parse("OP-07, OP-52, OP-138: SPEC.md's reference theme reads "
                 "with no warning; its italic, bold, bold_italic and code "
                 "are the paragraph's",
                 reference_theme,
                 "description: Bold headings, quiet body text\n"
                 "default: [Standard]\n"
                 "h1: { fonts: [{ name: Slant Relief, layout: full }, Slant, "
                 "{ name: default, layout: kern }], color: cyan, "
                 "pad_below: 1 }\n"
                 "h1.bold: { fonts: [Big], color: bright_cyan }\n"
                 "h2: { fonts: [Slant], color: blue }\n"
                 "paragraph: { fonts: [default] }\n"
                 "paragraph.italic: { fonts: [Slant] }\n"
                 "paragraph.bold: { fonts: [Big, Standard], "
                 "color: bright_white }\n"
                 "paragraph.bold_italic: { fonts: [Slant Relief] }\n"
                 "paragraph.code: { fonts: [none], color: green }\n"
                 "list: { fonts: [default] }\n"
                 "list.bold: { fonts: [Big] }\n"
                 "code_block: { fonts: [none], color: green, "
                 "background: \"#202020\" }\n"
                 "list_marker: [{ fonts: [Standard], color: yellow, "
                 "marker: [\"-->\", \">\"] }, { fonts: [Small], "
                 "marker: [\"--\"] }, { fonts: [Small], "
                 "marker: [\"\xE2\x80\xA2\", \"*\"] }]\n"
                 "hr: { pattern: [\"abc\", \"=\"], length: 8, repeat: 2 }\n"
                 "spacing: { line: 1, paragraph: 3, wrapped: 1 }\n",
                 NO_WARNINGS);

    expect_parse("OP-130: an empty theme file defines nothing, silently",
                 "# nothing yet\n", "", NO_WARNINGS);

    expect_parse("OP-08, OP-58, OP-138: every block and inline key, and "
                 "one block with one inline kind; an inline kind alone is "
                 "the paragraph's",
                 "h1: {}\nh2: {}\nh3: {}\nh4: {}\nh5: {}\nh6: {}\n"
                 "paragraph: {}\nlist: {}\ncode_block: {}\n"
                 "italic: {}\nbold: {}\nbold_italic: {}\ncode: {}\n"
                 "h6.code: {}\nlist.bold_italic: {}\n",
                 "h1: {}\nh2: {}\nh3: {}\nh4: {}\nh5: {}\nh6: {}\n"
                 "h6.code: {}\nparagraph: {}\nparagraph.italic: {}\n"
                 "paragraph.bold: {}\nparagraph.bold_italic: {}\n"
                 "paragraph.code: {}\n"
                 "list: {}\nlist.bold_italic: {}\ncode_block: {}\n",
                 NO_WARNINGS);

    expect_parse("OP-09, OP-138: every top-level key carries an implied "
                 "default. prefix, and default.bold is bold, the paragraph's",
                 "default.bold: { fonts: [Big] }\n"
                 "default.h1.italic: { color: red }\n"
                 "default.h2: { color: blue }\n"
                 "default.default: [Small]\n"
                 "default.description: Quiet\n"
                 "default.spacing: { line: 2 }\n",
                 "description: Quiet\n"
                 "default: [Small]\n"
                 "h1.italic: { color: red }\n"
                 "h2: { color: blue }\n"
                 "paragraph.bold: { fonts: [Big] }\n"
                 "spacing: { line: 2 }\n",
                 NO_WARNINGS);

    expect_parse("OP-58: keys beyond one block and one inline kind are "
                 "unknown, and ignored with a warning",
                 "h1.bold.italic: {}\nbold.italic: {}\nh1.h2: {}\n"
                 "code_block.bold: {}\nhr.bold: {}\nlist_marker.bold: {}\n"
                 "h7: {}\nquote: {}\ndefault.default.bold: {}\n"
                 "Bold: {}\nh1.: {}\n.bold: {}\nh1: {}\n",
                 "h1: {}\n",
                 W "t.yaml:1:1: unknown key 'h1.bold.italic'; ignored\n"
                 W "t.yaml:2:1: unknown key 'bold.italic'; ignored\n"
                 W "t.yaml:3:1: unknown key 'h1.h2'; ignored\n"
                 W "t.yaml:4:1: unknown key 'code_block.bold'; ignored\n"
                 W "t.yaml:5:1: unknown key 'hr.bold'; ignored\n"
                 W "t.yaml:6:1: unknown key 'list_marker.bold'; ignored\n"
                 W "t.yaml:7:1: unknown key 'h7'; ignored\n"
                 W "t.yaml:8:1: unknown key 'quote'; ignored\n"
                 W "t.yaml:9:1: unknown key 'default.default.bold'; ignored\n"
                 W "t.yaml:10:1: unknown key 'Bold'; ignored\n"
                 W "t.yaml:11:1: unknown key 'h1.'; ignored\n"
                 W "t.yaml:12:1: unknown key '.bold'; ignored\n");
}

static void test_values(void)
{
    expect_parse("OP-46, OP-131: a font entry is a name, or a name and a "
                 "layout; default and none are kept as written",
                 "h1: { fonts: [Big, { name: Small }, { name: Slant, layout: "
                 "full }, { name: Mini, layout: kern }, { name: Term, layout: "
                 "smush }, { name: default, layout: default }, none] }\n"
                 "h2: { fonts: [] }\n",
                 "h1: { fonts: [Big, Small, { name: Slant, layout: full }, "
                 "{ name: Mini, layout: kern }, { name: Term, layout: smush }, "
                 "{ name: default, layout: default }, none] }\n"
                 "h2: { fonts: [] }\n",
                 NO_WARNINGS);

    expect_parse("OP-130, OP-131: one bad font entry makes the whole list "
                 "invalid; the rest of the style applies",
                 "h1: { fonts: [Big, { name: Slant, layout: tight }], "
                 "color: red }\n"
                 "h2: { fonts: [Big, { name: Slant, size: 3 }] }\n"
                 "h3: { fonts: [Big, \"\"] }\n"
                 "h4: { fonts: [Big, [Small]] }\n"
                 "h5: { fonts: Big }\n"
                 "h6: { fonts: [{ layout: full }] }\n",
                 "h1: { color: red }\n"
                 "h2: {}\nh3: {}\nh4: {}\nh5: {}\nh6: {}\n",
                 W "t.yaml:1:43: 'h1.fonts': 'tight' is not a layout: use "
                 "full, kern, smush or default; ignored\n"
                 W "t.yaml:2:35: 'h2.fonts': a font entry has the keys name "
                 "and layout, not 'size'; ignored\n"
                 W "t.yaml:3:20: 'h3.fonts' entries must be a font name, or "
                 "{ name: <font>, layout: <layout> }; ignored\n"
                 W "t.yaml:4:20: 'h4.fonts' entries must be a font name, or "
                 "{ name: <font>, layout: <layout> }; ignored\n"
                 W "t.yaml:5:14: 'h5.fonts' must be a list of fonts, such as "
                 "[Big, Standard]; ignored\n"
                 W "t.yaml:6:15: 'h6.fonts' entries must be a font name, or "
                 "{ name: <font>, layout: <layout> }; ignored\n");

    expect_parse("OP-10, OP-131: colors are the 16 names, 256-color indexes "
                 "and #RRGGBB, for color and background",
                 "h1: { color: black, background: bright_white }\n"
                 "h2: { color: magenta, background: bright_black }\n"
                 "h3: { color: 0, background: 255 }\n"
                 "h4: { color: \"208\", background: \"#A0b1C2\" }\n"
                 "h5: { color: \"#000000\", background: \"#ffffff\" }\n",
                 "h1: { color: black, background: bright_white }\n"
                 "h2: { color: magenta, background: bright_black }\n"
                 "h3: { color: 0, background: 255 }\n"
                 "h4: { color: 208, background: \"#a0b1c2\" }\n"
                 "h5: { color: \"#000000\", background: \"#ffffff\" }\n",
                 NO_WARNINGS);

    expect_parse("OP-130, OP-131: a color that is none of these warns and "
                 "is ignored",
                 "h1: { color: Cyan }\n"
                 "h2: { color: 256 }\n"
                 "h3: { color: \"#12345\" }\n"
                 "h4: { color: \"#12345g\" }\n"
                 "h5: { background: purple }\n"
                 "h6: { color: [red] }\n"
                 "paragraph: { color: }\n",
                 "h1: {}\nh2: {}\nh3: {}\nh4: {}\nh5: {}\nh6: {}\n"
                 "paragraph: {}\n",
                 W "t.yaml:1:14: 'h1.color' must be a color: a name such as "
                 "cyan or bright_cyan, a number from 0 to 255, or #RRGGBB; "
                 "ignored\n"
                 W "t.yaml:2:14: 'h2.color' must be a color: a name such as "
                 "cyan or bright_cyan, a number from 0 to 255, or #RRGGBB; "
                 "ignored\n"
                 W "t.yaml:3:14: 'h3.color' must be a color: a name such as "
                 "cyan or bright_cyan, a number from 0 to 255, or #RRGGBB; "
                 "ignored\n"
                 W "t.yaml:4:14: 'h4.color' must be a color: a name such as "
                 "cyan or bright_cyan, a number from 0 to 255, or #RRGGBB; "
                 "ignored\n"
                 W "t.yaml:5:19: 'h5.background' must be a color: a name "
                 "such as cyan or bright_cyan, a number from 0 to 255, or "
                 "#RRGGBB; ignored\n"
                 W "t.yaml:6:14: 'h6.color' must be a color: a name such as "
                 "cyan or bright_cyan, a number from 0 to 255, or #RRGGBB; "
                 "ignored\n"
                 W "t.yaml:7:21: 'paragraph.color' must be a color: a name "
                 "such as cyan or bright_cyan, a number from 0 to 255, or "
                 "#RRGGBB; ignored\n");

    expect_parse("OP-10, OP-131: attributes are a list of bold, dim, italic, "
                 "underline and reverse",
                 "h1: { attributes: [reverse, bold, underline, italic, dim, "
                 "bold] }\n"
                 "h2: { attributes: [] }\n"
                 "h3: { attributes: bold }\n"
                 "h4: { attributes: [bold, blink] }\n",
                 "h1: { attributes: [bold, dim, italic, underline, "
                 "reverse] }\n"
                 "h2: {}\nh3: {}\nh4: {}\n",
                 W "t.yaml:3:19: 'h3.attributes' must be a list of "
                 "attributes: bold, dim, italic, underline or reverse; "
                 "ignored\n"
                 W "t.yaml:4:19: 'h4.attributes' must be a list of "
                 "attributes: bold, dim, italic, underline or reverse; "
                 "ignored\n");

    expect_parse("OP-20, OP-59: pad_above and pad_below are whole numbers, "
                 "negative ones included",
                 "h1: { pad_above: 2, pad_below: -9999 }\n"
                 "h2: { pad_above: \"+3\", pad_below: 1.5 }\n"
                 "h3: { pad_above: 99999999999 }\n",
                 "h1: { pad_above: 2, pad_below: -9999 }\n"
                 "h2: { pad_above: 3 }\n"
                 "h3: {}\n",
                 W "t.yaml:2:35: 'h2.pad_below' must be a whole number; "
                 "ignored\n"
                 W "t.yaml:3:18: 'h3.pad_above' must be a whole number; "
                 "ignored\n");

    expect_parse("OP-130: an unknown field of a style warns and is ignored",
                 "h1: { fonts: [Big], colour: red, pattern: [\"=\"], "
                 "marker: [\"*\"] }\n",
                 "h1: { fonts: [Big] }\n",
                 W "t.yaml:1:21: unknown key 'h1.colour'; ignored\n"
                 W "t.yaml:1:34: unknown key 'h1.pattern'; ignored\n"
                 W "t.yaml:1:50: unknown key 'h1.marker'; ignored\n");

    expect_parse("OP-130, OP-131: a style must be a mapping; a key with no "
                 "value is invalid, not missing",
                 "h1: [Big]\nh2: Big\nh3:\nbold: ~\nh4: {}\n",
                 "h4: {}\n",
                 W "t.yaml:1:5: 'h1' must be a mapping, such as { fonts: "
                 "[Big] }; ignored\n"
                 W "t.yaml:2:5: 'h2' must be a mapping, such as { fonts: "
                 "[Big] }; ignored\n"
                 W "t.yaml:3:4: 'h3' must be a mapping, such as { fonts: "
                 "[Big] }; ignored\n"
                 W "t.yaml:4:7: 'bold' must be a mapping, such as { fonts: "
                 "[Big] }; ignored\n");

    expect_parse("OP-39, OP-131: description is a string",
                 "description: \"\"\n", "description: \n", NO_WARNINGS);
    expect_parse("OP-130: a description that is not a string warns and is "
                 "ignored",
                 "description:\ndefault: [Big]\n", "default: [Big]\n",
                 W "t.yaml:1:13: 'description' must be a string; ignored\n");

    expect_parse("OP-131: default is a font list, as in the reference "
                 "example; a mapping warns",
                 "default: { fonts: [Big] }\nh1: { fonts: [default] }\n",
                 "h1: { fonts: [default] }\n",
                 W "t.yaml:1:10: 'default' must be a list of fonts, such as "
                 "[Big, Standard]; ignored\n");
}

static void test_markers_rule_spacing(void)
{
    expect_parse("OP-21, OP-58: list_marker has one style per nesting "
                 "level, each with an optional marker list",
                 "list_marker:\n"
                 "  - { marker: [\"\", \" \"], color: 3 }\n"
                 "  - {}\n"
                 "  - { fonts: [Big], marker: [] }\n",
                 "list_marker: [{ color: 3, marker: [\"\", \" \"] }, {}, "
                 "{ fonts: [Big] }]\n",
                 NO_WARNINGS);

    expect_parse("OP-130: a list_marker entry that is not a mapping makes "
                 "the whole key invalid",
                 "list_marker:\n  - { marker: [\"-\"] }\n  - \"*\"\n",
                 "",
                 W "t.yaml:3:5: 'list_marker' must be a list with one "
                 "mapping per nesting level, such as [{ marker: [\"*\"] }]; "
                 "ignored\n");

    expect_parse("OP-130: list_marker must be a list; a bad marker warns",
                 "list_marker: { marker: [\"*\"] }\n"
                 "h1: { fonts: [Big] }\n",
                 "h1: { fonts: [Big] }\n",
                 W "t.yaml:1:14: 'list_marker' must be a list with one "
                 "mapping per nesting level, such as [{ marker: [\"*\"] }]; "
                 "ignored\n");
    expect_parse("OP-130: a marker that is not a list of strings warns",
                 "list_marker: [{ marker: \"*\", fonts: [Big] }, "
                 "{ marker: [[\"*\"]] }]\n",
                 "list_marker: [{ fonts: [Big] }, {}]\n",
                 W "t.yaml:1:25: 'list_marker.marker' must be a list of "
                 "markers, such as [\"*\"]; ignored\n"
                 W "t.yaml:1:56: 'list_marker.marker' must be a list of "
                 "markers, such as [\"*\"]; ignored\n");

    expect_parse("OP-19: hr has a pattern, a length and a repeat, and may "
                 "have colors and padding",
                 "hr: { pattern: [\"=\", \"\", \"- \"], length: 1, repeat: 3, "
                 "color: red, pad_above: 1 }\n",
                 "hr: { color: red, pad_above: 1, pattern: [\"=\", \"\", "
                 "\"- \"], length: 1, repeat: 3 }\n",
                 NO_WARNINGS);

    expect_parse("OP-19, OP-131: a pattern of no strings, a length or repeat "
                 "below 1 and fonts warn and are ignored",
                 "hr: { pattern: [], length: 0, repeat: 0, fonts: [Big] }\n",
                 "hr: {}\n",
                 W "t.yaml:1:16: 'hr.pattern' must be a list of one or more "
                 "strings, such as [\"=\"]; ignored\n"
                 W "t.yaml:1:28: 'hr.length' must be a whole number, 1 or "
                 "more; ignored\n"
                 W "t.yaml:1:39: 'hr.repeat' must be a whole number, 1 or "
                 "more; ignored\n"
                 W "t.yaml:1:42: unknown key 'hr.fonts'; ignored\n");
    expect_parse("OP-130: hr must be a mapping",
                 "hr: [\"=\"]\n", "",
                 W "t.yaml:1:5: 'hr' must be a mapping, such as { pattern: "
                 "[\"=\"] }; ignored\n");

    expect_parse("OP-20, OP-26: spacing overrides line, paragraph and "
                 "wrapped, each on its own; mistakes warn",
                 "spacing: { paragraph: -2, lines: 1, wrapped: x }\n",
                 "spacing: { paragraph: -2 }\n",
                 W "t.yaml:1:27: unknown key 'spacing.lines'; ignored\n"
                 W "t.yaml:1:46: 'spacing.wrapped' must be a whole number; "
                 "ignored\n");
    expect_parse("OP-130: spacing must be a mapping",
                 "spacing: 3\n", "",
                 W "t.yaml:1:10: 'spacing' must be a mapping with the keys "
                 "line, paragraph and wrapped; ignored\n");
}

static void test_invalid(void)
{
    expect_parse("OP-12, OP-130: a theme that libyaml rejects is invalid",
                 "h1: { fonts: [Big }\n", "(invalid)\n",
                 W "t.yaml:1:19: did not find expected ',' or ']'; skipping "
                 "the invalid theme 't'\n");
    expect_parse("OP-130: a theme that repeats a key is invalid",
                 "h1: {}\nbold: {}\nh1: {}\n", "(invalid)\n",
                 W "t.yaml:3:1: duplicate key 'h1' (first at line 1); "
                 "skipping the invalid theme 't'\n");
    expect_parse("OP-09, OP-130: bold and default.bold are one key, so "
                 "writing both repeats it",
                 "bold: { fonts: [Big] }\nh1: {}\n"
                 "default.bold: { fonts: [Small] }\n",
                 "(invalid)\n",
                 W "t.yaml:3:1: duplicate key 'default.bold', the same key "
                 "as 'bold' (line 1); skipping the invalid theme 't'\n");
    expect_parse("OP-130, OP-138: bold and paragraph.bold are one key, so "
                 "writing both repeats it",
                 "bold: { fonts: [Big] }\nh1: {}\n"
                 "paragraph.bold: { fonts: [Small] }\n",
                 "(invalid)\n",
                 W "t.yaml:3:1: duplicate key 'paragraph.bold', the same key "
                 "as 'bold' (line 1); skipping the invalid theme 't'\n");
    expect_parse("OP-130, OP-138: so do italic and default.italic and "
                 "paragraph.italic, in any order",
                 "paragraph.italic: {}\ndefault.italic: {}\n",
                 "(invalid)\n",
                 W "t.yaml:2:1: duplicate key 'default.italic', the same key "
                 "as 'paragraph.italic' (line 1); skipping the invalid theme "
                 "'t'\n");
    expect_parse("OP-130: so do default and default.default",
                 "default.default: [Big]\ndefault: [Small]\n",
                 "(invalid)\n",
                 W "t.yaml:2:1: duplicate key 'default', the same key as "
                 "'default.default' (line 1); skipping the invalid theme "
                 "'t'\n");
    expect_parse("OP-130: a theme that holds a second document is invalid",
                 "h1: {}\n---\nh2: {}\n", "(invalid)\n",
                 W "t.yaml:2:1: only one document is allowed, and a second "
                 "starts here; skipping the invalid theme 't'\n");
    expect_parse("OP-130: a theme that is not a mapping is invalid",
                 "- h1\n- h2\n", "(invalid)\n",
                 W "t.yaml:1:1: a theme must be a mapping of keys to values; "
                 "skipping the invalid theme 't'\n");
    expect_parse("OP-130: a theme with a list as a key is invalid",
                 "? [h1]\n: {}\n", "(invalid)\n",
                 W "t.yaml:1:3: a mapping key must be a scalar, not a "
                 "sequence; skipping the invalid theme 't'\n");
    expect_parse("OP-130: mistakes in a theme that parses leave the rest",
                 "h1: { fonts: [Big], color: pink }\nh9: {}\n"
                 "h2: { fonts: [Small] }\n",
                 "h1: { fonts: [Big] }\nh2: { fonts: [Small] }\n",
                 W "t.yaml:1:28: 'h1.color' must be a color: a name such as "
                 "cyan or bright_cyan, a number from 0 to 255, or #RRGGBB; "
                 "ignored\n"
                 W "t.yaml:2:1: unknown key 'h9'; ignored\n");
}

/* ------------------------------------------------------------------ */
/* Files.                                                               */

/* s with every '@' replaced by root, from malloc. */
static char *subst(const char *s, const char *root)
{
    size_t n = 0;
    const char *p;
    char *out;
    char *q;

    for (p = s; *p != '\0'; p++) {
        n += *p == '@' ? strlen(root) : 1;
    }
    q = out = malloc(n + 1);
    if (out == NULL) {
        abort();
    }
    for (p = s; *p != '\0'; p++) {
        if (*p == '@') {
            strcpy(q, root);
            q += strlen(root);
        } else {
            *q++ = *p;
        }
    }
    *q = '\0';
    return out;
}

static void make_dir(const char *path)
{
    if (mkdir(path, 0777) != 0 && errno != EEXIST) {
        perror(path);
        exit(2);
    }
}

static void write_file(const char *path, const char *text)
{
    FILE *f = fopen(path, "wb");
    size_t len = strlen(text);

    if (f == NULL || fwrite(text, 1, len, f) != len || fclose(f) != 0) {
        perror(path);
        exit(2);
    }
}

/* Makes the folders above path, which is root, a slash and more. */
static void make_parents(const char *path, size_t root_len)
{
    char *p = malloc(strlen(path) + 1);
    char *s;

    if (p == NULL) {
        abort();
    }
    strcpy(p, path);
    for (s = strchr(p + root_len + 1, '/'); s != NULL;
         s = strchr(s + 1, '/')) {
        *s = '\0';
        make_dir(p);
        *s = '/';
    }
    free(p);
}

/*
 * Makes the files of a case under root. Each spec is a path under root:
 * ending with '/', a folder; with '=', a file holding the text after it;
 * otherwise a theme whose description is its own path.
 */
static void make_tree(const char *root, const char *const *files)
{
    size_t root_len = strlen(root);

    for (; files != NULL && *files != NULL; files++) {
        const char *spec = *files;
        const char *eq = strchr(spec, '=');
        size_t len = eq != NULL ? (size_t)(eq - spec) : strlen(spec);
        char *path = malloc(root_len + len + 2);

        if (path == NULL) {
            abort();
        }
        sprintf(path, "%s/%.*s", root, (int)len, spec);
        make_parents(path, root_len);
        if (len > 0 && spec[len - 1] == '/') {
            make_dir(path);
        } else if (eq != NULL) {
            write_file(path, eq + 1);
        } else {
            char text[512];

            snprintf(text, sizeof text, "description: %.*s\n", (int)len,
                     spec);
            write_file(path, text);
        }
        free(path);
    }
}

static int remove_entry(const char *path, const struct stat *st, int flag,
                        struct FTW *ftw)
{
    (void)st;
    (void)flag;
    (void)ftw;
    return remove(path);
}

/* A new, empty folder for a case, from malloc. */
static char *case_folder(void)
{
    char *root = malloc(strlen(tmp) + 32);

    if (root == NULL) {
        abort();
    }
    sprintf(root, "%s/case%u", tmp, ++case_count);
    make_dir(root);
    return root;
}

/* ------------------------------------------------------------------ */
/* Index and resolution cases.                                          */

/*
 * A case. The theme folders come from a config file, config, written to
 * @/config.yaml and read as --config reads it, or, with default_config set,
 * from the default config folder, $XDG_CONFIG_HOME/marcii.
 */
struct tcase {
    const char *const *files;   /* made before the run (make_tree) */
    const char *const *env;     /* NAME=VALUE, '@' allowed; HOME and
                                   XDG_CONFIG_HOME are unset otherwise */
    const char *config;         /* the text of @/config.yaml */
    const char *config_path;    /* --config's file instead of
                                   @/config.yaml */
    int default_config;         /* read the default config instead */
    int show_index;             /* print the index */
    const char *const *lookup;  /* names to look up */
    const char *const *load;    /* names to look up and load */
    int resolve;                /* choose the theme */
    const char *const *themes;  /* -t's list, "ask" included for -a */
    int no_ask;                 /* no prompt at all */
    const char *answer;         /* the theme the prompt chooses, or NULL
                                   for none (OP-161) */
    const char *chmod_file;     /* a file to make unreadable */
};

static const char *const variables[] = {
    "HOME", "XDG_CONFIG_HOME", "MARCII_TEST_DIR", NULL
};

struct run {
    const struct tcase *c;
    const char *root;
};

static void print_path(const char *path, const char *root)
{
    size_t n = strlen(root);

    if (path == NULL) {
        printf("(built in)");
    } else if (strncmp(path, root, n) == 0) {
        printf("@%s", path + n);
    } else {
        printf("%s", path);
    }
}

struct asker {
    const char *answer;
    int asked;
};

/*
 * A prompt that answers with the theme a case names (OP-42), or with none,
 * after the warning a prompt gives then, as one ended by Ctrl+D (OP-161).
 */
static const struct theme_entry *fake_ask(void *ctx, struct theme_index *idx)
{
    struct asker *a = ctx;

    a->asked++;
    printf("asked: %zu themes\n", idx->count);
    if (a->answer == NULL) {
        diag_warn("no theme was chosen; skipping ask");
        return NULL;
    }
    return theme_index_lookup(idx, a->answer);
}

static int child(void *arg)
{
    const struct run *r = arg;
    const struct tcase *c = r->c;
    const char *const *p;
    struct theme_index idx;
    struct config cfg;
    struct asker asker;
    char *config_file = NULL;
    size_t i;

    for (p = variables; *p != NULL; p++) {
        unsetenv(*p);
    }
    for (p = c->env; p != NULL && *p != NULL; p++) {
        char *s = subst(*p, r->root);
        char *eq = strchr(s, '=');

        *eq = '\0';
        setenv(s, eq + 1, 1);
        free(s);
    }
    if (chdir(r->root) != 0) {
        return 125;
    }
    if (!c->default_config) {
        config_file = subst(c->config_path != NULL ? c->config_path
                                                   : "@/config.yaml",
                            r->root);
    }
    config_load(&cfg, config_file);
    theme_index_open(&idx, &cfg.theme_paths);
    if (c->chmod_file != NULL) {
        char *path = subst(c->chmod_file, r->root);

        chmod(path, 0);
        free(path);
    }
    if (c->show_index) {
        for (i = 0; i < idx.count; i++) {
            printf("%s: ", idx.entries[i].name);
            print_path(idx.entries[i].path, r->root);
            printf("\n");
        }
    }
    for (p = c->lookup; p != NULL && *p != NULL; p++) {
        const struct theme_entry *e = theme_index_lookup(&idx, *p);

        printf("lookup %s: ", *p);
        if (e == NULL) {
            printf("none\n");
        } else {
            printf("%s\n", e->name);
        }
    }
    for (p = c->load; p != NULL && *p != NULL; p++) {
        const struct theme_entry *e = theme_index_lookup(&idx, *p);
        const struct theme *t = e != NULL ? theme_index_load(&idx, e) : NULL;

        printf("load %s: ", *p);
        if (t == NULL) {
            printf("%s\n", e == NULL ? "not found" : "invalid");
        } else {
            printf("%s, ", t->name);
            print_path(t->path, r->root);
            printf("\n");
            dump(t);
        }
    }
    if (c->resolve) {
        const struct theme *t;
        size_t n = 0;

        while (c->themes != NULL && c->themes[n] != NULL) {
            n++;
        }
        asker.answer = c->answer;
        asker.asked = 0;
        t = theme_resolve(&idx, c->themes, n, &cfg,
                          c->no_ask ? NULL : fake_ask, &asker);
        printf("theme: %s, ", t->name);
        print_path(t->path, r->root);
        printf("\n");
    }
    theme_index_free(&idx);
    config_free(&cfg);
    free(config_file);
    return diag_finish();
}

/*
 * Runs case c and checks that it prints out on stdout and err on stderr,
 * '@' in both standing for the case's folder.
 */
static void expect(const char *name, const struct tcase *c, const char *out,
                   const char *err)
{
    char *root = case_folder();
    char *want_err = subst(err, root);
    struct unit_child ch;
    struct run r;
    int ok;

    make_tree(root, c->files);
    if (c->config != NULL) {
        char *path = subst("@/config.yaml", root);

        write_file(path, c->config);
        free(path);
    }
    r.c = c;
    r.root = root;
    unit_run(&ch, child, &r, 0);
    ok = ch.status == 0 && strcmp(ch.out, out) == 0
         && strcmp(ch.err, want_err) == 0;
    if (!unit_check(&u, ok, "%s", name)) {
        unit_detail("exit status %d", ch.status);
        unit_detail_string("stdout     ", ch.out);
        unit_detail_string("want stdout", out);
        unit_detail_string("stderr     ", ch.err);
        unit_detail_string("want stderr", want_err);
    }
    unit_child_free(&ch);
    free(want_err);
    free(root);
}

/*
 * Whether the file system under tmp tells names apart by case; macOS's
 * usually does not.
 */
static int case_sensitive(void)
{
    char *root = case_folder();
    char lower[300];
    char upper[300];
    struct stat st;
    int sensitive;

    snprintf(lower, sizeof lower, "%s/probe", root);
    snprintf(upper, sizeof upper, "%s/PROBE", root);
    write_file(lower, "");
    sensitive = stat(upper, &st) != 0;
    free(root);
    return sensitive;
}

static void test_index(void)
{
    static const char clash[] = "OP-132: two theme files of one folder "
                                "whose names differ only in case: the first "
                                "in byte order wins, with a warning when "
                                "used";

    expect("OP-07, OP-132: a theme's name is its file name without .yaml, "
           "the extension in any case",
           &(struct tcase){
               .files = LIST("t/dark.yaml", "t/Light.YAML", "t/notes.txt",
                             "t/old.yml", "t/.yaml", "t/folder.yaml/",
                             "t/dark.yaml.bak"),
               .config = "theme_paths: [t]\n", .show_index = 1 },
           "dark: @/t/dark.yaml\n"
           "Light: @/t/Light.YAML\n",
           NO_WARNINGS);

    expect("OP-132: names match case-insensitively",
           &(struct tcase){
               .files = LIST("t/Dark Mode.yaml"),
               .config = "theme_paths: [t]\n",
               .lookup = LIST("dark mode", "DARK MODE", "dark  mode",
                              "dark") },
           "lookup dark mode: Dark Mode\n"
           "lookup DARK MODE: Dark Mode\n"
           "lookup dark  mode: none\n"
           "lookup dark: none\n",
           NO_WARNINGS);

    expect("OP-42: the index is sorted by name, case-insensitively",
           &(struct tcase){
               .files = LIST("t/b.yaml", "t/C.yaml", "t/a.yaml",
                             "u/B2.yaml"),
               .config = "theme_paths: [t, u]\n", .show_index = 1 },
           "a: @/t/a.yaml\n"
           "b: @/t/b.yaml\n"
           "B2: @/u/B2.yaml\n"
           "C: @/t/C.yaml\n",
           NO_WARNINGS);

    expect("OP-50: folders are searched in order, and the first that holds "
           "a name wins, silently",
           &(struct tcase){
               .files = LIST("a/dark.yaml", "b/Dark.yaml", "b/light.yaml"),
               .config = "theme_paths: [a, b]\n", .show_index = 1,
               .load = LIST("DARK") },
           "dark: @/a/dark.yaml\n"
           "light: @/b/light.yaml\n"
           "load DARK: dark, @/a/dark.yaml\n"
           "description: a/dark.yaml\n",
           NO_WARNINGS);

    if (!case_sensitive()) {
        unit_skip(&u, clash, "the file system ignores case");
    } else {
        expect(clash,
               &(struct tcase){
                   .files = LIST("t/dark.yaml", "t/Dark.yaml",
                                 "t/other.yaml"),
                   .config = "theme_paths: [t]\n", .show_index = 1,
                   .load = LIST("other", "dark", "DARK") },
               "Dark: @/t/Dark.yaml\n"
               "other: @/t/other.yaml\n"
               "load other: other, @/t/other.yaml\n"
               "description: t/other.yaml\n"
               "load dark: Dark, @/t/Dark.yaml\n"
               "description: t/Dark.yaml\n"
               "load DARK: Dark, @/t/Dark.yaml\n"
               "description: t/Dark.yaml\n",
               W "theme files 'Dark.yaml' and 'dark.yaml' in '@/t' have the "
               "same name; using 'Dark.yaml'\n");
    }

    if (!utf8_locale) {
        unit_skip(&u, "OP-132: names match case-insensitively beyond ASCII",
                  "no UTF-8 locale");
    } else {
        expect("OP-132: names match case-insensitively beyond ASCII",
               &(struct tcase){
                   .files = LIST("t/\xC3\x89t\xC3\xA9.yaml"),
                   .config = "theme_paths: [t]\n",
                   .lookup = LIST("\xC3\xA9t\xC3\xA9",
                                  "\xC3\x89T\xC3\x89") },
               "lookup \xC3\xA9t\xC3\xA9: \xC3\x89t\xC3\xA9\n"
               "lookup \xC3\x89T\xC3\x89: \xC3\x89t\xC3\xA9\n",
               NO_WARNINGS);
    }
}

static void test_folders(void)
{
    expect("OP-54: a relative theme folder in config.yaml starts from the "
           "config file's folder, not the current one",
           &(struct tcase){
               .files = LIST("conf/themes/dark.yaml", "themes/light.yaml",
                             "conf/config.yaml=theme_paths: [themes]\n"),
               .config_path = "@/conf/config.yaml", .show_index = 1 },
           "dark: @/conf/themes/dark.yaml\n",
           NO_WARNINGS);

    expect("OP-85: with no config file, themes/ in the config folder is "
           "searched",
           &(struct tcase){
               .files = LIST("x/marcii/themes/dark.yaml"),
               .env = LIST("XDG_CONFIG_HOME=@/x"), .default_config = 1,
               .show_index = 1 },
           "dark: @/x/marcii/themes/dark.yaml\n",
           NO_WARNINGS);

    expect("OP-86: a built-in theme folder that does not exist is skipped "
           "silently",
           &(struct tcase){
               .files = LIST("x/marcii/"),
               .env = LIST("XDG_CONFIG_HOME=@/x"), .default_config = 1,
               .show_index = 1 },
           "", NO_WARNINGS);

    expect("OP-54, OP-86: a theme folder the user named that does not exist "
           "warns",
           &(struct tcase){
               .files = LIST("t/dark.yaml"),
               .config = "theme_paths: [nope, t]\n", .show_index = 1 },
           "dark: @/t/dark.yaml\n",
           W "cannot read theme folder '@/nope': No such file or directory; "
           "skipped\n");

    expect("OP-54, OP-122: ~ and $VAR are expanded; an unset variable skips "
           "the folder with a warning",
           &(struct tcase){
               .files = LIST("home/t/a.yaml", "v/b.yaml"),
               .env = LIST("HOME=@/home", "MARCII_TEST_DIR=@/v"),
               .config = "theme_paths: [~/t, $MARCII_TEST_DIR, "
                         "\"${MARCII_TEST_UNSET}/t\"]\n",
               .show_index = 1 },
           "a: @/home/t/a.yaml\n"
           "b: @/v/b.yaml\n",
           W "theme folder '${MARCII_TEST_UNSET}/t' is skipped: "
           "$MARCII_TEST_UNSET is not set\n");

    expect("OP-54: only the top level of each folder is searched",
           &(struct tcase){
               .files = LIST("t/sub/deep.yaml", "t/top.yaml"),
               .config = "theme_paths: [t]\n", .show_index = 1 },
           "top: @/t/top.yaml\n",
           NO_WARNINGS);
}

static void test_loading(void)
{
    expect("OP-130: a theme with mistakes loads, with a warning that names "
           "the file, line and column",
           &(struct tcase){
               .files = LIST("t/dark.yaml=h1: { color: pink }\n"
                             "h2: { color: red }\n"),
               .config = "theme_paths: [t]\n", .load = LIST("dark") },
           "load dark: dark, @/t/dark.yaml\n"
           "h1: {}\n"
           "h2: { color: red }\n",
           W "@/t/dark.yaml:1:14: 'h1.color' must be a color: a name such "
           "as cyan or bright_cyan, a number from 0 to 255, or #RRGGBB; "
           "ignored\n");

    expect("OP-12, OP-130: an invalid theme is not loaded, and its warning "
           "is printed once",
           &(struct tcase){
               .files = LIST("t/bad.yaml=h1: [\n"),
               .config = "theme_paths: [t]\n", .load = LIST("bad", "BAD") },
           "load bad: invalid\n"
           "load BAD: invalid\n",
           W "@/t/bad.yaml:2:1: did not find expected node content; "
           "skipping the invalid theme 'bad'\n");

    if (geteuid() == 0) {
        unit_skip(&u, "OP-12: a theme file that cannot be read is skipped "
                  "with a warning that says why",
                  "running as root, which reads any file");
    } else {
        expect("OP-12: a theme file that cannot be read is skipped with a "
               "warning that says why",
               &(struct tcase){
                   .files = LIST("t/locked.yaml"),
                   .config = "theme_paths: [t]\n",
                   .chmod_file = "@/t/locked.yaml",
                   .load = LIST("locked") },
               "load locked: invalid\n",
               W "cannot read theme file @/t/locked.yaml: Permission "
               "denied; skipping the theme 'locked'\n");
    }
}

static void test_resolve(void)
{
    static const char themes[] = "theme_paths: [t]\n";
    static const char *const files[] = {
        "t/dark.yaml", "t/light.yaml", "t/bad.yaml=: [\n", NULL
    };

    expect("Settled, OP-12: the first available theme of -t wins; a missing "
           "and an invalid theme are skipped with warnings that say which",
           &(struct tcase){
               .files = files, .config = themes, .resolve = 1,
               .themes = LIST("nope", "bad", "dark", "light") },
           "theme: dark, @/t/dark.yaml\n",
           W "theme 'nope' was not found; skipping it\n"
           W "@/t/bad.yaml:1:1: did not find expected key; skipping the "
           "invalid theme 'bad'\n");

    expect("Settled: none in -t is theme none, and later themes are not "
           "read",
           &(struct tcase){
               .files = files, .config = themes, .resolve = 1,
               .themes = LIST("none", "bad") },
           "theme: none, (built in)\n",
           NO_WARNINGS);

    expect("Settled: default in -t is the config's default_theme",
           &(struct tcase){
               .files = files,
               .config = "theme_paths: [t]\ndefault_theme: Light\n",
               .resolve = 1, .themes = LIST("default", "dark") },
           "theme: light, @/t/light.yaml\n",
           NO_WARNINGS);

    expect("Settled: with no -t or -a and ask_for_theme no, the config's "
           "default_theme is used",
           &(struct tcase){
               .files = files,
               .config = "theme_paths: [t]\ndefault_theme: dark\n",
               .resolve = 1 },
           "theme: dark, @/t/dark.yaml\n",
           NO_WARNINGS);

    expect("Settled: the built-in default_theme is none, so a run with no "
           "files uses theme none, silently",
           &(struct tcase){ .default_config = 1, .resolve = 1 },
           "theme: none, (built in)\n",
           NO_WARNINGS);

    expect("Settled, OP-42: with ask_for_theme yes and no -t or -a, marcii "
           "asks",
           &(struct tcase){
               .files = files,
               .config = "theme_paths: [t]\nask_for_theme: yes\n"
                         "default_theme: dark\n",
               .resolve = 1, .answer = "light" },
           "asked: 3 themes\n"
           "theme: light, @/t/light.yaml\n",
           NO_WARNINGS);

    expect("Settled: -t overrides ask_for_theme",
           &(struct tcase){
               .files = files,
               .config = "theme_paths: [t]\nask_for_theme: yes\n",
               .resolve = 1, .themes = LIST("dark"), .answer = "light" },
           "theme: dark, @/t/dark.yaml\n",
           NO_WARNINGS);

    expect("Settled: -a acts as ask appended to -t's list",
           &(struct tcase){
               .files = files, .config = themes, .resolve = 1,
               .themes = LIST("nope", "ask"), .answer = "dark" },
           "asked: 3 themes\n"
           "theme: dark, @/t/dark.yaml\n",
           W "theme 'nope' was not found; skipping it\n");

    expect("Settled: ask after a theme that is available never asks",
           &(struct tcase){
               .files = files, .config = themes, .resolve = 1,
               .themes = LIST("light", "ask"), .answer = "dark" },
           "theme: light, @/t/light.yaml\n",
           NO_WARNINGS);

    expect("OP-161: a prompt that gives no theme is skipped, with its own "
           "warning and no other, and the next entry is tried",
           &(struct tcase){
               .files = files, .config = themes, .resolve = 1,
               .themes = LIST("ask", "light"), .answer = NULL },
           "asked: 3 themes\n"
           "theme: light, @/t/light.yaml\n",
           W "no theme was chosen; skipping ask\n");

    expect("OP-42: with no terminal, so no prompt at all, ask is skipped with "
           "a warning, like an unavailable theme",
           &(struct tcase){
               .files = files, .config = themes, .resolve = 1,
               .themes = LIST("ask", "light"), .no_ask = 1 },
           "theme: light, @/t/light.yaml\n",
           W "cannot ask for a theme without a terminal; skipping ask\n");

    expect("OP-12: a theme chosen at the prompt that is invalid is skipped",
           &(struct tcase){
               .files = files, .config = themes, .resolve = 1,
               .themes = LIST("ask", "dark"), .answer = "bad" },
           "asked: 3 themes\n"
           "theme: dark, @/t/dark.yaml\n",
           W "@/t/bad.yaml:1:1: did not find expected key; skipping the "
           "invalid theme 'bad'\n");

    expect("OP-133: when no theme can be used, the run uses theme none, "
           "with a warning",
           &(struct tcase){
               .files = files, .config = themes, .resolve = 1,
               .themes = LIST("nope", "bad") },
           "theme: none, (built in)\n",
           W "theme 'nope' was not found; skipping it\n"
           W "@/t/bad.yaml:1:1: did not find expected key; skipping the "
           "invalid theme 'bad'\n"
           W "no theme could be used; using theme none\n");

    expect("OP-133: default_theme: none is theme none",
           &(struct tcase){
               .files = files,
               .config = "theme_paths: [t]\ndefault_theme: none\n",
               .resolve = 1, .themes = LIST("default", "dark") },
           "theme: none, (built in)\n",
           NO_WARNINGS);

    expect("OP-133: default_theme: default means theme none, the theme one "
           "layer down, rather than naming itself",
           &(struct tcase){
               .files = LIST("t/default.yaml"),
               .config = "theme_paths: [t]\ndefault_theme: default\n",
               .resolve = 1 },
           "theme: none, (built in)\n",
           NO_WARNINGS);

    expect("OP-133: default_theme: ask asks",
           &(struct tcase){
               .files = files,
               .config = "theme_paths: [t]\ndefault_theme: ask\n",
               .resolve = 1, .themes = LIST("default"), .answer = "light" },
           "asked: 3 themes\n"
           "theme: light, @/t/light.yaml\n",
           NO_WARNINGS);

    expect("OP-133: a default_theme that is missing is skipped like any "
           "theme, and the list goes on",
           &(struct tcase){
               .files = files,
               .config = "theme_paths: [t]\ndefault_theme: gone\n",
               .resolve = 1, .themes = LIST("default", "light") },
           "theme: light, @/t/light.yaml\n",
           W "theme 'gone' was not found; skipping it\n");

    expect("Settled: the special values win over theme files of the same "
           "name",
           &(struct tcase){
               .files = LIST("t/none.yaml", "t/ask.yaml", "t/default.yaml"),
               .config = themes, .resolve = 1,
               .themes = LIST("none"), .show_index = 1 },
           "ask: @/t/ask.yaml\n"
           "default: @/t/default.yaml\n"
           "none: @/t/none.yaml\n"
           "theme: none, (built in)\n",
           NO_WARNINGS);

    expect("OP-132: -t names match theme files case-insensitively",
           &(struct tcase){
               .files = files, .config = themes, .resolve = 1,
               .themes = LIST("DARK") },
           "theme: dark, @/t/dark.yaml\n",
           NO_WARNINGS);
}

/* Makes the temporary folder the cases use. */
static int make_tmp(void)
{
    const char *base = getenv("TMPDIR");
    size_t len;
    unsigned n;
    int w;

    if (base == NULL || base[0] != '/') {
        base = "/tmp";
    }
    /* macOS's $TMPDIR ends with a slash. */
    len = strlen(base);
    while (len > 1 && base[len - 1] == '/') {
        len--;
    }
    for (n = 0; n < 100; n++) {
        w = snprintf(tmp, sizeof tmp, "%.*s/marcii-theme.%ld.%u", (int)len,
                     base, (long)getpid(), n);
        if (w < 0 || (size_t)w >= sizeof tmp) {
            fprintf(stderr, "test_theme: $TMPDIR is too long\n");
            return 0;
        }
        if (mkdir(tmp, 0700) == 0) {
            return 1;
        }
        if (errno != EEXIST) {
            perror(tmp);
            return 0;
        }
    }
    fprintf(stderr, "test_theme: cannot make a temporary folder\n");
    return 0;
}

int main(void)
{
    int status;

    utf8_locale = utf8_init_locale();
    if (!make_tmp()) {
        return 2;
    }
    unit_begin(&u, "theme");
    test_reading();
    test_values();
    test_markers_rule_spacing();
    test_invalid();
    test_index();
    test_folders();
    test_loading();
    test_resolve();
    diag_finish();
    status = unit_end(&u);
    nftw(tmp, remove_entry, 16, FTW_DEPTH | FTW_PHYS);
    return status;
}
