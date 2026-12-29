<!--
SPDX-AI-Disclosure: ai-generated
SPDX-AI-Provider: Anthropic
-->

# Contributing to MikanXR

## Translations

Correcting the machine-generated UI text is the easiest way to contribute and needs no build
and no C++. See [docs/TRANSLATING.md](docs/TRANSLATING.md).

## AI disclosure headers

Every source file opens with a header that says how much of it an AI wrote, following the
[ai-disclosure](https://github.com/ggfevans/ai-disclosure) convention. CI fails when a new
file has none. [AI_DISCLOSURE.md](AI_DISCLOSURE.md) says which files need one and what the
labels mean.

A file you wrote yourself starts with:

```cpp
// SPDX-AI-Disclosure: none
```

A file an AI wrote for you, or one you wrote and an AI then edited, starts with the matching
label and the provider of the model:

```cpp
// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic
```

Use the file's own comment syntax (`#` in CMake, Python and shell scripts, `--` in Lua).
When an AI edits a file labeled `none`, change the label to `ai-assisted` in the same
change. To check your tree before pushing:

```sh
python tools/ai_disclosure.py --check
```

### Commit footer

A commit that an AI wrote or edited ends its message with a footer naming the tool, so the
history shows which changes used AI. For work an AI wrote:

```
🤖 Generated with [Claude Code](https://claude.com/claude-code)
```

For your own work that an AI edited:

```
🤖 Assisted by [Claude Code](https://claude.com/claude-code)
```

A commit with no AI involvement carries no footer.

## Code formatting

C++ source under `src/` is formatted with [clang-format](https://clang.llvm.org/docs/ClangFormat.html).
The style is defined by [`.clang-format`](.clang-format) at the repo root and is enforced
by CI on every push and pull request.

### Tool version

Use **clang-format 19.1.x** to match what CI uses. clang-format output changes between
major versions, so a different version can reformat files in ways CI then rejects.

- **`InitialSetup_x64.bat`** puts a pinned 19.1.5 in `deps\clang-format`, which the
  format targets use first.
- **Visual Studio 2022** also bundles a compatible copy at
  `VC\Tools\Llvm\bin\clang-format.exe`. Visual Studio 2026 bundles 22.x, which is not
  compatible.
- Otherwise install the pinned wheel on your `PATH`: `pip install clang-format==19.1.5`
  (or `pipx install clang-format==19.1.5`).

The format targets pick the first 19.x among those, and warn when they can only find
another version.

### Fixing formatting

After configuring the project, reformat all sources in place with:

```sh
cmake --build build --target FormatFix
```

To check formatting without modifying anything (this is what CI runs):

```sh
cmake --build build --target FormatCheck
```

In Visual Studio these appear as the `FormatFix` and `FormatCheck` projects under
the `CMakePredefinedTargets` solution folder; right-click → Build to run them.

Both targets just wrap [`cmake/RunClangFormat.cmake`](cmake/RunClangFormat.cmake), which you
can also run directly without a configured build tree:

```sh
cmake -P cmake/RunClangFormat.cmake -- --fix     # reformat in place
cmake -P cmake/RunClangFormat.cmake -- --check   # verify only
```

Only files under `src/` are formatted; `thirdparty/` is left untouched.

### git blame

The one-time repository-wide reformat commit is listed in
[`.git-blame-ignore-revs`](.git-blame-ignore-revs) so it doesn't pollute `git blame`.
GitHub honors this automatically. To benefit locally, run once:

```sh
git config blame.ignoreRevsFile .git-blame-ignore-revs
```
