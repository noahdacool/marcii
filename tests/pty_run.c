/*
 * pty_run: runs a program on a pseudo-terminal, typing keys into it on
 * cue, or with no terminal at all, for the golden cases that check what
 * marcii does on a terminal (SPEC.md § Color and output; § Interactive
 * behavior; § Directives, pause; OP-24, OP-30, OP-32, OP-40 to OP-42,
 * OP-153).
 *
 *   pty_run [-k KEYS] [-s FILE] COLUMNS PROGRAM [ARG...]
 *   pty_run none PROGRAM [ARG...]
 *
 * With COLUMNS, PROGRAM's standard output is a new pseudo-terminal
 * (posix_openpt), COLUMNS wide and 24 rows tall; with COLUMNS 0, the
 * terminal reports no size at all, as one nobody has sized does. The
 * terminal is PROGRAM's controlling terminal, as a terminal window's is,
 * so /dev/tty opens it too, and Ctrl+C typed on it sends SIGINT. Its output
 * processing is off, so what PROGRAM writes reaches pty_run's standard
 * output byte for byte, without a carriage return before each newline, and
 * it does not echo what is typed, so the output holds only what PROGRAM
 * writes. Standard input and standard error are passed on as they are.
 * With -s, PROGRAM's standard output goes to FILE instead, and the
 * terminal is only its controlling terminal, /dev/tty, of which PROGRAM
 * inherits an open descriptor.
 *
 * KEYS is a file of steps, one per line, done in order while PROGRAM runs:
 *
 *   wait TEXT   waits until PROGRAM has written TEXT to the terminal, after
 *               what the last wait matched
 *   send TEXT   types TEXT on the terminal
 *   quiet MS    waits MS milliseconds, during which PROGRAM must write
 *               nothing, as when it is to ignore the key just sent
 *
 * TEXT is the rest of the line, with \n, \r, \t, \e (ESC), \\ and \xHH
 * (one byte) for what cannot be written as itself: Enter is \r, Ctrl+C
 * \x03 and Ctrl+D \x04. Blank lines and lines starting with # are skipped.
 * A step fails when a wait is not satisfied within 30 seconds, or before
 * PROGRAM ends, or when PROGRAM writes during a quiet step; then PROGRAM
 * is killed, and pty_run exits with 124. So does a PROGRAM on a terminal
 * that has not ended 60 seconds after the last step, as one that waits
 * for a key nobody sends would.
 *
 * With "none", PROGRAM runs in a session of its own with no controlling
 * terminal, as in a cron job or CI, so opening /dev/tty fails, whatever
 * terminal pty_run itself was started from; its standard input, output
 * and error are passed on as they are.
 *
 * pty_run exits with PROGRAM's exit status, or 128 plus the number of the
 * signal that ended it, 127 when PROGRAM cannot be run, 125 when the
 * terminal cannot be set up, and 124 when a step of KEYS fails.
 */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#define EXIT_STEP 124
#define EXIT_SETUP 125

/* How long a wait may take, in milliseconds. */
#define WAIT_MS 30000
/* How long PROGRAM may run after the last step, in milliseconds. */
#define END_MS 60000

static void fail(const char *what)
{
    fprintf(stderr, "pty_run: %s: %s\n", what, strerror(errno));
    exit(EXIT_SETUP);
}

static void *grow(void *p, size_t size)
{
    p = realloc(p, size);
    if (p == NULL) {
        fprintf(stderr, "pty_run: out of memory\n");
        exit(EXIT_SETUP);
    }
    return p;
}

/* Writes buf[0 .. n) to fd. */
static void write_all(int fd, const char *buf, size_t n)
{
    while (n > 0) {
        ssize_t w = write(fd, buf, n);

        if (w < 0) {
            if (errno == EINTR) {
                continue;
            }
            fail("write");
        }
        buf += w;
        n -= (size_t)w;
    }
}

/* The status pty_run exits with for PROGRAM's wait status. */
static int exit_status(int status)
{
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    if (WIFSIGNALED(status)) {
        return 128 + WTERMSIG(status);
    }
    return EXIT_SETUP;
}

static int wait_child(pid_t pid)
{
    int status;

    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            fail("waitpid");
        }
    }
    return exit_status(status);
}

/* ------------------------------------------------------------------ */
/* The steps of KEYS.                                                   */

enum step_kind { STEP_WAIT, STEP_SEND, STEP_QUIET };

struct step {
    enum step_kind kind;
    char *text;  /* WAIT and SEND */
    size_t len;
    long ms;     /* QUIET */
    unsigned long line;
};

static int hex_digit(int c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

/* Decodes the escapes of s, in place; returns its new length. */
static size_t unescape(char *s, const char *path, unsigned long line)
{
    size_t r = 0;
    size_t w = 0;

    while (s[r] != '\0') {
        char c = s[r++];

        if (c == '\\') {
            int hi;
            int lo;

            switch (s[r]) {
            case 'n':
                c = '\n';
                break;
            case 'r':
                c = '\r';
                break;
            case 't':
                c = '\t';
                break;
            case 'e':
                c = '\033';
                break;
            case '\\':
                c = '\\';
                break;
            case 'x':
                hi = hex_digit((unsigned char)s[r + 1]);
                lo = hi < 0 ? -1 : hex_digit((unsigned char)s[r + 2]);
                if (lo < 0) {
                    fprintf(stderr, "pty_run: %s:%lu: bad \\x escape\n",
                            path, line);
                    exit(EXIT_SETUP);
                }
                c = (char)(hi * 16 + lo);
                r += 2;
                break;
            default:
                fprintf(stderr, "pty_run: %s:%lu: unknown escape\n", path,
                        line);
                exit(EXIT_SETUP);
            }
            r++;
        }
        s[w++] = c;
    }
    s[w] = '\0';
    return w;
}

static struct step *read_steps(const char *path, size_t *count)
{
    FILE *fp = fopen(path, "r");
    struct step *steps = NULL;
    size_t n = 0;
    char *line = NULL;
    size_t cap = 0;
    unsigned long number = 0;
    ssize_t len;

    if (fp == NULL) {
        fail(path);
    }
    while ((len = getline(&line, &cap, fp)) >= 0) {
        struct step st;
        const char *text;

        number++;
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
            line[--len] = '\0';
        }
        if (len == 0 || line[0] == '#') {
            continue;
        }
        st.ms = 0;
        if (strncmp(line, "wait ", 5) == 0) {
            st.kind = STEP_WAIT;
        } else if (strncmp(line, "send ", 5) == 0) {
            st.kind = STEP_SEND;
        } else if (strncmp(line, "quiet ", 6) == 0) {
            char *end;

            st.kind = STEP_QUIET;
            st.ms = strtol(line + 6, &end, 10);
            if (end == line + 6 || *end != '\0' || st.ms < 0
                || st.ms > WAIT_MS) {
                fprintf(stderr, "pty_run: %s:%lu: bad quiet step\n", path,
                        number);
                exit(EXIT_SETUP);
            }
        } else {
            fprintf(stderr, "pty_run: %s:%lu: not a wait, send or quiet "
                    "step\n", path, number);
            exit(EXIT_SETUP);
        }
        text = st.kind == STEP_QUIET ? "" : line + 5;
        st.text = grow(NULL, strlen(text) + 1);
        strcpy(st.text, text);
        st.len = unescape(st.text, path, number);
        st.line = number;
        steps = grow(steps, (n + 1) * sizeof *steps);
        steps[n++] = st;
    }
    free(line);
    fclose(fp);
    *count = n;
    return steps;
}

/* ------------------------------------------------------------------ */
/* The terminal.                                                        */

/* What PROGRAM has written so far, all of it, for the waits. */
struct seen {
    char *buf;
    size_t len;
    size_t cap;
    size_t mark; /* where the last wait's match ended */
};

/*
 * Reads what PROGRAM writes, for at most ms milliseconds (-1: until it
 * ends), copying it to stdout and keeping it in seen. Returns 0 once
 * PROGRAM has no writer left on the terminal, otherwise 1.
 */
static int pump(int master, struct seen *seen, int ms)
{
    struct pollfd p;
    char buf[4096];
    ssize_t n;
    int r;

    p.fd = master;
    p.events = POLLIN;
    p.revents = 0;
    r = poll(&p, 1, ms);
    if (r < 0) {
        if (errno == EINTR) {
            return 1;
        }
        fail("poll");
    }
    if (r == 0) {
        return 1;
    }
    n = read(master, buf, sizeof buf);
    if (n < 0 && errno == EINTR) {
        return 1;
    }
    /* No writer left: read gives 0, or fails with EIO, as Linux has it. */
    if (n <= 0) {
        return 0;
    }
    write_all(STDOUT_FILENO, buf, (size_t)n);
    if (seen->len + (size_t)n > seen->cap) {
        seen->cap = (seen->len + (size_t)n) * 2;
        seen->buf = grow(seen->buf, seen->cap);
    }
    memcpy(seen->buf + seen->len, buf, (size_t)n);
    seen->len += (size_t)n;
    return 1;
}

/* Whether text has been written since the mark; moves the mark past it. */
static int found(struct seen *seen, const char *text, size_t len)
{
    size_t i;

    if (len == 0) {
        return 1;
    }
    for (i = seen->mark; i + len <= seen->len; i++) {
        if (memcmp(seen->buf + i, text, len) == 0) {
            seen->mark = i + len;
            return 1;
        }
    }
    return 0;
}

static long now_ms(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* Runs the steps; returns 0, or EXIT_STEP after a wait that failed. */
static int run_steps(int master, struct seen *seen, const struct step *steps,
                     size_t count, const char *path)
{
    size_t i;

    for (i = 0; i < count; i++) {
        const struct step *st = &steps[i];
        long deadline;

        if (st->kind == STEP_SEND) {
            write_all(master, st->text, st->len);
            continue;
        }
        if (st->kind == STEP_QUIET) {
            size_t before = seen->len;

            deadline = now_ms() + st->ms;
            while (now_ms() < deadline) {
                if (!pump(master, seen, (int)(deadline - now_ms()))
                    || seen->len != before) {
                    fprintf(stderr, "pty_run: %s:%lu: the program wrote, or "
                            "ended, during a quiet step\n", path, st->line);
                    return EXIT_STEP;
                }
            }
            continue;
        }
        deadline = now_ms() + WAIT_MS;
        while (!found(seen, st->text, st->len)) {
            long left = deadline - now_ms();

            if (left <= 0) {
                fprintf(stderr, "pty_run: %s:%lu: timed out waiting\n",
                        path, st->line);
                return EXIT_STEP;
            }
            if (!pump(master, seen, (int)left)) {
                fprintf(stderr, "pty_run: %s:%lu: the program ended before "
                        "this wait\n", path, st->line);
                return EXIT_STEP;
            }
        }
    }
    return 0;
}

static int run_on_terminal(long columns, const char *keys,
                           const char *out_file, char **argv)
{
    struct winsize ws;
    struct termios tio;
    struct seen seen;
    struct step *steps = NULL;
    size_t nsteps = 0;
    const char *name;
    int master;
    int slave;
    int result;
    pid_t pid;

    if (keys != NULL) {
        steps = read_steps(keys, &nsteps);
    }
    master = posix_openpt(O_RDWR | O_NOCTTY);
    if (master < 0) {
        fail("posix_openpt");
    }
    if (grantpt(master) != 0) {
        fail("grantpt");
    }
    if (unlockpt(master) != 0) {
        fail("unlockpt");
    }
    name = ptsname(master);
    if (name == NULL) {
        fail("ptsname");
    }
    slave = open(name, O_RDWR | O_NOCTTY);
    if (slave < 0) {
        fail(name);
    }

    /* Bytes pass through as written: no \r before \n, and no echo. */
    if (tcgetattr(slave, &tio) != 0) {
        fail("tcgetattr");
    }
    tio.c_oflag &= ~(tcflag_t)OPOST;
    tio.c_lflag &= ~(tcflag_t)(ECHO | ECHONL);
    if (tcsetattr(slave, TCSANOW, &tio) != 0) {
        fail("tcsetattr");
    }
    memset(&ws, 0, sizeof ws);
    if (columns > 0) {
        ws.ws_col = (unsigned short)columns;
        ws.ws_row = 24;
    }
    if (ioctl(slave, TIOCSWINSZ, &ws) != 0) {
        fail("TIOCSWINSZ");
    }

    fflush(NULL);
    pid = fork();
    if (pid < 0) {
        fail("fork");
    }
    if (pid == 0) {
        /* A session of its own, with the terminal as its controlling one. */
        close(master);
        if (setsid() < 0) {
            fail("setsid");
        }
        if (ioctl(slave, TIOCSCTTY, 0) != 0) {
            fail("TIOCSCTTY");
        }
        if (out_file != NULL) {
            int fd = open(out_file, O_WRONLY | O_CREAT | O_TRUNC, 0666);

            if (fd < 0) {
                fail(out_file);
            }
            if (dup2(fd, STDOUT_FILENO) < 0) {
                fail("dup2");
            }
            if (fd != STDOUT_FILENO) {
                close(fd);
            }
        } else if (dup2(slave, STDOUT_FILENO) < 0) {
            fail("dup2");
        }
        /*
         * With -s, PROGRAM keeps the descriptor, so that the terminal stays
         * open until PROGRAM ends, as it does when it is PROGRAM's standard
         * output: pty_run takes the terminal closing for PROGRAM's end.
         */
        if (out_file == NULL && slave != STDOUT_FILENO) {
            close(slave);
        }
        execvp(argv[0], argv);
        fprintf(stderr, "pty_run: %s: %s\n", argv[0], strerror(errno));
        _exit(127);
    }

    close(slave);
    memset(&seen, 0, sizeof seen);
    result = run_steps(master, &seen, steps, nsteps, keys);
    if (result != 0) {
        kill(pid, SIGKILL);
        wait_child(pid);
    } else {
        /* Everything else the program writes, until it is done. */
        long deadline = now_ms() + END_MS;
        int open = 1;

        while (open && now_ms() < deadline) {
            open = pump(master, &seen, (int)(deadline - now_ms()));
        }
        if (open) {
            fprintf(stderr, "pty_run: the program did not end\n");
            kill(pid, SIGKILL);
            wait_child(pid);
            result = EXIT_STEP;
        } else {
            result = wait_child(pid);
        }
    }
    close(master);
    while (nsteps > 0) {
        free(steps[--nsteps].text);
    }
    free(steps);
    free(seen.buf);
    return result;
}

static int run_without_terminal(char **argv)
{
    pid_t pid;

    fflush(NULL);
    pid = fork();
    if (pid < 0) {
        fail("fork");
    }
    if (pid == 0) {
        /* A new session has no controlling terminal. */
        if (setsid() < 0) {
            fail("setsid");
        }
        execvp(argv[0], argv);
        fprintf(stderr, "pty_run: %s: %s\n", argv[0], strerror(errno));
        _exit(127);
    }
    return wait_child(pid);
}

int main(int argc, char **argv)
{
    const char *keys = NULL;
    const char *out_file = NULL;
    char *end;
    long columns;
    int i = 1;

    for (;;) {
        if (i + 1 < argc && strcmp(argv[i], "-k") == 0) {
            keys = argv[i + 1];
        } else if (i + 1 < argc && strcmp(argv[i], "-s") == 0) {
            out_file = argv[i + 1];
        } else {
            break;
        }
        i += 2;
    }
    if (argc - i < 2) {
        fprintf(stderr, "usage: pty_run [-k KEYS] [-s FILE] COLUMNS PROGRAM "
                        "[ARG...]\n"
                        "       pty_run none PROGRAM [ARG...]\n");
        return EXIT_SETUP;
    }
    if (strcmp(argv[i], "none") == 0 && keys == NULL && out_file == NULL) {
        return run_without_terminal(argv + i + 1);
    }
    errno = 0;
    columns = strtol(argv[i], &end, 10);
    if (errno != 0 || end == argv[i] || *end != '\0' || columns < 0
        || columns > 9999) {
        fprintf(stderr, "pty_run: bad width '%s'\n", argv[i]);
        return EXIT_SETUP;
    }
    return run_on_terminal(columns, keys, out_file, argv + i + 1);
}
