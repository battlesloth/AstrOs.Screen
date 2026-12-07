# Native unit tests: lib_native/ (PURE code, standard C++ only) built for the host with googletest.
# Run through scripts/native-tests.sh, locally and in CI. The firmware builds the same lib_native/ sources as
# ESP-IDF components (EXTRA_COMPONENT_DIRS in the root CMakeLists.txt).
# 3.24: FetchContent's DOWNLOAD_EXTRACT_TIMESTAMP (and scripts/native-tests.sh uses ctest --test-dir, 3.20).
cmake_minimum_required(VERSION 3.24)
project(astros_screen_native_tests CXX)

# The firmware compiles C++ as -std=gnu++2b (ESP-IDF 5.2.2), so code that passes here also builds on the target.
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS ON)
# Also like the firmware: no exceptions, no RTTI (sdkconfig), unsigned char (the Xtensa toolchain). googletest builds
# the same way, so its library and headers agree. test_native/native_build_tests.cpp pins these.
add_compile_options(-fno-exceptions -fno-rtti -funsigned-char)

include(FetchContent)
FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/releases/download/v1.17.0/googletest-1.17.0.tar.gz
    URL_HASH SHA256=65fab701d9829d38cb77c14acdc431d2108bfdbf8979e40eb8ae567edf10b27c
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

find_package(Threads REQUIRED)

set(lib_native "${CMAKE_CURRENT_LIST_DIR}/../lib_native")
file(GLOB lib_native_includes LIST_DIRECTORIES true "${lib_native}/*/include")
file(GLOB lib_native_sources CONFIGURE_DEPENDS "${lib_native}/*/src/*.cpp")
file(GLOB test_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/test_native/*.cpp")

add_executable(native_tests ${test_sources} ${lib_native_sources})
target_include_directories(native_tests PRIVATE ${lib_native_includes})
target_compile_options(native_tests PRIVATE -Wall -Wextra -Werror)
target_link_libraries(native_tests PRIVATE GTest::gtest_main Threads::Threads)

enable_testing()
include(GoogleTest)
gtest_discover_tests(native_tests)
