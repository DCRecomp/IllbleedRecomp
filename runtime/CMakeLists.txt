# Native port boundaries (IB07): typed interfaces and generic providers.
add_library(ib_port STATIC src/providers.cpp src/file_disc.cpp src/session.cpp)
target_include_directories(ib_port PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(ib_port PUBLIC ib_native_files)
target_compile_features(ib_port PUBLIC cxx_std_20)

# Isolation check: the port headers compile with only the standard library and
# their own include directory (no SH-4, legacy or generated headers).
add_library(ib_port_isolation STATIC src/isolation_check.cpp)
target_include_directories(ib_port_isolation PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(ib_port_isolation PRIVATE cxx_std_20)
