# Open points found during the build

`SPEC.md` decides OP-01 to OP-77, OP-80 to OP-86, OP-90 to OP-97, OP-100 to
OP-106, OP-110 to OP-113, OP-120 to OP-124, OP-130 to OP-146 and OP-150 to
OP-155. Questions found while building go here, numbered from OP-78 and
skipping numbers already taken, until the project owner decides them. A
decided point is then moved into `SPEC.md` (its section text, register and
decision log) and removed from this file.

Use this format for each entry:

```
## OP-NN — short title

- Raised by: milestone and PR
- Question: what the spec does not answer
- Options: the reasonable choices
- Recommendation: the choice proposed, and why
- Interim: what the code does until a decision, or "not built"
```

## OP-160 — What a prompt shows, and which answers it takes

- Raised by: M11, PR #29
- Question: the spec says a theme or font prompt "prints a numbered list
  of options and reads a number", that the numbers match `-l`'s, that a
  long list ends with a "show more" option chosen by Enter alone (OP-50,
  OP-55), that invalid input repeats the prompt, and that prompts read
  `/dev/tty` (OP-42). It does not say where the prompt is written, what
  its lines and question look like, which answers are numbers, whether a
  number not shown yet may be typed, what Enter does after the last page,
  or whether "repeats the prompt" means the whole list or its question.
- Options:
  - Where: (a) `/dev/tty`, the terminal the answer is read from; (b)
    stderr; (c) stdout.
  - Look: (a) a heading, `Themes:` or `Fonts:`; one page of entries in
    `-l`'s columns (OP-162), chopped at the terminal's width; while
    entries remain, the line `Press Enter to show more.`; then the
    question, `Theme number (1-40): ` or `Font number (1-148): `, which
    names the range. (b) The same without the range. (c) The "show more"
    option as a numbered entry of its own.
  - Answers: (a) the number of any entry of the list, shown yet or not,
    in decimal digits, with spaces or tabs around it allowed; (b) only
    the numbers shown so far; (c) a name too.
  - Invalid input, Enter after the last page included: (a) the question
    is asked again, under the list already on screen; (b) the whole list
    is printed again.
- Recommendation: (a) for each. Writing to `/dev/tty` keeps the prompt
  out of piped output and redirected warnings, as the answer is read
  there (OP-42). Since `-l` gives the same numbers, a user who knows a
  number from `-l` can type it at once. Asking only the question again
  keeps a long list from scrolling away at each typo.
- Interim: as recommended, in `prompt_ask` and `prompt_parse` in
  `src/prompt.c`.

## OP-161 — A prompt that gives no answer

- Raised by: M11, PR #29
- Question: OP-42 says what `ask` does with no terminal at all. It does
  not say what happens when there is nothing to choose, as with no theme
  files, or when the user ends the prompt with Ctrl+D instead of a number.
  Ctrl+C at a prompt is not "rendering or paused", which the exit-code
  table gives 130.
- Options:
  - Nothing to choose: (a) nothing is shown, and `ask` is skipped with a
    warning, `there is no theme to ask for; skipping ask`, so the next
    entry of the list is tried, as with no terminal; (b) an error.
  - Ctrl+D on an empty answer: (a) the prompt ends, and `ask` is skipped
    with a warning, `no theme was chosen; skipping ask`, so the next entry
    is tried; (b) the question is asked again; (c) the run ends. Text
    typed before Ctrl+D counts as the answer, as with Enter: as in live
    mode, the terminal takes Ctrl+D twice to end a line that holds text
    (OP-41), and the prompt then ends the line itself, as Enter would
    have.
  - Ctrl+C: (a) the run ends at once with code 130, as OP-74 says of
    Ctrl+C; (b) as Ctrl+D.
- Recommendation: (a) for each: both cases work like an unavailable
  theme or font (OP-12, OP-42), and Ctrl+C means "stop" everywhere but
  live mode. In both, the prompt ends its line on the terminal, so the
  warning or the shell's prompt does not follow the question on its line.
- Interim: as recommended, in `prompt_ask` in `src/prompt.c` and
  `ask_theme` and `ask_font` in `src/main.c`.

## OP-162 — The lines -l prints

- Raised by: M11, PR #29
- Question: OP-39 says `-l` prints three columns, a number starting at 1,
  the name and the description, chopped at the width. It does not say
  how the columns are separated and lined up, how `-l all` tells fonts
  from themes, what a line without a description looks like, what
  happens to a description or name holding a newline, a tab or an escape
  code (a theme's `description` is any YAML string), or what `-l` does
  with a file it cannot read, since it must read every font and theme for
  their descriptions.
- Options:
  - Columns: (a) the number right-aligned to the widest number, two
    spaces, the name padded to the widest name, two spaces, the
    description; a line without a description ends after its name, and
    no line ends with blanks, even where the chop leaves one, as no
    rendered row does. (b) Tabs between the columns.
  - `-l all`, or `-l fonts,themes`: (a) the fonts, then a blank line, then
    the themes, each list under a heading, `Fonts:` and `Themes:`, and a
    single list with no heading, so its lines can be read by a script;
    (b) headings always; (c) one list, numbered on.
  - Characters that cannot be shown, such as a newline, a tab or ESC, and
    bytes that are not UTF-8: (a) each shows as a space, so an entry stays
    on one line and cannot change the terminal's state; (b) printed as
    they are.
  - A file that cannot be read or is invalid: (a) listed, without a
    description, with the warning that reading it gives (OP-75, OP-130),
    as are a font's two-formats and case warnings (OP-121), so `-l`
    shows what is wrong; (b) left out, which would change the numbers the
    prompts give (OP-42).
- Recommendation: (a) for each.
- Interim: as recommended, in `prompt_line` in `src/prompt.c` and
  `print_list` and `list` in `src/main.c`.

## OP-163 — The width -l is chopped at

- Raised by: M11, PR #29
- Question: OP-39 chops `-l`'s lines "at the terminal width or the `-w`
  width". It does not say which width applies when stdout is not a
  terminal, whether the config's `wrap` and `width` keys count, or what
  `-w`'s modes do.
- Options: (a) the width rendering would take (OP-30, § Wrapping): `-w`'s
  width, else the config's `wrap` width, else `width.terminal` on a
  terminal (`auto` being its own width) and `width.other` otherwise; with
  no width, nothing is chopped; the modes play no part. (b) The terminal's
  width only, and nothing chopped when stdout is not a terminal.
- Recommendation: (a), one rule for every width; a user who wants `-l`
  unchopped in a pipe sets `width.other: none` or gives `-w`.
- Interim: as recommended, in `list` in `src/main.c`.

## OP-164 — How the pause prompt is shown and erased

- Raised by: M11, PR #29
- Question: OP-24 prints the pause prompt "as raw characters rather than
  in an ASCII font", stops "until Enter or Space is pressed", and erases
  the prompt afterwards "so the screen looks as if it had never been
  there". It does not say where the prompt starts, what happens to a
  tab, an escape code or a line wider than the terminal, how the erasing
  is done, and whether it differs on a terminal that shows no escape
  codes (OP-152), what other keys do, whether keys typed before the pause
  count, what Ctrl+C does to the prompt, or what happens when standard
  output is a terminal but `/dev/tty`, where the keys come from, cannot be
  opened.
- Options:
  - Drawing: (a) at the start of the line after the output before it, in
    no color, drawn as the pseudo-font `none` draws text (OP-144): a
    character with no width of its own, such as ESC, and a byte that is
    not UTF-8, are gaps with a warning, and a tab advances to the next
    multiple of 4 columns (OP-143). Each newline starts a line; nothing is
    wrapped or chopped, and blanks that end a line are kept, since the
    last line places the cursor. (b) Bytes written as they are.
  - Erasing: (a) back to the first column of the prompt's first row,
    counting the rows each line takes at the terminal's width (a line the
    terminal wraps takes more than one; with no width known, one), then
    clearing to the end of the screen (`ESC [ J`); (b) saving and
    restoring the cursor (`ESC 7`, `ESC 8`), which fails when the prompt
    makes the screen scroll, as it does at the bottom of the screen.
  - A terminal whose `TERM` is `dumb` or unset, which OP-152 takes to show
    no escape codes: (a) erased as on any terminal; (b) only the cursor's
    line blanked, with spaces and a carriage return, any lines above it
    left on screen. With (a), a user of such a terminal who sees the codes
    can give `--static`.
  - Keys: (a) Enter (CR or LF) or Space ends the pause, other keys are
    ignored and not shown, and keys typed before the pause count; (b) the
    same, with keys typed before the pause thrown away.
  - Ctrl+C: (a) the prompt is erased, then the run ends with 130 (OP-74);
    (b) the prompt is left on screen.
  - No `/dev/tty`: (a) the pause is skipped with a warning; (b) an error.
- Recommendation: (a) for each. `none`'s rules keep the prompt from
  changing the terminal's state and make its width known, which the
  erasing needs. Only escape codes can take a prompt of several lines off
  the screen, as OP-24 asks, and OP-152 decides what color does, not
  what a pause does.
- Interim: as recommended, in `pause_block` in `src/layout.c` and
  `on_pause` and `output_prompt_rows` in `src/output.c`.

## OP-165 — Live mode's details

- Raised by: M11, PR #29
- Question: OP-40 and OP-41 say how live mode reads and submits text,
  and § Architecture makes each batch a new input. They do not say where
  live mode reads from, what happens with no terminal, how a batch is
  spaced from the one before, where a batch that does not end with a
  newline starts its rendering, or which exit code Ctrl+C gives while a
  batch renders or pauses, when the table's 0 for "leaving live mode with
  Ctrl+C" and 130 for "Ctrl+C while rendering or paused" both apply.
- Options:
  - Where from: (a) `/dev/tty`, through `term.c`, as the prompts read
    (OP-42; § Architecture: the Terminal module's "keys from `/dev/tty`"
    serve Live); with no terminal at all, a runtime error, `marcii: cannot
    start live mode without a terminal`, exit code 1. (b) Standard input,
    so `marcii -e < notes.md` renders the file as one batch.
  - Spacing: (a) as input files are (OP-35, OP-141): each batch starts
    with the config's alignment (OP-63) and a paragraph gap after the
    batch before, on the terminal and in the `-o` file alike, the typed
    text standing above the gap on the terminal; (b) no gap between
    batches.
  - No newline at the end: (a) live mode writes a newline to the terminal
    before rendering, so the rendering starts on a line of its own below
    the text; (b) nothing, so the rendering's first row starts after the
    text.
  - Ctrl+C: (a) 0 while the user types, dropping the text typed since the
    last render; 130 while a batch renders or is paused, as the table's
    rows read; (b) 0 whenever live mode is running.
- Recommendation: (a) for each.
- Interim: as recommended, in `live_run` in `src/live.c` and `render` in
  `src/main.c`.
