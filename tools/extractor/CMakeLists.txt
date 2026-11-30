add_executable(ib-extract main.cpp disc/disc_image.cpp disc/cdi_image.cpp
    disc/iso9660.cpp disc/ip_bin.cpp util/hash.cpp)
target_include_directories(ib-extract PRIVATE .)
add_custom_target(ib-extract-container
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:ib-extract>"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
    "${CMAKE_CURRENT_SOURCE_DIR}/container_input.py" "$<TARGET_FILE_DIR:ib-extract>/container_input.py")
add_dependencies(ib-extract ib-extract-container)
if(BUILD_TESTS)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    add_test(NAME extract_rejections COMMAND ${Python3_EXECUTABLE}
        "${PROJECT_SOURCE_DIR}/tests/unit/extract_rejections.py" "$<TARGET_FILE:ib-extract>")
endif()


