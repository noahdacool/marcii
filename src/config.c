/*
 * config: the user's settings. See config.h.
 */
#include "config.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include "defaults.h"
#include "diag.h"
#include "yamltree.h"

/* What a warning about one key says the run does instead. */
#define USE_DEFAULT "using the built-in default"
#define USE_DEFAULTS "using the built-in defaults"

/* base, a slash and name, in a. Slashes at the end of base are dropped. */
static char *join(struct arena *a, const char *base, const char *name)
{
    size_t n = strlen(base);
    size_t m = strlen(name);
    char *s;

    while (n > 0 && base[n - 1] == '/') {
        n--;
    }
    s = arena_alloc(a, n + m + 2);
    memcpy(s, base, n);
    s[n] = '/';
    memcpy(s + n + 1, name, m + 1);
    return s;
}

/* The folder that holds the file at path, in a. */
static char *folder_of(struct arena *a, const char *path)
{
    const char *slash = strrchr(path, '/');
    size_t n;

    if (slash == NULL) {
        return arena_strdup(a, ".");
    }
    n = (size_t)(slash - path);
    while (n > 0 && path[n - 1] == '/') {
        n--;
    }
    return n == 0 ? arena_strdup(a, "/") : arena_strndup(a, path, n);
}

char *config_default_dir(struct arena *a)
{
    const char *xdg = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");

    /*
     * OP-14. OP-82: as the XDG Base Directory Specification says, an
     * XDG_CONFIG_HOME that is empty or not an absolute path is ignored.
     */
    if (xdg != NULL && xdg[0] == '/') {
        return join(a, xdg, "marcii");
    }
    if (home != NULL && home[0] != '\0') {
        return join(a, home, ".config/marcii");
    }
    return NULL;
}

/*
 * Reads the whole file at path into a buffer from malloc, of *len bytes.
 * Returns NULL, with errno set, when it cannot.
 */
static char *read_file(const char *path, size_t *len)
{
    struct stat st;
    char *buf = NULL;
    size_t cap = 0;
    size_t n = 0;
    int fd = open(path, O_RDONLY);
    int e;

    if (fd < 0) {
        return NULL;
    }
    if (fstat(fd, &st) != 0) {
        goto fail;
    }
    if (S_ISDIR(st.st_mode)) {
        errno = EISDIR;
        goto fail;
    }
    for (;;) {
        ssize_t r;

        if (cap - n < 4096) {
            char *p;

            if (cap > SIZE_MAX / 2 - 8192) {
                diag_out_of_memory();
            }
            cap = cap * 2 + 8192;
            p = realloc(buf, cap);
            if (p == NULL) {
                diag_out_of_memory();
            }
            buf = p;
        }
        r = read(fd, buf + n, cap - n);
        if (r < 0) {
            if (errno == EINTR) {
                continue;
            }
            goto fail;
        }
        if (r == 0) {
            break;
        }
        n += (size_t)r;
    }
    close(fd);
    *len = n;
    return buf;

fail:
    e = errno;
    free(buf);
    close(fd);
    errno = e;
    return NULL;
}

/* The file being read, for messages. */
struct reader {
    struct config *cfg;
    const char *file;
};

/*
 * Warns about the node n of the file: "<file>:<line>:<column>: <text>",
 * the form editors and compilers use.
 */
static void warn_at(const struct reader *r, const struct yamltree_node *n,
                    const char *fmt, ...) DIAG_PRINTF(3, 4);

static void warn_at(const struct reader *r, const struct yamltree_node *n,
                    const char *fmt, ...)
{
    va_list ap;
    va_list probe;
    char *text;
    int len;

    va_start(ap, fmt);
    va_copy(probe, ap);
    len = vsnprintf(NULL, 0, fmt, probe);
    va_end(probe);
    if (len < 0) {
        va_end(ap);
        diag_warn("%s:%zu:%zu: %s", r->file, n->line, n->column, fmt);
        return;
    }
    text = malloc((size_t)len + 1);
    if (text == NULL) {
        diag_out_of_memory();
    }
    vsnprintf(text, (size_t)len + 1, fmt, ap);
    va_end(ap);
    diag_warn("%s:%zu:%zu: %s", r->file, n->line, n->column, text);
    free(text);
}

/* 1 when n is a string: a scalar that is not null and holds no NUL byte. */
static int is_string(const struct yamltree_node *n)
{
    return n->kind == YAMLTREE_SCALAR && !yamltree_is_null(n)
           && strlen(n->text) == n->length;
}

/* The index of n's text in words, which ends with NULL, or -1. */
static int word_index(const struct yamltree_node *n, const char *const *words)
{
    int i;

    if (!is_string(n)) {
        return -1;
    }
    for (i = 0; words[i] != NULL; i++) {
        if (strcmp(n->text, words[i]) == 0) {
            return i;
        }
    }
    return -1;
}

/*
 * A whole number written in decimal, as YAML's core schema writes integers
 * ([-+]?[0-9]+), from min to INT_MAX. Returns 1 and sets *out, or 0.
 */
static int whole_number(const char *s, int min, int *out)
{
    const char *p = s;
    char *end;
    long v;

    if (*p == '-' || *p == '+') {
        p++;
    }
    if (*p < '0' || *p > '9') {
        return 0;
    }
    for (; *p != '\0'; p++) {
        if (*p < '0' || *p > '9') {
            return 0;
        }
    }
    errno = 0;
    v = strtol(s, &end, 10);
    if (errno == ERANGE || v < min || v > INT_MAX) {
        return 0;
    }
    *out = (int)v;
    return 1;
}

int config_parse_number(const char *s, int min, int *out)
{
    return whole_number(s, min, out);
}

/* The kinds of value a key takes. */
enum type {
    T_PATHS,   /* a list of folders: strings, not empty */
    T_MARKERS, /* a list of strings */
    T_NAME,    /* a string, not empty */
    T_BOOL,    /* yes or no */
    T_FONTS,   /* a font list (OP-46) */
    T_COUNT,   /* a whole number, min or more */
    T_INT,     /* a whole number */
    T_WIDTH,   /* the word in word, or a whole number, 1 or more */
    T_ALIGN,
    T_WRAP,
    T_COLOR,
    T_MAP      /* a mapping of the keys in keys */
};

struct key {
    const char *name;
    enum type type;
    size_t offset;          /* the member of struct config it sets */
    int min;                /* T_COUNT: the smallest value allowed */
    const char *word;       /* T_WIDTH: the word for 0; T_MAP: its keys,
                               for messages */
    const struct key *keys; /* T_MAP: its keys, ending with a NULL name */
};

#define AT(member) offsetof(struct config, member)

static const struct key list_limit_keys[] = {
    { .name = "fonts", .type = T_COUNT, .offset = AT(list_limit.fonts),
      .min = 1 },
    { .name = "themes", .type = T_COUNT, .offset = AT(list_limit.themes),
      .min = 1 },
    { .name = NULL }
};

static const struct key indent_keys[] = {
    { .name = "spaces", .type = T_COUNT, .offset = AT(indent.spaces),
      .min = 1 },
    { .name = "columns", .type = T_COUNT, .offset = AT(indent.columns),
      .min = 0 },
    { .name = NULL }
};

static const struct key width_keys[] = {
    { .name = "terminal", .type = T_WIDTH, .offset = AT(width.terminal),
      .word = "auto" },
    { .name = "other", .type = T_WIDTH, .offset = AT(width.other),
      .word = "none" },
    { .name = NULL }
};

static const struct key spacing_keys[] = {
    { .name = "line", .type = T_INT, .offset = AT(spacing.line) },
    { .name = "paragraph", .type = T_INT, .offset = AT(spacing.paragraph) },
    { .name = "wrapped", .type = T_INT, .offset = AT(spacing.wrapped) },
    { .name = NULL }
};

/* The keys of the config file (SPEC.md § Configuration file). */
static const struct key config_keys[] = {
    { .name = "font_paths", .type = T_PATHS, .offset = AT(font_paths) },
    { .name = "theme_paths", .type = T_PATHS, .offset = AT(theme_paths) },
    { .name = "default_theme", .type = T_NAME,
      .offset = AT(default_theme) },
    { .name = "ask_for_theme", .type = T_BOOL,
      .offset = AT(ask_for_theme) },
    { .name = "default_font", .type = T_FONTS,
      .offset = AT(default_font) },
    { .name = "list_limit", .type = T_MAP, .word = "fonts and themes",
      .keys = list_limit_keys },
    { .name = "indent", .type = T_MAP, .word = "spaces and columns",
      .keys = indent_keys },
    { .name = "list_marker", .type = T_MARKERS,
      .offset = AT(list_marker) },
    { .name = "align", .type = T_ALIGN, .offset = AT(align) },
    { .name = "wrap", .type = T_WRAP, .offset = AT(wrap) },
    { .name = "width", .type = T_MAP, .word = "terminal and other",
      .keys = width_keys },
    { .name = "spacing", .type = T_MAP,
      .word = "line, paragraph and wrapped", .keys = spacing_keys },
    { .name = "color", .type = T_COLOR, .offset = AT(color) },
    { .name = NULL }
};

/* The member at offset in cfg. */
static void *member(struct config *cfg, size_t offset)
{
    return (char *)cfg + offset;
}

/*
 * YAML 1.1's booleans, which the default config's "no" is, in the forms
 * PyYAML accepts.
 */
static const char *const yes_words[] = {
    "yes", "Yes", "YES", "true", "True", "TRUE", "on", "On", "ON", NULL
};
static const char *const no_words[] = {
    "no", "No", "NO", "false", "False", "FALSE", "off", "Off", "OFF", NULL
};

/* In the order of enum config_align, enum config_color and enum
   config_layout. */
static const char *const align_words[] = {
    "leading", "trailing", "hcenter", "justify", NULL
};
static const char *const color_words[] = { "auto", "always", "never", NULL };
static const char *const layout_words[] = {
    "", "full", "kern", "smush", "default", NULL
};

int config_parse_layout(const char *s, enum config_layout *out)
{
    int i;

    /* Index 0 stands for CONFIG_LAYOUT_UNSET, which no name gives. */
    for (i = 1; layout_words[i] != NULL; i++) {
        if (strcmp(s, layout_words[i]) == 0) {
            *out = (enum config_layout)i;
            return 1;
        }
    }
    return 0;
}

/*
 * Reads a list of strings into *out. Returns 0, with *bad set to the node
 * at fault, unless v is a sequence of strings, and of non-empty strings
 * when empty_ok is 0.
 */
static int read_strings(struct reader *r, const struct yamltree_node *v,
                        int empty_ok, struct config_list *out,
                        const struct yamltree_node **bad)
{
    const char **items;
    size_t i;

    if (v->kind != YAMLTREE_SEQUENCE) {
        *bad = v;
        return 0;
    }
    items = arena_calloc(&r->cfg->arena, v->count, sizeof *items);
    for (i = 0; i < v->count; i++) {
        const struct yamltree_node *item = v->items[i];

        if (!is_string(item) || (!empty_ok && item->length == 0)) {
            *bad = item;
            return 0;
        }
        items[i] = item->text;
    }
    out->items = items;
    out->count = v->count;
    return 1;
}

/*
 * Reads a font list (OP-46): each entry is a font name, or a mapping with a
 * name and an optional layout. Warns and returns 0 when it is not one.
 */
static int read_fonts(struct reader *r, const char *name,
                      const struct yamltree_node *v,
                      struct config_font_list *out)
{
    struct config_font *items;
    size_t i;
    size_t j;

    if (v->kind != YAMLTREE_SEQUENCE) {
        warn_at(r, v, "'%s' must be a list of fonts, such as [Big, Standard]; "
                USE_DEFAULT, name);
        return 0;
    }
    items = arena_calloc(&r->cfg->arena, v->count, sizeof *items);
    for (i = 0; i < v->count; i++) {
        const struct yamltree_node *e = v->items[i];
        const struct yamltree_node *font = e;
        const struct yamltree_node *layout = NULL;

        items[i].layout = CONFIG_LAYOUT_UNSET;
        if (e->kind == YAMLTREE_MAPPING) {
            font = NULL;
            for (j = 0; j < e->count; j++) {
                const struct yamltree_pair *p = &e->pairs[j];

                if (yamltree_is(p->key, "name")) {
                    font = p->value;
                } else if (yamltree_is(p->key, "layout")) {
                    layout = p->value;
                } else {
                    warn_at(r, p->key, "'%s': a font entry has the keys name "
                            "and layout, not '%s'; " USE_DEFAULT, name,
                            yamltree_excerpt(&r->cfg->arena, p->key));
                    return 0;
                }
            }
        }
        if (font == NULL || !is_string(font) || font->length == 0) {
            warn_at(r, font != NULL ? font : e,
                    "'%s' entries must be a font name, or "
                    "{ name: <font>, layout: <layout> }; " USE_DEFAULT,
                    name);
            return 0;
        }
        items[i].name = font->text;
        if (layout != NULL
            && (!is_string(layout)
                || !config_parse_layout(layout->text, &items[i].layout))) {
            warn_at(r, layout,
                    "'%s': '%s' is not a layout: use full, kern, smush or "
                    "default; " USE_DEFAULT,
                    name, yamltree_excerpt(&r->cfg->arena, layout));
            return 0;
        }
    }
    out->items = items;
    out->count = v->count;
    return 1;
}

/* The wrap modes and their aliases (§ Wrapping). */
static const struct {
    const char *name;
    unsigned mode;
} wrap_names[] = {
    { "word", CONFIG_WRAP_WORD },
    { "words", CONFIG_WRAP_WORD },
    { "char", CONFIG_WRAP_CHAR },
    { "chars", CONFIG_WRAP_CHAR },
    { "character", CONFIG_WRAP_CHAR },
    { "characters", CONFIG_WRAP_CHAR },
    { "chop", CONFIG_WRAP_CHOP },
    { "none", CONFIG_WRAP_NONE }
};

int config_parse_wrap(const char *const *items, size_t count,
                      struct config_wrap *out)
{
    unsigned modes = 0;
    int width = 0;
    size_t i;
    size_t j;

    if (count == 0) {
        return 0;
    }
    for (i = 0; i < count; i++) {
        const char *s = items[i];
        unsigned mode = 0;
        int n;

        for (j = 0; j < sizeof wrap_names / sizeof wrap_names[0]; j++) {
            if (strcmp(s, wrap_names[j].name) == 0) {
                mode = wrap_names[j].mode;
            }
        }
        if (mode != 0) {
            modes |= mode;
            continue;
        }
        /* A width is a positive whole number, digits only. */
        if (*s == '+' || *s == '-' || !whole_number(s, 1, &n)) {
            return 0;
        }
        /* OP-34: a repeated entry is ignored; two widths conflict. */
        if (width != 0 && n != width) {
            return 0;
        }
        width = n;
    }
    /*
     * § Wrapping: chop combines with word or char, and a width with any
     * mode except none. OP-81: a width alone keeps the mode of the layer
     * below, so modes stays 0.
     */
    switch (modes) {
    case 0:
    case CONFIG_WRAP_WORD:
    case CONFIG_WRAP_CHAR:
    case CONFIG_WRAP_CHOP:
    case CONFIG_WRAP_WORD | CONFIG_WRAP_CHOP:
    case CONFIG_WRAP_CHAR | CONFIG_WRAP_CHOP:
        break;
    case CONFIG_WRAP_NONE:
        if (width != 0) {
            return 0;
        }
        break;
    default:
        return 0;
    }
    out->modes = modes;
    out->width = width;
    return 1;
}

/*
 * Reads the config's wrap key: a string in the form -w takes, entries
 * separated by commas (OP-34). Returns 1 and sets *out, or 0.
 */
static int read_wrap(struct reader *r, const struct yamltree_node *v,
                     struct config_wrap *out)
{
    const char **items;
    struct config_wrap w;
    size_t count = 1;
    size_t i;
    const char *c;
    char *copy;
    char *p;

    if (!is_string(v)) {
        return 0;
    }
    for (c = v->text; *c != '\0'; c++) {
        count += *c == ',';
    }
    items = arena_calloc(&r->cfg->arena, count, sizeof *items);
    copy = arena_strdup(&r->cfg->arena, v->text);
    items[0] = copy;
    for (i = 1, p = copy; *p != '\0'; p++) {
        if (*p == ',') {
            *p = '\0';
            items[i++] = p + 1;
        }
    }
    if (!config_parse_wrap(items, count, &w)) {
        return 0;
    }
    /* OP-81: a width alone keeps the built-in mode. */
    if (w.modes == 0) {
        w.modes = out->modes;
    }
    *out = w;
    return 1;
}

static void read_map(struct reader *r, const struct key *keys,
                     const char *parent, const struct yamltree_node *map);

/*
 * Applies the value v of the key k, whose full name is name, or warns and
 * leaves the built-in default.
 */
static void read_key(struct reader *r, const struct key *k, const char *name,
                     const struct yamltree_node *v)
{
    struct config *cfg = r->cfg;
    void *dest = member(cfg, k->offset);
    const struct yamltree_node *bad = v;
    int i;
    int n;

    switch (k->type) {
    case T_PATHS:
        if (!read_strings(r, v, 0, &((struct config_paths *)dest)->list,
                          &bad)) {
            warn_at(r, bad, "'%s' must be a list of folders; " USE_DEFAULT,
                    name);
            return;
        }
        /*
         * OP-54: relative paths in a file start from its folder. OP-86:
         * the user named these folders, so a missing one warns.
         */
        ((struct config_paths *)dest)->dir = cfg->dir;
        ((struct config_paths *)dest)->builtin = 0;
        return;
    case T_MARKERS:
        if (!read_strings(r, v, 1, dest, &bad)) {
            warn_at(r, bad, "'%s' must be a list of markers, such as "
                    "[\"*\"]; " USE_DEFAULT, name);
        }
        return;
    case T_NAME:
        if (is_string(v) && v->length > 0) {
            *(const char **)dest = v->text;
        } else {
            warn_at(r, v, "'%s' must be a theme name; " USE_DEFAULT, name);
        }
        return;
    case T_BOOL:
        if (word_index(v, yes_words) >= 0) {
            *(int *)dest = 1;
        } else if (word_index(v, no_words) >= 0) {
            *(int *)dest = 0;
        } else {
            warn_at(r, v, "'%s' must be yes or no; " USE_DEFAULT, name);
        }
        return;
    case T_FONTS:
        read_fonts(r, name, v, dest);
        return;
    case T_COUNT:
        if (is_string(v) && whole_number(v->text, k->min, &n)) {
            *(int *)dest = n;
        } else {
            warn_at(r, v, "'%s' must be a whole number, %d or more; "
                    USE_DEFAULT, name, k->min);
        }
        return;
    case T_INT:
        if (is_string(v) && whole_number(v->text, INT_MIN, &n)) {
            *(int *)dest = n;
        } else {
            warn_at(r, v, "'%s' must be a whole number; " USE_DEFAULT, name);
        }
        return;
    case T_WIDTH:
        if (yamltree_is(v, k->word)) {
            *(int *)dest = 0;
        } else if (is_string(v) && whole_number(v->text, 1, &n)) {
            *(int *)dest = n;
        } else {
            warn_at(r, v, "'%s' must be %s or a whole number, 1 or more; "
                    USE_DEFAULT, name, k->word);
        }
        return;
    case T_ALIGN:
        i = word_index(v, align_words);
        if (i >= 0) {
            *(enum config_align *)dest = (enum config_align)i;
        } else {
            warn_at(r, v, "'%s' must be leading, trailing, hcenter or "
                    "justify; " USE_DEFAULT, name);
        }
        return;
    case T_WRAP:
        if (!read_wrap(r, v, dest)) {
            warn_at(r, v, "'%s' must be a wrap mode as -w takes it, such as "
                    "word or word,chop,100; " USE_DEFAULT, name);
        }
        return;
    case T_COLOR:
        i = word_index(v, color_words);
        if (i >= 0) {
            *(enum config_color *)dest = (enum config_color)i;
        } else {
            warn_at(r, v, "'%s' must be auto, always or never; " USE_DEFAULT,
                    name);
        }
        return;
    case T_MAP:
        if (v->kind == YAMLTREE_MAPPING) {
            read_map(r, k->keys, name, v);
        } else {
            warn_at(r, v, "'%s' must be a mapping with the keys %s; "
                    USE_DEFAULTS, name, k->word);
        }
        return;
    }
}

/*
 * Applies the pairs of map, whose own key is parent (NULL at the top), in
 * the order written.
 */
static void read_map(struct reader *r, const struct key *keys,
                     const char *parent, const struct yamltree_node *map)
{
    size_t i;

    for (i = 0; i < map->count; i++) {
        const struct yamltree_pair *p = &map->pairs[i];
        const struct key *k;
        const char *name;

        for (k = keys; k->name != NULL; k++) {
            if (yamltree_is(p->key, k->name)) {
                break;
            }
        }
        name = yamltree_excerpt(&r->cfg->arena, p->key);
        if (parent != NULL) {
            char *full = arena_alloc(&r->cfg->arena,
                                     strlen(parent) + strlen(name) + 2);

            sprintf(full, "%s.%s", parent, name);
            name = full;
        }
        /* OP-80: an unknown key is ignored, with a warning. */
        if (k->name == NULL) {
            warn_at(r, p->key, "unknown key '%s'; ignored", name);
            continue;
        }
        read_key(r, k, name, p->value);
    }
}

void config_load(struct config *cfg, const char *file)
{
    const char *path = file;
    const char *default_dir;
    struct yamltree_node *root;
    struct yamltree_error err;
    struct reader r;
    size_t len;
    char *text;
    int ok;

    arena_init(&cfg->arena);
    defaults_config(cfg);
    cfg->file = NULL;
    cfg->dir = NULL;
    /*
     * OP-85: the built-in folders, fonts and themes, are in the default
     * config folder, whichever file is read; with none (OP-82), they name
     * no folder.
     */
    default_dir = config_default_dir(&cfg->arena);
    cfg->font_paths.dir = default_dir;
    cfg->theme_paths.dir = default_dir;

    if (path == NULL) {
        /* OP-82: with no default folder, there is no config to find. */
        if (default_dir == NULL) {
            return;
        }
        path = join(&cfg->arena, default_dir, "config.yaml");
    } else {
        path = arena_strdup(&cfg->arena, path);
    }

    text = read_file(path, &len);
    if (text == NULL) {
        /*
         * OP-13: a missing config file is not an error and produces no
         * warning. OP-83: a file that --config names is expected to exist.
         */
        if (file == NULL && (errno == ENOENT || errno == ENOTDIR)) {
            return;
        }
        diag_warn("cannot read config file %s: %s; " USE_DEFAULTS, path,
                  strerror(errno));
        return;
    }
    ok = yamltree_parse(&cfg->arena, text, len, &root, &err);
    free(text);

    /*
     * OP-13: a file that cannot be parsed gives a warning, and the run uses
     * the built-in defaults; the file is left as it is.
     */
    if (!ok) {
        diag_warn("%s:%zu:%zu: %s; " USE_DEFAULTS, path, err.line,
                  err.column, err.text);
        return;
    }
    /* OP-80: a top level that is not a mapping makes the file invalid. */
    if (root != NULL && !yamltree_is_null(root)
        && root->kind != YAMLTREE_MAPPING) {
        diag_warn("%s:%zu:%zu: a config file must be a mapping of keys to "
                  "values; " USE_DEFAULTS, path, root->line, root->column);
        return;
    }
    cfg->file = path;
    /*
     * OP-54: relative paths in the file start from its folder. Set before
     * the keys are read, for font_paths and theme_paths take it.
     */
    cfg->dir = folder_of(&cfg->arena, path);
    /* An empty file, or one with only comments, sets nothing. */
    if (root != NULL && !yamltree_is_null(root)) {
        r.cfg = cfg;
        r.file = path;
        read_map(&r, config_keys, NULL, root);
    }
}

void config_free(struct config *cfg)
{
    arena_free(&cfg->arena);
    cfg->file = NULL;
    cfg->dir = NULL;
}

/*
 * --init (OP-66). OP-84: what it creates, or finds already there, gives
 * one note on stderr each; a failure is an error, exit code 1.
 */

/*
 * 1 when something is at path, a folder when folder is set. Some systems
 * report another error than EEXIST, such as EACCES or EROFS, when mkdir or
 * an exclusive open meets something that exists.
 */
static int exists(const char *path, int folder)
{
    struct stat st;

    if (folder) {
        return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
    }
    return lstat(path, &st) == 0;
}

/* Creates the folder at path, or finds something there. */
static int make_folder(const char *path)
{
    int e;

    if (mkdir(path, 0777) == 0) {
        diag_note("created %s", path);
        return 1;
    }
    e = errno;
    if (e == EEXIST || exists(path, 0)) {
        diag_note("%s already exists; left alone", path);
        return 1;
    }
    diag_error(DIAG_EXIT_RUNTIME, "cannot create %s: %s", path, strerror(e));
    return 0;
}

/*
 * Creates the missing folders above path, as mkdir -p does, with mode 0700,
 * as the XDG Base Directory Specification asks (OP-84).
 */
static int make_parents(struct arena *a, const char *path)
{
    char *p = arena_strdup(a, path);
    char *s;

    for (s = strchr(p + 1, '/'); s != NULL; s = strchr(s + 1, '/')) {
        *s = '\0';
        if (mkdir(p, 0700) != 0) {
            int e = errno;

            if (e != EEXIST && !exists(p, 1)) {
                diag_error(DIAG_EXIT_RUNTIME, "cannot create %s: %s", p,
                           strerror(e));
                return 0;
            }
        }
        *s = '/';
    }
    return 1;
}

/* Writes all len bytes at buf to fd. Returns 1, or 0 with errno set. */
static int write_all(int fd, const char *buf, size_t len)
{
    while (len > 0) {
        ssize_t n = write(fd, buf, len);

        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return 0;
        }
        buf += n;
        len -= (size_t)n;
    }
    return 1;
}

/*
 * Creates config.yaml in dir with the default text, unless something by
 * that name exists: O_EXCL never follows or replaces what is there.
 */
static int make_config(struct arena *a, const char *dir)
{
    char *path = join(a, dir, "config.yaml");
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0666);
    int ok;
    int e;

    if (fd < 0) {
        e = errno;
        if (e == EEXIST || exists(path, 0)) {
            diag_note("%s already exists; left alone", path);
            return 1;
        }
        diag_error(DIAG_EXIT_RUNTIME, "cannot create %s: %s", path,
                   strerror(e));
        return 0;
    }
    ok = write_all(fd, defaults_config_text, defaults_config_length);
    e = errno;
    if (close(fd) != 0 && ok) {
        ok = 0;
        e = errno;
    }
    if (!ok) {
        /* No half-written config is left behind to be read as invalid. */
        unlink(path);
        diag_error(DIAG_EXIT_RUNTIME, "cannot write %s: %s", path,
                   strerror(e));
        return 0;
    }
    diag_note("created %s", path);
    return 1;
}

int config_init(void)
{
    struct arena a;
    char *dir;
    int ok;

    arena_init(&a);
    /* OP-66: always the default location, even with --config. */
    dir = config_default_dir(&a);
    if (dir == NULL) {
        diag_error(DIAG_EXIT_RUNTIME, "cannot find the config folder: set "
                   "HOME, or XDG_CONFIG_HOME to an absolute path");
        ok = 0;
    } else {
        ok = make_parents(&a, dir) && make_folder(dir)
             && make_config(&a, dir) && make_folder(join(&a, dir, "fonts"))
             && make_folder(join(&a, dir, "themes"));
    }
    arena_free(&a);
    return ok;
}
