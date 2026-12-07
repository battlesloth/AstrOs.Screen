# PURE (standard C++ only): the WiFi reconnect rules. Built as an ESP-IDF component here, and for the host by
# test/CMakeLists.txt (scripts/native-tests.sh). See lib_native/README.md.
idf_component_register(SRCS src/wifi_reconnect.cpp INCLUDE_DIRS include)
