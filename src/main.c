/*
 * marcii: render Markdown as large ASCII-art text with FIGlet fonts.
 *
 * M0 skeleton: only `marcii --version` works. The command line (args.c, M6)
 * and the rendering pipeline arrive in later milestones; see PLAN.md.
 */
#include <stdio.h>
#include <string.h>

/*
 * OP-68 (open): the version number and the format of the --version line.
 * Interim: "marcii X.Y.Z", starting at 0.1.0 until the v1 release.
 */
#define MARCII_VERSION "0.1.0"

int main(int argc, char **argv)
{
    /*
     * OP-38: --version prints the version.
     * OP-69 (open): whether --version may be combined with other arguments.
     * Interim: it must stand alone.
     */
    if (argc == 2 && strcmp(argv[1], "--version") == 0) {
        if (printf("marcii %s\n", MARCII_VERSION) < 0 || fflush(stdout) != 0) {
            return 1;
        }
        return 0;
    }

    /*
     * M0 placeholder until args.c (M6) and diag.c (M1) exist: any other
     * argument list is a usage error, exit code 2 as in SPEC.md § Errors and
     * exit codes.
     */
    fputs("marcii: only `marcii --version` is available in this build\n",
          stderr);
    return 2;
}
