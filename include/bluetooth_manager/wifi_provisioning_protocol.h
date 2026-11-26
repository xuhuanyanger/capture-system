#ifndef BLUETOOTH_MANAGER_WIFI_PROVISIONING_PROTOCOL_H
#define BLUETOOTH_MANAGER_WIFI_PROVISIONING_PROTOCOL_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace capture::bluetooth {

constexpr std::size_t WIFI_SSID_MAX_BYTES = 32;
constexpr std::size_t WIFI_PASSWORD_MAX_BYTES = 64;
constexpr std::size_t WIFI_PROVISIONING_PIN_LENGTH = 6;
constexpr std::size_t WIFI_FRAGMENT_PAYLOAD_BYTES = 17;

struct CredentialFragments {
    std::string bytes;
    std::uint8_t expected_count = 0;
    std::uint8_t next_sequence = 0;
    bool complete = false;
};

bool is_valid_provisioning_pin(const std::string& pin);
bool is_valid_wifi_ssid(const std::string& ssid);
bool is_valid_wifi_password(const std::string& password);
bool append_credential_fragment(
    CredentialFragments* fragments,
    const std::uint8_t* packet,
    std::size_t packet_size,
    std::uint8_t expected_field);

}  // namespace capture::bluetooth

#endif
