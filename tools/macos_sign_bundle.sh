#!/usr/bin/env bash
# Signs an application bundle for the machine it was built on, from the inside out: the
# libraries, GStreamer's plugins where the bundle has them, the Chromium framework, the
# helper applications, then the bundle itself.
#
# Usage: tools/macos_sign_bundle.sh <path to Mikan.app>
#
# The signature is ad hoc. Apple silicon runs no unsigned code, and Chromium's sandbox checks
# the bundle it starts its helpers from. A release signs with a Developer ID in its place.

set -euo pipefail

APP="${1:?usage: macos_sign_bundle.sh <path to the .app>}"
FRAMEWORKS="${APP}/Contents/Frameworks"

# codesign refuses to sign over extended attributes. A downloaded framework carries them, and
# a folder that a file provider syncs, as iCloud does Documents, has them put back on each
# bundle shortly after they are cleared, so each item is cleared right before it is signed.
sign() {
	xattr -cr "$1"
	codesign --force --sign - "$1"
}

while IFS= read -r -d '' library; do
	sign "${library}"
done < <(find "${FRAMEWORKS}" -maxdepth 1 -type f -name '*.dylib' -print0)

if [[ -d "${FRAMEWORKS}/gstreamer" ]]; then
	while IFS= read -r -d '' plugin; do
		sign "${plugin}"
	done < <(find "${FRAMEWORKS}/gstreamer" -maxdepth 1 -type f -name '*.dylib' -print0)
fi

while IFS= read -r -d '' framework; do
	sign "${framework}"
done < <(find "${FRAMEWORKS}" -maxdepth 1 -type d -name '*.framework' -print0)

while IFS= read -r -d '' helper; do
	sign "${helper}"
done < <(find "${FRAMEWORKS}" -maxdepth 1 -type d -name '*.app' -print0)

# The bundle's own executable is signed with the bundle, and the other programs beside it
# are signed on their own
MAIN_PROGRAM="$(basename "${APP}" .app)"
while IFS= read -r -d '' program; do
	sign "${program}"
done < <(find "${APP}/Contents/MacOS" -maxdepth 1 -type f ! -name "${MAIN_PROGRAM}" -print0)

sign "${APP}"
