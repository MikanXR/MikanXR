#!/usr/bin/env bash
# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

#
# Prints the stack of every thread in a crash minidump written on Linux or macOS, with
# function names and source lines.
#
#   tools/symbolize_minidump.sh <report.dmp> [symbols folder]
#
# The symbols folder defaults to dist/symbols/Linux64, or dist/symbols/MacArm64 on macOS,
# which the install step fills. It has to hold the symbol files of the exact build that
# wrote the dump: a frame from any other build prints as a bare address.

set -euo pipefail

REPO_ROOT_PATH="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
STACKWALK="${REPO_ROOT_PATH}/deps/breakpad/bin/minidump_stackwalk"

if [[ $# -lt 1 || $# -gt 2 ]]; then
	echo "Usage: $0 <report.dmp> [symbols folder]" >&2
	exit 2
fi

if [[ "$(uname -s)" == "Darwin" ]]; then
	ARCH_LABEL="MacArm64"
else
	ARCH_LABEL="Linux64"
fi

DUMP_PATH="$1"
SYMBOLS_PATH="${2:-${REPO_ROOT_PATH}/dist/symbols/${ARCH_LABEL}}"

if [[ ! -x "${STACKWALK}" ]]; then
	echo "minidump_stackwalk was not found at ${STACKWALK}. Run the setup script." >&2
	exit 1
fi
if [[ ! -d "${SYMBOLS_PATH}" ]]; then
	echo "No symbols folder at ${SYMBOLS_PATH}. Run cmake --install build, or name one." >&2
	exit 1
fi

# The tool reports each symbol file it loads on stderr, which buries the stack
"${STACKWALK}" "${DUMP_PATH}" "${SYMBOLS_PATH}" 2>/dev/null
