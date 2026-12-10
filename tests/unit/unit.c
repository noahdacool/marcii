/*
 * Helpers for marcii's unit tests. See unit.h.
 */
#include "unit.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

void unit_begin(struct unit *u, const char *module)
{
    u->module = module;
    u->passed = 0;
    u->failed = 0;
}

int unit_check(struct unit *u, int ok, const char *fmt, ...)
{
    va_list ap;

    printf("%s - %s: ", ok ? "ok" : "not ok", u->module);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    putchar('\n');
    if (ok) {
        u->passed++;
    } else {
        u->failed++;
    }
    return ok;
}

void unit_detail(const char *fmt, ...)
{
    va_list ap;

    fputs("    ", stdout);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    putchar('\n');
}

void unit_detail_string(const char *label, const char *s)
{
    const unsigned char *p;

    printf("    %s: ", label);
    if (s == NULL) {
        fputs("(null)\n", stdout);
        return;
    }
    putchar('"');
    for (p = (const unsigned char *)s; *p != '\0'; p++) {
        if (*p == '\n') {
            fputs("\\n", stdout);
        } else if (*p == '"' || *p == '\\') {
            printf("\\%c", *p);
        } else if (*p < 0x20 || *p >= 0x7F) {
            printf("\\x%02X", *p);
        } else {
            putchar(*p);
        }
    }
    fputs("\"\n", stdout);
}

int unit_check_string(struct unit *u, const char *got, const char *want,
                      const char *name)
{
    int ok = got != NULL && want != NULL && strcmp(got, want) == 0;

    if (!unit_check(u, ok, "%s", name)) {
        unit_detail_string("got ", got);
        unit_detail_string("want", want);
    }
    return ok;
}

int unit_check_long(struct unit *u, long got, long want, const char *name)
{
    int ok = got == want;

    if (!unit_check(u, ok, "%s", name)) {
        unit_detail("got %ld, want %ld", got, want);
    }
    return ok;
}

void unit_skip(struct unit *u, const char *name, const char *why)
{
    printf("skip - %s: %s (%s)\n", u->module, name, why);
}

int unit_end(struct unit *u)
{
    printf("unit %s: %d passed, %d failed\n", u->module, u->passed,
           u->failed);
    fflush(stdout);
    return u->failed == 0 && u->passed > 0 ? 0 : 1;
}

/* Reads all of f from its start into a NUL-terminated string. */
static char *slurp(FILE *f)
{
    size_t len = 0;
    size_t cap = 4096;
    char *buf = malloc(cap);

    if (buf == NULL) {
        perror("unit: malloc");
        exit(2);
    }
    rewind(f);
    for (;;) {
        size_t n;

        if (cap - len < 2) {
            char *p = realloc(buf, cap * 2);

            if (p == NULL) {
                perror("unit: realloc");
                exit(2);
            }
            buf = p;
            cap *= 2;
        }
        n = fread(buf + len, 1, cap - len - 1, f);
        len += n;
        if (n == 0) {
            break;
        }
    }
    buf[len] = '\0';
    return buf;
}

void unit_run(struct unit_child *child, int (*fn)(void *), void *arg,
              int merge)
{
    FILE *out = tmpfile();
    FILE *err = merge ? out : tmpfile();
    pid_t pid;
    int status;

    if (out == NULL || err == NULL) {
        perror("unit: tmpfile");
        exit(2);
    }
    /* Otherwise the child would print the parent's buffered lines again. */
    fflush(stdout);
    fflush(stderr);
    pid = fork();
    if (pid < 0) {
        perror("unit: fork");
        exit(2);
    }
    if (pid == 0) {
        if (dup2(fileno(out), STDOUT_FILENO) < 0
            || dup2(fileno(err), STDERR_FILENO) < 0) {
            _exit(125);
        }
        exit(fn(arg));
    }
    if (waitpid(pid, &status, 0) != pid) {
        perror("unit: waitpid");
        exit(2);
    }
    if (WIFEXITED(status)) {
        child->status = WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) {
        child->status = 128 + WTERMSIG(status);
    } else {
        child->status = -1;
    }
    child->out = slurp(out);
    if (merge) {
        child->err = calloc(1, 1);
        if (child->err == NULL) {
            perror("unit: calloc");
            exit(2);
        }
    } else {
        child->err = slurp(err);
        fclose(err);
    }
    fclose(out);
}

void unit_child_free(struct unit_child *child)
{
    free(child->out);
    free(child->err);
    child->out = NULL;
    child->err = NULL;
}
