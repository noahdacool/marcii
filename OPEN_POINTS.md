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

## OP-80 — Problems inside a config file that parses

- Raised by: M5, PR #PRNUM
- Question: OP-13 says a config file that cannot be parsed gives a warning
  and the run uses the built-in defaults, and that a key missing from a
  valid file takes its default. It does not say what a valid YAML file with
  an unknown key (`colour: never`) or a bad value (`color: purple`,
  `list_limit: { fonts: 0 }`) does, nor exactly what counts as "cannot be
  parsed", nor what values each key accepts.
- Options: (a) Any problem makes the whole file invalid: one warning, all
  defaults. (b) Per key: a bad value warns and that key keeps its built-in
  default, an unknown key warns and is ignored, and the rest of the file
  applies. (c) As (b), but unknown keys are ignored silently.
- Recommendation: (b). A mistake in one key should not throw away the
  user's other settings, and a warning for unknown keys catches misspelt
  ones. The whole file still counts as unparseable (one warning, all
  defaults) when libyaml rejects it, or it holds a second document, repeats
  a key (YAML requires unique keys), uses a list or mapping as a key, nests
  more than 1,000 levels, or its top level is not a mapping. Each warning
  gives the file, line and column. The values accepted:
  - `font_paths`, `theme_paths`: a list of non-empty strings, kept as
    written (expansion is OP-54's, at use); `[]` is allowed.
  - `default_theme`: a non-empty string.
  - `ask_for_theme`: YAML 1.1's booleans, as PyYAML reads them: yes/no,
    true/false and on/off, each lower case, Capitalized or UPPER CASE.
  - `default_font`: a list whose entries are a name, or a mapping with
    `name` and an optional `layout` (full, kern, smush or default); `[]` is
    allowed. One bad entry makes the whole key invalid.
  - `list_limit.fonts`, `list_limit.themes` and `indent.spaces`: whole
    numbers from 1; `indent.columns` from 0; `spacing.*` any whole number.
    Numbers are decimal, may be quoted, and must fit in an `int`.
  - `list_marker`: a list of strings of any length, the empty one included.
  - `align`: leading, trailing, hcenter or justify. `default` means this
    key's own value, so it is not accepted here.
  - `wrap`: one string in `-w`'s form, entries separated by commas without
    spaces (OP-34), such as `word,chop,100`; see OP-81.
  - `width.terminal`: auto or a whole number from 1; `width.other`: none or
    a whole number from 1.
  - `color`: auto, always or never.
  - Words are matched exactly, in lower case. A key with no value
    (`color:`) has an invalid value; it is not treated as missing.
- Interim: (b), with these rules, in `read_key()` and `read_map()` in
  `src/config.c`; the whole-file rules are in `config_load()` and
  `src/yamltree.c`.

## OP-81 — A wrap setting that gives only a width

- Raised by: M5, PR #PRNUM
- Question: § Wrapping says a positive integer combined with any mode except
  `none` replaces the terminal width. Is a width on its own (`-w 60`,
  `wrap: 60`) valid, and which mode does it wrap with?
- Options: (a) Invalid: a width must come with a mode, so it warns and the
  configured default is used (OP-29). (b) Valid: the width, with the mode of
  the layer below: the config's mode for `-w`, and the built-in `word` for
  the config's own `wrap`.
- Recommendation: (b). `-w 60` reads naturally as "wrap at 60 columns", and
  keeping the configured mode is the least surprising.
- Interim: (b). `config_parse_wrap()` in `src/config.c` returns no mode
  for a width alone, and `read_wrap()` fills in the built-in mode for the
  config's key; the code that applies `-w` will fill in the config's.

## OP-82 — An unusable XDG_CONFIG_HOME or HOME

- Raised by: M5, PR #PRNUM
- Question: OP-14 uses `$XDG_CONFIG_HOME/marcii` "when that variable is
  set", otherwise `~/.config/marcii`. What does an empty or relative
  `XDG_CONFIG_HOME` mean, and what happens when `HOME` is unset or empty
  too, as under `env -i` or in some service managers?
- Options: For `XDG_CONFIG_HOME`: (a) use any value that is set, so an
  empty one gives `/marcii` and a relative one depends on the current
  folder; (b) ignore an empty or relative value, as the XDG Base Directory
  Specification requires. For `HOME`: (c) fall back to the password
  database (`getpwuid`), as shells do for `~`; (d) there is no default
  folder: no config is read, silently, as for a missing file, and `--init`
  fails with an error.
- Recommendation: (b) and (d). (b) is what the XDG specification says. (d)
  keeps a run with no `HOME` from reading a file its environment did not
  point to, and marcii still works on its built-in defaults.
- Interim: (b) and (d), in `config_default_dir()` in `src/config.c`.

## OP-83 — A `--config` file that does not exist

- Raised by: M5, PR #PRNUM
- Question: OP-13 says a missing config file produces no warning. Does that
  hold for a file the user named with `--config`?
- Options: (a) Silent, as for the default location. (b) A warning, then the
  built-in defaults. (c) An error, exit code 1, as for an unreadable input
  file.
- Recommendation: (b). The user asked for that file, so a mistyped name
  should show, but the run can go on with the defaults, as it does for an
  invalid config (OP-13) and for a failed fallback (OP-43).
- Interim: (b), in `config_load()` in `src/config.c`.

## OP-84 — What `--init` prints, where, and how it fails

- Raised by: M5, PR #PRNUM
- Question: OP-66 says `--init` "prints the path", with "a short message"
  for anything that already exists. It does not give the text, whether it
  goes to stdout or stderr, how missing folders above the config folder are
  made, or what happens when something cannot be created.
- Options: Stream: (a) stdout, as `git init` does; (b) stderr, through
  `diag`, as marcii's other messages. Text: one line per folder or file, or
  one line for the whole folder. Failure: an error that stops `--init`, or a
  warning and carry on.
- Recommendation: (b), because `--init` may be combined with rendering and
  with `-l` (OP-66), whose output on stdout must stay clean (OP-43). One
  line per item, the folder first, each with its full path:

  ```
  marcii: created /home/u/.config/marcii
  marcii: created /home/u/.config/marcii/config.yaml
  marcii: created /home/u/.config/marcii/fonts
  marcii: created /home/u/.config/marcii/themes
  ```

  An item already there gives `marcii: <path> already exists; left alone`,
  which is not an error. Missing folders above it, such as `~/.config` on a
  new Mac, are created with mode 700, as the XDG specification asks.
  `config.yaml` is created only when nothing by that name exists, so it is
  never overwritten or written through a symbolic link, and a write that
  fails part-way removes the partial file. Anything that cannot be created
  is an error, `marcii: cannot create <path>: <reason>`, with exit code 1;
  it stops `--init`, and the run goes on with the other options.
- Interim: as recommended, in `config_init()` in `src/config.c`, and
  `diag_note()` in `src/diag.c`.

## OP-85 — The default font and theme paths

- Raised by: M5, PR #PRNUM
- Question: three parts, all about the reference config in § Configuration
  file.
  1. OP-06 says `~/.config/marcii/fonts/` "is only the default entry written
     in that file; no path is built into the binary", but OP-13 makes the
     reference file "also the built-in default", and it has that path. With
     no config file, does marcii search `~/.config/marcii/fonts`?
  2. When `XDG_CONFIG_HOME` puts the config folder elsewhere, `--init`
     creates `fonts/` and `themes/` there (OP-66), but the file it writes
     searches `~/.config/marcii/fonts` and `~/.config/marcii/themes`, so the
     folders it just made are never searched.
  3. The reference file still carries review notes that `--init` copies
     into every user's config: the comment `# NEW: themes found the same way
     as fonts`, and the section's heading calls the keys "awaiting
     approval", though the decision log approves them.
- Options: For 1: (a) the built-in defaults include the two paths, as OP-13
  says; (b) no paths without a config file, as OP-06 says. For 2: (c) leave
  it, and users with `XDG_CONFIG_HOME` edit the two paths; (d) write the
  default entries as relative paths, `fonts` and `themes`, which OP-54
  resolves from the config file's folder wherever it is, with the built-in
  default resolving them from the default config folder; (e) have `--init`
  write the real folder into those two lines when `XDG_CONFIG_HOME` is set.
  For 3: drop "NEW:" and the "awaiting approval" wording, or keep them.
- Recommendation: (a), since OP-13 is the later decision and lets marcii
  find fonts dropped into the folder before any config exists; OP-06 would
  then say that no other path, such as `/usr/share/figlet`, is built in.
  (d) for 2, so that one reference file works unchanged in any config
  folder. Drop the review notes for 3. (d) and 3 change the reference text,
  which M5's "done when" pins byte for byte, so they need your decision.
- Interim: (a), (c) and the text as it stands: the built-in defaults and
  the file `--init` writes are exactly the reference config, in
  `src/defaults.c`.
