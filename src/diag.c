/*
 * diag: warnings, errors and the exit code. See diag.h.
 */
#include "diag.h"

#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * OP-73: every message starts with the program's name, always "marcii"
 * rather than the path it was started by, as in "marcii --version" (OP-68).
 */
#define PREFIX "marcii: "
#define WARNING "warning: "

/*
 * The run's diagnostic state. CLAUDE.md allows mutable globals in this file
 * only.
 */
static struct {
    char **seen;   /* warnings already printed, as an open-addressing hash
                      set of their whole lines */
    size_t cap;    /* slots in seen: 0, or a power of two */
    size_t count;  /* warnings in seen */
    int exit_code; /* the code the run will exit with */
} state;

/*
 * Ctrl+C was pressed. Apart from state, since a signal handler sets it:
 * volatile sig_atomic_t is the one type a handler may write.
 */
static volatile sig_atomic_t interrupted;

/* FNV-1a. */
static size_t hash_line(const char *s)
{
    uint32_t h = UINT32_C(2166136261);

    for (; *s != '\0'; s++) {
        h ^= (unsigned char)*s;
        h *= UINT32_C(16777619);
    }
    return (size_t)h;
}

/* The slot that holds line, or the empty slot where it belongs. */
static size_t find_slot(char **table, size_t cap, const char *line)
{
    size_t i = hash_line(line) & (cap - 1);

    while (table[i] != NULL && strcmp(table[i], line) != 0) {
        i = (i + 1) & (cap - 1);
    }
    return i;
}

static void grow_seen(void)
{
    size_t new_cap = state.cap == 0 ? 64 : state.cap * 2;
    char **table;
    size_t i;

    if (new_cap > SIZE_MAX / sizeof *table) {
        diag_out_of_memory();
    }
    table = calloc(new_cap, sizeof *table);
    if (table == NULL) {
        diag_out_of_memory();
    }
    for (i = 0; i < state.cap; i++) {
        if (state.seen[i] != NULL) {
            table[find_slot(table, new_cap, state.seen[i])] = state.seen[i];
        }
    }
    free(state.seen);
    state.seen = table;
    state.cap = new_cap;
}

/*
 * Adds line to the printed warnings and returns 1, or returns 0 if it was
 * there already. The set takes ownership of line only when it returns 1.
 */
static int remember(char *line)
{
    size_t i;

    /* At most half full, so every probe ends at an empty slot. */
    if (state.count + 1 > state.cap / 2) {
        grow_seen();
    }
    i = find_slot(state.seen, state.cap, line);
    if (state.seen[i] != NULL) {
        return 0;
    }
    state.seen[i] = line;
    state.count++;
    return 1;
}

/*
 * Formats one message line: PREFIX, then label, then the text, then a
 * newline. Returns a string from malloc.
 */
static char *format_line(const char *label, const char *fmt, va_list ap)
{
    size_t prefix_len = strlen(PREFIX);
    size_t label_len = strlen(label);
    size_t head = prefix_len + label_len;
    size_t text_len;
    char *line;
    va_list probe;
    int n;

    va_copy(probe, ap);
    n = vsnprintf(NULL, 0, fmt, probe);
    va_end(probe);
    /* A text that cannot be formatted is printed as its format. */
    text_len = n < 0 ? strlen(fmt) : (size_t)n;
    if (text_len > SIZE_MAX - head - 2) {
        diag_out_of_memory();
    }
    line = malloc(head + text_len + 2);
    if (line == NULL) {
        diag_out_of_memory();
    }
    memcpy(line, PREFIX, prefix_len);
    memcpy(line + prefix_len, label, label_len);
    if (n < 0) {
        memcpy(line + head, fmt, text_len);
    } else {
        vsnprintf(line + head, text_len + 1, fmt, ap);
    }
    line[head + text_len] = '\n';
    line[head + text_len + 1] = '\0';
    return line;
}

/*
 * OP-73: stdout is flushed first, as GNU error() does, so that on a
 * terminal a message appears after the output printed before it. The line
 * goes to stderr in a single call.
 */
static void print_line(const char *line)
{
    fflush(stdout);
    fputs(line, stderr);
    fflush(stderr);
}

static void record_exit(int code)
{
    if (code == DIAG_EXIT_OK) {
        return;
    }
    /*
     * Run sequence, step 8: exit with 0, or with the code of the first
     * error. OP-74: Ctrl+C ends the run at once, so its 130 replaces the
     * code of an earlier error.
     */
    if (state.exit_code == DIAG_EXIT_OK || code == DIAG_EXIT_INTERRUPTED) {
        state.exit_code = code;
    }
}

void diag_warn(const char *fmt, ...)
{
    va_list ap;
    char *line;

    va_start(ap, fmt);
    line = format_line(WARNING, fmt, ap);
    va_end(ap);
    /* Each distinct warning is printed once (§ Architecture, design rules). */
    if (remember(line)) {
        print_line(line);
    } else {
        free(line);
    }
}

void diag_error(int code, const char *fmt, ...)
{
    va_list ap;
    char *line;

    va_start(ap, fmt);
    line = format_line("", fmt, ap);
    va_end(ap);
    print_line(line);
    free(line);
    record_exit(code);
}

void diag_note(const char *fmt, ...)
{
    va_list ap;
    char *line;

    va_start(ap, fmt);
    line = format_line("", fmt, ap);
    va_end(ap);
    print_line(line);
    free(line);
}

void diag_set_exit(int code)
{
    record_exit(code);
}

_Noreturn void diag_fatal(int code, const char *fmt, ...)
{
    va_list ap;
    char *line;

    va_start(ap, fmt);
    line = format_line("", fmt, ap);
    va_end(ap);
    print_line(line);
    free(line);
    record_exit(code);
    exit(diag_exit_code());
}

_Noreturn void diag_out_of_memory(void)
{
    /* Fixed text, so that printing it needs no memory. */
    print_line(PREFIX "out of memory\n");
    record_exit(DIAG_EXIT_RUNTIME);
    exit(diag_exit_code());
}

int diag_exit_code(void)
{
    return state.exit_code;
}

void diag_interrupt(void)
{
    interrupted = 1;
}

int diag_interrupted(void)
{
    return interrupted != 0;
}

_Noreturn void diag_exit_interrupted(void)
{
    record_exit(DIAG_EXIT_INTERRUPTED);
    exit(diag_exit_code());
}

int diag_finish(void)
{
    int code = state.exit_code;
    size_t i;

    for (i = 0; i < state.cap; i++) {
        free(state.seen[i]);
    }
    free(state.seen);
    state.seen = NULL;
    state.cap = 0;
    state.count = 0;
    state.exit_code = DIAG_EXIT_OK;
    return code;
}
