#!/usr/bin/env bash
set -euo pipefail

# ==============================================================================
# T OS Native Disk & Partition Installer (UEFI + Legacy BIOS GRUB)
# Usage:
#   sudo /usr/local/sbin/tos-install-disk \
#       --mode disk|partition \
#       --target /dev/vda \
#       [--efi /dev/sda1] \
#       --user tos \
#       --password tos \
#       --hostname tos
# ==============================================================================

if [ "$(id -u)" -ne 0 ]; then
    echo "ERROR: Must be run as root."
    exit 1
fi

MODE="disk"
TARGET=""
EFI_PART=""
USERNAME="tos"
PASSWORD="tos"
HOSTNAME="tos"

while [ $# -gt 0 ]; do
    case "$1" in
        --mode)     MODE="${2:-}"; shift 2 ;;
        --target)   TARGET="${2:-}"; shift 2 ;;
        --efi)      EFI_PART="${2:-}"; shift 2 ;;
        --user)     USERNAME="${2:-}"; shift 2 ;;
        --password) PASSWORD="${2:-}"; shift 2 ;;
        --hostname) HOSTNAME="${2:-}"; shift 2 ;;
        *)
            echo "ERROR: Unknown argument: $1"
            exit 1
            ;;
    esac
done

if [ -z "$TARGET" ] || [ ! -b "$TARGET" ]; then
    echo "ERROR: Invalid or missing block device: '${TARGET}'"
    exit 1
fi

if ! [[ "$USERNAME" =~ ^[a-z_][a-z0-9_-]{0,30}$ ]]; then
    echo "ERROR: Invalid username '${USERNAME}'. Use lowercase letters, numbers, '-' or '_'."
    exit 1
fi

if ! [[ "$HOSTNAME" =~ ^[a-zA-Z0-9][a-zA-Z0-9-]{0,62}$ ]]; then
    echo "ERROR: Invalid hostname '${HOSTNAME}'."
    exit 1
fi

ARCH="$(dpkg --print-architecture)"
MNT="/mnt/tos_install"
SQUASHFS=""

for cand in \
    /run/live/medium/live/filesystem.squashfs \
    /lib/live/mount/medium/live/filesystem.squashfs \
    /cdrom/live/filesystem.squashfs; do
    if [ -f "$cand" ]; then
        SQUASHFS="$cand"
        break
    fi
done

part_path() {
    local dev="$1"
    local num="$2"
    if [[ "$dev" =~ [0-9]$ ]]; then
        echo "${dev}p${num}"
    else
        echo "${dev}${num}"
    fi
}

cleanup() {
    set +e
    for m in dev/pts dev proc sys run boot/efi; do
        if mountpoint -q "${MNT}/${m}" 2>/dev/null; then
            umount -lf "${MNT}/${m}" 2>/dev/null || true
        fi
    done
    if mountpoint -q "${MNT}" 2>/dev/null; then
        umount -lf "${MNT}" 2>/dev/null || true
    fi
}
trap cleanup EXIT

echo "================================================================"
echo " T OS Disk Installer"
echo "   Mode     : ${MODE}"
echo "   Target   : ${TARGET}"
echo "   Arch     : ${ARCH}"
echo "   User     : ${USERNAME}"
echo "   Hostname : ${HOSTNAME}"
echo "================================================================"

echo "[PROGRESS:5] Unmounting any existing partitions on ${TARGET}..."
while read -r mp; do
    [ -n "$mp" ] && umount -lf "$mp" 2>/dev/null || true
done < <(lsblk -nr -o MOUNTPOINT "$TARGET" 2>/dev/null || true)

ROOT_PART=""
PARENT_DISK=""

if [ "$MODE" = "disk" ]; then
    PARENT_DISK="$TARGET"
    echo "[PROGRESS:12] Creating GPT partition table on ${PARENT_DISK}..."
    wipefs -af "$PARENT_DISK" || true
    parted -s "$PARENT_DISK" mklabel gpt

    if [ "$ARCH" = "amd64" ]; then
        # Partition 1: BIOS boot (for Legacy BIOS GRUB on GPT)
        # Partition 2: EFI System Partition (512 MiB FAT32)
        # Partition 3: Root filesystem (ext4)
        parted -s "$PARENT_DISK" mkpart primary 1MiB 3MiB
        parted -s "$PARENT_DISK" set 1 bios_grub on
        parted -s "$PARENT_DISK" mkpart ESP fat32 3MiB 515MiB
        parted -s "$PARENT_DISK" set 2 esp on
        parted -s "$PARENT_DISK" mkpart primary ext4 515MiB 100%

        partprobe "$PARENT_DISK" 2>/dev/null || true
        udevadm settle 2>/dev/null || sleep 2

        EFI_PART="$(part_path "$PARENT_DISK" 2)"
        ROOT_PART="$(part_path "$PARENT_DISK" 3)"
    else
        # ARM64 (UEFI: QEMU virt + ARM laptops/SBCs)
        parted -s "$PARENT_DISK" mkpart ESP fat32 1MiB 513MiB
        parted -s "$PARENT_DISK" set 1 esp on
        parted -s "$PARENT_DISK" mkpart primary ext4 513MiB 100%

        partprobe "$PARENT_DISK" 2>/dev/null || true
        udevadm settle 2>/dev/null || sleep 2

        EFI_PART="$(part_path "$PARENT_DISK" 1)"
        ROOT_PART="$(part_path "$PARENT_DISK" 2)"
    fi

    echo "[PROGRESS:20] Formatting EFI (${EFI_PART}) and Root (${ROOT_PART})..."
    mkfs.vfat -F 32 -n TOS_EFI "$EFI_PART"
    mkfs.ext4 -F -L TOS_ROOT "$ROOT_PART"

elif [ "$MODE" = "partition" ]; then
    ROOT_PART="$TARGET"
    PKNAME="$(lsblk -no PKNAME "$ROOT_PART" 2>/dev/null | head -n1 || true)"
    if [ -n "$PKNAME" ]; then
        PARENT_DISK="/dev/${PKNAME}"
    fi

    # Auto-detect EFI partition on same disk if user did not specify one
    if [ -z "$EFI_PART" ] && [ -n "$PARENT_DISK" ]; then
        EFI_PART="$(lsblk -nr -o PATH,PARTTYPE "$PARENT_DISK" 2>/dev/null | awk 'tolower($2)=="c12a7328-f81f-11d2-ba4b-00a0c93ec93b"{print $1; exit}' || true)"
    fi

    echo "[PROGRESS:20] Formatting target partition ${ROOT_PART} as ext4..."
    mkfs.ext4 -F -L TOS_ROOT "$ROOT_PART"
else
    echo "ERROR: Unsupported mode '${MODE}'. Use 'disk' or 'partition'."
    exit 1
fi

echo "[PROGRESS:28] Mounting target root filesystem..."
mkdir -p "$MNT"
mount "$ROOT_PART" "$MNT"

if [ -n "$EFI_PART" ] && [ -b "$EFI_PART" ]; then
    mkdir -p "${MNT}/boot/efi"
    mount "$EFI_PART" "${MNT}/boot/efi"
fi

echo "[PROGRESS:35] Copying T OS system files to disk (this may take 1-3 minutes)..."
if [ -n "$SQUASHFS" ] && command -v unsquashfs >/dev/null 2>&1; then
    echo "Extracting pristine rootfs from ${SQUASHFS}..."
    unsquashfs -f -d "$MNT" "$SQUASHFS" >/dev/null
else
    echo "SquashFS not found; syncing live root via rsync..."
    rsync -aAX --info=progress2 \
        --exclude='/dev/*' \
        --exclude='/proc/*' \
        --exclude='/sys/*' \
        --exclude='/tmp/*' \
        --exclude='/run/*' \
        --exclude='/mnt/*' \
        --exclude='/media/*' \
        --exclude='/lost+found' \
        / "$MNT"
fi

# Ensure kernel & initrd exist in /boot on the installed disk
mkdir -p "${MNT}/boot"
if ! ls "${MNT}"/boot/vmlinuz-* >/dev/null 2>&1; then
    KVER="$(uname -r)"
    if [ -f /run/live/medium/live/vmlinuz ]; then
        cp /run/live/medium/live/vmlinuz "${MNT}/boot/vmlinuz-${KVER}"
    fi
    if [ -f /run/live/medium/live/initrd.img ]; then
        cp /run/live/medium/live/initrd.img "${MNT}/boot/initrd.img-${KVER}"
    fi
fi

echo "[PROGRESS:70] Generating /etc/fstab and system identity..."
ROOT_UUID="$(blkid -s UUID -o value "$ROOT_PART")"
cat > "${MNT}/etc/fstab" <<EOF
# /etc/fstab: static file system information for T OS
UUID=${ROOT_UUID}  /          ext4  errors=remount-ro  0  1
EOF

if [ -n "$EFI_PART" ] && [ -b "$EFI_PART" ]; then
    EFI_UUID="$(blkid -s UUID -o value "$EFI_PART")"
    if [ -n "$EFI_UUID" ]; then
        echo "UUID=${EFI_UUID}  /boot/efi  vfat  umask=0077         0  1" >> "${MNT}/etc/fstab"
    fi
fi

echo "$HOSTNAME" > "${MNT}/etc/hostname"
cat > "${MNT}/etc/hosts" <<EOF
127.0.0.1 localhost
127.0.1.1 ${HOSTNAME}
::1       localhost ip6-localhost ip6-loopback
EOF

echo "[PROGRESS:78] Preparing chroot and configuring user '${USERNAME}'..."
for d in dev dev/pts proc sys run; do
    mkdir -p "${MNT}/${d}"
    mount --bind "/${d}" "${MNT}/${d}"
done

env \
    DEBIAN_FRONTEND=noninteractive \
    TARGET_USER="${USERNAME}" \
    TARGET_PASS="${PASSWORD}" \
    TARGET_HOST="${HOSTNAME}" \
    ARCH="${ARCH}" \
    PARENT_DISK="${PARENT_DISK}" \
    EFI_PART="${EFI_PART}" \
    chroot "${MNT}" /bin/bash -euo pipefail <<'CHROOT_EOF'
# Configure user account
if [ "$TARGET_USER" != "tos" ]; then
    if ! id -u "$TARGET_USER" >/dev/null 2>&1; then
        useradd -m -s /bin/bash -G sudo,video,audio,netdev,plugdev,render "$TARGET_USER"
    fi
    if [ -d /home/tos ]; then
        cp -a /home/tos/. "/home/${TARGET_USER}/"
        chown -R "${TARGET_USER}:${TARGET_USER}" "/home/${TARGET_USER}"
    fi
    echo "${TARGET_USER} ALL=(ALL) NOPASSWD: ALL" > "/etc/sudoers.d/${TARGET_USER}"
    chmod 0440 "/etc/sudoers.d/${TARGET_USER}"
    rm -f /etc/sudoers.d/tos
    userdel -r tos 2>/dev/null || true
fi

echo "${TARGET_USER}:${TARGET_PASS}" | chpasswd
echo "root:${TARGET_PASS}" | chpasswd

# Update TTY1 autologin & Polkit rules for the installed username
if [ -f /etc/systemd/system/getty@tty1.service.d/override.conf ]; then
    sed -i "s/--autologin [^ ]*/--autologin ${TARGET_USER}/" /etc/systemd/system/getty@tty1.service.d/override.conf
fi
if [ -f /etc/polkit-1/rules.d/50-tos-live.rules ]; then
    sed -i "s/subject.user === \"[^\"]*\"/subject.user === \"${TARGET_USER}\"/" /etc/polkit-1/rules.d/50-tos-live.rules
fi

# Update T OS internal hostname/username branding inside TOS_Space
mkdir -p "/home/${TARGET_USER}/TOS_Space/.os_etc"
echo "$TARGET_HOST" > "/home/${TARGET_USER}/TOS_Space/.os_etc/hostname"
echo "$TARGET_USER" > "/home/${TARGET_USER}/TOS_Space/.os_etc/username"
chown -R "${TARGET_USER}:${TARGET_USER}" "/home/${TARGET_USER}/TOS_Space"

# Configure GRUB branding and OS prober (for dual-booting Windows/other Linux)
mkdir -p /etc/default
cat > /etc/default/grub <<'GRUBDEF'
GRUB_DEFAULT=0
GRUB_TIMEOUT=3
GRUB_DISTRIBUTOR="T OS"
GRUB_CMDLINE_LINUX_DEFAULT="quiet"
GRUB_CMDLINE_LINUX=""
GRUB_DISABLE_OS_PROBER=false
GRUBDEF

echo "[PROGRESS:86] Installing GRUB bootloader (UEFI + BIOS)..."
if [ "$ARCH" = "amd64" ]; then
    if [ -n "$EFI_PART" ] && [ -d /boot/efi ]; then
        # --removable writes /boot/efi/EFI/BOOT/BOOTX64.EFI so QEMU & any UEFI motherboard boots reliably
        grub-install --target=x86_64-efi --efi-directory=/boot/efi --bootloader-id=TOS --removable --recheck || true
        if [ -d /sys/firmware/efi/efivars ]; then
            grub-install --target=x86_64-efi --efi-directory=/boot/efi --bootloader-id=TOS --recheck || true
        fi
    fi
    if [ -n "$PARENT_DISK" ] && [ -b "$PARENT_DISK" ]; then
        grub-install --target=i386-pc --recheck "$PARENT_DISK" || true
    fi
else
    if [ -n "$EFI_PART" ] && [ -d /boot/efi ]; then
        grub-install --target=arm64-efi --efi-directory=/boot/efi --bootloader-id=TOS --removable --recheck || true
        if [ -d /sys/firmware/efi/efivars ]; then
            grub-install --target=arm64-efi --efi-directory=/boot/efi --bootloader-id=TOS --recheck || true
        fi
    fi
fi

echo "[PROGRESS:94] Generating /boot/grub/grub.cfg..."
update-grub
CHROOT_EOF

sync
cleanup

echo "[PROGRESS:100] Installation complete! Remove the ISO/USB and reboot into T OS."
