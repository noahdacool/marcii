# marcii build plan

Milestones in dependency order. Each one is a branch and a pull request (see
`CLAUDE.md`). A milestone may start once everything in its **Depends on** line
is merged. After M1, the milestones M2, M5, M6 and M7 are independent and can
run in parallel.

Spec references point to sections and open points (OP-NN) in `SPEC.md`.

## Milestones

- [x] **M0 — Skeleton and CI**
  - Depends on: nothing.
  - Build: the `Makefile` (`make`, `make debug`, `make test`, `make clean`,
    `make install PREFIX=…`); `src/main.c` with `--version`; `tools/embed.c`
    (file to C byte array); libyaml 0.2.5 vendored in `vendor/libyaml/` with a
    `VERSION` file; FIGlet 2.2.5's `standard.flf` in `data/`;
    `THIRD_PARTY_NOTICES` with the FIGlet BSD-3-Clause and libyaml MIT notices;
    the `tests/run.sh` golden runner with one trivial case; a GitHub Actions
    workflow running `make` and `make test` on `ubuntu-latest` and
    `macos-latest`, with GCC and Clang, that installs `figlet`.
  - Done when: CI is green on every job, and `./marcii --version` prints the
    version.

- [x] **M1 — Support modules**
  - Depends on: M0.
  - Build: `utf8.c` (decoding, BOM skip, invalid bytes, `wcwidth`); `diag.c`
    (warnings printed once, errors, exit codes 0, 1, 2 and 130); `arena.c`.
  - Spec: Errors and exit codes; OP-22, OP-43.
  - Done when: unit tests cover valid, invalid and wide UTF-8, warn-once
    behavior and the exit codes.

- [x] **M2 — FIGfont parser**
  - Depends on: M1.
  - Build: `figfont.c` reading `.flf` v2 and `.tlf` files: header, hardblank,
    comment lines (the first becomes the font's description), the required
    characters and code-tagged characters; loading the embedded Standard font.
  - Spec: Fonts; OP-01, OP-05, OP-39.
  - Done when: every font in the FIGlet 2.2.5 distribution parses without
    error, and malformed fonts produce a warning instead of a crash.

- [ ] **M3 — Smushing and single-font rendering**
  - Depends on: M2.
  - Build: `smush.c` (layouts `full`, `kern`, `smush` and `default`; the six
    controlled smushing rules and universal smushing); rendering one string in
    one font.
  - Spec: Fonts; OP-04, OP-46, OP-48.
  - Done when: for every FIGlet 2.2.5 font and a fixed set of sample strings,
    marcii's output matches `figlet -f <font>` byte for byte. `full` matches
    `figlet -W` and `kern` matches `figlet -k`.

- [x] **M4 — Font index and glyph fallback**
  - Depends on: M2.
  - Build: `fontdb.c` (search paths, path expansion, naming, duplicates,
    loading on first use); the missing-glyph order in `render.c` (other case,
    later fonts, the default font, then a gap, with one warning).
  - Spec: Files and directories; Fonts; OP-02, OP-03, OP-06, OP-50, OP-54.
  - Done when: golden and unit tests cover each naming and fallback rule.

- [x] **M5 — Config and `--init`**
  - Depends on: M1.
  - Build: `yamltree.c` over libyaml; `config.c` (finding the config through
    `$XDG_CONFIG_HOME`, `~/.config` and `--config`; overlaying it on the
    defaults; warning about an invalid file); `defaults.c`; `--init`.
  - Spec: Configuration file; OP-13, OP-14, OP-66, OP-80 to OP-85.
  - Done when: the file `--init` writes holds every key at its built-in
    default and reads back as exactly those defaults (OP-85: the config in
    `SPEC.md` is an example, not the source of the defaults), running
    `--init` twice reports what already exists, and a missing config is
    silent while an invalid one warns.

- [x] **M6 — Command line**
  - Depends on: M1.
  - Build: `args.c` with every option and rule, and the help text.
  - Spec: Command-line interface; OP-33 to OP-38, OP-60, OP-61, OP-64 to OP-66.
  - Done when: table-driven tests cover accepted and rejected argument lists,
    including grouped flags, `=` forms, the `-e` rules, repeated options and
    the allowed combinations with `-h` and `-l`.

- [x] **M7 — Markdown parser**
  - Depends on: M1.
  - Build: `markdown.c` producing blocks and inline runs one block at a time:
    escapes, `*` emphasis using CommonMark's delimiter-run algorithm, literal
    passthrough of anything unrecognized, and directives.
  - Spec: Markdown support; Directives; OP-16, OP-17, OP-20 to OP-24, OP-27,
    OP-62, OP-63.
  - Done when: parser tests, partly drawn from the CommonMark spec suite, check
    the block and run structure for every supported element and every
    unsupported construct.

- [ ] **M8 — Themes and styles**
  - Depends on: M4, M5.
  - Build: `theme.c` (search, fallbacks, `ask`/`default`/`none`, validation,
    description); `style.c` (style-key lookup, the implied `default.` prefix,
    font chains, resolving `default` one layer down, layouts).
  - Spec: Themes; OP-07 to OP-12, OP-47, OP-49, OP-52, OP-53, OP-58.
  - Done when: unit tests cover each resolution rule, including the OP-49
    example, plus missing and invalid themes.

- [ ] **M9 — Layout**
  - Depends on: M3, M7, M8.
  - Build: `layout.c` (baseline composition, indentation, list markers and
    numbering, rules, vertical gaps and padding, wrapping, alignment including
    `justify`); end-to-end rendering to plain text.
  - Spec: Rendering and layout; Wrapping; OP-17 to OP-21, OP-25 to OP-30,
    OP-56, OP-59, OP-63.
  - Done when: golden tests cover each rule; the reference theme example in
    `SPEC.md` renders a sample document end to end. Golden tests also cover
    M4's font naming and missing-glyph rules (OP-02, OP-03, OP-06, OP-50,
    OP-54), which M4 could test only with unit tests, since nothing rendered
    yet.

- [ ] **M10 — Output and color**
  - Depends on: M9.
  - Build: `output.c` (terminal and `-o` sinks, color forms and downgrading,
    separation between input files); `term.c` (TTY detection, width, color
    capability).
  - Spec: Color and output; OP-10, OP-30 to OP-32, OP-35.
  - Done when: golden tests cover the `-o` file (overwritten, no color),
    `NO_COLOR`, `--color`, and downgrading to 256 and 16 colors.

- [ ] **M11 — Interactive behavior**
  - Depends on: M6, M10.
  - Build: `prompt.c` (numbered prompts, show more, invalid input); `-l`
    output; `pause` with its prompt trimming and erasing; `--static`; live mode
    in `live.c`; reading stdin with `-`.
  - Spec: Interactive behavior; Directives; OP-24, OP-39 to OP-42, OP-55,
    OP-64.
  - Done when: tests drive prompts, pauses and live mode through a
    pseudo-terminal helper (`posix_openpt`) in `tests/`.

- [ ] **M12 — Release**
  - Depends on: every milestone above.
  - Build: README usage examples; a man page; `make install`; a traceability
    check that lists any OP-NN in `SPEC.md` that no test or code comment names.
  - Done when: the traceability check reports nothing missing, and a clean
    checkout builds, tests and installs on Linux and macOS.
