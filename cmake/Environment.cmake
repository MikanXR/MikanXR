# SPDX-AI-Disclosure: ai-assisted
# SPDX-AI-Provider: Anthropic

LIST(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/cmake")
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(CheckCXXCompilerFlag)
include(CheckCXXSourceCompiles)

# Whether this tree compiles against libc++ where the platform's own runtime is another one.
# Keyed on the runtime, not the compiler: clang uses the distro's libstdc++ unless told
# otherwise, and it is the runtime a prebuilt C++ library has to match. On macOS libc++ is
# the platform's runtime and every dependency is built against it, so the answer is no.
if (APPLE)
  set(MIKAN_CXX_RUNTIME_LIBCXX FALSE)
else()
check_cxx_source_compiles("
#include <version>
#ifndef _LIBCPP_VERSION
#error not libc++
#endif
int main() { return 0; }
" MIKAN_CXX_RUNTIME_LIBCXX)
endif()

set_property(GLOBAL PROPERTY USE_FOLDERS ON)

# Shared architecture label used for install folder locations
if (${CMAKE_C_SIZEOF_DATA_PTR} EQUAL 8)
    set(BITNESS "64")
    if(${CMAKE_SYSTEM_NAME} MATCHES "Windows")
        set(ARCH_LABEL "Win64")
    elseif(${CMAKE_SYSTEM_NAME} MATCHES "Darwin")
        set(ARCH_LABEL "MacArm64")
    else()
        set(ARCH_LABEL "Linux64")
    endif()
else()
    set(BITNESS "32")
    if(${CMAKE_SYSTEM_NAME} MATCHES "Windows")
        set(ARCH_LABEL "Win32")
    elseif(${CMAKE_SYSTEM_NAME} MATCHES "Darwin")
        set(ARCH_LABEL "OSX32")
    else()
        set(ARCH_LABEL "Linux32")
    endif()
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  message(STATUS "Setting build type to 'Release' as none was specified.")
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Choose the type of build." FORCE)
  set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS "Debug" "Release"
    "MinSizeRel" "RelWithDebInfo")
endif()
string(TOUPPER "${CMAKE_BUILD_TYPE}" U_CMAKE_BUILD_TYPE)

if (CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  # Quench annoying deprecation warnings when compiling GLFW on OSX
  set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wno-deprecated-declarations")
endif()

if (MSVC)
  # Disable annoying MSVC warnings (all targets)
  add_definitions(/D "_CRT_SECURE_NO_WARNINGS")
  add_definitions(/D "_SILENCE_CXX17_CODECVT_HEADER_DEPRECATION_WARNING")

  # Prevent Windows.h from defining min/max macros that conflict with std::min/std::max
  add_definitions(/D "NOMINMAX")

  # Parallel build on MSVC (all targets)
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /MP")

  if (NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /arch:SSE2")
  endif()

  # Release keeps full symbols so crash minidumps symbolicate. /Z7 rather than /Zi
  # because sccache and unity builds need the debug info embedded in the object files.
  # /OPT:REF and /OPT:ICF keep the optimized code identical to a plain Release link,
  # which /DEBUG would otherwise turn off.
  #
  # These are directory-scoped options rather than additions to CMAKE_CXX_FLAGS_RELEASE
  # because cmake/cef_variables.cmake clears CMAKE_CXX_FLAGS_RELEASE under Ninja in the
  # scope where find_package(CEF) runs.
  # The COMPILE_LANGUAGE guard keeps /Z7 off the C# projects, whose compiler rejects it.
  add_compile_options($<$<AND:$<CONFIG:Release>,$<COMPILE_LANGUAGE:C,CXX>>:/Z7>)
  add_link_options($<$<CONFIG:Release>:/DEBUG:FULL>)
  add_link_options($<$<CONFIG:Release>:/OPT:REF>)
  add_link_options($<$<CONFIG:Release>:/OPT:ICF>)
endif()

# Release keeps full debug info on Linux and macOS too, so a crash minidump symbolicates. The install
# step turns it into symbol files and strips the installed binaries. Directory-scoped for
# the reason given above.
#
# DWARF 4 rather than the compiler's default of 5: Breakpad's dump_syms does not read the
# version 5 range lists, and drops every function the optimizer split into a hot and a
# cold part, which leaves those frames of a stack without a source line.
if (CMAKE_SYSTEM_NAME STREQUAL "Linux" OR APPLE)
  add_compile_options($<$<AND:$<CONFIG:Release>,$<COMPILE_LANGUAGE:C,CXX>>:-gdwarf-4>)
endif()

# Compile with compiler warnings turned on
if(MSVC)
  if(CMAKE_CXX_FLAGS MATCHES "/W[0-4]")
    string(REGEX REPLACE "/W[0-4]" "/W4" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
  else()
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /W4")
  endif()
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /wd4244 /wd4100 /wd4201 /wd4189 /wd4245 /wd4838 /wd4702")
endif()