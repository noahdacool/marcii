# Open points found during the build

`SPEC.md` decides OP-01 to OP-77, OP-80 to OP-86, OP-90 to OP-97, OP-100 to
OP-106, OP-110 to OP-113, OP-120 to OP-124 and OP-130 to OP-146. Questions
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

## OP-150 — How a color is downgraded

- Raised by: M10, PR #27
- Question: OP-10 says marcii downgrades colors automatically to what the
  terminal shows, but not how: which of 256 colors stands for a `#RRGGBB`
  color, which of the 16 named colors stands for a 24-bit color or a
  256-color index, or what the 16 named colors are taken to look like,
  since each terminal sets its own.
- Options:
  - (a) The nearest color by squared distance in red, green and blue,
    taking the 16 named colors as xterm shows them by default and indexes
    16 to 255 as xterm draws them (a 6×6×6 cube and 24 grays). In 256
    colors a `#RRGGBB` color becomes one of indexes 16 to 255, never one
    of the first 16, whose looks the user's terminal sets. In 16 colors an
    index from 0 to 15 is the named color with its number. A named color
    is never changed: it stays the terminal's own at every depth.
  - (b) The same with a perceptual distance, such as CIELAB ΔE or a
    weighted RGB distance, which matches the eye better and is harder to
    predict from the numbers.
  - (c) A fixed table from 256 colors to 16, as tmux has.
- Recommendation: (a). It is simple, predictable from the numbers alone,
  and close to what tmux and most terminal libraries do. `#ff8000`
  becomes index 208 (`#ff8700`) in 256 colors and yellow in 16; `#202020`
  becomes 234 and black.
- Interim: as recommended, in `output_downgrade` in `src/output.c`.

## OP-151 — NO_COLOR set to the empty string

- Raised by: M10, PR #27
- Question: OP-32 turns color on when `NO_COLOR` is unset. no-color.org,
  which defines the variable, says that only a `NO_COLOR` that is "present
  and not an empty string" turns color off. What does `NO_COLOR=` do?
- Options: (a) as no-color.org says: the empty string leaves color on;
  (b) as OP-32 reads: any `NO_COLOR`, even an empty one, turns color off.
- Recommendation: (a), so that `NO_COLOR=` means what it means for every
  other program that follows no-color.org.
- Interim: as recommended, in `term_auto_color_env` in `src/term.c`.

## OP-152 — TERM unset or dumb

- Raised by: M10, PR #27
- Question: OP-32's `auto` turns color on whenever output is a terminal
  and `NO_COLOR` does not ask for none, and OP-10 then picks 16 colors
  unless `TERM` says more. But a terminal whose `TERM` is `dumb`, or one
  with no `TERM` at all, may not understand escape codes, and would show
  them as text; OP-10 also says marcii downgrades to what the terminal
  supports, which for a dumb terminal is no color.
- Options: (a) under `auto`, no color when `TERM` is unset, empty or
  `dumb`, as git and GNU grep do, while `--color=always` and
  `color: always` still color, in 16 colors; (b) as OP-32 and OP-10 read:
  16 colors.
- Recommendation: (a).
- Interim: as recommended, in `term_auto_color_env` in `src/term.c`.

## OP-153 — The width of a terminal that reports none

- Raised by: M10, PR #27
- Question: `width.terminal: auto` is the terminal's own width (OP-30),
  but a terminal can report a width of 0, or fail to report one, as a
  serial line or a pseudo-terminal nobody has sized does. What width does
  output to it get?
- Options: (a) none: the width is unlimited, as OP-30 says when no width
  applies at all; (b) 80 columns, figlet's default; (c) the `COLUMNS`
  environment variable when it is set, then (a) or (b).
- Recommendation: (a). It is the rule OP-30 already gives, and adds no
  number of its own; a user with such a terminal can set `width.terminal`
  or give `-w`.
- Interim: as recommended, in `term_width` in `src/term.c` and
  `run_width` in `src/main.c`.

## OP-154 — An -o file that cannot be written, or is an input

- Raised by: M10, PR #27
- Question: OP-31 says the `-o` file is overwritten, but not what happens
  when it cannot be opened or written, or when it is one of the input
  files, which overwriting would destroy before it is read, as in
  `marcii notes.md -o notes.md`.
- Options and the choices made:
  - A file that cannot be opened is a runtime error,
    `marcii: cannot write <file>: <reason>`, and the run stops before
    anything is asked for or rendered, with exit code 1. Alternative:
    report it and render to the terminal anyway, as `tee` does.
  - A regular file that is one of the inputs, by any name, standard input
    included when `-` is an input, is a runtime error too,
    `marcii: cannot write <file>: it is also an input file`, and the file
    is left alone. Alternative: no check, as with a shell's `>`.
  - A write that fails later, such as on a full disk, is reported once in
    the same form; the file gets nothing more, the terminal output goes on
    to the end, and the run exits with 1. A write error on standard output
    likewise leaves the `-o` file to be written to the end. Alternative:
    stop the run at the first write error.
- Recommendation: the choices above. The user hears at once that the copy
  cannot be made, before answering a prompt or typing in live mode; a
  mistyped command cannot destroy an input; and a full disk does not cut
  the terminal output short.
- Interim: as recommended, in `output_file` and the streams of
  `src/output.c`.

## OP-155 — Colored blanks at the end of a row

- Raised by: M10, PR #27
- Question: OP-144 leaves out the blanks that end a row of plain text. In
  color, a blank can show: a style's background colors it, and so do
  reverse and underline. Are such blanks printed at the end of a row?
- Options: (a) printed: the row ends at its last cell that shows, counting
  a blank that shows a color, so a background fills each glyph's whole
  box to the end of every row, as it does inside the row, while blanks
  that show no color are still left out; (b) left out, as in plain text,
  so the background stops at each row's last character and leaves a
  ragged right edge, with a glyph's blank bottom row left uncolored.
- Recommendation: (a). Plain text, the `-o` file and `--color=never` are
  unchanged.
- Interim: as recommended, in `write_row` in `src/output.c`.
