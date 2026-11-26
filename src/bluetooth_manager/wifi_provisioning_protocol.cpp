#include "bluetooth_manager/wifi_provisioning_protocol.h"

#include <algorithm>
#include <cctype>
#include <limits>

namespace capture::bluetooth {
namespace {

bool contains_nul(const std::string& value)
{
    return value.find('\0') != std::string::npos;
}

bool is_hex_psk(const std::string& password)
{
    return password.size() == WIFI_PASSWORD_MAX_BYTES &&
           std::all_of(password.begin(), password.end(), [](unsigned char character) {
               return std::isxdigit(character) != 0;
           });
}

}  // namespace

bool is_valid_provisioning_pin(const std::string& pin)
{
    return pin.size() == WIFI_PROVISIONING_PIN_LENGTH &&
           std::all_of(pin.begin(), pin.end(), [](unsigned char character) {
               return character >= '0' && character <= '9';
           });
}

bool is_valid_wifi_ssid(const std::string& ssid)
{
    return !ssid.empty() && ssid.size() <= WIFI_SSID_MAX_BYTES && !contains_nul(ssid);
}

bool is_valid_wifi_password(const std::string& password)
{
    if (password.empty()) {
        return true;
    }

    return !contains_nul(password) &&
           ((password.size() >= 8 && password.size() <= 63) || is_hex_psk(password));
}

bool append_credential_fragment(
    CredentialFragments* fragments,
    const std::uint8_t* packet,
    std::size_t packet_size,
    std::uint8_t expected_field)
{
    if (fragments == nullptr || packet == nullptr || packet_size < 3 ||
        packet[0] != expected_field || packet[2] == 0 || packet[2] > 4) {
        return false;
    }

    const std::uint8_t sequence = packet[1];
    const std::uint8_t fragment_count = packet[2];
    const std::size_t payload_size = packet_size - 3;
    if (sequence >= fragment_count || payload_size > WIFI_FRAGMENT_PAYLOAD_BYTES) {
        return false;
    }

    if (sequence == 0) {
        fragments->bytes.clear();
        fragments->expected_count = fragment_count;
        fragments->next_sequence = 0;
        fragments->complete = false;
    }

    if (fragments->complete || fragments->expected_count != fragment_count ||
        fragments->next_sequence != sequence) {
        return false;
    }

    if (payload_size > std::numeric_limits<std::size_t>::max() - fragments->bytes.size()) {
        return false;
    }

    fragments->bytes.append(
        reinterpret_cast<const char*>(packet + 3),
        payload_size);
    ++fragments->next_sequence;
    fragments->complete = fragments->next_sequence == fragments->expected_count;

    if (fragments->bytes.size() > WIFI_PASSWORD_MAX_BYTES) {
        fragments->bytes.clear();
        fragments->expected_count = 0;
        fragments->next_sequence = 0;
        fragments->complete = false;
        return false;
    }

    return true;
}

}  // namespace capture::bluetooth
