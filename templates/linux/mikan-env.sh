# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

# Sourced by mikan.sh and mikancmd.sh before they start a program of this folder.
#
# The programs find resources/ from the working directory, so they run from this folder.
# Where the folder carries its own GStreamer plugins (a release build does, since the Steam
# Linux Runtime has no GStreamer), GStreamer is pointed at them and away from the system's,
# whose plugins would be built against other library versions.

MIKAN_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "${MIKAN_ROOT}"

if [ -d "${MIKAN_ROOT}/gstreamer-1.0" ]; then
	export GST_PLUGIN_SYSTEM_PATH_1_0="${MIKAN_ROOT}/gstreamer-1.0"
	export GST_PLUGIN_PATH_1_0=""
	export GST_PLUGIN_SCANNER_1_0="${MIKAN_ROOT}/gstreamer-1.0/gst-plugin-scanner"
	# A registry of its own, so the bundled plugins and the system's never share a cache
	export GST_REGISTRY_1_0="${XDG_CACHE_HOME:-${HOME}/.cache}/Mikan/gstreamer-registry.bin"
fi
