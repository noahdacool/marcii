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

## OP-75 — What a malformed font does

- Raised by: M2, PR #8
- Question: M2 must read malformed fonts with "a warning instead of a
  crash" (PLAN.md), and OP-05 covers the case where no font loads at all,
  but the spec does not say which defects make a font unusable, which ones
  it is loaded despite, and which ones deserve a warning. Real fonts often
  bend the FIGfont standard: of the 559 fonts pyfiglet ships that marcii
  can read, 184 lack some of the seven Deutsch characters, 14 give a wrong
  Codetag_Count, 2 give a Baseline outside the glyph, and 2 have a blank
  line between code-tagged characters. FIGlet 2.2.5 loads all of them: it
  ignores Baseline altogether, and stops reading at the blank line, which
  loses 1 character of jacky.flf and 85 of pyramid.flf.
- Options:
  1. Strict: refuse, with a warning, any font that breaks the standard.
     Hundreds of fonts that work in FIGlet would not load.
  2. Do what FIGlet does: accept what it accepts, silently. But FIGlet
     ignores Baseline, which marcii needs to line fonts up (OP-25), and it
     silently drops everything after a line that is not a code tag, or a
     character the file cuts short.
  3. Three tiers: refuse a font that cannot be used, with a warning; load
     one where part of the file is lost or a value had to be changed, with
     a warning; load silently one that FIGlet reads without losing
     anything.
- Recommendation: 3. Users get every font FIGlet draws, a warning whenever
  marcii draws something other than what the file says, and never a crash.
- Interim: option 3, in `figfont_parse()` and `read_header()` in
  `src/figfont.c`:
  - Refused, with `font file 'F' is not usable: <why>`: a zipped file
    (OP-01), no `flf2` or `tlf2` signature, a header without its hardblank
    or one of its five required numbers, a header value outside the range
    the standard gives (Height below 1, Old_Layout outside -1 to 63,
    Comment_Lines below 0, Print_Direction outside 0 to 1, Full_Layout
    outside 0 to 32767), a file that ends inside its comments, or one with
    no complete character. FIGlet treats a Height below 1 as 1 and does not
    check the other ranges; no font pyfiglet ships has any of these.
  - Loaded, with `font file 'F', line N: <what>`: a Baseline outside 1 to
    Height (moved to the nearest row); a file that ends inside a character
    (that character is left out); a line that is not a code tag where one
    should be (the rest of the file is ignored, as FIGlet does).
  - Loaded silently: a file that ends after any complete character, even
    before all 102 required ones (FIGlet gives the missing ones empty
    glyphs; marcii leaves them out, so OP-03's fallback draws them); a wrong
    Max_Length or Codetag_Count, which marcii does not use; rows of one
    character that differ in width; blank lines where a code tag should be
    (skipped, as TOIlet does; FIGlet stops reading there); and code tags
    whose code no character can have (negative, a surrogate or above
    U+10FFFF), whose characters are read and dropped.

## OP-76 — Bytes outside UTF-8 in a font

- Raised by: M2, PR #8
- Question: OP-01 calls TOIlet fonts "a UTF-8 superset", and FIGlet 2.2.5
  reads every font as UTF-8, but FIGfonts predate UTF-8: the standard treats
  sub-characters as bytes, drawn in whatever 8-bit character set the system
  uses, and names Latin-1 as the usual one. 3 of the 18 FIGlet 2.2.5 fonts
  (term, bubble and digital, which draw `Ä` and other characters beyond
  ASCII with Latin-1 bytes) and 54 of the 559 fonts pyfiglet ships hold
  bytes that are not UTF-8. The spec does not say how to read such a byte in
  a glyph, a hardblank or a comment line.
- Options:
  1. Read the file as UTF-8, and a byte that is not part of a well-formed
     sequence as the Latin-1 character with its value.
  2. Read such a byte as U+FFFD, the replacement character.
  3. Draw the row as empty, as FIGlet 2.2.5 mostly does: its decoder gives
     up on the row, which comes out empty or garbled.
  4. Refuse the font, with a warning.
- Recommendation: 1. It never changes how a UTF-8 font reads, and it draws
  Latin-1 fonts as their authors drew them: term.flf draws `Ä` as `Ä`.
  Bytes 0x80 to 0x9F become C1 control characters, which output must not
  print raw.
- Interim: option 1, in `decode()` in `src/figfont.c`.

## OP-77 — A font's description when its first comment line says nothing

- Raised by: M2, PR #8
- Question: § Command-line interface proposes the first comment line as a
  font's description for `-l` (OP-39), and PLAN.md's M2 says the same. In
  61 of the 559 fonts pyfiglet ships, that line says nothing: it is blank
  in 47, such as the amc_ fonts and 1row.flf, whose text starts on the
  second line, and only decoration in 14, such as the row of `=` that
  starts each of the nine unzipped TOIlet fonts.
- Options:
  1. The first comment line as it is: those fonts show an empty
     description or a row of symbols.
  2. The first comment line that has a letter or digit in it: TOIlet's
     future.tlf then shows "This is future.tlf, or “Future”, by Sam
     Hocevar." A font whose comments start with a picture drawn in letters,
     such as trek.flf, still shows a line of the picture.
  3. No description for fonts, which § Command-line interface allows
     ("Fonts have no description column unless the font format has an
     equivalent").
- Recommendation: 2. It changes nothing for the 498 fonts whose first line
  has text, and gives 60 of the other 61 a real description.
- Interim: option 1, the spec's proposal, with the whitespace around the
  line removed, in `describe()` in `src/figfont.c`.

## OP-90 — May `-w` be combined with `-l`?

- Raised by: M6, PR #6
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

- Raised by: M6, PR #6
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

- Raised by: M6, PR #6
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

- Raised by: M6, PR #6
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

- Raised by: M6, PR #6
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

- Raised by: M6, PR #6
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

- Raised by: M6, PR #6
- Question: the option table says `-e` is "not allowed with `-r`", and that
  `-r`'s flag "is optional: bare arguments are input files". Is `marcii -e
  hello notes.md` ill-formed too?
- Options: (a) Yes: `-e` renders its text "instead of a file", and bare
  arguments are the same input files that `-r` names. (b) No: only `-r` is
  excluded, and both the text and the files are rendered, in an order still
  to be decided.
- Recommendation: (a).
- Interim: (a), in `check_combinations()` in `src/args.c`.
