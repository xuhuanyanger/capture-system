#include "bluetooth_manager/wifi_provisioning_protocol.h"

#include <array>
#include <cstdio>
#include <string>

namespace {

int check(bool condition, const char* description)
{
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", description);
        return 1;
    }
    std::printf("PASS: %s\n", description);
    return 0;
}

}  // namespace

int main()
{
    using capture::bluetooth::CredentialFragments;
    using capture::bluetooth::append_credential_fragment;
    using capture::bluetooth::is_valid_provisioning_pin;
    using capture::bluetooth::is_valid_wifi_password;
    using capture::bluetooth::is_valid_wifi_ssid;

    int failures = 0;
    failures += check(is_valid_provisioning_pin("042681"), "six digit provisioning PIN accepted");
    failures += check(!is_valid_provisioning_pin("42681"), "short provisioning PIN rejected");
    failures += check(is_valid_wifi_ssid("capture-net"), "valid SSID accepted");
    failures += check(!is_valid_wifi_ssid(""), "empty SSID rejected");
    failures += check(is_valid_wifi_password("correct-horse"), "WPA passphrase accepted");
    failures += check(is_valid_wifi_password(""), "open Wi-Fi password accepted");
    failures += check(!is_valid_wifi_password("short"), "short WPA passphrase rejected");

    CredentialFragments fragments;
    const std::array<std::uint8_t, 7> first = {1, 0, 2, 'c', 'a', 'p', 't'};
    const std::array<std::uint8_t, 6> second = {1, 1, 2, 'u', 'r', 'e'};
    failures += check(
        append_credential_fragment(&fragments, first.data(), first.size(), 1) &&
            !fragments.complete,
        "first credential fragment is buffered");
    failures += check(
        append_credential_fragment(&fragments, second.data(), second.size(), 1) &&
            fragments.complete && fragments.bytes == "capture",
        "ordered credential fragments are assembled");

    CredentialFragments out_of_order;
    failures += check(
        !append_credential_fragment(&out_of_order, second.data(), second.size(), 1),
        "out-of-order credential fragment rejected");

    return failures == 0 ? 0 : 1;
}
