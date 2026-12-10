/*
 * args: the command line. See args.h.
 */
#include "args.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Every option, in the order of SPEC.md § Command-line interface. */
enum opt {
    OPT_THEME,
    OPT_FONT,
    OPT_PATH,
    OPT_RENDER,
    OPT_OUT,
    OPT_ASK,
    OPT_HELP,
    OPT_LIST,
    OPT_EXAMPLE,
    OPT_WRAP,
    OPT_CONFIG,
    OPT_COLOR,
    OPT_VERSION,
    OPT_STATIC,
    OPT_INIT,
    OPT_COUNT
};

/* What follows an option. */
enum takes {
    TAKES_NOTHING,
    TAKES_VALUE, /* a value, which must be there */
    TAKES_TEXT   /* -e's optional text (OP-33, OP-60) */
};

static const struct spec {
    char short_name;       /* '\0' when there is only the long form */
    const char *long_name; /* without the "--" */
    enum takes takes;
    const char *name; /* how messages name the option */
} specs[OPT_COUNT] = {
    [OPT_THEME] = {'t', "theme", TAKES_VALUE, "-t/--theme"},
    [OPT_FONT] = {'f', "font", TAKES_VALUE, "-f/--font"},
    [OPT_PATH] = {'p', "path", TAKES_VALUE, "-p/--path"},
    [OPT_RENDER] = {'r', "render", TAKES_VALUE, "-r/--render"},
    [OPT_OUT] = {'o', "out", TAKES_VALUE, "-o/--out"},
    [OPT_ASK] = {'a', "ask", TAKES_NOTHING, "-a/--ask"},
    [OPT_HELP] = {'h', "help", TAKES_NOTHING, "-h/--help"},
    [OPT_LIST] = {'l', "list", TAKES_VALUE, "-l/--list"},
    [OPT_EXAMPLE] = {'e', "example", TAKES_TEXT, "-e/--example"},
    [OPT_WRAP] = {'w', "wrap", TAKES_VALUE, "-w/--wrap"},
    /* OP-14, OP-32, OP-38, OP-64, OP-66: these have no short form. */
    [OPT_CONFIG] = {'\0', "config", TAKES_VALUE, "--config"},
    [OPT_COLOR] = {'\0', "color", TAKES_VALUE, "--color"},
    [OPT_VERSION] = {'\0', "version", TAKES_NOTHING, "--version"},
    [OPT_STATIC] = {'\0', "static", TAKES_NOTHING, "--static"},
    [OPT_INIT] = {'\0', "init", TAKES_NOTHING, "--init"},
};

/* OP-48: the layouts a -f font may carry, by enum args_layout. */
static const char *const layout_names[] = {
    [ARGS_LAYOUT_FULL] = "full",
    [ARGS_LAYOUT_KERN] = "kern",
    [ARGS_LAYOUT_SMUSH] = "smush",
    [ARGS_LAYOUT_DEFAULT] = "default",
};

struct parser {
    struct arena *a;
    int argc;
    const char *const *argv;
    int i;                         /* the argument being read */
    int given[OPT_COUNT];          /* each option was given */
    const char *value[OPT_COUNT];  /* and its value, or NULL */
    const char **bare;             /* bare arguments, in order */
    size_t bare_count;
    size_t render_at;              /* bare arguments before -r */
    int options_ended;             /* "--" was given (OP-91) */
};

#if defined(__GNUC__)
__attribute__((format(printf, 2, 3)))
#endif
static const char *
fmt(struct arena *a, const char *format, ...)
{
    va_list ap;
    char *s;
    int n;

    va_start(ap, format);
    n = vsnprintf(NULL, 0, format, ap);
    va_end(ap);
    if (n < 0) {
        return format;
    }
    s = arena_alloc(a, (size_t)n + 1);
    va_start(ap, format);
    vsnprintf(s, (size_t)n + 1, format, ap);
    va_end(ap);
    return s;
}

/*
 * s, or a copy with its control characters written as \xHH, so that a
 * message that quotes it stays one line (OP-73).
 */
static const char *shown(struct arena *a, const char *s)
{
    const unsigned char *q;
    size_t controls = 0;
    char *copy;
    char *w;

    for (q = (const unsigned char *)s; *q != '\0'; q++) {
        controls += *q < 0x20 || *q == 0x7F;
    }
    if (controls == 0) {
        return s;
    }
    copy = arena_alloc(a, strlen(s) + 3 * controls + 1);
    w = copy;
    for (q = (const unsigned char *)s; *q != '\0'; q++) {
        if (*q < 0x20 || *q == 0x7F) {
            snprintf(w, 5, "\\x%02X", (unsigned)*q);
            w += 4;
        } else {
            *w++ = (char)*q;
        }
    }
    *w = '\0';
    return copy;
}

/* FNV-1a. */
static size_t hash(const char *s)
{
    uint32_t h = UINT32_C(2166136261);

    for (; *s != '\0'; s++) {
        h ^= (unsigned char)*s;
        h *= UINT32_C(16777619);
    }
    return (size_t)h;
}

/*
 * OP-34: drops every entry equal to an earlier one, keeping the order, and
 * returns the new count. count is at most the length of the command line,
 * so the table size cannot overflow.
 */
static size_t dedup(struct arena *a, const char **items, size_t count)
{
    const char **table;
    size_t cap = 16;
    size_t kept = 0;
    size_t i;

    while (cap < 2 * count) {
        cap *= 2;
    }
    table = arena_calloc(a, cap, sizeof *table);
    for (i = 0; i < count; i++) {
        size_t slot = hash(items[i]) & (cap - 1);

        while (table[slot] != NULL && strcmp(table[slot], items[i]) != 0) {
            slot = (slot + 1) & (cap - 1);
        }
        if (table[slot] == NULL) {
            table[slot] = items[i];
            items[kept++] = items[i];
        }
    }
    return kept;
}

/*
 * Splits option id's value at sep into *items (OP-34, OP-35), deduplicated,
 * with room for one more entry. Returns NULL, or the reason the list is
 * ill-formed.
 */
static const char *split(struct parser *p, enum opt id, char sep,
                         const char ***items, size_t *count)
{
    const char *value = p->value[id];
    const char *s;
    const char **list;
    size_t n = 1;

    /* OP-92: a list with no entries is ill-formed. */
    if (value[0] == '\0') {
        return fmt(p->a, "option %s: the list is empty", specs[id].name);
    }
    for (s = value; *s != '\0'; s++) {
        n += *s == sep;
    }
    list = arena_alloc(p->a, (n + 1) * sizeof *list);
    n = 0;
    s = value;
    for (;;) {
        const char *end = strchr(s, sep);
        size_t len = end != NULL ? (size_t)(end - s) : strlen(s);

        /*
         * OP-92: an empty entry names nothing, so the list is ill-formed.
         * OP-93: anything else, spaces included, is part of the entry.
         */
        if (len == 0) {
            return fmt(p->a, "option %s: '%s' has an empty entry",
                       specs[id].name, shown(p->a, value));
        }
        list[n++] = arena_strndup(p->a, s, len);
        if (end == NULL) {
            break;
        }
        s = end + 1;
    }
    *items = list;
    *count = dedup(p->a, list, n);
    return NULL;
}

/* The option whose short form is c, or -1. */
static int find_short(char c)
{
    int k;

    for (k = 0; k < OPT_COUNT; k++) {
        if (specs[k].short_name != '\0' && specs[k].short_name == c) {
            return k;
        }
    }
    return -1;
}

/* The option whose long form is name[0..len), or -1. */
static int find_long(const char *name, size_t len)
{
    int k;

    for (k = 0; k < OPT_COUNT; k++) {
        if (strlen(specs[k].long_name) == len
            && strncmp(specs[k].long_name, name, len) == 0) {
            return k;
        }
    }
    return -1;
}

/*
 * Records option id, typed as spelled in the argument p->argv[p->i].
 * joined is the text after its '=', or NULL when it has none. at_end says
 * that the option ends its argument, so that a value may follow after
 * whitespace, as the next argument; reading it moves p->i on.
 */
static const char *take(struct parser *p, enum opt id, const char *spelled,
                        const char *joined, int at_end)
{
    const char *arg = p->argv[p->i];
    const char *value = NULL;

    /* OP-61: an option given twice makes the list ill-formed. */
    if (p->given[id]) {
        return fmt(p->a, "option %s is given twice", specs[id].name);
    }
    switch (specs[id].takes) {
    case TAKES_NOTHING:
        if (joined != NULL) {
            return fmt(p->a, "option %s takes no value", spelled);
        }
        break;
    case TAKES_VALUE:
        /* OP-37: "-t x" and "-t=x" are valid; "-tx" is not. */
        if (joined != NULL) {
            value = joined;
        } else if (!at_end) {
            return fmt(p->a, "'%s': %s takes its value after a space or '='",
                       shown(p->a, arg), spelled);
        } else if (p->i + 1 < p->argc) {
            value = p->argv[++p->i];
        } else {
            return fmt(p->a, "option %s needs a value", spelled);
        }
        break;
    case TAKES_TEXT:
        /*
         * OP-60: joined by '=', any text is accepted. OP-33: after
         * whitespace, the next argument is the text only if it does not
         * begin with '-'. Otherwise there is no text, and -e starts live
         * mode.
         */
        if (joined != NULL) {
            value = joined;
        } else if (at_end && p->i + 1 < p->argc
                   && p->argv[p->i + 1][0] != '-') {
            value = p->argv[++p->i];
        }
        break;
    }
    p->given[id] = 1;
    p->value[id] = value;
    if (id == OPT_RENDER) {
        p->render_at = p->bare_count;
    }
    return NULL;
}

/* "--name" or "--name=value". */
static const char *scan_long(struct parser *p)
{
    const char *name = p->argv[p->i] + 2;
    const char *eq = strchr(name, '=');
    size_t len = eq != NULL ? (size_t)(eq - name) : strlen(name);
    int id = find_long(name, len);
    const char *spelled;

    if (id < 0) {
        return fmt(p->a, "unknown option '--%s'",
                   shown(p->a, arena_strndup(p->a, name, len)));
    }
    spelled = fmt(p->a, "--%s", specs[id].long_name);
    return take(p, (enum opt)id, spelled, eq != NULL ? eq + 1 : NULL, 1);
}

/* "-x", or grouped short options such as "-ae" (OP-37). */
static const char *scan_short(struct parser *p)
{
    const char *arg = p->argv[p->i];
    size_t j;

    for (j = 1; arg[j] != '\0'; j++) {
        const char *rest = arg + j + 1;
        int id = find_short(arg[j]);
        char spelled[3];
        const char *reason;

        if (id < 0) {
            char c = arg[j];

            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
                || (c >= '0' && c <= '9')) {
                return fmt(p->a, "unknown option '-%c'", c);
            }
            return fmt(p->a, "unknown option in '%s'", shown(p->a, arg));
        }
        spelled[0] = '-';
        spelled[1] = arg[j];
        spelled[2] = '\0';
        reason = take(p, (enum opt)id, spelled, *rest == '=' ? rest + 1 : NULL,
                      *rest == '\0');
        if (reason != NULL) {
            return reason;
        }
        /* A value joined by '=' takes the rest of the argument. */
        if (*rest == '=') {
            break;
        }
    }
    return NULL;
}

/* Reads every argument: the options' syntax, and repeats (OP-61). */
static const char *scan(struct parser *p)
{
    for (p->i = 1; p->i < p->argc; p->i++) {
        const char *arg = p->argv[p->i];
        const char *reason = NULL;

        if (p->options_ended || arg[0] != '-' || arg[1] == '\0') {
            /*
             * OP-35: a bare argument is an input file; OP-22: "-" is
             * standard input. OP-92: an empty one names no file.
             */
            if (arg[0] == '\0') {
                return "an input file name is empty";
            }
            p->bare[p->bare_count++] = arg;
        } else if (strcmp(arg, "--") == 0) {
            /* OP-91: "--" ends the options; what follows is bare. */
            p->options_ended = 1;
        } else if (arg[1] == '-') {
            reason = scan_long(p);
        } else {
            reason = scan_short(p);
        }
        if (reason != NULL) {
            return reason;
        }
    }
    return NULL;
}

#define BIT(id) (1u << (id))
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

/* The options that shape rendering, which go with -r and with -e. */
#define RENDERING                                                         \
    (BIT(OPT_THEME) | BIT(OPT_ASK) | BIT(OPT_FONT) | BIT(OPT_PATH)        \
     | BIT(OPT_OUT) | BIT(OPT_WRAP) | BIT(OPT_CONFIG) | BIT(OPT_COLOR)    \
     | BIT(OPT_STATIC) | BIT(OPT_INIT))

/*
 * OP-90: which options go together is decided by the primary option, the
 * one that says what the run does. Each has a row here naming the options
 * it may be paired with; bare input files are an implied -r (OP-96). The
 * first row whose option was given is the run's primary option, so two
 * primary options together are reported against the earlier row.
 *
 * --init is not a primary option: it may be added to -r, -e and -l, and on
 * its own it needs no input file (OP-66, OP-69). Its row covers a run with
 * no other primary option, and lets it go with whatever -r may (OP-97).
 * With no primary option and no --init, there is no input file (OP-69).
 */
static const struct primary {
    enum opt id;
    unsigned pairs;         /* the options it may be paired with */
    const char *pairs_text; /* the same, for the message, or NULL */
} primaries[] = {
    /* Settled: -h allows no other arguments. */
    {OPT_HELP, 0, NULL},
    /* OP-69: --version stands alone, like -h. */
    {OPT_VERSION, 0, NULL},
    /* OP-65, OP-66, OP-90: -l with --config, -p, -w and --init only. */
    {OPT_LIST, BIT(OPT_CONFIG) | BIT(OPT_PATH) | BIT(OPT_WRAP) | BIT(OPT_INIT),
     "--config, -p/--path, -w/--wrap and --init"},
    /* -e is not allowed with -r, so not with bare files either (OP-96). */
    {OPT_EXAMPLE, RENDERING, NULL},
    {OPT_RENDER, RENDERING, NULL},
    {OPT_INIT, RENDERING & ~BIT(OPT_INIT), NULL},
};

/* How messages name option id; OPT_RENDER also stands for bare files. */
static const char *named(enum opt id)
{
    return id == OPT_RENDER ? "input files" : specs[id].name;
}

/* The rules on which arguments may go together (OP-90). */
static const char *check_combinations(struct parser *p)
{
    unsigned given = 0;
    size_t r;
    int k;

    for (k = 0; k < OPT_COUNT; k++) {
        if (p->given[k]) {
            given |= BIT(k);
        }
    }
    /* OP-96: bare input files are an implied -r. */
    if (p->bare_count > 0) {
        given |= BIT(OPT_RENDER);
    }
    for (r = 0; r < COUNT(primaries); r++) {
        const struct primary *pr = &primaries[r];
        unsigned others = given & ~BIT(pr->id);

        if ((given & BIT(pr->id)) == 0) {
            continue;
        }
        /* -h and --version allow no other arguments, "--" included. */
        if (pr->pairs == 0) {
            if (others != 0 || p->options_ended) {
                return fmt(p->a, "option %s must be used alone",
                           specs[pr->id].name);
            }
            return NULL;
        }
        for (k = 0; k < OPT_COUNT; k++) {
            if ((others & ~pr->pairs & BIT(k)) == 0) {
                continue;
            }
            if (pr->pairs_text != NULL) {
                return fmt(p->a, "option %s cannot be combined with %s, "
                                 "only with %s",
                           named(pr->id), named((enum opt)k), pr->pairs_text);
            }
            return fmt(p->a, "option %s cannot be combined with %s",
                       named(pr->id), named((enum opt)k));
        }
        return NULL;
    }
    /*
     * OP-69: an input file is required unless --init or -h, -l, -e or
     * --version is used.
     */
    return "no input file";
}

/* OP-46: a -f entry is "NAME" or "NAME:LAYOUT". */
static const char *parse_font(struct parser *p, const char *entry,
                              struct args_font *font)
{
    const char *colon = strchr(entry, ':');
    int k;

    font->name = entry;
    font->layout = ARGS_LAYOUT_UNSET;
    if (colon == NULL) {
        return NULL;
    }
    /* OP-92: an entry with no name names no font. */
    if (colon == entry) {
        return fmt(p->a, "option -f/--font: '%s' has no font name",
                   shown(p->a, entry));
    }
    font->name = arena_strndup(p->a, entry, (size_t)(colon - entry));
    /*
     * OP-48: the layouts. OP-46: a font name cannot contain a colon, so
     * everything after the first one is the layout. OP-94: any other
     * layout is ill-formed.
     */
    for (k = ARGS_LAYOUT_FULL; k <= ARGS_LAYOUT_DEFAULT; k++) {
        if (strcmp(colon + 1, layout_names[k]) == 0) {
            font->layout = (enum args_layout)k;
            return NULL;
        }
    }
    return fmt(p->a,
               "option -f/--font: in '%s', the layout must be full, kern, "
               "smush or default",
               shown(p->a, entry));
}

/* OP-39: -l's types. OP-94: any other type is ill-formed. */
static const char *parse_list_types(struct parser *p, unsigned *list)
{
    const char **types;
    size_t n;
    size_t k;
    const char *reason = split(p, OPT_LIST, ',', &types, &n);

    if (reason != NULL) {
        return reason;
    }
    *list = 0;
    for (k = 0; k < n; k++) {
        if (strcmp(types[k], "font") == 0 || strcmp(types[k], "fonts") == 0) {
            *list |= ARGS_LIST_FONTS;
        } else if (strcmp(types[k], "theme") == 0
                   || strcmp(types[k], "themes") == 0) {
            *list |= ARGS_LIST_THEMES;
        } else if (strcmp(types[k], "all") == 0) {
            *list |= ARGS_LIST_FONTS | ARGS_LIST_THEMES;
        } else {
            return fmt(p->a,
                       "option -l/--list: '%s' is not font, fonts, theme, "
                       "themes or all",
                       shown(p->a, types[k]));
        }
    }
    return NULL;
}

/* OP-32: --color's values. OP-94: any other value is ill-formed. */
static const char *parse_color(struct parser *p, enum args_color *color)
{
    const char *v = p->value[OPT_COLOR];

    if (strcmp(v, "auto") == 0) {
        *color = ARGS_COLOR_AUTO;
    } else if (strcmp(v, "always") == 0) {
        *color = ARGS_COLOR_ALWAYS;
    } else if (strcmp(v, "never") == 0) {
        *color = ARGS_COLOR_NEVER;
    } else {
        return fmt(p->a, "option --color: '%s' is not auto, always or never",
                   shown(p->a, v));
    }
    return NULL;
}

/* A single file name, for -o and --config. OP-92: it must not be empty. */
static const char *file_name(struct parser *p, enum opt id, const char **out)
{
    if (p->value[id][0] == '\0') {
        return fmt(p->a, "option %s: the file name is empty", specs[id].name);
    }
    *out = p->value[id];
    return NULL;
}

/*
 * The input files: bare arguments and -r's list, in the order given. OP-95:
 * a file named again is dropped, as in a list (OP-34).
 */
static const char *collect_inputs(struct parser *p, struct options *o)
{
    const char **render = NULL;
    size_t render_count = 0;
    size_t n = 0;
    size_t k;

    if (p->given[OPT_RENDER]) {
        const char *reason =
            split(p, OPT_RENDER, ',', &render, &render_count);

        if (reason != NULL) {
            return reason;
        }
    }
    o->inputs =
        arena_alloc(p->a, (p->bare_count + render_count) * sizeof *o->inputs);
    for (k = 0; k < p->render_at; k++) {
        o->inputs[n++] = p->bare[k];
    }
    for (k = 0; k < render_count; k++) {
        o->inputs[n++] = render[k];
    }
    for (k = p->render_at; k < p->bare_count; k++) {
        o->inputs[n++] = p->bare[k];
    }
    o->input_count = dedup(p->a, o->inputs, n);
    return NULL;
}

/* Turns the options' values into *o. */
static const char *fill(struct parser *p, struct options *o)
{
    const char *reason = NULL;

    o->help = p->given[OPT_HELP];
    o->version = p->given[OPT_VERSION];
    o->static_mode = p->given[OPT_STATIC];
    o->init = p->given[OPT_INIT];
    o->example = p->given[OPT_EXAMPLE];
    o->example_text = p->value[OPT_EXAMPLE];

    /* Settled: -a acts as "ask" appended to -t's list, or as -t ask. */
    o->ask = p->given[OPT_ASK];
    if (p->given[OPT_THEME]) {
        reason = split(p, OPT_THEME, ',', &o->themes, &o->theme_count);
    } else if (o->ask) {
        o->themes = arena_alloc(p->a, sizeof *o->themes);
    }
    if (reason == NULL && o->ask) {
        o->themes[o->theme_count++] = "ask";
        o->theme_count = dedup(p->a, o->themes, o->theme_count);
    }

    if (reason == NULL && p->given[OPT_FONT]) {
        const char **entries;
        size_t k;

        reason = split(p, OPT_FONT, ',', &entries, &o->font_count);
        if (reason == NULL) {
            o->fonts = arena_alloc(p->a, o->font_count * sizeof *o->fonts);
        }
        for (k = 0; reason == NULL && k < o->font_count; k++) {
            reason = parse_font(p, entries[k], &o->fonts[k]);
        }
    }
    /* OP-35: -p separates paths with ':', every other list with ','. */
    if (reason == NULL && p->given[OPT_PATH]) {
        reason = split(p, OPT_PATH, ':', &o->paths, &o->path_count);
    }
    if (reason == NULL && p->given[OPT_WRAP]) {
        reason = split(p, OPT_WRAP, ',', &o->wrap, &o->wrap_count);
    }
    if (reason == NULL && p->given[OPT_LIST]) {
        reason = parse_list_types(p, &o->list);
    }
    if (reason == NULL && p->given[OPT_COLOR]) {
        reason = parse_color(p, &o->color);
    }
    if (reason == NULL && p->given[OPT_OUT]) {
        reason = file_name(p, OPT_OUT, &o->out);
    }
    if (reason == NULL && p->given[OPT_CONFIG]) {
        reason = file_name(p, OPT_CONFIG, &o->config);
    }
    if (reason == NULL) {
        reason = collect_inputs(p, o);
    }
    return reason;
}

const char *args_parse(struct options *o, int argc, const char *const *argv,
                       struct arena *a)
{
    struct parser p;
    const char *reason;

    memset(o, 0, sizeof *o);
    memset(&p, 0, sizeof p);
    p.a = a;
    p.argc = argc < 1 ? 1 : argc;
    p.argv = argv;
    p.bare = arena_alloc(a, (size_t)p.argc * sizeof *p.bare);

    reason = scan(&p);
    if (reason == NULL) {
        reason = check_combinations(&p);
    }
    if (reason == NULL) {
        reason = fill(&p, o);
    }
    return reason;
}

/*
 * The help message. Its usage lines are the primary options (OP-90). Every
 * line fits in 80 columns; tests/golden/help keeps a copy of it.
 */
static const char help[] =
    "Usage: marcii [OPTION]... FILE...\n"
    "  or:  marcii [OPTION]... -e [TEXT]\n"
    "  or:  marcii -l TYPES [--config FILE] [-p DIRS] [-w MODES]\n"
    "  or:  marcii --init\n"
    "  or:  marcii -h | --version\n"
    "Render Markdown as large ASCII-art text with FIGlet fonts. A FILE of -\n"
    "reads standard input, and --init may be added to the first three forms.\n"
    "\n"
    "  -r, --render FILES    input files, rendered back to back, like FILE\n"
    "  -e, --example [TEXT]  render TEXT instead of a file; with no TEXT,\n"
    "                        type text: Ctrl+D renders it, Ctrl+C quits\n"
    "  -l, --list TYPES      list fonts, themes or all\n"
    "  -t, --theme THEMES    themes, in fallback order; may name ask,\n"
    "                        default or none\n"
    "  -a, --ask             ask for a theme, after any -t themes\n"
    "  -f, --font FONTS      the default font, then its fallbacks; may name\n"
    "                        ask or default; NAME:LAYOUT sets a layout:\n"
    "                        full, kern, smush or default\n"
    "  -p, --path DIRS       font folders to search instead of the config's,\n"
    "                        separated by ':'\n"
    "  -w, --wrap MODES      word, char, chop or none, or a combination such\n"
    "                        as chop,word,60, where a number sets the width\n"
    "  -o, --out FILE        also write the output to FILE, without color\n"
    "      --color WHEN      auto, always or never\n"
    "      --static          skip pauses, as when the output is not a\n"
    "                        terminal\n"
    "      --config FILE     read the settings from FILE\n"
    "      --init            create the config folder and its default files\n"
    "  -h, --help            print this help\n"
    "      --version         print the version\n"
    "\n"
    "Commas alone separate the entries of a list, as in -t dark,light. A\n"
    "value follows its option after a space or '=', as in -t dark or\n"
    "-t=dark; -e takes the next argument as its TEXT only if it does not\n"
    "begin with '-'.\n"
    "\n"
    "Settings are read from $XDG_CONFIG_HOME/marcii/config.yaml, or\n"
    "~/.config/marcii/config.yaml.\n";

const char *args_help(void)
{
    return help;
}
