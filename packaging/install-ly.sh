#!/bin/sh
set -e

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"

apt-get update
apt-get install -y --no-install-recommends git build-essential libpam0g-dev libxcb-xkb-dev xserver-xorg xinit xauth dbus-x11

if ! command -v zig >/dev/null 2>&1; then
    apt-get install -y --no-install-recommends zig || {
        echo "zig compiler not available in apt; install zig 0.14+ from ziglang.org first" >&2
        exit 1
    }
fi

install -d /usr/share/xsessions /usr/share/tos/assets /usr/share/tos/themes
install -m 0644 "$SCRIPT_DIR/tos.desktop" /usr/share/xsessions/tos.desktop
install -m 0755 "$SCRIPT_DIR/tos-session" /usr/local/bin/tos-session
if [ -d "$SCRIPT_DIR/themes" ]; then
    cp -f "$SCRIPT_DIR"/themes/*.json /usr/share/tos/themes/ 2>/dev/null || true
fi

TMP_BUILD="$(mktemp -d)"
trap 'rm -rf "$TMP_BUILD"' EXIT
git clone --depth 1 https://codeberg.org/fairyglade/ly.git "$TMP_BUILD/ly"
cd "$TMP_BUILD/ly"
zig build
zig build installexe -Dinit_system=systemd

systemctl disable getty@tty2.service || true
if [ -f /etc/systemd/system/ly@.service ] || [ -f /usr/lib/systemd/system/ly@.service ]; then
    systemctl enable ly@tty2.service
else
    systemctl enable ly.service
fi
