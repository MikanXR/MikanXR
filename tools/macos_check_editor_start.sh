#!/usr/bin/env bash
# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

# Starts an installed editor, waits for its automation server, captures the main window, and
# quits. A startup that dies or never answers fails, with the editor's log in the output.
# The three video plugins have to come up: the two that use GStreamer on the copy in the
# bundle, and the camera one, with or without a camera and camera access.
#
# Usage: tools/macos_check_editor_start.sh <path to Mikan.app>
#
# The editor is run away from the repository, so it finds only what its bundle carries.

set -uo pipefail

APP="$(cd "${1:?usage: macos_check_editor_start.sh <path to the .app>}" && pwd)"
ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
EDITOR_LOG="${HOME}/Documents/MikanXR/MikanXR.log"
SCRATCH="$(mktemp -d)"
trap 'rm -rf "${SCRATCH}"' EXIT

cd "${SCRATCH}"
"${APP}/Contents/MacOS/Mikan" -automationServer > editor.out 2>&1 &
editor_pid=$!

automate() { python3 "${ROOT_DIR}/tools/automate.py" "$@"; }
show_log() {
	echo "===== editor output ====="
	cat editor.out || true
	echo "===== MikanXR.log ====="
	cat "${EDITOR_LOG}" 2> /dev/null || true
}

started=false
for attempt in $(seq 1 60); do
	if automate "app info" > /dev/null 2>&1; then
		started=true
		break
	fi
	if ! kill -0 "${editor_pid}" 2> /dev/null; then
		break
	fi
	sleep 2
done
if [[ "${started}" != "true" ]]; then
	echo "The editor did not start"
	show_log
	kill "${editor_pid}" 2> /dev/null || true
	exit 1
fi
automate "app info" "window list" "screenshot window 0 ${SCRATCH}/mikan_window.png"

# The three video device managers load on worker threads, so their lines are waited for
# before the editor is told to quit
managers_ready=false
missing_manager=""
for attempt in $(seq 1 30); do
	managers_ready=true
	for manager in "Network video device manager is ready" "ARKit video device manager is ready" "USB video device manager is ready"; do
		if ! grep -q "${manager}" "${EDITOR_LOG}"; then
			managers_ready=false
			missing_manager="${manager}"
		fi
	done
	if [[ "${managers_ready}" == "true" ]]; then
		break
	fi
	sleep 1
done

automate "app quit"
if ! wait "${editor_pid}"; then
	echo "The editor did not exit cleanly"
	show_log
	exit 1
fi
if [[ ! -s "${SCRATCH}/mikan_window.png" ]]; then
	echo "The editor wrote no picture of its window"
	show_log
	exit 1
fi
if [[ "${managers_ready}" != "true" ]]; then
	echo "Missing from the editor's log: ${missing_manager}"
	show_log
	exit 1
fi
grep "GlGraphicsContext::startup" "${EDITOR_LOG}" || true
