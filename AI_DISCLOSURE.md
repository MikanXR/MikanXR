---
models-used:
  - claude-opus-4-8
  - claude-opus-5
  - claude-opus-5-5
  - claude-opus-5-6
  - claude-sonnet-5
  - claude-sonnet-5-5
  - claude-fable-5
  - claude-fable-5-1
  - claude-fable-5-2
providers:
  - Anthropic
scope: |
  Each hand-maintained source, build, script, shader, and markdown file
  states its own disclosure in a header. There is no repository default,
  so a file without a header is undisclosed. Third-party code keeps its
  upstream authorship and is outside this disclosure.
last-updated: 2026-12-28
---
<!--
SPDX-AI-Disclosure: ai-generated
SPDX-AI-Provider: Anthropic
-->

# AI Disclosure

This project discloses AI involvement using the [ai-disclosure](https://github.com/ggfevans/ai-disclosure) convention. Each file states its own disclosure in an `SPDX-AI-Disclosure:` header at the top of the file.

MikanXR was written by hand from 2022 until May 2025. Since July 2026 it has been developed with Claude Code, with every change prompted and reviewed by the maintainer. The token cost of that work is tracked in [TOKEN_STATS.md](TOKEN_STATS.md).

## What the labels mean here

- `none`: the file was written by hand and no AI has changed it since, apart from whitespace and formatting.

- `ai-assisted`: the file was written by hand and an AI has edited it since. The label says nothing about how much of the file changed.

- `ai-generated`: the file was created by an AI, with human prompting and review.

The convention's fourth label, `autonomous`, is not used. No AI work lands in this repository without review.

## Which files carry a header

- C++, Objective-C++, C#, and TypeScript sources
- CMake files, shell and batch scripts, Python tools, and CI workflows
- hand-written shaders and Lua scripts
- markdown documents

These files carry no header, and the convention reads a file without one as undisclosed:

- third-party and vendored code, under `thirdparty/` and where a file carries its own upstream copyright
- generated client bindings, under `bindings/csharp/Generated` and `bindings/typescript/types`
- the shaders the material compiler writes from a material graph, under `resources/compositor_materials` and `resources/shape_materials`
- the AI agent definitions under `.claude/`, which the AI writes for itself
- formats with no comment syntax, such as the `.json` resources and the material and compositor graphs
- binary files

## How the labels were assigned

The headers were added to the whole repository at once on 2026-12-28, from the git history. Commit `b2ec9b3c` of 2025-05-14 is the last one made before any AI worked on the project, and each file was compared against it:

- A file that did not exist at that commit is `ai-generated`.
- A file that existed and has changed since is `ai-assisted`.
- A file whose text is the same apart from whitespace is `none`.

This is coarser than the truth in two known ways. A file the maintainer edited by hand after that commit is labeled as if an AI made the change. A file from before that commit stays `ai-assisted` however much of it an AI has since rewritten.

From that day on the headers are the record. A file's header is updated in the same change that alters its status, and `python tools/ai_disclosure.py --check` runs in CI to keep every file in scope labeled.
