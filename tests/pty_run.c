/*
 * pty_run: runs a program with its standard output on a pseudo-terminal,
 * for the golden cases that check what marcii does when its output is a
 * terminal (SPEC.md § Color and output; OP-30, OP-32, OP-153).
 *
 *   pty_run COLUMNS PROGRAM [ARG...]
 *
 * PROGRAM's standard output is a new pseudo-terminal (posix_openpt),
 * COLUMNS wide and 24 rows tall; with COLUMNS 0, the terminal reports no
 * size at all, as one nobody has sized does. The terminal is PROGRAM's
 * controlling terminal, as a terminal window's is, and its output
 * processing is off, so what PROGRAM writes reaches pty_run's standard
 * output byte for byte, without a carriage return before each newline.
 * Standard input and standard error are passed on as they are.
 *
 * pty_run exits with PROGRAM's exit status, or 128 plus the number of the
 * signal that ended it, 127 when PROGRAM cannot be run, and 125 when the
 * terminal cannot be set up.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#define EXIT_SETUP 125

static void fail(const char *what)
{
    fprintf(stderr, "pty_run: %s: %s\n", what, strerror(errno));
    exit(EXIT_SETUP);
}

/* Writes buf[0 .. n) to standard output. */
static void copy_out(const char *buf, size_t n)
{
    while (n > 0) {
        ssize_t w = write(STDOUT_FILENO, buf, n);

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

int main(int argc, char **argv)
{
    struct winsize ws;
    struct termios tio;
    const char *name;
    char *end;
    long columns;
    int master;
    int slave;
    int status;
    pid_t pid;

    if (argc < 3) {
        fprintf(stderr, "usage: pty_run COLUMNS PROGRAM [ARG...]\n");
        return EXIT_SETUP;
    }
    errno = 0;
    columns = strtol(argv[1], &end, 10);
    if (errno != 0 || end == argv[1] || *end != '\0' || columns < 0
        || columns > 9999) {
        fprintf(stderr, "pty_run: bad width '%s'\n", argv[1]);
        return EXIT_SETUP;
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

    /* Bytes pass through as written: no \r before \n. */
    if (tcgetattr(slave, &tio) != 0) {
        fail("tcgetattr");
    }
    tio.c_oflag &= ~(tcflag_t)OPOST;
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
        if (dup2(slave, STDOUT_FILENO) < 0) {
            fail("dup2");
        }
        if (slave != STDOUT_FILENO) {
            close(slave);
        }
        execvp(argv[2], argv + 2);
        fprintf(stderr, "pty_run: %s: %s\n", argv[2], strerror(errno));
        _exit(127);
    }

    /*
     * Everything the program writes, until the terminal has no writer
     * left: read gives 0 then, or fails with EIO, as Linux has it.
     */
    close(slave);
    for (;;) {
        char buf[4096];
        ssize_t n = read(master, buf, sizeof buf);

        if (n > 0) {
            copy_out(buf, (size_t)n);
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else {
            break;
        }
    }
    close(master);
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            fail("waitpid");
        }
    }
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    if (WIFSIGNALED(status)) {
        return 128 + WTERMSIG(status);
    }
    return EXIT_SETUP;
}
