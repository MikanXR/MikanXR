# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

## MikanAudio Static Library
## ==========================
## Audio stem recording: the WAV/RF64 stem writer, the rule that aligns timestamped
## capture buffers to plate time, the stem kinds and labels, the stem recorder and its
## segments, the platform capture backend behind AudioCapture.h, the device lists read on
## a thread, and the peak measure, meter ballistics and level monitor of a dB meter per
## source. No Editor/ECS dependencies - only the logger from MikanCoreApp.

MESSAGE(STATUS "Generating MikanAudio Static Library")

file(GLOB MIKAN_AUDIO_HEADER
	"${CMAKE_CURRENT_LIST_DIR}/Public/*.h"
)

file(GLOB MIKAN_AUDIO_PRIVATE_SRC
	"${CMAKE_CURRENT_LIST_DIR}/Private/*.h"
	"${CMAKE_CURRENT_LIST_DIR}/Private/*.cpp"
)

# One capture backend per platform: the Windows audio API on Windows, and one that
# lists no devices and opens no stream elsewhere
if(WIN32)
	list(REMOVE_ITEM MIKAN_AUDIO_PRIVATE_SRC "${CMAKE_CURRENT_LIST_DIR}/Private/AudioCaptureUnavailable.cpp")
	# windows.h and the device API headers stay out of the merged translation units
	set_source_files_properties("${CMAKE_CURRENT_LIST_DIR}/Private/AudioCaptureWasapi.cpp"
		PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
else()
	list(REMOVE_ITEM MIKAN_AUDIO_PRIVATE_SRC "${CMAKE_CURRENT_LIST_DIR}/Private/AudioCaptureWasapi.cpp")
endif()

source_group("Public"  FILES ${MIKAN_AUDIO_HEADER})
source_group("Private" FILES ${MIKAN_AUDIO_PRIVATE_SRC})

add_library(MikanAudio STATIC ${MIKAN_AUDIO_HEADER} ${MIKAN_AUDIO_PRIVATE_SRC})

target_include_directories(MikanAudio
	PUBLIC  ${CMAKE_CURRENT_LIST_DIR}/Public
	PRIVATE ${CMAKE_CURRENT_LIST_DIR}/Private
			${MIKAN_LIBRARIES_DIR}/MikanCoreApp/Public
			${LOCKFREEQUEUE_INCLUDE_DIR}
)

target_link_libraries(MikanAudio
	PRIVATE MikanCoreApp
)

if(WIN32)
	target_link_libraries(MikanAudio PRIVATE ole32 avrt)
endif()

set_target_properties(MikanAudio PROPERTIES FOLDER MikanLibraries)
