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

## OP-97 — What `--init` may go with when there is no other primary option

- Raised by: M6, PR #6
- Question: OP-90 groups the command line's rules by primary option: `-r`
  (or bare files), `-e`, `-l`, `-h` and `--version`. `--init` is not one:
  it may be added to `-r`, `-e` or `-l`, and on its own it needs no input
  file (OP-66, OP-69). Read literally, OP-69 then also accepts options that
  only shape rendering with `--init` and no file, such as `marcii --init -t
  ask` or `marcii --init -o out.txt`. Those options have nothing to apply
  to, so later steps would have to avoid asking for a theme or creating the
  `-o` file when nothing is rendered.
- Options: (a) As written: with no other primary option, `--init` may go
  with any option that `-r` may, and those options do nothing. (b) With no
  other primary option, `--init` may go only with `--config`, which OP-66
  mentions with it; any other option needs an input file, `-e` or `-l`, so
  `marcii --init -t ask` reports "no input file". (c) With no other primary
  option, `--init` stands alone.
- Recommendation: (b). It reports a forgotten file name instead of
  ignoring the options typed with it, and it means a run with nothing to
  render never reaches theme, font or output setup.
- Interim: (a), the spec as written, in the `--init` row of `primaries[]`
  in `src/args.c`. Changing it is a one-line edit there.
