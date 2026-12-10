/*
 * Helpers for marcii's unit tests, tests/unit/test_*.c.
 *
 * A test program prints one line per check, "ok - MODULE: NAME" or
 * "not ok - MODULE: NAME" with details indented below it, then a summary,
 * "unit MODULE: N passed, M failed". It exits with status 0 only when every
 * check passed. A check's NAME names the spec point it covers, for example
 * "OP-22: a byte-order mark is skipped".
 *
 * unit_run runs a function in a child process and captures its stdout,
 * stderr and exit status, for code that prints diagnostics or ends the
 * process.
 */
#ifndef MARCII_TESTS_UNIT_H
#define MARCII_TESTS_UNIT_H

#if defined(__GNUC__)
#define UNIT_PRINTF(fmt, args) __attribute__((format(printf, fmt, args)))
#else
#define UNIT_PRINTF(fmt, args)
#endif

struct unit {
    const char *module;
    int passed;
    int failed;
};

/* Starts the checks of one test program. */
void unit_begin(struct unit *u, const char *module);

/* Records one check, printing its result line. Returns ok. */
int unit_check(struct unit *u, int ok, const char *fmt, ...)
    UNIT_PRINTF(3, 4);

/* Prints a detail line under the last check. */
void unit_detail(const char *fmt, ...) UNIT_PRINTF(1, 2);

/*
 * Prints "    label: <s>" with control characters and other bytes outside
 * printable ASCII escaped, so a difference in whitespace shows.
 */
void unit_detail_string(const char *label, const char *s);

/*
 * Checks that got equals want, printing both on a failure. Returns 1 when
 * they are equal.
 */
int unit_check_string(struct unit *u, const char *got, const char *want,
                      const char *name);
int unit_check_long(struct unit *u, long got, long want, const char *name);

/* Prints "skip - MODULE: NAME (why)" for a check that cannot run here. */
void unit_skip(struct unit *u, const char *name, const char *why);

/* Prints the summary line and returns the program's exit status. */
int unit_end(struct unit *u);

/* What a child process did. */
struct unit_child {
    int status; /* its exit status, or 128 + the signal that killed it */
    char *out;  /* what it wrote to stdout; NUL-terminated */
    char *err;  /* what it wrote to stderr; "" when merged into out */
};

/*
 * Runs fn(arg) in a child process, which then exits with fn's return value
 * through exit(). With merge set, stderr goes to the same place as stdout,
 * so out shows how the two interleave. Free the result with
 * unit_child_free.
 */
void unit_run(struct unit_child *child, int (*fn)(void *), void *arg,
              int merge);
void unit_child_free(struct unit_child *child);

#endif
