add_library(wifi_provisioning_protocol wifi_provisioning_protocol.cpp)
target_include_directories(wifi_provisioning_protocol PUBLIC "${PROJECT_SOURCE_DIR}/include")
target_compile_features(wifi_provisioning_protocol PUBLIC cxx_std_17)
target_compile_options(wifi_provisioning_protocol PRIVATE -Wall -Wextra -Wpedantic -Werror)

add_executable(capture-wifi-provisioner wifi_provisioning_service.cpp)
target_include_directories(capture-wifi-provisioner PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_compile_features(capture-wifi-provisioner PRIVATE cxx_std_17)
target_compile_options(capture-wifi-provisioner PRIVATE -Wall -Wextra -Wpedantic -Werror)
target_link_libraries(capture-wifi-provisioner
    PRIVATE
        capture_common
        wifi_provisioning_protocol
        PkgConfig::GIO
        OpenSSL::Crypto
)
