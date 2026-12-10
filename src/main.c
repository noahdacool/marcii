/*
 * marcii: render Markdown as large ASCII-art text with FIGlet fonts.
 *
 * Only `marcii --version` works so far. The command line (args.c, M6) and
 * the rendering pipeline arrive in later milestones; see PLAN.md.
 */
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "diag.h"
#include "utf8.h"

/*
 * OP-68: --version prints "marcii X.Y.Z". The number follows Semantic
 * Versioning: 0.x while v1 is being built, then 1.0.0 at its release.
 */
#define MARCII_VERSION "0.1.0"

int main(int argc, char **argv)
{
    /* OP-71: display widths are measured in a UTF-8 locale. */
    utf8_init_locale();

    /*
     * OP-38, OP-68: --version prints the version.
     * OP-69: it stands alone, like -h.
     */
    if (argc == 2 && strcmp(argv[1], "--version") == 0) {
        if (printf("marcii %s\n", MARCII_VERSION) < 0 || fflush(stdout) != 0) {
            diag_error(DIAG_EXIT_RUNTIME, "write error: %s", strerror(errno));
        }
        return diag_finish();
    }

    /*
     * Placeholder until args.c (M6) exists: any other argument list is a
     * usage error, exit code 2 as in SPEC.md § Errors and exit codes.
     */
    diag_error(DIAG_EXIT_USAGE,
               "only `marcii --version` is available in this build");
    return diag_finish();
}
