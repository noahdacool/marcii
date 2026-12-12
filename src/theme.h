/*
 * theme: finding, reading and choosing themes (SPEC.md § Themes;
 * § Rendering and layout, theme resolution; § Architecture, Theme; OP-07
 * to OP-12, OP-39, OP-42, OP-52, OP-57, OP-58, OP-130 to OP-133).
 *
 * A theme is a YAML file, NAME.yaml, that maps Markdown elements to fonts
 * and colors (OP-07, OP-52). This module does three things:
 *
 * - The theme index (theme_index_open). The config's theme_paths are
 *   searched as font_paths are: in order, the first folder that holds a
 *   name winning, with ~ and $VAR expanded and relative entries starting
 *   from the config file's folder (OP-50, OP-54, OP-85, OP-86, OP-122).
 *   OP-132: a theme's name is its file name without .yaml, the extension in
 *   any case, and names match case-insensitively, as font names do
 *   (OP-02, OP-121). Only names are read then.
 *
 * - Reading a theme (theme_load, theme_parse) into a style table: one
 *   style per key, such as h1 or h1.bold, plus the list-marker levels, the
 *   rule and the spacing (§ Architecture, key data structures). OP-130: a
 *   theme that cannot be parsed is invalid, and skipped with a warning, as
 *   a config file is (OP-80); in a theme that parses, a key with an invalid
 *   value, or an unknown key, warns and is ignored, and the rest applies.
 *   OP-131 lists the values each key accepts.
 *
 * - Choosing the run's theme (theme_resolve) from -t's list, -a, or the
 *   config, with the special values ask, default and none (Settled; OP-12,
 *   OP-42, OP-133).
 *
 * Which style a run takes, and what its fonts are, is style.c's business:
 * this module keeps font lists as written, default and none included.
 * Every warning goes through diag (OP-43, OP-73).
 */
#ifndef MARCII_THEME_H
#define MARCII_THEME_H

#include <stddef.h>
#include <stdint.h>

#include "arena.h"
#include "config.h"

/*
 * The blocks a style key can name (OP-08, OP-58). THEME_DEFAULT is no
 * block of a document: it stands for the default style, which text takes
 * when the theme defines neither its key nor its block's (OP-134). An
 * inline kind written alone, as bold, is the paragraph's (OP-138).
 */
enum theme_block {
    THEME_DEFAULT = 0,
    THEME_H1,
    THEME_H2,
    THEME_H3,
    THEME_H4,
    THEME_H5,
    THEME_H6,
    THEME_PARAGRAPH,
    THEME_LIST,       /* list item text, every list type and level (OP-58) */
    THEME_CODE_BLOCK,
    THEME_BLOCK_COUNT
};

/*
 * The inline kinds a style key can name, after at most one block (OP-58):
 * h1.bold is (THEME_H1, THEME_BOLD), and h1 itself (THEME_H1, THEME_PLAIN).
 * Bold and italic together are always bold_italic.
 */
enum theme_inline {
    THEME_PLAIN = 0,
    THEME_ITALIC,
    THEME_BOLD,
    THEME_BOLD_ITALIC,
    THEME_CODE,
    THEME_INLINE_COUNT
};

/* A color (OP-10, OP-131). */
enum theme_color_kind {
    THEME_COLOR_UNSET = 0, /* not given */
    THEME_COLOR_NAMED,     /* one of the 16 ANSI colors: value 0 to 7 for
                              black, red, green, yellow, blue, magenta, cyan
                              and white, 8 to 15 for their bright_ forms */
    THEME_COLOR_INDEX,     /* one of the 256 colors: value 0 to 255 */
    THEME_COLOR_RGB        /* 24-bit: value 0xRRGGBB */
};

struct theme_color {
    enum theme_color_kind kind;
    uint32_t value;
};

/* Text attributes (OP-10, OP-131), as bits. */
#define THEME_ATTR_BOLD 1u
#define THEME_ATTR_DIM 2u
#define THEME_ATTR_ITALIC 4u
#define THEME_ATTR_UNDERLINE 8u
#define THEME_ATTR_REVERSE 16u

/*
 * One style, as the theme writes it. A field that is not given, or whose
 * value is invalid (OP-130), keeps its zero value.
 */
struct theme_style {
    int defined;                   /* the theme gives this key, as a
                                      mapping: a lookup stops here (OP-09) */
    int has_fonts;                 /* fonts is given */
    struct config_font_list fonts; /* as written; the special names default
                                      and none are kept (OP-49, OP-135) */
    struct theme_color color;      /* the foreground */
    struct theme_color background;
    unsigned attributes;           /* THEME_ATTR_* bits */
    int pad_above;                 /* blank lines; may be negative (OP-59) */
    int pad_below;
};

/* One list_marker entry: the style of one nesting level (OP-21, OP-58). */
struct theme_marker {
    struct theme_style style;
    int has_marker;
    struct config_list marker; /* the marker strings, in fallback order
                                  (OP-56); the empty string is allowed */
};

/* The horizontal rule (OP-19). */
struct theme_rule {
    struct theme_style style;    /* fonts is never given: a rule is printed
                                    as characters */
    int has_pattern;
    struct config_list pattern;  /* as written: one or more strings, empty
                                    ones included */
    int length;                  /* printed characters, 1 or more; 0 when
                                    not given */
    int repeat;                  /* 1 or more; 0 when not given */
};

/* The theme's spacing, which overrides the config's (OP-20, OP-26). */
struct theme_spacing {
    int has_line;
    int has_paragraph;
    int has_wrapped;
    int line;
    int paragraph;
    int wrapped;
};

/* A theme (§ Architecture, key data structures). */
struct theme {
    const char *name;        /* as the index names it, or "none" */
    const char *path;        /* the file, or NULL for theme none */
    const char *description; /* for -l (OP-39); NULL when not given */

    /* The default key: the theme's default font list, one layer of the
       default font (OP-49); count 0 when not given. */
    struct config_font_list default_fonts;

    /* Styles by key: styles[THEME_H1][THEME_BOLD] is h1.bold, and
       styles[THEME_PARAGRAPH][THEME_BOLD] is paragraph.bold, which bold
       and default.bold also name (OP-09, OP-138). styles[THEME_DEFAULT][i],
       for every i, and styles[THEME_CODE_BLOCK][i], for i other than
       THEME_PLAIN, are never defined (OP-131, OP-138). */
    struct theme_style styles[THEME_BLOCK_COUNT][THEME_INLINE_COUNT];

    /* list_marker: one entry per nesting level (OP-58). */
    const struct theme_marker *markers;
    size_t marker_count;

    struct theme_rule rule;       /* hr */
    struct theme_spacing spacing;

    struct arena arena;           /* holds the theme and everything in it */
};

/*
 * Reads the theme file at path; name is the theme's name. Returns NULL,
 * after a warning that names path, when the file cannot be read or is not
 * a valid theme (OP-12, OP-130). Mistakes in a valid theme give warnings and
 * are ignored. Free the theme with theme_free.
 */
struct theme *theme_load(const char *path, const char *name);

/*
 * Reads a theme from the len bytes at text, as theme_load reads a file;
 * origin names it in warnings, as a file name does.
 */
struct theme *theme_parse(const char *text, size_t len, const char *name,
                          const char *origin);

/* Frees t and everything in it. t may be NULL or theme_none(). */
void theme_free(struct theme *t);

/*
 * Theme none (Settled): it defines nothing, so all text uses the default
 * font. Markdown syntax characters are still hidden.
 */
const struct theme *theme_none(void);

/*
 * The name of the style key at (b, i), such as "h1.bold", "bold" or
 * "h1"; "default" for (THEME_DEFAULT, THEME_PLAIN). Static storage.
 */
const char *theme_key_name(enum theme_block b, enum theme_inline i);

/* ------------------------------------------------------------------ */
/* The theme index.                                                     */

/*
 * One theme file of the index. name and path are read-only for users of
 * the module; the other members are the index's own.
 */
struct theme_entry {
    const char *name;    /* the file name without its extension (OP-132) */
    const char *path;    /* the file */

    const char *key;     /* name, as names are matched (OP-132) */
    const char *clash;   /* the warning printed the first time the theme is
                            used, or NULL (OP-132) */
    int state;           /* whether the file has been read, and how */
    struct theme *theme; /* the theme, once read; NULL if it is invalid */
};

/*
 * The index: entries sorted by name, case-insensitively, as -l and the
 * prompt list themes and number them (OP-42); no two entries match the
 * same name.
 */
struct theme_index {
    struct theme_entry *entries;
    size_t count;
    struct arena arena; /* holds the names, paths and keys */
};

/*
 * Indexes the theme files of the folders paths lists, the config's
 * theme_paths, or of none when paths is NULL. Prints a warning for each
 * folder that is skipped (OP-54, OP-86, OP-122). Free the index with
 * theme_index_free.
 */
void theme_index_open(struct theme_index *idx,
                      const struct config_paths *paths);

/*
 * The entry that name matches (OP-132), or NULL. Reads no theme file and
 * prints nothing. The special values ask, default and none are names here
 * like any other.
 */
const struct theme_entry *theme_index_lookup(const struct theme_index *idx,
                                             const char *name);

/*
 * The theme of entry e, one of idx's entries, read from its file the first
 * time it is asked for and kept for the run. Returns NULL, after a warning,
 * when the file cannot be read or is not a valid theme (OP-12, OP-130); a
 * theme that failed once is not read again.
 */
const struct theme *theme_index_load(struct theme_index *idx,
                                     const struct theme_entry *e);

/* Frees the index and every theme read through it. */
void theme_index_free(struct theme_index *idx);

/* ------------------------------------------------------------------ */
/* Choosing the run's theme.                                            */

/*
 * Asks the user to choose a theme (Settled: ask; OP-42), as prompt.c does:
 * a numbered list of idx's entries, in their order. It may read the themes
 * it lists, for their descriptions. Returns the entry chosen, or NULL when
 * none was chosen, after a warning that says why (OP-161).
 */
typedef const struct theme_entry *(*theme_ask_fn)(void *ctx,
                                                  struct theme_index *idx);

/*
 * Chooses the run's theme (§ Rendering and layout, theme resolution;
 * OP-12, OP-42, OP-133). names is -t's list, with "ask" appended for -a,
 * as args gives it; with count 0, neither was given, and the config
 * decides: ask when ask_for_theme is yes, otherwise default_theme.
 *
 * The first entry that gives a usable theme wins:
 *
 * - none is theme none (theme_none);
 * - ask calls ask, and uses the theme chosen; with ask NULL there is no
 *   terminal, so ask is skipped with a warning (OP-42), and when ask
 *   returns NULL, no theme was chosen and ask has said why (OP-161);
 * - default is the config's default_theme, in which none and ask mean the
 *   same as here, and default means theme none, the theme one layer down
 *   (OP-133);
 * - any other value is a theme name; a theme that is missing or invalid is
 *   skipped with a warning that says which (OP-12).
 *
 * When no entry gives one, the run uses theme none, with a warning
 * (OP-133). Returns a theme that idx owns, or theme_none().
 */
const struct theme *theme_resolve(struct theme_index *idx,
                                  const char *const *names, size_t count,
                                  const struct config *cfg, theme_ask_fn ask,
                                  void *ask_ctx);

#endif
