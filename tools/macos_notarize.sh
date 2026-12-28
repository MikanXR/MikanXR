#!/usr/bin/env bash
# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

# Sends a signed application bundle to Apple's notary service, staples the ticket it comes
# back with to the bundle, and checks that Gatekeeper accepts the result. With a second
# argument, the libraries of that folder are sent as a submission of their own.
#
# Usage: tools/macos_notarize.sh <path to Mikan.app> [<folder of .dylib files>]
#
# The bundle and the libraries have to be signed for a release first, which
# MIKAN_CODESIGN_RELEASE=1 makes tools/macos_sign_bundle.sh do. A library holds no ticket,
# so Gatekeeper asks Apple about one the first time it is loaded.
#
# The App Store Connect API key the service is called with comes from the environment:
#   MIKAN_NOTARY_KEY        path of the key's .p8 file
#   MIKAN_NOTARY_KEY_ID     the key's id
#   MIKAN_NOTARY_ISSUER_ID  the issuer id of the team the key belongs to

set -euo pipefail

APP="${1:?usage: macos_notarize.sh <path to the .app> [<folder of .dylib files>]}"
LIBRARIES="${2:-}"
: "${MIKAN_NOTARY_KEY:?MIKAN_NOTARY_KEY is not set}"
: "${MIKAN_NOTARY_KEY_ID:?MIKAN_NOTARY_KEY_ID is not set}"
: "${MIKAN_NOTARY_ISSUER_ID:?MIKAN_NOTARY_ISSUER_ID is not set}"

SCRATCH="$(mktemp -d)"
trap 'rm -rf "${SCRATCH}"' EXIT

notarytool() {
	xcrun notarytool "$@" \
		--key "${MIKAN_NOTARY_KEY}" \
		--key-id "${MIKAN_NOTARY_KEY_ID}" \
		--issuer "${MIKAN_NOTARY_ISSUER_ID}"
}

# Sends one zip and waits for the verdict. The service's log names each binary it refused
# and why, so it is printed whatever the verdict.
submit() {
	local archive="$1"
	local result="${SCRATCH}/result.json"
	echo "Submitting $(basename "${archive}")"
	notarytool submit "${archive}" --wait --output-format json > "${result}" || true
	local submission status
	submission="$(plutil -extract id raw "${result}" 2> /dev/null || true)"
	status="$(plutil -extract status raw "${result}" 2> /dev/null || true)"
	if [[ -z "${submission}" ]]; then
		echo "error: the notary service took no submission" >&2
		cat "${result}" >&2
		exit 1
	fi
	notarytool log "${submission}" || true
	if [[ "${status}" != "Accepted" ]]; then
		echo "error: the notary service answered \"${status}\" for $(basename "${archive}")" >&2
		exit 1
	fi
}

ditto -c -k --keepParent "${APP}" "${SCRATCH}/$(basename "${APP}" .app).zip"
submit "${SCRATCH}/$(basename "${APP}" .app).zip"

xcrun stapler staple "${APP}"
xcrun stapler validate "${APP}"
spctl --assess --type execute --verbose=2 "${APP}"

if [[ -n "${LIBRARIES}" ]]; then
	mkdir "${SCRATCH}/libraries"
	find "${LIBRARIES}" -maxdepth 1 -type f -name '*.dylib' -exec cp {} "${SCRATCH}/libraries/" \;
	ditto -c -k --keepParent "${SCRATCH}/libraries" "${SCRATCH}/libraries.zip"
	submit "${SCRATCH}/libraries.zip"
fi
