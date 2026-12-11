# Open points found during the build

`SPEC.md` decides OP-01 to OP-77, OP-80 to OP-86, OP-90 to OP-97, OP-100 to
OP-106, OP-110 to OP-113, OP-120 to OP-124 and OP-130 to OP-139. Questions
found while building go here, numbered from OP-78 and skipping numbers
already taken, until the project owner decides them. A decided point is then
moved into `SPEC.md` (its section text, register and decision log) and
removed from this file.

Use this format for each entry:

```
## OP-NN — short title

- Raised by: milestone and PR
- Question: what the spec does not answer
- Options: the reasonable choices
- Recommendation: the choice proposed, and why
- Interim: what the code does until a decision, or "not built"
```

## OP-140 — Where a list item's marker and text go

- Raised by: M9, PR #25
- Question: the spec gives each nesting level its marker strings (OP-21,
  OP-56) but not where the marker is drawn, how far the item's text is
  from it, where the item's other lines go, or what happens when no marker
  string can be drawn.
- Options:
  - (a) The marker is drawn at the item's indentation and followed by a
    space in the marker's font, as `- ` is written; the item's text starts
    right after it, at the item's content column, and its other lines, the
    pieces of its wrapped lines and the blocks nested in it (a paragraph
    after a blank line, a nested list) line up there. Each item measures
    its own marker, so `9.` and `10.` leave the text ragged.
  - (b) A fixed gutter: the text always starts indent.columns to the right
    of the marker's column, whatever the marker's width; a wider marker
    overlaps the text or pushes only its own line.
  - (c) As (a), but ordered numbers are right-aligned in the width of the
    list's widest number, as word processors do (` 9.`, `10.`).
- Recommendation: (a). It is what the source shows, works for any marker
  string and font, and needs no look-ahead, which streaming block by block
  (OP-67) cannot give: (c) would have to see the last item's number before
  drawing the first.
- Interim: (a), with these details, in `layout.c`:
  - An empty marker string (`marker: [""]`) draws nothing and takes no
    room: the text starts at the item's indentation.
  - When no marker string is usable in any font of the entry (OP-56), the
    first string is drawn as text is, through the missing-glyph order,
    with gaps and warnings for what no font has (OP-03).
  - An item whose first line holds another block, as in `- # Title`,
    `- - a` or `* ---`, draws its marker(s) on that block's first line.
  - A marker written before a directive with no text before it, as in
    `- <!-- @marcii pause --> text`, is drawn on a line of its own before
    the pause (OP-106).

## OP-141 — Which padding and gaps apply where

- Raised by: M9, PR #25
- Question: OP-26 and OP-59 give the gaps between lines and the styles'
  paddings, but not which style's padding a block takes, whether lines
  inside one block get padding, how tall an empty line is, or the gap at
  the boundary between two input files when a theme sets its own spacing.
- Options and the choices made:
  - Padding is the block's own style's: `h1` to `h6`, `paragraph`, `list`,
    `code_block` or `hr`. The paddings of inline styles (`h1.bold`,
    `paragraph.code`) and of `list_marker` entries have no effect, since a
    line has one gap above it, not one per run. Alternative: the largest
    padding of any run on the line.
  - Padding applies before a block's first line and after its last; the
    lines inside a block, and the pieces of a wrapped line, take only the
    base gaps (spacing.line, spacing.wrapped). The lines of a rule's
    pattern follow one another with no gap. No gap comes before the first
    line of the output or after its last.
  - An empty line, such as a blank line inside a code block, is as tall as
    the first font of its block's style: three rows in a three-row font,
    one row for none. Alternative: always one row.
  - A block that starts on its item's marker line (`- # Title`) takes the
    item's place in the gap above: that gap is the item's, with the
    `list` style's pad_above, not the heading's.
  - OP-35 says the boundary between two input files uses "the config's
    paragraph gap". marcii uses spacing.paragraph as the theme sets it,
    when it does, the value every blank line gets, plus the paddings of the
    blocks on either side, as for a blank line. Alternative: the config's
    value even when the theme overrides it.
- Recommendation: the choices above, which treat a block as the unit that
  is padded and an input boundary exactly as a blank line.
- Interim: as recommended, in `layout.c`.

## OP-142 — How lines are aligned, and what justify stretches

- Raised by: M9, PR #25
- Question: OP-27 names the alignments, and says the last line of each
  paragraph is not justified, but not what box a line is aligned in, where
  a list item's marker goes, or which lines justify stretches when every
  newline is a line break of its own (OP-20).
- Options and the choices made:
  - Each line is aligned within its own box, from where it starts (its
    indentation, or its item's content column) to the width, so an
    indented line centered stays to the right of its indentation.
    Alternative: align every line in the whole width, which loses the
    indentation.
  - A list item's marker goes with its item's first line, as part of it.
  - justify stretches each piece of a wrapped line except the last piece
    of each source line: a line that ends at a newline ends like a forced
    line break in typesetting, which is not stretched either. A piece of a
    single word is not stretched. Alternative: stretch the last piece of
    every source line except the paragraph's last line.
  - The spare columns are shared equally among the word gaps of the piece,
    the first gaps from the left taking one more. In a FIGlet font, they
    go in, row by row, between the last glyph of one word and the first of
    the next; a gap that a glyph reaches across, through smushing, does not
    widen.
  - A rule that `length` makes narrower than its box is aligned as text
    is; justify draws it leading.
- Recommendation: the choices above.
- Interim: as recommended, in `layout.c`.

## OP-143 — Details of wrapping

- Raised by: M9, PR #25
- Question: § Wrapping and OP-29 leave these cases open.
- Options and the choices made:
  - A tab inside a line advances to the next multiple of 4 characters, as
    a tab in a line's indentation does (OP-17). figlet prints one space.
  - Spaces where a line wraps are dropped, and so are the spaces that end
    a line; spaces inside a piece stay. The spaces that start a line are
    its indentation (OP-17), or a code block's own spaces.
  - Under word, a word wider than the line starts a line of its own, then
    breaks between characters (OP-29). Its hyphen is drawn in the style of
    the character before it, and is left out when not even one character
    fits with it; the piece then holds one character, chopped at the
    width.
  - Under chop with word or char, only the first piece of each line is
    kept, and a word broken there takes no hyphen.
  - A wide character cut in half at the width shows as a space.
  - A line indented past the width starts one column before it, so that
    it still has a column to draw in.
  - A rule with no `length` runs to the width (OP-19); when the width is
    unlimited, each string of its pattern is printed once.
  - `-w` with modes and no width, such as `-w char`, replaces the config's
    wrap setting whole: its width is the output's, not a width the config's
    wrap gives, as the config's `wrap` replaces the built-in one. Only a
    width alone keeps the mode of the layer below (OP-81).
- Recommendation: the choices above.
- Interim: as recommended, in `layout.c` and `main.c`.

## OP-144 — Characters that print as themselves

- Raised by: M9, PR #25
- Question: the pseudo-font none prints characters as ordinary text
  (OP-18), but a control character printed as itself, such as ESC, would
  change the terminal's state, and a document could use it to do so. Nor
  does the spec say where characters of no width, such as a combining
  accent, go, or whether plain-text output keeps the blanks that end a
  row, which figlet prints.
- Options and the choices made:
  - none never prints a character that has no display width of its own
    (wcwidth -1): control characters, among them ESC, are missing glyphs,
    a gap with a warning (OP-03, OP-124). Alternative: print them, as
    `cat` does.
  - A character of no width (wcwidth 0), such as U+0301 COMBINING ACUTE
    ACCENT, is printed after the character before it, in the same cell.
  - A row of plain text ends at its last cell that shows: the blanks that
    end it are not printed.
- Recommendation: the choices above. Printing control characters from a
  file someone else wrote is a security risk with no use in ASCII art.
- Interim: as recommended, in `render.c` and `output.c`.

## OP-145 — Spaces and font changes within a line

- Raised by: M9, PR #25
- Question: OP-25 says fonts on one line align on their baselines with no
  smushing across a font change. The spec does not say how a space
  between two words is drawn, or whether the same font in another style
  or another layout is a font change, as in `Text **bold**` where
  `paragraph` and `paragraph.bold` both use Standard.
- Options and the choices made:
  - A space is a character of its run, drawn in its run's font with that
    font's space glyph and smushed as figlet smushes it, so a line in one
    font is drawn exactly as figlet draws it. Alternative: a fixed gap of
    one column between words.
  - Characters of the same font in the same layout smush together even
    when their styles differ, since only their colors differ.
  - A change of layout counts as a change of font: `Big:full` next to
    `Big` starts a new figure, set beside the one before without
    smushing.
- Recommendation: the choices above; tests/figlet_lines.sh checks the
  first against figlet for every FIGlet 2.2.5 font.
- Interim: as recommended, in `render.c`.

## OP-146 — An input file that cannot be read

- Raised by: M9, PR #25
- Question: § Errors and exit codes makes an unreadable input file a
  runtime error (exit code 1), but does not say whether the files after it
  are still rendered.
- Options: (a) report it and go on with the next file, as `cat` does,
  exiting with 1 at the end (OP-74); (b) stop the run.
- Recommendation: (a): one missing file among many should not hide the
  rest, and the exit code still reports it.
- Interim: (a), in `main.c`.
