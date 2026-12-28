#!/usr/bin/env python3
# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

"""Maintain the per-file AI disclosure headers.

Every hand-maintained source file starts with a comment that says how much of
it an AI wrote, in the vocabulary of the ai-disclosure convention
(https://github.com/ggfevans/ai-disclosure):

    none          no AI involvement
    ai-assisted   written by a person, later edited by an AI
    ai-generated  created by an AI, with human prompting and review

    python tools/ai_disclosure.py            add a header to every file that lacks one
    python tools/ai_disclosure.py --list     print the label each such file would get
    python tools/ai_disclosure.py --check    verify every file in scope carries a valid header

Once a file has a header, the header is the record and this script never
rewrites it. Only a file without one is classified, from git: the project was
written by hand up to HUMAN_ERA_END and with an AI from then on, so a file that
did not exist at that commit is ai-generated, one that existed and has changed
since is ai-assisted, and one whose text is the same apart from whitespace is
none. A file added by hand after that commit therefore needs its `none` header
written by hand too.

--check reads nothing but the working tree, which is what lets CI run it on a
shallow checkout.
"""

import argparse
import os
import re
import subprocess
import sys

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# The last commit made before any AI worked on the project.
HUMAN_ERA_END = "b2ec9b3c18af001bc7405e148b71ea4758b02a89"

PROVIDER = "Anthropic"
LABEL_NONE = "none"
LABEL_ASSISTED = "ai-assisted"
LABEL_GENERATED = "ai-generated"
# The convention also defines `autonomous`. This project reviews all AI work,
# so that label is never valid here.
LABELS = (LABEL_NONE, LABEL_ASSISTED, LABEL_GENERATED)

# Comment syntax per file kind: (line prefix, block open, block close). A kind
# with a block wraps the tag lines in it, the others prefix every tag line.
STYLE_SLASH = ("// ", None, None)
STYLE_HASH = ("# ", None, None)
STYLE_BATCH = ("@REM ", None, None)
STYLE_LUA = ("-- ", None, None)
STYLE_MARKDOWN = ("", "<!--", "-->")

STYLE_BY_EXTENSION = {
    ".h": STYLE_SLASH,
    ".hpp": STYLE_SLASH,
    ".c": STYLE_SLASH,
    ".cpp": STYLE_SLASH,
    ".mm": STYLE_SLASH,
    ".cs": STYLE_SLASH,
    ".ts": STYLE_SLASH,
    ".vert": STYLE_SLASH,
    ".frag": STYLE_SLASH,
    ".hlsl": STYLE_SLASH,
    ".py": STYLE_HASH,
    ".sh": STYLE_HASH,
    ".cmake": STYLE_HASH,
    ".yml": STYLE_HASH,
    ".bat": STYLE_BATCH,
    ".lua": STYLE_LUA,
    ".md": STYLE_MARKDOWN,
}
STYLE_BY_NAME = {
    "CMakeLists.txt": STYLE_HASH,
}

# Trees and files that are not this project's hand-maintained work: third-party
# code that keeps its upstream authorship, and output that a generator owns.
EXCLUDED_PREFIXES = (
    # Agent definitions and settings for the AI itself, always written by it.
    ".claude/",
    "thirdparty/",
    "bindings/csharp/Generated/",
    "bindings/typescript/types/",
    "bindings/typescript/dist/",
    # The shaders here are the material compiler's output for the graph beside
    # them, and a test fails when they differ from what the compiler writes.
    "resources/compositor_materials/",
    "resources/shape_materials/",
    "src/Libraries/MikanSharedTexture/Private/SpoutDX/",
    "tools/7zip/",
    "tools/Spout2/",
)
EXCLUDED_FILES = frozenset(
    (
        "cmake/FindCEF.cmake",
        "cmake/FindGLIB2.cmake",
        "cmake/FindGObject.cmake",
        "cmake/FindGStreamer.cmake",
        "cmake/FindGStreamerPluginsBase.cmake",
        "cmake/FindSDL2.cmake",
        "cmake/FindSDL2TTF.cmake",
        "cmake/FindSDL2_IMAGE.cmake",
        "cmake/MacroFindGStreamerLibrary.cmake",
        "cmake/cef_macros.cmake",
        "cmake/cef_variables.cmake",
        "resources/scripts/easing.lua",
    )
)

# A header sits at the top of the file, below at most a shebang or a front
# matter block, so the tag is always found within this many lines.
HEADER_SEARCH_LINES = 40

TAG_PATTERN = re.compile(rb"SPDX-AI-(\w+):[ \t]*(.*?)[ \t]*$")
UTF8_BOM = b"\xef\xbb\xbf"


# -- scope ----
def style_for(path):
    name = os.path.basename(path)
    if name in STYLE_BY_NAME:
        return STYLE_BY_NAME[name]
    return STYLE_BY_EXTENSION.get(os.path.splitext(name)[1].lower())


def in_scope(path):
    if path in EXCLUDED_FILES or path.startswith(EXCLUDED_PREFIXES):
        return False
    return style_for(path) is not None


def git(*args):
    result = subprocess.run(
        ("git", "-c", "core.quotepath=off") + args,
        cwd=REPO_ROOT,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        check=True,
    )
    return result.stdout


def files_in_scope():
    """Every tracked or new, not ignored, file in scope that exists on disk."""
    listing = git("ls-files", "-z", "--cached", "--others", "--exclude-standard")
    paths = sorted(set(listing.decode("utf-8").split("\0")) - {""})
    return [
        path
        for path in paths
        if in_scope(path) and os.path.isfile(os.path.join(REPO_ROOT, path))
    ]


# -- header text ----
def read_bytes(path):
    with open(os.path.join(REPO_ROOT, path), "rb") as handle:
        return handle.read()


def split_lines(data):
    """Split into lines that keep their own line ending."""
    return data.splitlines(keepends=True)


def line_ending_of(lines):
    for line in lines:
        if line.endswith(b"\r\n"):
            return b"\r\n"
        if line.endswith(b"\n"):
            return b"\n"
    return b"\r\n" if os.linesep == "\r\n" else b"\n"


def header_lines(style, label, eol):
    prefix, block_open, block_close = style
    tags = ["SPDX-AI-Disclosure: " + label]
    if label != LABEL_NONE:
        tags.append("SPDX-AI-Provider: " + PROVIDER)

    lines = [prefix + tag for tag in tags]
    if block_open is not None:
        lines = [block_open] + lines + [block_close]
    return [line.encode("utf-8") + eol for line in lines]


def insertion_index(path, lines):
    """The line index a header goes at: the top, unless the file opens with a
    line or block that has to stay first."""
    if not lines:
        return 0

    first = lines[0].rstrip(b"\r\n")
    extension = os.path.splitext(path)[1].lower()

    if first.startswith(b"#!"):
        return 1
    # The marker that makes a Lua file a language server definition file.
    if extension == ".lua" and first.strip() == b"---@meta":
        return 1
    # Markdown front matter, which a reader only honors at the top.
    if extension == ".md" and first.strip() == b"---":
        for index in range(1, len(lines)):
            if lines[index].strip() == b"---":
                return index + 1

    return 0


def find_tags(lines):
    """Return ({field: value}, first line index, last line index) for the tag
    lines of a header, or ({}, None, None) when the file has none."""
    tags = {}
    first_index = None
    last_index = None

    for index, line in enumerate(lines[:HEADER_SEARCH_LINES]):
        match = TAG_PATTERN.search(line.rstrip(b"\r\n"))
        if match is None:
            if first_index is not None:
                break
            continue
        if first_index is None:
            first_index = index
        last_index = index
        tags[match.group(1).decode("ascii")] = match.group(2).decode("utf-8", "replace")

    return tags, first_index, last_index


def with_header(path, data, label):
    bom = UTF8_BOM if data.startswith(UTF8_BOM) else b""
    lines = split_lines(data[len(bom) :])
    eol = line_ending_of(lines)
    index = insertion_index(path, lines)

    # A last line with no line ending must not run into the header.
    if index > 0 and not lines[index - 1].endswith(b"\n"):
        lines[index - 1] += eol

    header = header_lines(style_for(path), label, eol)
    if index < len(lines) and lines[index].strip() != b"":
        header.append(eol)

    return bom + b"".join(lines[:index] + header + lines[index:])


# -- classification ----
def human_era_origins():
    """Map each current path that descends from a file of the human era to the
    path it had then, following renames."""
    tree = git("ls-tree", "-r", "-z", "--name-only", HUMAN_ERA_END)
    origins = {path: path for path in tree.decode("utf-8").split("\0") if path}

    status = git(
        "-c",
        "diff.renameLimit=100000",
        "diff",
        "-z",
        "-M50%",
        "--name-status",
        HUMAN_ERA_END,
        "HEAD",
    )
    fields = status.decode("utf-8").split("\0")
    index = 0
    while index < len(fields) and fields[index]:
        kind = fields[index][0]
        if kind == "R":
            old_path, new_path = fields[index + 1], fields[index + 2]
            origins.pop(old_path, None)
            origins[new_path] = old_path
            index += 3
        else:
            if kind == "D":
                origins.pop(fields[index + 1], None)
            index += 2

    return origins


def without_whitespace(data):
    if data.startswith(UTF8_BOM):
        data = data[len(UTF8_BOM) :]
    return b"".join(data.split())


def classify(path, data, origins):
    origin = origins.get(path)
    if origin is None:
        return LABEL_GENERATED

    original = git("show", HUMAN_ERA_END + ":" + origin)
    if without_whitespace(original) == without_whitespace(data):
        return LABEL_NONE
    return LABEL_ASSISTED


# -- modes ----
def missing_headers():
    """Yield (path, data) for every file in scope with no disclosure tag."""
    for path in files_in_scope():
        data = read_bytes(path)
        tags, _, _ = find_tags(split_lines(data))
        if "Disclosure" not in tags:
            yield path, data


def run_apply(write):
    origins = None
    counts = dict.fromkeys(LABELS, 0)

    for path, data in missing_headers():
        if origins is None:
            origins = human_era_origins()
        label = classify(path, data, origins)
        counts[label] += 1

        if write:
            with open(os.path.join(REPO_ROOT, path), "wb") as handle:
                handle.write(with_header(path, data, label))
        else:
            print("%-13s %s" % (label, path))

    verb = "added" if write else "would add"
    for label in LABELS:
        print("%s %d %s header(s)" % (verb, counts[label], label))
    return 0


def check_file(path):
    """Return the problem with a file's header, or None when it is valid."""
    lines = split_lines(read_bytes(path).removeprefix(UTF8_BOM))
    tags, first_index, _ = find_tags(lines)

    if "Disclosure" not in tags:
        return "no SPDX-AI-Disclosure header"

    label = tags["Disclosure"]
    if label not in LABELS:
        return "SPDX-AI-Disclosure is '%s', expected one of: %s" % (label, ", ".join(LABELS))
    if label != LABEL_NONE and tags.get("Provider", "") == "":
        return "%s needs an SPDX-AI-Provider line" % label

    # The tag lines follow an optional block opener, which follows whatever
    # has to stay first in the file.
    block_open = style_for(path)[1]
    expected = insertion_index(path, lines) + (0 if block_open is None else 1)
    if first_index != expected:
        return "header starts on line %d, expected line %d" % (first_index + 1, expected + 1)

    return None


def run_check():
    paths = files_in_scope()
    failures = 0

    for path in paths:
        problem = check_file(path)
        if problem is not None:
            failures += 1
            print("%s: %s" % (path, problem))

    if not os.path.isfile(os.path.join(REPO_ROOT, "AI_DISCLOSURE.md")):
        failures += 1
        print("AI_DISCLOSURE.md: missing")

    if failures:
        print("AI disclosure check FAILED: %d problem(s) in %d file(s) checked" % (failures, len(paths)))
        return 1

    print("AI disclosure check passed: %d file(s) carry a valid header" % len(paths))
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--list", action="store_true", help="print the label each file without a header would get")
    mode.add_argument("--check", action="store_true", help="verify every file in scope carries a valid header")
    args = parser.parse_args()

    if args.check:
        return run_check()
    return run_apply(write=not args.list)


if __name__ == "__main__":
    sys.exit(main())
