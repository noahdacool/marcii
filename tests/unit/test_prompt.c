/*
 * Unit tests for src/prompt.c: the lines of numbered lists, as -l prints
 * them and the prompts show them, the answers a prompt takes, and the
 * theme and font prompts (SPEC.md § Interactive behavior; § Command-line
 * interface, -l; OP-39, OP-42, OP-50, OP-55, OP-160 to OP-162).
 *
 * The prompts run on a pseudo-terminal this program opens itself: what a
 * case types is written to it before the prompt starts, as keys typed
 * ahead are, and what the prompt writes is read back from it. A case that
 * presses Ctrl+C runs in a child process, since Ctrl+C sets a flag for
 * the rest of the process.
 */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

#include "arena.h"
#include "prompt.h"
#include "term.h"
#include "unit.h"
#include "utf8.h"

static struct unit u;

/* A list for the checks: names, and descriptions or NULL. */
struct names {
    const char *const *name;
    const char *const *description;
    size_t count;
};

static const char *name_at(void *ctx, size_t i)
{
    const struct names *n = ctx;

    return n->name[i];
}

static const char *description_at(void *ctx, size_t i)
{
    const struct names *n = ctx;

    return n->description != NULL ? n->description[i] : NULL;
}

static void list_of(struct names *n, struct prompt_list *list)
{
    list->count = n->count;
    list->ctx = n;
    list->name = name_at;
    list->description = description_at;
}

/* ------------------------------------------------------------------ */
/* Lines (OP-39, OP-162).                                               */

static void expect_line(struct names *n, size_t i, int width,
                        const char *want, const char *name)
{
    struct prompt_list list;
    struct prompt_columns cols;
    struct arena a;

    list_of(n, &list);
    prompt_columns(&list, &cols);
    arena_init(&a);
    unit_check_string(&u,
                      prompt_line(&list, &cols, i,
                                  description_at(n, i), width, &a),
                      want, name);
    arena_free(&a);
}

static void test_columns(void)
{
    static const char *const short_names[] = { "a", "bbb", "cc" };
    static const char *const wide_names[] = { "x", "\xe6\xbc\xa2\xe5\xad\x97" };
    static const char *const odd_names[] = { "x\ty", "e\xcc\x81" };
    static const char *const ten[] = { "1", "2", "3", "4", "5", "6", "7",
                                       "8", "9", "10" };
    struct names n;
    struct prompt_list list;
    struct prompt_columns cols;

    n.description = NULL;
    n.name = short_names;
    n.count = 3;
    list_of(&n, &list);
    prompt_columns(&list, &cols);
    unit_check_long(&u, (long)cols.number, 1,
                    "OP-162: nine entries or fewer take one digit");
    unit_check_long(&u, (long)cols.name, 3,
                    "OP-162: the names are padded to the widest");

    n.name = ten;
    n.count = 10;
    list_of(&n, &list);
    prompt_columns(&list, &cols);
    unit_check_long(&u, (long)cols.number, 2,
                    "OP-162: ten entries take two digits");

    n.name = wide_names;
    n.count = 2;
    list_of(&n, &list);
    prompt_columns(&list, &cols);
    unit_check_long(&u, (long)cols.name, 4,
                    "OP-162: a name is measured in columns: two wide "
                    "characters take four");

    n.name = odd_names;
    list_of(&n, &list);
    prompt_columns(&list, &cols);
    unit_check_long(&u, (long)cols.name, 3,
                    "OP-162: a tab, shown as a space, takes one column, and "
                    "a combining accent none");
}

static void test_lines(void)
{
    static const char *const names3[] = { "a", "bbb", "cc" };
    static const char *const descs3[] = { "First", NULL, "" };
    static const char *const ten[] = { "one", "two", "three", "four",
                                       "five", "six", "seven", "eight",
                                       "nine", "ten" };
    static const char *const ten_descs[] = { "1", "2", "3", "4", "5", "6",
                                             "7", "8", "9", "10" };
    static const char *const one[] = { "name" };
    static const char *const one_desc[] = { "description" };
    static const char *const wide[] = { "\xe6\xbc\xa2\xe5\xad\x97" };
    static const char *const wide_desc[] = { "x" };
    static const char *const odd[] = { "x\ty" };
    static const char *const odd_desc[] = { "a\tb\nc\033d\xff" "e" };
    static const char *const trailing_desc[] = { "ends with blanks  \t" };
    struct names n;

    n.name = names3;
    n.description = descs3;
    n.count = 3;
    expect_line(&n, 0, 0, "1  a    First",
                "OP-39, OP-162: a number, the name padded to the widest, and "
                "the description, two spaces apart");
    expect_line(&n, 1, 0, "2  bbb",
                "OP-162: a line without a description ends after its name");
    expect_line(&n, 2, 0, "3  cc",
                "OP-162: an empty description is no description");

    n.name = ten;
    n.description = ten_descs;
    n.count = 10;
    expect_line(&n, 0, 0, " 1  one    1",
                "OP-162: the numbers are right-aligned to the widest");
    expect_line(&n, 9, 0, "10  ten    10",
                "OP-39: the numbers start at 1, in the list's order");

    n.name = one;
    n.description = one_desc;
    n.count = 1;
    expect_line(&n, 0, 10, "1  name  d",
                "OP-39: a line is chopped at the width");
    expect_line(&n, 0, 9, "1  name",
                "OP-162: a chopped line does not end with blanks");
    expect_line(&n, 0, 3, "1",
                "OP-39: a width narrower than the name chops the name too");
    expect_line(&n, 0, 0, "1  name  description",
                "OP-39: a width of 0 chops nothing");

    n.name = wide;
    n.description = wide_desc;
    expect_line(&n, 0, 6, "1  \xe6\xbc\xa2",
                "OP-39: a wide character that would cross the width is left "
                "out");
    expect_line(&n, 0, 7, "1  \xe6\xbc\xa2\xe5\xad\x97",
                "OP-39: a wide character that ends at the width is kept");

    n.name = odd;
    n.description = odd_desc;
    expect_line(&n, 0, 0, "1  x y  a b c d e",
                "OP-162: a tab, a newline, ESC and a byte that is not UTF-8 "
                "each show as a space");

    n.description = trailing_desc;
    expect_line(&n, 0, 0, "1  x y  ends with blanks",
                "OP-162: blanks that end a description are dropped");
}

/* ------------------------------------------------------------------ */
/* Answers (OP-42, OP-55, OP-160).                                      */

static void expect_parse(const char *s, size_t count, long want,
                         const char *name)
{
    unit_check_long(&u, prompt_parse(s, strlen(s), count), want, name);
}

static void test_parse(void)
{
    expect_parse("2", 3, 2, "OP-160: a number picks that entry");
    expect_parse("3", 3, 3, "OP-160: the last number is valid");
    expect_parse(" \t2\t ", 3, 2,
                 "OP-160: spaces and tabs around the number are allowed");
    expect_parse("02", 3, 2, "OP-160: the number is read in decimal");
    expect_parse("", 3, 0, "OP-55: an empty answer asks for the next page");
    expect_parse("  \t", 3, 0,
                 "OP-55: an answer of blanks alone is an empty answer");
    expect_parse("0", 3, -1, "OP-42: 0 is not a number of the list");
    expect_parse("4", 3, -1,
                 "OP-42: a number past the end of the list is invalid");
    expect_parse("99999999999999999999999", 3, -1,
                 "OP-42: a number too large for any type is invalid");
    expect_parse("x", 3, -1, "OP-42: text that is not a number is invalid");
    expect_parse("1 2", 3, -1, "OP-42: two numbers are invalid");
    expect_parse("+2", 3, -1, "OP-160: a sign is not a decimal digit");
    expect_parse("-1", 3, -1, "OP-160: a negative number is invalid");
    expect_parse("2.", 3, -1, "OP-160: a point is not a decimal digit");
    expect_parse("dark", 3, -1, "OP-160: a name is not an answer");
}

/* ------------------------------------------------------------------ */
/* Prompts (Settled; OP-42, OP-50, OP-55, OP-160, OP-161).              */

/* Why open_pty failed. */
static char pty_error[256];

/*
 * Opens a pseudo-terminal columns wide, which neither echoes what is typed
 * nor changes what is written, and returns its terminal side, or -1 with
 * the reason in pty_error; *master gets the other side.
 */
static int open_pty(int *master, unsigned short columns)
{
    struct winsize ws;
    struct termios tio;
    const char *name;
    int fd;

    *master = posix_openpt(O_RDWR | O_NOCTTY);
    if (*master < 0 || grantpt(*master) != 0 || unlockpt(*master) != 0
        || (name = ptsname(*master)) == NULL) {
        snprintf(pty_error, sizeof pty_error,
                 "cannot open a pseudo-terminal: %s", strerror(errno));
        return -1;
    }
    fd = open(name, O_RDWR | O_NOCTTY);
    if (fd < 0) {
        snprintf(pty_error, sizeof pty_error, "%s: %s", name,
                 strerror(errno));
        close(*master);
        return -1;
    }
    memset(&ws, 0, sizeof ws);
    ws.ws_col = columns;
    ws.ws_row = 24;
    if (ioctl(fd, TIOCSWINSZ, &ws) != 0 || tcgetattr(fd, &tio) != 0) {
        snprintf(pty_error, sizeof pty_error, "setting up %s: %s", name,
                 strerror(errno));
        close(fd);
        close(*master);
        return -1;
    }
    tio.c_oflag &= ~(tcflag_t)OPOST;
    tio.c_lflag &= ~(tcflag_t)(ECHO | ECHONL);
    tio.c_lflag |= ICANON;
    tio.c_iflag |= ICRNL;
    tio.c_cc[VEOF] = 4;
    if (tcsetattr(fd, TCSANOW, &tio) != 0) {
        snprintf(pty_error, sizeof pty_error, "tcsetattr: %s",
                 strerror(errno));
        close(fd);
        close(*master);
        return -1;
    }
    return fd;
}

/* Writes the keys to the terminal through its other side. */
static void type_keys(int master, const char *keys, size_t n)
{
    while (n > 0) {
        ssize_t w = write(master, keys, n);

        if (w < 0) {
            if (errno == EINTR) {
                continue;
            }
            return;
        }
        keys += w;
        n -= (size_t)w;
    }
}

/*
 * What has been written to the terminal, read from its other side until
 * nothing more comes for a tenth of a second. Free it.
 */
static char *written(int master)
{
    char *buf = malloc(1);
    size_t len = 0;

    if (buf == NULL) {
        abort();
    }
    for (;;) {
        struct pollfd p;
        char chunk[512];
        ssize_t n;

        p.fd = master;
        p.events = POLLIN;
        p.revents = 0;
        if (poll(&p, 1, 100) <= 0) {
            break;
        }
        n = read(master, chunk, sizeof chunk);
        if (n <= 0) {
            break;
        }
        buf = realloc(buf, len + (size_t)n + 1);
        if (buf == NULL) {
            abort();
        }
        memcpy(buf + len, chunk, (size_t)n);
        len += (size_t)n;
    }
    buf[len] = '\0';
    return buf;
}

static const char *const theme_names[] = { "alpha", "Beta", "gamma" };
static const char *const theme_descs[] = { "First", "Second", NULL };

/* What a prompt case types, and what it expects. */
struct ask_case {
    const char *keys;
    size_t nkeys;
    unsigned short columns;
    int page;
    enum prompt_result result;
    size_t choice;
    const char *output;
    const char *name;
};

static const char *result_name(enum prompt_result r)
{
    switch (r) {
    case PROMPT_CHOSEN:
        return "chosen";
    case PROMPT_EMPTY:
        return "empty";
    case PROMPT_ENDED:
        return "ended";
    case PROMPT_INTERRUPTED:
        return "interrupted";
    }
    return "?";
}

/*
 * Runs a theme prompt on a new terminal, with ac's keys typed ahead.
 * Returns how it ended; the output is in *out, to free.
 */
static enum prompt_result run_ask(const struct ask_case *ac, size_t count,
                                  size_t *choice, char **out)
{
    struct names n;
    struct prompt_list list;
    struct term_tty t;
    enum prompt_result r;
    int master;
    int fd = open_pty(&master, ac->columns);

    *out = NULL;
    if (fd < 0) {
        return PROMPT_EMPTY;
    }
    n.name = theme_names;
    n.description = theme_descs;
    n.count = count;
    list_of(&n, &list);
    type_keys(master, ac->keys, ac->nkeys);
    term_tty_use(&t, fd);
    r = prompt_ask(&t, "Themes:", "Theme number", &list, ac->page, choice);
    *out = written(master);
    term_tty_close(&t);
    close(master);
    return r;
}

static void expect_ask(const struct ask_case *ac)
{
    size_t choice = 99;
    char *out;
    enum prompt_result r = run_ask(ac, 3, &choice, &out);

    if (out == NULL) {
        unit_check(&u, 0, "%s", ac->name);
        unit_detail("%s", pty_error);
        return;
    }
    if (!unit_check(&u,
                    r == ac->result
                        && (r != PROMPT_CHOSEN || choice == ac->choice)
                        && strcmp(out, ac->output) == 0,
                    "%s", ac->name)) {
        unit_detail("got %s, choice %zu; want %s, choice %zu",
                    result_name(r), choice, result_name(ac->result),
                    ac->choice);
        unit_detail_string("got", out);
        unit_detail_string("want", ac->output);
    }
    free(out);
}

#define KEYS(s) s, sizeof s - 1
#define LIST3 "Themes:\n1  alpha  First\n2  Beta   Second\n3  gamma\n"
#define ASK3 "Theme number (1-3): "

static void test_ask(void)
{
    static const struct ask_case cases[] = {
        { KEYS("2\n"), 80, 32, PROMPT_CHOSEN, 1, LIST3 ASK3,
          "Settled, OP-160: a prompt writes a heading, the numbered list "
          "and a question with the range, and reads a number" },
        { KEYS("3\r"), 80, 32, PROMPT_CHOSEN, 2, LIST3 ASK3,
          "OP-160: Enter, as a carriage return, ends the answer" },
        { KEYS("x\n0\n\n 1 \n"), 80, 32, PROMPT_CHOSEN, 0,
          LIST3 ASK3 ASK3 ASK3 ASK3,
          "OP-42, OP-160: invalid input, Enter after the last page "
          "included, asks the question again, under the list" },
        { KEYS("\n\n3\n"), 80, 1, PROMPT_CHOSEN, 2,
          "Themes:\n1  alpha  First\nPress Enter to show more.\n" ASK3
          "2  Beta   Second\nPress Enter to show more.\n" ASK3
          "3  gamma\n" ASK3,
          "OP-50, OP-55: a page of list_limit entries, then the show more "
          "line; Enter alone shows the next page, the same size" },
        { KEYS("3\n"), 80, 2, PROMPT_CHOSEN, 2,
          "Themes:\n1  alpha  First\n2  Beta   Second\n"
          "Press Enter to show more.\n" ASK3,
          "OP-160: the number of an entry not shown yet is an answer" },
        { KEYS("\x04"), 80, 32, PROMPT_ENDED, 0, LIST3 ASK3 "\n",
          "OP-161: Ctrl+D on an empty answer ends the prompt without a "
          "choice, and ends the question's line" },
        { KEYS("2\x04\x04"), 80, 32, PROMPT_CHOSEN, 1, LIST3 ASK3 "\n",
          "OP-161: text before Ctrl+D is the answer; the prompt ends its "
          "line" },
        { KEYS("x\x04\x04" "1\n"), 80, 32, PROMPT_CHOSEN, 0,
          LIST3 ASK3 "\n" ASK3,
          "OP-161: an invalid answer ended by Ctrl+D asks the question "
          "again, on a line of its own" },
        { KEYS("1\n"), 12, 32, PROMPT_CHOSEN, 0,
          "Themes:\n1  alpha  Fi\n2  Beta   Se\n3  gamma\n" ASK3,
          "OP-160: the entries are chopped at the terminal's width" },
    };
    size_t i;

    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        expect_ask(&cases[i]);
    }
}

static void test_ask_empty(void)
{
    static const struct ask_case ac = { KEYS("1\n"), 80, 32, PROMPT_EMPTY,
                                        0, "", "" };
    size_t choice = 99;
    char *out;
    enum prompt_result r = run_ask(&ac, 0, &choice, &out);

    if (out == NULL) {
        unit_check(&u, 0, "OP-161: an empty list asks nothing");
        unit_detail("%s", pty_error);
        return;
    }
    if (!unit_check(&u, r == PROMPT_EMPTY && out[0] == '\0',
                    "OP-161: with nothing to choose from, nothing is "
                    "asked or shown")) {
        unit_detail("got %s", result_name(r));
        unit_detail_string("output", out);
    }
    free(out);
}

/* Ctrl+C pressed at a prompt, in a child process. */
static int interrupted_child(void *arg)
{
    static const struct ask_case ac = { KEYS(""), 80, 32,
                                        PROMPT_INTERRUPTED, 0, "", "" };
    size_t choice = 99;
    char *out;
    enum prompt_result r;

    (void)arg;
    term_catch_interrupt();
    raise(SIGINT);
    r = run_ask(&ac, 3, &choice, &out);
    if (out == NULL) {
        printf("%s\n", pty_error);
        return 1;
    }
    printf("%s\n%s", result_name(r), out);
    free(out);
    return 0;
}

static void test_ask_interrupted(void)
{
    struct unit_child c;

    unit_run(&c, interrupted_child, NULL, 0);
    if (!unit_check(&u,
                    c.status == 0
                        && strcmp(c.out, "interrupted\n" LIST3 ASK3 "\n")
                               == 0,
                    "OP-161: Ctrl+C ends a prompt, which ends the "
                    "question's line")) {
        unit_detail("exit status %d", c.status);
        unit_detail_string("stdout", c.out);
        unit_detail_string("stderr", c.err);
    }
    unit_child_free(&c);
}

int main(void)
{
    /* OP-71: display widths are measured in a UTF-8 locale. */
    utf8_init_locale();
    unit_begin(&u, "prompt");
    test_columns();
    test_lines();
    test_parse();
    test_ask();
    test_ask_empty();
    test_ask_interrupted();
    return unit_end(&u);
}
