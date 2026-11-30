# Step into the subdirectories
MESSAGE(STATUS "Stepping into fast_obj")
add_subdirectory(fast_obj)
set_target_properties(fast_obj_lib PROPERTIES FOLDER ThirdParty)

# glad, the OpenGL loader on Linux. A shared library, so every module that calls OpenGL
# reads the one set of entry points that a single load fills in.
if(UNIX AND NOT APPLE)
  MESSAGE(STATUS "Adding glad")
  add_library(glad SHARED glad/src/gl.c)
  target_include_directories(glad PUBLIC glad/include)
  target_compile_definitions(glad PRIVATE GLAD_API_CALL_EXPORT_BUILD)
  set_target_properties(glad PROPERTIES FOLDER ThirdParty)
  install(TARGETS glad
      LIBRARY DESTINATION ${MIKAN_ARCH_INSTALL_PATH})
endif()

MESSAGE(STATUS "Stepping into IxWebSocket")
add_subdirectory(IXWebSocket)
set_target_properties(ixwebsocket PROPERTIES FOLDER ThirdParty)
# IxWebSocket's sources shadow locals, which the project's warning level reports
if(MSVC)
  target_compile_options(ixwebsocket PRIVATE /wd4456)
endif()

# CEF libcef_dll_wrapper
if(DEFINED CEF_ROOT)
    MESSAGE(STATUS "Stepping into CEF libcef_dll_wrapper")
    # Normalize CEF_ROOT path
    file(TO_CMAKE_PATH "${CEF_ROOT}" CEF_ROOT)
    # Set CMAKE_MODULE_PATH for CEF
    set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} "${CEF_ROOT}/cmake")
    # Override CEF's default /MT runtime with /MD to match Mikan's dynamic CRT.
    # CEF_RUNTIME_LIBRARY_FLAG is a CACHE string consumed by cef_variables.cmake before
    # libcef_dll_wrapper is configured, so setting it here (with FORCE) propagates correctly.
    if(MSVC)
        set(CEF_RUNTIME_LIBRARY_FLAG "/MD" CACHE STRING "Use dynamic CRT to match Mikan" FORCE)
    endif()
    # CEF defaults to /Zi, which writes a shared PDB the compiler serializes on. Mikan
    # builds everything else with /Z7 (Environment.cmake) so sccache can cache the object
    # files and unity builds stay correct, so override CEF's flag the same way.
    if(MSVC)
        set(CEF_DEBUG_INFO_FLAG "/Z7" CACHE STRING "Embed debug info so sccache and unity builds work" FORCE)
    endif()
    # Find CEF package
    find_package(CEF REQUIRED)
    # Add libcef_dll_wrapper
    add_subdirectory(${CEF_ROOT}/libcef_dll ${CMAKE_CURRENT_BINARY_DIR}/libcef_dll_wrapper)
    set_target_properties(libcef_dll_wrapper PROPERTIES FOLDER ThirdParty)
endif()