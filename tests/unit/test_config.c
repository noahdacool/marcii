/*
 * Unit tests for src/config.c and src/defaults.c: the built-in defaults and
 * the default config.yaml (OP-13, OP-66, OP-85), finding the config file
 * (OP-14, OP-82, OP-83), the folders that relative search paths start from
 * (OP-54, OP-85), and how each key of a config file is read (OP-13, OP-80,
 * OP-81).
 *
 *   test_config tests/default-config.yaml
 *
 * Each load runs in a child process with an environment of its own, so the
 * user's own files never take part, and the warnings it prints are its own.
 * The child prints the config it got, one key per line, in YAML's flow
 * style; the parent compares that and stderr with what the case expects.
 * --init itself is tested on the binary, in tests/config.sh.
 */
#include <errno.h>
#include <ftw.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "config.h"
#include "defaults.h"
#include "diag.h"
#include "unit.h"

static struct unit u;

/* The temporary folder the cases use, and the file most of them load. */
static char tmp[256];
static char case_file[300];

/* The built-in defaults, as print_config prints them. */
static const char default_dump[] =
    "font_paths: [fonts]\n"
    "theme_paths: [themes]\n"
    "default_theme: none\n"
    "ask_for_theme: no\n"
    "default_font: [Standard]\n"
    "list_limit: { fonts: 32, themes: 32 }\n"
    "indent: { spaces: 2, columns: 8 }\n"
    "list_marker: [\"*\"]\n"
    "align: leading\n"
    "wrap: word\n"
    "width: { terminal: auto, other: 128 }\n"
    "spacing: { line: 1, paragraph: 3, wrapped: 1 }\n"
    "color: auto\n";

static void print_list(const struct config_list *l, int quote)
{
    size_t i;

    printf("[");
    for (i = 0; i < l->count; i++) {
        printf(quote ? "%s\"%s\"" : "%s%s", i > 0 ? ", " : "", l->items[i]);
    }
    printf("]");
}

/* A wrap setting as -w would write it, modes first. */
static void wrap_text(const struct config_wrap *w, char *buf, size_t size)
{
    static const struct {
        unsigned mode;
        const char *name;
    } names[] = {
        { CONFIG_WRAP_WORD, "word" },
        { CONFIG_WRAP_CHAR, "char" },
        { CONFIG_WRAP_CHOP, "chop" },
        { CONFIG_WRAP_NONE, "none" }
    };
    size_t i;
    size_t len = 0;

    buf[0] = '\0';
    for (i = 0; i < sizeof names / sizeof names[0]; i++) {
        if (w->modes & names[i].mode) {
            len += (size_t)snprintf(buf + len, size - len, "%s%s",
                                    len > 0 ? "," : "", names[i].name);
        }
    }
    if (w->width != 0) {
        snprintf(buf + len, size - len, "%s%d", len > 0 ? "," : "",
                 w->width);
    }
}

static void print_config(const struct config *c)
{
    static const char *const layouts[] = {
        "", "full", "kern", "smush", "default"
    };
    static const char *const aligns[] = {
        "leading", "trailing", "hcenter", "justify"
    };
    static const char *const colors[] = { "auto", "always", "never" };
    char wrap[64];
    size_t i;

    printf("font_paths: ");
    print_list(&c->font_paths.list, 0);
    printf("\ntheme_paths: ");
    print_list(&c->theme_paths.list, 0);
    printf("\ndefault_theme: %s\n", c->default_theme);
    printf("ask_for_theme: %s\n", c->ask_for_theme ? "yes" : "no");
    printf("default_font: [");
    for (i = 0; i < c->default_font.count; i++) {
        const struct config_font *f = &c->default_font.items[i];

        printf("%s", i > 0 ? ", " : "");
        if (f->layout == CONFIG_LAYOUT_UNSET) {
            printf("%s", f->name);
        } else {
            printf("{ name: %s, layout: %s }", f->name, layouts[f->layout]);
        }
    }
    printf("]\n");
    printf("list_limit: { fonts: %d, themes: %d }\n", c->list_limit.fonts,
           c->list_limit.themes);
    printf("indent: { spaces: %d, columns: %d }\n", c->indent.spaces,
           c->indent.columns);
    printf("list_marker: ");
    print_list(&c->list_marker, 1);
    printf("\nalign: %s\n", aligns[c->align]);
    wrap_text(&c->wrap, wrap, sizeof wrap);
    printf("wrap: %s\n", wrap);
    printf("width: { terminal: ");
    if (c->width.terminal == CONFIG_WIDTH_AUTO) {
        printf("auto");
    } else {
        printf("%d", c->width.terminal);
    }
    printf(", other: ");
    if (c->width.other == CONFIG_WIDTH_UNLIMITED) {
        printf("none");
    } else {
        printf("%d", c->width.other);
    }
    printf(" }\n");
    printf("spacing: { line: %d, paragraph: %d, wrapped: %d }\n",
           c->spacing.line, c->spacing.paragraph, c->spacing.wrapped);
    printf("color: %s\n", colors[c->color]);
}

/* What a child does. */
enum mode {
    LOAD,     /* print the config config_load gives */
    FILE_DIR, /* print the file and folders config_load gives */
    DEFAULTS, /* print the config defaults_config gives */
    DEFAULT_DIR /* print what config_default_dir gives */
};

struct load {
    enum mode mode;
    const char *xdg;   /* XDG_CONFIG_HOME, or NULL to unset it */
    const char *home;  /* HOME, or NULL to unset it */
    const char *file;  /* config_load's file, as --config gives it */
    const char *cwd;   /* the folder to run in, or NULL */
    int loads;         /* how many times to load: 1, or 2 */
};

static void set_env(const char *name, const char *value)
{
    if (value == NULL) {
        unsetenv(name);
    } else {
        setenv(name, value, 1);
    }
}

static int child(void *arg)
{
    const struct load *l = arg;
    struct config cfg;
    struct arena a;
    const char *dir;
    int i;

    set_env("XDG_CONFIG_HOME", l->xdg);
    set_env("HOME", l->home);
    if (l->cwd != NULL && chdir(l->cwd) != 0) {
        return 125;
    }
    switch (l->mode) {
    case DEFAULTS:
        defaults_config(&cfg);
        print_config(&cfg);
        return diag_finish();
    case DEFAULT_DIR:
        arena_init(&a);
        dir = config_default_dir(&a);
        printf("%s\n", dir == NULL ? "(none)" : dir);
        arena_free(&a);
        return diag_finish();
    case LOAD:
    case FILE_DIR:
        break;
    }
    for (i = 0; i < (l->loads > 1 ? l->loads : 1); i++) {
        if (i > 0) {
            config_free(&cfg);
        }
        config_load(&cfg, l->file);
    }
    if (l->mode == FILE_DIR) {
        printf("file: %s\ndir: %s\n", cfg.file != NULL ? cfg.file : "(none)",
               cfg.dir != NULL ? cfg.dir : "(none)");
        printf("font_paths.dir: %s%s\ntheme_paths.dir: %s%s\n",
               cfg.font_paths.dir != NULL ? cfg.font_paths.dir : "(none)",
               cfg.font_paths.builtin ? " (built-in)" : "",
               cfg.theme_paths.dir != NULL ? cfg.theme_paths.dir : "(none)",
               cfg.theme_paths.builtin ? " (built-in)" : "");
    } else {
        print_config(&cfg);
    }
    config_free(&cfg);
    return diag_finish();
}

/* s with every '@' replaced by path, from malloc. */
static char *subst(const char *s, const char *path)
{
    size_t n = 0;
    const char *p;
    char *out;
    char *q;

    for (p = s; *p != '\0'; p++) {
        n += *p == '@' ? strlen(path) : 1;
    }
    q = out = malloc(n + 1);
    if (out == NULL) {
        abort();
    }
    for (p = s; *p != '\0'; p++) {
        if (*p == '@') {
            strcpy(q, path);
            q += strlen(path);
        } else {
            *q++ = *p;
        }
    }
    *q = '\0';
    return out;
}

/*
 * The default dump, with each line of changes in place of the line for the
 * same key. From malloc.
 */
static char *with_changes(const char *const *changes)
{
    char *out = malloc(sizeof default_dump + 1024);
    const char *line = default_dump;
    size_t len = 0;

    if (out == NULL) {
        abort();
    }
    while (*line != '\0') {
        const char *end = strchr(line, '\n');
        size_t key = (size_t)(strchr(line, ':') - line);
        const char *const *c;
        const char *use = NULL;

        for (c = changes; *c != NULL; c++) {
            if (strncmp(*c, line, key + 1) == 0) {
                use = *c;
            }
        }
        if (use != NULL) {
            len += (size_t)sprintf(out + len, "%s\n", use);
        } else {
            memcpy(out + len, line, (size_t)(end - line) + 1);
            len += (size_t)(end - line) + 1;
        }
        line = end + 1;
    }
    out[len] = '\0';
    return out;
}

#define CHANGES(...) ((const char *const[]){ __VA_ARGS__, NULL })
#define NO_CHANGES ((const char *const[]){ NULL })

/* Runs l in a child; checks stdout, and stderr with '@' as err_path. */
static void expect(const char *name, const struct load *l, const char *out,
                   const char *err, const char *err_path)
{
    struct unit_child c;
    char *want_err = subst(err, err_path != NULL ? err_path : "@");
    int ok;

    unit_run(&c, child, (void *)l, 0);
    ok = c.status == 0 && strcmp(c.out, out) == 0
         && strcmp(c.err, want_err) == 0;
    if (!unit_check(&u, ok, "%s", name)) {
        unit_detail("exit status %d", c.status);
        if (strcmp(c.out, out) != 0) {
            unit_detail_string("stdout     ", c.out);
            unit_detail_string("want stdout", out);
        }
        unit_detail_string("stderr     ", c.err);
        unit_detail_string("want stderr", want_err);
    }
    free(want_err);
    unit_child_free(&c);
}

static void write_file(const char *path, const char *text, size_t len)
{
    FILE *f = fopen(path, "wb");

    if (f == NULL || fwrite(text, 1, len, f) != len || fclose(f) != 0) {
        perror(path);
        exit(2);
    }
}

static void make_dir(const char *path)
{
    if (mkdir(path, 0777) != 0 && errno != EEXIST) {
        perror(path);
        exit(2);
    }
}

/* Writes tmp, a slash and name into buf, and returns buf. */
static const char *at(char *buf, size_t size, const char *name)
{
    snprintf(buf, size, "%s/%s", tmp, name);
    return buf;
}

/*
 * Loads text as the file --config names, and checks that the config is
 * the defaults with changes, and that stderr is err, where '@' stands for
 * the file's path.
 */
static void expect_text(const char *name, const char *text,
                        const char *const *changes, const char *err)
{
    struct load l = { LOAD, NULL, NULL, NULL, NULL, 1 };
    char *out = with_changes(changes);

    write_file(case_file, text, strlen(text));
    l.file = case_file;
    l.home = tmp;
    expect(name, &l, out, err, case_file);
    free(out);
}

/* The warning an invalid value gives, for the value at line:column. */
#define BAD(pos, text) "marcii: warning: @:" pos ": " text "\n"

static void test_defaults(const char *golden)
{
    struct load l = { DEFAULTS, NULL, NULL, NULL, NULL, 1 };
    FILE *f;
    char *text;
    long size;
    int same;

    expect("OP-13, OP-85: the built-in defaults", &l, default_dump, "",
           NULL);
    expect_text("OP-13, OP-66: the default config.yaml sets exactly the "
                "built-in defaults, silently", defaults_config_text,
                NO_CHANGES, "");

    if (golden == NULL) {
        unit_skip(&u, "OP-66, OP-85: the default config.yaml is "
                  "tests/default-config.yaml", "no golden copy given");
        return;
    }
    f = fopen(golden, "rb");
    if (f == NULL || fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) < 0
        || fseek(f, 0, SEEK_SET) != 0) {
        perror(golden);
        exit(2);
    }
    text = malloc((size_t)size + 1);
    if (text == NULL
        || fread(text, 1, (size_t)size, f) != (size_t)size) {
        perror(golden);
        exit(2);
    }
    fclose(f);
    same = (size_t)size == defaults_config_length
           && memcmp(text, defaults_config_text, defaults_config_length) == 0;
    /*
     * OP-85: this source, not SPEC.md's example, decides the default file;
     * the golden copy makes every change to it show in review.
     */
    if (!unit_check(&u, same, "OP-66, OP-85: the default config.yaml is "
                    "%s, byte for byte (%zu bytes)", golden,
                    defaults_config_length)) {
        unit_detail("%s has %ld bytes", golden, size);
    }
    free(text);
}

static void test_overlay(void)
{
    struct load l = { LOAD, NULL, NULL, NULL, NULL, 2 };
    char *text;
    char *out;
    FILE *f;
    static const char invalid[] = "color: never\nwidth: [\n";

    expect_text("OP-13: a key missing from a valid file takes its built-in "
                "default", "color: never\n", CHANGES("color: never"), "");
    expect_text("OP-13: an empty config file sets nothing, silently", "",
                NO_CHANGES, "");
    expect_text("OP-13: a config file of only comments sets nothing, "
                "silently", "# nothing yet\n\n", NO_CHANGES, "");
    expect_text("OP-13: a config file that is a null document sets nothing",
                "---\n", NO_CHANGES, "");
    expect_text("OP-13: a config file that is not valid YAML gives one "
                "warning, and every key keeps its built-in default",
                invalid, NO_CHANGES,
                BAD("3:1", "did not find expected node content; "
                    "using the built-in defaults"));

    /* The file is only read. */
    f = fopen(case_file, "rb");
    text = calloc(1, 64);
    if (f == NULL || text == NULL) {
        abort();
    }
    unit_check(&u, fread(text, 1, 63, f) == sizeof invalid - 1
               && strcmp(text, invalid) == 0,
               "OP-13: an invalid config file is left as it was");
    fclose(f);
    free(text);

    expect_text("OP-13, OP-80: a repeated key makes the file invalid",
                "color: never\ncolor: always\n", NO_CHANGES,
                BAD("2:1", "duplicate key 'color' (first at line 1); "
                    "using the built-in defaults"));
    expect_text("OP-13, OP-80: a config file must be a mapping",
                "- color: never\n", NO_CHANGES,
                BAD("1:1", "a config file must be a mapping of keys to "
                    "values; using the built-in defaults"));
    expect_text("OP-13, OP-80: a config file of one scalar is invalid",
                "color\n", NO_CHANGES,
                BAD("1:1", "a config file must be a mapping of keys to "
                    "values; using the built-in defaults"));
    expect_text("OP-13: invalid UTF-8 makes the file invalid (OP-22)",
                "default_theme: caf\xC3\n", NO_CHANGES,
                BAD("1:19", "invalid trailing UTF-8 octet (byte 0x0A); "
                    "using the built-in defaults"));
    expect_text("OP-80: an unknown key warns and is ignored, and the other "
                "keys apply", "colour: never\nalign: hcenter\n",
                CHANGES("align: hcenter"),
                BAD("1:1", "unknown key 'colour'; ignored"));
    expect_text("OP-80: an unknown key inside a mapping warns with its full "
                "name", "spacing:\n  lines: 2\n  line: 0\n",
                CHANGES("spacing: { line: 0, paragraph: 3, wrapped: 1 }"),
                BAD("2:3", "unknown key 'spacing.lines'; ignored"));
    expect_text("OP-80: an unknown key is named in one line, cut short",
                "\"a\\nvery long key that goes on and on and on\": 1\n",
                NO_CHANGES,
                BAD("1:1", "unknown key 'a?very long key that goes on and "
                    "on a...'; ignored"));
    expect_text("OP-80: an invalid value warns and keeps its built-in "
                "default, and the other keys apply",
                "color: purple\nalign: trailing\n",
                CHANGES("align: trailing"),
                BAD("1:8", "'color' must be auto, always or never; "
                    "using the built-in default"));
    expect_text("OP-80: every problem in a file is reported, in order",
                "a: 1\ncolor: 2\nb: 3\n", NO_CHANGES,
                BAD("1:1", "unknown key 'a'; ignored")
                BAD("2:8", "'color' must be auto, always or never; using "
                    "the built-in default")
                BAD("3:1", "unknown key 'b'; ignored"));

    /* Each warning is printed once per run (diag). */
    write_file(case_file, "colour: never\n", 14);
    l.file = case_file;
    l.home = tmp;
    out = with_changes(NO_CHANGES);
    expect("OP-80: a config loaded twice in a run warns once", &l, out,
           BAD("1:1", "unknown key 'colour'; ignored"), case_file);
    free(out);
}

static void test_paths(void)
{
    expect_text("OP-06, OP-50: font_paths takes a list of folders, kept in "
                "order and as written",
                "font_paths:\n  - ~/fonts\n  - $HOME/more\n"
                "  - ${XDG_DATA_HOME}/figlet\n  - rel/fonts\n",
                CHANGES("font_paths: [~/fonts, $HOME/more, "
                        "${XDG_DATA_HOME}/figlet, rel/fonts]"),
                "");
    expect_text("OP-06: font_paths may be empty, leaving only the built-in "
                "font", "font_paths: []\n", CHANGES("font_paths: []"), "");
    expect_text("theme_paths takes a list of folders, as font_paths does",
                "theme_paths: [/usr/share/marcii, \"my themes\"]\n",
                CHANGES("theme_paths: [/usr/share/marcii, my themes]"), "");
    expect_text("OP-80: font_paths must be a list",
                "font_paths: ~/fonts\n", NO_CHANGES,
                BAD("1:13", "'font_paths' must be a list of folders; using "
                    "the built-in default"));
    expect_text("OP-80: an empty folder name makes font_paths invalid, "
                "named at the entry", "font_paths: [a, '']\n", NO_CHANGES,
                BAD("1:17", "'font_paths' must be a list of folders; using "
                    "the built-in default"));
    expect_text("OP-80: a null entry makes theme_paths invalid",
                "theme_paths:\n  - a\n  -\n", NO_CHANGES,
                BAD("3:4", "'theme_paths' must be a list of folders; using "
                    "the built-in default"));
    expect_text("OP-80: a list inside font_paths is invalid",
                "font_paths: [[a]]\n", NO_CHANGES,
                BAD("1:14", "'font_paths' must be a list of folders; using "
                    "the built-in default"));
}

static void test_theme_keys(void)
{
    static const char *const yes[] = {
        "yes", "Yes", "YES", "true", "True", "TRUE", "on", "On", "ON",
        "\"yes\""
    };
    static const char *const no[] = {
        "no", "No", "NO", "false", "False", "FALSE", "off", "Off", "OFF"
    };
    static const char *const neither[] = { "maybe", "1", "y", "yEs" };
    char text[64];
    char name[128];
    size_t i;

    expect_text("default_theme takes a theme name", "default_theme: dark\n",
                CHANGES("default_theme: dark"), "");
    expect_text("default_theme keeps a name YAML would read as a boolean",
                "default_theme: yes\n", CHANGES("default_theme: yes"), "");
    expect_text("OP-80: default_theme must be a name, not a list",
                "default_theme: [dark]\n", NO_CHANGES,
                BAD("1:16", "'default_theme' must be a theme name; using the "
                    "built-in default"));
    expect_text("OP-80: default_theme cannot be null",
                "default_theme:\n", NO_CHANGES,
                BAD("1:15", "'default_theme' must be a theme name; using the "
                    "built-in default"));

    for (i = 0; i < sizeof yes / sizeof yes[0]; i++) {
        snprintf(text, sizeof text, "ask_for_theme: %s\n", yes[i]);
        snprintf(name, sizeof name, "OP-13: ask_for_theme: %s is yes",
                 yes[i]);
        expect_text(name, text, CHANGES("ask_for_theme: yes"), "");
    }
    for (i = 0; i < sizeof no / sizeof no[0]; i++) {
        snprintf(text, sizeof text, "ask_for_theme: %s\n", no[i]);
        snprintf(name, sizeof name, "OP-13: ask_for_theme: %s is no", no[i]);
        expect_text(name, text, NO_CHANGES, "");
    }
    expect_text("OP-80: ask_for_theme with no value is neither yes nor no",
                "ask_for_theme:\n", NO_CHANGES,
                BAD("1:15", "'ask_for_theme' must be yes or no; using the "
                    "built-in default"));
    for (i = 0; i < sizeof neither / sizeof neither[0]; i++) {
        snprintf(text, sizeof text, "ask_for_theme: %s\n", neither[i]);
        snprintf(name, sizeof name,
                 "OP-80: ask_for_theme: '%s' is neither yes nor no",
                 neither[i]);
        expect_text(name, text, NO_CHANGES,
                    BAD("1:16", "'ask_for_theme' must be yes or no; using "
                        "the built-in default"));
    }
}

static void test_fonts(void)
{
    expect_text("OP-46, OP-48: default_font takes names and maps with a "
                "layout",
                "default_font:\n"
                "  - Big\n"
                "  - { name: Slant, layout: full }\n"
                "  - { name: Small, layout: kern }\n"
                "  - name: Mini\n"
                "    layout: smush\n"
                "  - { name: default, layout: default }\n"
                "  - { name: none }\n",
                CHANGES("default_font: [Big, { name: Slant, layout: full }, "
                        "{ name: Small, layout: kern }, "
                        "{ name: Mini, layout: smush }, "
                        "{ name: default, layout: default }, none]"),
                "");
    expect_text("OP-02, OP-46: a font name keeps its spaces and case",
                "default_font: [Slant Relief, 'big']\n",
                CHANGES("default_font: [Slant Relief, big]"), "");
    expect_text("OP-53: default_font may be empty",
                "default_font: []\n", CHANGES("default_font: []"), "");
    expect_text("OP-80: default_font must be a list",
                "default_font: Big\n", NO_CHANGES,
                BAD("1:15", "'default_font' must be a list of fonts, such as "
                    "[Big, Standard]; using the built-in default"));
    expect_text("OP-48, OP-80: an unknown layout makes default_font invalid",
                "default_font: [Big, { name: Slant, layout: tight }]\n",
                NO_CHANGES,
                BAD("1:44", "'default_font': 'tight' is not a layout: use "
                    "full, kern, smush or default; using the built-in "
                    "default"));
    expect_text("OP-48, OP-80: layouts are lower case",
                "default_font: [{ name: Big, layout: Full }]\n", NO_CHANGES,
                BAD("1:37", "'default_font': 'Full' is not a layout: use "
                    "full, kern, smush or default; using the built-in "
                    "default"));
    expect_text("OP-80: a font entry needs a name",
                "default_font: [{ layout: full }]\n", NO_CHANGES,
                BAD("1:16", "'default_font' entries must be a font name, or "
                    "{ name: <font>, layout: <layout> }; using the built-in "
                    "default"));
    expect_text("OP-80: a font entry has only a name and a layout",
                "default_font: [{ name: Big, colour: red }]\n", NO_CHANGES,
                BAD("1:29", "'default_font': a font entry has the keys name "
                    "and layout, not 'colour'; using the built-in default"));
    expect_text("OP-80: an empty font name is invalid",
                "default_font: [Big, \"\"]\n", NO_CHANGES,
                BAD("1:21", "'default_font' entries must be a font name, or "
                    "{ name: <font>, layout: <layout> }; using the built-in "
                    "default"));
}

static void test_numbers(void)
{
    static const char *const bad_counts[] = {
        "0", "-1", "1.5", "many", "0x10", "99999999999", "\"\""
    };
    char text[64];
    char name[128];
    size_t i;

    expect_text("OP-50: list_limit takes whole numbers, 1 or more",
                "list_limit: { fonts: 1, themes: 100 }\n",
                CHANGES("list_limit: { fonts: 1, themes: 100 }"), "");
    expect_text("OP-80: a list_limit with one key keeps the other's default",
                "list_limit:\n  themes: 5\n",
                CHANGES("list_limit: { fonts: 32, themes: 5 }"), "");
    expect_text("OP-80: a number may be quoted, and may start with + or 0",
                "list_limit: { fonts: \"10\", themes: +08 }\n",
                CHANGES("list_limit: { fonts: 10, themes: 8 }"), "");
    for (i = 0; i < sizeof bad_counts / sizeof bad_counts[0]; i++) {
        snprintf(text, sizeof text, "list_limit: { fonts: %s }\n",
                 bad_counts[i]);
        snprintf(name, sizeof name,
                 "OP-80: list_limit.fonts: %s is invalid", bad_counts[i]);
        expect_text(name, text, NO_CHANGES,
                    BAD("1:22", "'list_limit.fonts' must be a whole number, "
                        "1 or more; using the built-in default"));
    }
    expect_text("OP-17: indent takes spaces, 1 or more, and columns, 0 or "
                "more", "indent: { spaces: 4, columns: 0 }\n",
                CHANGES("indent: { spaces: 4, columns: 0 }"), "");
    expect_text("OP-17, OP-80: indent.spaces cannot be 0",
                "indent: { spaces: 0, columns: -1 }\n", NO_CHANGES,
                BAD("1:19", "'indent.spaces' must be a whole number, 1 or "
                    "more; using the built-in default")
                BAD("1:31", "'indent.columns' must be a whole number, 0 or "
                    "more; using the built-in default"));
    expect_text("OP-30: width takes a number for terminals, and none for "
                "other output", "width: { terminal: 100, other: none }\n",
                CHANGES("width: { terminal: 100, other: none }"), "");
    expect_text("OP-30: width takes auto for terminals, and a number for "
                "other output", "width:\n  terminal: auto\n  other: 64\n",
                CHANGES("width: { terminal: auto, other: 64 }"), "");
    expect_text("OP-30, OP-80: width.terminal takes auto, not none, and "
                "width.other none, not auto",
                "width: { terminal: none, other: auto }\n", NO_CHANGES,
                BAD("1:20", "'width.terminal' must be auto or a whole number, "
                    "1 or more; using the built-in default")
                BAD("1:33", "'width.other' must be none or a whole number, 1 "
                    "or more; using the built-in default"));
    expect_text("OP-30, OP-80: a width cannot be 0",
                "width: { other: 0 }\n", NO_CHANGES,
                BAD("1:17", "'width.other' must be none or a whole number, 1 "
                    "or more; using the built-in default"));
    expect_text("OP-59: spacing values may be negative",
                "spacing: { line: -1, paragraph: -9999, wrapped: 0 }\n",
                CHANGES("spacing: { line: -1, paragraph: -9999, "
                        "wrapped: 0 }"), "");
    expect_text("OP-80: spacing values must be whole numbers",
                "spacing: { line: 1.5 }\n", NO_CHANGES,
                BAD("1:18", "'spacing.line' must be a whole number; using "
                    "the built-in default"));
    expect_text("OP-80: a key that takes a mapping warns, and all its keys "
                "keep their defaults", "spacing: 4\n", NO_CHANGES,
                BAD("1:10", "'spacing' must be a mapping with the keys line, "
                    "paragraph and wrapped; using the built-in defaults"));
}

static void test_words(void)
{
    static const char *const aligns[] = {
        "leading", "trailing", "hcenter", "justify"
    };
    static const char *const bad_aligns[] = {
        "default", "center", "Leading", "left"
    };
    static const char *const colors[] = { "auto", "always", "never" };
    char text[64];
    char want[64];
    char name[128];
    size_t i;

    for (i = 0; i < sizeof aligns / sizeof aligns[0]; i++) {
        snprintf(text, sizeof text, "align: %s\n", aligns[i]);
        snprintf(want, sizeof want, "align: %s", aligns[i]);
        snprintf(name, sizeof name, "OP-27, OP-63: align takes %s",
                 aligns[i]);
        expect_text(name, text, CHANGES(want), "");
    }
    for (i = 0; i < sizeof bad_aligns / sizeof bad_aligns[0]; i++) {
        snprintf(text, sizeof text, "align: %s\n", bad_aligns[i]);
        snprintf(name, sizeof name, "OP-80: align does not take %s",
                 bad_aligns[i]);
        expect_text(name, text, NO_CHANGES,
                    BAD("1:8", "'align' must be leading, trailing, hcenter "
                        "or justify; using the built-in default"));
    }
    for (i = 0; i < sizeof colors / sizeof colors[0]; i++) {
        snprintf(text, sizeof text, "color: %s\n", colors[i]);
        snprintf(want, sizeof want, "color: %s", colors[i]);
        snprintf(name, sizeof name, "OP-32: color takes %s", colors[i]);
        expect_text(name, text, CHANGES(want), "");
    }
    expect_text("OP-32, OP-80: color does not take yes",
                "color: yes\n", NO_CHANGES,
                BAD("1:8", "'color' must be auto, always or never; using "
                    "the built-in default"));
    expect_text("OP-56: list_marker takes strings of any length",
                "list_marker: [\"-->\", \"\xE2\x80\xA2\", \"\"]\n",
                CHANGES("list_marker: [\"-->\", \"\xE2\x80\xA2\", \"\"]"), "");
    expect_text("OP-56, OP-80: list_marker must be a list",
                "list_marker: \"*\"\n", NO_CHANGES,
                BAD("1:14", "'list_marker' must be a list of markers, such "
                    "as [\"*\"]; using the built-in default"));
}

static void test_wrap(void)
{
    /* Each setting and what it gives, as -w would write it. */
    static const char *const good[][2] = {
        { "word", "word" },
        { "words", "word" },
        { "char", "char" },
        { "chars", "char" },
        { "character", "char" },
        { "characters", "char" },
        { "chop", "chop" },
        { "none", "none" },
        { "word,chop", "word,chop" },
        { "chop,word", "word,chop" },
        { "char,chop", "char,chop" },
        { "word,80", "word,80" },
        { "80,char,chop", "char,chop,80" },
        { "chop,80", "chop,80" },
        { "word,word", "word" },
        { "words,word", "word" },
        { "80,word,80", "word,80" },
        { "60", "word,60" }
    };
    static const char *const bad[] = {
        "word,char", "none,80", "none,chop", "none,word", "0", "-5", "+5",
        "80,60", "\"word, chop\"", "\"\"", "word,", "\",word\"", "Word",
        "[word, chop]", "sideways"
    };
    static const char *const ok_items[] = { "char", "chop", "120" };
    static const char *const bad_items[] = { "word", "char" };
    struct config_wrap w = { 0, 0 };
    char text[64];
    char want[64];
    char name[128];
    size_t i;

    for (i = 0; i < sizeof good / sizeof good[0]; i++) {
        snprintf(text, sizeof text, "wrap: %s\n", good[i][0]);
        snprintf(want, sizeof want, "wrap: %s", good[i][1]);
        snprintf(name, sizeof name, "OP-28%s: wrap: %s is %s",
                 strcmp(good[i][0], "60") == 0 ? ", OP-81" : "", good[i][0],
                 good[i][1]);
        expect_text(name, text, CHANGES(want), "");
    }
    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        snprintf(text, sizeof text, "wrap: %s\n", bad[i]);
        snprintf(name, sizeof name, "OP-29, OP-80: wrap: %s is invalid",
                 bad[i]);
        expect_text(name, text, NO_CHANGES,
                    BAD("1:7", "'wrap' must be a wrap mode as -w takes it, "
                        "such as word or word,chop,100; using the built-in "
                        "default"));
    }

    unit_check(&u, config_parse_wrap(ok_items, 3, &w)
               && w.modes == (CONFIG_WRAP_CHAR | CONFIG_WRAP_CHOP)
               && w.width == 120,
               "OP-28: config_parse_wrap takes -w's entries, already split");
    unit_check(&u, !config_parse_wrap(bad_items, 2, &w)
               && w.modes == (CONFIG_WRAP_CHAR | CONFIG_WRAP_CHOP)
               && w.width == 120,
               "OP-29: config_parse_wrap leaves its result alone for an "
               "invalid combination");
    unit_check(&u, !config_parse_wrap(ok_items, 0, &w),
               "OP-29: config_parse_wrap rejects an empty list");
    w.modes = 0;
    unit_check(&u, config_parse_wrap(ok_items + 2, 1, &w) && w.modes == 0
               && w.width == 120,
               "OP-81: config_parse_wrap gives no mode for a width alone");
}

static void test_layouts(void)
{
    static const char *const names[] = { "full", "kern", "smush",
                                         "default" };
    static const enum config_layout want[] = {
        CONFIG_LAYOUT_FULL, CONFIG_LAYOUT_KERN, CONFIG_LAYOUT_SMUSH,
        CONFIG_LAYOUT_DEFAULT
    };
    enum config_layout got = CONFIG_LAYOUT_UNSET;
    size_t i;
    int ok = 1;

    for (i = 0; i < 4; i++) {
        ok = ok && config_parse_layout(names[i], &got) && got == want[i];
    }
    unit_check(&u, ok, "OP-48: the layouts are full, kern, smush and "
               "default");
    unit_check(&u, !config_parse_layout("", &got)
               && !config_parse_layout("Full", &got)
               && !config_parse_layout("font", &got)
               && got == CONFIG_LAYOUT_DEFAULT,
               "OP-48: no other name is a layout, and none gives "
               "CONFIG_LAYOUT_UNSET");
}

static void test_location(void)
{
    struct load l = { LOAD, NULL, NULL, NULL, NULL, 1 };
    char home[300], home2[300], xdg[300], xdgdir[300], nope[300], sub[300];
    char path[400];
    char *never = with_changes(CHANGES("color: never"));
    char *always = with_changes(CHANGES("color: always"));

    at(home, sizeof home, "home");
    at(home2, sizeof home2, "home2");
    at(xdg, sizeof xdg, "xdg");
    at(xdgdir, sizeof xdgdir, "xdgdir");
    at(nope, sizeof nope, "nope.yaml");
    at(sub, sizeof sub, "sub");
    make_dir(home);
    make_dir(home2);
    snprintf(path, sizeof path, "%s/.config", home2);
    make_dir(path);
    snprintf(path, sizeof path, "%s/.config/marcii", home2);
    make_dir(path);
    snprintf(path, sizeof path, "%s/.config/marcii/config.yaml", home2);
    write_file(path, "color: never\n", 13);
    make_dir(xdg);
    snprintf(path, sizeof path, "%s/marcii", xdg);
    make_dir(path);
    snprintf(path, sizeof path, "%s/marcii/config.yaml", xdg);
    write_file(path, "color: always\n", 14);
    make_dir(xdgdir);
    snprintf(path, sizeof path, "%s/marcii", xdgdir);
    make_dir(path);
    snprintf(path, sizeof path, "%s/marcii/config.yaml", xdgdir);
    make_dir(path);
    make_dir(sub);
    snprintf(path, sizeof path, "%s/x.yaml", sub);
    write_file(path, "color: never\n", 13);

    l.home = home;
    expect("OP-13: with no config file at the default location, nothing is "
           "read, silently", &l, default_dump, "", NULL);
    l.home = home2;
    expect("OP-14: without XDG_CONFIG_HOME, the config is "
           "$HOME/.config/marcii/config.yaml", &l, never, "", NULL);
    l.xdg = xdg;
    expect("OP-14: with XDG_CONFIG_HOME set, the config is "
           "$XDG_CONFIG_HOME/marcii/config.yaml", &l, always, "", NULL);
    l.xdg = "";
    expect("OP-82: an empty XDG_CONFIG_HOME is ignored", &l, never, "",
           NULL);
    l.xdg = "xdg";
    l.cwd = tmp;
    expect("OP-82: a relative XDG_CONFIG_HOME is ignored", &l, never, "",
           NULL);
    l.xdg = NULL;
    l.home = NULL;
    expect("OP-82: with neither HOME nor XDG_CONFIG_HOME, no config is read, "
           "silently", &l, default_dump, "", NULL);
    l.home = "";
    expect("OP-82: an empty HOME is as no HOME", &l, default_dump, "", NULL);

    l.cwd = NULL;
    l.xdg = xdg;
    l.home = home2;
    write_file(case_file, "color: never\n", 13);
    l.file = case_file;
    expect("OP-14: --config reads the file it names, not the default one",
           &l, never, "", NULL);
    l.file = nope;
    expect("OP-83: a --config file that does not exist gives a warning, and "
           "the built-in defaults", &l, default_dump,
           "marcii: warning: cannot read config file @: No such file or "
           "directory; using the built-in defaults\n", nope);
    l.file = NULL;
    l.xdg = xdgdir;
    snprintf(path, sizeof path, "%s/marcii/config.yaml", xdgdir);
    expect("OP-13: a config file that is a folder gives a warning", &l,
           default_dump,
           "marcii: warning: cannot read config file @: Is a directory; "
           "using the built-in defaults\n", path);

    if (geteuid() == 0) {
        unit_skip(&u, "OP-13: a config file that cannot be read gives a "
                  "warning", "running as root, which reads any file");
    } else {
        write_file(case_file, "color: never\n", 13);
        chmod(case_file, 0);
        l.file = case_file;
        expect("OP-13: a config file that cannot be read gives a warning",
               &l, default_dump,
               "marcii: warning: cannot read config file @: Permission "
               "denied; using the built-in defaults\n", case_file);
        chmod(case_file, 0644);
    }
    free(never);
    free(always);
}

/* Which of the two search lists expect_dirs expects to be built in. */
#define NONE_BUILTIN 0
#define FONTS_BUILTIN 1
#define THEMES_BUILTIN 2
#define BOTH_BUILTIN 3

/*
 * The file and folders config_load gives, as FILE_DIR prints them: file,
 * dir, then the folders that font_paths and theme_paths start from, "-"
 * standing for "(none)", each marked when its list is the built-in one
 * (OP-86).
 */
static void expect_dirs(const char *name, const struct load *l,
                        const char *file, const char *dir,
                        const char *fonts, const char *themes, int builtin,
                        const char *err, const char *err_path)
{
    char want[2048];

    snprintf(want, sizeof want,
             "file: %s\ndir: %s\nfont_paths.dir: %s%s\n"
             "theme_paths.dir: %s%s\n",
             strcmp(file, "-") == 0 ? "(none)" : file,
             strcmp(dir, "-") == 0 ? "(none)" : dir,
             strcmp(fonts, "-") == 0 ? "(none)" : fonts,
             builtin & FONTS_BUILTIN ? " (built-in)" : "",
             strcmp(themes, "-") == 0 ? "(none)" : themes,
             builtin & THEMES_BUILTIN ? " (built-in)" : "");
    expect(name, l, want, err, err_path);
}

static void test_file_dir(void)
{
    struct load l = { FILE_DIR, NULL, NULL, NULL, NULL, 1 };
    char home2[300], home3[300], sub[300], xdg[300];
    char dir[400], xdir[400], dir3[400], tmpdef[400];
    char file[512], xfile[512];

    at(home2, sizeof home2, "home2");
    at(home3, sizeof home3, "home3");
    at(sub, sizeof sub, "sub");
    at(xdg, sizeof xdg, "xdg");
    snprintf(dir, sizeof dir, "%s/.config/marcii", home2);
    snprintf(file, sizeof file, "%s/config.yaml", dir);
    snprintf(xdir, sizeof xdir, "%s/marcii", xdg);
    snprintf(xfile, sizeof xfile, "%s/config.yaml", xdir);
    snprintf(tmpdef, sizeof tmpdef, "%s/.config/marcii", tmp);

    l.home = home2;
    expect_dirs("OP-54: the config remembers its file and folder, which "
                "relative paths start from; the lists it leaves out are the "
                "built-in ones (OP-86)", &l, file, dir, dir, dir, BOTH_BUILTIN,
                "", NULL);
    l.file = "sub/x.yaml";
    l.cwd = tmp;
    expect_dirs("OP-54: a relative --config file's folder is relative too",
                &l, "sub/x.yaml", "sub", dir, dir, BOTH_BUILTIN, "", NULL);
    l.file = "x.yaml";
    l.cwd = sub;
    expect_dirs("OP-54: a --config file in the current folder has the "
                "folder .", &l, "x.yaml", ".", dir, dir, BOTH_BUILTIN, "",
                NULL);
    l.cwd = NULL;

    /* OP-85: the built-in folders are in the default config folder. */
    write_file(case_file, "font_paths: [f]\n", 16);
    l.file = case_file;
    expect_dirs("OP-54, OP-85, OP-86: font_paths read from a file starts "
                "from the file's folder and is the user's, and the built-in "
                "theme_paths starts from the default config folder", &l,
                case_file, tmp, tmp, dir, THEMES_BUILTIN, "", NULL);
    write_file(case_file, "theme_paths: []\ncolor: never\n", 29);
    expect_dirs("OP-85: a --config file without font_paths keeps the "
                "built-in folders in the default config folder, not in the "
                "file's", &l, case_file, tmp, dir, tmp, FONTS_BUILTIN, "",
                NULL);
    write_file(case_file, "font_paths: f\n", 14);
    expect_dirs("OP-80, OP-85: an invalid font_paths keeps the built-in "
                "folders in the default config folder", &l, case_file, tmp,
                dir, dir, BOTH_BUILTIN,
                BAD("1:13", "'font_paths' must be a list of folders; using "
                    "the built-in default"), case_file);
    l.file = NULL;
    l.xdg = xdg;
    expect_dirs("OP-14, OP-85: with XDG_CONFIG_HOME set, the built-in "
                "folders are in $XDG_CONFIG_HOME/marcii", &l,
                xfile, xdir, xdir, xdir, BOTH_BUILTIN, "", NULL);
    l.xdg = NULL;

    /* The default config.yaml, where --init puts it. */
    make_dir(home3);
    snprintf(dir3, sizeof dir3, "%s/.config", home3);
    make_dir(dir3);
    snprintf(dir3, sizeof dir3, "%s/.config/marcii", home3);
    make_dir(dir3);
    snprintf(file, sizeof file, "%s/config.yaml", dir3);
    write_file(file, defaults_config_text, defaults_config_length);
    l.home = home3;
    expect_dirs("OP-85, OP-86: the default config.yaml in the default "
                "config folder names the built-in folders, as its own entries",
                &l, file, dir3, dir3, dir3, NONE_BUILTIN, "", NULL);

    l.home = tmp;
    expect_dirs("OP-13, OP-85: with no config file, there is no file or "
                "folder, and the built-in folders are in the default config "
                "folder", &l, "-", "-", tmpdef, tmpdef, BOTH_BUILTIN, "",
                NULL);
    write_file(case_file, "[", 1);
    l.file = case_file;
    expect_dirs("OP-13: with an invalid config file, there is no file or "
                "folder", &l, "-", "-", tmpdef, tmpdef, BOTH_BUILTIN,
                BAD("2:1", "did not find expected node content; using the "
                    "built-in defaults"), case_file);
    l.file = NULL;
    l.home = NULL;
    expect_dirs("OP-82, OP-85: with no config folder, the built-in folders "
                "have no folder to start from", &l, "-", "-", "-", "-",
                BOTH_BUILTIN, "", NULL);
}

static void expect_dir(const char *name, const char *xdg, const char *home,
                       const char *want)
{
    struct load l = { DEFAULT_DIR, NULL, NULL, NULL, NULL, 1 };
    char out[512];

    l.xdg = xdg;
    l.home = home;
    snprintf(out, sizeof out, "%s\n", want);
    expect(name, &l, out, "", NULL);
}

static void test_default_dir(void)
{
    expect_dir("OP-14: the default folder is $XDG_CONFIG_HOME/marcii",
               "/x/conf", "/home/u", "/x/conf/marcii");
    expect_dir("OP-14: otherwise it is $HOME/.config/marcii", NULL,
               "/home/u", "/home/u/.config/marcii");
    expect_dir("OP-14: slashes at the end of XDG_CONFIG_HOME are dropped",
               "/x/conf//", NULL, "/x/conf/marcii");
    expect_dir("OP-14: slashes at the end of HOME are dropped", NULL,
               "/home/u/", "/home/u/.config/marcii");
    expect_dir("OP-14: HOME may be the root folder", NULL, "/",
               "/.config/marcii");
    expect_dir("OP-82: an empty XDG_CONFIG_HOME is ignored", "", "/home/u",
               "/home/u/.config/marcii");
    expect_dir("OP-82: a relative XDG_CONFIG_HOME is ignored", "conf",
               "/home/u", "/home/u/.config/marcii");
    expect_dir("OP-82: with neither variable there is no default folder",
               "conf", NULL, "(none)");
}

static int remove_entry(const char *path, const struct stat *st, int flag,
                        struct FTW *ftw)
{
    (void)st;
    (void)flag;
    (void)ftw;
    return remove(path);
}

/*
 * Makes the temporary folder, tmp, in $TMPDIR or /tmp. mkdtemp is POSIX,
 * but macOS declares it only outside strict POSIX mode, so this tries
 * names made of the process ID and a counter: mkdir fails on a name that
 * is taken. Returns 1, or 0 after saying why.
 */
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
        w = snprintf(tmp, sizeof tmp, "%.*s/marcii-config.%ld.%u", (int)len,
                     base, (long)getpid(), n);
        if (w < 0 || (size_t)w >= sizeof tmp) {
            fprintf(stderr, "test_config: $TMPDIR is too long\n");
            return 0;
        }
        if (mkdir(tmp, 0700) == 0) {
            return 1;
        }
        if (errno != EEXIST) {
            break;
        }
    }
    perror(tmp);
    return 0;
}

int main(int argc, char **argv)
{
    int status;

    if (!make_tmp()) {
        return 2;
    }
    snprintf(case_file, sizeof case_file, "%s/case.yaml", tmp);

    unit_begin(&u, "config");
    test_defaults(argc > 1 ? argv[1] : NULL);
    test_overlay();
    test_paths();
    test_theme_keys();
    test_fonts();
    test_numbers();
    test_words();
    test_wrap();
    test_layouts();
    test_location();
    test_file_dir();
    test_default_dir();
    status = unit_end(&u);

    nftw(tmp, remove_entry, 16, FTW_DEPTH | FTW_PHYS);
    return status;
}
