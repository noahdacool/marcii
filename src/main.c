/*
 * marcii: render Markdown as large ASCII-art text with FIGlet fonts.
 *
 * main follows SPEC.md § Architecture, run sequence. So far it parses the
 * command line (args.c), runs --init, loads the config (config.c), and
 * prints the help and the version; fonts, themes and rendering arrive in
 * later milestones (PLAN.md).
 */
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "arena.h"
#include "args.h"
#include "config.h"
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
    struct config cfg;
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

    /*
     * Step 2. OP-66: --init creates the config folder and files at the
     * default location. It stands alone (OP-97), so the run then only
     * loads the config, which reports a config.yaml that is invalid.
     */
    if (opts.init) {
        config_init();
    }

    /*
     * Step 3. OP-13, OP-14, OP-83: the built-in defaults, overlaid by
     * config.yaml or by the file --config names. A missing config.yaml is
     * silent; a missing --config file, or a file that is invalid, warns.
     */
    config_load(&cfg, opts.config);

    /*
     * Step 4: -h, --version or -l prints and exits, and a run with --init
     * just ends. -h, --version and --init stand alone (OP-69, OP-97), so
     * nothing else was given with them.
     */
    if (opts.help) {
        print(args_help());
    } else if (opts.version) {
        print("marcii " MARCII_VERSION "\n");
    } else if (opts.list != 0 || opts.example || opts.input_count > 0) {
        /* Until listing and rendering are built (PLAN.md). */
        diag_error(DIAG_EXIT_RUNTIME,
                   "not built yet: this build only runs --init, --help and "
                   "--version");
    }
    config_free(&cfg);
    arena_free(&setup);
    return diag_finish();
}
