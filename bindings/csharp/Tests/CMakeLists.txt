file(GLOB MIKANCLIENT_CSHARP_TESTS_SRC
	"${CMAKE_CURRENT_LIST_DIR}/*.cs"
)

mikan_add_dotnet_project(unit_test_suite_csharp
	"${CMAKE_CURRENT_LIST_DIR}/unit_test_suite_csharp.csproj"
	NO_DEPENDENCIES
	SOURCES ${MIKANCLIENT_CSHARP_TESTS_SRC})
set_target_properties(unit_test_suite_csharp PROPERTIES FOLDER Test)
add_dependencies(unit_test_suite_csharp MikanClientCSharp)
