# PURE (standard C++ only): the modal texts for the Screen's HTTP requests. Built as an ESP-IDF component here, and for
# the host by test/CMakeLists.txt (scripts/native-tests.sh). See lib_native/README.md.
idf_component_register(SRCS src/request_messages.cpp INCLUDE_DIRS include REQUIRES AstrOsWifiReconnect)
