# Open points found during the build

`SPEC.md` decides OP-01 to OP-74. Questions found while building go here,
numbered from OP-75, until the project owner decides them. A decided point is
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

## OP-90 — May `-w` be combined with `-l`?

- Raised by: M6, PR #M6PR
- Question: OP-39 says `-l` output is "chopped at the terminal width or the
  `-w` width", but the option table, OP-65 and OP-66 say `-l` "may be
  combined only with --config, -p and --init". Both cannot hold: either `-w`
  is allowed with `-l`, or there is no `-w` width when listing.
- Options: (a) Keep "only": `-l fonts -w 60` is ill-formed, and `-l` is
  chopped at the terminal width, or at the config's width when the output
  is not a terminal; OP-39's wording changes to match. (b) Allow `-w` with
  `-l`, which then needs a rule for what modes such as `word` or `none`
  mean for a list that is always chopped.
- Recommendation: (a). OP-65 admits the options that "change what it
  lists", which `-w` does not, and the table's "only" is the later, more
  explicit statement.
- Interim: (a), in `goes_with_list()` in `src/args.c`.

## OP-91 — Does `--` end the options?

- Raised by: M6, PR #M6PR
- Question: the spec does not mention `--`. POSIX (Utility Syntax
  Guideline 10) and most programs read it as the end of the options, so
  that a file whose name begins with `-` can be named: `marcii --
  -notes.md`. Without that rule, `--` is an unknown option and the argument
  list is ill-formed.
- Options: (a) `--` ends the options: every later argument is an input
  file, even one that begins with `-`. (b) `--` is an unknown option.
- Recommendation: (a), the convention users expect. `-h` and `--version`
  still stand alone, so `marcii -h --` is ill-formed. Such a file can be
  named as `./-notes.md` either way.
- Interim: (a), in `scan()` in `src/args.c`.

## OP-92 — Empty names on the command line

- Raised by: M6, PR #M6PR
- Question: what does an empty name mean? It can be an empty entry in a
  list (`-t a,,b`, `-t dark,`, `-p a::b`, `--theme=`), a `-f` entry with a
  layout but no name (`-f :full`), an empty `-o` or `--config` file name,
  or an empty bare argument. In a shell's `PATH`, an empty entry means the
  current directory.
- Options: (a) Ill-formed: the help message and exit code 2. (b) Ignored,
  like a duplicate (OP-34); a list left with no entries, such as `-t ""`,
  would then need a meaning of its own (for `-p`, perhaps "no font
  paths"). (c) Passed on as an empty name, for the module that uses it to
  report as missing.
- Recommendation: (a). An empty name names nothing, so it is almost always
  a typo (`-t dark,`), and saying so at once is clearer than a later
  "theme '' was not found". It also avoids `PATH`'s legacy rule: the
  current directory is written `.`. `-e ""` stays valid: it is text, not a
  name.
- Interim: (a), in `split()`, `parse_font()`, `file_name()` and `scan()` in
  `src/args.c`.

## OP-93 — Spaces inside a list entry

- Raised by: M6, PR #M6PR
- Question: OP-34 says list arguments are "comma-separated with no
  spaces", but font names may contain spaces; OP-02's own example is
  `Slant Relief`. Does "no spaces" forbid `-f "Slant Relief"`, and what
  does `-t "a, b"` name?
- Options: (a) A space is part of the entry, as typed: `-f "Slant Relief"`
  names that font, and `-t "a, b"` names `a` and ` b`, which is then not
  found, with a warning that shows the space. "No spaces" means that
  commas alone separate entries. (b) Spaces around each entry are trimmed,
  so `-t "a, b"` names `a` and `b`. (c) Any space is ill-formed, so a font
  whose name has a space cannot be named on the command line.
- Recommendation: (a), the literal reading that keeps fonts such as
  `Slant Relief` usable from the command line.
- Interim: (a): `split()` in `src/args.c` keeps every character but the
  separator.

## OP-94 — Values outside an option's fixed set

- Raised by: M6, PR #M6PR
- Question: what happens to `--color=sometimes`, `-l colors`, or a `-f`
  layout such as `Big:wide`, `Big:` or `a:b:full`? OP-29 makes an invalid
  `-w` combination a warning, after which the configured default applies;
  the spec says nothing for the others. Are these values case-sensitive
  (`--color=Never`, `Big:Full`)?
- Options: (a) Ill-formed (OP-36): the help message and exit code 2. (b) A
  warning, and the value is ignored, as OP-29 does for `-w`: `--color`
  falls back to the config, a layout to the font's own, and `-l` has
  nothing to fall back to.
- Recommendation: (a), with values matched exactly as the spec writes
  them, in lowercase. A mistyped value is a mistake in the command, best
  reported before anything runs. `-w` stays the exception, because OP-29
  gives it a rule of its own.
- Interim: (a), in `parse_color()`, `parse_list_types()` and `parse_font()`
  in `src/args.c`.

## OP-95 — An input file named twice

- Raised by: M6, PR #M6PR
- Question: OP-34 drops duplicates in list arguments, so `-r a.md,a.md`
  renders `a.md` once. Bare arguments are not a list argument: is a file
  named twice among them, or once in `-r` and once bare, rendered twice?
- Options: (a) The input files form one list, the bare arguments and
  `-r`'s entries in command-line order, and a file named again is dropped,
  keeping its first place. (b) Only `-r`'s own list is deduplicated; bare
  arguments are rendered as typed, so `marcii a.md a.md` renders `a.md`
  twice.
- Recommendation: (a). It makes `marcii title.md *.md` render `title.md`
  first and only once, which is what someone typing that wants; rendering
  a file twice is rarely wanted. Names are compared as typed, so `a.md` and
  `./a.md` are two files.
- Interim: (a), in `collect_inputs()` in `src/args.c`.

## OP-96 — May `-e` be combined with bare input files?

- Raised by: M6, PR #M6PR
- Question: the option table says `-e` is "not allowed with `-r`", and that
  `-r`'s flag "is optional: bare arguments are input files". Is `marcii -e
  hello notes.md` ill-formed too?
- Options: (a) Yes: `-e` renders its text "instead of a file", and bare
  arguments are the same input files that `-r` names. (b) No: only `-r` is
  excluded, and both the text and the files are rendered, in an order still
  to be decided.
- Recommendation: (a).
- Interim: (a), in `check_combinations()` in `src/args.c`.
