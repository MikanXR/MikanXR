#!/usr/bin/env python3
"""Checks that an installed Mikan.app is self-contained.

Every library a binary in the bundle names is either a system one or resolves to a file in the
bundle's Frameworks folder, and no run path points outside the bundle. The Chromium framework
is skipped, since it is Chromium's own build.

Usage: macos_check_bundle.py <path to Mikan.app>
"""

import os
import subprocess
import sys

SYSTEM_PREFIXES = ("/usr/lib/", "/System/")
BUNDLE_PREFIXES = ("@rpath/", "@loader_path/", "@executable_path/../Frameworks/")
SKIPPED_FOLDER = "Chromium Embedded Framework.framework"


def run(*command):
    return subprocess.run(command, capture_output=True, text=True, check=False).stdout


def is_mach_o(path):
    return "Mach-O" in run("file", "-b", path)


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2

    app = sys.argv[1]
    frameworks = os.path.join(app, "Contents", "Frameworks")
    failures = []
    checked = 0

    for folder in ("MacOS", "Frameworks"):
        for parent, _, names in os.walk(os.path.join(app, "Contents", folder)):
            if SKIPPED_FOLDER in parent:
                continue
            for name in names:
                path = os.path.join(parent, name)
                if os.path.islink(path) or not is_mach_o(path):
                    continue
                checked += 1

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
                    # A helper app resolves @rpath through its own run path, which the run
                    # path check below holds to the bundle, so the file name decides
                    library = os.path.basename(reference)
                    if SKIPPED_FOLDER in reference or library == "Chromium Embedded Framework":
                        continue
                    if not os.path.exists(os.path.join(frameworks, library)):
                        failures.append(f"{name}: {reference} is not in Contents/Frameworks")

                load_commands = run("otool", "-l", path).splitlines()
                for index, line in enumerate(load_commands):
                    if "LC_RPATH" in line:
                        run_path = load_commands[index + 2].split()[1]
                        if not run_path.startswith("@"):
                            failures.append(f"{name}: run path {run_path}")

    for failure in sorted(set(failures)):
        print(failure)
    print(f"{checked} binaries checked, {len(set(failures))} problems")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
