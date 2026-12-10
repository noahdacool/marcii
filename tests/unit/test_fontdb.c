/*
 * Unit tests for src/fontdb.c: the font index (SPEC.md § Files and
 * directories; § Fonts; § Architecture, run sequence, step 5; OP-02,
 * OP-05, OP-06, OP-42, OP-50, OP-53, OP-54, OP-75, OP-82, OP-85, OP-86,
 * OP-120 to OP-122).
 *
 * Each case makes a tree of folders and font files in a folder of its own,
 * then, in a child process with an environment of its own, indexes a search
 * path, finds some fonts, and prints what it got:
 *
 *     big: @/a/big.flf
 *     Standard: (built in)
 *     find BIG: big, read from a/big.flf
 *     find nope: none
 *
 * The index comes first, one entry a line in its order, then each name
 * looked for. '@' stands for the case's folder, in the output and in the
 * warnings the case expects. The one comment line of each font file, its
 * description (OP-77), is its path in the case's folder, so a font found
 * shows which file was read. The parent compares stdout and stderr with
 * what the case expects.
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
#include "fontdb.h"
#include "unit.h"
#include "utf8.h"

static struct unit u;

/* The temporary folder; each case has a folder in it. */
static char tmp[256];
static unsigned case_count;

/* Whether utf8_init_locale found a UTF-8 locale (OP-71). */
static int utf8_locale;

#define LIST(...) ((const char *const[]){ __VA_ARGS__, NULL })
#define EMPTY_LIST ((const char *const[]){ NULL })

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

/* Makes the folders above path, which is root, a slash and rel. */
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

/* Whether name ends with .flf or .tlf, in any case. */
static int is_font_name(const char *name)
{
    size_t n = strlen(name);
    const char *e = name + n - 4;

    return n >= 4 && e[0] == '.'
           && (e[1] == 'f' || e[1] == 'F' || e[1] == 't' || e[1] == 'T')
           && (e[2] == 'l' || e[2] == 'L') && (e[3] == 'f' || e[3] == 'F');
}

/*
 * Makes the files of a case under root. Each spec is a path under root:
 *
 *   ends with '/'       a folder
 *   has '='             a file holding the text after the '='
 *   ends with .flf/.tlf a font, one row high, whose description is the
 *                       path; with a leading '!', a file that is not a font
 *   anything else       an empty file
 */
static void make_tree(const char *root, const char *const *files)
{
    size_t root_len = strlen(root);

    for (; files != NULL && *files != NULL; files++) {
        const char *spec = *files;
        int broken = spec[0] == '!';
        const char *eq;
        char *rel;
        char *path;
        size_t len;

        spec += broken;
        eq = strchr(spec, '=');
        len = eq != NULL ? (size_t)(eq - spec) : strlen(spec);
        rel = malloc(len + 1);
        if (rel == NULL) {
            abort();
        }
        memcpy(rel, spec, len);
        rel[len] = '\0';
        path = malloc(root_len + len + 2);
        if (path == NULL) {
            abort();
        }
        sprintf(path, "%s/%s", root, rel);
        make_parents(path, root_len);
        if (len > 0 && rel[len - 1] == '/') {
            make_dir(path);
        } else if (eq != NULL) {
            write_file(path, eq + 1);
        } else if (broken) {
            write_file(path, "not a font\n");
        } else if (is_font_name(rel)) {
            char text[512];
            int tlf = rel[len - 3] == 't' || rel[len - 3] == 'T';

            snprintf(text, sizeof text, "%s$ 1 1 2 0 1\n%s\n $@\n",
                     tlf ? "tlf2a" : "flf2a", rel);
            write_file(path, text);
        } else {
            write_file(path, "");
        }
        free(rel);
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

/* ------------------------------------------------------------------ */
/* Cases.                                                               */

/*
 * A case. The search path is the config's font_paths, given by hand in
 * list, dir and builtin, or read by config_load when use_config is set;
 * cli, when given, is -p's list. Every string may use '@' for the case's
 * folder.
 */
struct fcase {
    const char *const *files;    /* made before the run (make_tree) */
    const char *const *env;      /* NAME=VALUE; HOME, XDG_CONFIG_HOME and
                                    MARCII_TEST_* are unset otherwise */
    int use_config;              /* read font_paths with config_load */
    const char *config_file;     /* config_load's file, as --config */
    const char *const *list;     /* font_paths' entries */
    const char *dir;             /* the folder they start from, or NULL */
    int builtin;                 /* list is the built-in default (OP-86) */
    const char *const *cli;      /* -p's entries, or NULL */
    const char *cwd;             /* the folder to run in, under the case's
                                    folder; NULL for the case's folder */
    const char *const *find;     /* names to look for, in order */
    const char *const *lookup;   /* names to look up without reading */
    const char *remove;          /* a file to delete after the first find */
    int show_builtin;            /* print what fontdb_builtin gives */
};

/* The variables a case may set; each case starts with none of them. */
static const char *const variables[] = {
    "HOME", "XDG_CONFIG_HOME", "MARCII_TEST_DIR", "MARCII_TEST_SUB",
    "MARCII_TEST_EMPTY", "MARCII_TEST_UNSET", NULL
};

struct run {
    const struct fcase *c;
    const char *root;
};

/* Prints path with the case's folder as '@'. */
static void print_path(const char *path, const char *root)
{
    size_t n = strlen(root);

    if (strncmp(path, root, n) == 0) {
        printf("@%s", path + n);
    } else {
        printf("%s", path);
    }
}

static void print_font(const char *prefix, const struct figfont *f,
                       const struct fontdb *db)
{
    printf("%s", prefix);
    if (f == NULL) {
        printf("none\n");
    } else if (f == db->builtin) {
        printf("%s, built in: %s\n", f->name, f->description);
    } else {
        printf("%s, read from %s\n", f->name, f->description);
    }
}

static int child(void *arg)
{
    const struct run *r = arg;
    const struct fcase *c = r->c;
    const char *const *p;
    struct config_paths paths;
    struct config cfg;
    struct fontdb db;
    char *cli[16];
    char *config_file = NULL;
    char *dir = NULL;
    size_t ncli = 0;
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
    if (c->cwd != NULL) {
        char *cwd = malloc(strlen(r->root) + strlen(c->cwd) + 2);

        if (cwd == NULL) {
            abort();
        }
        sprintf(cwd, "%s/%s", r->root, c->cwd);
        if (chdir(cwd) != 0) {
            return 125;
        }
        free(cwd);
    } else if (chdir(r->root) != 0) {
        return 125;
    }

    if (c->use_config) {
        if (c->config_file != NULL) {
            config_file = subst(c->config_file, r->root);
        }
        config_load(&cfg, config_file);
        paths = cfg.font_paths;
    } else {
        size_t n = 0;

        while (c->list != NULL && c->list[n] != NULL) {
            n++;
        }
        if (c->dir != NULL) {
            dir = subst(c->dir, r->root);
        }
        paths.list.items = c->list;
        paths.list.count = n;
        paths.dir = dir;
        paths.builtin = c->builtin;
    }
    for (p = c->cli; p != NULL && *p != NULL && ncli < 16; p++) {
        cli[ncli++] = subst(*p, r->root);
    }

    fontdb_open(&db, &paths, (const char *const *)cli, ncli);
    for (i = 0; i < db.count; i++) {
        printf("%s: ", db.entries[i].name);
        if (db.entries[i].path == NULL) {
            printf("(built in)\n");
        } else {
            print_path(db.entries[i].path, r->root);
            printf("\n");
        }
    }
    for (p = c->lookup; p != NULL && *p != NULL; p++) {
        const struct fontdb_entry *e = fontdb_lookup(&db, *p);

        printf("lookup %s: ", *p);
        if (e == NULL) {
            printf("none\n");
        } else {
            printf("%s, %s\n", e->name, e->font != NULL ? "read" : "not read");
        }
    }
    for (p = c->find; p != NULL && *p != NULL; p++) {
        char prefix[256];

        snprintf(prefix, sizeof prefix, "find %s: ", *p);
        print_font(prefix, fontdb_find(&db, *p), &db);
        if (c->remove != NULL && p == c->find) {
            char *path = subst(c->remove, r->root);

            if (remove(path) != 0) {
                perror(path);
                return 125;
            }
            free(path);
        }
    }
    if (c->show_builtin) {
        print_font("builtin: ", fontdb_builtin(&db), &db);
    }
    fontdb_free(&db);
    if (c->use_config) {
        config_free(&cfg);
    }
    for (i = 0; i < ncli; i++) {
        free(cli[i]);
    }
    free(config_file);
    free(dir);
    return diag_finish();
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

/*
 * Runs case c and checks that it prints out on stdout and err on stderr,
 * '@' in both standing for the case's folder.
 */
static void expect(const char *name, const struct fcase *c, const char *out,
                   const char *err)
{
    char *root = case_folder();
    char *want_out = subst(out, "@");
    char *want_err = subst(err, root);
    struct unit_child ch;
    struct run r;
    int ok;

    make_tree(root, c->files);
    r.c = c;
    r.root = root;
    unit_run(&ch, child, &r, 0);
    ok = ch.status == 0 && strcmp(ch.out, want_out) == 0
         && strcmp(ch.err, want_err) == 0;
    if (!unit_check(&u, ok, "%s", name)) {
        unit_detail("exit status %d", ch.status);
        unit_detail_string("stdout     ", ch.out);
        unit_detail_string("want stdout", want_out);
        unit_detail_string("stderr     ", ch.err);
        unit_detail_string("want stderr", want_err);
    }
    unit_child_free(&ch);
    free(want_out);
    free(want_err);
    free(root);
}

#define NO_WARNINGS ""
#define W "marcii: warning: "

/* ------------------------------------------------------------------ */
/* Naming (OP-02, OP-120, OP-121).                                      */

static void test_naming(void)
{
    expect("OP-06: with no folders, the built-in Standard font is the only "
           "font",
           &(struct fcase){ .list = EMPTY_LIST, .dir = "@",
                            .find = LIST("Standard", "standard", "Big") },
           "Standard: (built in)\n"
           "find Standard: Standard, built in: Standard by Glenn Chappell & "
           "Ian Chai 3/93 -- based on Frank's .sig\n"
           "find standard: Standard, built in: Standard by Glenn Chappell & "
           "Ian Chai 3/93 -- based on Frank's .sig\n"
           "find Big: none\n",
           W "font 'Big' was not found\n");

    expect("OP-02: a font's name is its file name without .flf or .tlf",
           &(struct fcase){
               .files = LIST("a/Big.flf", "a/small.tlf", "a/readme.txt",
                             "a/notes.flf.txt", "a/flf"),
               .list = LIST("a"), .dir = "@",
               .find = LIST("Big", "small") },
           "Big: @/a/Big.flf\n"
           "small: @/a/small.tlf\n"
           "Standard: (built in)\n"
           "find Big: Big, read from a/Big.flf\n"
           "find small: small, read from a/small.tlf\n",
           NO_WARNINGS);

    expect("OP-02: names match case-insensitively: 'slant relief' finds "
           "'Slant Relief.flf'",
           &(struct fcase){
               .files = LIST("a/Slant Relief.flf"),
               .list = LIST("a"), .dir = "@",
               .find = LIST("slant relief", "SLANT RELIEF", "slant  relief") },
           "Slant Relief: @/a/Slant Relief.flf\n"
           "Standard: (built in)\n"
           "find slant relief: Slant Relief, read from a/Slant Relief.flf\n"
           "find SLANT RELIEF: Slant Relief, read from a/Slant Relief.flf\n"
           "find slant  relief: none\n",
           W "font 'slant  relief' was not found\n");

    expect("OP-02: a .tlf file wins over a .flf file of the same name in "
           "one folder, with a warning when the font is used",
           &(struct fcase){
               .files = LIST("a/big.flf", "a/Big.tlf", "a/other.flf"),
               .list = LIST("a"), .dir = "@",
               .find = LIST("BIG", "big") },
           "Big: @/a/Big.tlf\n"
           "other: @/a/other.flf\n"
           "Standard: (built in)\n"
           "find BIG: Big, read from a/Big.tlf\n"
           "find big: Big, read from a/Big.tlf\n",
           W "font files 'Big.tlf' and 'big.flf' in '@/a' have the same "
           "name; using 'Big.tlf'\n");

    expect("OP-02, OP-121: the warning about two formats waits until the "
           "font is used",
           &(struct fcase){
               .files = LIST("a/big.flf", "a/Big.tlf", "a/other.flf"),
               .list = LIST("a"), .dir = "@",
               .find = LIST("other") },
           "Big: @/a/Big.tlf\n"
           "other: @/a/other.flf\n"
           "Standard: (built in)\n"
           "find other: other, read from a/other.flf\n",
           NO_WARNINGS);

    expect("OP-120: a Standard font file in a search folder wins over the "
           "built-in font",
           &(struct fcase){
               .files = LIST("a/standard.flf"),
               .list = LIST("a"), .dir = "@",
               .find = LIST("Standard"), .show_builtin = 1 },
           "standard: @/a/standard.flf\n"
           "find Standard: standard, read from a/standard.flf\n"
           "builtin: Standard, built in: Standard by Glenn Chappell & Ian "
           "Chai 3/93 -- based on Frank's .sig\n",
           NO_WARNINGS);

    expect("OP-121: the extension's case does not matter",
           &(struct fcase){
               .files = LIST("a/BIG.FLF", "a/Small.Tlf"),
               .list = LIST("a"), .dir = "@",
               .find = LIST("big", "small") },
           "BIG: @/a/BIG.FLF\n"
           "Small: @/a/Small.Tlf\n"
           "Standard: (built in)\n"
           "find big: BIG, read from a/BIG.FLF\n"
           "find small: Small, read from a/Small.Tlf\n",
           NO_WARNINGS);

    expect("OP-46, OP-121: a file whose name would hold a colon is skipped, "
           "with a warning",
           &(struct fcase){
               .files = LIST("a/a:b.flf", "a/ok.flf"),
               .list = LIST("a"), .dir = "@" },
           "ok: @/a/ok.flf\n"
           "Standard: (built in)\n",
           W "font file '@/a/a:b.flf' is skipped: a font name cannot "
           "contain ':'\n");

    expect("OP-121: a folder named like a font, or a file named only .flf, "
           "is not a font",
           &(struct fcase){
               .files = LIST("a/dir.flf/", "a/.flf", "a/.tlf", "a/ok.tlf"),
               .list = LIST("a"), .dir = "@" },
           "ok: @/a/ok.tlf\n"
           "Standard: (built in)\n",
           NO_WARNINGS);

    expect("OP-42: the index is sorted by name, case-insensitively",
           &(struct fcase){
               .files = LIST("a/b.flf", "a/A.flf", "a/C.tlf", "a/a2.flf"),
               .list = LIST("a"), .dir = "@" },
           "A: @/a/A.flf\n"
           "a2: @/a/a2.flf\n"
           "b: @/a/b.flf\n"
           "C: @/a/C.tlf\n"
           "Standard: (built in)\n",
           NO_WARNINGS);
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

static void test_case_variants(void)
{
    static const char a[] = "OP-121: two files of one format whose names "
                            "differ only in case: the first in byte order "
                            "wins, with a warning when used";
    static const char b[] = "OP-02, OP-121: three files of one name: the "
                            ".tlf file wins, and the warning names them all";

    if (!case_sensitive()) {
        unit_skip(&u, a, "the file system ignores case");
        unit_skip(&u, b, "the file system ignores case");
        return;
    }
    expect(a,
           &(struct fcase){
               .files = LIST("a/big.flf", "a/Big.flf"),
               .list = LIST("a"), .dir = "@", .find = LIST("big") },
           "Big: @/a/Big.flf\n"
           "Standard: (built in)\n"
           "find big: Big, read from a/Big.flf\n",
           W "font files 'Big.flf' and 'big.flf' in '@/a' have the same "
           "name; using 'Big.flf'\n");
    expect(b,
           &(struct fcase){
               .files = LIST("a/big.flf", "a/Big.flf", "a/BIG.tlf"),
               .list = LIST("a"), .dir = "@", .find = LIST("Big") },
           "BIG: @/a/BIG.tlf\n"
           "Standard: (built in)\n"
           "find Big: BIG, read from a/BIG.tlf\n",
           W "font files 'BIG.tlf', 'Big.flf' and 'big.flf' in '@/a' have "
           "the same name; using 'BIG.tlf'\n");
}

static void test_unicode_names(void)
{
    static const char name[] = "OP-02, OP-121: names match "
                               "case-insensitively beyond ASCII";

    if (!utf8_locale) {
        unit_skip(&u, name, "no UTF-8 locale");
        return;
    }
    /* Élan.flf, found as élan and ÉLAN. */
    expect(name,
           &(struct fcase){
               .files = LIST("a/\xC3\x89lan.flf"),
               .list = LIST("a"), .dir = "@",
               .find = LIST("\xC3\xA9lan", "\xC3\x89LAN") },
           "Standard: (built in)\n"
           "\xC3\x89lan: @/a/\xC3\x89lan.flf\n"
           "find \xC3\xA9lan: \xC3\x89lan, read from a/\xC3\x89lan.flf\n"
           "find \xC3\x89LAN: \xC3\x89lan, read from a/\xC3\x89lan.flf\n",
           NO_WARNINGS);
}

/* ------------------------------------------------------------------ */
/* Search paths (OP-06, OP-50, OP-54, OP-85, OP-86, OP-122).            */

static void test_order(void)
{
    expect("OP-50: folders are searched in order, and the first that has a "
           "name wins, silently",
           &(struct fcase){
               .files = LIST("a/big.flf", "b/big.tlf", "b/small.flf"),
               .list = LIST("a", "b"), .dir = "@",
               .find = LIST("big", "small") },
           "big: @/a/big.flf\n"
           "small: @/b/small.flf\n"
           "Standard: (built in)\n"
           "find big: big, read from a/big.flf\n"
           "find small: small, read from b/small.flf\n",
           NO_WARNINGS);

    expect("OP-50: the order of the list decides which folder wins",
           &(struct fcase){
               .files = LIST("a/big.flf", "b/big.tlf"),
               .list = LIST("b", "a"), .dir = "@", .find = LIST("big") },
           "big: @/b/big.tlf\n"
           "Standard: (built in)\n"
           "find big: big, read from b/big.tlf\n",
           NO_WARNINGS);

    /*
     * OP-121 settles a clash of names inside one folder only; across
     * folders the first folder wins, whatever the case (OP-50).
     */
    expect("OP-50, OP-121: names that differ only in case in different "
           "folders: the first folder wins, silently",
           &(struct fcase){
               .files = LIST("a/big.flf", "b/BIG.flf", "b/Big.tlf"),
               .list = LIST("a", "b"), .dir = "@", .find = LIST("Big") },
           "big: @/a/big.flf\n"
           "Standard: (built in)\n"
           "find Big: big, read from a/big.flf\n",
           NO_WARNINGS);

    expect("OP-50: a folder listed twice gives no warning about its own "
           "fonts",
           &(struct fcase){
               .files = LIST("a/big.flf"),
               .list = LIST("a", "a"), .dir = "@", .find = LIST("big") },
           "big: @/a/big.flf\n"
           "Standard: (built in)\n"
           "find big: big, read from a/big.flf\n",
           NO_WARNINGS);

    expect("OP-54: only the top level of a folder is searched",
           &(struct fcase){
               .files = LIST("a/sub/deep.flf", "a/top.flf"),
               .list = LIST("a"), .dir = "@", .find = LIST("deep") },
           "Standard: (built in)\n"
           "top: @/a/top.flf\n"
           "find deep: none\n",
           W "font 'deep' was not found\n");

    expect("OP-06: -p replaces the config's list for the run",
           &(struct fcase){
               .files = LIST("a/big.flf", "b/small.flf"),
               .list = LIST("a"), .dir = "@", .cli = LIST("@/b") },
           "small: @/b/small.flf\n"
           "Standard: (built in)\n",
           NO_WARNINGS);
}

static void test_folders(void)
{
    expect("OP-54: relative entries of config.yaml start from the config "
           "file's folder, not the current directory",
           &(struct fcase){
               .files = LIST("conf/my.yaml=font_paths: [fonts, ../shared]\n",
                             "conf/fonts/big.flf", "shared/small.flf",
                             "work/fonts/wrong.flf"),
               .use_config = 1, .config_file = "@/conf/my.yaml",
               .cwd = "work" },
           "big: @/conf/fonts/big.flf\n"
           "small: @/conf/../shared/small.flf\n"
           "Standard: (built in)\n",
           NO_WARNINGS);

    expect("OP-54: -p's relative entries start from the current directory",
           &(struct fcase){
               .files = LIST("work/fonts/big.flf"),
               .list = LIST("a"), .dir = "@",
               .cli = LIST("fonts", "nope"), .cwd = "work" },
           "big: fonts/big.flf\n"
           "Standard: (built in)\n",
           W "cannot read font folder 'nope': No such file or directory; "
           "skipped\n");

    expect("OP-85: with no config file, the fonts folder of the config "
           "folder is searched",
           &(struct fcase){
               .files = LIST("xdg/marcii/fonts/big.flf"),
               .env = LIST("XDG_CONFIG_HOME=@/xdg"), .use_config = 1 },
           "big: @/xdg/marcii/fonts/big.flf\n"
           "Standard: (built in)\n",
           NO_WARNINGS);

    expect("OP-85: a --config file without font_paths still searches the "
           "config folder's fonts",
           &(struct fcase){
               .files = LIST("xdg/marcii/fonts/big.flf",
                             "other.yaml=color: never\n"),
               .env = LIST("XDG_CONFIG_HOME=@/xdg"), .use_config = 1,
               .config_file = "@/other.yaml" },
           "big: @/xdg/marcii/fonts/big.flf\n"
           "Standard: (built in)\n",
           NO_WARNINGS);

    expect("OP-82, OP-85: with no config folder, the built-in default "
           "searches no folder",
           &(struct fcase){ .files = LIST("fonts/big.flf"), .use_config = 1 },
           "Standard: (built in)\n",
           NO_WARNINGS);

    expect("OP-54: a folder the user named that is missing is skipped with "
           "a warning",
           &(struct fcase){
               .files = LIST("a/big.flf"),
               .list = LIST("missing", "a"), .dir = "@" },
           "big: @/a/big.flf\n"
           "Standard: (built in)\n",
           W "cannot read font folder '@/missing': No such file or "
           "directory; skipped\n");

    expect("OP-86: a built-in folder that does not exist is skipped "
           "silently",
           &(struct fcase){
               .files = LIST("config/"),
               .list = LIST("fonts"), .dir = "@/config", .builtin = 1 },
           "Standard: (built in)\n",
           NO_WARNINGS);

    expect("OP-86: a built-in folder that is a file warns",
           &(struct fcase){
               .files = LIST("config/fonts"),
               .list = LIST("fonts"), .dir = "@/config", .builtin = 1 },
           "Standard: (built in)\n",
           W "cannot read font folder '@/config/fonts': Not a directory; "
           "skipped\n");
}

/* A built-in folder that exists but cannot be read (OP-86). */
static void test_unreadable(void)
{
    static const char name[] = "OP-86: a built-in folder that exists but "
                               "cannot be read warns";
    char *root;
    char path[300];
    struct unit_child ch;
    struct fcase c;
    struct run r;
    char *want;
    int ok;

    if (geteuid() == 0) {
        unit_skip(&u, name, "running as root, which reads any folder");
        return;
    }
    root = case_folder();
    memset(&c, 0, sizeof c);
    c.files = LIST("config/fonts/big.flf");
    c.list = LIST("fonts");
    c.dir = "@/config";
    c.builtin = 1;
    make_tree(root, c.files);
    snprintf(path, sizeof path, "%s/config/fonts", root);
    chmod(path, 0);
    r.c = &c;
    r.root = root;
    unit_run(&ch, child, &r, 0);
    chmod(path, 0755);
    want = subst(W "cannot read font folder '@/config/fonts': Permission "
                 "denied; skipped\n", root);
    ok = ch.status == 0 && strcmp(ch.out, "Standard: (built in)\n") == 0
         && strcmp(ch.err, want) == 0;
    if (!unit_check(&u, ok, "%s", name)) {
        unit_detail("exit status %d", ch.status);
        unit_detail_string("stdout", ch.out);
        unit_detail_string("stderr     ", ch.err);
        unit_detail_string("want stderr", want);
    }
    unit_child_free(&ch);
    free(want);
    free(root);
}

static void test_expansion(void)
{
    expect("OP-54: a leading ~ is the home folder",
           &(struct fcase){
               .files = LIST("home/fonts/big.flf", "home/top.flf"),
               .env = LIST("HOME=@/home"), .cli = LIST("~/fonts", "~") },
           "big: @/home/fonts/big.flf\n"
           "Standard: (built in)\n"
           "top: @/home/top.flf\n",
           NO_WARNINGS);

    expect("OP-54: $VAR and ${VAR} are expanded anywhere in an entry",
           &(struct fcase){
               .files = LIST("v/fonts/big.flf", "v/fontsx/small.flf"),
               .env = LIST("MARCII_TEST_DIR=@/v", "MARCII_TEST_SUB=fonts"),
               .cli = LIST("$MARCII_TEST_DIR/$MARCII_TEST_SUB",
                           "${MARCII_TEST_DIR}/${MARCII_TEST_SUB}x") },
           "big: @/v/fonts/big.flf\n"
           "small: @/v/fontsx/small.flf\n"
           "Standard: (built in)\n",
           NO_WARNINGS);

    expect("OP-54: an entry that is relative once expanded starts from the "
           "config file's folder",
           &(struct fcase){
               .files = LIST("c/fonts/big.flf"),
               .env = LIST("MARCII_TEST_SUB=fonts"),
               .list = LIST("$MARCII_TEST_SUB"), .dir = "@/c" },
           "big: @/c/fonts/big.flf\n"
           "Standard: (built in)\n",
           NO_WARNINGS);

    expect("OP-122: an entry that uses a variable that is not set is "
           "skipped with a warning",
           &(struct fcase){
               .files = LIST("a/big.flf"),
               .cli = LIST("$MARCII_TEST_UNSET/fonts", "a") },
           "big: a/big.flf\n"
           "Standard: (built in)\n",
           W "font folder '$MARCII_TEST_UNSET/fonts' is skipped: "
           "$MARCII_TEST_UNSET is not set\n");

    expect("OP-122: an entry that starts with ~ while HOME is not set is "
           "skipped with a warning",
           &(struct fcase){ .cli = LIST("~/fonts") },
           "Standard: (built in)\n",
           W "font folder '~/fonts' is skipped: HOME is not set\n");

    expect("OP-122: ~user, and a $ that does not start a variable, are kept "
           "as written",
           &(struct fcase){
               .files = LIST("~fonts/a.flf", "cost$/b.flf", "x${1}/c.flf",
                             "${/d.flf"),
               .env = LIST("HOME=@/home"),
               .cli = LIST("~fonts", "cost$", "x${1}", "${") },
           "a: ~fonts/a.flf\n"
           "b: cost$/b.flf\n"
           "c: x${1}/c.flf\n"
           "d: ${/d.flf\n"
           "Standard: (built in)\n",
           NO_WARNINGS);

    expect("OP-122: an entry that expands to nothing is skipped with a "
           "warning",
           &(struct fcase){
               .env = LIST("MARCII_TEST_EMPTY="),
               .cli = LIST("$MARCII_TEST_EMPTY") },
           "Standard: (built in)\n",
           W "font folder '$MARCII_TEST_EMPTY' is skipped: it expands to "
           "nothing\n");
}

/* ------------------------------------------------------------------ */
/* Loading on first use (§ Architecture, run sequence, step 5; OP-75).  */

static void test_loading(void)
{
    expect("Run sequence, step 5: indexing reads only names, so a broken "
           "font file is silent until it is used",
           &(struct fcase){
               .files = LIST("!a/broken.flf", "a/ok.flf"),
               .list = LIST("a"), .dir = "@", .find = LIST("ok") },
           "broken: @/a/broken.flf\n"
           "ok: @/a/ok.flf\n"
           "Standard: (built in)\n"
           "find ok: ok, read from a/ok.flf\n",
           NO_WARNINGS);

    expect("OP-75: a font file that cannot be used gives a warning when it "
           "is first used",
           &(struct fcase){
               .files = LIST("!a/broken.flf"),
               .list = LIST("a"), .dir = "@",
               .find = LIST("broken", "broken") },
           "broken: @/a/broken.flf\n"
           "Standard: (built in)\n"
           "find broken: none\n"
           "find broken: none\n",
           W "font file '@/a/broken.flf' is not usable: it does not start "
           "with flf2a or tlf2a, so it is not a FIGfont or TOIlet font\n");

    expect("OP-50, OP-75: a font that cannot be used is not replaced by a "
           "file of the same name in a later folder",
           &(struct fcase){
               .files = LIST("!a/big.flf", "b/big.flf"),
               .list = LIST("a", "b"), .dir = "@", .find = LIST("big") },
           "big: @/a/big.flf\n"
           "Standard: (built in)\n"
           "find big: none\n",
           W "font file '@/a/big.flf' is not usable: it does not start "
           "with flf2a or tlf2a, so it is not a FIGfont or TOIlet font\n");

    expect("Run sequence, step 5: fontdb_lookup reads no font file and "
           "prints nothing",
           &(struct fcase){
               .files = LIST("!a/broken.flf"),
               .list = LIST("a"), .dir = "@",
               .lookup = LIST("BROKEN", "nope") },
           "broken: @/a/broken.flf\n"
           "Standard: (built in)\n"
           "lookup BROKEN: broken, not read\n"
           "lookup nope: none\n",
           NO_WARNINGS);

    expect("Run sequence, step 5: a font is read once, then kept for the "
           "run",
           &(struct fcase){
               .files = LIST("a/big.flf"),
               .list = LIST("a"), .dir = "@",
               .find = LIST("big", "BIG"), .remove = "@/a/big.flf" },
           "big: @/a/big.flf\n"
           "Standard: (built in)\n"
           "find big: big, read from a/big.flf\n"
           "find BIG: big, read from a/big.flf\n",
           NO_WARNINGS);
}

/* ------------------------------------------------------------------ */
/* fontdb_expand on its own.                                            */

static void expect_expand(const char *name, const char *entry,
                          const char *want, const char *want_why)
{
    struct arena a;
    const char *why = NULL;
    const char *got;
    int ok;

    arena_init(&a);
    got = fontdb_expand(&a, entry, &why);
    if (want != NULL) {
        ok = got != NULL && strcmp(got, want) == 0;
    } else {
        ok = got == NULL && why != NULL && strcmp(why, want_why) == 0;
    }
    if (!unit_check(&u, ok, "%s", name)) {
        unit_detail_string("entry", entry);
        unit_detail_string("got  ", got);
        unit_detail_string("want ", want);
        unit_detail_string("why  ", why);
    }
    arena_free(&a);
}

static void test_expand(void)
{
    setenv("HOME", "/home/u", 1);
    setenv("MARCII_TEST_DIR", "/data", 1);
    setenv("MARCII_TEST_EMPTY", "", 1);
    unsetenv("MARCII_TEST_UNSET");

    expect_expand("OP-54: ~ alone is the home folder", "~", "/home/u", NULL);
    expect_expand("OP-54: ~ before a slash is the home folder", "~/fonts",
                  "/home/u/fonts", NULL);
    expect_expand("OP-54: only a leading ~ is expanded", "a/~/b", "a/~/b",
                  NULL);
    expect_expand("OP-122: ~user is kept as written", "~bob/fonts",
                  "~bob/fonts", NULL);
    expect_expand("OP-54: $VAR is expanded", "$MARCII_TEST_DIR/fonts",
                  "/data/fonts", NULL);
    expect_expand("OP-54: ${VAR} is expanded, also before a name character",
                  "${MARCII_TEST_DIR}x", "/datax", NULL);
    expect_expand("OP-54: a $VAR name runs to the first character that "
                  "cannot be in one",
                  "$MARCII_TEST_DIR.d", "/data.d", NULL);
    expect_expand("OP-54: a variable set to nothing expands to nothing",
                  "a$MARCII_TEST_EMPTY/b", "a/b", NULL);
    expect_expand("OP-122: $ before a digit, alone or before a brace "
                  "without a name is kept",
                  "$1/$/${/${}", "$1/$/${/${}", NULL);
    expect_expand("OP-122: a variable that is not set names no folder",
                  "$MARCII_TEST_UNSET/x", NULL,
                  "$MARCII_TEST_UNSET is not set");
    expect_expand("OP-122: ${VAR} that is not set names no folder",
                  "${MARCII_TEST_UNSET}", NULL,
                  "$MARCII_TEST_UNSET is not set");
    expect_expand("OP-122: an entry that expands to nothing names no folder",
                  "$MARCII_TEST_EMPTY", NULL, "it expands to nothing");
    setenv("HOME", "", 1);
    expect_expand("OP-122: ~ with an empty HOME names no folder", "~/x",
                  NULL, "HOME is not set");
    unsetenv("HOME");
    expect_expand("OP-122: ~ with no HOME names no folder", "~", NULL,
                  "HOME is not set");
    expect_expand("OP-54: an entry without ~ or $ is kept as written",
                  "/usr/share/figlet", "/usr/share/figlet", NULL);
}

/* ------------------------------------------------------------------ */

/*
 * Makes tmp in $TMPDIR or /tmp. mkdtemp is POSIX, but macOS declares it
 * only outside strict POSIX mode, so this tries names made of the process
 * ID and a counter: mkdir fails on a name that is taken. Returns 1, or 0
 * after saying why.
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
        w = snprintf(tmp, sizeof tmp, "%.*s/marcii-fontdb.%ld.%u", (int)len,
                     base, (long)getpid(), n);
        if (w < 0 || (size_t)w >= sizeof tmp) {
            fprintf(stderr, "test_fontdb: $TMPDIR is too long\n");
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

int main(void)
{
    int status;

    utf8_locale = utf8_init_locale();
    if (!make_tmp()) {
        return 2;
    }
    unit_begin(&u, "fontdb");
    test_naming();
    test_case_variants();
    test_unicode_names();
    test_order();
    test_folders();
    test_unreadable();
    test_expansion();
    test_loading();
    test_expand();
    diag_finish();
    status = unit_end(&u);
    nftw(tmp, remove_entry, 16, FTW_DEPTH | FTW_PHYS);
    return status;
}
