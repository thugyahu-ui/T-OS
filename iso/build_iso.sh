#!/usr/bin/env bash
set -euo pipefail

# ==============================================================================
# T OS Bootable ISO Builder (Debian 13 Trixie - amd64 BIOS+UEFI / arm64 UEFI)
# Usage:
#   sudo bash iso/build_iso.sh [amd64|arm64]
# Optional env vars:
#   WITH_WEBENGINE=1|0   (default: 1)
#   COMPRESSION=xz|zstd  (default: xz)
#   DEBIAN_SUITE=trixie  (default: trixie)
#   OUTPUT_ISO=tos-amd64.iso
# ==============================================================================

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
echo " Building T OS Live ISO"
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

# Ubuntu 24.04 debootstrap may lack a dedicated trixie script; sid script works identically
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

# Prevent daemons from starting inside chroot
cat > "${ROOTFS}/usr/sbin/policy-rc.d" <<'EOF'
#!/bin/sh
exit 101
EOF
chmod +x "${ROOTFS}/usr/sbin/policy-rc.d"

# Bind host virtual filesystems into chroot
for d in dev dev/pts proc sys; do
    mkdir -p "${ROOTFS}/${d}"
    mount --bind "/${d}" "${ROOTFS}/${d}"
done
mkdir -p "${ROOTFS}/run"
mount -t tmpfs tmpfs "${ROOTFS}/run"
cp -L /etc/resolv.conf "${ROOTFS}/etc/resolv.conf"

echo "[3/7] Staging T OS source tree inside chroot..."
mkdir -p "${ROOTFS}/tmp/tos-src"
cp -a "${REPO_ROOT}/CMakeLists.txt" "${REPO_ROOT}/src" "${ROOTFS}/tmp/tos-src/"

echo "[4/7] Installing kernel, drivers, GUI stack, and compiling T OS inside chroot..."
env     DEBIAN_FRONTEND=noninteractive     LC_ALL=C     ARCH="${ARCH}"     WITH_WEBENGINE="${WITH_WEBENGINE}"     DEBIAN_SUITE="${DEBIAN_SUITE}"     chroot "${ROOTFS}" /bin/bash -euo pipefail <<'CHROOT_EOF'
apt-get update

# Core system, kernel, and live-boot
apt-get install -y --no-install-recommends     "linux-image-${ARCH}"     live-boot     systemd-sysv     sudo     locales     dbus     dbus-x11     polkitd     ca-certificates     curl     nano     psmisc     procps     iproute2     bash-completion     dpkg     7zip

# Networking, firmware, audio, Xorg, Mesa, and borderless Openbox
apt-get install -y --no-install-recommends     network-manager     wpasupplicant     firmware-linux-free     firmware-misc-nonfree     firmware-iwlwifi     firmware-realtek     firmware-atheros     xserver-xorg-core     xserver-xorg-input-all     xserver-xorg-video-all     xserver-xorg-legacy     xinit     x11-xserver-utils     x11-utils     openbox     mesa-vulkan-drivers     libgl1-mesa-dri     libglx-mesa0     libegl-mesa0     brightnessctl     pipewire     pipewire-pulse     pipewire-alsa     wireplumber     alsa-utils     xdg-desktop-portal     xdg-desktop-portal-gtk     xdg-utils     fonts-dejavu-core     fonts-noto-core     fonts-liberation

# T OS Qt6 & multimedia runtime libraries (explicitly marked manual so autoremove keeps them)
RUNTIME_PKGS=(
    libqt6widgets6
    libqt6gui6
    libqt6multimedia6
    libqt6multimediawidgets6
    libqt6svg6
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
        libqt6webenginewidgets6
        libqt6webengine6-data
    )
fi
apt-get install -y --no-install-recommends "${RUNTIME_PKGS[@]}"

# Disk installer & GRUB bootloader packages (UEFI + Legacy BIOS)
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


# Temporary build toolchain to compile cppos against exact Debian Trixie ABI
BUILD_PKGS=(
    cmake
    make
    g++
    pkg-config
    libx11-dev
    qt6-base-dev
    qt6-multimedia-dev
    qt6-svg-dev
)
if [ "${WITH_WEBENGINE}" = "1" ]; then
    BUILD_PKGS+=(qt6-webengine-dev)
fi
apt-get install -y --no-install-recommends "${BUILD_PKGS[@]}"

# Compile T OS
CMAKE_WE_FLAG=$([ "${WITH_WEBENGINE}" = "1" ] && echo ON || echo OFF)
cmake -B /tmp/tos-build -S /tmp/tos-src -DCMAKE_BUILD_TYPE=Release -DTOS_WITH_WEBENGINE="${CMAKE_WE_FLAG}"
cmake --build /tmp/tos-build -j"$(nproc)"
install -m 0755 /tmp/tos-build/cppos /usr/local/bin/cppos
strip /usr/local/bin/cppos || true

# Clean up build sources & temporary -dev toolchain
rm -rf /tmp/tos-src /tmp/tos-build
apt-get purge -y "${BUILD_PKGS[@]}"
apt-get autoremove --purge -y
apt-get clean
rm -rf /var/lib/apt/lists/* /var/cache/apt/archives/*.deb

# Verify zero missing shared libraries on the final cppos binary
echo "--- Verifying cppos shared libraries ---"
if ldd /usr/local/bin/cppos | grep -q "not found"; then
    ldd /usr/local/bin/cppos
    echo "ERROR: Missing shared libraries detected for /usr/local/bin/cppos!"
    exit 1
fi

# Configure locale
sed -i 's/^# *en_US.UTF-8/en_US.UTF-8/' /etc/locale.gen
locale-gen en_US.UTF-8
update-locale LANG=en_US.UTF-8

# Enable unprivileged user namespaces for T OS container sandboxing (Tier 1)
mkdir -p /etc/sysctl.d
cat > /etc/sysctl.d/99-tos.conf <<'SYSCTL'
kernel.unprivileged_userns_clone=1
SYSCTL

# Allow non-root startx on TTY1
mkdir -p /etc/X11
cat > /etc/X11/Xwrapper.config <<'XWRAP'
allowed_users=anybody
needs_root_rights=auto
XWRAP

# Create live user 'tos' (password: tos)
if ! id -u tos >/dev/null 2>&1; then
    useradd -m -s /bin/bash -G sudo,video,audio,netdev,plugdev,render tos
fi
echo "tos:tos" | chpasswd
echo "root:tos" | chpasswd
echo "tos ALL=(ALL) NOPASSWD: ALL" > /etc/sudoers.d/tos
chmod 0440 /etc/sudoers.d/tos

# Enable networking service
systemctl enable NetworkManager || true

# Brand /etc/os-release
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

echo "[5/7] Installing T OS autologin, Xorg session, Openbox, and Polkit configs..."
mkdir -p "${ROOTFS}/etc/systemd/system/getty@tty1.service.d"
cp "${SCRIPT_DIR}/config/autologin.conf" "${ROOTFS}/etc/systemd/system/getty@tty1.service.d/override.conf"

mkdir -p "${ROOTFS}/etc/polkit-1/rules.d"
cp "${SCRIPT_DIR}/config/50-tos-live.rules" "${ROOTFS}/etc/polkit-1/rules.d/50-tos-live.rules"

cp "${SCRIPT_DIR}/config/bash_profile" "${ROOTFS}/home/tos/.bash_profile"
cp "${SCRIPT_DIR}/config/xinitrc" "${ROOTFS}/home/tos/.xinitrc"
chmod +x "${ROOTFS}/home/tos/.xinitrc"

mkdir -p "${ROOTFS}/home/tos/.config/openbox" "${ROOTFS}/home/tos/TOS_Space"
cp "${SCRIPT_DIR}/config/openbox-rc.xml" "${ROOTFS}/home/tos/.config/openbox/rc.xml"
install -m 0755 "${SCRIPT_DIR}/config/tos-install-disk.sh" "${ROOTFS}/usr/local/sbin/tos-install-disk"
chroot "${ROOTFS}" chown -R tos:tos /home/tos

# Remove chroot daemon blocker and temporary DNS file
rm -f "${ROOTFS}/usr/sbin/policy-rc.d" "${ROOTFS}/etc/resolv.conf"
rm -rf "${ROOTFS}/tmp/"* "${ROOTFS}/var/tmp/"* "${ROOTFS}/var/log/"*.log

# Unmount virtual filesystems before packing SquashFS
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
