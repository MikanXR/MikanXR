# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

# LinuxRuntimeBundle.cmake
#
# Copies into the Linux install tree the libraries the editor needs and the Steam Linux
# Runtime does not carry, so the tree runs inside the runtime on any distro, and the ones
# the runtime carries under a name an ordinary distro does not install, so the tree also
# runs outside it. A release build turns it on, from the steamrt4 SDK container, whose
# copies of these libraries are the ones bundled:
#
#   tools/GenerateProjectFiles_Linux.sh -DMIKAN_BUNDLE_RUNTIME=ON
#
# It is off for a development build, which runs against the distro's own packages.
#
# Every bundled file is named in one of the two lists below, and nothing reaches the tree
# without being named. A library missing from a list does not fail the build. It fails
# tools/steamrt/check_platform.sh, which resolves every binary of the installed tree inside
# the runtime's Platform image.
#
# The libraries land beside the executables and the GStreamer plugins in gstreamer-1.0/
# under them. A distro's libraries carry no run path, so each bundled file is given one
# that has it look in the tree first: its own folder for a library, the folder above for a
# plugin. mikan-env.sh points GStreamer at the plugin folder.

option(MIKAN_BUNDLE_RUNTIME "Bundle the libraries the Steam Linux Runtime lacks into the install tree" OFF)

if(MIKAN_BUNDLE_RUNTIME AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
	find_program(PATCHELF_EXECUTABLE patchelf REQUIRED)

	set(MIKAN_BUNDLE_LIBRARY_DIR "/usr/lib/x86_64-linux-gnu"
		CACHE PATH "Where the libraries to bundle are read from")

	# By the name each is loaded under
	set(MIKAN_BUNDLED_LIBRARIES
		# The editor's own
		libhpdf-2.3.0.so
		liblua5.4.so.0
		libSDL2_ttf-2.0.so.0
		# CEF's accessibility bridge
		libatk-bridge-2.0.so.0
		libatspi.so.0
		# GStreamer's core, which the video plugins link
		libgstreamer-1.0.so.0
		libgstbase-1.0.so.0
		libgstapp-1.0.so.0
		libgstvideo-1.0.so.0
		libgstrtp-1.0.so.0
		libgstcuda-1.0.so.0
		# What those and the plugins below link in turn
		libgstallocators-1.0.so.0
		libgstaudio-1.0.so.0
		libgstcodecparsers-1.0.so.0
		libgstcodecs-1.0.so.0
		libgstgl-1.0.so.0
		libgstnet-1.0.so.0
		libgstpbutils-1.0.so.0
		libgstrtsp-1.0.so.0
		libgstsdp-1.0.so.0
		libgsttag-1.0.so.0
		liborc-0.4.so.0
		# The software H.264 codec behind openh264dec and openh264enc
		libopenh264.so.8
		# In the runtime, and under another version's name on Ubuntu and what derives
		# from it: the JPEG decoder of the V4L2 video plugin and of OpenCV
		libjpeg.so.62)

	# GStreamer loads these by element name at run time: the elements the video sources and
	# the RTP sender name in their pipelines, and what decodebin needs to get from an RTSP or
	# RTMP address to them. The FFmpeg plugin is left out on purpose, since it would bring a
	# distro FFmpeg and its codec libraries with it. openh264dec is the software decoder.
	set(MIKAN_BUNDLED_GSTREAMER_PLUGINS
		libgstcoreelements.so
		libgstapp.so
		libgsttypefindfunctions.so
		libgstplayback.so
		libgstvideoconvertscale.so
		libgstvideoparsersbad.so
		libgstrtp.so
		libgstrtpmanager.so
		libgstudp.so
		libgsttcp.so
		libgstrtsp.so
		libgstrtmp2.so
		libgstflv.so
		libgstnvcodec.so
		libgstopenh264.so)

	set(_bundle_gstreamer_dir "${MIKAN_ARCH_INSTALL_PATH}/gstreamer-1.0")

	foreach(_library IN LISTS MIKAN_BUNDLED_LIBRARIES)
		set(_source "${MIKAN_BUNDLE_LIBRARY_DIR}/${_library}")
		if(NOT EXISTS "${_source}")
			message(FATAL_ERROR "MIKAN_BUNDLE_RUNTIME: ${_source} is not on this machine")
		endif()
		# The name is a link to the versioned file. The file is installed under the name, since
		# the name is what the loader asks for.
		get_filename_component(_real "${_source}" REALPATH)
		install(FILES "${_real}" DESTINATION "${MIKAN_ARCH_INSTALL_PATH}" RENAME "${_library}")
		install(CODE "execute_process(COMMAND \"${PATCHELF_EXECUTABLE}\" --set-rpath \"\\$ORIGIN\"
			\"${MIKAN_ARCH_INSTALL_PATH}/${_library}\" COMMAND_ERROR_IS_FATAL ANY)")
	endforeach()

	foreach(_plugin IN LISTS MIKAN_BUNDLED_GSTREAMER_PLUGINS)
		set(_source "${MIKAN_BUNDLE_LIBRARY_DIR}/gstreamer-1.0/${_plugin}")
		if(NOT EXISTS "${_source}")
			message(FATAL_ERROR "MIKAN_BUNDLE_RUNTIME: ${_source} is not on this machine")
		endif()
		install(FILES "${_source}" DESTINATION "${_bundle_gstreamer_dir}")
		install(CODE "execute_process(COMMAND \"${PATCHELF_EXECUTABLE}\" --set-rpath \"\\$ORIGIN/..\"
			\"${_bundle_gstreamer_dir}/${_plugin}\" COMMAND_ERROR_IS_FATAL ANY)")
	endforeach()

	# GStreamer runs this helper to read each plugin's elements into its registry
	set(_scanner "${MIKAN_BUNDLE_LIBRARY_DIR}/gstreamer1.0/gstreamer-1.0/gst-plugin-scanner")
	if(NOT EXISTS "${_scanner}")
		message(FATAL_ERROR "MIKAN_BUNDLE_RUNTIME: ${_scanner} is not on this machine")
	endif()
	install(PROGRAMS "${_scanner}" DESTINATION "${_bundle_gstreamer_dir}")
	install(CODE "execute_process(COMMAND \"${PATCHELF_EXECUTABLE}\" --set-rpath \"\\$ORIGIN/..\"
		\"${_bundle_gstreamer_dir}/gst-plugin-scanner\" COMMAND_ERROR_IS_FATAL ANY)")
endif()
