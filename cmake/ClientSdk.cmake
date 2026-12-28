# SPDX-AI-Disclosure: ai-generated
# SPDX-AI-Provider: Anthropic

# ClientSdk.cmake
#
# Installs the client SDK: what a client application compiles, links, and loads to talk to
# Mikan, and nothing else. It lands in its own tree beside the app install so a client can
# copy it directory by directory without picking files out of the editor's payload.
#
#   dist/ClientSDK/Win64/
#     include/              the headers named in MIKAN_CLIENT_SDK_HEADERS
#     lib/                  import libraries for the DLLs those headers export from
#     bin/                  MikanClientAPI.dll and its runtime dependency closure
#     bindings/csharp/      MikanClientCSharp.dll and its references (when a dotnet SDK is available)
#     bindings/csharp/src/  the C# binding sources, for a host that compiles them itself (Unity)
#     bindings/typescript/  the compiled @mikanxr/client package (when npm is available)
#     symbols/              PDBs for the Mikan DLLs in bin/
#     version.txt
#
#   dist/ClientSDK/Linux64/
#     include/              the same headers
#     lib/                  libMikanClientAPI.so and its runtime dependency closure, each
#                           looking beside itself for the others
#     bindings/csharp/      MikanClientCSharp.dll and its references (when a dotnet SDK is available)
#     bindings/csharp/src/  the C# binding sources
#     version.txt
#
#   dist/ClientSDK/Linux64_libcxx/
#     the Linux tree again, from a build against libc++, for a client whose own C++ runtime
#     is libc++. Its MikanCoreApp carries no crash handler.
#
#   dist/ClientSDK/MacArm64/
#     include/              the same headers
#     lib/                  libMikanClientAPI.dylib and its runtime dependency closure, each
#                           looking beside itself for the others
#     bindings/csharp/      MikanClientCSharp.dll and its references (when a dotnet SDK is available)
#     bindings/csharp/src/  the C# binding sources
#     bindings/typescript/  the compiled @mikanxr/client package (when npm is available)
#     licenses/             the notices of third-party code linked into those libraries
#     version.txt
#
# A shared library is what a client links and what it loads, so the Linux and macOS trees
# have one folder where the Windows tree has two. Libraries the distro provides (PipeWire,
# GBM, EGL) are not in the Linux tree, and the system frameworks are not in the macOS one.
#
# INSTALL installs the SDK along with everything else. INSTALL_CLIENT_SDK builds and installs
# the SDK alone:
#
#   cmake --build build --target INSTALL_CLIENT_SDK --config Release
#   cmake --build build --target PACKAGE_CLIENT_SDK                    # zip the installed SDK
#
# Every rule belongs to one of two components. ClientSDK clears the tree and installs
# everything but the C# bindings. ClientSDKCSharp adds the C# bindings to an existing tree, so
# a build that only produces the assembly can add it to a tree another build installed without
# replacing that tree's DLLs. INSTALL_CLIENT_SDK installs both, in that order.
#
# Every rule lives in this file, and nothing reaches the SDK without being named here. Keep
# the lists below in step with the client API: a header a client needs that is missing from
# MIKAN_CLIENT_SDK_HEADERS fails the ClientSdkConsumer build.

IF(${CMAKE_SYSTEM_NAME} MATCHES "Windows" OR ${CMAKE_SYSTEM_NAME} MATCHES "Linux" OR APPLE)
	# A libc++ build is a second flavor of the same platform's SDK, so it gets a tree of its
	# own beside the default one
	set(MIKAN_CLIENT_SDK_LABEL "${ARCH_LABEL}")
	if(MIKAN_CXX_RUNTIME_LIBCXX)
		string(APPEND MIKAN_CLIENT_SDK_LABEL "_libcxx")
	endif()
	set(MIKAN_CLIENT_SDK_INSTALL_PATH "${MIKAN_ROOT_INSTALL_PATH}/ClientSDK/${MIKAN_CLIENT_SDK_LABEL}")

	# The native client surface. All of MikanClientAPI/Public, plus the headers of the two
	# libraries it reaches into. MikanCoreCAPI.h is the core C API the C# bindings call, and
	# MikanCoreVulkanTypes.h needs the client's own Vulkan headers.
	set(_sdk_client_api_dir "${ROOT_DIR}/src/Libraries/MikanClientAPI/Public")
	set(_sdk_client_core_dir "${ROOT_DIR}/src/Libraries/MikanClientCore/Public")
	set(_sdk_serialization_dir "${ROOT_DIR}/src/Libraries/MikanSerialization/Public")
	set(MIKAN_CLIENT_SDK_HEADERS
		"${_sdk_client_api_dir}/MikanAPI.h"
		"${_sdk_client_api_dir}/MikanAPIExport.h"
		"${_sdk_client_api_dir}/MikanAPITypes.h"
		"${_sdk_client_api_dir}/MikanAnchorTypes.h"
		"${_sdk_client_api_dir}/MikanAvatarRequests.h"
		"${_sdk_client_api_dir}/MikanCameraEvents.h"
		"${_sdk_client_api_dir}/MikanCameraRequests.h"
		"${_sdk_client_api_dir}/MikanCameraTypes.h"
		"${_sdk_client_api_dir}/MikanClientEvents.h"
		"${_sdk_client_api_dir}/MikanClientRequests.h"
		"${_sdk_client_api_dir}/MikanClientTypes.h"
		"${_sdk_client_api_dir}/MikanComponentTypes.h"
		"${_sdk_client_api_dir}/MikanCompositorEvents.h"
		"${_sdk_client_api_dir}/MikanCompositorRequests.h"
		"${_sdk_client_api_dir}/MikanCompositorTypes.h"
		"${_sdk_client_api_dir}/MikanEditorTypes.h"
		"${_sdk_client_api_dir}/MikanFunctionRequests.h"
		"${_sdk_client_api_dir}/MikanFunctionTypes.h"
		"${_sdk_client_api_dir}/MikanLightEvents.h"
		"${_sdk_client_api_dir}/MikanLightRequests.h"
		"${_sdk_client_api_dir}/MikanLightTypes.h"
		"${_sdk_client_api_dir}/MikanMarkerRequests.h"
		"${_sdk_client_api_dir}/MikanMarkerTypes.h"
		"${_sdk_client_api_dir}/MikanMathTypes.h"
		"${_sdk_client_api_dir}/MikanPropertyEvents.h"
		"${_sdk_client_api_dir}/MikanPropertyRequests.h"
		"${_sdk_client_api_dir}/MikanPropertyTypes.h"
		"${_sdk_client_api_dir}/MikanRecordingEvents.h"
		"${_sdk_client_api_dir}/MikanRemoteControlEvents.h"
		"${_sdk_client_api_dir}/MikanRemoteControlRequests.h"
		"${_sdk_client_api_dir}/MikanRemoteControlTypes.h"
		"${_sdk_client_api_dir}/MikanRenderTargetRequests.h"
		"${_sdk_client_api_dir}/MikanResponseFuture.h"
		"${_sdk_client_api_dir}/MikanSceneEvents.h"
		"${_sdk_client_api_dir}/MikanSceneTypes.h"
		"${_sdk_client_api_dir}/MikanScriptEvents.h"
		"${_sdk_client_api_dir}/MikanScriptRequests.h"
		"${_sdk_client_api_dir}/MikanOutputTypes.h"
		"${_sdk_client_api_dir}/MikanScriptTypes.h"
		"${_sdk_client_api_dir}/MikanShapeTypes.h"
		"${_sdk_client_api_dir}/MikanStageTypes.h"
		"${_sdk_client_api_dir}/MikanStencilTypes.h"
		"${_sdk_client_api_dir}/MikanTextureSourceEvents.h"
		"${_sdk_client_api_dir}/MikanTextureSourceTypes.h"
		"${_sdk_client_api_dir}/MikanTrackingMountTypes.h"
		"${_sdk_client_api_dir}/MikanTrackingVolumeTypes.h"
		"${_sdk_client_api_dir}/MikanTransformTypes.h"
		"${_sdk_client_api_dir}/MikanTypeFwd.h"
		"${_sdk_client_api_dir}/MikanVRDeviceTypes.h"
		"${_sdk_client_api_dir}/MikanVariantTypes.h"
		"${_sdk_client_api_dir}/MikanVideoSourceEvents.h"
		"${_sdk_client_api_dir}/MikanVideoSourceRequests.h"
		"${_sdk_client_api_dir}/MikanVideoSourceTypes.h"
		"${_sdk_client_core_dir}/MikanCoreCAPI.h"
		"${_sdk_client_core_dir}/MikanCoreExport.h"
		"${_sdk_client_core_dir}/MikanCoreTypes.h"
		"${_sdk_client_core_dir}/MikanCoreVulkanTypes.h"
		"${_sdk_serialization_dir}/SerializableList.h"
		"${_sdk_serialization_dir}/SerializableMap.h"
		"${_sdk_serialization_dir}/SerializableObjectPtr.h"
		"${_sdk_serialization_dir}/SerializableString.h"
		"${_sdk_serialization_dir}/SerializationExport.h"
		"${_sdk_serialization_dir}/SerializationProperty.h")

	# The DLLs the SDK headers export from, so a client links their import libraries
	set(MIKAN_CLIENT_SDK_LINKED_TARGETS
		MikanClientAPI
		MikanClientCore
		MikanSerialization)

	# The rest of MikanClientAPI.dll's import closure that this build produces
	set(MIKAN_CLIENT_SDK_RUNTIME_TARGETS
		MikanCoreApp
		MikanSharedTexture
		MikanUtility)

	if(WIN32)
		# Prebuilt DLLs in that closure. MikanSharedTexture.dll also imports D3DCOMPILER_47.dll,
		# which Windows ships in System32, so it is left out.
		set(MIKAN_CLIENT_SDK_RUNTIME_FILES
			"${RFK_SHARED_LIBRARIES}"
			"${GLEW_SHARED_LIBRARIES}"
			"${SPOUT2_SHARED_LIBRARIES}")
	else()
		# The OpenGL loader is a library of this build there, where Windows has a prebuilt one
		list(APPEND MIKAN_CLIENT_SDK_RUNTIME_TARGETS glad)
		set(MIKAN_CLIENT_SDK_RUNTIME_FILES
			"${RFK_SHARED_LIBRARIES}")
	endif()

	# The managed assembly's references, copied beside it in its output folder by the build
	set(MIKAN_CLIENT_SDK_CSHARP_REFERENCES
		Newtonsoft.Json.dll)

	# Installing over an earlier SDK would keep files these lists have since dropped, so the
	# native component starts from an empty tree. Install rules run in declaration order, and
	# this is the first one that writes the SDK.
	install(CODE "file(REMOVE_RECURSE \"${MIKAN_CLIENT_SDK_INSTALL_PATH}\")"
		COMPONENT ClientSDK)

	install(FILES ${MIKAN_CLIENT_SDK_HEADERS}
		DESTINATION "${MIKAN_CLIENT_SDK_INSTALL_PATH}/include"
		COMPONENT ClientSDK)

	if(WIN32)
		# Each target installs a second time here, beside its app tree RUNTIME rule. install(FILES)
		# keeps the DLL, import library, and PDB rules in one form.
		foreach(target IN LISTS MIKAN_CLIENT_SDK_LINKED_TARGETS)
			install(FILES $<TARGET_LINKER_FILE:${target}>
				DESTINATION "${MIKAN_CLIENT_SDK_INSTALL_PATH}/lib"
				COMPONENT ClientSDK)
		endforeach()

		foreach(target IN LISTS MIKAN_CLIENT_SDK_LINKED_TARGETS MIKAN_CLIENT_SDK_RUNTIME_TARGETS)
			install(FILES $<TARGET_FILE:${target}>
				DESTINATION "${MIKAN_CLIENT_SDK_INSTALL_PATH}/bin"
				COMPONENT ClientSDK)
			install(FILES $<TARGET_PDB_FILE:${target}>
				DESTINATION "${MIKAN_CLIENT_SDK_INSTALL_PATH}/symbols"
				COMPONENT ClientSDK
				OPTIONAL)
		endforeach()

		install(FILES ${MIKAN_CLIENT_SDK_RUNTIME_FILES}
			DESTINATION "${MIKAN_CLIENT_SDK_INSTALL_PATH}/bin"
			COMPONENT ClientSDK)
	else()
		# Installed as targets, not as files, so each library gets the install run path that
		# has it look beside itself. A copy of the build tree's file would keep the build
		# tree's absolute paths.
		install(TARGETS ${MIKAN_CLIENT_SDK_LINKED_TARGETS} ${MIKAN_CLIENT_SDK_RUNTIME_TARGETS}
			LIBRARY DESTINATION "${MIKAN_CLIENT_SDK_INSTALL_PATH}/lib"
			COMPONENT ClientSDK)

		install(FILES ${MIKAN_CLIENT_SDK_RUNTIME_FILES}
			DESTINATION "${MIKAN_CLIENT_SDK_INSTALL_PATH}/lib"
			COMPONENT ClientSDK)
	endif()

	# Syphon is linked statically into MikanSharedTexture, and its license asks for its notice
	# beside any binary that carries it
	if(APPLE AND MIKAN_SYPHON_FOUND)
		install(FILES "${SYPHON_DIR}/LICENSE"
			DESTINATION "${MIKAN_CLIENT_SDK_INSTALL_PATH}/licenses"
			RENAME "Syphon.txt"
			COMPONENT ClientSDK)
	endif()

	file(WRITE "${CMAKE_BINARY_DIR}/ClientSDK/version.txt" "${MIKAN_PROJECT_NAME}")
	install(FILES "${CMAKE_BINARY_DIR}/ClientSDK/version.txt"
		DESTINATION "${MIKAN_CLIENT_SDK_INSTALL_PATH}"
		COMPONENT ClientSDK)

	# Only defined when npm was found. The package is its manifest and the compiled output,
	# minus the compiled tests.
	if(TARGET MikanClientTypeScript)
		install(FILES "${ROOT_DIR}/bindings/typescript/package.json"
			DESTINATION "${MIKAN_CLIENT_SDK_INSTALL_PATH}/bindings/typescript"
			COMPONENT ClientSDK)
		install(DIRECTORY "${ROOT_DIR}/bindings/typescript/dist"
			DESTINATION "${MIKAN_CLIENT_SDK_INSTALL_PATH}/bindings/typescript"
			COMPONENT ClientSDK
			PATTERN "tests" EXCLUDE)
	endif()

	# The binding sources ship whatever the generator, since a Unity host compiles them itself
	# against its own Newtonsoft.Json rather than loading the built assembly. The
	# hand-written runtime, the generated types, and the serializers; not the test project.
	install(DIRECTORY "${ROOT_DIR}/bindings/csharp/"
		DESTINATION "${MIKAN_CLIENT_SDK_INSTALL_PATH}/bindings/csharp/src"
		COMPONENT ClientSDK
		FILES_MATCHING PATTERN "*.cs"
		PATTERN "Tests" EXCLUDE
		PATTERN "bin" EXCLUDE
		PATTERN "obj" EXCLUDE)

	# Only defined where a dotnet SDK was found
	if(TARGET MikanClientCSharp)
		mikan_dotnet_output_dir(_sdk_csharp_output_dir MikanClientCSharp)
		install(FILES "${_sdk_csharp_output_dir}/MikanClientCSharp.dll"
			DESTINATION "${MIKAN_CLIENT_SDK_INSTALL_PATH}/bindings/csharp"
			COMPONENT ClientSDKCSharp)
		foreach(reference IN LISTS MIKAN_CLIENT_SDK_CSHARP_REFERENCES)
			install(FILES "${_sdk_csharp_output_dir}/${reference}"
				DESTINATION "${MIKAN_CLIENT_SDK_INSTALL_PATH}/bindings/csharp"
				COMPONENT ClientSDKCSharp)
		endforeach()
	endif()

	set(_sdk_install_commands
		COMMAND ${CMAKE_COMMAND} --install "${CMAKE_BINARY_DIR}" --config $<CONFIG> --component ClientSDK)
	if(TARGET MikanClientCSharp)
		list(APPEND _sdk_install_commands
			COMMAND ${CMAKE_COMMAND} --install "${CMAKE_BINARY_DIR}" --config $<CONFIG> --component ClientSDKCSharp)
	endif()

	add_custom_target(INSTALL_CLIENT_SDK
		${_sdk_install_commands}
		COMMENT "Installing the client SDK to ${MIKAN_CLIENT_SDK_INSTALL_PATH}")
	add_dependencies(INSTALL_CLIENT_SDK
		${MIKAN_CLIENT_SDK_LINKED_TARGETS}
		${MIKAN_CLIENT_SDK_RUNTIME_TARGETS}
		Refureku)
	if(TARGET MikanClientTypeScript)
		add_dependencies(INSTALL_CLIENT_SDK MikanClientTypeScript)
	endif()
	if(TARGET MikanClientCSharp)
		add_dependencies(INSTALL_CLIENT_SDK MikanClientCSharp)
	endif()
	set_target_properties(INSTALL_CLIENT_SDK PROPERTIES FOLDER "Packaging")

	# Zips whatever the last SDK install wrote, from inside the tree so include/, lib/, and
	# bin/ sit at the root of the archive. Like PACKAGE_APP, it builds and installs nothing.
	file(MAKE_DIRECTORY "${MIKAN_CLIENT_SDK_INSTALL_PATH}")
	if(WIN32)
		set(_sdk_package_command ${CMAKE_COMMAND} -E tar cf
			"${MIKAN_ROOT_INSTALL_PATH}/Mikan_${MIKAN_VERSION_STRING}_${MIKAN_CLIENT_SDK_LABEL}_ClientSDK.zip"
			--format=zip -- .)
	else()
		# A tarball there, which keeps the libraries' permissions
		set(_sdk_package_command ${CMAKE_COMMAND} -E tar czf
			"${MIKAN_ROOT_INSTALL_PATH}/Mikan_${MIKAN_VERSION_STRING}_${MIKAN_CLIENT_SDK_LABEL}_ClientSDK.tar.gz"
			-- .)
	endif()
	add_custom_target(PACKAGE_CLIENT_SDK
		COMMAND ${_sdk_package_command}
		WORKING_DIRECTORY "${MIKAN_CLIENT_SDK_INSTALL_PATH}"
		COMMENT "Packaging the installed client SDK")
	set_target_properties(PACKAGE_CLIENT_SDK PROPERTIES FOLDER "Packaging")
ENDIF()
