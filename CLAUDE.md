# marcii

marcii is a command-line program, written in C, that renders Markdown as large
ASCII-art text using FIGlet fonts (`.flf`, `.tlf`), with themes that map each
Markdown element to fonts and colors.

## Source of truth

- **`SPEC.md` is binding.** Every behavior is decided there (OP-01 to OP-77,
  OP-80 to OP-86, OP-90 to OP-97, OP-100 to OP-106, OP-110 to OP-113,
  OP-120 to OP-124, OP-130 to OP-146, OP-150 to OP-155 and OP-160 to
  OP-165). Its Architecture section fixes the module split, run sequence
  and design rules; its Implementation section fixes the tools and
  libraries. Read the sections relevant to your task before writing code.
- **Use the names in `SPEC.md` § Terms (OP-139).** They follow CommonMark: a
  paragraph is normal text, and `default` is never a Markdown element. When
  you ask the project owner about an element, show it in Markdown, not only
  by name, so that a name read two ways is caught at once.
- **`PLAN.md` sets the order of work.** Do one milestone per branch and pull
  request, and only start a milestone once every milestone it depends on is
  merged.
- **Never invent behavior.** If the spec is silent, ambiguous or contradicts
  itself:
  1. Add an entry to `OPEN_POINTS.md`: the next OP number, the question, the
     options, and your recommendation.
  2. If the choice is small and easy to reverse, implement your recommendation,
     keep it in one obvious place in the code, and list it under "Open points"
     in the PR description.
  3. Otherwise, leave that part unbuilt and say so in the PR description.
- **Do not edit `SPEC.md`** except in a PR whose only purpose is to record a
  decision the project owner has made in `OPEN_POINTS.md`. That PR moves the
  point into the spec's text, register and decision log.

## Build and test

- `make`: release build, producing `./marcii`.
- `make debug`: `-O0 -g` with AddressSanitizer and UndefinedBehaviorSanitizer.
- `make test`: every test, run against the debug build.
- `make clean`: remove build output.
- Flags: `-std=c11 -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700 -Wall -Wextra
  -Wpedantic -Werror`. The code must build cleanly with both GCC and Clang, on
  Linux and macOS.
- Golden tests live in `tests/golden/<name>/`: `input.md`, an optional
  `theme.yaml`, an optional `args` file (extra CLI arguments), and
  `expected.txt`. They run with a fixed test config, a fixed width and
  `--color=never`, and the runner diffs the output against `expected.txt`.
- Change an `expected.txt` only on purpose, and explain every change in the PR.
- Where `figlet` is installed, font-rendering tests also compare marcii's
  single-font output with `figlet`'s. They are skipped, with a notice, when
  `figlet` is missing; CI always installs it.

## Code rules

- Follow the module table in `SPEC.md` § Architecture: one `.c` and `.h` per
  module in `src/`, plus `main.c`. Do not merge or split modules without an open
  point.
- Layout produces rows of cells. Only `output.c` writes bytes or ANSI codes.
  Only `term.c` and `prompt.c` touch the terminal or `/dev/tty`. Every warning
  and error goes through `diag.c`.
- No dependencies beyond libc, POSIX and the vendored libyaml in
  `vendor/libyaml/`. Never modify vendored code; record its version in
  `vendor/libyaml/VERSION`.
- Pass context explicitly in structs; no mutable globals outside `diag.c`.
- Memory for each input comes from its arena. Tests must be clean under the
  sanitizers.
- Text is UTF-8 throughout; display width comes from `wcwidth`.
- Style: 4-space indentation, `snake_case`, `static` for anything file-local,
  include guards in headers.
- Where behavior is subtle, cite the spec point in a comment, for example
  `/* OP-29: an overlong word falls back to char wrap with a hyphen */`.

## Pull requests

- Branch name: `claude/mNN-short-name`, for example `claude/m03-smushing`.
- Make small, focused commits.
- The PR description lists:
  - the milestone and its acceptance criteria as a checklist, with each item
    ticked only when it passes;
  - before-and-after output for any change to rendered output;
  - any open points raised (see above).
- Tick the milestone's box in `PLAN.md` in the same PR.
- CI must be green before you ask for review.

## Definition of done

A milestone is done when:

- `make` and `make test` pass with no warnings, under both GCC and Clang;
- every behavior it adds has a test (golden, parser or unit) that names the
  spec point it checks;
- CI is green on Linux and macOS;
- `PLAN.md` and, if needed, `OPEN_POINTS.md` are updated.
