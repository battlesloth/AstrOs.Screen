# PURE (standard C++ only): the CONNECT message's credentials payload. Built as an ESP-IDF component here, and for the
# host by test/CMakeLists.txt (scripts/native-tests.sh). See lib_native/README.md.
idf_component_register(SRCS src/wifi_credentials.cpp INCLUDE_DIRS include)
