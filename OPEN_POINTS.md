# Open points found during the build

`SPEC.md` decides OP-01 to OP-77, OP-80 to OP-86 and OP-90 to OP-97.
Questions found while building go here, numbered from OP-78 and skipping
numbers already taken, until the project owner decides them. A decided point
is then moved into `SPEC.md` (its section text, register and decision log)
and removed from this file.

Use this format for each entry:

```
## OP-NN — short title

- Raised by: milestone and PR
- Question: what the spec does not answer
- Options: the reasonable choices
- Recommendation: the choice proposed, and why
- Interim: what the code does until a decision, or "not built"
```

## OP-100 — Which characters a backslash escapes

- Raised by: M7 (Markdown parser), PR #PRNUM
- Question: OP-62 says a backslash makes the next syntax character literal,
  so `\*` prints an asterisk. It does not say which characters count, or what
  a backslash before any other character does.
- Options: (a) as in CommonMark: a backslash before any ASCII punctuation
  character prints that character (`\[` prints `[`), and before anything
  else the backslash prints too; (b) only characters that are syntax in
  marcii (`*`, `` ` ``, `#`, `-`, `+`, `.`, `)`, `<`, `\`), so `\[` prints
  `\[`.
- Recommendation: (a). Text written for other Markdown renderers often
  escapes `_`, `[` or `|` to keep them from being read as syntax, and with
  (a) it prints the same in marcii. It is also what the CommonMark examples
  the parser tests use (12 to 24) expect.
- Interim: (a), in `inline_blocks` in `src/markdown.c`.

## OP-101 — Which lines make a rule or a code fence

- Raised by: M7 (Markdown parser), PR #PRNUM
- Question: the table in SPEC.md § Markdown support gives `---` for a rule
  and backtick fences for code blocks, and OP-16 makes anything else text.
  CommonMark also makes rules of `***` and `___`, and fences of `~~~`. Are
  those text in marcii? And which forms of `---` count?
- Options: (a) CommonMark's forms, limited to the table's characters: three
  or more `-`, with any spaces or tabs between and after them (`- - -`,
  `-----`), make a rule; three or more backticks open a fence; `***`, `___`
  and `~~~` are text; (b) all of CommonMark's forms.
- Recommendation: (a), the table read with OP-16. One consequence to know:
  `* * *`, a rule in CommonMark, is three nested list items in marcii, since
  `*` followed by a space starts an item.
- Interim: (a), in `is_rule` and `fence_open` in `src/markdown.c`.

## OP-102 — How each line's indent level is counted, inside list items too

- Raised by: M7 (Markdown parser), PR #PRNUM
- Question: OP-17 says leading spaces set the indent level, and SPEC.md's
  Block structure has one indent level per block. But every newline starts
  a new rendered line (OP-20), so a paragraph's lines can be indented
  differently, and a list item's text starts at a content column after its
  marker. Does each line get its own level, and where do lines inside a list
  item count from?
- Options: (a) each line of a paragraph, heading or item gets its own level
  from its own leading whitespace, and inside a list item the whitespace
  counts from the item's content column, where the text after its marker
  starts, so a line lined up under the item's first word is level 0; the
  item's nesting is its depth; (b) one level per block, from its first line;
  (c) count from the left margin everywhere, so an item's continuation lines
  get a level from the item's own indentation.
- Recommendation: (a). Each rendered line then keeps the indentation the
  writer gave it in the source, and an item's lines stay together under its
  first line, nested as CommonMark nests them.
- Interim: (a): `md_line.indent` in `src/markdown.h`, set in `para_line` in
  `src/markdown.c`.

## OP-103 — Whether 4 or more columns of indentation stop a block from starting

- Raised by: M7 (Markdown parser), PR #PRNUM
- Question: in CommonMark, a line indented 4 or more columns beyond its
  container is indented code, or a paragraph's next line, and never starts
  a heading, list item, rule or code fence. OP-17 drops indented code
  blocks. Does the 4-column limit stay?
- Options: (a) no: a block may start after any amount of whitespace, which
  only sets its indent level; (b) yes: such a line is text, as in CommonMark.
- Recommendation: (a). The limit exists only to make room for indented code.
  Without it, indenting a heading or a list only shifts it right, which is
  what marcii's indent levels are for; with (b), a list indented by 4 spaces
  would print its markers as text.
- Interim: (a), in `new_blocks` in `src/markdown.c`.

## OP-104 — What `align` does with a missing, unknown or extra word

- Raised by: M7 (Markdown parser), PR #PRNUM
- Question: OP-23 makes `@marcii` and directive names case-insensitive and
  ignores unknown directives completely. It does not say whether the `align`
  type is case-insensitive, or what `<!-- @marcii align -->`,
  `<!-- @marcii align center -->` and `<!-- @marcii align hcenter now -->`
  do.
- Options: (a) the type is case-insensitive like the names, and an `align`
  with no type, an unknown type or more than one word is ignored completely,
  as an unknown directive is; (b) as (a), with a warning; (c) the type is
  case-sensitive.
- Recommendation: (a). It treats every word of a directive alike, and
  follows OP-23 in ignoring silently a directive marcii cannot carry out.
- Interim: (a), in `parse_directive` in `src/markdown.c`.

## OP-105 — Whether marcii's syntax works inside syntax it does not support

- Raised by: M7 (Markdown parser), PR #PRNUM
- Question: OP-16 says links, images, tables, block quotes, `_` emphasis and
  HTML print "as the literal text that was typed". Do `*` emphasis, inline
  code, backslash escapes and directives still work inside them, as in
  `[*a* link](/url)` or `> **quote**`?
- Options: (a) yes: unsupported syntax is not recognized at all, so it is
  ordinary text, and marcii's own syntax works in it as anywhere else:
  `[*a* link](/url)` prints `[`, then `a` in italic, then ` link](/url)`;
  (b) no: the parser recognizes each unsupported construct, by CommonMark's
  rules, so as to print it exactly as typed, asterisks and all.
- Recommendation: (a). It is what "everything else is text" says, and the
  parser stays limited to the syntax marcii supports. (b) would need the
  parser to find where every link, image, table, quote and HTML element
  starts and ends, only to leave it alone.
- Interim: (a): nothing in `src/markdown.c` recognizes these constructs.

## OP-106 — Whether a directive on a line of its own ends a paragraph or a list

- Raised by: M7 (Markdown parser), PR #PRNUM
- Question: a directive at the start of a line is, to CommonMark, an HTML
  block, and an HTML block ends the paragraph before it and, unless it is
  indented under a list item, the list too. The spec says a directive is
  never printed, and that one inside a line acts as a line break (OP-27,
  OP-63), but not what one on a line of its own does to the blocks around
  it. Does a pause between two items of an ordered list restart the
  numbering?
- Options: (a) as in CommonMark: a directive line ends the paragraph before
  it and, unless indented under an item, closes the list, so `1. one`, a
  pause line and `1. two` make two lists, each numbered from 1; (b) a
  directive line is not content: paragraphs, items and lists go on across
  it as they would without it. The text it interrupts is split there, as a
  directive inside a line splits that line, and goes on after it as a
  continued block (`md_block.continued`); a line that would end the text
  anyway, such as a heading, still ends it.
- Recommendation: (b). Directives are for presenting, and a pause between
  two list items, or between two lines of a paragraph, should only pause,
  not change the numbering, nesting or spacing of what is shown. It is also
  what OP-27 and OP-63 already give a directive inside a line. Four details
  follow. Blank lines before a directive count for the block after it too,
  as if the directive were not there (OP-26). A list marker written before
  a directive shows before it, on a line of its own: `- <!-- @marcii pause
  --> text` shows the marker, pauses, then shows `text` on the next line.
  The split is made in the block structure, as CommonMark splits a
  paragraph at an HTML block, so emphasis and inline code do not reach
  across a directive's line, and a directive line always acts. And a fenced
  code block in a list item, which has no lazy lines, still ends at a
  directive line less indented than the item's text, as it does at any
  other line there; the list goes on.
- Interim: (b), in `split_text` and `block_directive` in `src/markdown.c`.
