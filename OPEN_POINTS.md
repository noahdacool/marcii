# Open points found during the build

`SPEC.md` decides OP-01 to OP-77 and OP-80 to OP-86. Questions found while
building go here, numbered from OP-78 and skipping numbers already taken,
until the project owner decides them. A decided point is then moved into
`SPEC.md` (its section text, register and decision log) and removed from this
file.

Use this format for each entry:

```
## OP-NN — short title

- Raised by: milestone and PR
- Question: what the spec does not answer
- Options: the reasonable choices
- Recommendation: the choice proposed, and why
- Interim: what the code does until a decision, or "not built"
```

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
