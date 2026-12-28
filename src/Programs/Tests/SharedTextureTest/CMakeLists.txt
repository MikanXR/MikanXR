# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

## Shared texture send test
## ========================
## A headless sender and receiver on the shared texture library, for checking the PipeWire
## and Syphon transports without the editor or a client application.

add_executable(MikanSharedTextureTest
    "${CMAKE_CURRENT_LIST_DIR}/SharedTextureTest.cpp"
)
target_include_directories(MikanSharedTextureTest PRIVATE
    ${ROOT_DIR}/src/Libraries/MikanSharedTexture/Public
    ${MIKAN_GL_INCLUDE_DIRS}
    ${SDL2_INCLUDE_DIR}
)
target_link_libraries(MikanSharedTextureTest PRIVATE
    MikanSharedTexture
    ${MIKAN_GL_LIBRARIES}
    ${SDL2_LIBRARY}
)
if (APPLE)
    # The Metal sender's pattern textures
    set(MIKAN_SHARED_TEXTURE_TEST_METAL_SRC "${CMAKE_CURRENT_LIST_DIR}/MetalPatternSource.mm")
    target_sources(MikanSharedTextureTest PRIVATE
        ${MIKAN_SHARED_TEXTURE_TEST_METAL_SRC}
        "${CMAKE_CURRENT_LIST_DIR}/MetalPatternSource.h"
    )
    set_source_files_properties(${MIKAN_SHARED_TEXTURE_TEST_METAL_SRC} PROPERTIES
        COMPILE_OPTIONS "-fobjc-arc"
        SKIP_UNITY_BUILD_INCLUSION ON)
    target_compile_definitions(MikanSharedTextureTest PRIVATE GL_SILENCE_DEPRECATION)
    target_link_libraries(MikanSharedTextureTest PRIVATE "-framework Metal" "-framework Foundation")
else()
    target_link_libraries(MikanSharedTextureTest PRIVATE PkgConfig::GBM OpenGL::EGL)
endif()
set_target_properties(MikanSharedTextureTest PROPERTIES FOLDER Test)
