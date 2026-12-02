#!/usr/bin/env bash
#
# Resolves every binary of the installed Linux tree and fails on a library that is not found,
# or that is found outside both the tree and the system. Meant to run inside the Steam Linux
# Runtime's Platform image, which holds what a player's machine gives a title and nothing
# else, so a library the release forgot to bundle fails here and not on that machine:
#
#   MIKAN_STEAMRT_IMAGE=platform tools/steamrt/run.sh tools/steamrt/check_platform.sh [tree]
#
# The tree defaults to dist/Linux64. NVIDIA's libraries are left out of the check: they
# depend on the NVIDIA driver's own libraries, which the runtime takes from the host.

set -euo pipefail

REPO_ROOT_PATH="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
TREE_PATH="$(cd "${1:-${REPO_ROOT_PATH}/dist/Linux64}" && pwd)"

failures=0
checked=0
while IFS= read -r -d '' file; do
	# ELF files only, by their first four bytes
	if [[ "$(head -c 4 "${file}" | od -An -c | tr -d ' ')" != "177ELF" ]]; then
		continue
	fi
	case "$(basename "${file}")" in
		libonnxruntime_providers_cuda.so | libonnxruntime_providers_tensorrt.so) continue ;;
		libcu*.so* | libnv*.so*) continue ;;
	esac
	checked=$((checked + 1))
	# ldd prints "not a dynamic executable" for a static one, which is not a failure
	resolved="$(ldd "${file}" 2>&1 || true)"
	unresolved="$(echo "${resolved}" | grep -E "not found" || true)"
	stray="$(echo "${resolved}" | awk '/=>/ {print $3}' | grep -E "^${REPO_ROOT_PATH}/" | grep -v -E "^${TREE_PATH}/" || true)"
	if [[ -n "${unresolved}" || -n "${stray}" ]]; then
		failures=$((failures + 1))
		echo "${file#"${TREE_PATH}"/}:"
		[[ -n "${unresolved}" ]] && echo "${unresolved}" | sed 's/^/  /'
		[[ -n "${stray}" ]] && echo "${stray}" | sed 's/^/  resolves outside the tree: /'
	fi
done < <(find "${TREE_PATH}" -type f -print0)

echo "check_platform: ${checked} binaries checked, ${failures} with unresolved libraries"
[[ "${failures}" -eq 0 ]]
