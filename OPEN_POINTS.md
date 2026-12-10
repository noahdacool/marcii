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

## OP-110 — Right-to-left fonts

- Raised by: M3, pull request (smushing and single-font rendering)
- Question: a FIGfont's header can set Print_Direction 1, right to left, as
  FIGlet's ivrit.flf does. The spec does not say whether marcii honors it.
- Options: (a) honor it as FIGlet does: a string drawn in such a font runs
  from right to left, its first character rightmost, each new glyph moving
  in from the left, with left and right swapped in every layout rule;
  (b) ignore it and draw every font from left to right, as `figlet -L`
  does.
- Recommendation: (a). The FIGfont standard makes the direction part of the
  font, ivrit.flf's own comments call it "strictly right-to-left", and
  PLAN.md's M3 test compares marcii with plain `figlet -f <font>`. This
  point covers the glyphs of one string in one font. How the words of a
  right-to-left run are ordered on a line, and where such a run sits among
  left-to-right ones, is layout's business (M9) and stays open; mixing
  directions properly would need the Unicode bidirectional algorithm.
- Interim: (a), in `smush_mode` in `src/smush.c`. figlet and marcii match on
  ivrit.flf in every layout.

## OP-111 — A glyph whose rows differ in width

- Raised by: M3, pull request (smushing and single-font rendering)
- Question: OP-75 lets a font load silently when the rows of one character
  differ in width, which the FIGfont standard calls an error. How wide is
  such a glyph, and what fills its shorter rows? FIGlet takes the first
  row's width and reads past the end of a shorter row, so its output is
  undefined.
- Options: (a) as wide as its widest row, the shorter rows blank to their
  right; (b) as wide as its first row, cutting longer rows and padding
  shorter ones; (c) as (a), padded with hardblanks instead of blanks.
- Recommendation: (a). Nothing the font draws is lost, the glyph stays a
  rectangle so the rest of the figure lines up, and blank padding lets
  kern and smush use the space as they would in a well-formed glyph. No
  FIGlet 2.2.5 font has such a glyph, so the comparison with figlet is not
  affected.
- Interim: (a), in `smush_glyph_width` and `glyph_at` in `src/smush.c`.

## OP-112 — Old_Layout in a font without Full_Layout

- Raised by: M3, pull request (smushing and single-font rendering)
- Question: the two references the spec names disagree. For a font whose
  header has no Full_Layout, the FIGfont standard reads a positive
  Old_Layout as the sum of smushing rules 1 to 6 (32 being rule 6,
  hardblank smushing), and FIGlet's chkfont checks fonts that way; FIGlet
  2.2.5 itself keeps only rules 1 to 5 (`(smush & 31) | SM_SMUSH` in
  `readfont`). So Old_Layout 33 merges two hardblanks by the standard but
  not in FIGlet, and Old_Layout 32 is smushing by rule 6 alone by the
  standard but universal smushing in FIGlet.
- Options: (a) read Old_Layout as FIGlet does; (b) read it as the standard
  does.
- Recommendation: (a). SPEC.md § Implementation makes FIGlet's source the
  reference for smushing and its output the test oracle, and with (a)
  marcii draws every font as figlet does. Every FIGlet 2.2.5 font has
  Full_Layout, so only older contributed fonts are affected.
- Interim: (a), in `font_layout` in `src/smush.c`.
