# marcii Specification

Dec 9, 2026 · @Noah

## How this document tracks decisions

Every open point (OP-01 to OP-77, OP-80 to OP-86, OP-90 to OP-97, OP-100 to OP-106, OP-110 to OP-113, OP-120 to OP-124, OP-130 to OP-146, OP-150 to OP-155 and OP-160 to OP-165) is decided, and this spec describes marcii v1, including its architecture. Each requirement still carries its status, so it is clear which items came from the project owner and which were agreed during review.

- **Settled** — stated by the project owner, with no known conflict.
- **Proposed** — a recommendation that has not been agreed yet.
- **Open** — undecided. Each open point has an ID (OP-NN) and a row in the Open points register.

When an open point is decided, its row moves to Decided, a line is added to the Decision log, and the section text is rewritten to state the outcome. The register is the single list of what remains.

## Overview

marcii is a command-line program, written in C, that renders Markdown as large ASCII-art text. A theme chooses the font, and optionally the color, for each Markdown element.

Settled scope:

- CLI only; no GUI or TUI beyond simple prompts.
- Renders one or more Markdown files back to back, a single line of text given on the command line, or text typed in a live mode.
- Themes and settings live under `~/.config/marcii/`.
- One marcii-specific extension: HTML comments starting with `@marcii` carry directives. So far there are two, `pause` and `align`.
- Optional copy of the output to a file.

Proposed non-goals for the first version: full CommonMark coverage (links, images, tables), font editing, and non-terminal output formats such as HTML or images.

## Terms

**Decided (OP-139):** marcii names Markdown elements as CommonMark does. Each term below means only this, in this spec, in themes, in the code and in discussion, and a question about an element shows the element in Markdown rather than only naming it. Markdown support gives each element's exact syntax.

| Term | What it is | Example |
| --- | --- | --- |
| Block | One part of a document: a paragraph, a heading, a list item, a code block, a rule or a directive | |
| Paragraph | Normal text: one or more lines that form no other block, ended by a blank line or by a line that starts another block. The theme key `paragraph` styles paragraphs outside lists, and an inline kind alone is a paragraph's: `bold` is `paragraph.bold` (OP-138) | `Some text` |
| Heading | One to six `#`, then a space, a tab or the end of the line: h1 to h6 | `## Setup` |
| List item | A list marker, then the item's text and any blocks indented under it | `- Pack the tent` |
| List text | All the text of a list item, in every paragraph of the item (OP-137). The theme key `list` styles it | |
| Code block | The lines between two fences of three or more backticks | ```` ``` ```` |
| Rule | A line of three or more `-` | `---` |
| Directive | An HTML comment that starts with `@marcii` | `<!-- @marcii pause -->` |
| Run | A piece of a line in one inline kind | |
| Inline kind | Plain, italic, bold, bold-italic or inline code | `*a*`, `**a**`, `***a***`, `` `a` `` |

Two cases are easy to misread:

```markdown
####### foo

- Pack the tent,
  then the stove.

  Check the pegs.
```

The first line is a paragraph whose text is `####### foo`, because more than six `#` is not a heading (CommonMark example 63). The three lines of the list item are all list text: `Check the pegs.` is a second paragraph of the same item, as in CommonMark example 256.

`default` is not a Markdown element, and it is not a name for normal text. What it means depends on where it appears:

| Where it appears | What it means |
| --- | --- |
| The theme key `default` | The theme's default font list (see Fonts) |
| `default` in a font list | The default font of the layer below (see Fonts) |
| The key prefix `default.` | Nothing: `default.h1` is `h1` (OP-09) |
| `-t default` | The config's `default_theme` |
| `align default` | The config's default alignment (OP-27) |
| The layout `default` | The font's own layout (OP-48) |

The default style is what text takes when the theme defines neither its key nor its block's: the default font, with no color, attributes or padding (OP-134). `spacing.paragraph` is the gap for a blank line between any two blocks, not only between two paragraphs (OP-26).

## Files and directories

All user data lives in one directory tree (Settled):

```
~/.config/marcii/
├── config.yaml        settings, including the font search paths
├── fonts/             the default font search path, as written in config.yaml
└── themes/            one file per theme; file name minus .yaml = theme name
```

- **Settled:** a theme's name is its file name without the extension.
- **Decided (OP-132):** theme names follow the rules for font names (OP-121). The `.yaml` extension matches in any case, and names match case-insensitively in every script, so `-t dark` finds `Dark.yaml`. Across folders the first folder wins, whatever the case (OP-50). Within one folder, files whose names differ only in case, such as `Dark.yaml` and `dark.yaml`, go to the first in byte order, with a warning that names every file, printed the first time the theme is used. A file named just `.yaml` is skipped silently, and so is anything that is not a regular file, such as a folder. Unlike a font's name, a theme's name may contain a colon, since no theme syntax uses one. Theme folders are searched as font folders are (OP-54, OP-86, OP-122).
- **Decided (OP-02):** a font's name is its file name without `.flf` or `.tlf`, matched case-insensitively.
- **Decided (OP-06, OP-85):** fonts are found through a list of search paths in `config.yaml`. The built-in default is the `fonts/` folder in the config folder, which is also the entry `--init` writes; no other path, such as `/usr/share/figlet`, is built into the binary. With no paths configured, the built-in Standard font is the only font available. `-p/--path` replaces the configured list for one run.
- **Decided (OP-50):** paths are searched in the order listed. When the same font name exists in several paths, the first path wins. Within one folder, `.tlf` still wins over `.flf` (OP-02).
- **Decided (OP-120):** the built-in Standard font comes after every search folder, so a font file named Standard in one, such as FIGlet's own `standard.flf`, wins the name `Standard`, as the first path wins any name (OP-50). `default` in the config's default list (OP-53) and the font of last resort (OP-05) always mean the built-in font.
- **Decided (OP-14):** the config folder is `$XDG_CONFIG_HOME/marcii` when that variable is set, otherwise `~/.config/marcii`. `--config <file>` loads a different config file for one run.
- **Decided (OP-82):** an empty or relative `XDG_CONFIG_HOME` is ignored, as the XDG Base Directory Specification requires. When `HOME` is unset or empty too, there is no config folder: no config is read, silently, as for a missing file, and `--init` fails with an error.
- **Settled:** the input Markdown file has no extension check. **Decided (OP-22):** `-` as an input file name means standard input.
- **Decided (OP-54):** expand a leading `~` and `$VAR` or `${VAR}` in paths. Relative paths in `config.yaml` are resolved from the config file's folder, and those of the built-in defaults from the config folder (OP-85); relative paths given to `-p` are resolved from the current directory. A missing or unreadable folder is skipped with a warning. Only the top level of each folder is searched, not subfolders.
- **Decided (OP-122) — expansion:** `~` is expanded alone or before a slash; `~user` stays as written. A variable's name is a POSIX shell's: letters, digits and `_`, not starting with a digit; any other `$` stays as written. An entry that uses a variable that is not set, or `~` while `HOME` is unset or empty, is skipped with a warning that names the variable, rather than expanded to nothing, which would name another folder: `$FONTS/big` would become `/big`. A variable that is set but empty expands to nothing, as in a shell. An entry that expands to nothing names no folder, and is skipped with a warning.
- **Decided (OP-86):** a built-in search folder, `fonts/` or `themes/` in the config folder (OP-85), that does not exist is skipped silently, so a run with no files at all prints no warning. A folder the user named, in `config.yaml` or with `-p`, still warns when it is missing, and so does a built-in folder that exists but cannot be read.

## Fonts

**Decided (OP-01):** marcii reads FIGfont version 2 files (`.flf`) and TOIlet font files (`.tlf`), a UTF-8 superset that allows Unicode glyphs. Zipped fonts are not supported. A FIGfont is plain text: a header giving the glyph height, the baseline, a hardblank character and the layout (smushing) rules, followed by each glyph drawn row by row. The reference is the *FIGfont Version 2 FIGfont and FIGdriver Standard*.

**Decided (OP-75) — malformed fonts:** a broken font never crashes marcii. What is wrong with it decides what happens:

- A font that cannot be used is refused with a warning, so the next font in its list is used: a file that cannot be read, a zipped font, a file that does not start with `flf2` or `tlf2` (as in FIGlet, the `a` that follows is not checked), a header without its hardblank or one of its five required numbers, a header value outside the range the FIGfont standard gives, a file that ends inside its comments, or one with no complete character.
- A font that loses part of its file, or needs a value changed, loads with a warning that names the line: a Baseline outside the glyph is moved to the nearest row, a character the file cuts short is left out, and a line that is not a code tag where one should be ends the font, as it does in FIGlet.
- A defect that loses nothing loads silently. A font may end after any complete character, even before the seven Deutsch characters, as in FIGlet; those it lacks are left out, so OP-03's fallback draws them. Max_Length and Codetag_Count are not used, and the rows of one character may differ in width. Blank lines between code-tagged characters are skipped, as TOIlet does (FIGlet stops reading there). A code tag whose code no character can have (negative, a surrogate, or above U+10FFFF) is read, and its character dropped.

**Decided (OP-111) — rows of different widths:** a character whose rows differ in width is as wide as its widest row, and its shorter rows are blank to their right, so nothing the font draws is lost and the rest of the figure stays aligned. The FIGfont standard calls such a character an error. FIGlet's output for one is undefined, and TOIlet makes it as wide as its first row, cutting off whatever is longer.

**Decided (OP-76) — bytes outside UTF-8:** a font file is read as UTF-8, and a byte that is not part of a well-formed sequence is the Latin-1 character with its value. A font written in Latin-1, such as FIGlet's `term.flf`, then draws what its author drew.

**Settled:** wherever a font is named (theme, config, `-f`), a list of fonts may be given; the first one that loads is used.

**Decided (OP-02):** a font's name is its file name without the `.flf` or `.tlf` extension, matched case-insensitively, so `slant relief` finds `Slant Relief.flf`. If one name exists in both formats, marcii warns and uses the `.tlf` file.

**Decided (OP-121) — file names:** the extension matches in any case (`BIG.FLF`), and names match case-insensitively in every script, by the C library's lower-case mapping in the UTF-8 locale of OP-71, so `élan` finds `Élan.flf`. Within one folder, two files of one format whose names differ only in case, such as `Big.flf` and `big.flf`, go to the first in byte order, with the same warning as a name in both formats, naming every file. Across folders the first folder wins, whatever the case (OP-50). These warnings are printed the first time the font is used, so a folder holding both formats of fonts nobody asks for stays quiet. A file whose name would contain a colon is skipped with a warning that names it, since a font name cannot contain one (OP-46); a file named just `.flf` or `.tlf` is skipped silently, since no list can name it (OP-92).

**Decided (OP-03) — missing glyphs:** for each character, marcii tries in order:

1. The current font's glyph for that character.
2. For letters, the same font's glyph for the other case. Many fonts have only uppercase, and users expect lowercase to map onto it.
3. Steps 1–2 in each later font in the element's fallback list.
4. Steps 1–2 in the resolved default font, which is always the implicit last entry of every list.
5. If no font has it: leave a gap the width of a space. The character is never silently dropped.

A character drawn in a different font sits beside its neighbors without smushing, so a small gap can appear. Since letters and digits are covered by most fonts, this mostly affects symbols.

**Decided (OP-123) — empty glyphs:** a glyph whose rows are all empty, which the FIGfont standard lets a font give for a character it does not draw, counts as missing, so the character goes on down the list instead of vanishing. FIGcharacter 0, which the standard calls a font's missing character, plays no part: the order above stands.

**Decided (OP-124) — the gap and its warning:** the gap is as wide as a space found by the same steps, normally the current font's space. When no font of the list has a space, the gap is one column wide, so it always shows. The first time a character cannot be drawn in any font, marcii prints a warning on stderr that names it, once for each such character however often it comes back. Invalid bytes, which make gaps too (OP-22, OP-72), warn once for each distinct sequence.

**Decided (OP-04) — layout overrides:** the layout mode (how tightly glyphs are pushed together) can be overridden per font. In a theme, each font entry in a fallback list may carry an optional layout field. `-f` can also give an optional override for each font it names. With no override, the font's own setting applies.

**Decided (OP-46) — override syntax:** in `-f`, a font takes an optional colon suffix: `-f "Big:full,Standard"`. Font names therefore cannot contain a colon. In a theme, a font entry is either a plain name or a map: `fonts: [{ name: Big, layout: full }, Standard]`.

**Decided (OP-48):** layout values are `full` (glyphs side by side), `kern` (pushed together until they touch), `smush` (touching edges merge by the font's rules) and `default` (the font's own setting, used when no layout is given).

**Decided (OP-47, OP-49) — a layout belongs to one entry in one use:** a layout set on a font entry applies only to that font in that list. It has no effect on the same font in other uses, or on other fonts in the same list. When the entry that selected a font gives no layout, the font's own setting applies.

The special font name `default` may appear in any font list. Beyond acting as a fallback, its only purpose is to attach a layout. It always refers one layer down:

| Where `default` appears | What it refers to |
| --- | --- |
| An element's list in a theme, such as `h1` | The resolved default font: `-f`, then the theme's default list, then the config's |
| `-f` | The theme's default list, then the config's |
| The theme's own default list | The config's default list |
| The config's default list | The built-in Standard font, the ultimate default (OP-53) |

Following a `default` entry down the layers, the first layout found, starting from the top, wins. Example: with `h1: [Slant Relief, { name: default, layout: kern }]` and `-f Big:full`, an h1 that falls back is drawn in Big with `kern`, because the h1 entry is the most specific.

**Decided (OP-135) — `none` and `ask` in font lists:** the pseudo-font `none` (OP-18) may appear in any font list, `-f`, a theme's `default` list and the config's `default_font` included. It ends its list, since it draws every character, so `-f none` prints a document as plain text in the theme's colors. `ask` is special only in `-f` (OP-42); in any other list it names a font. The special names `default`, `none` and `ask` are matched exactly, in lower case, as other fixed values are (OP-94), so `-f Default` names a font.

**Decided (OP-110) — right-to-left fonts:** a font whose header sets Print_Direction to 1, such as FIGlet's `ivrit.flf`, draws its characters from right to left, as the FIGfont standard says and FIGlet does (TOIlet ignores the setting): the first character is rightmost, each later glyph joins on the left, and every layout rule applies with left and right swapped. That includes one case where FIGlet's output is undefined: under `kern` and `smush`, the blank columns that end every row of the first glyph are dropped, as those that start every row are in a left-to-right font.

**Decided (OP-112) — fonts without Full_Layout:** a font whose header has no Full_Layout takes its layout from Old_Layout as FIGlet 2.2.5 reads it, so it draws as it does in figlet: -1 is full width, 0 is `kern`, and a positive value smushes by the rules it adds up, except rule 6 (32, hardblank smushing), which FIGlet ignores there. With no rule left, as with Old_Layout 32 alone, the font smushes universally. The FIGfont standard counts 32 as rule 6; TOIlet follows neither and draws such a font in an overlap mode of its own.

**Decided (OP-113) — sub-characters beyond ASCII:** the smushing rules compare whole characters, as TOIlet does, so a sub-character beyond ASCII, which a `.tlf` font may contain, is never taken for one of the rules' ASCII characters. FIGlet compares only a character's low byte, so it would smush `ż` (U+017C) as if it were `|`.

**Decided (OP-05):** if no font can be loaded at all, marcii uses FIGlet's Standard font, built into the binary, and prints a warning.

**Decided (OP-136) — when the default font runs out:** `-f`'s list, the theme's default list and the config's each end, implicitly, in `default`, one layer down (OP-03, OP-49). So the resolved default font is the first font that loads along the three lists, and the built-in Standard font when none does. The warning of OP-05 is printed only when a font on the way could not be used: lists that name no font, such as `default_font: []` with no `-f` and no theme default, reach the built-in font silently, as `default` in the config's list does (OP-53).

## Themes

A theme maps Markdown elements to fonts and colors. Settled requirements:

- Each mapping gives an ordered list of fonts; later fonts are fallbacks.
- A mapping may give a color.
- A theme may give a default font for text with no mapping of its own.
- Lists have separate mappings for the marker (bullet or number) and the item text, per list type (ordered, unordered).

**Decided (OP-04):** each font entry in a mapping may carry an optional layout override (see Fonts; syntax is OP-46).

**Decided (OP-07, OP-52):** themes are YAML files with the `.yaml` extension. The key names and structure below are the reference format; later decisions (nested combinations, colors) extend it.

```yaml
description: Bold headings, quiet body text          # shown by -l themes (OP-39)
default:     [Standard]
h1:          { fonts: [{ name: Slant Relief, layout: full }, Slant, { name: default, layout: kern }], color: cyan, pad_below: 1 }
h1.bold:     { fonts: [Big], color: bright_cyan }     # bold inside an h1 (OP-09)
h2:          { fonts: [Slant], color: blue }
paragraph:   { fonts: [default] }
italic:      { fonts: [Slant] }                       # italic in a paragraph: paragraph.italic (OP-138)
bold:        { fonts: [Big, Standard], color: bright_white }
bold_italic: { fonts: [Slant Relief] }
code:        { fonts: [none], color: green }
code_block:  { fonts: [none], color: green, background: "#202020" }
list:        { fonts: [default] }                     # item text: all list types and levels (OP-58)
list.bold:   { fonts: [Big] }
list_marker:                                          # one entry per level; levels repeat when deeper (OP-58)
  - { fonts: [Standard], color: yellow, marker: ["-->", ">"] }
  - { fonts: [Small], marker: ["--"] }
  - { fonts: [Small], marker: ["•", "*"] }
hr:          { pattern: ["abc", "="], length: 8, repeat: 2 }
spacing:     { line: 1, paragraph: 3, wrapped: 1 }   # overrides the config (OP-20, OP-26)
```

**Decided (OP-08, OP-51, OP-58) — themeable elements:** default, h1–h6, paragraph, italic, bold, bold-italic, inline code, code block, list text, list markers and horizontal rule. Italic, bold, bold-italic and inline code are styled within the block they are in, as `h1.bold` or `list.italic`; written alone, they are a paragraph's (OP-138). List text has one style for all list types and levels; list markers have one entry per nesting level (see Markdown support). Code blocks are styled separately from inline code, so a theme can give them their own color and background. Alignment is not themeable; a directive sets it (OP-27).

**Decided (OP-09) — nested styles:** a nested style is a case of its own, not a combination. Bold inside an h1 is styled only by the key `h1.bold`. If the theme does not define `h1.bold`, that text simply gets the h1 style. Every top-level key carries an implied `default.` prefix: `h1` and `default.h1` mean the same thing, and either may be written.

**Decided (OP-134) — style key fallback:** the rule above holds for every block. Text of inline kind `b` inside block `a` takes the style `a.b`. When the theme does not define `a.b`, it takes the style `a`, and when the theme does not define `a` either, the default style: the default font, with no color, attributes or padding. It never takes the style `b`: the text `a.b` styles is a subset of the text `b` names, but the style `a.b` bears no relationship to the style `b`. So bold text in a paragraph takes `paragraph.bold`, else `paragraph`, else the default style, and the lines of a code block take `code_block`, else the default style. A theme may define `a.b` without `a`: with `list.bold` and no `list`, bold list text takes `list.bold`, and other list text the default font. An inline kind written alone, such as `bold`, is not that style `b`: it is short for `paragraph.bold` (OP-138), so bold text in a heading or a list item never takes it.

**Decided (OP-138) — normal text and inline keys:** normal text is a paragraph (see Terms), styled by `paragraph`; `default` is only the default font. An inline kind written alone, with or without `default.`, implies `paragraph.`: `italic` is `paragraph.italic`, and `bold`, `default.bold` and `paragraph.bold` are one key. A theme that writes two of them repeats a key, which makes it invalid (OP-130).

**Decided (OP-137) — paragraphs in a list item:** all the text of a list item is list text, in every paragraph of the item. A paragraph indented under an item after a blank line, such as `Check the pegs.` in the Terms example, is part of the item, as in CommonMark, so it takes `list`, `list.bold` and the other list keys, never `paragraph`. A heading or a code block inside an item keeps its own keys.

**Decided (OP-10) — colors:** themes may use every color form — the 16 named ANSI colors, 256-color indexes and 24-bit hex, for foreground and background — plus text attributes. marcii downgrades automatically to what the terminal supports; OP-150 says how. **Proposed:** 24-bit when `COLORTERM` is `truecolor` or `24bit`, 256 colors when `TERM` contains `256color`, otherwise 16; attributes bold, dim, italic, underline and reverse.

**Decided (OP-18) — code:** inline code and code blocks are drawn in their mapped ASCII font. Language tags and syntax highlighting are not supported. The pseudo-font `none` prints characters as ordinary text, without ASCII-art rendering.

**Decided (OP-144) — characters that print as themselves:** the pseudo-font `none` never prints a character that has no display width of its own (`wcwidth` gives -1), such as the control character ESC, which would change the terminal's state: it is a missing glyph, a gap with a warning (OP-03, OP-124). A character of no width that combines with the one before it, such as U+0301 COMBINING ACUTE ACCENT, is printed after that character, in the same column. A row of plain text ends at its last cell that shows: the blanks that end it, which figlet prints, are left out.

**Decided (OP-19) — horizontal rule:** the theme gives a `pattern`, a list of one or more strings. The first line repeats the first string, the second line repeats the second, and so on. An optional `length`, in printed characters, applies to every line; without it, the line runs to the terminal width. An optional `repeat` (1 or more, default 1) repeats the whole pattern. Empty strings are ignored; to get a blank line, use a string of spaces. With no pattern, the rule is `-`. The example above prints:

```
abcabcab
========
abcabcab
========
```

**Decided (OP-20):** a theme may override the config's spacing values, and any style may add `pad_above` and `pad_below` lines (see Rendering).

**Decided (OP-39):** a theme may include an optional `description`, which `-l` prints.

**Decided (OP-11):** no theme inheritance for now; each theme file stands alone.

**Decided (OP-12):** a theme that is missing or invalid is skipped with a warning that says which of the two it was, and marcii tries the next theme in the list.

**Decided (OP-130) — invalid themes:** a theme is read as `config.yaml` is (OP-80). It is invalid, and skipped with one warning that names the file, line and column, when libyaml rejects it, or when it holds a second document, repeats a key in a mapping, uses a list or a mapping as a key, nests more than 1,000 levels deep, or is not a mapping at its top level. Two spellings of one key, such as `h1` and `default.h1` (OP-09), or `bold` and `paragraph.bold` (OP-138), count as a repeated key. A file that cannot be read is skipped with a warning that says why. An empty file, or one holding only comments, is a valid theme that defines nothing. In a theme that parses, an unknown key, an unknown field of a style and a value its key does not accept each give a warning that names the file, line and column, and only that key or field is ignored; the rest of the theme applies.

**Decided (OP-131) — the values each key accepts:**

- Keys: `description`, `default`, `list_marker`, `hr` and `spacing`; the styles `h1` to `h6`, `paragraph`, `list` and `code_block`; a block with an inline kind, from `h1.italic` to `list.code`, where the block is `h1` to `h6`, `paragraph` or `list` (OP-58); and an inline kind alone, `italic`, `bold`, `bold_italic` or `code`, which is the paragraph's (OP-138). `code_block` takes no inline kind, since a code block's text has no emphasis. Any key may carry one `default.` prefix (OP-09), so `default.h1` is `h1`.
- A style is a mapping with any of `fonts`, `color`, `background`, `attributes`, `pad_above` and `pad_below`. A mapping defines its key even when it is empty or all its fields are invalid, so `h1.bold: {}` keeps bold text in an h1 from taking the h1 style (OP-134).
- `fonts`, and the `default` key: a list read as the config's `default_font` is, each entry a name or a mapping with `name` and an optional `layout`; `[]` is allowed, and one bad entry makes the whole list invalid. `default` takes only a list.
- `color` and `background`: one of the 16 names `black`, `red`, `green`, `yellow`, `blue`, `magenta`, `cyan` and `white` and their `bright_` forms, such as `bright_cyan`; a 256-color index from 0 to 255, written as the config writes numbers; or `#RRGGBB`, its hex digits in either case.
- `attributes`: a list of `bold`, `dim`, `italic`, `underline` and `reverse`; `[]` is allowed.
- `pad_above` and `pad_below`: any whole number, since gaps may be negative (OP-59).
- `description`: a string.
- `list_marker`: a list of mappings, one per nesting level, each a style with an optional `marker`, a list of strings of any length, as the config's `list_marker` is. `marker: []` gives no marker, so the config's is used (OP-56). An entry that is not a mapping makes the whole key invalid, since the levels are counted by position.
- `hr`: a mapping with `pattern` (a list of one or more strings), `length` and `repeat` (whole numbers from 1), and the style fields other than `fonts`, since a rule is printed as characters (OP-19).
- `spacing`: a mapping with `line`, `paragraph` and `wrapped`, each any whole number, as in the config.

Other words are matched exactly, in lower case, as in the config.

**Decided (OP-58) — nesting depth:** a style key is at most one block style plus one inline style (`h1.bold`, `list.italic`). Bold and italic together are always `bold_italic`, so bold-italic inside an h1 is `h1.bold_italic`.

## Configuration file

`~/.config/marcii/config.yaml` holds user settings. The settings named so far:

**Decided (OP-13, OP-44, OP-66) — missing or broken config:** every default value is written into marcii's C source, so marcii works with no files at all. A missing config file is not an error and produces no warning; marcii simply uses the built-in defaults. A config file that exists but cannot be parsed produces a warning, and marcii uses the built-in defaults for that run without touching the file. A key missing from a valid file takes its built-in default.

**Decided (OP-80) — mistakes in a valid file:** a file that parses is read key by key. A key with an invalid value gives a warning and keeps its built-in default, an unknown key gives a warning and is ignored, and the rest of the file applies. A file counts as one that cannot be parsed, with one warning and all the built-in defaults, when libyaml rejects it, or when it holds a second document, repeats a key in a mapping, uses a list or a mapping as a key, nests more than 1,000 levels deep, or is not a mapping at its top level. Each warning names the file, line and column. The values each key accepts:

- `font_paths`, `theme_paths`: a list of non-empty strings, kept as written and expanded when used (OP-54); `[]` is allowed.
- `default_theme`: a non-empty string.
- `ask_for_theme`: YAML 1.1's booleans as PyYAML reads them, `yes`/`no`, `true`/`false` and `on`/`off`, each in lower case, Capitalized or UPPER CASE.
- `default_font`: a list whose entries are each a name, or a mapping with `name` and an optional `layout` (`full`, `kern`, `smush` or `default`); `[]` is allowed. One bad entry makes the whole key invalid.
- `list_limit.fonts`, `list_limit.themes` and `indent.spaces`: a whole number from 1; `indent.columns`: from 0; `spacing.line`, `spacing.paragraph` and `spacing.wrapped`: any whole number. Numbers are decimal, may be quoted, and must fit in an `int`.
- `list_marker`: a list of strings of any length, the empty string included.
- `align`: `leading`, `trailing`, `hcenter` or `justify`. `default` is not accepted, since it means this key's own value.
- `wrap`: one string in `-w`'s form, its entries separated by commas without spaces (OP-34), such as `word,chop,100` (see also OP-81).
- `width.terminal`: `auto` or a whole number from 1; `width.other`: `none` or a whole number from 1.
- `color`: `auto`, `always` or `never`.

Other words are matched exactly, in lower case. A key with no value, such as `color:`, has an invalid value; it does not count as missing.

**Decided (OP-83):** a file named by `--config` that does not exist gives a warning, and the run uses the built-in defaults. Only a missing file at the default location is silent.

**Decided (OP-66) — `--init`:** creates the `marcii` folder at the default location (`$XDG_CONFIG_HOME/marcii`, or `~/.config/marcii`), with the default `config.yaml` and the `fonts/` and `themes/` subfolders, and prints the path. Anything that already exists is left alone, with a short message saying so; this is not an error. `--init` stands alone, like `-h` (OP-97).

**Decided (OP-84) — what `--init` prints:** its messages go to stderr, as marcii's other messages do, so they never mix with `-l` or rendered output on stdout (OP-43). Each item gets one line with its full path, the folder first:

```
marcii: created /home/u/.config/marcii
marcii: created /home/u/.config/marcii/config.yaml
marcii: created /home/u/.config/marcii/fonts
marcii: created /home/u/.config/marcii/themes
```

An item that is already there gives `marcii: <path> already exists; left alone`, which is not an error. Missing folders above the config folder, such as `~/.config` on a new Mac, are created with mode 700, as the XDG Base Directory Specification asks. `config.yaml` is created only when nothing by that name exists, so it is never overwritten or written through a symbolic link, and a write that fails part-way removes the partial file. Anything that cannot be created is an error, `marcii: cannot create <path>: <reason>`, with exit code 1. It stops `--init`.

**Decided (OP-13, OP-85) — the keys.** An example file with every key; comments name the open point behind each key. Like the other YAML files in this spec, it is an example of what a file can hold, not the source of truth for default values: the built-in defaults are written in marcii's C source, together with the `config.yaml` that `--init` writes.

```yaml
# marcii configuration: $XDG_CONFIG_HOME/marcii/config.yaml, or ~/.config/marcii/config.yaml (OP-14).
# A missing key uses the built-in default shown here.
# Relative paths start from the folder this file is in (OP-54).

font_paths:                    # searched in order; first match wins (OP-06, OP-50)
  - fonts
theme_paths:                   # themes found the same way as fonts
  - themes

default_theme: none            # used for -t default; "none" until you add a theme
ask_for_theme: no              # yes = ask when neither -t nor -a is given; no = use default_theme
default_font: [Standard]       # font list; entries may carry layouts, e.g. { name: Big, layout: full }

list_limit:                    # entries per page in prompts (OP-50, OP-55)
  fonts: 32
  themes: 32

indent:                        # OP-17
  spaces: 2                    # source spaces per indent level
  columns: 8                   # rendered columns per indent level

list_marker: ["*"]             # default marker when the theme gives none (OP-56)

align: leading                 # alignment at the start of each input file (OP-63)

wrap: word                     # word | char | chop | none, or a combination (OP-28)
width:                         # OP-30
  terminal: auto               # auto = current terminal width, or a number
  other: 128                   # when output is not a terminal; none = unlimited

spacing:                       # gap in rendered lines; may be negative (OP-20, OP-26, OP-59)
  line: 1                      # after a single newline
  paragraph: 3                 # after one or more blank lines
  wrapped: 1                   # between the pieces of one wrapped line

color: auto                    # auto | always | never (OP-32)
```

**Decided (OP-85) — the default font and theme folders:** with no config file, marcii searches the `fonts/` and `themes/` folders in the config folder, so fonts put there are found before any config exists. The default `config.yaml` lists them as relative entries, `fonts` and `themes`, which resolve from the config file's own folder (OP-54), so the same file works wherever the config folder is, `$XDG_CONFIG_HOME` included. A built-in default always resolves from the config folder, so a `--config` file that leaves these keys out still searches it. With no config folder (OP-82), the built-in defaults search no folder.

## Markdown support

The first version supports the elements below (Settled). Syntax characters are never printed, even with theme `none`.

| Element | Syntax | Notes |
| --- | --- | --- |
| Headings 1–6 | `#` … `######` | Standard levels only; `#######` is ordinary text |
| Paragraph | plain text | Every source newline starts a new rendered line (OP-20) |
| Italic | `*text*` |  |
| Bold | `**text**` |  |
| Bold-italic | `***text***` |  |
| Inline code | `` `code` `` | Drawn in its mapped font; `none` prints plain characters (OP-18) |
| Code block | ```` ``` ```` fences | Styled separately from inline code; language tag ignored (OP-18); backticks only (OP-101) |
| Indentation | leading spaces | Sets each line's indent level (OP-17, OP-102) |
| Unordered list | `-`, `*`, `+` | Marker strings set by the theme per nesting level; all three source characters render the same (OP-56) |
| Ordered list | `1.` or `1)` | Numbered automatically from the first item's number, as in CommonMark (OP-56) |
| Horizontal rule | `---` | Pattern set by the theme (OP-19); `- - -` and longer runs too (OP-101) |
| Escape | `\*` | Prints the next character literally (OP-62, OP-100) |

**Decided (OP-16) — everything else is text:** marcii recognizes only the syntax above. Anything else — links, images, tables, blockquotes, `_underscore_` emphasis, and HTML, including ordinary comments — prints as the literal text that was typed.

**Decided (OP-105):** unsupported syntax is not recognized at all, so it is ordinary text, and marcii's own syntax works inside it as anywhere else: `[*a* link](/url)` prints `[`, then `a` in italic, then ` link](/url)`.

**Decided (OP-101) — rules and fences:** three or more `-`, with any spaces or tabs between and after them (`---`, `- - -`, `-----`), make a rule, and three or more backticks open a code fence. CommonMark's other forms are text (OP-16): `***` and `___` rules, and `~~~` fences. `* * *` is three nested list items, since `*` followed by a space starts an item.

**Decided (OP-20) — line breaks:** every newline in the source starts a new rendered line. Soft breaks, hard breaks and trailing-space breaks are treated the same. Spacing is under Rendering.

**Decided (OP-17) — indentation:** indented code blocks are not supported; code uses fences. Leading spaces set the indent level: every `indent.spaces` source spaces (config) is one level, and each level shifts the rendered output right by `indent.columns`. **Proposed:** partial levels round down, and a tab advances to the next multiple of 4 spaces, as in CommonMark.

**Decided (OP-102) — each line's indent level:** every line of a paragraph, heading or list item gets its own indent level, from its own leading whitespace, so each rendered line keeps the indentation it was given in the source (OP-20). Inside a list item, the whitespace counts from the item's content column, where the text after its marker starts: a line lined up under the item's first word is level 0, and the item's nesting is its list depth.

**Decided (OP-103):** with no indented code blocks, CommonMark's 4-column limit goes too: a heading, list item, rule or code fence may start after any amount of whitespace, which only sets its indent level. A list indented by 4 spaces is still a list, shifted right.

**Decided (OP-21, OP-56, OP-58) — lists:** a theme has one `list` style for item text, shared by both list types and every nesting level. `list_marker` is a list with one entry per nesting level, shared by both list types. When a list is nested deeper than the entries given, the levels repeat: with entries for `-`, `--` and `>`, the fourth level uses `-` and the fifth `--` again.

Each `list_marker` entry gives one `marker` list for unordered lists at that level; `*`, `-` and `+` sources all render the same. A marker may be several characters long (`-->`), and a list of strings gives fallbacks: marcii tries the first string in every font of the entry's font list, then the second string in every font, and so on. When the theme gives no marker, the config's default marker is used.

Ordered lists are numbered automatically, as in CommonMark: the first item's number in the source is the start, and each later item adds one, whatever number it was written with. The delimiter (`1.` or `1)`) follows the source. Letter and Roman-numeral markers are not CommonMark and print as text.

**Decided (OP-56):** a marker string is usable in a font only when the font has every one of its characters, so a marker is never split across fonts.

**Decided (OP-140) — where a marker and its item go:** a list item's marker is drawn at the item's indentation, followed by a space in the marker's font, as `- ` is written. The item's text starts right after that space, at the item's content column, and the item's other lines, the pieces of its wrapped lines and the blocks inside it, such as a second paragraph or a nested list, line up there. Each item measures its own marker, so `9.` and `10.` leave their text ragged rather than aligned. An empty marker string, as in `marker: [""]`, draws nothing and takes no room. When no marker string is usable in any font of the entry (OP-56), the first string is drawn as text is, through the missing-glyph order, with a gap and a warning for each character that no font has (OP-03). An item whose first line holds another block, as in `- # Title`, `- - a` or `* ---`, draws its marker on that block's first line, and a marker written before a directive with no text before it, as in `- <!-- @marcii pause --> text`, is drawn on a line of its own (OP-106).

**Decided (OP-22) — encoding:** input is UTF-8. A byte-order mark is skipped, and invalid bytes are treated as missing glyphs (a gap, with a warning).

**Decided (OP-72) — invalid bytes:** a run of invalid bytes makes one gap per maximal subpart, as the Unicode Standard recommends (§ 3.9, "U+FFFD Substitution of Maximal Subparts") and as browsers and Python do. A character cut short, such as `E2 82` (the first two of the three bytes of `€`), is one gap, and a byte that can never start a character is a gap of its own.

**Decided (OP-62):** a backslash makes the next syntax character literal, so `\*` prints an asterisk.

**Decided (OP-100):** as in CommonMark, a backslash escapes any ASCII punctuation character, so `\[` and `\_` print `[` and `_`, and text written for other Markdown renderers prints the same in marcii. Before any other character, the backslash prints too: `\a` prints `\a`.

## Directives

An HTML comment whose text begins with `@marcii` is a directive to marcii rather than content (Settled). It is never printed.

| Directive | Effect | Status |
| --- | --- | --- |
| `<!-- @marcii pause [prompt] -->` | Stops until Enter or Space is pressed, optionally showing a prompt | Decided (OP-24) |
| `<!-- @marcii align <type> -->` | Sets the alignment of all text after it: `leading`, `trailing`, `hcenter`, `justify` or `default` | Decided (OP-27) |

**Decided (OP-23):** an unknown directive is ignored completely.

**Decided (OP-23):** the `@marcii` keyword and directive names are case-insensitive, and extra whitespace between words is allowed.

**Decided (OP-104):** the `align` type is case-insensitive too. An `align` with no type, an unknown type or more than one word is ignored completely, as an unknown directive is.

**Decided (OP-24) — pause:** a pause always applies unless output is piped or redirected. Everything after `@marcii pause` up to the end of the comment is the prompt, printed as raw characters rather than in an ASCII font. Whitespace is trimmed this way:

- Leading whitespace is removed up to and including the first newline; whitespace after that newline is kept.
- Trailing whitespace is removed back to and including the last newline; whitespace before it is kept.

So these two both print `Press Enter...` with nothing around it:

```
<!-- @marcii pause Press Enter... -->

<!--
@marcii pause
Press Enter...
    -->
```

While this one prints the prompt indented, followed by a blank line:

```
<!-- @marcii pause
    Press Enter...

-->
```

After the key press, the prompt is erased, so the screen looks as if it had never been there; OP-164 says how. The `-o` file never contains it. **Proposed:** with no prompt text, nothing is shown while paused.

**Decided (OP-164) — showing and erasing the pause prompt:** the prompt starts at the beginning of the line after the output before it, in no color, and is drawn as the pseudo-font `none` draws text (OP-144): a character with no width of its own, such as ESC, and a byte that is not UTF-8 are gaps with a warning, and a tab advances to the next multiple of 4 columns (OP-143). Each newline in the prompt starts a line. Nothing is wrapped or chopped, and the blanks that end a line are kept, since the last line places the cursor. Enter (CR or LF) or Space ends the pause; any other key is ignored and not shown, and keys typed before the pause count. The prompt is then erased: the cursor goes back to the first column of the prompt's first row, counting the rows each line takes at the terminal's width (a line the terminal wraps takes more than one, and with no width known, each line takes one), and the screen is cleared from there to its end (`ESC [ J`). Only escape codes can take a prompt of several lines off the screen, so the prompt is erased the same way on a terminal whose `TERM` is `dumb` or unset: OP-152 decides what color does there, not what a pause does, and a user who sees the codes can give `--static`. Ctrl+C during a pause erases the prompt, then ends the run with code 130 (OP-74). When output is a terminal but `/dev/tty`, where the keys are read, cannot be opened, pauses are skipped with a warning.

**Decided (OP-27) — alignment:** `<!-- @marcii align <type> -->` sets the alignment of all text after it, until the next `align`. The types are `leading`, `trailing`, `hcenter`, `justify` (which spreads words across the full width) and `default`, which returns to the config's default alignment (`leading` unless changed). To center one line, put `align hcenter` before it and `align default` after it. A directive inside a line acts as a line break. `justify` is in v1: the renderer knows every word's rendered width, so it shares the spare columns among the gaps, and, as in normal typesetting, the last line of each paragraph is not stretched. OP-142 says which lines are stretched.

**Decided (OP-63):** a `pause` inside a line acts as a line break, like `align`. When the width is unlimited, alignment is always `leading`. Each input file starts with the config's default alignment, which is `leading` unless changed.

**Decided (OP-106) — a directive on a line of its own:** it is not content, so paragraphs, list items and lists go on across it as they would without it, where CommonMark would end them at an HTML block: a pause between two items of an ordered list keeps their numbering. The text it interrupts is split there, as a directive inside a line splits that line, and goes on after it; a line that would end the text anyway, such as a heading, still ends it. Blank lines before a directive count for the block after it too, as if the directive were not there (OP-26). A list marker written before a directive shows before it, on a line of its own: `- <!-- @marcii pause --> text` shows the marker, pauses, then shows `text` on the next line. The split is made in the block structure, as CommonMark splits a paragraph at an HTML block, so emphasis and inline code do not reach across a directive's line, and a directive line always acts. A fenced code block in a list item, which has no lazy lines, still ends at a directive line less indented than the item's text, as it does at any other line there; the list goes on.

## Rendering and layout

**Theme resolution (Settled):** `-t` gives an ordered list; the first available theme wins. The special values `ask`, `default` and `none` may appear anywhere in the list. `-a` behaves as if `ask` were appended to the end. With no `-t` or `-a`, the config decides.

**Decided (OP-133):** when no entry of the list gives a theme, the run uses theme none, with a warning, as the built-in font is the font of last resort (OP-05). As the config's `default_theme`, `ask` and `none` mean what they mean in `-t`, and `default` means theme none, the built-in theme, as `default` in the config's font list means the built-in font (OP-53). `ask_for_theme: yes` acts as `-a` does, so with no terminal, `ask` is skipped with a warning (OP-42), and the run falls back to theme none. The special values are matched exactly, in lower case (OP-94), so `-t None` names a theme file.

**Theme `none` (Settled):** all text uses the default font, and Markdown syntax characters are still hidden.

**Default-font precedence (Settled):** `-f` overrides the theme's default font, which overrides the config's default font.

**Proposed pipeline:**

1. Load config, then resolve the theme and default font.
2. Parse the Markdown into blocks and inline runs.
3. Give each run a font and color from the theme.
4. Render each run's glyphs, applying the font's smushing rules.
5. Compose runs into rendered lines, aligning different fonts on their baselines.
6. Wrap to the target width.
7. Add color and write to the terminal and, with `-o`, to the file.

**Decided (OP-25):** fonts on one line always align on their baselines, with no smushing across a font change. Configurable alignment may come in a later version.

**Decided (OP-145) — spaces and font changes in a line:** a space is a character of its run, drawn in its run's font with that font's space glyph and smushed as figlet smushes it, so a line in one font is drawn exactly as figlet draws it. Characters of the same font in the same layout smush together even when their styles differ, since only their colors and attributes differ. A change of layout counts as a change of font: `Big:full` next to `Big` starts a new figure, set beside the one before without smushing.

**Decided (OP-20, OP-26) — vertical spacing:** gaps are counted in blank rendered lines.

| Between | Config default | Theme can override |
| --- | --- | --- |
| Lines separated by one newline | 1 | Yes |
| Lines separated by a blank line (more blank lines count the same) | 3 | Yes |
| Pieces of one wrapped line | 1 (proposed) | Yes |

Any style may also add `pad_above` and `pad_below` lines.

**Decided (OP-59):** the gap between two lines is the base gap, plus the previous style's padding below, plus the next style's padding above, floored at zero. Base gaps in the config and paddings may both be negative; `-9999` effectively guarantees no gap.

**Decided (OP-141) — which padding applies where:** a block takes the padding of its own style: `h1` to `h6`, `paragraph`, `list`, `code_block` or `hr`. The paddings of inline styles, such as `h1.bold` or `paragraph.code`, and of `list_marker` entries have no effect, since a line has one gap above it, not one per run. Padding comes before a block's first line and after its last. The lines inside a block and the pieces of a wrapped line take only the base gaps, and the lines of a rule's pattern follow one another with no gap. No gap comes before the first line of the output or after its last. An empty line, such as a blank line inside a code block, is as tall as the first font of its block's style: three rows in a three-row font, one row for `none`. A block that starts on its item's marker line, as in `- # Title`, takes the item's place in the gap above it: the gap is the item's, with `list`'s `pad_above`, and the heading's own `pad_below` follows it. Two input files are spaced as a blank line is (OP-35): the paragraph gap in effect, the theme's when it sets one, plus the paddings of the blocks on either side.

**Decided (OP-27):** horizontal alignment is set by the `align` directive, not by themes (see Directives).

**Decided (OP-142) — aligning lines:** each line is aligned within its own box, which runs from where the line starts, at its indentation or its item's content column, to the width, so an indented line that is centered stays right of its indentation. A list item's marker goes with its item's first line, as part of it. `justify` stretches each piece of a wrapped line except the last piece of each source line: since every newline starts a new line (OP-20), a line that ends at a newline ends as a forced line break does in typesetting, which is not stretched either. A piece of a single word is not stretched. The spare columns are shared equally among the word gaps of the piece, the first gaps from the left taking one more. In a FIGlet font they go in, row by row, between the last glyph of one word and the first of the next, and a gap that a glyph reaches across, through smushing, does not widen. A rule that `length` makes narrower than its box is aligned as text is, and `justify` draws it leading.

## Wrapping

`-w` selects how rendered lines that are wider than the target width are handled. Width is measured on rendered output, not source text. Settled modes:

| Value | Aliases | Behavior |
| --- | --- | --- |
| `word` | `words` | Break between words so each rendered line fits the width |
| `char` | `chars`, `character`, `characters` | Break between characters |
| `chop` | — | Truncate each rendered line at the width |
| `none` | — | No wrapping; the terminal may wrap and corrupt the art |

Settled combinations (comma-separated):

- `chop` with `word` or `char` truncates at the point where the wrap would otherwise occur.
- A positive integer combined with any mode except `none` replaces the terminal width.

**Decided (OP-28):** the config sets the default mode. The built-in default is `word` at the terminal width.

**Decided (OP-81):** a positive integer on its own, such as `-w 60` or `wrap: 60`, is valid. It sets the width, and the mode comes from the layer below: the config's mode for `-w`, and the built-in `word` for the config's `wrap`.

**Decided (OP-29):** an invalid combination produces a warning and is not applied; the configured default is used instead. Under `word`, a word wider than the line breaks between characters, with a hyphen at each break. Under `char`, no hyphen is added. If the width is narrower than a single character, that character is chopped.

**Decided (OP-30):** the config sets the width separately for terminal output (default: the terminal's width) and other output (default 128). If no width applies at all, the width is unlimited.

**Decided (OP-153) — a terminal that reports no width:** a terminal can report a width of 0, or none at all, as a serial line or a pseudo-terminal nobody has sized does. It then gives `width.terminal: auto` no width, so the width is unlimited, as when no width applies at all (OP-30). A user with such a terminal can set `width.terminal` or give `-w`.

**Decided (OP-143) — details of wrapping:**

- A tab inside a line advances to the next multiple of 4 characters, as a tab in a line's indentation does (OP-17); figlet prints one space.
- Spaces where a line wraps are dropped, and so are the spaces that end a line; spaces inside a piece stay. The spaces that start a line are its indentation (OP-17), or a code block's own spaces.
- Under `word`, a word wider than the line starts a line of its own, then breaks between characters (OP-29). Its hyphen is drawn in the style of the character before it, and is left out when not even one character fits with it; the piece then holds one character, chopped at the width.
- Under `chop` with `word` or `char`, only the first piece of each line is kept, and a word broken there takes no hyphen.
- A wide character cut in half at the width shows as a space.
- A line indented past the width starts one column before it, so that it still has a column to draw in.
- A rule with no `length` runs to the width (OP-19); when the width is unlimited, each string of its pattern is printed once.
- `-w` with modes and no width, such as `-w char`, replaces the config's wrap setting whole: the width is the output's, not one the config's `wrap` gives, as the config's `wrap` replaces the built-in one. Only a width alone keeps the mode of the layer below (OP-81).

## Color and output

**Settled:** output always goes to the terminal. With `-o <file>`, the same output is also written to that file.

**Proposed:** colors are ANSI escape sequences, and width measurement ignores them.

**Decided (OP-31):** the `-o` file is overwritten, never contains color codes, and receives the output of several input files as one continuous stream.

**Decided (OP-154) — an `-o` file that cannot be written:** the `-o` file is opened, and emptied, before anything is asked for or rendered. A file that cannot be opened is a runtime error, `marcii: cannot write <file>: <reason>`, and the run stops there with code 1, so the user hears at once that the copy cannot be made, before answering a prompt or typing in live mode. So is a regular file that is one of the input files, by any name, standard input included when `-` is an input: `marcii: cannot write <file>: it is also an input file`, and the file is left alone, so `marcii notes.md -o notes.md` cannot destroy `notes.md`. A write that fails later, such as on a full disk, is reported once in the same form: the file gets nothing more, the terminal output goes on to the end, and the run exits with code 1. A write error on standard output likewise leaves the `-o` file to be written to the end.

**Decided (OP-32):** color is on when output is a terminal and the `NO_COLOR` environment variable is unset or empty (OP-151), unless `TERM` names a terminal that shows no color (OP-152). `--color=auto|always|never` and the config's `color` key override this.

**Decided (OP-151):** `NO_COLOR` turns color off only when it is set and not empty, as no-color.org defines it, so `NO_COLOR=` leaves color on.

**Decided (OP-152):** a terminal whose `TERM` is unset, empty or `dumb` may show escape codes as text, so under `auto` it gets no color, as git and GNU grep assume. `--color=always` and `color: always` still color it, in 16 colors (OP-10).

**Decided (OP-150) — downgrading colors:** a color the terminal cannot show becomes the nearest one it can, by the squared distance between their red, green and blue values, the lower number winning a tie. The 16 named colors are taken to look as they do in xterm by default, and indexes 16 to 255 as xterm draws them: a 6×6×6 cube and a ramp of 24 grays. In 256 colors, a `#RRGGBB` color becomes one of indexes 16 to 255, never one of the first 16, whose looks each terminal sets for itself. In 16 colors, an index from 0 to 15 is the named color with that number. A named color is never changed: it stays the terminal's own at every depth. So `#ff8000` becomes index 208 (`#ff8700`) in 256 colors and `yellow` in 16, and `#202020` becomes index 234 and `black`.

**Decided (OP-155) — colored blanks:** in color, a blank that shows a color counts as a cell that shows (OP-144): a background colors it, and so do the attributes reverse and underline. A row in color ends at its last such cell, so a background fills each glyph's whole box to the end of every row, its blank rows included, as it does inside the row. Blanks that show no color are still left out, and plain text, the `-o` file and `--color=never` are unchanged.

## Command-line interface

All options below are Settled; `--version` was added in OP-38, and its output and use were decided in OP-68 and OP-69.

| Option | Argument | Behavior |
| --- | --- | --- |
| `-t`, `--theme` | theme list | Themes in fallback order; special values `ask`, `default`, `none` |
| `-f`, `--font` | font list | Default font in fallback order, each with an optional layout override (`Big:full`); special values `ask` and `default`; overrides theme and config |
| `-p`, `--path` | path list | Font search paths for this run, separated by `:` as in `PATH`; replaces the config list (OP-06, OP-35) |
| `-r`, `--render` | file list | Input files, rendered back to back. The flag itself is optional: bare arguments are input files |
| `-o`, `--out` | file | Also write the output to this file |
| `-a`, `--ask` | — | Same as `--theme ask`; with `-t`, acts as `ask` appended to its list |
| `-h`, `--help` | — | Print usage; no other arguments allowed |
| `-l`, `--list` | type list | `font`/`fonts`, `theme`/`themes`, `all`; may be combined only with --config, -p and -w (OP-65, OP-90, OP-97) |
| `-e`, `--example` | text (optional) | Render the given text instead of a file; with no text, enter live mode; not allowed with `-r` or bare input files (OP-96) |
| `-w`, `--wrap` | mode list | See Wrapping |
| `--config` | file | Use this config file for one run (OP-14) |
| `--color` | `auto`, `always`, `never` | Override color detection (OP-32) |
| `--version` | — | Print the version (OP-38, OP-68); no other arguments allowed (OP-69) |
| `--static` | — | On a terminal, skip the directives that piped output skips, such as pause; others, such as align, still apply (OP-64) |
| `--init` | — | Create the marcii folder, default config and subfolders at the default location (OP-66); no other arguments allowed (OP-97) |

Rules:

- **Settled, OP-69:** an input file is required unless --init or `-h`, `-l`, `-e` or `--version` is used.
- **Settled, OP-34:** every list argument is comma-separated with no spaces, and duplicates are ignored.
- **Decided (OP-93):** "no spaces" means that commas alone separate the entries of a list. A space is part of an entry, as typed: `-f "Slant Relief"` names that font, and `-t "a, b"` names `a` and ` b`.
- **Decided (OP-92):** an empty name is ill-formed: an empty entry in a list (`-t a,,b`, `-t dark,`, `-p a::b`, `--theme=`), a `-f` entry with a layout but no name (`-f :full`), an empty `-o` or `--config` file name, and an empty bare argument. An empty `-p` entry does not mean the current directory, as it does in `PATH`; that is written `.`. `-e ""` is valid: it is text, not a name.
- **Decided (OP-35):** bare, space-separated arguments, such as the ones a shell wildcard produces, are always input files. `-p` separates paths with `:`, the Unix convention for search paths; every other list uses commas.
- **Decided (OP-95):** the input files form one list: the bare arguments and `-r`'s entries, in command-line order. A file named again is dropped and keeps its first place, so `marcii title.md *.md` renders `title.md` first, and once. Names are compared as typed, so `a.md` and `./a.md` are two files.
- **Settled:** with both `-t ask` and `-f ask`, the theme prompt comes first.
- **Decided (OP-37):** short flags may be grouped (`-al`). A value follows its flag after whitespace or `=`: `--theme x`, `--theme=x`, `-t x` and `-t=x` are valid; `-tx` is not.
- **Decided (OP-91):** `--` ends the options: every later argument is an input file, even one that begins with `-`, as in `marcii -- -notes.md`. `-h` and `--version` still stand alone, so `marcii -h --` is ill-formed.
- **Decided (OP-33, OP-60):** after whitespace, the next argument is `-e`'s text only if it does not begin with `-`. Joined by `=` (`-e=-hello`, `--example=-hello`), any text is accepted. Otherwise `-e` has no text and starts live mode.
- **Decided (OP-36, OP-61):** an ill-formed argument list, including any option given twice, prints the help message and exits with an error.
- **Decided (OP-94):** a value outside an option's fixed set is ill-formed: `--color` other than `auto`, `always` or `never`; a `-l` type other than `font`, `fonts`, `theme`, `themes` or `all`; and a `-f` layout other than `full`, `kern`, `smush` or `default`, including an empty one (`Big:`) and one that follows a second colon. Values are matched exactly, in lowercase. `-w` is the exception: an invalid combination is a warning (OP-29).
- **Decided (OP-39):** `-l` prints three columns: a number starting at 1, the name, and the description (from the theme file), chopped at the width rendering would take, such as the terminal width or the `-w` width (OP-163). It is never paged. Fonts have no description column unless the font format has an equivalent. **Decided (OP-77):** FIGfont and TOIlet files carry comment lines after their header, and a font's description is the first of them that has a letter or digit in it, in any script, without the whitespace around it. A blank line or a row of `=` is passed over, and a font with no such line has no description.
- **Decided (OP-162) — the lines `-l` prints:** each line holds the number, right-aligned to the widest number, then two spaces, the name, padded to the widest name, two spaces and the description. A line without a description ends after its name, and no line ends with blanks, even where the chop leaves one, as no rendered row does. `-l all` and `-l fonts,themes` print the fonts, a blank line, then the themes, under the headings `Fonts:` and `Themes:`; a single list has no heading, so a script can read its lines. Each character that cannot be shown, such as a newline, a tab or ESC, and each byte that is not UTF-8, shows as a space, so an entry stays on one line and cannot change the terminal's state. A font or theme that cannot be read, or is invalid, is still listed, without a description, with the warning that reading it gives (OP-75, OP-130), and a font's warnings for a name in both formats or a clash of case are given too (OP-02, OP-121). So `-l` shows what is wrong, and its numbers stay those the prompts give (OP-42).
- **Decided (OP-163) — the width `-l` is chopped at:** the width rendering would take (OP-30, § Wrapping): `-w`'s width, else the config's `wrap` width, else `width.terminal` when output is a terminal, `auto` being the terminal's own width, and `width.other` otherwise. With no width, nothing is chopped; otherwise a line too wide is chopped whatever the wrapping mode, `none` included. A user who wants `-l`'s lines whole in a pipe sets `width.other: none`.
- **Decided (OP-64, OP-65):** `--static` applies the not-a-terminal rules while on a terminal: directives that are skipped for piped output, such as `pause`, are skipped, while others, such as `align`, still apply. It has no short flag. `-l` may be combined with `--config` and `-p`, since they change what it lists, and with `-w`, which sets the width it is chopped at (OP-39, OP-90).
- **Decided (OP-68):** `--version` prints one line on stdout, `marcii` followed by the version number, such as `marcii 0.1.0`, and exits with code 0. The number follows Semantic Versioning: `0.x` while v1 is being built, then `1.0.0` at its release.
- **Decided (OP-69):** `--version` stands alone, like `-h`: given with any other argument, the argument list is ill-formed (OP-36).
- **Decided (OP-97):** `--init` stands alone too: given with any other argument, `--config` and `-l` included, the argument list is ill-formed (OP-36).

**Decided (OP-90) — primary options:** every run has one primary option, which says what it does, and each primary option has its own list of the options it may be paired with. Bare input files are an implied `-r` (OP-96). So `-l` and `-w` may appear together, as may `-r` and `-w`, but `-l` and `-r` may not. Any other pairing, two primary options included, makes the argument list ill-formed (OP-36).

| Primary option | The run | May be paired with |
| --- | --- | --- |
| `-r`, or bare input files | Renders the files | `-t`, `-a`, `-f`, `-p`, `-o`, `-w`, `--config`, `--color`, `--static` |
| `-e` | Renders its text, or starts live mode | The same options as `-r` |
| `-l` | Lists fonts, themes or both | `--config`, `-p`, `-w` (OP-65) |
| `--init` | Creates the config folder and its files (OP-66) | Nothing (OP-97) |
| `-h` | Prints the help | Nothing (Settled) |
| `--version` | Prints the version | Nothing (OP-69) |

**Decided (OP-35):** consecutive input files have no visible separator. A file boundary is spaced like a blank line, using the `paragraph` gap in effect, the theme's when it sets one (OP-141); an author who wants more can end a file with a rule or a `pause`.

## Interactive behavior

**Prompts (Settled):** a theme or font prompt prints a numbered list of options and reads a number. The numbers match those printed by `-l`.

**Decided (OP-50) — long lists:** a list of fonts or themes shows at most a configured number of entries (default 32 each), then ends with a "show more" option that extends the list.

**Pause (Settled):** see Directives.

**Decided (OP-40) — live mode:** `-e` with no text lets the user type. Ctrl+D renders the batch typed since the last render; Ctrl+C exits.

**Decided (OP-41):** live mode uses the terminal's own line editing, so Backspace works within a line. Ctrl+D on an empty line submits; on a non-empty line it must be pressed twice. Typed text stays on screen above its rendering. With `-o`, only rendered output goes to the file.

**Decided (OP-165) — live mode's details:** live mode reads `/dev/tty`, through the Terminal module, as the prompts do (OP-42). With no terminal at all, it cannot start: that is a runtime error, `marcii: cannot start live mode without a terminal`, with exit code 1. Each batch is an input of its own (§ Architecture), spaced as input files are (OP-35, OP-141): it starts with the config's default alignment (OP-63), and a `paragraph` gap separates it from the batch before, on the terminal and in the `-o` file alike; on the terminal, the typed text stands above the gap. When a batch does not end with a newline, live mode writes one to the terminal before rendering, so the rendering starts on a line of its own below the text. Ctrl+C while the user types leaves live mode and drops the text typed since the last render; the run then ends as a success, with code 0 unless an error came earlier (OP-74). Ctrl+C while a batch renders or is paused ends the run at once with code 130.

**Decided (OP-42):** the theme prompt comes before the font prompt, and invalid input repeats the prompt, asking its question again (OP-160). Entries are sorted by name, case-insensitively, and `-l` uses the same numbering. Prompts read from the terminal device (`/dev/tty`), so they still work when stdin is piped. With no terminal at all (a cron job or CI), `ask` is skipped with a warning, like an unavailable theme.

**Decided (OP-55) — show more:** applies only to prompts. Pressing Enter with no input shows the next page, the same size as the first.

**Decided (OP-160) — what a prompt shows:** a prompt writes to `/dev/tty`, the terminal its answer is read from (OP-42), which keeps it out of piped output and redirected warnings. It shows a heading, `Themes:` or `Fonts:`; one page of entries, in `-l`'s columns (OP-162), chopped at the terminal's width; while entries remain, the line `Press Enter to show more.`; then a question that names the range of numbers, such as `Theme number (1-40): ` or `Font number (1-148): `. The number of any entry is an answer, whether its page has been shown or not, so a number known from `-l` can be typed at once. It is written in decimal digits, and spaces or tabs around it are allowed. Any other input, Enter after the last page included, asks the question again, under the list already on screen, so a long list does not scroll away at each typo.

**Decided (OP-161) — a prompt that gives no answer:** with nothing to choose, as with no theme files, no prompt is shown: `ask` is skipped with the warning `there is no theme to ask for; skipping ask`, and the next entry of its list is tried, as with no terminal (OP-42). Ctrl+D on an empty answer ends the prompt: `ask` is skipped with the warning `no theme was chosen; skipping ask`, and the next entry is tried. A font prompt's warnings say `font`. Text typed before Ctrl+D counts as the answer, as it would with Enter: as in live mode, the terminal takes Ctrl+D twice to end a line that holds text (OP-41), and the prompt then ends the line itself. Ctrl+C at a prompt ends the run at once with code 130 (OP-74). After Ctrl+D or Ctrl+C, the prompt ends its line on the terminal, so a warning or the shell's prompt does not follow the question on its line.

## Errors and exit codes

**Decided (OP-43):** marcii follows standard conventions. Diagnostics go to stderr, so they never mix with rendered output, and a failed fallback (such as a listed font that is missing) is a warning, not an error.

**Decided (OP-73) — message form:** a warning reads `marcii: warning: <text>` and an error `marcii: <text>`, the form of the GNU Coding Standards. The name is always `marcii`, not the path marcii was started by. Each message is one line, and stdout is flushed before it, so on a terminal a message appears after the output printed before it.

**Proposed exit codes:**

| Code | Meaning |
| --- | --- |
| 0 | Success, including leaving live mode with Ctrl+C while typing (OP-165) |
| 1 | Runtime error, such as an unreadable input file |
| 2 | Usage error; the help message is printed |
| 130 | Interrupted by Ctrl+C while rendering, paused or at a prompt (OP-161) |

**Decided (OP-74):** Ctrl+C ends the run at once with code 130, even after an earlier error. Otherwise the run exits with the code of its first error, or 0 (§ Architecture, run sequence, step 8).

**Decided (OP-146):** an input file that cannot be read is a runtime error, reported as `marcii: <file>: <reason>`, and the files after it are still rendered, as `cat` does. The run then exits with code 1 (OP-74).

**Decided (OP-12):** there is no `--quiet` option. Warnings go to stderr, and users silence them by redirecting it (`2>/dev/null`).

## Architecture

**Decided (OP-67):** marcii is one C program built as a pipeline. Setup runs once: it parses the command line, loads the config, resolves the theme and indexes the fonts. Then each input is processed one block at a time — parse, style, render, lay out, output — so output appears as soon as it is ready and a `pause` can stop rendering partway through a file.

### Modules

| Module | Files | Owns | Takes → gives |
| --- | --- | --- | --- |
| CLI | `args.c` | Option syntax and every CLI rule (OP-33 to OP-37, OP-60, OP-61, OP-65, OP-66, OP-69, OP-90 to OP-97) | `argv` → Options |
| Config | `config.c`, `defaults.c`, `yamltree.c` | Finding the config (OP-14, OP-82, OP-83), built-in defaults (OP-85), `--init` (OP-84), overlaying `config.yaml` (OP-80) | Options → Config |
| Fonts | `fontdb.c`, `figfont.c`, `smush.c` | Search paths and naming (OP-120 to OP-122), `.flf`/`.tlf` parsing (OP-01, OP-75, OP-76), the embedded Standard font, layout modes and smushing rules (OP-110 to OP-113) | Config, `-p` → font index |
| Theme | `theme.c` | Theme search and naming (OP-132), fallbacks and `ask`/`default`/`none` (OP-133), validation (OP-130, OP-131), the style table | Options, Config → Theme |
| Parse | `markdown.c` | The Markdown subset (OP-101 to OP-103), escapes (OP-100), emphasis, literal passthrough of anything unrecognized (OP-105), directives (OP-104, OP-106) | UTF-8 text → one block at a time |
| Style | `style.c` | Style-key lookup (`h1.bold`, else `h1`, else the default style: OP-134), font chains with `default` resolved one layer down (OP-135, OP-136), layouts | Block, Theme → styled runs |
| Render | `render.c` | The missing-glyph order (OP-03, OP-123, OP-124); drawing each word as a tile | Styled runs, fonts → tiles |
| Layout | `layout.c` | Baselines, wrapping, indentation, list markers and numbering, rules, alignment, vertical gaps | Tiles → rows |
| Output | `output.c` | Terminal and `-o` sinks, color downgrade, the pause prompt and its erasure, `--static` | Rows and events → bytes |
| Terminal | `term.c`, `prompt.c` | TTY detection, width, color capability, keys from `/dev/tty`, numbered prompts and show more | Used by Theme, Output, Live |
| Live mode | `live.c` | Reading text until Ctrl+D; each batch becomes a new input | Keystrokes → text |
| Support | `diag.c`, `arena.c`, `utf8.c` | Warnings (each printed once), errors and exit codes (OP-43, OP-73, OP-74); per-input memory; UTF-8 decoding and display width (OP-22, OP-71, OP-72) | Used by every module |

### Run sequence

1. Parse the arguments. Any error prints the help message and exits with code 2.
2. If `--init` is given, create the config folder and files.
3. Load the config: built-in defaults, overlaid by `config.yaml` when one is found.
4. If `-h`, `--version` or `-l` is given, print and exit. After `--init`, exit (OP-97).
5. Index the font search paths. Only names are read here; a font is parsed the first time it is used, then cached for the run.
6. Resolve the theme (prompting for `ask`), then the default font (prompting for `-f ask`).
7. For each input: reset alignment to the config default, read and decode it, then parse, style, render, lay out and output it one block at a time. Consecutive inputs are separated by the `paragraph` gap.
8. Exit with 0, or with the code of the first error. Ctrl+C while rendering, paused or at a prompt ends the run at once with 130 (OP-74, OP-161).

### Design rules

- **Rendering never knows about terminals.** Layout produces rows of cells, each a character plus a style index. Only Output turns rows into ANSI codes or plain text, so the same rows feed the terminal, the `-o` file and the golden tests.
- **Streaming, block by block.** The parser yields one block at a time, and layout holds only the current block's rows. Memory for an input comes from one arena that is freed when the input ends.
- **One path for diagnostics.** Every warning and error goes through `diag.c`, which prints each distinct warning once and records the exit code.

![marcii architecture: 6 pipeline stages, 5 setup modules](docs/architecture.png)

Setup resolves the inputs, config, theme and fonts once; the theme feeds Style, the fonts feed Render, and the terminal module serves Output's pauses.

### Source layout

```
marcii/
├── Makefile                 make, make test, make install PREFIX=…
├── LICENSE                  MIT
├── THIRD_PARTY_NOTICES      FIGlet (BSD-3-Clause), libyaml (MIT)
├── src/                     one .c and .h per module above, plus main.c
├── data/standard.flf        FIGlet's Standard font, embedded at build time
├── tools/embed.c            build-time helper: file → C byte array
├── vendor/libyaml/          vendored YAML parser
└── tests/
    ├── golden/              input .md, theme, width, expected output
    ├── parser/              cases taken from the CommonMark spec suite
    └── run.sh               renders each case and diffs the result
```

### Key data structures

| Structure | Holds |
| --- | --- |
| Options | Every parsed option, with lists already split and deduplicated |
| Config | Every config key, built-in defaults filled in |
| Font | Name, height, baseline, hardblank, layout rules, print direction (OP-110), glyphs by code point, description |
| FontRef | A font plus its layout override; a font chain is a list of these |
| Style | Font chain, foreground, background, attributes, `pad_above`, `pad_below` |
| Theme | Description, styles by key (`h1`, `h1.bold`), list-marker levels, rule pattern, spacing |
| Block | Type (heading 1–6, paragraph, list item, code block, rule, directive), indent level, list depth and number, and its lines of runs, each line with its own indent level (OP-102) |
| Run | UTF-8 text plus its inline kind: plain, italic, bold, bold-italic or code |
| Tile | One rendered word: width, height, baseline and a grid of cells |
| Cell | One output character plus a style index for its color |
| Row | One line of output cells; events such as a pause and its prompt travel between rows |

## Implementation

**Settled:** marcii is written in C.

**Decided (OP-44) — tools and libraries:** each choice below was preferred over the alternatives listed, for the reason given.

| Need | Choice | Alternatives considered | Why this choice |
| --- | --- | --- | --- |
| Markdown parsing | Hand-written parser (`markdown.c`, about 600–900 lines), with CommonMark's delimiter-run algorithm ported for `*` emphasis | md4c (MIT); cmark and cmark-gfm (BSD-2) | These parse all of CommonMark and discard the source characters of links, images, entities and HTML, which OP-16 says must print as typed. They also conflict with marcii's own rules: every newline breaks a line, there are no indented code blocks, and `---` is always a rule |
| Option parsing | Hand-written, table-driven (`args.c`, about 300 lines) | `getopt_long`; glibc `argp`; small third-party parsers | `getopt_long` accepts `-tx` (OP-37), returns `=x` for `-t=x`, cannot express the `-e` rules (OP-33, OP-60), does not detect repeated options (OP-61), and reorders arguments differently on Linux and macOS. `argp` exists only in glibc |
| YAML | libyaml (MIT), vendored, with a tree builder of about 200 lines (`yamltree.c`) | libcyaml (ISC); libfyaml (MIT); a hand-written YAML subset | libcyaml's fixed schemas handle open-ended keys like `h1.bold`, and font entries that are either a string or a map, poorly. libfyaml is larger and harder to build on macOS. A subset parser would reject valid YAML in confusing ways. Vendoring gives one self-contained binary; the cost is applying security fixes by hand |
| Terminal | `termios` on `/dev/tty`, `ioctl(TIOCGWINSZ)`, `isatty`, raw ANSI escape codes | ncurses; terminfo; readline; linenoise | ncurses takes over the whole screen, but marcii streams output that must also work through pipes and into files. Live mode uses the terminal's own line editing (OP-41), so no readline is needed. terminfo cannot report 24-bit color; the `COLORTERM` and `TERM` checks are the de facto standard (OP-10) |
| Smushing | Written fresh (`smush.c`), using FIGlet's source as a reference and its output as the test oracle | Copying `figlet.c` (BSD-3); TOIlet's renderer | `figlet.c` is one program built on global state that renders one font per line; it would need restructuring for per-font layouts (OP-04) and mixed-font lines (OP-25). TOIlet depends on libcaca |
| Built-in data | Config defaults written as C in `defaults.c`; the Standard font turned into a byte array at build time by `tools/embed.c` | C23 `#embed`; `xxd -i`; `ld -r -b binary`; installing data to `/usr/share` | `#embed` is not yet widely supported, `xxd` needs vim's tools, and the linker trick differs on macOS. Installed data files would break the rule that the binary alone is enough (OP-05, OP-06, OP-13) |
| Language | C11 with POSIX.1-2008, plus XSI `wcwidth` for display width | C99; C23 | C11 is fully supported by GCC, Clang and Apple Clang; C23 support is still patchy. POSIX.1-2008 provides `getline`, `glob`, `termios`, `isatty` and `strdup` |
| Platforms | Linux and macOS for v1; the BSDs will likely work; Windows only through WSL | Native Windows | Windows has no `termios`, `/dev/tty` or `ioctl`, so pauses, prompts and width detection would need a separate console layer. That is a real port, left for later |
| Build | Plain POSIX Makefile: `make`, `make test`, `make install PREFIX=…` | CMake; Meson; Autotools | Nothing extra to install on Linux or macOS for about 20 source files. CMake becomes worthwhile if a Windows port happens |
| Testing | Golden-file tests plus parser tests (`tests/`) | Unit tests only | Golden files catch layout regressions: each test renders a Markdown file with a fixed theme, a fixed width and `--color=never`, and compares the result with saved output. Parser tests use the relevant cases from the CommonMark spec's suite |

**Decided (OP-70) — sanitizers:** the tests run against a debug build with AddressSanitizer and UndefinedBehaviorSanitizer. GCC on macOS has no working AddressSanitizer: on Apple Silicon, Homebrew's GCC 13 and 14 ship none, and GCC 15's hangs at start-up. So CI tests GCC on macOS with UndefinedBehaviorSanitizer only, and every platform still runs AddressSanitizer through Clang.

**Decided (OP-71) — display width:** `wcwidth` measures in the character set of the `LC_CTYPE` locale, and under the C locale, which programs get under `env -i` and in many cron jobs, glibc's rejects every non-ASCII character. So marcii sets `LC_CTYPE`, and only `LC_CTYPE`, to a UTF-8 locale: the user's own when it uses UTF-8, otherwise the first of `C.UTF-8`, `C.utf8`, `en_US.UTF-8` and `UTF-8` that exists. With no UTF-8 locale at all, a printable non-ASCII character counts as one column, and marcii warns once. glibc's and macOS's tables still differ for some characters, such as newer emoji, so golden tests use characters on which both agree.

## Licensing

Markdown is a syntax and carries no licensing constraint; only the parser library's license applies.

Fonts are the only real concern:

- FIGlet and the fonts distributed with it are under the New BSD (3-clause) license, so they can be bundled with the license text included ([Debian copyright file](https://sources.debian.org/src/figlet/2.2.5-3/debian/copyright)).
- Contributed fonts found online have mixed or unstated licenses; some, for example, are under the SIL Open Font License.
- **Decided (OP-05, OP-45):** marcii embeds the BSD-licensed Standard font as its last resort and bundles no other fonts. Users add fonts to their own font folders, so marcii never redistributes them.

**Decided (OP-45):** marcii is released under the MIT license. A third-party notices file carries FIGlet's BSD-3-Clause notice (for the built-in Standard font) and libyaml's MIT notice. The README points users to FIGlet's font collection.

## Open points register

New points are added at the end as they come up. "Leaning" means a direction is favored but not agreed.

| ID | Area | Question | Status |
| --- | --- | --- | --- |
| OP-01 | Fonts | Supported formats: `.flf` only, or also TOIlet `.tlf` and zipped fonts? | Decided |
| OP-02 | Fonts | File name to font name: strip extension? case-sensitive? same name in two formats? | Decided |
| OP-03 | Fonts | Missing glyph: try next font, print blank, or print the raw character? | Decided |
| OP-04 | Fonts | Can theme or config override the font's smushing rules? | Decided |
| OP-05 | Fonts | Last-resort font when nothing loads: built into the binary, or an error? | Decided |
| OP-06 | Fonts | Extra font search paths, such as `/usr/share/figlet`? | Decided |
| OP-07 | Themes | Theme file format and extension | Decided |
| OP-08 | Themes | Complete list of themeable elements and key names | Decided |
| OP-09 | Themes | Nested styles: bold inside a heading, bold plus italic | Decided |
| OP-10 | Themes | Color model: 16 named colors, 256, 24-bit; background; attributes | Decided |
| OP-11 | Themes | Can a theme extend another? | Decided |
| OP-12 | Themes | Named theme missing or invalid | Decided |
| OP-13 | Config | Config keys, types, defaults; missing or malformed file | Decided |
| OP-14 | Config | Honor `$XDG_CONFIG_HOME`? Allow `--config`? | Decided |
| OP-15 | Markdown | Parsing h7–h9, which CommonMark does not define | Decided |
| OP-16 | Markdown | Unsupported syntax (links, images, tables, quotes, `_italic_`, HTML): strip, show, or error? | Decided |
| OP-17 | Markdown | What indentation means, given CommonMark's 4-space code blocks | Decided |
| OP-18 | Markdown | Code: drawn in a font or printed raw; language tags | Decided |
| OP-19 | Markdown | Horizontal rule appearance | Decided |
| OP-20 | Markdown | Soft line breaks, hard breaks, blank lines | Decided |
| OP-21 | Markdown | Lists: nesting, numbering, marker per level | Decided |
| OP-22 | Markdown | Input encoding; reading from stdin with `-` | Decided |
| OP-23 | Directives | Directive grammar and unknown directives | Decided |
| OP-24 | Directives | Pause prompt; pause when not a terminal or with `-o` | Decided |
| OP-25 | Rendering | Several fonts on one line: baseline, cross-font smushing | Decided |
| OP-26 | Rendering | Vertical spacing between blocks and wrapped lines | Decided |
| OP-27 | Rendering | Horizontal alignment per element | Decided |
| OP-28 | Wrapping | Default wrap mode; settable in config? | Decided |
| OP-29 | Wrapping | Overlong words; invalid mode combinations | Decided |
| OP-30 | Wrapping | Width when output is not a terminal | Decided |
| OP-31 | Output | `-o` file: colors, overwrite or append, multiple inputs | Decided |
| OP-32 | Output | Turning color off: `NO_COLOR`, non-terminal, `--color` | Decided |
| OP-33 | CLI | How `-e` tells its text from the next option | Decided |
| OP-34 | CLI | List arguments containing spaces | Decided |
| OP-35 | CLI | Separator between consecutive input files | Decided |
| OP-36 | CLI | Invalid combinations and repeated options | Decided |
| OP-37 | CLI | Syntax forms: `--theme=x`, `-tx`, grouped flags | Decided |
| OP-38 | CLI | Extra options: `--version`, `--config`, `--color` | Decided |
| OP-39 | CLI | Exact `-l` output | Decided |
| OP-40 | Interactive | Live-mode submit key | Decided |
| OP-41 | Interactive | Live-mode editing, echo, and `-o` | Decided |
| OP-42 | Interactive | Prompt order, invalid input, non-terminal stdin | Decided |
| OP-43 | Errors | Exit codes and warning policy | Decided |
| OP-44 | Build | Vendored or system libraries; build system; platforms; C standard | Decided |
| OP-45 | Licensing | marcii's license; which fonts to bundle | Decided |
| OP-46 | Fonts | Layout override syntax and value names, in themes and in -f | Decided |
| OP-47 | Fonts | Override on the config default font; which override applies to the implicit default-font fallback | Decided |
| OP-48 | Fonts | Layout value names (proposed: full, kern, smush, font) | Decided |
| OP-49 | Fonts | Does a lower layer's layout apply to a different font chosen higher up? Meaning of default inside -f and the theme default list | Decided |
| OP-50 | Fonts | Search paths: order, same font name in two paths, \~ and $VAR expansion, missing folders | Decided |
| OP-51 | Markdown | Fenced code blocks: still parsed (styled as code) or dropped from v1? | Decided |
| OP-52 | Themes | Theme key names and structure | Decided |
| OP-53 | Fonts | Meaning of default inside the config's own default list | Decided |
| OP-54 | Fonts | Search paths: \~ and $VAR expansion, relative paths, folders that do not exist | Decided |
| OP-55 | Interactive | "Show more": applies to -l or only prompts; how it is chosen; how many entries each step adds | Decided |
| OP-56 | Markdown | List markers: which character draws the "dot"; how + renders; whether ordered lists keep the source's start number | Decided |
| OP-57 | Themes | Names for new theme keys: description, pad\_above/pad\_below, background and attributes, rule pattern/length/repeat, spacing | Decided |
| OP-58 | Themes | Nested styles beyond two levels (h1.bold.italic) and inside list text | Decided |
| OP-59 | Rendering | How style padding combines with the base gap | Decided |
| OP-60 | CLI | Can -e=... give text that begins with -? | Decided |
| OP-61 | CLI | Repeated options (-t a -t b): ill-formed or merged? | Decided |
| OP-62 | Markdown | Backslash escapes for syntax characters | Decided |
| OP-63 | Directives | Inline pause; alignment when width is unlimited; does alignment reset per input file? | Decided |
| OP-64 | CLI | Option applying not-a-terminal directive rules on a terminal: name and short flag | Decided |
| OP-65 | CLI | May -l be combined with --config and -p? | Decided |
| OP-66 | Config | Create-config question: behavior with no terminal; how a user stops it recurring after answering no | Decided |
| OP-67 | Architecture | Approve the module split, run sequence, design rules, source layout and data structures | Decided |
| OP-68 | CLI | The version number and the text `--version` prints | Decided |
| OP-69 | CLI | May `--version` be combined with other arguments? Does it need an input file? | Decided |
| OP-70 | Build | AddressSanitizer with GCC on macOS, where it does not work | Decided |
| OP-71 | Rendering | The locale display widths are measured in, when the user's is not UTF-8 or there is none | Decided |
| OP-72 | Markdown | How many gaps a run of invalid UTF-8 bytes makes | Decided |
| OP-73 | Errors | The form of warnings and errors | Decided |
| OP-74 | Errors | The exit code when Ctrl+C follows an error | Decided |
| OP-75 | Fonts | What a malformed font does: which defects refuse it, which load with a warning, which load silently | Decided |
| OP-76 | Fonts | How a byte outside UTF-8 in a font file is read | Decided |
| OP-77 | CLI | A font's description when its first comment line is blank or decoration | Decided |
| OP-80 | Config | Unknown keys and invalid values in a config file that parses; the values each key accepts | Decided |
| OP-81 | Wrapping | A wrap setting that gives only a width | Decided |
| OP-82 | Config | An empty or relative `XDG_CONFIG_HOME`, and no `HOME` | Decided |
| OP-83 | Config | A `--config` file that does not exist | Decided |
| OP-84 | Config | What `--init` prints, where, and how it fails | Decided |
| OP-85 | Config | The default font and theme paths, and the review notes in the example config | Decided |
| OP-86 | Fonts | A built-in search folder that does not exist yet | Decided |
| OP-90 | CLI | May `-w` be combined with `-l`, given OP-39's "`-w` width"? How to state which options go together | Decided |
| OP-91 | CLI | Does `--` end the options? | Decided |
| OP-92 | CLI | Empty names: list entries, file names, bare arguments | Decided |
| OP-93 | CLI | Spaces inside a list entry, given OP-34's "no spaces" | Decided |
| OP-94 | CLI | Values outside an option's fixed set: `--color`, `-l`, `-f` layouts | Decided |
| OP-95 | CLI | An input file named twice | Decided |
| OP-96 | CLI | May `-e` be combined with bare input files? | Decided |
| OP-97 | CLI | Which options `--init` may be combined with | Decided |
| OP-100 | Markdown | Which characters a backslash escapes | Decided |
| OP-101 | Markdown | Which lines make a rule or a code fence | Decided |
| OP-102 | Markdown | How each line's indent level is counted, inside list items too | Decided |
| OP-103 | Markdown | Whether 4 or more columns of indentation stop a block from starting | Decided |
| OP-104 | Directives | What `align` does with a missing, unknown or extra word | Decided |
| OP-105 | Markdown | Whether marcii's syntax works inside syntax it does not support | Decided |
| OP-106 | Directives | Whether a directive on a line of its own ends a paragraph or a list | Decided |
| OP-110 | Fonts | Whether a right-to-left font (Print_Direction 1) draws from right to left | Decided |
| OP-111 | Fonts | How wide a character is when its rows differ in width | Decided |
| OP-112 | Fonts | How Old_Layout is read in a font without Full_Layout, where the FIGfont standard and FIGlet disagree | Decided |
| OP-113 | Fonts | Whether the smushing rules match a sub-character beyond ASCII by its low byte, as FIGlet does | Decided |
| OP-120 | Fonts | Which font the name Standard finds when a search folder holds a Standard font file | Decided |
| OP-121 | Fonts | Font file names: the extension's case, case beyond ASCII, names that differ only in case, colons, and when the two-formats warning is printed | Decided |
| OP-122 | Fonts | Search path expansion: `~user`, variables that are not set, variable names, entries that expand to nothing | Decided |
| OP-123 | Fonts | Whether an empty FIGcharacter, or FIGcharacter 0, plays a part in the missing-glyph order | Decided |
| OP-124 | Fonts | How wide a missing character's gap is, and how often its warning is printed | Decided |
| OP-130 | Themes | What makes a theme invalid, and what a mistake in a theme that parses does | Decided |
| OP-131 | Themes | The values each theme key accepts | Decided |
| OP-132 | Themes | Theme file names: the extension's case, case beyond ASCII, names that differ only in case, colons | Decided |
| OP-133 | Themes | When no theme can be used; `default`, `ask` and `none` as `default_theme`; `ask_for_theme` with no terminal | Decided |
| OP-134 | Themes | Which style text takes when the theme does not define its key `a.b`, or `a` either | Decided |
| OP-135 | Fonts | Where `none` and `ask` may appear in font lists, and how the special names match | Decided |
| OP-136 | Fonts | Whether each default-font list ends in `default`, and when OP-05's warning is printed | Decided |
| OP-137 | Themes | Whether a paragraph inside a list item is list text | Decided |
| OP-138 | Themes | What styles normal text, and what the top-level keys `italic`, `bold`, `bold_italic` and `code` mean | Decided |
| OP-139 | Terms | What each Markdown element is called, and what `default` means where it appears | Decided |
| OP-140 | Markdown | Where a list item's marker and text are drawn, and what is drawn when no marker string can be | Decided |
| OP-141 | Rendering | Which style's padding a block takes, how tall an empty line is, and the gap between two input files | Decided |
| OP-142 | Rendering | The box a line is aligned in, where a list marker goes, and which lines `justify` stretches | Decided |
| OP-143 | Wrapping | Tabs inside a line, spaces at a wrap, a hyphen that does not fit, `chop` with `word` or `char`, wide characters, and `-w` with no width | Decided |
| OP-144 | Output | Characters that `none` prints as themselves: control characters, characters of no width, and the blanks that end a row | Decided |
| OP-145 | Rendering | How a space is drawn, and whether a change of style or of layout is a change of font | Decided |
| OP-146 | Errors | Whether the files after an input file that cannot be read are still rendered | Decided |
| OP-150 | Output | How a color the terminal cannot show is downgraded, and what the 16 named colors are taken to look like | Decided |
| OP-151 | Output | Whether `NO_COLOR` set to the empty string turns color off | Decided |
| OP-152 | Output | Color under `auto` when `TERM` is unset or `dumb` | Decided |
| OP-153 | Wrapping | The width of a terminal that reports none | Decided |
| OP-154 | Output | An `-o` file that cannot be opened or written, or that is an input file | Decided |
| OP-155 | Output | Whether blanks that show a color end a row in color | Decided |
| OP-160 | Interactive | Where a prompt is written, what it shows, and which answers it takes | Decided |
| OP-161 | Interactive | A prompt with nothing to choose, ended by Ctrl+D, or stopped by Ctrl+C | Decided |
| OP-162 | CLI | How `-l` lines up its columns and headings, shows odd characters, and lists a file it cannot read | Decided |
| OP-163 | CLI | The width `-l` is chopped at | Decided |
| OP-164 | Directives | How the pause prompt is drawn and erased, which keys end a pause, and a pause with no `/dev/tty` | Decided |
| OP-165 | Interactive | Where live mode reads from, how batches are spaced, and the exit code of Ctrl+C | Decided |

## Decision log

Each decision gets one row, newest first.

| Date | ID | Decision |
| --- | --- | --- |
| 2026-12-12 | OP-165 | Live mode reads `/dev/tty`, and with no terminal is an error, exit code 1; batches are spaced as input files are; a batch that does not end with a newline gets one before its rendering; Ctrl+C while typing leaves live mode as a success, and while rendering or paused exits with 130 |
| 2026-12-12 | OP-164 | The pause prompt starts on the line after the output, drawn as `none` draws text and never wrapped; Enter or Space ends the pause, other keys are ignored, and keys typed ahead count; it is erased by going back to its first row and clearing to the end of the screen, on every terminal; Ctrl+C erases it, then exits with 130; with no `/dev/tty`, pauses are skipped with a warning |
| 2026-12-12 | OP-163 | `-l` is chopped at the width rendering would take, from `-w`, the config's `wrap` or its `width` keys; with no width, nothing is chopped |
| 2026-12-12 | OP-162 | `-l` lines up its columns with two spaces between them and no blanks at a line's end; with both lists, fonts then themes, under headings; a character that cannot be shown is a space; a file that cannot be read is listed without a description, with its warning |
| 2026-12-12 | OP-161 | With nothing to choose, or Ctrl+D on an empty answer, `ask` is skipped with a warning and the next entry is tried; Ctrl+C at a prompt exits with 130 |
| 2026-12-12 | OP-160 | A prompt writes to `/dev/tty` a heading, one page of entries in `-l`'s columns and a question that names the range; any entry's number is an answer; invalid input asks the question again |
| 2026-12-11 | OP-155 | In color, a blank that shows a color, through a background, reverse or underline, counts as a cell that shows, so it ends a row; plain text is unchanged |
| 2026-12-11 | OP-154 | The `-o` file is opened before anything is rendered; one that cannot be opened, or that is an input file, is an error that stops the run and leaves it alone; a later write error is reported once and the other output goes on; exit code 1 |
| 2026-12-11 | OP-153 | A terminal that reports no width leaves the width unlimited, as when no width applies |
| 2026-12-11 | OP-152 | Under `auto`, no color when `TERM` is unset, empty or `dumb`; `always` still colors, in 16 colors |
| 2026-12-11 | OP-151 | `NO_COLOR` set to the empty string leaves color on, as no-color.org defines it |
| 2026-12-11 | OP-150 | A color the terminal cannot show becomes the nearest it can by squared distance in red, green and blue, with xterm's colors; in 256 colors only indexes 16 to 255; a named color never changes |
| 2026-12-11 | OP-146 | An input file that cannot be read is an error, exit code 1, and the files after it are still rendered, as `cat` does |
| 2026-12-11 | OP-145 | A space is drawn in its run's font and smushed as figlet does; the same font in the same layout smushes across styles; a change of layout is a change of font |
| 2026-12-11 | OP-144 | `none` never prints a character with no display width of its own, such as ESC: it is a missing glyph; a character of no width goes with the one before it; a row of plain text ends at its last cell that shows |
| 2026-12-11 | OP-143 | A tab inside a line goes to the next multiple of 4; spaces at a wrap and at a line's end are dropped; a hyphen that does not fit with one character is left out; `chop` with `word` or `char` keeps the first piece; a wide character cut in half shows as a space; a line indented past the width starts one column before it; a rule with no length and no width prints its strings once; `-w` with modes and no width replaces the config's whole wrap setting |
| 2026-12-11 | OP-142 | Each line is aligned in its own box, from where it starts to the width, a list marker with its item's first line; `justify` stretches every piece of a wrapped line but the last of each source line, never a single word, the first gaps from the left taking the odd columns; a rule narrower than its box is aligned, and `justify` draws it leading |
| 2026-12-11 | OP-141 | A block takes its own style's padding, before its first line and after its last; inline and marker styles' paddings have no effect; an empty line is as tall as its block's first font; a block on its item's marker line takes the item's gap; input files are spaced as a blank line is, with the paragraph gap in effect |
| 2026-12-11 | OP-140 | A marker is drawn at its item's indentation and followed by a space in its font, and the item's text and blocks start after it; an empty marker takes no room; when no marker string can be drawn, the first is drawn as text is; an item whose first line holds another block draws its marker on that block's first line |
| 2026-12-11 | OP-139 | A Terms section names each Markdown element as CommonMark does, with examples, and lists what `default` means where it appears; a question about an element shows it in Markdown |
| 2026-12-11 | OP-138 | Normal text is a paragraph, styled by `paragraph`; an inline kind alone implies `paragraph.`, so `bold`, `default.bold` and `paragraph.bold` are one key, and writing two of them repeats it |
| 2026-12-11 | OP-137 | All of a list item's text is list text, in every paragraph of the item; a heading or code block inside an item keeps its own keys |
| 2026-12-10 | OP-136 | `-f`'s, the theme's and the config's default lists each end in `default` one layer down; OP-05's warning comes only when a font on the way failed |
| 2026-12-10 | OP-135 | `none` may appear in every font list, `-f` included, and ends its list; `ask` is special only in `-f`; special names match exactly, in lower case |
| 2026-12-10 | OP-134 | Text of inline kind `b` in block `a` takes `a.b`, else `a`, else the default style, never `b`; a theme may define `a.b` without `a`; the top-level inline keys style no text |
| 2026-12-10 | OP-133 | When no theme can be used, theme none, with a warning; `default_theme: default` is theme none; `ask_for_theme: yes` acts as `-a` |
| 2026-12-10 | OP-132 | Theme names follow font names (OP-121): any case, the first folder wins, a clash of case in one folder goes to the first in byte order with a warning; colons allowed |
| 2026-12-10 | OP-131 | One spelling for each theme value, following the config where a value has a counterpart: 16 color names, 0 to 255 or `#RRGGBB`; attributes as a list |
| 2026-12-10 | OP-130 | A theme is read as `config.yaml` is (OP-80): one that cannot be parsed is invalid and skipped; in one that parses, each mistake warns and is ignored |
| 2026-12-10 | OP-124 | A missing character's gap is as wide as the space the font list draws, or one column when no font has one; each character that cannot be drawn warns once, as does each distinct invalid byte sequence |
| 2026-12-10 | OP-123 | An empty FIGcharacter counts as missing, so the character goes on down the list; FIGcharacter 0 plays no part |
| 2026-12-10 | OP-122 | `~user` stays as written; an entry that uses an unset variable, or `~` with `HOME` unset, is skipped with a warning, and so is one that expands to nothing |
| 2026-12-10 | OP-121 | Extensions match in any case and names in every script; in one folder, names that differ only in case go to the first in byte order, with a warning when used, and across folders the first folder wins (OP-50); a name with a colon is skipped with a warning |
| 2026-12-10 | OP-120 | A Standard font file in a search folder wins over the built-in Standard font, which comes after every folder; `default` and the last-resort font stay built in |
| 2026-12-10 | OP-113 | The smushing rules compare whole characters, as TOIlet does: a sub-character beyond ASCII is never one of the rules' ASCII characters |
| 2026-12-10 | OP-112 | A font without Full_Layout reads Old_Layout as FIGlet does: rule 6 (32) is ignored, and with no rule left it smushes universally |
| 2026-12-10 | OP-111 | A character whose rows differ in width is as wide as its widest row; its shorter rows are blank to their right |
| 2026-12-10 | OP-110 | A right-to-left font (Print_Direction 1) draws from right to left, as the FIGfont standard says and FIGlet does |
| 2026-12-09 | OP-106 | A directive on a line of its own does not end a paragraph or list: the text it interrupts is split there and goes on after it, and blank lines before it count for the next block |
| 2026-12-09 | OP-105 | Unsupported syntax is ordinary text, so marcii's own syntax works inside it |
| 2026-12-09 | OP-104 | `align` types are case-insensitive; an `align` with no type, an unknown type or extra words is ignored completely |
| 2026-12-09 | OP-103 | No 4-column limit: a block may start after any amount of whitespace, which only sets its indent level |
| 2026-12-09 | OP-102 | Every line gets its own indent level; inside a list item, counted from the item's content column |
| 2026-12-09 | OP-101 | Rules are three or more `-`, spaces between allowed; fences use backticks; `***`, `___` and `~~~` are text |
| 2026-12-09 | OP-100 | A backslash escapes any ASCII punctuation character, as in CommonMark |
| 2026-12-09 | OP-97 | Revised: `--init` stands alone, like `-h` and `--version`, instead of running first before other options |
| 2026-12-09 | OP-96 | Bare input files are an implied `-r`, so `-e` cannot be combined with them either |
| 2026-12-09 | OP-95 | The input files form one list; a file named again is dropped and keeps its first place |
| 2026-12-09 | OP-94 | A value outside an option's fixed set (`--color`, `-l`, a `-f` layout) is ill-formed; values are lowercase |
| 2026-12-09 | OP-93 | Commas alone separate list entries; a space is part of the entry |
| 2026-12-09 | OP-92 | An empty name on the command line is ill-formed; `-e ""` stays valid |
| 2026-12-09 | OP-91 | `--` ends the options |
| 2026-12-09 | OP-90 | Pairings are set per primary option (`-r`, `-e`, `-l`, `-h`, `--version`); `-l` goes with `-w`, but not with `-r` |
| 2026-12-09 | OP-86 | A built-in search folder that does not exist is skipped silently; a folder the user named, or a built-in one that exists but cannot be read, still warns |
| 2026-12-09 | OP-85 | With no config file, marcii searches `fonts/` and `themes/` in the config folder; the default `config.yaml` lists them as the relative entries `fonts` and `themes`; review notes dropped; the YAML files in this spec are examples, not the source of truth for default values |
| 2026-12-09 | OP-84 | `--init` prints one line per item on stderr, `created` or `already exists; left alone`; folders above are made with mode 700; `config.yaml` is never overwritten; a failure is an error with exit code 1 that stops `--init` |
| 2026-12-09 | OP-83 | A `--config` file that does not exist gives a warning, then the built-in defaults |
| 2026-12-09 | OP-82 | An empty or relative `XDG_CONFIG_HOME` is ignored; with no `HOME` either, there is no config folder, so no config is read and `--init` fails |
| 2026-12-09 | OP-81 | A wrap setting with only a width keeps the mode of the layer below |
| 2026-12-09 | OP-80 | In a config file that parses, an invalid value warns and keeps its default, an unknown key warns and is ignored, and the rest applies |
| 2026-12-09 | OP-77 | A font's description is its first comment line with a letter or digit in it, without the whitespace around it; a font with none has no description |
| 2026-12-09 | OP-76 | A byte outside well-formed UTF-8 in a font file is the Latin-1 character with its value |
| 2026-12-09 | OP-75 | A broken font never crashes marcii: it is refused with a warning when it cannot be used, loads with a warning when part of the file is lost or a value is changed, and loads silently when nothing is lost |
| 2026-12-09 | OP-74 | Ctrl+C ends the run at once with 130, even after an earlier error |
| 2026-12-09 | OP-73 | Warnings read `marcii: warning: <text>` and errors `marcii: <text>`; always the name `marcii`; stdout flushed before each message |
| 2026-12-09 | OP-72 | Invalid bytes make one gap per maximal subpart (Unicode § 3.9), so a character cut short is one gap |
| 2026-12-09 | OP-71 | Display widths measured in a UTF-8 `LC_CTYPE`: the user's own, else `C.UTF-8`, `C.utf8`, `en_US.UTF-8` or `UTF-8`; with none, non-ASCII counts one column, with a warning |
| 2026-12-09 | OP-70 | GCC on macOS has no working AddressSanitizer: CI tests it with UndefinedBehaviorSanitizer only; Clang keeps both sanitizers on every platform |
| 2026-12-09 | OP-69 | `--version` stands alone, like `-h`, and needs no input file |
| 2026-12-09 | OP-68 | `--version` prints `marcii X.Y.Z`; Semantic Versioning, `0.x` until `1.0.0` at the v1 release |
| 2026-12-09 | OP-67 | Architecture approved: block-by-block pipeline, module split, run sequence, design rules, source layout and data structures |
| 2026-12-09 | OP-13, OP-57, OP-27, OP-66 | Key review done: `theme_when_omitted` becomes yes/no `ask_for_theme`; all other key names approved. `align default` returns to the config's alignment. `--init` may be combined with `-l`; `-h` stays alone |
| 2026-12-09 | OP-13, OP-66 | Revised: a missing config is silent and uses built-in defaults; an invalid one warns. New `--init` creates the default folder, config and subfolders, reports anything that already exists, and runs before other options |
| 2026-12-09 | OP-44 | Hand-written Markdown and option parsers; vendored libyaml; termios on /dev/tty; fresh smushing code; config defaults in C source and Standard font embedded; C11 + POSIX.1-2008; Linux and macOS; POSIX Makefile; golden-file tests |
| 2026-12-09 | OP-54 | Expand `~` and `$VAR`; config-relative paths from the config folder, `-p` paths from the current directory; missing folders warned and skipped; no subfolder search |
| 2026-12-09 | OP-45 | MIT license; third-party notices for the Standard font (BSD-3) and libyaml (MIT); no other bundled fonts |
| 2026-12-09 | OP-35 | No visible separator between input files; the boundary uses the `paragraph` gap |
| 2026-12-09 | OP-23 | `@marcii` and directive names case-insensitive; extra whitespace allowed |
| 2026-12-09 | OP-56 | Revised: one marker list per level for all source characters; a marker is usable only in a font that has all its characters |
| 2026-12-09 | OP-65 | `-l` may be combined with `--config` and `-p` |
| 2026-12-09 | OP-64 | Add `--static` (no short flag): skip terminal-only directives such as `pause` |
| 2026-12-09 | OP-63 | Inline `pause` is a line break; unlimited width forces `leading`; each file starts at the config's default alignment |
| 2026-12-09 | OP-58 | Style keys nest at most two levels; `list_marker` has one entry per level, repeating when deeper |
| 2026-12-09 | OP-56 | Revised: marker strings (any length, with fallbacks) set in the theme; config gives defaults; ordered lists numbered automatically as in CommonMark |
| 2026-12-09 | OP-62 | Backslash escapes: `\*` prints an asterisk |
| 2026-12-09 | OP-61 | An option given twice is an error: help message, then exit |
| 2026-12-09 | OP-60 | `-e=…` accepts text that begins with `-` |
| 2026-12-09 | OP-59 | Gap = base gap + padding below + padding above, floored at 0; config gaps may be negative |
| 2026-12-09 | OP-58 | One list-text style shared by all list types and levels (`list.bold`) |
| 2026-12-09 | OP-56 | Marker characters per source character (`*`, `-`, `+`) and level, with fallbacks |
| 2026-12-09 | OP-42 | Prompt lists sorted case-insensitively; prompts read `/dev/tty`; `ask` skipped with a warning when there is no terminal |
| 2026-12-09 | OP-41 | Terminal line editing; typed text stays on screen; `-o` gets rendered output only |
| 2026-12-09 | OP-38 | Add `--config` and `--color` |
| 2026-12-09 | OP-35 | Bare arguments are always input files; `-p` separates paths with `:` (chosen as the Unix search-path convention) |
| 2026-12-09 | OP-32 | Color auto-detected; `NO_COLOR` respected; `--color` and config key override |
| 2026-12-09 | OP-27 | Alignment via `align` directive (`leading`, `trailing`, `hcenter`, `justify`), not themes; inline directive acts as a line break |
| 2026-12-09 | OP-24 | Pause applies unless output is piped or redirected; prompt text comes from the comment, trimmed by the newline rules, printed raw, erased afterwards |
| 2026-12-09 | OP-22 | Input is UTF-8; BOM skipped; invalid bytes treated as missing glyphs; `-` reads stdin |
| 2026-12-09 | OP-17 | No indented code blocks; leading spaces set indent levels (`indent.spaces`, `indent.columns`) |
| 2026-12-09 | OP-14 | Honor `$XDG_CONFIG_HOME`; add `--config` |
| 2026-12-09 | OP-55 | "Show more" only in prompts; Enter with no input adds a page of the same size |
| 2026-12-09 | OP-43 | Standard conventions: diagnostics on stderr; failed fallbacks are warnings |
| 2026-12-09 | OP-42 | Theme prompt before font prompt; invalid input repeats the prompt |
| 2026-12-09 | OP-40 | Live mode submits with Ctrl+D |
| 2026-12-09 | OP-39 | `-l`: number, name, description columns; chopped to width; never paged |
| 2026-12-09 | OP-38 | Add `--version` |
| 2026-12-09 | OP-37 | Grouped short flags allowed; value after whitespace or `=`; no `-tx` |
| 2026-12-09 | OP-36 | Any ill-formed argument list prints the help message |
| 2026-12-09 | OP-34 | No spaces in list arguments |
| 2026-12-09 | OP-33 | `-e` text: not starting with `-`, separated by whitespace or `=` |
| 2026-12-09 | OP-31 | `-o` file: overwritten, no colors, multiple inputs continuous |
| 2026-12-09 | OP-30 | Width set separately for terminal (terminal width) and other output (128); unlimited if none applies |
| 2026-12-09 | OP-29 | Invalid wrap combination warned and ignored; overlong words char-wrap with hyphen; sub-character width chops |
| 2026-12-09 | OP-28 | Default wrap set in config; built-in default `word` at terminal width |
| 2026-12-09 | OP-26 | Separate config spacing for wrapped lines |
| 2026-12-09 | OP-25 | Always baseline alignment; no cross-font smushing |
| 2026-12-09 | OP-24 | Pauses still apply with `-o` |
| 2026-12-09 | OP-23 | Unknown directives ignored completely |
| 2026-12-09 | OP-21 | Per-level list markers; marker follows source character or delimiter; only CommonMark forms |
| 2026-12-09 | OP-20 | All breaks equal; config gaps 1 (newline) and 3 (blank line), theme-overridable; per-style padding, floored at 0 |
| 2026-12-09 | OP-19 | Rule = theme pattern of strings, optional length and repeat |
| 2026-12-09 | OP-18 | Code drawn in its mapped font; no language tags; pseudo-font `none` prints plain text |
| 2026-12-09 | OP-16 | Unrecognized syntax, including tables and HTML, prints as literal text |
| 2026-12-09 | OP-13 | Built-in defaults; create config if missing; warn and use defaults if broken; missing keys use defaults |
| 2026-12-09 | OP-10 | All color forms; automatic downgrade |
| 2026-12-09 | OP-09 | Nested styles are their own keys (`h1.bold`); undefined means the outer style; implied `default.` prefix |
| 2026-12-09 | OP-53 | `default` in the config's default list = built-in Standard font |
| 2026-12-09 | OP-52 | Theme example's key names and structure become the reference format |
| 2026-12-09 | OP-50 | Search paths in listed order; first path wins on duplicates; font and theme lists cap at a configured length (default 32) with "show more" |
| 2026-12-09 | OP-08, OP-51 | Revised: code blocks are themeable, separately from inline code |
| 2026-12-09 | OP-12 | Missing or invalid theme: skip with a warning naming which; no `--quiet` option |
| 2026-12-09 | OP-11 | No theme inheritance for now |
| 2026-12-09 | OP-08, OP-15 | Themeable: default, h1–h6 (h7–h9 dropped), paragraph, italic, bold, bold-italic, inline code, list markers, list text, rule |
| 2026-12-09 | OP-07 | Themes are YAML (`.yaml`) |
| 2026-12-09 | OP-06 | Font search paths live in config (several allowed, none built in); `-p/--path` replaces them per run |
| 2026-12-09 | OP-49 | Layout applies only to that font in that use; `default` refers one layer down; first layout from the top wins |
| 2026-12-09 | OP-48 | Layout values: `full`, `kern`, `smush`, `default` |
| 2026-12-09 | OP-05 | Last resort: built-in Standard font, with a warning |
| 2026-12-09 | OP-47 | Layout belongs to the font entry; special font `default` allowed in lists |
| 2026-12-09 | OP-46 | `-f` override as colon suffix (`Big:full`); theme entry as map (`{ name: Big, layout: full }`) or plain name |
| 2026-12-09 | OP-04 | Layout mode overridable per font: optional field per font entry in themes, and per font in `-f` |
| 2026-12-09 | OP-03 | Missing glyph: same font other case, then later fonts, then default font, then a space-width gap |
| 2026-12-09 | OP-02 | Font name = file name minus `.flf`/`.tlf`, case-insensitive; `.tlf` wins a name clash, with a warning |
| 2026-12-09 | OP-01 | Read `.flf` and `.tlf`; no zipped fonts |
