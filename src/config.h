/*
 * config: the user's settings (SPEC.md § Configuration file; § Files and
 * directories; OP-13, OP-14, OP-66).
 *
 * config_load fills a struct config in two layers: the built-in defaults,
 * written in C in defaults.c, then the keys of config.yaml when one is
 * found. The file is $XDG_CONFIG_HOME/marcii/config.yaml, or
 * ~/.config/marcii/config.yaml, unless --config names another (OP-14).
 *
 * - A missing config file is silent: marcii simply uses the defaults
 *   (OP-13).
 * - A file that exists but cannot be read or parsed as YAML gives one
 *   warning, and the whole run uses the built-in defaults. The file is
 *   never changed.
 * - In a valid file, a missing key takes its built-in default. A key with
 *   an invalid value warns and takes its built-in default too, and an
 *   unknown key warns and is ignored (OP-80); every other key applies.
 *
 * config_init is --init (OP-66): it creates the config folder at the
 * default location, with the default config.yaml and the fonts/ and themes/
 * folders, and leaves alone anything that exists.
 */
#ifndef MARCII_CONFIG_H
#define MARCII_CONFIG_H

#include <stddef.h>

#include "arena.h"

/* A list of strings, such as list_marker. */
struct config_list {
    const char *const *items;
    size_t count;
};

/*
 * A list of folders to search, font_paths or theme_paths (OP-06, OP-50).
 * The entries are kept as written: ~ and $VAR are expanded where they are
 * used (OP-54). A relative entry starts from dir: the config file's folder
 * for a list read from that file (OP-54), or the default config folder for
 * the built-in default (OP-85). dir is NULL for the built-in default when
 * there is no default config folder (OP-82); its relative entries then
 * name no folder.
 *
 * builtin is 1 for the built-in default, and 0 for a list read from a
 * file. OP-86: a folder of the built-in list that does not exist is
 * skipped silently, while one the user named warns when it is missing.
 */
struct config_paths {
    struct config_list list;
    const char *dir;
    int builtin;
};

/*
 * Layout values (OP-48). CONFIG_LAYOUT_UNSET, an entry with no layout, is
 * kept apart from an explicit "layout: default", so that the style module
 * can tell them apart when it follows "default" down the layers (OP-49),
 * as -f's entries do in args.h.
 */
enum config_layout {
    CONFIG_LAYOUT_UNSET = 0, /* no layout given */
    CONFIG_LAYOUT_FULL,      /* glyphs side by side */
    CONFIG_LAYOUT_KERN,      /* pushed together until they touch */
    CONFIG_LAYOUT_SMUSH,     /* touching edges merge by the font's rules */
    CONFIG_LAYOUT_DEFAULT    /* the font's own setting, given explicitly */
};

/*
 * One entry of a font list: a name, and the layout it gives that font in
 * that use (OP-46, OP-47, OP-49). The names default and none are kept as
 * written; their meanings belong to the modules that use the list.
 */
struct config_font {
    const char *name;
    enum config_layout layout;
};

struct config_font_list {
    const struct config_font *items;
    size_t count;
};

/* The alignment at the start of each input file (OP-27, OP-63). */
enum config_align {
    CONFIG_ALIGN_LEADING,
    CONFIG_ALIGN_TRAILING,
    CONFIG_ALIGN_HCENTER,
    CONFIG_ALIGN_JUSTIFY
};

/* Wrap modes, as bits (§ Wrapping). */
enum {
    CONFIG_WRAP_WORD = 1, /* break between words */
    CONFIG_WRAP_CHAR = 2, /* break between characters */
    CONFIG_WRAP_CHOP = 4, /* truncate each rendered line at the width */
    CONFIG_WRAP_NONE = 8  /* no wrapping */
};

/*
 * A wrap setting (§ Wrapping, OP-28, OP-29). modes is one of WORD, CHAR,
 * CHOP or NONE, or WORD or CHAR together with CHOP, which truncates where
 * the wrap would break. width, when not 0, replaces the terminal width.
 * modes is 0 when only a width was given (OP-81).
 */
struct config_wrap {
    unsigned modes;
    int width;
};

/* width.terminal: the current terminal's width (OP-30). */
#define CONFIG_WIDTH_AUTO 0
/* width.other: no limit (OP-30). */
#define CONFIG_WIDTH_UNLIMITED 0

enum config_color {
    CONFIG_COLOR_AUTO,
    CONFIG_COLOR_ALWAYS,
    CONFIG_COLOR_NEVER
};

/*
 * Every config key, built-in defaults filled in (§ Architecture, key data
 * structures). The members follow the keys of the default config.yaml.
 */
struct config {
    struct config_paths font_paths;
    struct config_paths theme_paths;
    const char *default_theme;      /* a theme name, or none */
    int ask_for_theme;              /* 1 for yes */
    struct config_font_list default_font;
    struct {
        int fonts;                  /* 1 or more */
        int themes;
    } list_limit;
    struct {
        int spaces;                 /* source spaces per level: 1 or more */
        int columns;                /* rendered columns per level: 0 or
                                       more */
    } indent;
    struct config_list list_marker;
    enum config_align align;
    struct config_wrap wrap;        /* modes is never 0 here */
    struct {
        int terminal;               /* CONFIG_WIDTH_AUTO, or 1 or more */
        int other;                  /* CONFIG_WIDTH_UNLIMITED, or 1 or
                                       more */
    } width;
    struct {
        int line;                   /* may be negative (OP-59) */
        int paragraph;
        int wrapped;
    } spacing;
    enum config_color color;

    const char *file;   /* the config file whose keys were applied, or NULL
                           when the built-in defaults were used */
    const char *dir;    /* that file's folder, or NULL */
    struct arena arena; /* holds every string and list read from the file,
                           and the default config folder */
};

/*
 * Fills *cfg with the built-in defaults, then applies the config file:
 * file when it is not NULL (--config), otherwise config.yaml in the default
 * folder. Problems with the file are warnings; this never fails. Free
 * *cfg with config_free.
 */
void config_load(struct config *cfg, const char *file);

void config_free(struct config *cfg);

/*
 * --init (OP-66): creates the default config folder, then config.yaml with
 * the default text, then the fonts and themes folders, along with any
 * missing folders above it. Each one it creates, or finds already there,
 * gives one line on stderr. The default location is used even when
 * --config names another file. Returns 1, or 0 after an error, which is
 * reported (exit code 1) and stops the rest.
 */
int config_init(void);

/*
 * The default config folder, in a: $XDG_CONFIG_HOME/marcii when that
 * variable holds an absolute path, otherwise $HOME/.config/marcii (OP-14,
 * OP-82). NULL when neither variable gives one.
 */
char *config_default_dir(struct arena *a);

/*
 * Parses a wrap setting given as a list of entries, already split at
 * commas: modes (with their aliases), and at most one width, a positive
 * whole number (§ Wrapping, OP-28, OP-29, OP-34). A repeated entry is
 * ignored. Returns 1 and fills *out for a valid combination, or 0, leaving
 * *out alone. The config's wrap key and -w both use it.
 */
int config_parse_wrap(const char *const *items, size_t count,
                      struct config_wrap *out);

/*
 * Parses a layout name, full, kern, smush or default (OP-48). Returns 1
 * and sets *out, never to CONFIG_LAYOUT_UNSET, or 0.
 */
int config_parse_layout(const char *s, enum config_layout *out);

/*
 * Parses a whole number as config.yaml writes one (OP-80): decimal digits,
 * with an optional sign, from min to INT_MAX. Returns 1 and sets *out, or
 * 0. Theme files read their numbers the same way (theme.c, OP-131).
 */
int config_parse_number(const char *s, int min, int *out);

#endif
