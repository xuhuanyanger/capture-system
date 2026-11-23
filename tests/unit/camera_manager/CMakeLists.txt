add_executable(nv12_layout_test test_nv12_layout.cpp)
target_link_libraries(nv12_layout_test PRIVATE camera_source)
target_compile_options(nv12_layout_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
add_test(NAME nv12_layout COMMAND nv12_layout_test)
