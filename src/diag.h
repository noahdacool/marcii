/*
 * diag: warnings, errors and the exit code (SPEC.md § Errors and exit codes;
 * § Architecture, "One path for diagnostics"; OP-43).
 *
 * Every warning and error marcii prints goes through this module, to
 * stderr, so diagnostics never mix with rendered output (OP-43). A failed
 * fallback, such as a listed font that is missing, is a warning, not an
 * error: it leaves the exit code alone.
 *
 * - A warning is printed once per run, however often it is raised. Two
 *   warnings are the same when their text is the same.
 * - An error is printed every time and records an exit code. The run ends
 *   with the code of the first error, or 0 (§ Architecture, run sequence,
 *   step 8); see OP-74 for Ctrl+C.
 * - A note, such as what --init created, is printed every time and leaves
 *   the exit code alone.
 *
 * Messages look like this (OP-73):
 *
 *     marcii: warning: font 'Big' was not found
 *     marcii: notes.md: No such file or directory
 *
 * A message is one line: the caller gives the text without "marcii: " and
 * without a newline.
 *
 * This module keeps the run's state in file-local variables; it is the one
 * module allowed mutable globals (CLAUDE.md). That includes the flag that
 * records Ctrl+C: diag_interrupt, which only sets it, is the one function
 * of the module a signal handler may call (it is async-signal-safe). The
 * code that notices the flag decides what to do (OP-74, OP-40).
 */
#ifndef MARCII_DIAG_H
#define MARCII_DIAG_H

/* Exit codes (SPEC.md § Errors and exit codes). */
enum {
    DIAG_EXIT_OK = 0,           /* success, including leaving live mode
                                   with Ctrl+C */
    DIAG_EXIT_RUNTIME = 1,      /* runtime error, such as an unreadable
                                   input file */
    DIAG_EXIT_USAGE = 2,        /* usage error; the help message is printed */
    DIAG_EXIT_INTERRUPTED = 130 /* interrupted by Ctrl+C while rendering or
                                   paused */
};

#if defined(__GNUC__)
#define DIAG_PRINTF(fmt, args) __attribute__((format(printf, fmt, args)))
#else
#define DIAG_PRINTF(fmt, args)
#endif

/*
 * Prints "marcii: warning: <text>", unless a warning with the same text was
 * already printed in this run. Does not change the exit code (OP-43).
 */
void diag_warn(const char *fmt, ...) DIAG_PRINTF(1, 2);

/*
 * Prints "marcii: <text>" and records code, one of DIAG_EXIT_RUNTIME,
 * DIAG_EXIT_USAGE or DIAG_EXIT_INTERRUPTED. Errors are printed every time.
 * The caller decides whether the run goes on.
 */
void diag_error(int code, const char *fmt, ...) DIAG_PRINTF(2, 3);

/*
 * Prints "marcii: <text>" for news that is neither a warning nor an error,
 * such as a folder --init created (OP-66, OP-84). Printed every time; does
 * not change the exit code.
 */
void diag_note(const char *fmt, ...) DIAG_PRINTF(1, 2);

/*
 * Records code, as diag_error does, without printing anything: for an exit
 * whose reason the user can already see, such as Ctrl+C. Code 0 records
 * nothing.
 */
void diag_set_exit(int code);

/* Like diag_error, then ends the run at once with diag_exit_code(). */
_Noreturn void diag_fatal(int code, const char *fmt, ...) DIAG_PRINTF(2, 3);

/*
 * Prints "marcii: out of memory" and exits with code 1, a runtime error.
 * Every module calls this when an allocation fails, so no allocation result
 * needs checking further up.
 */
_Noreturn void diag_out_of_memory(void);

/* The code the run will exit with, as things stand: 0 if nothing failed. */
int diag_exit_code(void);

/*
 * Records that Ctrl+C was pressed. Async-signal-safe: term.c's SIGINT
 * handler calls it, and it does nothing else.
 */
void diag_interrupt(void);

/* Whether Ctrl+C has been pressed in this run (diag_interrupt). */
int diag_interrupted(void);

/*
 * OP-74: Ctrl+C ends the run at once with code 130, even after an earlier
 * error. Records the code and exits; stdio flushes standard output and the
 * -o file on the way out.
 */
_Noreturn void diag_exit_interrupted(void);

/*
 * Ends the run's diagnostics: frees the record of printed warnings and
 * returns the exit code, for main to return. Afterwards the state is as at
 * start-up.
 */
int diag_finish(void);

#endif
