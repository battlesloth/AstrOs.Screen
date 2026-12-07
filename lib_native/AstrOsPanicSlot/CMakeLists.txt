# PURE (lib_native/README.md): header-only. The firmware gets it as an ESP-IDF component; the native tests add its
# include/ directory themselves (test/CMakeLists.txt).
idf_component_register(INCLUDE_DIRS include)
