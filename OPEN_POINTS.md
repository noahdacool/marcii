# Open points found during the build

`SPEC.md` decides OP-01 to OP-77, OP-80 to OP-86, OP-90 to OP-97 and OP-100
to OP-106. Questions found while building go here, numbered from OP-78 and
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

## OP-120 — A Standard font file in a search folder

- Raised by: M4 (font index and glyph fallback), PR #PRNUM
- Question: the built-in Standard font is always available (OP-05, OP-06),
  and the default config's `default_font` is `[Standard]`. When a search
  folder also holds a font named Standard, such as FIGlet's own
  `standard.flf` copied into `fonts/`, which one does the name `Standard`
  find, and which one does the index hold for `-l` and the prompts?
- Options: (a) the file in the folder: the built-in font comes after every
  configured folder; (b) always the built-in font, so a file named Standard
  is never used; (c) the file, with a warning that it hides the built-in
  font.
- Recommendation: (a). It follows OP-50, the first path wins, and lets a
  user replace Standard on purpose. `default` in the config's default list
  still means the built-in font (OP-53), and so does the font of last
  resort (OP-05), so neither can be replaced by accident.
- Interim: (a), in `build` in `src/fontdb.c`; `fontdb_builtin` always gives
  the built-in font.

## OP-121 — Font file names: case, colons and clashes

- Raised by: M4 (font index and glyph fallback), PR #PRNUM
- Question: OP-02 says a font's name is its file name without `.flf` or
  `.tlf`, matched case-insensitively, and that a name in both formats warns
  and uses the `.tlf` file. It leaves open: (1) whether the extension's case
  matters, as in `BIG.FLF`; (2) whether case-insensitive matching covers
  letters beyond ASCII, so that `élan` finds `Élan.flf`; (3) which file
  wins when one folder holds two files of one format whose names differ
  only in case, `Big.flf` and `big.flf`, which Linux allows; (4) what
  becomes of a file whose name holds a colon, since OP-46 says a font name
  cannot, and of a file named just `.flf`, whose name would be empty; (5)
  when the OP-02 warning is printed: whenever the folder is indexed, or when
  the font is used.
- Options: (1) any case, or lower case only. (2) every script, or ASCII
  only. (3) the first in byte order, or whichever the system lists first.
  (4) skip with a warning, skip silently, or list it under that name. (5)
  when the font is first used, or on every run.
- Recommendation: (1) any case, as names match in any case. (2) every
  script, by the C library's lower-case mapping in the UTF-8 locale of
  OP-71. (3) the first in byte order, so the choice does not depend on the
  order the system lists files in, with the same warning as for two
  formats, naming every file. (4) skip a name with a colon with a warning
  that names the file, so the user learns why the font is missing; skip an
  empty name silently, since no list can name it (OP-92). (5) when the font
  is first used, so that a folder holding both formats of fonts the user
  never asks for does not warn on every run.
- Interim: as recommended, in `font_format`, `lower`, `add_file`,
  `compare_found` and `fontdb_find` in `src/fontdb.c`.

## OP-122 — Search path expansion: ~user, unset variables, empty results

- Raised by: M4 (font index and glyph fallback), PR #PRNUM
- Question: OP-54 says to expand a leading `~` and `$VAR` or `${VAR}` in
  paths. It does not say what `~user` means, what a variable that is not
  set gives, or `~` when `HOME` is not set, which characters make a
  variable's name, or what an entry that expands to nothing names.
- Options: for `~user`: that user's home folder, or the text as written.
  For an unset variable or `HOME`: nothing, as in a shell, or skipping the
  entry with a warning. For names: a POSIX shell's, letters, digits and `_`
  not starting with a digit, any other `$` kept as written. For an empty
  result: the folder relative entries start from, or no folder.
- Recommendation: keep `~user` as written, since OP-54 names only `~`.
  Skip an entry that uses an unset variable, or `~` with `HOME` unset or
  empty, with a warning that names the variable: expanding to nothing would
  turn `$FONTS/big` into `/big`, a folder the user never meant. A variable
  that is set but empty expands to nothing, as in a shell. Use a POSIX
  shell's names. An entry that expands to nothing names no folder, with a
  warning, as an empty name is ill-formed on the command line (OP-92).
- Interim: as recommended, in `fontdb_expand` in `src/fontdb.c`.

## OP-123 — Empty FIGcharacters and FIGcharacter 0 in the missing-glyph order

- Raised by: M4 (font index and glyph fallback), PR #PRNUM
- Question: OP-03's first step is the current font's glyph for the
  character. The FIGfont standard lets an author put an "empty"
  FIGcharacter, every row empty, where a required character is not drawn,
  and says that the Deutsch characters are commonly made so. Is such a glyph
  the font's glyph, drawn as nothing, or a missing one? The standard also
  says that a FIGdriver prints FIGcharacter 0, a font's "missing
  character", for a character the font lacks; OP-03 does not mention it.
- Options: for empty glyphs: (a) they count as missing, so the character
  goes on down the chain; (b) they are drawn, as nothing, as FIGlet does.
  For FIGcharacter 0: (c) it plays no part, and OP-03's order stands; (d) it
  is drawn instead of the gap at step 5; (e) it is drawn at step 1, as
  FIGlet does, which ends the search at the first font that has one.
- Recommendation: (a) and (c). An empty glyph is the standard's
  placeholder for a character the font does not define, and drawing it
  would drop the character silently, which OP-03 rules out. FIGcharacter 0
  would cut OP-03's search short at any font that has one; the gap and its
  warning already mark the character.
- Interim: (a), in `own_glyph` in `src/render.c`, and (c): nothing reads
  FIGcharacter 0.

## OP-124 — The gap for a missing character: its width and its warning

- Raised by: M4 (font index and glyph fallback), PR #PRNUM
- Question: OP-03's step 5 leaves "a gap the width of a space", and a
  Proposed line adds that "the first time a character cannot be drawn in
  any font, marcii prints a warning". Whose space sets the width, when the
  current font's space glyph can be missing or empty in a damaged font? And
  is that one warning per run, or one for each character that cannot be
  drawn?
- Options: for the width: (a) the space as the chain draws it, normally
  the current font's, and one column when no font has one; (b) always the
  current font's space, which can be no columns at all. For the warning:
  (c) one per distinct character, each naming it; (d) one per run, naming
  the first.
- Recommendation: (a) and (c). (a) keeps every gap visible, as OP-03
  wants. (c) names every character the user may want a font for, and diag
  prints each warning only once however often the character comes back. A
  text in a script no font covers gives many warnings, which `2>/dev/null`
  silences (OP-12). Bytes that are not UTF-8 warn the same way, once per
  distinct sequence (OP-22, OP-72).
- Interim: (a) and (c), in `gap` and `render_pick` in `src/render.c`.
