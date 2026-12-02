#!/usr/bin/env bash
#
# Runs a command inside the steamrt4 SDK container with this checkout mounted at its own
# path, building the image first when it is missing or its definition changed.
#
#   tools/steamrt/run.sh <command> [arguments]
#   tools/steamrt/run.sh bash                 an interactive shell
#   MIKAN_STEAMRT_IMAGE=platform tools/steamrt/run.sh <command>
#                                             the Platform image, which is what a player's
#                                             machine runs a title in, with nothing added
#
# The container gets build/, deps/, and dist/ of its own. Each is a folder under
# build-steamrt/ on the host, mounted over the checkout's folder of that name, so nothing
# inside the container needs a different path and the host's own trees are untouched.
# The container's home folder is kept there too, which is where ccache, NuGet, and
# GStreamer keep their caches from one run to the next.

set -euo pipefail

REPO_ROOT_PATH="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
DEFINITION_PATH="${REPO_ROOT_PATH}/tools/steamrt"
STEAMRT_BUILD="$(sed -n 's/^ARG steamrt_build=//p' "${DEFINITION_PATH}/Dockerfile")"
HOST_TREES_PATH="${REPO_ROOT_PATH}/build-steamrt"

if [[ "${MIKAN_STEAMRT_IMAGE:-sdk}" == "platform" ]]; then
	IMAGE="registry.gitlab.steamos.cloud/steamrt/steamrt4/platform:${STEAMRT_BUILD}"
else
	# Tagged by the definition's content, so an edit to either file builds a new image
	DEFINITION_HASH="$(cat "${DEFINITION_PATH}/Dockerfile" "${DEFINITION_PATH}/provision.sh" | sha256sum | cut -c1-12)"
	IMAGE="mikan-steamrt4:${DEFINITION_HASH}"
	if ! podman image exists "${IMAGE}"; then
		podman build -t "${IMAGE}" "${DEFINITION_PATH}"
	fi
fi

mkdir -p "${HOST_TREES_PATH}/build" "${HOST_TREES_PATH}/deps" "${HOST_TREES_PATH}/dist" "${HOST_TREES_PATH}/home"

TTY_ARGS=()
if [[ -t 0 && -t 1 ]]; then
	TTY_ARGS=(-it)
fi

# keep-id maps the host user to itself inside, so what the build writes is owned by that
# user on the host
# MIKAN_STEAMRT_PODMAN_ARGS adds arguments to podman run, e.g. --memory=8g on a small machine
# shellcheck disable=SC2086
exec podman run --rm "${TTY_ARGS[@]}" ${MIKAN_STEAMRT_PODMAN_ARGS:-} \
	--userns=keep-id \
	-v "${REPO_ROOT_PATH}:${REPO_ROOT_PATH}" \
	-v "${HOST_TREES_PATH}/build:${REPO_ROOT_PATH}/build" \
	-v "${HOST_TREES_PATH}/deps:${REPO_ROOT_PATH}/deps" \
	-v "${HOST_TREES_PATH}/dist:${REPO_ROOT_PATH}/dist" \
	-v "${HOST_TREES_PATH}/home:/home/steamrt" -e HOME=/home/steamrt \
	-w "${REPO_ROOT_PATH}" \
	"${IMAGE}" "$@"
