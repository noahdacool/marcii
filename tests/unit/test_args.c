/*
 * Unit tests for src/args.c: the command line (SPEC.md § Command-line
 * interface; OP-22, OP-33 to OP-37, OP-39, OP-46, OP-48, OP-60, OP-61,
 * OP-64 to OP-66, OP-69, and the open points OP-90 to OP-96).
 *
 * Two tables drive the tests. Each accepted argument list is checked
 * against a dump of the options it gives, and each rejected one against
 * the reason args_parse returns. Every case's name gives the spec point it
 * checks.
 */
#include <stdio.h>
#include <string.h>

#include "args.h"
#include "unit.h"

#define MAX_ARGS 24

/*
 * An argument list, without argv[0]: the entries before the first NULL.
 * Unused entries are NULL.
 */
struct case_args {
    const char *v[MAX_ARGS];
};

struct accept_case {
    const char *name;
    struct case_args args;
    const char *want; /* the dump of the options; see dump() */
};

struct reject_case {
    const char *name;
    struct case_args args;
    const char *want; /* the reason */
};

#define ARGS(...) {{__VA_ARGS__}}

static const struct accept_case accepted[] = {
    /* Input files. */
    {"OP-35: a bare argument is an input file", ARGS("notes.md"),
     "inputs=[notes.md]"},
    {"OP-35: bare arguments, as a shell wildcard gives them, are input "
     "files, in order",
     ARGS("a.md", "b.md", "c.md"), "inputs=[a.md|b.md|c.md]"},
    {"OP-22: - is standard input", ARGS("-"), "inputs=[-]"},
    {"OP-35: a bare argument is not split at commas", ARGS("a,b.md"),
     "inputs=[a,b.md]"},
    {"Settled: -r gives input files, split at commas (OP-34)",
     ARGS("-r", "a.md,b.md"), "inputs=[a.md|b.md]"},
    {"Settled: -r's files and bare arguments keep the command line's order",
     ARGS("x.md", "-r", "a.md,b.md", "y.md"), "inputs=[x.md|a.md|b.md|y.md]"},
    {"Settled: -r may name standard input", ARGS("--render=-,a.md"),
     "inputs=[-|a.md]"},
    {"OP-34: a file named again in -r's list is ignored",
     ARGS("-r", "a.md,b.md,a.md"), "inputs=[a.md|b.md]"},
    {"OP-95: a bare file named again is ignored; the first place counts",
     ARGS("title.md", "a.md", "title.md", "b.md"),
     "inputs=[title.md|a.md|b.md]"},
    {"OP-95: a file in -r's list and as a bare argument is rendered once",
     ARGS("-r", "a.md,b.md", "a.md"), "inputs=[a.md|b.md]"},
    {"OP-35: options and bare arguments may come in any order",
     ARGS("a.md", "-t", "dark", "b.md"), "themes=[dark] inputs=[a.md|b.md]"},

    /* Themes. */
    {"Settled: -t gives themes in fallback order",
     ARGS("-t", "dark,light", "x.md"), "themes=[dark|light] inputs=[x.md]"},
    {"OP-34: a theme named again is ignored",
     ARGS("-t", "dark,light,dark", "x.md"),
     "themes=[dark|light] inputs=[x.md]"},
    {"Settled: -t may name ask, default and none",
     ARGS("-t", "ask,default,none", "x.md"),
     "themes=[ask|default|none] inputs=[x.md]"},
    {"Settled: -a is the same as -t ask", ARGS("-a", "x.md"),
     "themes=[ask] ask inputs=[x.md]"},
    {"Settled: with -t, -a acts as ask appended to its list",
     ARGS("-t", "dark,light", "-a", "x.md"),
     "themes=[dark|light|ask] ask inputs=[x.md]"},
    {"Settled: -a appends ask even when it comes before -t",
     ARGS("--ask", "--theme", "dark", "x.md"),
     "themes=[dark|ask] ask inputs=[x.md]"},
    {"OP-34: -a's ask is a duplicate when -t already names ask",
     ARGS("-t", "ask,dark", "-a", "x.md"),
     "themes=[ask|dark] ask inputs=[x.md]"},

    /* Fonts. */
    {"Settled: -f gives fonts in fallback order",
     ARGS("-f", "Big,Standard", "x.md"),
     "fonts=[Big|Standard] inputs=[x.md]"},
    {"OP-46: a font in -f takes a layout after a colon",
     ARGS("-f", "Big:full,Standard", "x.md"),
     "fonts=[Big:full|Standard] inputs=[x.md]"},
    {"OP-48: the layouts are full, kern, smush and default",
     ARGS("-f", "a:full,b:kern,c:smush,d:default", "x.md"),
     "fonts=[a:full|b:kern|c:smush|d:default] inputs=[x.md]"},
    {"Settled: -f may name ask and default, which may carry a layout "
     "(OP-49)",
     ARGS("-f", "ask,default:kern", "x.md"),
     "fonts=[ask|default:kern] inputs=[x.md]"},
    {"OP-93: a font name may contain spaces", ARGS("-f", "Slant Relief:full",
                                                   "x.md"),
     "fonts=[Slant Relief:full] inputs=[x.md]"},
    {"OP-34: a font named again is ignored",
     ARGS("-f", "Big,Small,Big", "x.md"), "fonts=[Big|Small] inputs=[x.md]"},

    /* Paths. */
    {"OP-35: -p separates paths with ':'",
     ARGS("-p", "~/fonts:/usr/share/figlet", "x.md"),
     "paths=[~/fonts|/usr/share/figlet] inputs=[x.md]"},
    {"OP-35: -p does not split at commas", ARGS("-p", "a,b:c", "x.md"),
     "paths=[a,b|c] inputs=[x.md]"},
    {"OP-34: a path named again is ignored", ARGS("-p", "a:b:a", "x.md"),
     "paths=[a|b] inputs=[x.md]"},

    /* Other options with values. */
    {"Settled: -o gives the output file", ARGS("-o", "out.txt", "x.md"),
     "inputs=[x.md] out=[out.txt]"},
    {"OP-14, OP-38: --config gives the config file",
     ARGS("--config", "my.yaml", "x.md"), "inputs=[x.md] config=[my.yaml]"},
    {"OP-32, OP-38: --color=auto", ARGS("--color=auto", "x.md"),
     "inputs=[x.md] color=auto"},
    {"OP-32, OP-38: --color always", ARGS("--color", "always", "x.md"),
     "inputs=[x.md] color=always"},
    {"OP-32, OP-38: --color=never", ARGS("--color=never", "x.md"),
     "inputs=[x.md] color=never"},
    {"Wrapping: -w's modes are split at commas and kept as typed (OP-28)",
     ARGS("-w", "chop,word,80", "x.md"), "inputs=[x.md] wrap=[chop|word|80]"},
    {"OP-34: a wrap mode named again is ignored",
     ARGS("-w", "word,80,word", "x.md"), "inputs=[x.md] wrap=[word|80]"},
    {"OP-64: --static", ARGS("--static", "x.md"), "inputs=[x.md] static"},

    /* -l. */
    {"OP-39: -l font lists fonts", ARGS("-l", "font"), "list=fonts"},
    {"OP-39: -l fonts lists fonts", ARGS("--list=fonts"), "list=fonts"},
    {"OP-39: -l theme lists themes", ARGS("-l", "theme"), "list=themes"},
    {"OP-39: -l themes lists themes", ARGS("-l=themes"), "list=themes"},
    {"OP-39: -l all lists fonts and themes", ARGS("-l", "all"),
     "list=fonts+themes"},
    {"OP-39: -l fonts,themes lists both", ARGS("-l", "themes,fonts"),
     "list=fonts+themes"},
    {"OP-65: -l may be combined with --config and -p",
     ARGS("-l", "fonts", "--config", "c.yaml", "-p", "a:b"),
     "paths=[a|b] config=[c.yaml] list=fonts"},
    {"OP-66: -l may be combined with --init", ARGS("--init", "-l", "themes"),
     "list=themes init"},
    {"OP-90: -l may be combined with -w", ARGS("-l", "fonts", "-w", "60"),
     "wrap=[60] list=fonts"},
    {"OP-90: -l with every option it may be paired with",
     ARGS("-l", "all", "--config", "c.yaml", "-p", "a", "-w", "60", "--init"),
     "paths=[a] config=[c.yaml] wrap=[60] list=fonts+themes init"},

    /* -e. */
    {"OP-33: after whitespace, -e's text is the next argument",
     ARGS("-e", "hello"), "example=[hello]"},
    {"OP-33: -e's text may contain spaces", ARGS("-e", "Hello, world"),
     "example=[Hello, world]"},
    {"OP-40: -e with no text starts live mode", ARGS("-e"), "example"},
    {"OP-33: an argument beginning with - is not -e's text",
     ARGS("-e", "-a"), "themes=[ask] ask example"},
    {"OP-33: --example follows the same rule",
     ARGS("--example", "hello"), "example=[hello]"},
    {"OP-33: --example with no text starts live mode",
     ARGS("--example", "--static"), "static example"},
    {"OP-60: joined by =, -e takes text beginning with -",
     ARGS("-e=-hello"), "example=[-hello]"},
    {"OP-60: joined by =, --example takes text beginning with -",
     ARGS("--example=-hello"), "example=[-hello]"},
    {"OP-60: joined by =, -e takes an empty text", ARGS("-e="),
     "example=[]"},
    {"OP-33: an empty next argument is -e's text, as it does not begin "
     "with -",
     ARGS("-e", ""), "example=[]"},
    {"OP-37: -e at the end of a group takes the next argument as its text",
     ARGS("-ae", "hello"), "themes=[ask] ask example=[hello]"},
    {"OP-33: -e inside a group has no text", ARGS("-ea"),
     "themes=[ask] ask example"},
    {"OP-60: -e=TEXT may end a group", ARGS("-ae=-x"),
     "themes=[ask] ask example=[-x]"},
    {"OP-33: -e inside a group has no text, so the next argument goes to "
     "the option that ends the group",
     ARGS("-eat", "dark"), "themes=[dark|ask] ask example"},

    /* Option forms (OP-37). */
    {"OP-37: --theme x", ARGS("--theme", "dark", "x.md"),
     "themes=[dark] inputs=[x.md]"},
    {"OP-37: --theme=x", ARGS("--theme=dark", "x.md"),
     "themes=[dark] inputs=[x.md]"},
    {"OP-37: -t x", ARGS("-t", "dark", "x.md"),
     "themes=[dark] inputs=[x.md]"},
    {"OP-37: -t=x", ARGS("-t=dark", "x.md"), "themes=[dark] inputs=[x.md]"},
    {"OP-37: short flags may be grouped", ARGS("-ae"),
     "themes=[ask] ask example"},
    {"OP-37: an option that takes a value may end a group, before its value",
     ARGS("-at", "dark", "x.md"), "themes=[dark|ask] ask inputs=[x.md]"},
    {"OP-37: an option that takes a value may end a group, with =",
     ARGS("-at=dark", "x.md"), "themes=[dark|ask] ask inputs=[x.md]"},
    {"OP-37: after whitespace, a value may begin with -",
     ARGS("-o", "-out.txt", "x.md"), "inputs=[x.md] out=[-out.txt]"},
    {"OP-37: a value after = keeps any later =",
     ARGS("--out=a=b.txt", "x.md"), "inputs=[x.md] out=[a=b.txt]"},

    /* --, -h, --version, --init. */
    {"OP-91: -- ends the options", ARGS("--", "-notes.md"),
     "inputs=[-notes.md]"},
    {"OP-91: after --, an option's name is an input file",
     ARGS("-t", "dark", "--", "-a", "--static"),
     "themes=[dark] inputs=[-a|--static]"},
    {"OP-91: -- may end an argument list that needs no file",
     ARGS("--init", "--"), "init"},
    {"Settled: -h prints usage", ARGS("-h"), "help"},
    {"Settled: --help prints usage", ARGS("--help"), "help"},
    {"OP-38, OP-69: --version needs no input file", ARGS("--version"),
     "version"},
    {"OP-66, OP-69: --init needs no input file", ARGS("--init"), "init"},
    {"OP-66: --init may be combined with other options",
     ARGS("--init", "-t", "dark", "x.md"),
     "themes=[dark] inputs=[x.md] init"},
    {"OP-66: --init may be combined with -e", ARGS("-e", "hi", "--init"),
     "example=[hi] init"},
    {"OP-69: with --init, no input file is required",
     ARGS("--init", "-t", "dark"), "themes=[dark] init"},
    {"OP-66, OP-69: --init on its own may go with what -r may (OP-97)",
     ARGS("--init", "-o", "out.txt", "--static", "--color=never"),
     "out=[out.txt] color=never static init"},
    {"OP-90: -r may be paired with -w", ARGS("-r", "x.md", "-w", "word,60"),
     "inputs=[x.md] wrap=[word|60]"},
    {"OP-90: -e may be paired with every option that shapes rendering",
     ARGS("-e", "hi", "-t", "a", "-a", "-f", "b", "-p", "c", "-o", "d", "-w",
          "e", "--config", "f", "--color=always", "--static", "--init"),
     "themes=[a|ask] ask fonts=[b] paths=[c] out=[d] config=[f] color=always "
     "wrap=[e] static example=[hi] init"},

    /* Everything at once. */
    {"Command-line interface: every option that renders, together",
     ARGS("-t", "a,b", "-f", "Big:full", "-p", "p1:p2", "-o", "out.txt",
          "--color=never", "-w", "word", "--static", "--config", "c.yaml",
          "x.md", "-r", "y.md"),
     "themes=[a|b] fonts=[Big:full] paths=[p1|p2] inputs=[x.md|y.md] "
     "out=[out.txt] config=[c.yaml] color=never wrap=[word] static"},
};

static const struct reject_case rejected[] = {
    /* Option forms (OP-37). */
    {"OP-37: -tx is ill-formed", ARGS("-tdark", "x.md"),
     "'-tdark': -t takes its value after a space or '='"},
    {"OP-37: an option that takes a value cannot be inside a group",
     ARGS("-ta", "x.md"), "'-ta': -t takes its value after a space or '='"},
    {"OP-37: an option that takes a value needs one", ARGS("-t"),
     "option -t needs a value"},
    {"OP-37: a long option that takes a value needs one",
     ARGS("x.md", "--theme"), "option --theme needs a value"},
    {"OP-37: a value cannot be joined to an option that takes none",
     ARGS("--ask=yes", "x.md"), "option --ask takes no value"},
    {"OP-37: a short option that takes no value cannot have one",
     ARGS("-a=yes", "x.md"), "option -a takes no value"},
    {"OP-37: an empty value joined by = is still a value",
     ARGS("--version="), "option --version takes no value"},
    {"OP-36: an unknown short option is ill-formed", ARGS("-x", "x.md"),
     "unknown option '-x'"},
    {"OP-36: an unknown option in a group is ill-formed", ARGS("-ax", "x.md"),
     "unknown option '-x'"},
    {"OP-36: an unknown long option is ill-formed", ARGS("--foo=bar"),
     "unknown option '--foo'"},
    {"OP-36: long options are not abbreviated", ARGS("--them", "x", "x.md"),
     "unknown option '--them'"},
    {"OP-36: option names are case-sensitive", ARGS("--Theme=x", "x.md"),
     "unknown option '--Theme'"},
    {"OP-36: a short option that is not ASCII is named by its argument",
     ARGS("-\xC3\xA9", "x.md"), "unknown option in '-\xC3\xA9'"},
    {"OP-37: --static has no short form (OP-64)", ARGS("-s", "x.md"),
     "unknown option '-s'"},
    {"OP-37: a - inside a group is named by its argument",
     ARGS("-a-t", "x", "x.md"), "unknown option in '-a-t'"},

    /* Repeated options (OP-61). */
    {"OP-61: an option given twice is ill-formed",
     ARGS("-t", "a", "-t", "b", "x.md"), "option -t/--theme is given twice"},
    {"OP-61: the short and long forms are the same option",
     ARGS("-t", "a", "--theme=b", "x.md"), "option -t/--theme is given twice"},
    {"OP-61: an option repeated in a group", ARGS("-aa", "x.md"),
     "option -a/--ask is given twice"},
    {"OP-61: an option given twice with the same value",
     ARGS("-w", "word", "-w", "word", "x.md"),
     "option -w/--wrap is given twice"},
    {"OP-61: -r given twice", ARGS("-r", "a.md", "-r", "b.md"),
     "option -r/--render is given twice"},
    {"OP-61: -e given twice, once with no text", ARGS("-e", "-e", "hi"),
     "option -e/--example is given twice"},
    {"OP-61: --static given twice", ARGS("--static", "x.md", "--static"),
     "option --static is given twice"},
    {"OP-61: --init given twice", ARGS("--init", "--init"),
     "option --init is given twice"},
    {"OP-61: --version given twice", ARGS("--version", "--version"),
     "option --version is given twice"},
    {"OP-61: -h given twice", ARGS("-h", "--help"),
     "option -h/--help is given twice"},

    /* Combinations. */
    {"Settled: -h allows no input file", ARGS("-h", "x.md"),
     "option -h/--help must be used alone"},
    {"Settled: -h allows no other option", ARGS("--init", "-h"),
     "option -h/--help must be used alone"},
    {"Settled: -h allows no other option in its group", ARGS("-ha"),
     "option -h/--help must be used alone"},
    {"Settled: -h allows no --", ARGS("-h", "--"),
     "option -h/--help must be used alone"},
    {"Settled: -h and --version together", ARGS("-h", "--version"),
     "option -h/--help must be used alone"},
    {"OP-69: --version allows no input file", ARGS("--version", "x.md"),
     "option --version must be used alone"},
    {"OP-69: --version allows no other option",
     ARGS("--version", "--init"), "option --version must be used alone"},
    {"OP-65: -l cannot be combined with -t", ARGS("-l", "fonts", "-t", "x"),
     "option -l/--list cannot be combined with -t/--theme, only with "
     "--config, -p/--path, -w/--wrap and --init"},
    {"OP-65: -l cannot be combined with -a in a group",
     ARGS("-al", "fonts"),
     "option -l/--list cannot be combined with -a/--ask, only with "
     "--config, -p/--path, -w/--wrap and --init"},
    {"OP-65: -l cannot be combined with -e", ARGS("-e", "-l", "fonts"),
     "option -l/--list cannot be combined with -e/--example, only with "
     "--config, -p/--path, -w/--wrap and --init"},
    {"OP-65: -l cannot be combined with --static",
     ARGS("-l", "fonts", "--static"),
     "option -l/--list cannot be combined with --static, only with "
     "--config, -p/--path, -w/--wrap and --init"},
    {"OP-90: -l cannot be combined with input files",
     ARGS("-l", "fonts", "x.md"),
     "option -l/--list cannot be combined with input files, only with "
     "--config, -p/--path, -w/--wrap and --init"},
    {"OP-90: -l cannot be combined with -r", ARGS("-l", "fonts", "-r", "x.md"),
     "option -l/--list cannot be combined with input files, only with "
     "--config, -p/--path, -w/--wrap and --init"},
    {"Settled: -e is not allowed with -r", ARGS("-e", "hi", "-r", "x.md"),
     "option -e/--example cannot be combined with input files"},
    {"OP-96: -e is not allowed with a bare input file",
     ARGS("-e", "hi", "x.md"),
     "option -e/--example cannot be combined with input files"},
    {"OP-96: -e in live mode is not allowed with a bare input file",
     ARGS("x.md", "-e"),
     "option -e/--example cannot be combined with input files"},
    {"OP-33, OP-96: -e inside a group has no text, so the next argument "
     "is an input file",
     ARGS("-ea", "hello"),
     "option -e/--example cannot be combined with input files"},
    {"OP-33, OP-96: after -e, - is standard input, not -e's text",
     ARGS("-e", "-"),
     "option -e/--example cannot be combined with input files"},
    {"OP-69: an input file is required", ARGS(NULL), "no input file"},
    {"OP-69: an input file is required with -t", ARGS("-t", "dark"),
     "no input file"},
    {"OP-69: an input file is required with -o and --static",
     ARGS("-o", "out.txt", "--static"), "no input file"},
    {"OP-69, OP-91: -- alone gives no input file", ARGS("--"),
     "no input file"},

    /* Values. */
    {"OP-92: an empty entry in a list is ill-formed",
     ARGS("-t", "a,,b", "x.md"),
     "option -t/--theme: 'a,,b' has an empty entry"},
    {"OP-92: a list ending in a comma is ill-formed",
     ARGS("-w", "word,", "x.md"),
     "option -w/--wrap: 'word,' has an empty entry"},
    {"OP-92: an empty list is ill-formed", ARGS("--theme=", "x.md"),
     "option -t/--theme: the list is empty"},
    {"OP-92: an empty path is ill-formed", ARGS("-p", "a::b", "x.md"),
     "option -p/--path: 'a::b' has an empty entry"},
    {"OP-92: an empty file in -r's list is ill-formed", ARGS("-r", ",a.md"),
     "option -r/--render: ',a.md' has an empty entry"},
    {"OP-92: an empty -l list is ill-formed", ARGS("-l", ""),
     "option -l/--list: the list is empty"},
    {"OP-92: a list of one comma is ill-formed", ARGS("-p", ":", "x.md"),
     "option -p/--path: ':' has an empty entry"},
    {"OP-92: a font with a layout but no name is ill-formed",
     ARGS("-f", "Big,:full", "x.md"),
     "option -f/--font: ':full' has no font name"},
    {"OP-92: an empty bare argument is ill-formed", ARGS("x.md", ""),
     "an input file name is empty"},
    {"OP-92: an empty -o file name is ill-formed", ARGS("-o", "", "x.md"),
     "option -o/--out: the file name is empty"},
    {"OP-92: an empty --config file name is ill-formed",
     ARGS("--config=", "x.md"), "option --config: the file name is empty"},
    {"OP-94: a layout other than full, kern, smush or default",
     ARGS("-f", "Big:wide", "x.md"),
     "option -f/--font: in 'Big:wide', the layout must be full, kern, smush "
     "or default"},
    {"OP-94: an empty layout", ARGS("-f", "Big:", "x.md"),
     "option -f/--font: in 'Big:', the layout must be full, kern, smush or "
     "default"},
    {"OP-46, OP-94: a font name cannot contain a colon",
     ARGS("-f", "a:b:full", "x.md"),
     "option -f/--font: in 'a:b:full', the layout must be full, kern, smush "
     "or default"},
    {"OP-94: layouts are written in lowercase", ARGS("-f", "Big:Full", "x.md"),
     "option -f/--font: in 'Big:Full', the layout must be full, kern, smush "
     "or default"},
    {"OP-94: --color other than auto, always or never",
     ARGS("--color=sometimes", "x.md"),
     "option --color: 'sometimes' is not auto, always or never"},
    {"OP-94: an empty --color", ARGS("--color=", "x.md"),
     "option --color: '' is not auto, always or never"},
    {"OP-94: -l other than font, fonts, theme, themes or all",
     ARGS("-l", "fonts,colors"),
     "option -l/--list: 'colors' is not font, fonts, theme, themes or all"},
    {"OP-73: a reason quoting a control character stays one line",
     ARGS("-l", "a\nb"),
     "option -l/--list: 'a\\x0Ab' is not font, fonts, theme, themes or all"},
};

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

/* Appends s to buf, which holds size bytes, cutting it short if needed. */
static void put(char *buf, size_t size, const char *s)
{
    size_t len = strlen(buf);

    if (len + 1 < size) {
        snprintf(buf + len, size - len, "%s", s);
    }
}

/* Appends " name=[a|b|c]" for a list that was given. */
static void put_list(char *buf, size_t size, const char *name,
                     const char **items, size_t count)
{
    size_t k;

    if (count == 0) {
        return;
    }
    put(buf, size, " ");
    put(buf, size, name);
    put(buf, size, "=[");
    for (k = 0; k < count; k++) {
        if (k > 0) {
            put(buf, size, "|");
        }
        put(buf, size, items[k]);
    }
    put(buf, size, "]");
}

/* Appends " name=[value]" for a value that was given. */
static void put_value(char *buf, size_t size, const char *name,
                      const char *value)
{
    if (value != NULL) {
        put(buf, size, " ");
        put(buf, size, name);
        put(buf, size, "=[");
        put(buf, size, value);
        put(buf, size, "]");
    }
}

static void put_flag(char *buf, size_t size, const char *name, int set)
{
    if (set) {
        put(buf, size, " ");
        put(buf, size, name);
    }
}

/*
 * Writes the options as one line, naming only what was given: lists as
 * name=[a|b], values as name=[v], flags as their names.
 */
static void dump(const struct options *o, char *buf, size_t size)
{
    static const char *const layouts[] = {"", ":full", ":kern", ":smush",
                                          ":default"};
    static const char *const colors[] = {NULL, "auto", "always", "never"};
    size_t k;

    buf[0] = '\0';
    put_list(buf, size, "themes", o->themes, o->theme_count);
    put_flag(buf, size, "ask", o->ask);
    if (o->font_count > 0) {
        put(buf, size, " fonts=[");
        for (k = 0; k < o->font_count; k++) {
            if (k > 0) {
                put(buf, size, "|");
            }
            put(buf, size, o->fonts[k].name);
            put(buf, size, layouts[o->fonts[k].layout]);
        }
        put(buf, size, "]");
    }
    put_list(buf, size, "paths", o->paths, o->path_count);
    put_list(buf, size, "inputs", o->inputs, o->input_count);
    put_value(buf, size, "out", o->out);
    put_value(buf, size, "config", o->config);
    if (o->color != ARGS_COLOR_UNSET) {
        put(buf, size, " color=");
        put(buf, size, colors[o->color]);
    }
    put_list(buf, size, "wrap", o->wrap, o->wrap_count);
    if (o->list != 0) {
        put(buf, size, " list=");
        put(buf, size, (o->list & ARGS_LIST_FONTS) ? "fonts" : "");
        put(buf, size, o->list == (ARGS_LIST_FONTS | ARGS_LIST_THEMES)
                           ? "+"
                           : "");
        put(buf, size, (o->list & ARGS_LIST_THEMES) ? "themes" : "");
    }
    put_flag(buf, size, "static", o->static_mode);
    if (o->example) {
        put(buf, size, " example");
        if (o->example_text != NULL) {
            put(buf, size, "=[");
            put(buf, size, o->example_text);
            put(buf, size, "]");
        }
    }
    put_flag(buf, size, "help", o->help);
    put_flag(buf, size, "version", o->version);
    put_flag(buf, size, "init", o->init);
    /* Drop the leading space. */
    if (buf[0] == ' ') {
        memmove(buf, buf + 1, strlen(buf));
    }
}

/* Fills argv with "marcii" and the case's arguments; returns argc. */
static int make_argv(const struct case_args *args, const char **argv)
{
    int argc = 0;

    argv[argc++] = "marcii";
    while (argc - 1 < MAX_ARGS && args->v[argc - 1] != NULL) {
        argv[argc] = args->v[argc - 1];
        argc++;
    }
    argv[argc] = NULL;
    return argc;
}

/* Prints the case's arguments under a failed check. */
static void detail_args(const struct case_args *args)
{
    int k;

    for (k = 0; k < MAX_ARGS && args->v[k] != NULL; k++) {
        char label[16];

        snprintf(label, sizeof label, "argv[%d]", k + 1);
        unit_detail_string(label, args->v[k]);
    }
}

static void test_accepted(struct unit *u)
{
    size_t c;

    for (c = 0; c < COUNT(accepted); c++) {
        const struct accept_case *t = &accepted[c];
        const char *argv[MAX_ARGS + 2];
        int argc = make_argv(&t->args, argv);
        struct options o;
        struct arena a;
        const char *reason;
        char got[1024];

        arena_init(&a);
        reason = args_parse(&o, argc, argv, &a);
        if (reason != NULL) {
            unit_check(u, 0, "%s", t->name);
            detail_args(&t->args);
            unit_detail_string("rejected", reason);
            unit_detail_string("want    ", t->want);
        } else {
            dump(&o, got, sizeof got);
            if (!unit_check(u, strcmp(got, t->want) == 0, "%s", t->name)) {
                detail_args(&t->args);
                unit_detail_string("got ", got);
                unit_detail_string("want", t->want);
            }
        }
        arena_free(&a);
    }
}

static void test_rejected(struct unit *u)
{
    size_t c;

    for (c = 0; c < COUNT(rejected); c++) {
        const struct reject_case *t = &rejected[c];
        const char *argv[MAX_ARGS + 2];
        int argc = make_argv(&t->args, argv);
        struct options o;
        struct arena a;
        const char *reason;

        arena_init(&a);
        reason = args_parse(&o, argc, argv, &a);
        if (!unit_check(u, reason != NULL && strcmp(reason, t->want) == 0,
                        "%s", t->name)) {
            detail_args(&t->args);
            unit_detail_string("got ", reason != NULL ? reason : "(accepted)");
            unit_detail_string("want", t->want);
        }
        arena_free(&a);
    }
}

/* argc 0, as a program started by execve with no arguments gets. */
static void test_no_argv0(struct unit *u)
{
    const char *argv[1] = {NULL};
    struct options o;
    struct arena a;
    const char *reason;

    arena_init(&a);
    reason = args_parse(&o, 0, argv, &a);
    unit_check_string(u, reason, "no input file",
                      "OP-69: with argc 0 there is no input file");
    arena_free(&a);
}

/*
 * The help text (OP-36): every option is in it, every line fits in 80
 * columns, and it ends with a newline.
 */
static void test_help(struct unit *u)
{
    static const char *const forms[] = {
        "-t, --theme",   "-f, --font", "-p, --path", "-r, --render",
        "-o, --out",     "-a, --ask",  "-h, --help", "-l, --list",
        "-e, --example", "-w, --wrap", "--config",   "--color",
        "--version",     "--static",   "--init",
    };
    const char *help = args_help();
    const char *line;
    size_t k;
    size_t longest = 0;
    int all = 1;

    for (k = 0; k < COUNT(forms); k++) {
        if (strstr(help, forms[k]) == NULL) {
            if (all) {
                unit_check(u, 0, "the help names every option");
            }
            unit_detail("missing: %s", forms[k]);
            all = 0;
        }
    }
    if (all) {
        unit_check(u, 1, "the help names every option");
    }
    for (line = help; *line != '\0';) {
        const char *end = strchr(line, '\n');
        size_t len = end != NULL ? (size_t)(end - line) : strlen(line);

        if (len > longest) {
            longest = len;
        }
        line += len + (end != NULL);
    }
    if (!unit_check(u, longest <= 80, "every line of the help fits in 80 "
                                      "columns")) {
        unit_detail("the longest line has %zu columns", longest);
    }
    unit_check(u, help[0] != '\0' && help[strlen(help) - 1] == '\n',
               "the help ends with a newline");
}

int main(void)
{
    struct unit u;

    unit_begin(&u, "args");
    test_accepted(&u);
    test_rejected(&u);
    test_no_argv0(&u);
    test_help(&u);
    return unit_end(&u);
}
