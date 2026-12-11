# Open points found during the build

`SPEC.md` decides OP-01 to OP-77, OP-80 to OP-86, OP-90 to OP-97, OP-100 to
OP-106, OP-110 to OP-113 and OP-120 to OP-124. Questions found while building
go here, numbered from OP-78 and skipping numbers already taken, until the
project owner decides them. A decided point is then moved into `SPEC.md` (its
section text, register and decision log) and removed from this file.

Use this format for each entry:

```
## OP-NN — short title

- Raised by: milestone and PR
- Question: what the spec does not answer
- Options: the reasonable choices
- Recommendation: the choice proposed, and why
- Interim: what the code does until a decision, or "not built"
```

## OP-130 — What makes a theme invalid

- Raised by: M8, PR #19
- Question: OP-12 skips a theme that is "missing or invalid", with a
  warning, but the spec does not say what makes a theme invalid. OP-80
  answers the same question for `config.yaml`, where a file that cannot be
  parsed is set aside whole and a mistake in a file that parses is skipped
  key by key, but it names only the config.
- Options:
  1. Strict: any mistake, even an unknown key or a misspelled color, makes
     the whole theme invalid, and the next theme in the list is used.
  2. As OP-80 reads `config.yaml`: a theme is invalid only when it cannot
     be parsed. In one that parses, each mistake warns and is ignored, and
     the rest of the theme applies.
  3. As 2, but unknown keys are ignored silently, so a theme written for a
     later marcii loads without warnings.
- Recommendation: 2. One typo in a long theme should not throw the whole
  theme away, and themes and the config then follow one rule, with one form
  of warning. Unknown keys warn because a misspelled key, such as
  `h1.bodl`, is the likeliest theme mistake.
- Interim: option 2, in `theme_parse()` and `read_key()` in
  `src/theme.c`:
  - Invalid, skipped with `<file>:<line>:<column>: <problem>; skipping the
    invalid theme 'NAME'`: a file libyaml rejects, a second document, a key
    repeated in a mapping, a list or a mapping used as a key, more than
    1,000 levels of nesting (all found by `yamltree.c`, as for the config),
    and a top level that is not a mapping. Two spellings of one key, such
    as `bold` and `default.bold` (OP-09), count as a repeated key.
  - A file that cannot be read is skipped too, with `cannot read theme file
    PATH: <reason>; skipping the theme 'NAME'`.
  - An empty file, or one holding only comments, is a valid theme that
    defines nothing, as an empty config sets nothing.
  - In a theme that parses, an unknown key, an unknown field of a style and
    a value that OP-131 does not accept each give `<file>:<line>:<column>:
    <problem>; ignored`, and only that key or field is dropped.

## OP-131 — The values each theme key accepts

- Raised by: M8, PR #19
- Question: the reference theme in § Themes shows each key once, but the
  spec does not list the values each key accepts, as OP-80 does for
  `config.yaml`: how colors are spelled (OP-10 names three forms), how
  attributes are given, which keys the implied `default.` prefix (OP-09)
  may be written on, which fields `list_marker` entries and `hr` take, and
  what an empty `marker` list means.
- Options:
  1. The rules below, which follow `config.yaml` wherever a theme value has
     a config counterpart (font lists, numbers, spacing, marker strings).
  2. Looser spellings on top of 1: color names in any case or with hyphens
     (`Bright-Cyan`), `#RGB`, names beyond the 16 (`orange`), and
     attributes in one string (`bold underline`).
  3. As 1, and `default` also takes a style mapping (`{ fonts: [Big],
     color: white }`), so default text can have a color.
- Recommendation: 1. Each value has one spelling, matched exactly in lower
  case as OP-80 and OP-94 match words, so a typo warns instead of being
  guessed at. 2 and 3 can be added later without breaking any theme.
- Interim: option 1, in `parse_key()`, `read_key()`, `read_style()` and
  `read_field()` in `src/theme.c`:
  - Keys: `description`, `default`, `list_marker`, `hr` and `spacing`; the
    styles `h1` to `h6`, `paragraph`, `list`, `code_block`, `italic`,
    `bold`, `bold_italic` and `code`; and a block with an inline kind
    (OP-58), from `h1.italic` to `list.code`, where the block is `h1` to
    `h6`, `paragraph` or `list`. `code_block` takes no inline kind, since a
    code block's text has no emphasis. Any key may carry one `default.`
    prefix (OP-09), so `default.h1` is `h1`.
  - A style is a mapping with any of `fonts`, `color`, `background`,
    `attributes`, `pad_above` and `pad_below`. A mapping defines its key
    even when it is empty or all its fields are invalid, so `h1.bold: {}`
    keeps bold text in an h1 from taking the h1 style (OP-09).
  - `fonts`, and the `default` key: a list read as the config's
    `default_font` is, each entry a name or `{ name, layout }`; `[]` is
    allowed, and one bad entry makes the whole list invalid. `default`
    takes only a list, as in the reference theme.
  - `color` and `background`: one of the 16 names `black`, `red`, `green`,
    `yellow`, `blue`, `magenta`, `cyan` and `white` and their `bright_`
    forms, in lower case; a 256-color index from 0 to 255, written as the
    config writes numbers; or `#RRGGBB`, with hex digits in either case.
  - `attributes`: a list of `bold`, `dim`, `italic`, `underline` and
    `reverse`; `[]` is allowed.
  - `pad_above` and `pad_below`: any whole number, as `spacing` takes,
    since OP-59 lets gaps be negative.
  - `description`: a string.
  - `list_marker`: a list of mappings, one per nesting level, each a style
    with an optional `marker`, a list of strings of any length as the
    config's `list_marker` is. `marker: []` gives no marker, so the
    config's is used (OP-56). An entry that is not a mapping makes the
    whole key invalid, since the levels are counted by position.
  - `hr`: a mapping with `pattern` (a list of one or more strings),
    `length` and `repeat` (whole numbers from 1), and the style fields
    other than `fonts`, since a rule is printed as characters (OP-19).
  - `spacing`: a mapping with `line`, `paragraph` and `wrapped`, any whole
    numbers, as in the config.

## OP-132 — Theme file names

- Raised by: M8, PR #19
- Question: a theme's name is its file name without `.yaml` (Settled,
  OP-07), and the config says themes are found the same way as fonts, but
  the naming rules (OP-02, OP-50, OP-121) were written for fonts. The spec
  does not say whether theme names match in any case, whether `DARK.YAML`
  counts, which of `Dark.yaml` and `dark.yaml` in one folder wins, or
  whether a theme name may contain a colon.
- Options:
  1. As fonts: names match case-insensitively in every script, the
     extension matches in any case, the first folder wins whatever the
     case, and within one folder the first file in byte order wins, with a
     warning the first time the theme is used.
  2. Names match case-sensitively, as file names do on Linux.
- Recommendation: 1. One rule for both kinds of name, and `-t dark` finds
  `Dark.yaml` on Linux as it does on macOS.
- Interim: option 1, in `add_file()`, `compare_found()`,
  `theme_index_open()` and `theme_index_load()` in `src/theme.c`, with
  fontdb's case folding (`fontdb_fold()`). The warning reads `theme files
  'Dark.yaml' and 'dark.yaml' in 'DIR' have the same name; using
  'Dark.yaml'`. A file named just `.yaml` is skipped silently, as `.flf` is
  (OP-121), and so is an entry that is not a regular file, such as a
  folder. Unlike a font's, a theme's name may contain a colon, since no
  theme syntax uses one. Folders are searched as font folders are (OP-54,
  OP-86, OP-122), with warnings that say "theme folder".

## OP-133 — Loose ends in choosing a theme

- Raised by: M8, PR #19
- Question: `-t` takes a fallback list with the special values `ask`,
  `default` and `none`, and OP-12 skips a missing or invalid theme for the
  next one, but the spec does not say what happens when every entry fails;
  what `default`, `ask` and `none` mean as the config's `default_theme`
  (M5 accepts any non-empty name there, so `default_theme: default` would
  name itself); or what `ask_for_theme: yes` does with no terminal.
- Options:
  1. When every entry fails, theme none, with a warning, as OP-05 falls
     back to the built-in font. `default_theme: default` is theme none, the
     built-in theme, as `default` in the config's font list is the built-in
     font (OP-53); `ask` and `none` there mean what they mean in `-t`.
     `ask_for_theme: yes` acts as `-a` does, so with no terminal it warns,
     then falls to theme none.
  2. As 1, but `ask_for_theme: yes` acts as `-t ask,default`, so with no
     terminal the config's `default_theme` is used.
  3. When every entry fails, stop with an error, exit code 1.
- Recommendation: 1. A failed fallback never stops a run (OP-43), theme
  none is what a user gets with no themes at all, and `ask_for_theme: yes`
  then means exactly what `-a` means. 2 would suit a user who runs marcii
  from cron with `ask_for_theme: yes`, at the cost of a second rule for
  `ask`.
- Interim: option 1, in `try_entry()` and `theme_resolve()` in
  `src/theme.c`. The warnings are `no theme could be used; using theme
  none` and OP-42's `cannot ask for a theme without a terminal; skipping
  ask`. The special values are matched exactly, in lower case, as OP-94
  matches fixed values, so `-t None` names a theme file.

## OP-134 — Which key styles bold text in a paragraph

- Raised by: M8, PR #19
- Question: OP-09 says bold text inside an h1 takes `h1.bold`, else
  "simply the h1 style", and that `bold` means `default.bold`. Read the
  same way for every block, bold text in a paragraph would take
  `paragraph.bold`, else the `paragraph` style, and `bold` would apply only
  in blocks with no key of their own. In the reference theme, which
  defines `paragraph` and `list`, the top-level `italic`, `bold`,
  `bold_italic` and `code` would then style only text in h3 to h6. The
  spec also does not say which key a code block takes in a theme without
  `code_block`, or which a paragraph inside a list item takes.
- Options:
  1. Every block as OP-09's h1: `paragraph.bold`, else `paragraph`.
  2. Headings as OP-09 says: `h1.bold`, else `h1`, even when `bold` is
     defined. Body text, a paragraph or a list item: `paragraph.bold`,
     else the top-level `bold`, else `paragraph`. A block with no key of
     its own is default text: `bold`, else `default`.
  3. The top-level inline keys before the block everywhere: `h1.bold`,
     else `bold`, else `h1`. This contradicts OP-09's "simply the h1
     style".
- Recommendation: 2. It keeps OP-09 for headings, and gives the reference
  theme's `italic`, `bold` and `code` to the paragraphs and lists, which is
  what a reader of that theme would expect. A code block takes
  `code_block`, else `code`, else default text, so a theme without
  `code_block` styles code blocks as inline code, as OP-51 first decided. A
  paragraph inside a list item is list text, as the item's first line is.
- Interim: option 2, in `style_lookup()` and `style_block()` in
  `src/style.c`. The default style is the resolved default font with no
  color, attributes or padding.

## OP-135 — none and ask in font lists

- Raised by: M8, PR #19
- Question: OP-18 gives the pseudo-font `none`, which the reference theme
  uses for code, and `-f`'s special values are `ask` and `default`, but the
  spec does not say whether `none` may appear in other font lists (`-f`, a
  theme's `default`, the config's `default_font`), what an entry after it
  does, or whether `ask` is special outside `-f`. Nor does it say whether
  the special names match in any case, as font names do (OP-02).
- Options:
  1. `none` is the pseudo-font in every font list, and ends its list,
     since it draws every character. `ask` is special only in `-f`, and
     elsewhere names a font. Special names match exactly, in lower case.
  2. `none` only in an element's list, as the reference theme uses it;
     elsewhere it names a font file.
  3. As 1, but special names match in any case, as font names do.
- Recommendation: 1. `default` already works in every list, and `none` is
  useful as a default font: `-f none` prints a document as plain text, in
  the theme's colors. Reserving `none` costs only a font file of that
  name. Matching special names exactly in lower case follows OP-94, so
  `-f Default` names a font.
- Interim: option 1, in `walk()` and `build_chain()` in `src/style.c`.
  With `none` as the default font, every chain ends in `none`.

## OP-136 — When the default font runs out

- Raised by: M8, PR #19
- Question: OP-05 uses the built-in Standard font, with a warning, "if no
  font can be loaded at all". The spec does not say whether that warning
  is printed when no font was asked for, as with `default_font: []`, which
  OP-80 allows, and no `-f` or theme default. Nor does it say outright that
  a list given with `-f`, none of whose fonts loads, falls back to the
  theme's default list and then the config's, though OP-03 makes the
  default font the implicit last entry of every list and OP-49 says what
  `default` means in each layer.
- Options:
  1. Each of the three lists ends, implicitly, in `default` one layer
     down, so the resolved default font is the first font that loads along
     `-f`, the theme's list and the config's, then the built-in font. The
     OP-05 warning is printed only when a font on the way failed: empty
     lists reach the built-in font silently, as `default` in the config's
     list does (OP-53).
  2. As 1, but the warning is printed whenever the built-in font is
     reached at the end of the lists, empty lists included.
- Recommendation: 1. A user who sets `default_font: []` asks for no font,
  so nothing failed, and the warning is kept for a user whose fonts are
  missing.
- Interim: option 1, in `walk()` in `src/style.c`. The warning reads `no
  default font could be loaded; using the built-in Standard font`, after
  the warnings for the fonts that were not found.
