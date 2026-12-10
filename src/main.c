/*
 * marcii: render Markdown as large ASCII-art text with FIGlet fonts.
 *
 * Only `marcii --version` and `marcii --init` work so far. The command line
 * (args.c, M6) and the rendering pipeline arrive in later milestones; see
 * PLAN.md. The steps below follow SPEC.md § Architecture, run sequence.
 */
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "config.h"
#include "diag.h"
#include "utf8.h"

/*
 * OP-68: --version prints "marcii X.Y.Z". The number follows Semantic
 * Versioning: 0.x while v1 is being built, then 1.0.0 at its release.
 */
#define MARCII_VERSION "0.1.0"

int main(int argc, char **argv)
{
    struct config cfg;
    int init;

    /* OP-71: display widths are measured in a UTF-8 locale. */
    utf8_init_locale();

    /*
     * Step 1, a placeholder until args.c (M6) exists: --version and
     * --init, each standing alone (OP-69, OP-66), are the only argument
     * lists accepted. Any other is a usage error, exit code 2 as in
     * SPEC.md § Errors and exit codes.
     */
    init = argc == 2 && strcmp(argv[1], "--init") == 0;
    if (!init && !(argc == 2 && strcmp(argv[1], "--version") == 0)) {
        diag_error(DIAG_EXIT_USAGE, "only `marcii --version` and `marcii "
                   "--init` are available in this build");
        return diag_finish();
    }

    /*
     * Step 2. OP-66: --init creates the config folder and files at the
     * default location, then the run goes on.
     */
    if (init) {
        config_init();
    }

    /*
     * Step 3. OP-13, OP-14: the built-in defaults, overlaid by config.yaml
     * when one is found. A missing file is silent; an invalid one warns.
     */
    config_load(&cfg, NULL);

    /*
     * Step 4. OP-38, OP-68: --version prints the version.
     */
    if (!init) {
        if (printf("marcii %s\n", MARCII_VERSION) < 0
            || fflush(stdout) != 0) {
            diag_error(DIAG_EXIT_RUNTIME, "write error: %s", strerror(errno));
        }
    }

    config_free(&cfg);
    return diag_finish();
}
