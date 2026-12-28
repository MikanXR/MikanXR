# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

## Spout test sender
## =================
## A Spout sender of a fixed premultiplied test card, for checking a Spout texture source and the
## surfaces drawn from it without a sender application. Windows only, since Spout is.

# The same in-tree spoutDX sources the shared texture DLL compiles, over the Spout library
set(MIKAN_SPOUT_TEST_SENDER_SPOUT_DX_SRC
    "${MIKAN_LIBRARIES_DIR}/MikanSharedTexture/Private/SpoutDX/SpoutDX.cpp"
    "${MIKAN_LIBRARIES_DIR}/MikanSharedTexture/Private/SpoutDX/SpoutUtils.cpp"
)
set_source_files_properties(${MIKAN_SPOUT_TEST_SENDER_SPOUT_DX_SRC} PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
source_group("ThirdParty\\SpoutDX" FILES ${MIKAN_SPOUT_TEST_SENDER_SPOUT_DX_SRC})

add_executable(MikanSpoutTestSender
    "${CMAKE_CURRENT_LIST_DIR}/SpoutTestSender.cpp"
    ${MIKAN_SPOUT_TEST_SENDER_SPOUT_DX_SRC}
)
target_include_directories(MikanSpoutTestSender PRIVATE
    ${MIKAN_LIBRARIES_DIR}/MikanSharedTexture/Private/SpoutDX
    ${SPOUT2_INCLUDE_DIRS}
)
target_link_libraries(MikanSpoutTestSender PRIVATE
    ${SPOUT2_LIBRARIES}
    d3d11
    dxgi
)
set_target_properties(MikanSpoutTestSender PROPERTIES FOLDER Test)

# The Spout library beside the executable, so it runs from the build tree
add_custom_command(
  TARGET MikanSpoutTestSender POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy "${SPOUT2_SHARED_LIBRARIES}" $<TARGET_FILE_DIR:MikanSpoutTestSender>)

# No install rule: the sender runs from the build tree and is not part of the shipped app.
