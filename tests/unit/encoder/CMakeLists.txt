add_executable(mpp_validation_test test_mpp_validation.cpp)
target_link_libraries(mpp_validation_test PRIVATE capture_mpp_encoder)
target_compile_options(mpp_validation_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
add_test(NAME mpp_validation COMMAND mpp_validation_test)
