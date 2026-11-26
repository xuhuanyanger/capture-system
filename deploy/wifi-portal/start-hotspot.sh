#!/bin/sh
set -eu
# Virtual interfaces may appear before NetworkManager has registered them.
attempt=0
while [ "$attempt" -lt 30 ]; do
    if [ -d /sys/class/net/wlan0 ]; then
        if [ ! -d /sys/class/net/wlan1 ]; then
            /usr/sbin/iw dev wlan0 interface add wlan1 type __ap || true
        fi
        if /usr/bin/nmcli -w 10 connection up apsta-hotspot; then
            exit 0
        fi
    fi
    attempt=$((attempt + 1))
    sleep 2
done
echo 'Hotspot interface failed to become ready' >&2
exit 1
