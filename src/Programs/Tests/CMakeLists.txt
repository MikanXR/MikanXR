# SPDX-AI-Disclosure: ai-assisted
# SPDX-AI-Provider: Anthropic

# Step into the subdirectories
# The C++ client test needs a shared texture transport to write through
if(WIN32 OR MIKAN_PIPEWIRE_FOUND OR MIKAN_SYPHON_FOUND)
  MESSAGE(STATUS "Stepping into MikanClientTestCPP")
  add_subdirectory(MikanClientTestCPP)
else()
  MESSAGE(STATUS "Skipping MikanClientTestCPP (no shared texture transport)")
endif()
# The C# client test is built by the dotnet CLI, and like the C++ one it needs a shared
# texture transport to write through
if(NOT DOTNET_EXECUTABLE)
  MESSAGE(STATUS "Skipping MikanClientTestCSharp (no dotnet SDK found)")
elseif(WIN32 OR MIKAN_PIPEWIRE_FOUND OR MIKAN_SYPHON_FOUND)
  MESSAGE(STATUS "Stepping into MikanClientTestCSharp")
  add_subdirectory(MikanClientTestCSharp)
else()
  MESSAGE(STATUS "Skipping MikanClientTestCSharp (no shared texture transport)")
endif()
if(MIKAN_PIPEWIRE_FOUND OR MIKAN_SYPHON_FOUND)
  MESSAGE(STATUS "Stepping into SharedTextureTest")
  add_subdirectory(SharedTextureTest)
endif()
# Spout exists on Windows only
if(WIN32)
  MESSAGE(STATUS "Stepping into SpoutTestSender")
  add_subdirectory(SpoutTestSender)
endif()
MESSAGE(STATUS "Stepping into UnitTests")
add_subdirectory(UnitTests)
# ClientSdkConsumer is deliberately not stepped into: it is a standalone project that
# builds against the installed client SDK rather than the source tree.