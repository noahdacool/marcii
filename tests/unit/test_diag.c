/*
 * Unit tests for src/diag.c: warnings printed once, errors, notes, and the
 * exit codes 0, 1, 2 and 130 (SPEC.md § Errors and exit codes; OP-43,
 * OP-73, OP-74, OP-84).
 *
 * Each case runs in a child process, so the real stderr and the real exit
 * status are checked.
 */
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "diag.h"
#include "unit.h"

static struct unit u;

/* Runs fn in a child and checks its exit status, stdout and stderr. */
static void expect(const char *name, int (*fn)(void *), int merge,
                   int status, const char *out, const char *err)
{
    struct unit_child c;
    int ok;

    unit_run(&c, fn, NULL, merge);
    ok = c.status == status && strcmp(c.out, out) == 0
         && strcmp(c.err, err) == 0;
    if (!unit_check(&u, ok, "%s", name)) {
        unit_detail("exit status %d, want %d", c.status, status);
        unit_detail_string("stdout     ", c.out);
        unit_detail_string("want stdout", out);
        unit_detail_string("stderr     ", c.err);
        unit_detail_string("want stderr", err);
    }
    unit_child_free(&c);
}

static int warn_one(void *arg)
{
    (void)arg;
    diag_warn("font '%s' was not found", "Big");
    return diag_finish();
}

static int warn_repeated(void *arg)
{
    (void)arg;
    diag_warn("font '%s' was not found", "Big");
    diag_warn("font '%s' was not found", "Big");
    diag_warn("font 'Big' was not found");
    diag_warn("font '%s' was not found", "Small");
    diag_warn("font '%s' was not found", "Big");
    diag_warn("font '%s' was not found", "Small");
    return diag_finish();
}

#define MANY 1000

static int warn_many(void *arg)
{
    int round;
    int i;

    (void)arg;
    for (round = 0; round < 3; round++) {
        for (i = 0; i < MANY; i++) {
            diag_warn("no glyph for U+%04X", 0x4E00 + i);
        }
    }
    return diag_finish();
}

static char long_text[5000];

static int warn_long(void *arg)
{
    (void)arg;
    diag_warn("%s", long_text);
    diag_warn("%s", long_text);
    return diag_finish();
}

static int warn_unformattable(void *arg)
{
    static const wchar_t wide[] = { 0x4E00, 0 };

    (void)arg;
    /* In the C locale, U+4E00 has no multibyte form, so %ls fails. */
    setlocale(LC_CTYPE, "C");
    diag_warn("cannot show %ls", wide);
    return diag_finish();
}

static int error_runtime(void *arg)
{
    (void)arg;
    diag_error(DIAG_EXIT_RUNTIME, "%s: %s", "notes.md",
               "No such file or directory");
    return diag_finish();
}

static int error_repeated(void *arg)
{
    (void)arg;
    diag_error(DIAG_EXIT_RUNTIME, "cannot read %s", "a.md");
    diag_error(DIAG_EXIT_RUNTIME, "cannot read %s", "a.md");
    return diag_finish();
}

static int error_usage(void *arg)
{
    (void)arg;
    diag_error(DIAG_EXIT_USAGE, "unknown option '%s'", "--bogus");
    return diag_finish();
}

static int notes(void *arg)
{
    (void)arg;
    fputs("before\n", stdout);
    diag_note("created %s", "/home/u/.config/marcii");
    diag_note("created %s", "/home/u/.config/marcii");
    diag_warn("a warning");
    diag_note("%s already exists; left alone", "/home/u/.config/marcii");
    return diag_finish();
}

static int interrupted(void *arg)
{
    (void)arg;
    diag_set_exit(DIAG_EXIT_INTERRUPTED);
    return diag_finish();
}

static int first_error_wins(void *arg)
{
    (void)arg;
    diag_error(DIAG_EXIT_USAGE, "first");
    diag_error(DIAG_EXIT_RUNTIME, "second");
    diag_set_exit(DIAG_EXIT_RUNTIME);
    diag_set_exit(DIAG_EXIT_OK);
    return diag_finish();
}

static int interrupt_after_error(void *arg)
{
    (void)arg;
    diag_error(DIAG_EXIT_RUNTIME, "cannot read a.md");
    diag_set_exit(DIAG_EXIT_INTERRUPTED);
    return diag_finish();
}

/* Ctrl+C pressed, as the SIGINT handler records it, after an error. */
static int exit_interrupted(void *arg)
{
    (void)arg;
    printf("before %d", diag_interrupted());
    diag_error(DIAG_EXIT_RUNTIME, "cannot read a.md");
    diag_interrupt();
    printf(", after %d\n", diag_interrupted());
    diag_exit_interrupted();
}

static int warnings_then_exit_code(void *arg)
{
    int before;
    int after_warning;
    int after_error;

    (void)arg;
    before = diag_exit_code();
    diag_warn("first warning");
    after_warning = diag_exit_code();
    diag_error(DIAG_EXIT_RUNTIME, "first error");
    after_error = diag_exit_code();
    printf("%d %d %d\n", before, after_warning, after_error);
    return diag_finish();
}

static int fatal(void *arg)
{
    (void)arg;
    diag_fatal(DIAG_EXIT_RUNTIME, "cannot read %s", "theme.yaml");
}

static int fatal_after_usage(void *arg)
{
    (void)arg;
    diag_error(DIAG_EXIT_USAGE, "first");
    diag_fatal(DIAG_EXIT_RUNTIME, "second");
}

static int out_of_memory(void *arg)
{
    (void)arg;
    fputs("rendered so far\n", stdout);
    diag_out_of_memory();
}

static int interleaved(void *arg)
{
    (void)arg;
    fputs("line 1\n", stdout);
    diag_warn("between lines 1 and 2");
    fputs("line 2\n", stdout);
    diag_error(DIAG_EXIT_RUNTIME, "between lines 2 and 3");
    fputs("line 3\n", stdout);
    return diag_finish();
}

static int finish_resets(void *arg)
{
    int first;
    int second;

    (void)arg;
    diag_warn("again");
    diag_error(DIAG_EXIT_USAGE, "an error");
    first = diag_finish();
    diag_warn("again");
    second = diag_finish();
    printf("%d %d\n", first, second);
    return 0;
}

int main(void)
{
    char *want;
    size_t i;

    unit_begin(&u, "diag");

    /* Warnings. */
    expect("OP-43: a warning goes to stderr as \"marcii: warning: ...\" "
           "(OP-73) and leaves the exit code at 0",
           warn_one, 0, 0, "", "marcii: warning: font 'Big' was not found\n");
    expect("a warning is printed once per run, however often it is raised",
           warn_repeated, 0, 0, "",
           "marcii: warning: font 'Big' was not found\n"
           "marcii: warning: font 'Small' was not found\n");

    want = malloc((size_t)MANY * 64);
    if (want == NULL) {
        perror("malloc");
        return 2;
    }
    want[0] = '\0';
    for (i = 0; i < MANY; i++) {
        sprintf(want + strlen(want), "marcii: warning: no glyph for U+%04X\n",
                (unsigned)(0x4E00 + i));
    }
    expect("1000 distinct warnings, each raised 3 times, print once each, "
           "in order", warn_many, 0, 0, "", want);
    free(want);

    memset(long_text, 'x', sizeof long_text - 1);
    want = malloc(sizeof long_text + 64);
    if (want == NULL) {
        perror("malloc");
        return 2;
    }
    sprintf(want, "marcii: warning: %s\n", long_text);
    expect("a long warning is printed whole, and once", warn_long, 0, 0, "",
           want);
    free(want);

    expect("a warning whose text cannot be formatted prints its format",
           warn_unformattable, 0, 0, "", "marcii: warning: cannot show %ls\n");

    /* Errors and exit codes. */
    expect("OP-43: an error goes to stderr as \"marcii: ...\" (OP-73); "
           "exit code 1 for a runtime error",
           error_runtime, 0, 1, "",
           "marcii: notes.md: No such file or directory\n");
    expect("errors are printed every time", error_repeated, 0, 1, "",
           "marcii: cannot read a.md\nmarcii: cannot read a.md\n");
    expect("exit code 2 for a usage error", error_usage, 0, 2, "",
           "marcii: unknown option '--bogus'\n");
    expect("OP-84: a note goes to stderr as \"marcii: ...\", every time, "
           "after the output before it, and leaves the exit code at 0",
           notes, 1, 0,
           "before\n"
           "marcii: created /home/u/.config/marcii\n"
           "marcii: created /home/u/.config/marcii\n"
           "marcii: warning: a warning\n"
           "marcii: /home/u/.config/marcii already exists; left alone\n",
           "");
    expect("exit code 130 for Ctrl+C, recorded without a message",
           interrupted, 0, 130, "", "");
    expect("run sequence step 8: the run exits with the code of the first "
           "error",
           first_error_wins, 0, 2, "", "marcii: first\nmarcii: second\n");
    expect("OP-74: Ctrl+C after an error exits with 130",
           interrupt_after_error, 0, 130, "", "marcii: cannot read a.md\n");
    expect("OP-74: diag_interrupt records Ctrl+C, and "
           "diag_exit_interrupted ends the run at once with 130, even "
           "after an error, the output so far flushed",
           exit_interrupted, 1, 130,
           "before 0marcii: cannot read a.md\n, after 1\n", "");
    expect("diag_exit_code is 0 until an error; warnings leave it at 0 "
           "(OP-43)",
           warnings_then_exit_code, 0, 1, "0 0 1\n",
           "marcii: warning: first warning\nmarcii: first error\n");
    expect("diag_fatal prints the error and ends the run at once",
           fatal, 0, 1, "", "marcii: cannot read theme.yaml\n");
    expect("diag_fatal ends the run with the code of the first error",
           fatal_after_usage, 0, 2, "", "marcii: first\nmarcii: second\n");
    expect("out of memory: \"marcii: out of memory\", exit code 1, output "
           "so far kept",
           out_of_memory, 0, 1, "rendered so far\n",
           "marcii: out of memory\n");

    /* Order and state. */
    expect("OP-73: stdout is flushed before each message, so messages keep "
           "their place among output lines",
           interleaved, 1, 1,
           "line 1\nmarcii: warning: between lines 1 and 2\nline 2\n"
           "marcii: between lines 2 and 3\nline 3\n",
           "");
    expect("diag_finish returns the exit code and starts afresh",
           finish_resets, 0, 0, "2 0\n",
           "marcii: warning: again\nmarcii: an error\n"
           "marcii: warning: again\n");

    return unit_end(&u);
}
