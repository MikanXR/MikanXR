#!/usr/bin/env bash
# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

# Signs an application bundle from the inside out: the libraries, GStreamer's plugins where
# the bundle has them, the Chromium framework, the helper applications, then the bundle
# itself.
#
# Usage: tools/macos_sign_bundle.sh <path to Mikan.app>
#        tools/macos_sign_bundle.sh --libraries <folder of .dylib files>
#
# The signature is ad hoc unless MIKAN_CODESIGN_IDENTITY names a signing identity in the
# keychain. Apple silicon runs no unsigned code, and Chromium's sandbox checks the bundle it
# starts its helpers from, so an ad hoc signature is enough to run. macOS ties a privacy
# grant to an ad hoc build's code hash, which every rebuild changes, and to the bundle id
# and team of a build signed with a certificate, so only the second keeps its grants.
#
# MIKAN_CODESIGN_RELEASE=1 signs for notarization, which takes a Developer ID Application
# identity: every item gets the hardened runtime and a timestamp from Apple's server, the
# programs get their entitlements, and a signature the keychain refuses fails the script.
#
# The second form signs the libraries of a folder and nothing else, which is what the client
# SDK's lib folder needs.

set -euo pipefail

USAGE="usage: macos_sign_bundle.sh <path to the .app> | --libraries <folder>"
IDENTITY="${MIKAN_CODESIGN_IDENTITY:--}"
RELEASE="${MIKAN_CODESIGN_RELEASE:-0}"
ENTITLEMENTS_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/src/Editor/mac"

if [[ "${RELEASE}" == "1" && "${IDENTITY}" == "-" ]]; then
	echo "error: MIKAN_CODESIGN_RELEASE needs MIKAN_CODESIGN_IDENTITY to name a Developer ID Application identity" >&2
	exit 1
fi

# codesign refuses to sign over extended attributes. A downloaded framework carries them, and
# a folder that a file provider syncs, as iCloud does Documents, has them put back on each
# bundle shortly after they are cleared, so each item is cleared right before it is signed.
#
# Outside a release, the keychain refusing its key is not fatal. It refuses a session it is
# locked for, as it is for one that came in over ssh. The first item is then the one that
# fails, and everything is signed ad hoc so that the build still runs.
#
# The second argument, where given, is the entitlements file of a program. Only a release
# signs with one, since entitlements mean nothing without the hardened runtime.
sign() {
	local item="$1"
	local entitlements="${2:-}"
	xattr -cr "${item}"
	if [[ "${RELEASE}" == "1" ]]; then
		local options=(--force --timestamp --options runtime)
		if [[ -n "${entitlements}" ]]; then
			options+=(--entitlements "${entitlements}")
		fi
		codesign "${options[@]}" --sign "${IDENTITY}" "${item}"
		return
	fi
	if codesign --force --timestamp=none --sign "${IDENTITY}" "${item}"; then
		return
	fi
	if [[ "${IDENTITY}" == "-" ]]; then
		exit 1
	fi
	echo "warning: could not sign with \"${IDENTITY}\", signing ad hoc instead" >&2
	IDENTITY="-"
	codesign --force --sign - "${item}"
}

sign_libraries() {
	while IFS= read -r -d '' library; do
		sign "${library}"
	done < <(find "$1" -maxdepth 1 -type f -name '*.dylib' -print0)
}

if [[ "${1:-}" == "--libraries" ]]; then
	sign_libraries "${2:?${USAGE}}"
	exit 0
fi

APP="${1:?${USAGE}}"
FRAMEWORKS="${APP}/Contents/Frameworks"

sign_libraries "${FRAMEWORKS}"

if [[ -d "${FRAMEWORKS}/gstreamer" ]]; then
	sign_libraries "${FRAMEWORKS}/gstreamer"
fi

# Signing a framework seals the libraries inside it and does not sign them, so those are
# signed first
while IFS= read -r -d '' framework; do
	if [[ -d "${framework}/Libraries" ]]; then
		sign_libraries "${framework}/Libraries"
	fi
	sign "${framework}"
done < <(find "${FRAMEWORKS}" -maxdepth 1 -type d -name '*.framework' -print0)

# The renderer and GPU helpers run code they generate, V8's and the shader translator's. The
# other helpers generate none and take no entitlements.
while IFS= read -r -d '' helper; do
	case "${helper}" in
		*"(Renderer).app") sign "${helper}" "${ENTITLEMENTS_DIR}/helper-renderer.entitlements" ;;
		*"(GPU).app") sign "${helper}" "${ENTITLEMENTS_DIR}/helper-gpu.entitlements" ;;
		*) sign "${helper}" ;;
	esac
done < <(find "${FRAMEWORKS}" -maxdepth 1 -type d -name '*.app' -print0)

# The bundle's own executable is signed with the bundle, and the other programs beside it
# are signed on their own. GStreamer's plugin scanner only loads plugins to list them, so
# it takes no entitlements. The others open cameras and run GStreamer's pipelines, whose
# pixel routines are code that is generated as they run.
MAIN_PROGRAM="$(basename "${APP}" .app)"
while IFS= read -r -d '' program; do
	case "${program}" in
		*/gst-plugin-scanner) sign "${program}" ;;
		*) sign "${program}" "${ENTITLEMENTS_DIR}/Mikan.entitlements" ;;
	esac
done < <(find "${APP}/Contents/MacOS" -maxdepth 1 -type f ! -name "${MAIN_PROGRAM}" -print0)

sign "${APP}" "${ENTITLEMENTS_DIR}/Mikan.entitlements"
