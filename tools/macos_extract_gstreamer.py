#!/usr/bin/env python3
# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

"""Trims an expanded GStreamer macOS package down to what Mikan links and loads.

The official package is every plugin and codec GStreamer builds, some 2.5 GB
for two architectures. Mikan names a handful of elements in its pipelines, so
this copies those plugins, the libraries they and the Mikan plugins link, the
plugin scanner, two command line tools, and the headers, for one architecture:

    tools/macos_extract_gstreamer.py <expanded package root> <destination> [--arch arm64]

The destination keeps the package's own layout (lib, lib/gstreamer-1.0,
libexec/gstreamer-1.0, bin, include), which is what the run paths inside the
libraries expect.
"""
import argparse
import shutil
import subprocess
import sys
from pathlib import Path

# The libraries the Mikan plugins link by name
LINKED_LIBRARIES = [
    "libgstreamer-1.0.0.dylib",
    "libgstbase-1.0.0.dylib",
    "libgstapp-1.0.0.dylib",
    "libgstvideo-1.0.0.dylib",
    "libgstrtp-1.0.0.dylib",
    "libglib-2.0.0.dylib",
    "libgobject-2.0.0.dylib",
    "libgmodule-2.0.0.dylib",
    "libgthread-2.0.0.dylib",
    "libgio-2.0.0.dylib",
]

# GStreamer loads these by element name at run time: the elements the video sources and the
# RTP sender name in their pipelines, and what decodebin needs to get from an RTSP or RTMP
# address to them. applemedia is VideoToolbox, the hardware decoder and encoder, and
# openh264 the software ones.
PLUGINS = [
    "libgstcoreelements.dylib",
    "libgstapp.dylib",
    "libgsttypefindfunctions.dylib",
    "libgstplayback.dylib",
    "libgstvideoconvertscale.dylib",
    "libgstvideoparsersbad.dylib",
    "libgstrtp.dylib",
    "libgstrtpmanager.dylib",
    "libgstudp.dylib",
    "libgsttcp.dylib",
    "libgstrtsp.dylib",
    "libgstrtmp2.dylib",
    "libgstflv.dylib",
    "libgstapplemedia.dylib",
    "libgstopenh264.dylib",
]

TOOLS = ["gst-inspect-1.0", "gst-launch-1.0"]
SCANNER = "libexec/gstreamer-1.0/gst-plugin-scanner"

HEADER_FOLDERS = ["include/gstreamer-1.0", "include/glib-2.0", "lib/glib-2.0/include"]

# Licenses of the projects whose code is in the copied files
LICENSE_FOLDERS = ["gstreamer-1.0", "gst-plugins-base-1.0", "gst-plugins-good-1.0", "gst-plugins-bad-1.0", "glib",
                   "orc", "openh264", "libffi", "pcre2", "proxy-libintl", "zlib", "moltenvk"]


def linked_names(binary: Path, arch: str) -> list[str]:
    """The file names of the libraries a binary links through its run path."""
    output = subprocess.run(["otool", "-arch", arch, "-L", str(binary)], check=True, capture_output=True,
                            text=True).stdout
    names = []
    for line in output.splitlines()[1:]:
        entry = line.strip().split(" (")[0]
        if entry.startswith("@rpath/"):
            names.append(entry[len("@rpath/"):])
    return names


def copy_binary(source: Path, destination: Path, arch: str) -> None:
    """Copies one architecture of a binary. The slice keeps the signature the linker gave it."""
    destination.parent.mkdir(parents=True, exist_ok=True)
    archs = subprocess.run(["lipo", "-archs", str(source)], check=True, capture_output=True, text=True).stdout.split()
    if arch not in archs:
        sys.exit(f"error: {source} has no {arch} slice")
    if len(archs) == 1:
        shutil.copy2(source, destination)
    else:
        subprocess.run(["lipo", str(source), "-thin", arch, "-output", str(destination)], check=True)
    destination.chmod(0o755)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("package_root", type=Path)
    parser.add_argument("destination", type=Path)
    parser.add_argument("--arch", default="arm64")
    args = parser.parse_args()

    root: Path = args.package_root
    destination: Path = args.destination
    library_folder = root / "lib"
    plugin_folder = library_folder / "gstreamer-1.0"

    starting_points = [plugin_folder / name for name in PLUGINS]
    starting_points += [library_folder / name for name in LINKED_LIBRARIES]
    starting_points += [root / "bin" / name for name in TOOLS]
    starting_points.append(root / SCANNER)
    for binary in starting_points:
        if not binary.is_file():
            sys.exit(f"error: the package has no {binary.relative_to(root)}")

    # Everything the starting points link, and what those link in turn
    libraries: set[str] = set(LINKED_LIBRARIES)
    pending = list(starting_points)
    while pending:
        for name in linked_names(pending.pop(), args.arch):
            if name in libraries or name in PLUGINS:
                continue
            if not (library_folder / name).is_file():
                sys.exit(f"error: the package has no lib/{name}, which one of its binaries links")
            libraries.add(name)
            pending.append(library_folder / name)

    for name in sorted(libraries):
        copy_binary(library_folder / name, destination / "lib" / name, args.arch)
    for name in PLUGINS:
        copy_binary(plugin_folder / name, destination / "lib" / "gstreamer-1.0" / name, args.arch)
    for name in TOOLS:
        copy_binary(root / "bin" / name, destination / "bin" / name, args.arch)
    copy_binary(root / SCANNER, destination / SCANNER, args.arch)

    # The linker looks a library up by its unversioned name: libgstreamer-1.0.dylib
    for name in LINKED_LIBRARIES:
        link = destination / "lib" / name.replace(".0.dylib", ".dylib")
        if link.is_symlink() or link.exists():
            link.unlink()
        link.symlink_to(name)

    for folder in HEADER_FOLDERS:
        shutil.copytree(root / folder, destination / folder, symlinks=False, dirs_exist_ok=True)
    for folder in LICENSE_FOLDERS:
        source = root / "share" / "licenses" / folder
        if source.is_dir():
            shutil.copytree(source, destination / "share" / "licenses" / folder, dirs_exist_ok=True)

    print(f"{len(libraries)} libraries, {len(PLUGINS)} plugins, {len(TOOLS)} tools, and the scanner in {destination}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
