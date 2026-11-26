#!/bin/sh
# Run as root on the board. Existing hotspot credentials are preserved.
set -eu
PORTAL_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
test "$(id -u)" = 0 || { echo 'Run with sudo'; exit 1; }
for tool in python3 nmcli iw ffmpeg; do
    command -v "$tool" >/dev/null || { echo "Missing dependency: $tool"; exit 1; }
done
if ! nmcli connection show apsta-hotspot >/dev/null 2>&1; then
    : "${HOTSPOT_PASSWORD:?Set HOTSPOT_PASSWORD (8 to 63 characters) for a new hotspot}"
    nmcli connection add type wifi ifname wlan1 con-name apsta-hotspot ssid "${HOTSPOT_SSID:-OmniEgo-135}"
    nmcli connection modify apsta-hotspot 802-11-wireless.mode ap wifi-sec.key-mgmt wpa-psk wifi-sec.psk "$HOTSPOT_PASSWORD"
fi
nmcli connection modify apsta-hotspot connection.autoconnect no ipv4.method shared ipv4.addresses 10.42.0.1/24 ipv6.method disabled
nmcli connection modify apsta-hotspot 802-11-wireless.band a 802-11-wireless.channel 36
install -d /usr/local/lib/wifi-portal /etc/NetworkManager/dnsmasq-shared.d
install -m 0755 "$PORTAL_DIR/../../backend/wifi_portal/server.py" /usr/local/lib/wifi-portal/wifi_portal.py
cp -R "$PORTAL_DIR/../../web" /usr/local/lib/wifi-portal/
install -m 0644 "$PORTAL_DIR/../../logo/magine-transparent.png" /usr/local/lib/wifi-portal/magine-logo.png
install -m 0755 "$PORTAL_DIR/start-hotspot.sh" /usr/local/lib/wifi-portal/start-hotspot.sh
install -m 0644 "$PORTAL_DIR/wifi-portal.service" "$PORTAL_DIR/apsta-hotspot.service" /etc/systemd/system/
install -m 0644 "$PORTAL_DIR/captive-portal.conf" /etc/NetworkManager/dnsmasq-shared.d/captive-portal.conf
if systemctl cat bt-wifi-provision.service >/dev/null 2>&1; then
    systemctl disable --now bt-wifi-provision.service
fi
systemctl daemon-reload
systemctl enable apsta-hotspot.service wifi-portal.service
nmcli connection down apsta-hotspot >/dev/null 2>&1 || true
systemctl restart apsta-hotspot.service
systemctl restart wifi-portal.service
echo 'Portal: http://10.42.0.1/ (connect phone to board hotspot)'
