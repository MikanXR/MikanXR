# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

# Mikan Client Test App
file(GLOB MIKAN_CLIENT_TEST_APP_SRC
    "${CMAKE_CURRENT_LIST_DIR}/*.h"
    "${CMAKE_CURRENT_LIST_DIR}/*.cpp"
)

# Shared Source
file(GLOB MIKAN_CLIENT_TEST_SHARED_SRC
    "${CMAKE_CURRENT_LIST_DIR}/Shared/*.h"
    "${CMAKE_CURRENT_LIST_DIR}/Shared/*.cpp"
)
source_group("Shared" FILES ${MIKAN_CLIENT_TEST_SHARED_SRC})

# DirectX Source
file(GLOB MIKAN_CLIENT_TEST_DX_SRC
    "${CMAKE_CURRENT_LIST_DIR}/DirectX/*.h"
    "${CMAKE_CURRENT_LIST_DIR}/DirectX/*.cpp"
)
source_group("DirectX" FILES ${MIKAN_CLIENT_TEST_DX_SRC})

# OpenGL Source
file(GLOB MIKAN_CLIENT_TEST_GL_SRC
    "${CMAKE_CURRENT_LIST_DIR}/OpenGL/*.h"
    "${CMAKE_CURRENT_LIST_DIR}/OpenGL/*.cpp"
)
source_group("OpenGL" FILES ${MIKAN_CLIENT_TEST_GL_SRC})

# Vulkan Source
file(GLOB MIKAN_CLIENT_TEST_VK_SRC
    "${CMAKE_CURRENT_LIST_DIR}/Vulkan/*.h"
    "${CMAKE_CURRENT_LIST_DIR}/Vulkan/*.cpp"
)
source_group("Vulkan" FILES ${MIKAN_CLIENT_TEST_VK_SRC})

# Metal Source: Objective-C++, built on macOS alone
set(MIKAN_CLIENT_TEST_METAL_SRC "")
if (APPLE)
  file(GLOB MIKAN_CLIENT_TEST_METAL_SRC
      "${CMAKE_CURRENT_LIST_DIR}/Metal/*.h"
      "${CMAKE_CURRENT_LIST_DIR}/Metal/*.mm"
  )
  # The Objective-C++ sources hold Metal objects in C++ structures, which needs reference
  # counting done by the compiler, and their framework headers stay out of a unity translation unit
  file(GLOB MIKAN_CLIENT_TEST_METAL_OBJCXX_SRC "${CMAKE_CURRENT_LIST_DIR}/Metal/*.mm")
  set_source_files_properties(${MIKAN_CLIENT_TEST_METAL_OBJCXX_SRC} PROPERTIES
      COMPILE_OPTIONS "-fobjc-arc"
      SKIP_UNITY_BUILD_INCLUSION ON)
  source_group("Metal" FILES ${MIKAN_CLIENT_TEST_METAL_SRC})
endif()

# Vulkan shaders: HLSL compiled to SPIR-V by the Windows SDK's dxc, which carries the -spirv backend.
# The .hlsl files are listed for the IDE only; the FXC build step must not run on them.
file(GLOB MIKAN_CLIENT_TEST_VK_SHADER_SRC "${CMAKE_CURRENT_LIST_DIR}/Vulkan/Shaders/*.hlsl")
set_source_files_properties(${MIKAN_CLIENT_TEST_VK_SHADER_SRC} PROPERTIES HEADER_FILE_ONLY ON)
source_group("Vulkan\\Shaders" FILES ${MIKAN_CLIENT_TEST_VK_SHADER_SRC})

# Xlib's macros take common names (Success, None, Bool), so the one file that includes it
# stays out of the merged translation units
set_source_files_properties("${CMAKE_CURRENT_LIST_DIR}/OpenGL/TestEglWindowContext.cpp"
    PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)

# volk is compiled into the executable so it carries no link-time Vulkan dependency
set(MIKAN_CLIENT_TEST_VOLK_SRC ${VOLK_SOURCE})
set_source_files_properties(${MIKAN_CLIENT_TEST_VOLK_SRC} PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
source_group("ThirdParty" FILES ${MIKAN_CLIENT_TEST_VOLK_SRC})

# The Spout receiver of the frame dump: the same in-tree spoutDX sources the shared texture DLL
# compiles, so the harness reads its own sender back the way the editor does
set(MIKAN_CLIENT_TEST_SPOUT_DX_SRC
    "${MIKAN_LIBRARIES_DIR}/MikanSharedTexture/Private/SpoutDX/SpoutDX.cpp"
    "${MIKAN_LIBRARIES_DIR}/MikanSharedTexture/Private/SpoutDX/SpoutUtils.cpp"
)
set_source_files_properties(${MIKAN_CLIENT_TEST_SPOUT_DX_SRC} PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
source_group("ThirdParty\\SpoutDX" FILES ${MIKAN_CLIENT_TEST_SPOUT_DX_SRC})

# Direct3D and the Spout readback are Windows alone
if (NOT WIN32)
  set(MIKAN_CLIENT_TEST_DX_SRC "")
  set(MIKAN_CLIENT_TEST_SPOUT_DX_SRC "")
  list(REMOVE_ITEM MIKAN_CLIENT_TEST_SHARED_SRC
      "${CMAKE_CURRENT_LIST_DIR}/Shared/TestSpoutProbe.h"
      "${CMAKE_CURRENT_LIST_DIR}/Shared/TestSpoutProbe.cpp")
endif()

# macOS has no Vulkan path, so neither the Vulkan backend nor volk is built there
if (APPLE)
  set(MIKAN_CLIENT_TEST_VK_SRC "")
  set(MIKAN_CLIENT_TEST_VK_SHADER_SRC "")
  set(MIKAN_CLIENT_TEST_VOLK_SRC "")
endif()

set(MIKAN_CLIENT_TEST_SRC
    ${MIKAN_CLIENT_TEST_APP_SRC}
    ${MIKAN_CLIENT_TEST_SHARED_SRC}
    ${MIKAN_CLIENT_TEST_DX_SRC}
    ${MIKAN_CLIENT_TEST_GL_SRC}
    ${MIKAN_CLIENT_TEST_VK_SRC}
    ${MIKAN_CLIENT_TEST_VK_SHADER_SRC}
    ${MIKAN_CLIENT_TEST_METAL_SRC}
    ${MIKAN_CLIENT_TEST_VOLK_SRC}
    ${MIKAN_CLIENT_TEST_SPOUT_DX_SRC}
)

list(APPEND MIKAN_CLIENT_TEST_INCL_DIRS
  ${CMAKE_CURRENT_LIST_DIR}
  ${CMAKE_CURRENT_LIST_DIR}/DirectX
  ${CMAKE_CURRENT_LIST_DIR}/OpenGL
  ${CMAKE_CURRENT_LIST_DIR}/Vulkan
  ${CMAKE_CURRENT_LIST_DIR}/Shared
  ${VULKAN_HEADERS_INCLUDE_DIR}
  ${VOLK_DIR}
  ${MIKAN_LIBRARIES_DIR}/MikanClientAPI/Public
  ${MIKAN_LIBRARIES_DIR}/MikanClientCore/Public
  ${MIKAN_LIBRARIES_DIR}/MikanCoreApp/Public
  ${MIKAN_LIBRARIES_DIR}/MikanRenderer/Public
  ${MIKAN_LIBRARIES_DIR}/MikanSerialization/Public
  ${MIKAN_LIBRARIES_DIR}/MikanSharedTexture/Public
  ${MIKAN_LIBRARIES_DIR}/MikanSharedTexture/Private/SpoutDX
  ${MIKAN_LIBRARIES_DIR}/MikanUtility/Public
  ${SPOUT2_INCLUDE_DIRS}
  ${ROOT_DIR}/thirdparty/glm/
  ${MIKAN_GL_INCLUDE_DIRS}
  ${NLOHMANN_JSON_INCLUDE_DIR}
  ${SDL2_INCLUDE_DIR}
  ${STB_INCLUDE_DIRS}
  ${RFK_INCLUDE_DIR})

if (WIN32)
  # SDL2main is needed for Windows to provide the main() entry point
  set(SDL2MAIN_LIBRARY ${ROOT_DIR}/deps/SDL2-2.30.10/lib/x64/SDL2main.lib)

  list(APPEND MIKAN_CLIENT_TEST_REQ_LIBS
    d3d11
    d3dcompiler
    dxguid
    comctl32
    ${SDL2MAIN_LIBRARY})
elseif (APPLE)
  list(APPEND MIKAN_CLIENT_TEST_INCL_DIRS ${CMAKE_CURRENT_LIST_DIR}/Metal)

  # The OpenGL context is the one SDL makes, and the Metal path draws into SDL's Metal layer
  list(APPEND MIKAN_CLIENT_TEST_REQ_LIBS
    "-framework Metal"
    "-framework QuartzCore"
    "-framework Foundation")
else()
  # The OpenGL context is made through EGL on the X11 window SDL makes
  list(APPEND MIKAN_CLIENT_TEST_REQ_LIBS OpenGL::EGL X11::X11)
endif()

list(APPEND MIKAN_CLIENT_TEST_REQ_LIBS
  ${SDL2_LIBRARY}
  ${MIKAN_EXTRA_LIBS}
  ${MIKAN_GL_LIBRARIES}
  ${SPOUT2_LIBRARIES}
  MikanClientCore
  MikanClientAPI
  MikanCoreApp
  MikanRenderer
  MikanSerialization
  MikanSharedTexture
  MikanUtility)

add_executable(MikanClientTestCPP ${MIKAN_CLIENT_TEST_SRC})
target_include_directories(MikanClientTestCPP PUBLIC ${MIKAN_CLIENT_TEST_INCL_DIRS})
target_link_libraries(MikanClientTestCPP ${MIKAN_CLIENT_TEST_REQ_LIBS})
target_compile_definitions(MikanClientTestCPP PRIVATE VK_NO_PROTOTYPES)
SET_TARGET_PROPERTIES(MikanClientTestCPP PROPERTIES FOLDER Test WIN32_EXECUTABLE FALSE)

# Locate a SPIR-V capable dxc. The Windows SDK's dxc.exe is built without SPIR-V codegen, so only the
# DirectXShaderCompiler release under deps/ (fetched by the InitialSetup scripts) or an explicit
# -DDXC_EXECUTABLE=<path> qualifies. macOS has no Vulkan path and needs none.
if (NOT APPLE)
  find_program(DXC_EXECUTABLE NAMES dxc HINTS "${ROOT_DIR}/deps/dxc/bin/x64" "${ROOT_DIR}/deps/dxc/bin" NO_DEFAULT_PATH)
endif()

if (APPLE)
  # No SPIR-V shaders to build
elseif (DXC_EXECUTABLE)
  set(MIKAN_CLIENT_TEST_SPV_DIR ${CMAKE_CURRENT_BINARY_DIR}/shaders)
  file(MAKE_DIRECTORY ${MIKAN_CLIENT_TEST_SPV_DIR})

  function(mikan_add_spirv_shader OUT_LIST SOURCE STAGE ENTRY OUTPUT_NAME)
    set(SPV_FILE ${MIKAN_CLIENT_TEST_SPV_DIR}/${OUTPUT_NAME}.spv)
    add_custom_command(
      OUTPUT ${SPV_FILE}
      COMMAND ${DXC_EXECUTABLE} -spirv -fspv-target-env=vulkan1.3 -T ${STAGE} -E ${ENTRY} -Fo ${SPV_FILE} ${SOURCE}
      DEPENDS ${SOURCE}
      COMMENT "dxc -spirv ${OUTPUT_NAME}"
      VERBATIM)
    set(${OUT_LIST} ${${OUT_LIST}} ${SPV_FILE} PARENT_SCOPE)
  endfunction()

  set(MIKAN_CLIENT_TEST_SPV_FILES)
  mikan_add_spirv_shader(MIKAN_CLIENT_TEST_SPV_FILES ${CMAKE_CURRENT_LIST_DIR}/Vulkan/Shaders/cube.hlsl vs_6_0 vs_main cube_vs)
  mikan_add_spirv_shader(MIKAN_CLIENT_TEST_SPV_FILES ${CMAKE_CURRENT_LIST_DIR}/Vulkan/Shaders/cube.hlsl ps_6_0 ps_main cube_ps)
  mikan_add_spirv_shader(MIKAN_CLIENT_TEST_SPV_FILES ${CMAKE_CURRENT_LIST_DIR}/Vulkan/Shaders/shadow.hlsl vs_6_0 vs_main shadow_vs)
  mikan_add_spirv_shader(MIKAN_CLIENT_TEST_SPV_FILES ${CMAKE_CURRENT_LIST_DIR}/Vulkan/Shaders/shadow.hlsl ps_6_0 ps_main shadow_ps)

  add_custom_target(MikanClientTestCPPShaders DEPENDS ${MIKAN_CLIENT_TEST_SPV_FILES})
  set_target_properties(MikanClientTestCPPShaders PROPERTIES FOLDER Test)
  add_dependencies(MikanClientTestCPP MikanClientTestCPPShaders)
  add_custom_command(
    TARGET MikanClientTestCPP POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${MIKAN_CLIENT_TEST_SPV_DIR} $<TARGET_FILE_DIR:MikanClientTestCPP>/shaders)
else()
  message(WARNING "dxc not found: the MikanClientTestCPP -vk path will have no shaders")
endif()

# Runtime dependencies
set(SDL2_DLL ${ROOT_DIR}/deps/SDL2-2.30.10/lib/x64/SDL2.dll)

# Post build - copy runtime dependencies to binary build folder (for debugging)
IF(${CMAKE_SYSTEM_NAME} MATCHES "Windows") 
  set_property(TARGET MikanClientTestCPP PROPERTY VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:MikanClientTestCPP>")

  add_custom_command(
    TARGET MikanClientTestCPP POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy "${SPOUT2_SHARED_LIBRARIES}" $<TARGET_FILE_DIR:MikanClientTestCPP>)
  add_custom_command(
    TARGET MikanClientTestCPP POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy ${SDL2_DLL} $<TARGET_FILE_DIR:MikanClientTestCPP>)
  add_custom_command(
    TARGET MikanClientTestCPP POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy ${GLEW_SHARED_LIBRARIES} $<TARGET_FILE_DIR:MikanClientTestCPP>)
  add_custom_command(
    TARGET MikanClientTestCPP POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy
          $<TARGET_FILE_DIR:MikanClientCore>/MikanClientCore.dll
          $<TARGET_FILE_DIR:MikanClientTestCPP>)
  add_custom_command(
    TARGET MikanClientTestCPP POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy
          $<TARGET_FILE_DIR:MikanClientAPI>/MikanClientAPI.dll
          $<TARGET_FILE_DIR:MikanClientTestCPP>)
  add_custom_command(
    TARGET MikanClientTestCPP POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy
          $<TARGET_FILE_DIR:MikanCoreApp>/MikanCoreApp.dll
          $<TARGET_FILE_DIR:MikanClientTestCPP>)
  add_custom_command(
    TARGET MikanClientTestCPP POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy
          $<TARGET_FILE_DIR:MikanRenderer>/MikanRenderer.dll
          $<TARGET_FILE_DIR:MikanClientTestCPP>)
  add_custom_command(
    TARGET MikanClientTestCPP POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy
          $<TARGET_FILE_DIR:MikanSerialization>/MikanSerialization.dll
          $<TARGET_FILE_DIR:MikanClientTestCPP>)
  add_custom_command(
    TARGET MikanClientTestCPP POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy
          $<TARGET_FILE_DIR:MikanSharedTexture>/MikanSharedTexture.dll
          $<TARGET_FILE_DIR:MikanClientTestCPP>)
  add_custom_command(
    TARGET MikanClientTestCPP POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy
          $<TARGET_FILE_DIR:MikanUtility>/MikanUtility.dll
          $<TARGET_FILE_DIR:MikanClientTestCPP>)
  # The Mikan libraries beside this program import the profiler client when they carry it
  if(MIKAN_TRACY)
    add_custom_command(
      TARGET MikanClientTestCPP POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy
            $<TARGET_FILE:TracyClient>
            $<TARGET_FILE_DIR:MikanClientTestCPP>)
  endif()
  add_custom_command(
	TARGET MikanClientTestCPP POST_BUILD
	COMMAND ${CMAKE_COMMAND} -E copy
	"${RFK_SHARED_LIBRARIES}"
	$<TARGET_FILE_DIR:MikanClientTestCPP>)
ELSE() #Linux/Darwin
ENDIF()

# No install rule: the client test harness runs from the build tree and is not part of the shipped app.