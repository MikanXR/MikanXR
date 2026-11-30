# Step into the subdirectories
# C# is only supported by the Visual Studio generators. Under Ninja
# (used in CI for sccache) enabling the CSharp language fails, so skip
# the C# bindings there. They are not part of the CI test targets.
if(CMAKE_GENERATOR MATCHES "Visual Studio")
  MESSAGE(STATUS "Stepping into csharp")
  add_subdirectory(csharp)
else()
  MESSAGE(STATUS "Skipping csharp bindings (requires a Visual Studio generator)")
endif()

# The TypeScript target runs the bindings generator through a batch file wrapper, so it is
# configured on Windows only until the generator is driven on other platforms.
if(WIN32)
  MESSAGE(STATUS "Stepping into typescript")
  add_subdirectory(typescript)
else()
  MESSAGE(STATUS "Skipping typescript bindings (Windows only)")
endif()