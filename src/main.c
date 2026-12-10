/*
 * marcii: render Markdown as large ASCII-art text with FIGlet fonts.
 *
 * main follows SPEC.md § Architecture, run sequence. So far it parses the
 * command line (args.c) and prints the help and the version; the config,
 * fonts, themes and rendering arrive in later milestones (PLAN.md).
 */
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "arena.h"
#include "args.h"
#include "diag.h"
#include "utf8.h"

/*
 * OP-68: --version prints "marcii X.Y.Z". The number follows Semantic
 * Versioning: 0.x while v1 is being built, then 1.0.0 at its release.
 */
#define MARCII_VERSION "0.1.0"

/* Prints text on stdout. A failed write is a runtime error. */
static void print(const char *text)
{
    if (fputs(text, stdout) == EOF || fflush(stdout) != 0) {
        diag_error(DIAG_EXIT_RUNTIME, "write error: %s", strerror(errno));
    }
}

/*
 * Run sequence, step 1. OP-36: an ill-formed argument list prints the help
 * message and exits with code 2. The help goes to stderr, where
 * diagnostics go (OP-43), and diag prints the reason after it, so that the
 * reason is the last line on the screen.
 */
static void usage_error(const char *reason)
{
    fflush(stdout);
    fputs(args_help(), stderr);
    diag_error(DIAG_EXIT_USAGE, "%s", reason);
}

int main(int argc, char **argv)
{
    struct arena setup;
    struct options opts;
    const char *reason;

    /* OP-71: display widths are measured in a UTF-8 locale. */
    utf8_init_locale();
    arena_init(&setup);

    /* Step 1: parse the arguments. */
    reason = args_parse(&opts, argc, (const char *const *)argv, &setup);
    if (reason != NULL) {
        usage_error(reason);
        arena_free(&setup);
        return diag_finish();
    }

    /* Steps 2 and 3, --init and loading the config, come here (M5). */

    /*
     * Step 4: -h, --version or -l prints and exits. -h and --version stand
     * alone (OP-69), so nothing else was given with them.
     */
    if (opts.help) {
        print(args_help());
    } else if (opts.version) {
        print("marcii " MARCII_VERSION "\n");
    } else {
        /* Until the rest of the run sequence is built (PLAN.md). */
        diag_error(DIAG_EXIT_RUNTIME,
                   "not built yet: this build only prints --help and "
                   "--version");
    }
    arena_free(&setup);
    return diag_finish();
}
