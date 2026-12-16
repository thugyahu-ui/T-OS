#!/bin/sh
set -e

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"

apt-get update
apt-get install -y --no-install-recommends lightdm lightdm-gtk-greeter xserver-xorg xinit xauth dbus-x11

install -d /usr/share/xsessions /etc/lightdm/lightdm.conf.d /usr/share/tos/assets /usr/share/tos/themes
install -m 0644 "$SCRIPT_DIR/tos.desktop" /usr/share/xsessions/tos.desktop
install -m 0755 "$SCRIPT_DIR/tos-session" /usr/local/bin/tos-session
if [ -d "$SCRIPT_DIR/themes" ]; then
    cp -f "$SCRIPT_DIR"/themes/*.json /usr/share/tos/themes/ 2>/dev/null || true
fi

cat <<'EOF' > /etc/lightdm/lightdm.conf.d/50-tos.conf
[Seat:*]
user-session=tos
greeter-session=lightdm-gtk-greeter
greeter-hide-users=false
EOF

if [ "$1" = "--autologin" ] && [ -n "$2" ]; then
    getent group autologin >/dev/null 2>&1 || groupadd -r autologin
    usermod -aG autologin "$2" 2>/dev/null || true
    cat <<EOF >> /etc/lightdm/lightdm.conf.d/50-tos.conf
autologin-user=$2
autologin-user-timeout=0
autologin-session=tos
EOF
fi

BG_LINE="background=#09090b"
if [ -f /usr/share/tos/assets/wallpaper.png ]; then
    BG_LINE="background=/usr/share/tos/assets/wallpaper.png"
fi

cat <<EOF > /etc/lightdm/lightdm-gtk-greeter.conf
[greeter]
theme-name=Adwaita-dark
icon-theme-name=Adwaita
$BG_LINE
position=50%,center 50%,center
EOF

systemctl enable lightdm.service
