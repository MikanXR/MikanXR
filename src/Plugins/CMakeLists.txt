# SPDX-AI-Disclosure: ai-assisted
# SPDX-AI-Provider: Anthropic

# Step into the subdirectories
if(MIKAN_GSTREAMER_ENABLED)
  MESSAGE(STATUS "Stepping into MikanGStreamerVideo")
  add_subdirectory(MikanGStreamerVideo)
endif()
# MikanARKitVideo additionally needs the CUDA Toolkit - see cmake/ThirdParty.cmake.
if(MIKAN_WITH_ARKIT_VIDEO)
  MESSAGE(STATUS "Stepping into MikanARKitVideo")
  add_subdirectory(MikanARKitVideo)
endif()
# MikanRemoteClient additionally needs libdatachannel and MikanTap - see cmake/ThirdParty.cmake.
if(MIKAN_REMOTE_CLIENT_ENABLED)
  MESSAGE(STATUS "Stepping into MikanRemoteClient")
  add_subdirectory(MikanRemoteClient)
endif()
# OpenVR has no library for Apple silicon, so macOS has no SteamVR plugin
if(NOT APPLE)
  MESSAGE(STATUS "Stepping into MikanSteamVR")
  add_subdirectory(MikanSteamVR)
endif()
# Media Foundation is the Windows USB camera backend. Without the plugin the editor reports
# the module as failed to load and runs with no USB video sources.
if(WIN32)
  MESSAGE(STATUS "Stepping into MikanWMFVideo")
  add_subdirectory(MikanWMFVideo)
endif()
# V4L2 is the Linux USB camera backend, loaded there in MikanWMFVideo's place.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  MESSAGE(STATUS "Stepping into MikanV4L2Video")
  add_subdirectory(MikanV4L2Video)
endif()
# AVFoundation is the macOS USB camera backend, loaded there in MikanWMFVideo's place.
if(APPLE)
  MESSAGE(STATUS "Stepping into MikanAVFVideo")
  add_subdirectory(MikanAVFVideo)
endif()
