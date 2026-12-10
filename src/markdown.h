/*
 * markdown: the Markdown subset marcii renders, parsed one block at a time
 * (SPEC.md § Markdown support, § Directives; § Architecture, Parse).
 *
 * marcii recognizes only the syntax in the spec's table: ATX headings 1-6,
 * paragraphs, `*` emphasis, inline code, backtick-fenced code blocks,
 * indentation, `-` `*` `+` and `1.` `1)` lists, `---` rules (OP-101),
 * backslash escapes (OP-100) and @marcii directives. Anything else is text
 * and prints as typed (OP-16): links, images, tables, block quotes, `_`
 * emphasis, entity references, setext headings and HTML, ordinary comments
 * included; the syntax above still works inside it (OP-105). Where the
 * spec says nothing more, CommonMark 0.31.2 decides; marcii's own rules
 * are that every newline starts a new rendered line (OP-20), that there are
 * no indented code blocks, so leading spaces only set the indent level of
 * each line (OP-17, OP-102) and a block may start at any indentation
 * (OP-103), and that `---` is always a rule. A directive is never content:
 * inside a line it is a line break (OP-27, OP-63), and on a line of its own
 * the blocks around it go on as they would without it (OP-106).
 *
 * The input is UTF-8 (OP-22): a byte-order mark is skipped, invalid bytes
 * pass through as text for the renderer to draw as gaps, and NUL becomes
 * U+FFFD, as in CommonMark. \n, \r\n and \r all end a line.
 *
 *     struct md_options opts = { 2 };
 *     struct md_parser *p = md_open(&arena, text, len, &opts);
 *     const struct md_block *b;
 *
 *     while ((b = md_next(p)) != NULL) {
 *         ...
 *     }
 *
 * Everything md_open and md_next return lives in the arena until it is
 * freed, so a block stays valid after the next one is read.
 */
#ifndef MARCII_MARKDOWN_H
#define MARCII_MARKDOWN_H

#include <stddef.h>

#include "arena.h"

enum md_block_type {
    MD_PARAGRAPH,
    MD_HEADING,    /* level in md_block.level */
    MD_ITEM,       /* a list item: its marker and its first lines of text */
    MD_CODE_BLOCK, /* a fenced code block; each line is one MD_CODE run */
    MD_RULE,       /* a horizontal rule; it has no lines */
    MD_DIRECTIVE   /* a @marcii directive; it has no lines */
};

/* A run's inline kind. Bold and italic together are always bold-italic. */
enum md_run_kind {
    MD_PLAIN,
    MD_ITALIC,
    MD_BOLD,
    MD_BOLD_ITALIC,
    MD_CODE
};

enum md_directive {
    MD_PAUSE, /* stop until a key press, showing md_block.prompt */
    MD_ALIGN  /* set the alignment of all text after it to md_block.align */
};

enum md_align {
    MD_ALIGN_LEADING,
    MD_ALIGN_TRAILING,
    MD_ALIGN_HCENTER,
    MD_ALIGN_JUSTIFY,
    MD_ALIGN_DEFAULT /* the config's default alignment (OP-27) */
};

/* A stretch of text of one inline kind. */
struct md_run {
    enum md_run_kind kind;
    const char *text; /* UTF-8, never containing NUL, and NUL-terminated */
    size_t len;       /* bytes */
};

/*
 * One rendered line: every source line is one (OP-20), and so is each part
 * of a line that a directive splits (OP-27, OP-63). A line may have no runs:
 * an empty heading, an empty list item or an empty line of code.
 */
struct md_line {
    /*
     * The line's own indent level (OP-17, OP-102): its leading whitespace,
     * counted in columns with a tab advancing to the next multiple of 4,
     * divided by md_options.indent_spaces and rounded down. In a paragraph
     * or heading it counts from the content column of the list item around
     * the block, or from the left margin; in an MD_ITEM, from the item's
     * own content column, where the text after its marker starts. In a
     * code block every line has the block's level, and further spaces are
     * part of the code.
     */
    int indent;
    const struct md_run *runs;
    size_t nruns;
};

struct md_block {
    enum md_block_type type;
    int level; /* MD_HEADING: 1 to 6 */

    /*
     * The number of list items the block is inside. For an MD_ITEM, the
     * items around it, so its nesting level: 0 for a top-level item, which
     * takes the first list_marker entry (OP-21, OP-58).
     */
    int depth;

    /*
     * The indent level of the block's first line, or of an item's marker,
     * counted as for md_line.indent in the block's container.
     */
    int indent;

    /*
     * One or more blank lines come before the block, so the gap above it is
     * the paragraph gap rather than the line gap (OP-20, OP-26). Directives
     * on lines of their own between those lines and the block do not count
     * as lines (OP-106): each of them, and the block, has the flag.
     */
    int blank_before;

    /*
     * The block is the rest of a paragraph, heading or item that the
     * directives right before it split: one inside its text (OP-27, OP-63)
     * or on a line of its own between its lines (OP-106). Its first line
     * follows on the next line, with no new list marker and no new padding.
     */
    int continued;

    /* MD_ITEM */
    int ordered;      /* an ordered item: `1.` or `1)` */
    char marker;      /* the source's bullet, '-', '*' or '+', or the
                         ordered delimiter, '.' or ')' (OP-56) */
    long long number; /* ordered: the start number of its list plus the
                         items before it, as in CommonMark (OP-56) */

    /* MD_DIRECTIVE */
    enum md_directive directive;
    enum md_align align;       /* MD_ALIGN */
    const char *prompt;        /* MD_PAUSE: trimmed (OP-24); "" for none */
    size_t prompt_len;

    /*
     * The lines of text. An MD_ITEM's first line is the one its marker is
     * on. When a heading, rule, code fence or other list item starts on the
     * marker's line, the item has no lines and that block follows it, one
     * level deeper, starting on the marker's line.
     */
    const struct md_line *lines;
    size_t nlines;
};

struct md_options {
    /*
     * Source columns per indent level: the config's indent.spaces (OP-17).
     * At least 1.
     */
    int indent_spaces;
};

struct md_parser;

/*
 * Starts parsing text[0..len), which need not be NUL-terminated. The
 * parser, the blocks and their text are allocated from arena; text must
 * stay valid while blocks are read.
 */
struct md_parser *md_open(struct arena *arena, const char *text, size_t len,
                          const struct md_options *opts);

/* Returns the next block, or NULL after the last one. */
const struct md_block *md_next(struct md_parser *p);

#endif
