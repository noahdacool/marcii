/*
 * args: the command line (SPEC.md § Command-line interface; § Architecture,
 * the CLI module).
 *
 * args_parse turns argv into a struct options and applies every rule of the
 * command line: the option forms and grouped flags (OP-37), the -e rules
 * (OP-33, OP-60), lists split and deduplicated (OP-34, OP-35), repeated
 * options (OP-61), and which options may go with each primary option, the
 * one that says what the run does (OP-36, OP-65, OP-69, OP-90, OP-97). It
 * prints nothing. For an ill-formed argument list it returns the reason,
 * and main prints the help message and the reason and exits with code 2
 * (§ Architecture, run sequence, step 1).
 *
 * It checks only the command line's own syntax. What a name means, such as
 * a theme, a font, a path or a wrap mode, is decided by the module that
 * uses it, so a theme that does not exist is not args' concern.
 *
 * Syntax, in short:
 *
 *   - A short option is "-t", a long one "--theme". Short options may be
 *     grouped, as in "-ae" (OP-37); one that takes a value can only end a
 *     group, as in "-at dark".
 *   - A value follows its option after whitespace or '=': "-t x", "-t=x",
 *     "--theme x" and "--theme=x". "-tx" is ill-formed (OP-37). After
 *     whitespace, the next argument is the value whatever it begins with,
 *     except for -e (OP-33, OP-60).
 *   - Bare arguments are input files (OP-35), and "-" is standard input
 *     (OP-22). "--" ends the options (OP-91).
 */
#ifndef MARCII_ARGS_H
#define MARCII_ARGS_H

#include <stddef.h>

#include "arena.h"

/*
 * The layout override a -f font carries after a colon, as in "Big:full"
 * (OP-04, OP-46, OP-48). ARGS_LAYOUT_UNSET, no override, is kept apart
 * from an explicit ":default", so that the style module can tell them
 * apart when it follows "default" down the layers (OP-49).
 */
enum args_layout {
    ARGS_LAYOUT_UNSET = 0,
    ARGS_LAYOUT_FULL,
    ARGS_LAYOUT_KERN,
    ARGS_LAYOUT_SMUSH,
    ARGS_LAYOUT_DEFAULT
};

/* One entry of -f's font list. */
struct args_font {
    const char *name; /* as typed, without the layout; may be the special
                         values "ask" and "default" */
    enum args_layout layout;
};

/* --color (OP-32). ARGS_COLOR_UNSET: the config and detection decide. */
enum args_color {
    ARGS_COLOR_UNSET = 0,
    ARGS_COLOR_AUTO,
    ARGS_COLOR_ALWAYS,
    ARGS_COLOR_NEVER
};

/* What -l lists: "font"/"fonts", "theme"/"themes", or both for "all". */
#define ARGS_LIST_FONTS 1u
#define ARGS_LIST_THEMES 2u

/*
 * Every parsed option (§ Architecture, key data structures). A list with
 * count 0 was not given; a given list is never empty (OP-92). Every list
 * is deduplicated: an entry equal, byte for byte, to an earlier one is
 * dropped (OP-34). Strings point into argv or into the arena given to
 * args_parse.
 */
struct options {
    /* -t, in fallback order, then "ask" for -a (Settled: -a acts as ask
       appended to -t's list). 0 entries: neither was given, and the
       config decides. */
    const char **themes;
    size_t theme_count;
    int ask; /* -a was given */

    /* -f, in fallback order (OP-46). */
    struct args_font *fonts;
    size_t font_count;

    /* -p, split at ':' (OP-35), as typed: the font module expands '~' and
       $VAR (OP-54). */
    const char **paths;
    size_t path_count;

    /* The input files: bare arguments and -r's list, in the order given,
       with a file named again dropped (OP-95). "-" is standard input. */
    const char **inputs;
    size_t input_count;

    /* -w's entries, as typed: the wrap modes are interpreted, and an
       invalid combination warned about, where wrapping is (OP-28, OP-29). */
    const char **wrap;
    size_t wrap_count;

    const char *out;    /* -o, or NULL */
    const char *config; /* --config, or NULL */
    enum args_color color;
    unsigned list; /* -l: ARGS_LIST_FONTS and ARGS_LIST_THEMES bits; 0 when
                      not given */

    int example;              /* -e was given */
    const char *example_text; /* -e's text; NULL: live mode (OP-40) */

    int help;        /* -h */
    int version;     /* --version */
    int static_mode; /* --static (OP-64) */
    int init;        /* --init (OP-66), which stands alone (OP-97) */
};

/*
 * Parses argv[1] to argv[argc - 1]; argv[0], the program's name, is not
 * read. Returns NULL and fills *o when the argument list is well-formed.
 * Otherwise returns why it is not, as one line without "marcii: " or a
 * newline, and *o is unspecified. Lists, and the reason, are allocated from
 * a and live until it is freed; other strings point into argv.
 */
const char *args_parse(struct options *o, int argc, const char *const *argv,
                       struct arena *a);

/*
 * The help message: -h prints it on stdout, and an ill-formed argument
 * list on stderr (OP-36). It ends with a newline.
 */
const char *args_help(void);

#endif
