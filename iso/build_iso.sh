#!/usr/bin/env bash
set -euo pipefail

if [ "$(id -u)" -ne 0 ]; then
    echo "ERROR: Run this script as root (e.g. sudo bash iso/build_iso.sh)."
    exit 1
fi

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"

ARCH="${1:-$(dpkg --print-architecture)}"
WITH_WEBENGINE="${WITH_WEBENGINE:-1}"
COMPRESSION="${COMPRESSION:-xz}"
DEBIAN_SUITE="${DEBIAN_SUITE:-trixie}"
TOS_VERSION="${TOS_VERSION:-1.0.0}"
EXPORT_DEB="${EXPORT_DEB:-0}"
OUTPUT_ISO="${OUTPUT_ISO:-${REPO_ROOT}/tos-${ARCH}.iso}"

case "$ARCH" in
    amd64|arm64) ;;
    *)
        echo "ERROR: Unsupported architecture '$ARCH'. Use 'amd64' or 'arm64'."
        exit 1
        ;;
esac

WORK_DIR="${REPO_ROOT}/work_${ARCH}"
ROOTFS="${WORK_DIR}/rootfs"
ISO_DIR="${WORK_DIR}/iso"

cleanup() {
    set +e
    for m in dev/pts dev proc sys run; do
        if mountpoint -q "${ROOTFS}/${m}" 2>/dev/null; then
            umount -lf "${ROOTFS}/${m}" 2>/dev/null || true
        fi
    done
}
trap cleanup EXIT

echo "================================================================"
echo " Building T OS Live ISO (LightDM)"
echo "   Arch        : ${ARCH}"
echo "   Base Suite  : Debian ${DEBIAN_SUITE}"
echo "   WebEngine   : ${WITH_WEBENGINE}"
echo "   Compression : ${COMPRESSION}"
echo "   Output ISO  : ${OUTPUT_ISO}"
echo "================================================================"

echo "[1/7] Installing host ISO build tools..."
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
HOST_PKGS=(debootstrap squashfs-tools xorriso mtools debian-archive-keyring)
if [ "$ARCH" = "amd64" ]; then
    HOST_PKGS+=(grub-pc-bin grub-efi-amd64-bin grub-common)
else
    HOST_PKGS+=(grub-efi-arm64-bin grub-common)
fi
apt-get install -y --no-install-recommends "${HOST_PKGS[@]}"

if [ ! -f "/usr/share/debootstrap/scripts/${DEBIAN_SUITE}" ]; then
    ln -sf /usr/share/debootstrap/scripts/sid "/usr/share/debootstrap/scripts/${DEBIAN_SUITE}"
fi

echo "[2/7] Bootstrapping minimal Debian ${DEBIAN_SUITE} (${ARCH}) rootfs..."
rm -rf "${WORK_DIR}"
mkdir -p "${ROOTFS}" "${ISO_DIR}/live" "${ISO_DIR}/boot/grub"

DEBOOT_ARGS=(--arch="${ARCH}" --variant=minbase)
if [ -f /usr/share/keyrings/debian-archive-keyring.gpg ]; then
    DEBOOT_ARGS+=(--keyring=/usr/share/keyrings/debian-archive-keyring.gpg)
fi
debootstrap "${DEBOOT_ARGS[@]}" "${DEBIAN_SUITE}" "${ROOTFS}" http://deb.debian.org/debian

cat > "${ROOTFS}/etc/apt/sources.list" <<EOF
deb http://deb.debian.org/debian ${DEBIAN_SUITE} main contrib non-free-firmware
deb http://deb.debian.org/debian ${DEBIAN_SUITE}-updates main contrib non-free-firmware
deb http://security.debian.org/debian-security ${DEBIAN_SUITE}-security main contrib non-free-firmware
EOF

echo "tos" > "${ROOTFS}/etc/hostname"
cat > "${ROOTFS}/etc/hosts" <<EOF
127.0.0.1 localhost
127.0.1.1 tos
::1       localhost ip6-localhost ip6-loopback
EOF

cat > "${ROOTFS}/usr/sbin/policy-rc.d" <<'EOF'
#!/bin/sh
exit 101
EOF
chmod +x "${ROOTFS}/usr/sbin/policy-rc.d"

for d in dev dev/pts proc sys; do
    mkdir -p "${ROOTFS}/${d}"
    mount --bind "/${d}" "${ROOTFS}/${d}"
done
mkdir -p "${ROOTFS}/run"
mount -t tmpfs tmpfs "${ROOTFS}/run"
cp -L /etc/resolv.conf "${ROOTFS}/etc/resolv.conf"

echo "[3/7] Staging T OS source tree, assets, and theme packs inside chroot..."
mkdir -p "${ROOTFS}/tmp/tos-src" "${ROOTFS}/usr/share/tos/assets" "${ROOTFS}/usr/share/tos/themes"
cp -a "${REPO_ROOT}/CMakeLists.txt" "${REPO_ROOT}/src" "${ROOTFS}/tmp/tos-src/"
if [ -d "${REPO_ROOT}/assets" ]; then
    cp -a "${REPO_ROOT}/assets/." "${ROOTFS}/usr/share/tos/assets/"
fi
if [ -d "${REPO_ROOT}/packaging/themes" ]; then
    cp -a "${REPO_ROOT}/packaging/themes/." "${ROOTFS}/usr/share/tos/themes/"
fi

echo "[4/7] Installing kernel, drivers, LightDM, GUI stack, and compiling T OS inside chroot..."
env DEBIAN_FRONTEND=noninteractive LC_ALL=C ARCH="${ARCH}" WITH_WEBENGINE="${WITH_WEBENGINE}" DEBIAN_SUITE="${DEBIAN_SUITE}" chroot "${ROOTFS}" /bin/bash -euo pipefail <<'CHROOT_EOF'
apt-get update

apt-get install -y --no-install-recommends \
    "linux-image-${ARCH}" \
    live-boot \
    systemd-sysv \
    sudo \
    locales \
    dbus \
    dbus-x11 \
    polkitd \
    ca-certificates \
    curl \
    nano \
    psmisc \
    procps \
    iproute2 \
    bash-completion \
    dpkg \
    binutils \
    zstd \
    xz-utils \
    file \
    desktop-file-utils \
    shared-mime-info \
    fuse3 \
    libfuse2t64 \
    7zip

apt-get install -y --no-install-recommends \
    network-manager \
    wpasupplicant \
    firmware-linux-free \
    firmware-misc-nonfree \
    firmware-iwlwifi \
    firmware-realtek \
    firmware-atheros \
    xserver-xorg-core \
    xserver-xorg-input-all \
    xserver-xorg-video-all \
    xserver-xorg-legacy \
    xinit \
    xauth \
    x11-xserver-utils \
    x11-utils \
    libxext6 \
    openbox \
    lightdm \
    lightdm-gtk-greeter \
    accountsservice \
    adwaita-icon-theme \
    papirus-icon-theme \
    gnome-themes-extra \
    mesa-vulkan-drivers \
    libgl1-mesa-dri \
    libglx-mesa0 \
    libegl-mesa0 \
    brightnessctl \
    pipewire \
    pipewire-pulse \
    pipewire-alsa \
    wireplumber \
    alsa-utils \
    xdg-desktop-portal \
    xdg-desktop-portal-gtk \
    xdg-utils \
    fonts-dejavu-core \
    fonts-noto-core \
    fonts-liberation

RUNTIME_PKGS=(
    libqt6widgets6
    libqt6gui6
    libqt6multimedia6
    libqt6multimediawidgets6
    libqt6svg6
    qt6-svg-plugins
    qt6-qpa-plugins
    qt6-image-formats-plugins
    ffmpeg
    gstreamer1.0-libav
    gstreamer1.0-plugins-base
    gstreamer1.0-plugins-good
    gstreamer1.0-plugins-bad
    gstreamer1.0-plugins-ugly
)
if [ "${WITH_WEBENGINE}" = "1" ]; then
    RUNTIME_PKGS+=(
        libqt6webenginecore6
        libqt6webenginecore6-bin
        libqt6webenginewidgets6
        libqt6webengine6-data
    )
fi
apt-get install -y --no-install-recommends "${RUNTIME_PKGS[@]}"

DISK_INSTALL_PKGS=(
    parted
    gdisk
    dosfstools
    e2fsprogs
    squashfs-tools
    rsync
    efibootmgr
    os-prober
    grub-common
    grub2-common
)
if [ "${ARCH}" = "amd64" ]; then
    DISK_INSTALL_PKGS+=(grub-efi-amd64-bin grub-pc-bin)
else
    DISK_INSTALL_PKGS+=(grub-efi-arm64-bin)
fi
apt-get install -y --no-install-recommends "${DISK_INSTALL_PKGS[@]}"

BUILD_PKGS=(
    cmake
    make
    g++
    pkg-config
    libx11-dev
    libxext-dev
    qt6-base-dev
    qt6-multimedia-dev
    qt6-svg-dev
)
if [ "${WITH_WEBENGINE}" = "1" ]; then
    BUILD_PKGS+=(qt6-webengine-dev)
fi
apt-get install -y --no-install-recommends "${BUILD_PKGS[@]}"

CMAKE_WE_FLAG=$([ "${WITH_WEBENGINE}" = "1" ] && echo ON || echo OFF)
cmake -B /tmp/tos-build -S /tmp/tos-src -DCMAKE_BUILD_TYPE=Release -DTOS_WITH_WEBENGINE="${CMAKE_WE_FLAG}"
cmake --build /tmp/tos-build -j"$(nproc)"
install -m 0755 /tmp/tos-build/cppos /usr/local/bin/cppos
strip /usr/local/bin/cppos || true

rm -rf /tmp/tos-src /tmp/tos-build
apt-get purge -y "${BUILD_PKGS[@]}"
apt-get autoremove --purge -y
apt-get clean
rm -rf /var/lib/apt/lists/* /var/cache/apt/archives/*.deb

echo "--- Verifying cppos shared libraries ---"
if ldd /usr/local/bin/cppos | grep -q "not found"; then
    ldd /usr/local/bin/cppos
    echo "ERROR: Missing shared libraries detected for /usr/local/bin/cppos!"
    exit 1
fi

sed -i 's/^# *en_US.UTF-8/en_US.UTF-8/' /etc/locale.gen
locale-gen en_US.UTF-8
update-locale LANG=en_US.UTF-8

mkdir -p /etc/sysctl.d
cat > /etc/sysctl.d/99-tos.conf <<'SYSCTL'
kernel.unprivileged_userns_clone=1
SYSCTL

mkdir -p /etc/X11
cat > /etc/X11/Xwrapper.config <<'XWRAP'
allowed_users=anybody
needs_root_rights=auto
XWRAP

getent group autologin >/dev/null 2>&1 || groupadd -r autologin
if ! id -u tos >/dev/null 2>&1; then
    useradd -m -s /bin/bash tos
fi
for grp in sudo video audio netdev plugdev render autologin; do
    if getent group "$grp" >/dev/null 2>&1; then
        usermod -aG "$grp" tos
    fi
done
echo "tos:tos" | chpasswd
echo "root:tos" | chpasswd
echo "tos ALL=(ALL) NOPASSWD: ALL" > /etc/sudoers.d/tos
chmod 0440 /etc/sudoers.d/tos

systemctl enable NetworkManager || true
systemctl enable lightdm.service || true

cat > /etc/os-release <<'OSREL'
PRETTY_NAME="T OS Desktop (Debian 13)"
NAME="T OS"
VERSION_ID="1.0"
VERSION="1.0 (Trixie)"
ID=tos
ID_LIKE=debian
HOME_URL="https://github.com"
OSREL
CHROOT_EOF

echo "[5/7] Installing LightDM, X11 session, Openbox, Polkit, and installer configs..."
mkdir -p "${ROOTFS}/usr/share/xsessions" \
         "${ROOTFS}/etc/lightdm/lightdm.conf.d" \
         "${ROOTFS}/etc/polkit-1/rules.d" \
         "${ROOTFS}/etc/skel/.config/openbox" \
         "${ROOTFS}/etc/skel/TOS_Space" \
         "${ROOTFS}/home/tos/.config/openbox" \
         "${ROOTFS}/home/tos/TOS_Space"

install -m 0644 "${SCRIPT_DIR}/config/tos.desktop" "${ROOTFS}/usr/share/xsessions/tos.desktop"
install -m 0755 "${SCRIPT_DIR}/config/tos-session" "${ROOTFS}/usr/local/bin/tos-session"
install -m 0644 "${SCRIPT_DIR}/config/openbox-rc.xml" "${ROOTFS}/usr/share/tos/openbox-rc.xml"
install -m 0644 "${SCRIPT_DIR}/config/openbox-rc.xml" "${ROOTFS}/etc/skel/.config/openbox/rc.xml"
install -m 0644 "${SCRIPT_DIR}/config/openbox-rc.xml" "${ROOTFS}/home/tos/.config/openbox/rc.xml"
install -m 0644 "${SCRIPT_DIR}/config/50-tos-live.rules" "${ROOTFS}/etc/polkit-1/rules.d/50-tos-live.rules"
install -m 0755 "${SCRIPT_DIR}/config/tos-install-disk.sh" "${ROOTFS}/usr/local/sbin/tos-install-disk"
install -m 0755 "${SCRIPT_DIR}/config/tos-update" "${ROOTFS}/usr/local/bin/tos-update"
echo "${TOS_VERSION:-1.0.0}" > "${ROOTFS}/etc/tos-version"
if [ -n "${TOS_REPO:-}" ]; then
    echo "${TOS_REPO}" > "${ROOTFS}/etc/tos-repo"
fi

chmod -R a+rX "${ROOTFS}/usr/share/tos"

cat > "${ROOTFS}/etc/lightdm/lightdm.conf.d/50-tos.conf" <<'EOF'
[Seat:*]
user-session=tos
greeter-session=lightdm-gtk-greeter
greeter-hide-users=false
autologin-user=tos
autologin-user-timeout=0
autologin-session=tos
EOF

GREETER_BG="#09090b"
for wp in wallpaper.png wallpaper.jpg wallpaper.jpeg wallpaper.webp wallpaper.bmp; do
    if [ -f "${ROOTFS}/usr/share/tos/assets/${wp}" ]; then
        GREETER_BG="/usr/share/tos/assets/${wp}"
        break
    fi
done

cat > "${ROOTFS}/etc/lightdm/lightdm-gtk-greeter.conf" <<EOF
[greeter]
theme-name=Adwaita-dark
icon-theme-name=Papirus-Dark
background=${GREETER_BG}
position=50%,center 50%,center
default-user-image=#avatar-default
EOF

rm -rf "${ROOTFS}/etc/systemd/system/getty@tty1.service.d"
chroot "${ROOTFS}" chown -R tos:tos /home/tos

if [ "${EXPORT_DEB}" = "1" ]; then
    DEB_VER="${TOS_VERSION#v}"
    if ! [[ "${DEB_VER}" =~ ^[0-9] ]]; then
        DEB_VER="0.0.${DEB_VER//[^a-zA-Z0-9.+~-]/}"
    fi
    PKG_NAME="tos-desktop_${DEB_VER}_${ARCH}"
    PKG_STAGE="${WORK_DIR}/${PKG_NAME}"
    rm -rf "${PKG_STAGE}"
    mkdir -p "${PKG_STAGE}/DEBIAN" "${PKG_STAGE}/usr/local/bin" "${PKG_STAGE}/usr/local/sbin"              "${PKG_STAGE}/usr/share/tos/assets" "${PKG_STAGE}/usr/share/tos/themes"              "${PKG_STAGE}/usr/share/xsessions" "${PKG_STAGE}/etc"
    install -m 0755 "${ROOTFS}/usr/local/bin/cppos" "${PKG_STAGE}/usr/local/bin/cppos"
    install -m 0755 "${ROOTFS}/usr/local/bin/tos-session" "${PKG_STAGE}/usr/local/bin/tos-session"
    install -m 0755 "${ROOTFS}/usr/local/bin/tos-update" "${PKG_STAGE}/usr/local/bin/tos-update"
    install -m 0755 "${ROOTFS}/usr/local/sbin/tos-install-disk" "${PKG_STAGE}/usr/local/sbin/tos-install-disk"
    install -m 0644 "${ROOTFS}/usr/share/xsessions/tos.desktop" "${PKG_STAGE}/usr/share/xsessions/tos.desktop"
    install -m 0644 "${ROOTFS}/usr/share/tos/openbox-rc.xml" "${PKG_STAGE}/usr/share/tos/openbox-rc.xml"
    if [ -d "${ROOTFS}/usr/share/tos/assets" ]; then
        cp -a "${ROOTFS}/usr/share/tos/assets/." "${PKG_STAGE}/usr/share/tos/assets/"
    fi
    if [ -d "${ROOTFS}/usr/share/tos/themes" ]; then
        cp -a "${ROOTFS}/usr/share/tos/themes/." "${PKG_STAGE}/usr/share/tos/themes/"
    fi
    echo "${DEB_VER}" > "${PKG_STAGE}/etc/tos-version"
    if [ -n "${TOS_REPO:-}" ]; then
        echo "${TOS_REPO}" > "${PKG_STAGE}/etc/tos-repo"
    fi
    cat > "${PKG_STAGE}/DEBIAN/control" <<DEBCTL
Package: tos-desktop
Version: ${DEB_VER}
Section: x11
Priority: optional
Architecture: ${ARCH}
Maintainer: T-OS
Description: T OS Desktop Shell OTA Update Package (Debian 13 Trixie)
DEBCTL
    dpkg-deb --build --root-owner-group "${PKG_STAGE}" "${REPO_ROOT}/${PKG_NAME}.deb"
    (cd "${REPO_ROOT}" && sha256sum "${PKG_NAME}.deb" > "${PKG_NAME}.deb.sha256")
    rm -rf "${PKG_STAGE}"
fi

rm -f "${ROOTFS}/usr/sbin/policy-rc.d" "${ROOTFS}/etc/resolv.conf"
rm -rf "${ROOTFS}/tmp/"* "${ROOTFS}/var/tmp/"* "${ROOTFS}/var/log/"*.log

cleanup

echo "[6/7] Extracting kernel/initrd and compressing SquashFS (${COMPRESSION})..."
KERNEL_FILE="$(ls -1 "${ROOTFS}"/boot/vmlinuz-* | sort -V | tail -n1)"
INITRD_FILE="$(ls -1 "${ROOTFS}"/boot/initrd.img-* | sort -V | tail -n1)"
cp "${KERNEL_FILE}" "${ISO_DIR}/live/vmlinuz"
cp "${INITRD_FILE}" "${ISO_DIR}/live/initrd.img"

SQFS_ARGS=(-b 1M -e boot)
if [ "$COMPRESSION" = "zstd" ]; then
    SQFS_ARGS=(-comp zstd -Xcompression-level 15 "${SQFS_ARGS[@]}")
else
    SQFS_ARGS=(-comp xz "${SQFS_ARGS[@]}")
fi
mksquashfs "${ROOTFS}" "${ISO_DIR}/live/filesystem.squashfs" "${SQFS_ARGS[@]}"

echo "[7/7] Building bootable GRUB ISO..."
cp "${SCRIPT_DIR}/config/grub.cfg" "${ISO_DIR}/boot/grub/grub.cfg"
grub-mkrescue -o "${OUTPUT_ISO}" "${ISO_DIR}" -- -volid "TOS_LIVE"

echo "================================================================"
echo " SUCCESS: Built ${OUTPUT_ISO}"
ls -lh "${OUTPUT_ISO}"
sha256sum "${OUTPUT_ISO}" | tee "${OUTPUT_ISO}.sha256"
echo "================================================================"
