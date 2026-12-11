/*
 * fontdb: the font index. See fontdb.h.
 */
#include "fontdb.h"

#include <dirent.h>
#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <wctype.h>

#include "diag.h"
#include "utf8.h"

/* How far fontdb_find has got with an entry's font file. */
enum {
    UNREAD = 0, /* not asked for yet */
    LOADED,     /* read; the font is ready */
    FAILED      /* could not be used, after a warning (OP-75) */
};

/* The built-in font's name (OP-05). */
#define BUILTIN_NAME "Standard"

/* ------------------------------------------------------------------ */
/* Strings in the index's arena.                                        */

/* A string that grows, in an arena. */
struct buf {
    struct arena *a;
    char *s;
    size_t len;
    size_t cap;
};

static void buf_init(struct buf *b, struct arena *a)
{
    b->a = a;
    b->cap = 64;
    b->s = arena_alloc(a, b->cap);
    b->s[0] = '\0';
    b->len = 0;
}

static void buf_add(struct buf *b, const char *s, size_t n)
{
    if (n >= b->cap - b->len) {
        size_t cap = b->cap;

        while (n >= cap - b->len) {
            if (cap > SIZE_MAX / 2) {
                diag_out_of_memory();
            }
            cap *= 2;
        }
        b->s = arena_realloc(b->a, b->s, b->cap, cap);
        b->cap = cap;
    }
    memcpy(b->s + b->len, s, n);
    b->len += n;
    b->s[b->len] = '\0';
}

static void buf_str(struct buf *b, const char *s)
{
    buf_add(b, s, strlen(s));
}

/*
 * base, a slash and name, in a. Slashes at the end of base are dropped; an
 * empty base gives name.
 */
static char *join(struct arena *a, const char *base, const char *name)
{
    size_t n = strlen(base);
    size_t m = strlen(name);
    char *s;

    if (n == 0) {
        return arena_strdup(a, name);
    }
    while (n > 1 && base[n - 1] == '/') {
        n--;
    }
    s = arena_alloc(a, n + m + 2);
    memcpy(s, base, n);
    if (n == 1 && base[0] == '/') {
        /* The root folder: "/" and "x" make "/x". */
        memcpy(s + 1, name, m + 1);
        return s;
    }
    s[n] = '/';
    memcpy(s + n + 1, name, m + 1);
    return s;
}

/* ------------------------------------------------------------------ */
/* Path expansion (OP-54, OP-122).                                      */

static int is_letter(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

/*
 * The length of the variable name at the start of s: a letter or an
 * underscore, then letters, digits and underscores, as a POSIX shell reads
 * a name; 0 when s does not start with one.
 */
static size_t name_length(const char *s)
{
    size_t n = 0;

    if (!is_letter(s[0]) && s[0] != '_') {
        return 0;
    }
    while (is_letter(s[n]) || (s[n] >= '0' && s[n] <= '9') || s[n] == '_') {
        n++;
    }
    return n;
}

char *fontdb_expand(struct arena *a, const char *entry, const char **why)
{
    const char *p = entry;
    struct buf b;

    buf_init(&b, a);
    /*
     * OP-54: a leading ~ is the home folder. OP-122: only ~ alone or
     * before a slash; ~user is kept as written. An empty HOME counts as
     * unset, as it does for the config folder (OP-82).
     */
    if (p[0] == '~' && (p[1] == '\0' || p[1] == '/')) {
        const char *home = getenv("HOME");

        if (home == NULL || home[0] == '\0') {
            *why = "HOME is not set";
            return NULL;
        }
        buf_str(&b, home);
        p++;
    }
    while (*p != '\0') {
        const char *name = NULL;
        const char *next = p;
        const char *value;
        char *var;
        size_t n = 0;

        /* OP-54: $VAR and ${VAR}; any other $ is kept as written. */
        if (p[0] == '$' && p[1] == '{') {
            n = name_length(p + 2);
            if (n > 0 && p[2 + n] == '}') {
                name = p + 2;
                next = p + 3 + n;
            }
        } else if (p[0] == '$') {
            n = name_length(p + 1);
            if (n > 0) {
                name = p + 1;
                next = p + 1 + n;
            }
        }
        if (name == NULL) {
            buf_add(&b, p, 1);
            p++;
            continue;
        }
        var = arena_strndup(a, name, n);
        value = getenv(var);
        /*
         * OP-122: a variable that is not set names no folder, rather than
         * expanding to nothing and naming another one.
         */
        if (value == NULL) {
            struct buf w;

            buf_init(&w, a);
            buf_str(&w, "$");
            buf_str(&w, var);
            buf_str(&w, " is not set");
            *why = w.s;
            return NULL;
        }
        buf_str(&b, value);
        p = next;
    }
    /* OP-122: an empty path would be no folder at all (compare OP-92). */
    if (b.len == 0) {
        *why = "it expands to nothing";
        return NULL;
    }
    return b.s;
}

/* ------------------------------------------------------------------ */
/* Names (OP-02, OP-121).                                               */

/*
 * The lower case of c, for matching names. OP-121: names match
 * case-insensitively in every script, so beyond ASCII towlower decides, in
 * the UTF-8 locale main sets (OP-71); ASCII is lowered here, whatever the
 * locale.
 */
static uint32_t lower(uint32_t c)
{
    wint_t l;

    if (c < 0x80) {
        return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c;
    }
    l = towlower((wint_t)c);
    if ((uint32_t)l > 0x10FFFF
        || ((uint32_t)l >= 0xD800 && (uint32_t)l <= 0xDFFF)) {
        return c;
    }
    return (uint32_t)l;
}

/*
 * Writes name's key, the form names are matched in, to out, which has room
 * for strlen(name) * UTF8_MAX + 1 bytes: each character in lower case.
 * Bytes that are not UTF-8 stay as they are, so such a name only matches
 * itself.
 */
static void fold_into(char *out, const char *name)
{
    size_t len = strlen(name);
    size_t i = 0;
    size_t o = 0;

    while (i < len) {
        size_t n;
        uint32_t c = utf8_decode(name + i, len - i, &n);

        if (c == UTF8_INVALID) {
            memcpy(out + o, name + i, n);
            o += n;
        } else {
            size_t m = utf8_encode(lower(c), out + o);

            o += m != 0 ? m : utf8_encode(c, out + o);
        }
        i += n;
    }
    out[o] = '\0';
}

static char *fold(struct arena *a, const char *name)
{
    char *out = arena_calloc(a, strlen(name) + 1, UTF8_MAX);

    fold_into(out, name);
    return out;
}

char *fontdb_fold(struct arena *a, const char *name)
{
    return fold(a, name);
}

/* The file formats, by extension. */
enum { NOT_A_FONT = -1, FLF, TLF };

/*
 * The format of the file named s, by its extension: .flf or .tlf, in any
 * case (OP-121).
 */
static int font_format(const char *s, size_t len)
{
    const char *ext;
    char c;

    if (len < 4 || s[len - 4] != '.') {
        return NOT_A_FONT;
    }
    ext = s + len - 3;
    if ((ext[1] != 'l' && ext[1] != 'L') || (ext[2] != 'f' && ext[2] != 'F')) {
        return NOT_A_FONT;
    }
    c = ext[0];
    if (c == 'f' || c == 'F') {
        return FLF;
    }
    if (c == 't' || c == 'T') {
        return TLF;
    }
    return NOT_A_FONT;
}

/* ------------------------------------------------------------------ */
/* Building the index.                                                  */

/* A font file found in a folder. */
struct candidate {
    const char *key;    /* its name as names are matched */
    const char *name;   /* its file name without the extension */
    const char *file;   /* its file name */
    const char *dir;    /* the folder, as searched */
    const char *path;   /* the file */
    size_t folder;      /* the folder's place in the search list */
    int tlf;            /* a .tlf file */
};

struct builder {
    struct fontdb *db;
    struct candidate *found; /* every font file found (malloc) */
    size_t count;
    size_t cap;
    size_t folder;           /* the place of the folder being searched */
};

/* Adds the file named file in dir, if it is a font file. */
static void add_file(struct builder *b, const char *dir, const char *file)
{
    struct arena *a = &b->db->arena;
    size_t len = strlen(file);
    int format = font_format(file, len);
    struct candidate *c;
    struct stat st;
    char *path;
    char *name;

    /* OP-121: ".flf" alone has an empty name, which no list can hold. */
    if (format == NOT_A_FONT || len == 4) {
        return;
    }
    path = join(a, dir, file);
    /*
     * A font is a file: a folder or a device named like one is not. An
     * entry that cannot be looked at stays, so that reading it, if it is
     * ever used, says what is wrong (OP-75).
     */
    if (stat(path, &st) == 0 && !S_ISREG(st.st_mode)) {
        return;
    }
    name = arena_strndup(a, file, len - 4);
    /*
     * OP-46: -f's layout suffix means that a font name cannot contain a
     * colon. OP-121: such a file is skipped, with a warning, rather than
     * listed under a name no font list can hold.
     */
    if (strchr(name, ':') != NULL) {
        diag_warn("font file '%s' is skipped: a font name cannot contain "
                  "':'", path);
        return;
    }
    if (b->count == b->cap) {
        size_t cap = b->cap == 0 ? 64 : b->cap * 2;
        struct candidate *found;

        if (cap > SIZE_MAX / sizeof *found) {
            diag_out_of_memory();
        }
        found = realloc(b->found, cap * sizeof *found);
        if (found == NULL) {
            diag_out_of_memory();
        }
        b->found = found;
        b->cap = cap;
    }
    c = &b->found[b->count++];
    c->key = fold(a, name);
    c->name = name;
    c->file = arena_strdup(a, file);
    c->dir = dir;
    c->path = path;
    c->folder = b->folder;
    c->tlf = format == TLF;
}

/*
 * Searches the folder that the search path entry names. base is the
 * folder relative entries start from; NULL with from_cwd set means the
 * current directory (-p), and NULL without it means that relative entries
 * name no folder. builtin marks the built-in default list (OP-86).
 */
static void search(struct builder *b, const char *entry, const char *base,
                   int from_cwd, int builtin)
{
    struct arena *a = &b->db->arena;
    struct dirent *de;
    const char *why;
    char *dir;
    DIR *d;

    b->folder++;
    dir = fontdb_expand(a, entry, &why);
    if (dir == NULL) {
        diag_warn("font folder '%s' is skipped: %s", entry, why);
        return;
    }
    /*
     * OP-54: relative entries of config.yaml start from its folder, those
     * of the built-in default from the config folder (OP-85), and those of
     * -p from the current directory.
     */
    if (dir[0] != '/' && !from_cwd) {
        /* OP-82, OP-85: no config folder, so no folder. */
        if (base == NULL) {
            return;
        }
        dir = join(a, base, dir);
    }
    errno = 0;
    d = opendir(dir);
    if (d == NULL) {
        int e = errno != 0 ? errno : EIO;

        /*
         * OP-86: a built-in folder that does not exist yet is skipped
         * silently. One the user named, and a built-in one that exists
         * but cannot be read, warn (OP-54).
         */
        if (builtin && e == ENOENT) {
            return;
        }
        diag_warn("cannot read font folder '%s': %s; skipped", dir,
                  strerror(e));
        return;
    }
    /* OP-54: only the top level of the folder, not its subfolders. */
    for (;;) {
        errno = 0;
        de = readdir(d);
        if (de == NULL) {
            if (errno != 0) {
                diag_warn("cannot read all of font folder '%s': %s", dir,
                          strerror(errno));
            }
            break;
        }
        add_file(b, dir, de->d_name);
    }
    closedir(d);
}

/*
 * Orders the font files found by name, then by which one wins the name:
 * the first folder (OP-50); within one folder, .tlf before .flf (OP-02),
 * then the file name in byte order (OP-121).
 */
static int compare_found(const void *x, const void *y)
{
    const struct candidate *p = x;
    const struct candidate *q = y;
    int k = strcmp(p->key, q->key);

    if (k != 0) {
        return k;
    }
    if (p->folder != q->folder) {
        return p->folder < q->folder ? -1 : 1;
    }
    if (p->tlf != q->tlf) {
        return p->tlf ? -1 : 1;
    }
    return strcmp(p->file, q->file);
}

static int compare_entries(const void *x, const void *y)
{
    const struct fontdb_entry *p = x;
    const struct fontdb_entry *q = y;

    return strcmp(p->key, q->key);
}

/*
 * The warning for n files of one folder that have one name, c[0] the one
 * used (OP-02, OP-121): "font files 'a.tlf' and 'a.flf' in 'DIR' have the
 * same name; using 'a.tlf'".
 */
static const char *clash_text(struct arena *a, const struct candidate *c,
                              size_t n)
{
    struct buf b;
    size_t i;

    buf_init(&b, a);
    buf_str(&b, "font files ");
    for (i = 0; i < n; i++) {
        if (i > 0) {
            buf_str(&b, i + 1 == n ? " and " : ", ");
        }
        buf_str(&b, "'");
        buf_str(&b, c[i].file);
        buf_str(&b, "'");
    }
    buf_str(&b, " in '");
    buf_str(&b, c[0].dir);
    buf_str(&b, "' have the same name; using '");
    buf_str(&b, c[0].file);
    buf_str(&b, "'");
    return b.s;
}

/* Makes the index from the font files found. */
static void build(struct builder *b)
{
    struct fontdb *db = b->db;
    struct arena *a = &db->arena;
    struct fontdb_entry *e;
    size_t n = 0;
    size_t i = 0;
    int standard = 0;

    if (b->count > 0) {
        qsort(b->found, b->count, sizeof *b->found, compare_found);
    }
    /* One entry per name, and room for the built-in font. */
    db->entries = arena_calloc(a, b->count + 1, sizeof *db->entries);
    while (i < b->count) {
        const struct candidate *c = &b->found[i];
        size_t same = 1;
        size_t j = i + 1;

        while (j < b->count && strcmp(b->found[j].key, c->key) == 0) {
            /* Files of later folders lose silently (OP-50). */
            if (b->found[j].folder == c->folder) {
                same++;
            }
            j++;
        }
        e = &db->entries[n++];
        e->name = c->name;
        e->path = c->path;
        e->key = c->key;
        /*
         * OP-02, OP-121: files of the first folder that have the name too
         * give a warning when the font is first used.
         */
        e->clash = same > 1 ? clash_text(a, c, same) : NULL;
        standard = standard || strcmp(c->key, "standard") == 0;
        i = j;
    }
    /*
     * OP-05, OP-06: the built-in Standard font is always there. OP-120: it
     * comes after every folder, so a Standard font file wins over it.
     */
    if (!standard) {
        e = &db->entries[n++];
        e->name = BUILTIN_NAME;
        e->path = NULL;
        e->key = fold(a, BUILTIN_NAME);
        e->clash = NULL;
    }
    db->count = n;
    qsort(db->entries, n, sizeof *db->entries, compare_entries);
}

void fontdb_open(struct fontdb *db, const struct config_paths *cfg_paths,
                 const char *const *paths, size_t path_count)
{
    struct builder b;
    size_t i;

    arena_init(&db->arena);
    db->entries = NULL;
    db->count = 0;
    db->builtin = NULL;
    memset(&b, 0, sizeof b);
    b.db = db;
    if (path_count > 0) {
        /* OP-06: -p replaces the config's list for the run. */
        for (i = 0; i < path_count; i++) {
            search(&b, paths[i], NULL, 1, 0);
        }
    } else if (cfg_paths != NULL) {
        for (i = 0; i < cfg_paths->list.count; i++) {
            search(&b, cfg_paths->list.items[i], cfg_paths->dir, 0,
                   cfg_paths->builtin);
        }
    }
    build(&b);
    free(b.found);
}

/* ------------------------------------------------------------------ */
/* Finding fonts.                                                       */

static struct fontdb_entry *find_entry(const struct fontdb *db,
                                       const char *name)
{
    size_t len = strlen(name);
    size_t lo = 0;
    size_t hi = db->count;
    char *key;

    if (len > (SIZE_MAX - 1) / UTF8_MAX) {
        return NULL;
    }
    key = malloc(len * UTF8_MAX + 1);
    if (key == NULL) {
        diag_out_of_memory();
    }
    fold_into(key, name);
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int k = strcmp(key, db->entries[mid].key);

        if (k == 0) {
            free(key);
            return &db->entries[mid];
        }
        if (k < 0) {
            hi = mid;
        } else {
            lo = mid + 1;
        }
    }
    free(key);
    return NULL;
}

const struct fontdb_entry *fontdb_lookup(const struct fontdb *db,
                                         const char *name)
{
    return find_entry(db, name);
}

const struct figfont *fontdb_builtin(struct fontdb *db)
{
    if (db->builtin == NULL) {
        db->builtin = figfont_standard();
    }
    return db->builtin;
}

const struct figfont *fontdb_find(struct fontdb *db, const char *name)
{
    struct fontdb_entry *e = find_entry(db, name);

    if (e == NULL) {
        diag_warn("font '%s' was not found", name);
        return NULL;
    }
    if (e->path == NULL) {
        return fontdb_builtin(db);
    }
    /*
     * § Architecture, run sequence, step 5: a font file is read the first
     * time it is used, then kept for the run. OP-75: one that cannot be
     * used is not read again; its warning has been printed.
     */
    if (e->state == UNREAD) {
        if (e->clash != NULL) {
            diag_warn("%s", e->clash);
        }
        e->font = figfont_load(e->path, e->name);
        e->state = e->font != NULL ? LOADED : FAILED;
    }
    return e->font;
}

void fontdb_free(struct fontdb *db)
{
    size_t i;

    for (i = 0; i < db->count; i++) {
        figfont_free(db->entries[i].font);
    }
    figfont_free(db->builtin);
    arena_free(&db->arena);
    db->entries = NULL;
    db->count = 0;
    db->builtin = NULL;
}
