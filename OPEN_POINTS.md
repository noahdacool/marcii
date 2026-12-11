# Open points found during the build

`SPEC.md` decides OP-01 to OP-77, OP-80 to OP-86, OP-90 to OP-97, OP-100 to
OP-106, OP-110 to OP-113, OP-120 to OP-124 and OP-130 to OP-136. Questions
found while building go here, numbered from OP-78 and skipping numbers
already taken, until the project owner decides them. A decided point is then
moved into `SPEC.md` (its section text, register and decision log) and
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

## OP-137 — Whether a paragraph inside a list item is list text

- Raised by: M8, PR #19. It was part of OP-134, whose decision covers how
  style keys fall back but not this.
- Question: a list item may go on in a second paragraph, indented under
  the item's text, which the parser reads as a paragraph inside the item,
  at list depth 1 or more. OP-21 and OP-58 give "item text" one `list`
  style for every list type and level, but the spec does not say whether
  such a paragraph is item text, styled by `list` and `list.bold`, or a
  paragraph, styled by `paragraph` and `paragraph.bold`.
- Options:
  1. List text: a paragraph inside a list item takes the `list` keys, as
     the item's first paragraph does.
  2. Paragraph text: it takes the `paragraph` keys, as a paragraph outside
     any list does.
- Recommendation: 1. All of an item's text then looks the same, whichever
  of its paragraphs it is in, and a theme styles list text in one place.
  A heading or a code block inside an item keeps its own keys either way.
- Interim: option 1, in `style_block()` in `src/style.c`.
