## Mikan Interprocess DLL
## =======================

MESSAGE(STATUS "Generating Mikan Shared Texture DLL Project")

file(GLOB MIKAN_SHARED_TEXTURE_PRIVATE_SRC
    "${CMAKE_CURRENT_LIST_DIR}/Private/*.h"
    "${CMAKE_CURRENT_LIST_DIR}/Private/*.cpp"
)

file(GLOB MIKAN_SHARED_TEXTURE_SPOUT2_DX_SRC
    "${CMAKE_CURRENT_LIST_DIR}/Private/SpoutDX/*.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/Private/SpoutDX/*.h"
)

file(GLOB MIKAN_SHARED_TEXTURE_SPOUT2_GL_SRC
    "${CMAKE_CURRENT_LIST_DIR}/Private/SpoutGL/*.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/Private/SpoutGL/*.h"
)

file(GLOB MIKAN_SHARED_TEXTURE_PIPEWIRE_SRC
    "${CMAKE_CURRENT_LIST_DIR}/Private/PipeWire/*.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/Private/PipeWire/*.h"
)

# Objective-C++, built where Syphon is found
file(GLOB MIKAN_SHARED_TEXTURE_SYPHON_SRC
    "${CMAKE_CURRENT_LIST_DIR}/Private/Syphon*.mm"
    "${CMAKE_CURRENT_LIST_DIR}/Private/Syphon/*.mm"
    "${CMAKE_CURRENT_LIST_DIR}/Private/Syphon/*.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/Private/Syphon/*.h"
)

file(GLOB MIKAN_SHARED_TEXTURE_PUBLIC
    "${CMAKE_CURRENT_LIST_DIR}/Public/*.h"
)

# The writer backends are Spout over DirectX shared handles on Windows, PipeWire video nodes
# where PipeWire is found, and Syphon servers where Syphon is. A factory no backend is built
# for comes from one file that reports the transport unavailable.
set(MIKAN_SHARED_TEXTURE_UNAVAILABLE_SRC
    "${CMAKE_CURRENT_LIST_DIR}/Private/UnavailableTextureWriter.cpp"
)
if (WIN32)
  list(REMOVE_ITEM MIKAN_SHARED_TEXTURE_PRIVATE_SRC ${MIKAN_SHARED_TEXTURE_UNAVAILABLE_SRC})
else()
  file(GLOB MIKAN_SHARED_TEXTURE_SPOUT_WRITER_SRC
      "${CMAKE_CURRENT_LIST_DIR}/Private/Spout*TextureWriter.cpp"
      "${CMAKE_CURRENT_LIST_DIR}/Private/SharedTextureWriterBackend.cpp"
  )
  list(REMOVE_ITEM MIKAN_SHARED_TEXTURE_PRIVATE_SRC ${MIKAN_SHARED_TEXTURE_SPOUT_WRITER_SRC})
  set(MIKAN_SHARED_TEXTURE_SPOUT2_DX_SRC "")
endif()

# PipeWire and Syphon have a receiver here. A Spout sender is opened through Spout's own
# library, by whoever reads it.
file(GLOB MIKAN_SHARED_TEXTURE_PIPEWIRE_WRITER_SRC
    "${CMAKE_CURRENT_LIST_DIR}/Private/PipeWire*TextureWriter.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/Private/PipeWireTextureReceiver.cpp"
)
if (MIKAN_PIPEWIRE_FOUND OR MIKAN_SYPHON_FOUND)
  list(REMOVE_ITEM MIKAN_SHARED_TEXTURE_PRIVATE_SRC
      "${CMAKE_CURRENT_LIST_DIR}/Private/UnavailableTextureReceiver.cpp")
endif()
if (NOT MIKAN_PIPEWIRE_FOUND)
  list(REMOVE_ITEM MIKAN_SHARED_TEXTURE_PRIVATE_SRC ${MIKAN_SHARED_TEXTURE_PIPEWIRE_WRITER_SRC})
  set(MIKAN_SHARED_TEXTURE_PIPEWIRE_WRITER_SRC "")
  set(MIKAN_SHARED_TEXTURE_PIPEWIRE_SRC "")
  if (NOT WIN32 AND NOT MIKAN_SYPHON_FOUND)
    # The depth packer is OpenGL alone, and is built wherever an OpenGL writer is
    set(MIKAN_SHARED_TEXTURE_SPOUT2_GL_SRC "")
  endif()
endif()
if (NOT MIKAN_SYPHON_FOUND)
  set(MIKAN_SHARED_TEXTURE_SYPHON_SRC "")
endif()

file(GLOB MIKAN_SHARED_TEXTURE_LIBRARY_SRC
    ${MIKAN_SHARED_TEXTURE_PUBLIC}
    ${MIKAN_SHARED_TEXTURE_PRIVATE_SRC}
    ${MIKAN_SHARED_TEXTURE_SPOUT2_DX_SRC}
    ${MIKAN_SHARED_TEXTURE_SPOUT2_GL_SRC}
    ${MIKAN_SHARED_TEXTURE_PIPEWIRE_SRC}
    ${MIKAN_SHARED_TEXTURE_SYPHON_SRC}
    ${VOLK_SOURCE}
)

# Required core libraries on various platforms
set(GL_PLATFORM_LIBRARIES "")
if (WIN32) 
  list(APPEND GL_PLATFORM_LIBRARIES opengl32 )
elseif (APPLE)
  find_library(opengl_library OpenGL)
  list(APPEND GL_PLATFORM_LIBRARIES ${opengl_library})
elseif(CMAKE_SYSTEM MATCHES "Linux")
  list(APPEND GL_PLATFORM_LIBRARIES GL)
endif()

# One writer backend per graphics API. Each pulls in its own API's headers, so they are kept out
# of the unity build that would otherwise merge OpenGL, Direct3D and Vulkan into one translation
# unit and put their header ordering back in conflict.
set(MIKAN_SHARED_TEXTURE_WRITER_BACKEND_SRC
    "${CMAKE_CURRENT_LIST_DIR}/Private/SpoutOpenGLTextureWriter.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/Private/SpoutDX11TextureWriter.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/Private/SpoutDX12TextureWriter.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/Private/SpoutVulkanTextureWriter.cpp"
)

# Remove problematic files from the unity builds (header file inclusion ordering issues)
set_source_files_properties(${MIKAN_SHARED_TEXTURE_SPOUT2_DX_SRC} PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
set_source_files_properties(${MIKAN_SHARED_TEXTURE_SPOUT2_GL_SRC} PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
set_source_files_properties(${MIKAN_SHARED_TEXTURE_WRITER_BACKEND_SRC} PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
set_source_files_properties(${MIKAN_SHARED_TEXTURE_PIPEWIRE_WRITER_SRC} PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
# The PipeWire and SPA headers are C headers whose macros a merged translation unit trips over
set_source_files_properties(${MIKAN_SHARED_TEXTURE_PIPEWIRE_SRC} PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
set_source_files_properties(${VOLK_SOURCE} PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
# The Syphon and Cocoa headers are Objective-C, which a merged C++ translation unit cannot hold
set_source_files_properties(${MIKAN_SHARED_TEXTURE_SYPHON_SRC} PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
source_group("Public" FILES ${MIKAN_SHARED_TEXTURE_PUBLIC})
source_group("Private" FILES ${MIKAN_SHARED_TEXTURE_PRIVATE_SRC})
source_group("Private\\SpoutDX" FILES ${MIKAN_SHARED_TEXTURE_SPOUT2_DX_SRC})
source_group("Private\\SpoutGL" FILES ${MIKAN_SHARED_TEXTURE_SPOUT2_GL_SRC})
source_group("Private\\PipeWire" FILES ${MIKAN_SHARED_TEXTURE_PIPEWIRE_SRC})
source_group("Private\\Syphon" FILES ${MIKAN_SHARED_TEXTURE_SYPHON_SRC})

list(APPEND MIKAN_SHARED_TEXTURE_INCL_DIRS
  ${CMAKE_CURRENT_LIST_DIR}/Public
  ${CMAKE_CURRENT_LIST_DIR}/Private
  ${CMAKE_CURRENT_LIST_DIR}/Private/SpoutDX
  ${CMAKE_CURRENT_LIST_DIR}/Private/SpoutGL
  ${MIKAN_GL_INCLUDE_DIRS}
  ${SPOUT2_INCLUDE_DIRS}
  ${VULKAN_HEADERS_INCLUDE_DIR}
  ${VOLK_DIR}
  ${LOCKFREEQUEUE_INCLUDE_DIR})

list(APPEND MIKAN_INTERPROCESS_REQ_LIBS
  ${GL_PLATFORM_LIBRARIES}
  ${MIKAN_GL_LIBRARIES}
  ${SPOUT2_LIBRARIES})

add_library(MikanSharedTexture SHARED ${MIKAN_SHARED_TEXTURE_LIBRARY_SRC})
target_include_directories(MikanSharedTexture PRIVATE ${MIKAN_SHARED_TEXTURE_INCL_DIRS})
target_link_libraries(MikanSharedTexture PRIVATE ${MIKAN_INTERPROCESS_REQ_LIBS})
set_target_properties(MikanSharedTexture PROPERTIES FOLDER MikanLibraries)
set_target_properties(MikanSharedTexture PROPERTIES CXX_VISIBILITY_PRESET hidden)
set_target_properties(MikanSharedTexture PROPERTIES C_VISIBILITY_PRESET hidden)
target_compile_definitions(MikanSharedTexture PRIVATE MIKAN_SHAREDTEXTURE_EXPORTS VK_NO_PROTOTYPES)
if (WIN32)
  target_compile_definitions(MikanSharedTexture PRIVATE VK_USE_PLATFORM_WIN32_KHR)
endif()
if (MIKAN_PIPEWIRE_FOUND)
  target_compile_definitions(MikanSharedTexture PRIVATE MIKAN_SHARED_TEXTURE_PIPEWIRE)
  target_link_libraries(MikanSharedTexture PRIVATE
    PkgConfig::PIPEWIRE PkgConfig::GBM PkgConfig::LIBDRM OpenGL::EGL ${CMAKE_DL_LIBS})
endif()

if (MIKAN_SYPHON_FOUND)
  target_compile_definitions(MikanSharedTexture PRIVATE MIKAN_SHARED_TEXTURE_SYPHON GL_SILENCE_DEPRECATION)
  target_include_directories(MikanSharedTexture PRIVATE ${SYPHON_INCLUDE_DIRS})
  # Syphon is a static library here, so its frameworks are linked by what links it
  target_link_libraries(MikanSharedTexture PRIVATE ${SYPHON_LIBRARIES}
    "-framework Cocoa" "-framework Metal" "-framework IOSurface" "-framework QuartzCore")
  set_target_properties(MikanSharedTexture PROPERTIES OBJCXX_VISIBILITY_PRESET hidden)
  file(GLOB MIKAN_SHARED_TEXTURE_SYPHON_OBJCXX_SRC
      "${CMAKE_CURRENT_LIST_DIR}/Private/Syphon*.mm"
      "${CMAKE_CURRENT_LIST_DIR}/Private/Syphon/*.mm")
  set_source_files_properties(${MIKAN_SHARED_TEXTURE_SYPHON_OBJCXX_SRC} PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
endif()

# Install - copy runtime dependencies to dist folder (for release)
IF(${CMAKE_SYSTEM_NAME} MATCHES "Windows")
  install(TARGETS MikanSharedTexture
      RUNTIME DESTINATION ${MIKAN_ARCH_INSTALL_PATH})
ELSE() #Linux/Darwin
  install(TARGETS MikanSharedTexture
      LIBRARY DESTINATION ${MIKAN_ARCH_INSTALL_PATH})
ENDIF()