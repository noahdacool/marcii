# Open points found during the build

`SPEC.md` decides OP-01 to OP-70. Questions found while building go here,
numbered from OP-71, until the project owner decides them. A decided point is
then moved into `SPEC.md` (its section text, register and decision log) and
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

## OP-71 — The locale that display widths are measured in

- Raised by: M1, PR #4
- Question: Display width comes from `wcwidth` (§ Implementation), and input
  is UTF-8 whatever the locale says (OP-22). But `wcwidth` measures in the
  character set of the current `LC_CTYPE` locale. Under the C or POSIX
  locale, which a program gets under `env -i` (as the golden tests run), in
  many cron jobs and in minimal containers, glibc's `wcwidth` returns -1 for
  every non-ASCII character, so even a `•` marker or a box-drawing glyph has
  no width. Which locale should marcii measure in, and what if the system
  has no UTF-8 locale at all?
- Options:
  1. Use the user's locale as it is. Widths of non-ASCII text are wrong
     whenever it is not UTF-8, and the output depends on the environment.
  2. Always measure in a UTF-8 locale: the user's own `LC_CTYPE` when it
     uses UTF-8, otherwise the first of `C.UTF-8`, `C.utf8`, `en_US.UTF-8`
     and `UTF-8` (macOS) that exists. Only `LC_CTYPE` changes, so number
     formats and messages are unaffected. If none exists, count every
     printable non-ASCII character as 1 column and warn once.
  3. Ship marcii's own width table instead of `wcwidth`. The same widths on
     every system, but it departs from § Implementation and needs updating
     for each Unicode version.
- Recommendation: 2. It keeps `wcwidth`, gives the same result whatever the
  environment, and changes nothing but `LC_CTYPE`. glibc's and macOS's
  tables still differ for some characters, such as newer emoji, so golden
  tests should use characters both agree on.
- Interim: option 2, in `utf8_init_locale()` and `utf8_width()` in
  `src/utf8.c`; `main.c` calls `utf8_init_locale()` first.

## OP-72 — How many gaps a run of invalid bytes makes

- Raised by: M1, PR #4
- Question: OP-22 treats invalid bytes as missing glyphs (a gap, with a
  warning), but does not say how the bytes are grouped. A character cut
  short, such as `E2 82` (the first two of the three bytes of `€`), could be
  one missing glyph or two.
- Options:
  1. One gap per invalid byte.
  2. One gap per "maximal subpart", as the Unicode Standard recommends
     (§ 3.9, "U+FFFD Substitution of Maximal Subparts") and as browsers (the
     WHATWG Encoding Standard) and Python do: a character cut short is one
     gap, and a byte that can never start a character is a gap of its own.
- Recommendation: 2, so a damaged file shows as many gaps as other tools
  show replacement characters for it.
- Interim: option 2, in `utf8_decode()` in `src/utf8.c`.

## OP-73 — The form of warnings and errors

- Raised by: M1, PR #4
- Question: OP-43 says diagnostics follow standard conventions and go to
  stderr, but not what they look like.
- Options:
  1. `marcii: warning: <text>` for a warning and `marcii: <text>` for an
     error, as GNU tools such as grep, sed and make print them.
  2. `marcii: warning: <text>` and `marcii: error: <text>`, as compilers
     do.
  3. `marcii: <text>` for both.
- Recommendation: 1, the form of the GNU Coding Standards that most
  command-line tools share. The name is always `marcii`, not the path
  marcii was started by. Before each message, stdout is flushed, as GNU's
  `error()` does, so that on a terminal a message appears after the output
  printed before it.
- Interim: option 1, in `src/diag.c`.

## OP-74 — The exit code when Ctrl+C follows an error

- Raised by: M1, PR #4
- Question: A run ends "with 0, or with the code of the first error"
  (§ Architecture, run sequence, step 8), and Ctrl+C while rendering or
  paused exits with 130. If an earlier input failed (code 1) and the user
  then presses Ctrl+C, which code does marcii exit with?
- Options:
  1. 1, the code of the first error, as step 8 reads.
  2. 130: Ctrl+C ends the run at once, and § Errors and exit codes calls
     only codes 1 and 2 errors.
- Recommendation: 2, because shells and scripts read 130 (128 + SIGINT) as
  "stopped by the user", which is what happened.
- Interim: option 2, in `record_exit()` in `src/diag.c`.
