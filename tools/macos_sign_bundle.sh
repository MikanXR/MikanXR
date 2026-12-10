#!/usr/bin/env bash
# Signs an application bundle for the machine it was built on, from the inside out: the
# libraries, GStreamer's plugins where the bundle has them, the Chromium framework, the
# helper applications, then the bundle itself.
#
# Usage: tools/macos_sign_bundle.sh <path to Mikan.app>
#
# The signature is ad hoc unless MIKAN_CODESIGN_IDENTITY names a signing identity in the
# keychain. Apple silicon runs no unsigned code, and Chromium's sandbox checks the bundle it
# starts its helpers from, so an ad hoc signature is enough to run. macOS ties a privacy
# grant to an ad hoc build's code hash, which every rebuild changes, and to the bundle id
# and team of a build signed with a certificate, so only the second keeps its grants. A
# release signs with a Developer ID in its place.

set -euo pipefail

APP="${1:?usage: macos_sign_bundle.sh <path to the .app>}"
FRAMEWORKS="${APP}/Contents/Frameworks"

# codesign refuses to sign over extended attributes. A downloaded framework carries them, and
# a folder that a file provider syncs, as iCloud does Documents, has them put back on each
# bundle shortly after they are cleared, so each item is cleared right before it is signed.
IDENTITY="${MIKAN_CODESIGN_IDENTITY:--}"

# The keychain refuses its key to a session it is locked for, as it is for one that came in
# over ssh. The first item is then the one that fails, and the whole bundle is signed ad hoc
# so that the build still runs.
sign() {
	xattr -cr "$1"
	if codesign --force --timestamp=none --sign "${IDENTITY}" "$1"; then
		return
	fi
	if [[ "${IDENTITY}" == "-" ]]; then
		exit 1
	fi
	echo "warning: could not sign with \"${IDENTITY}\", signing ad hoc instead" >&2
	IDENTITY="-"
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

# Signing a framework seals the libraries inside it and does not sign them, so those are
# signed first
while IFS= read -r -d '' framework; do
	if [[ -d "${framework}/Libraries" ]]; then
		while IFS= read -r -d '' library; do
			sign "${library}"
		done < <(find "${framework}/Libraries" -maxdepth 1 -type f -name '*.dylib' -print0)
	fi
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
