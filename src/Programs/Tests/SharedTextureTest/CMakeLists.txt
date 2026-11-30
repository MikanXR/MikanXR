## Shared texture send test
## ========================
## A headless sender on the shared texture library, for checking the PipeWire transport
## against a receiver without the editor or a client application.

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
    PkgConfig::GBM
    OpenGL::EGL
)
set_target_properties(MikanSharedTextureTest PROPERTIES FOLDER Test)
