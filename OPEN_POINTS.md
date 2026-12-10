# Open points found during the build

`SPEC.md` decides OP-01 to OP-67. Questions found while building go here,
numbered from OP-68, until the project owner decides them. A decided point is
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

## OP-68 — The version number and the `--version` line

- Raised by: M0 (Skeleton and CI), PR #2
- Question: OP-38 adds `--version`, but the spec gives neither marcii's version
  number nor the exact text that `--version` prints.
- Options:
  1. One line, `marcii X.Y.Z`, with a Semantic Versioning number that starts
     at `0.1.0` while v1 is being built and becomes `1.0.0` at the M12
     release.
  2. The same line, but numbered `1.0.0-dev` until the release.
  3. The bare number, `X.Y.Z`, with no program name.
  4. Several lines, GNU style: the version line, then the license and the
     third-party notices.
- Recommendation: option 1. One line on stdout and exit code 0 is the common
  convention and easy for scripts to read; `0.x` is the usual numbering before
  a first stable release.
- Interim: option 1, `marcii 0.1.0`. The number is `MARCII_VERSION` in
  `src/main.c`, its only definition; the golden test `tests/golden/version/`
  checks the line.

## OP-69 — `--version` with other arguments

- Raised by: M0 (Skeleton and CI), PR #2
- Question: the spec says `-h` takes no other arguments and lists what `-l`
  may be combined with, but says nothing about `--version`. The rule "an input
  file is required unless --init or -h, -l or -e is used" also leaves out
  `--version`, which read literally would make `marcii --version` alone an
  error.
- Options:
  1. `--version` stands alone, like `-h`: any other argument is a usage error
     (help message, exit code 2), and it is added to the input-file exceptions.
  2. GNU style: `--version` prints the version and exits 0, ignoring every
     other argument.
  3. `--version` may be combined with `--config` and `-p`, like `-l`, though
     they change nothing it prints.
- Recommendation: option 1. It matches `-h` and the strict handling of
  ill-formed argument lists (OP-36, OP-61), and it is the simplest rule for
  `args.c` to check.
- Interim: until `args.c` (M6), `src/main.c` accepts only `marcii --version`
  and treats every other argument list as a usage error (exit code 2).

## OP-70 — AddressSanitizer with GCC on macOS

- Raised by: M0 (Skeleton and CI), PR #2
- Question: CLAUDE.md has `make test` run against a debug build with
  AddressSanitizer and UndefinedBehaviorSanitizer, and PLAN.md has CI run
  `make test` with GCC on `macos-latest`. On that runner (macOS 26, Apple
  Silicon), no GCC can run AddressSanitizer: Homebrew's gcc-13 and gcc-14
  ship no `libasan` or `libubsan`, and gcc-15 links but every program built
  with `-fsanitize=address` hangs at start-up while mapping its shadow memory.
  gcc-15's UBSan works, as does Apple Clang's ASan.
- Options:
  1. The macOS GCC job runs `make test` with UBSan only. ASan still runs in
     the other three jobs, macOS with Clang among them.
  2. The macOS GCC job runs `make` only, with no tests.
  3. Drop GCC on macOS from CI.
  4. Run the GCC job on an Intel macOS runner, where GCC's ASan may work.
     GitHub is retiring those runners.
- Recommendation: option 1. Every job still builds with `-Werror` and runs
  every test, and every platform keeps ASan through at least one compiler.
- Interim: option 1. The CI job sets
  `SANITIZE="-fsanitize=undefined -fno-sanitize-recover=all"` for `make test`
  and prints a notice saying so. `make test` everywhere else is unchanged.
