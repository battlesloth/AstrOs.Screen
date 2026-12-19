# For more information about build system see
# https://docs.espressif.com/projects/esp-idf/en/latest/api-guides/build-system.html
# The following five lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.16)

# Firmware version from VERSION + git (CLAUDE.md § Release workflow). ESP-IDF embeds PROJECT_VER
# in esp_app_desc_t.version, the "App version:" boot line. idf.py passes PYTHON.
if(DEFINED PYTHON)
    set(version_python "${PYTHON}")
else()
    set(version_python python3)
endif()
set(version_gen "${CMAKE_CURRENT_LIST_DIR}/scripts/version_gen.py")
execute_process(
    COMMAND "${version_python}" "${version_gen}"
    OUTPUT_VARIABLE PROJECT_VER
    ERROR_VARIABLE version_gen_err
    RESULT_VARIABLE version_gen_rc
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_STRIP_TRAILING_WHITESPACE)
if(version_gen_rc EQUAL 3 AND PROJECT_VER)
    message(WARNING "version_gen: git unavailable; building as ${PROJECT_VER}\n${version_gen_err}")
elseif(NOT version_gen_rc EQUAL 0 OR NOT PROJECT_VER)
    message(FATAL_ERROR "version_gen failed (exit ${version_gen_rc}): ${version_gen_err}")
elseif(version_gen_err)
    message(WARNING "${version_gen_err}")
endif()
# Re-run configure when the version can change: a commit, a checkout, an edit to VERSION.
# A new tag alone doesn't; run `./idf.sh reconfigure` after tagging.
execute_process(
    COMMAND "${version_python}" "${version_gen}" --deps
    OUTPUT_VARIABLE version_deps
    OUTPUT_STRIP_TRAILING_WHITESPACE)
string(REPLACE "\n" ";" version_deps "${version_deps}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${version_deps})

# PURE libs (lib_native/README.md): each subdirectory is an ESP-IDF component. The native tests build the same
# sources for the host (test/CMakeLists.txt, scripts/native-tests.sh).
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/lib_native")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

add_definitions(
    -include${CMAKE_SOURCE_DIR}/main/lvgl_macros.h
    # cJSON parses by recursion, and its default of 1000 levels overflows a task's stack. The sync needs 4.
    -DCJSON_NESTING_LIMIT=16
)

project(main)