#!/usr/bin/env python3
"""Checks that an installed Mikan.app is self-contained.

Every library a binary in the bundle names is either a system one or resolves, through that
binary's own run paths, to a file in the bundle, and no run path points outside the bundle.
The Chromium framework is skipped, since it is Chromium's own build.

Usage: macos_check_bundle.py <path to Mikan.app>
"""

import os
import subprocess
import sys

SYSTEM_PREFIXES = ("/usr/lib/", "/System/")
BUNDLE_PREFIXES = ("@rpath/", "@loader_path/", "@executable_path/")
SKIPPED_FOLDER = "Chromium Embedded Framework.framework"


def run(*command):
    return subprocess.run(command, capture_output=True, text=True, check=False).stdout


def file_kind(path):
    return run("file", "-b", path)


def run_paths(path):
    load_commands = run("otool", "-l", path).splitlines()
    return [load_commands[index + 2].split()[1] for index, line in enumerate(load_commands) if "LC_RPATH" in line]


def expand(reference, loader_folder, program_folder):
    """A path with the loader's tokens replaced by the folders they stand for."""
    for token, folder in (("@loader_path", loader_folder), ("@executable_path", program_folder)):
        if reference == token or reference.startswith(token + "/"):
            return os.path.normpath(folder + reference[len(token):])
    return reference


def resolves(reference, own_run_paths, loader_folder, program_folder):
    if reference.startswith("@rpath/"):
        name = reference[len("@rpath/"):]
        return any(
            os.path.exists(os.path.join(expand(run_path, loader_folder, program_folder), name))
            for run_path in own_run_paths
        )
    return os.path.exists(expand(reference, loader_folder, program_folder))


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2

    app = sys.argv[1]
    programs = os.path.join(app, "Contents", "MacOS")
    failures = []
    checked = 0

    for folder in ("MacOS", "Frameworks"):
        for parent, _, names in os.walk(os.path.join(app, "Contents", folder)):
            if SKIPPED_FOLDER in parent:
                continue
            for name in names:
                path = os.path.join(parent, name)
                if os.path.islink(path):
                    continue
                kind = file_kind(path)
                if "Mach-O" not in kind:
                    continue
                checked += 1

                # A program is its own executable. A library is loaded by the editor, or by a
                # helper application, whose run path the check below holds to the bundle.
                program_folder = parent if "executable" in kind else programs
                own_run_paths = run_paths(path)

                for line in run("otool", "-L", path).splitlines():
                    # A heading names the file, once for each architecture it holds
                    if line.endswith(":"):
                        continue
                    reference = line.split()[0]
                    if reference.startswith(SYSTEM_PREFIXES):
                        continue
                    if not reference.startswith(BUNDLE_PREFIXES):
                        failures.append(f"{name}: links {reference}")
                        continue
                    library = os.path.basename(reference)
                    if SKIPPED_FOLDER in reference or library == "Chromium Embedded Framework":
                        continue
                    # A library lists its own install name first
                    if library == name:
                        continue
                    if not resolves(reference, own_run_paths, parent, program_folder):
                        failures.append(f"{name}: {reference} resolves to no file in the bundle")

                for run_path in own_run_paths:
                    if not run_path.startswith("@"):
                        failures.append(f"{name}: run path {run_path}")

    for failure in sorted(set(failures)):
        print(failure)
    print(f"{checked} binaries checked, {len(set(failures))} problems")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
