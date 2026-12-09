cmake_minimum_required(VERSION 3.20)

if(APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
  # std::filesystem needs macOS 10.15 or later.
  set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
endif()

project(build-footprint-diff VERSION 0.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(BFD_BUILD_TESTS "Build the tests" ON)
option(BFD_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)
option(BFD_STATIC_RUNTIME "Link the C++ runtime statically so release binaries run without extra installs" ON)

if(BFD_STATIC_RUNTIME AND MSVC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

add_library(bfd_warnings INTERFACE)
if(MSVC)
  target_compile_options(bfd_warnings INTERFACE /W4 /permissive- /utf-8 /EHsc /Zc:__cplusplus)
  if(BFD_WARNINGS_AS_ERRORS)
    target_compile_options(bfd_warnings INTERFACE /WX)
  endif()
  target_compile_definitions(bfd_warnings INTERFACE _CRT_SECURE_NO_WARNINGS NOMINMAX)
else()
  target_compile_options(bfd_warnings INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion)
  if(BFD_WARNINGS_AS_ERRORS)
    target_compile_options(bfd_warnings INTERFACE -Werror)
  endif()
endif()

add_library(bfd_core STATIC
  src/budget.cpp
  src/diff.cpp
  src/inventory.cpp
  src/pattern.cpp
  src/report.cpp
  src/text.cpp
)
target_include_directories(bfd_core PUBLIC src)
target_link_libraries(bfd_core PRIVATE bfd_warnings)

add_executable(build-footprint-diff src/main.cpp)
target_link_libraries(build-footprint-diff PRIVATE bfd_core bfd_warnings)
if(BFD_STATIC_RUNTIME AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
  # libstdc++ and libgcc under the GCC Runtime Library Exception; glibc stays dynamic.
  target_link_options(build-footprint-diff PRIVATE -static-libstdc++ -static-libgcc)
endif()

include(GNUInstallDirs)
install(TARGETS build-footprint-diff RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

if(BFD_BUILD_TESTS)
  enable_testing()

  add_executable(bfd_tests tests/test_main.cpp)
  target_link_libraries(bfd_tests PRIVATE bfd_core bfd_warnings)
  add_test(NAME unit_and_integration COMMAND bfd_tests)

  # Creates synthetic build directories from a layout file (paths and sizes; contents are zeros).
  add_executable(make_tree tests/make_tree.cpp)
  target_link_libraries(make_tree PRIVATE bfd_warnings)

  add_test(NAME cli
    COMMAND ${CMAKE_COMMAND}
      -DCLI=$<TARGET_FILE:build-footprint-diff>
      -DMAKE_TREE=$<TARGET_FILE:make_tree>
      -DSOURCE_DIR=${CMAKE_SOURCE_DIR}
      -DWORK_DIR=${CMAKE_BINARY_DIR}/cli-test
      -P ${CMAKE_SOURCE_DIR}/tests/cli_test.cmake)

  # The committed demo reports must match byte for byte on every platform.
  # Regenerate them with: cmake -DUPDATE=ON ... -P tests/demo_test.cmake (see README).
  add_test(NAME demo
    COMMAND ${CMAKE_COMMAND}
      -DCLI=$<TARGET_FILE:build-footprint-diff>
      -DMAKE_TREE=$<TARGET_FILE:make_tree>
      -DSOURCE_DIR=${CMAKE_SOURCE_DIR}
      -DWORK_DIR=${CMAKE_BINARY_DIR}/demo
      -P ${CMAKE_SOURCE_DIR}/tests/demo_test.cmake)
endif()
