<div align="center">
  <img src="assets/logo.png" alt="T OS Logo" width="150" />
  <h1>T OS</h1>
  <p><b>A minimal, lightweight Linux distribution built on Debian 13 with a native C++ / Qt6 desktop.</b></p>

  <p>
    <img src="https://img.shields.io/badge/Base-Debian%2013-A81D33?style=for-the-badge&logo=debian&logoColor=white" alt="Debian 13" />
    <img src="https://img.shields.io/badge/Language-C%20%2F%20C++-00599C?style=for-the-badge&logo=cplusplus&logoColor=white" alt="C/C++" />
    <img src="https://img.shields.io/badge/GUI-Qt6-41CD52?style=for-the-badge&logo=qt&logoColor=white" alt="Qt6" />
    <img src="https://img.shields.io/badge/Arch-amd64%20%7C%20arm64-2ea44f?style=for-the-badge" alt="Architectures" />
    <img src="https://img.shields.io/badge/License-GPLv3-orange?style=for-the-badge" alt="GPLv3" />
  </p>

  <p>
    <a href="#preview">Preview</a> •
    <a href="#features">Features</a> •
    <a href="#customization">Customization</a> •
    <a href="#system-requirements">Requirements</a> •
    <a href="#getting-started">Getting Started</a> •
    <a href="#license">License</a>
  </p>
</div>

> [!WARNING]
> **Active Development:** T OS is currently in early development. Expect frequent updates, breaking changes, and occasional bugs. Test in a virtual machine or on a spare drive before installing on your main system.

---

## About

**T OS** is a fast, minimal operating system designed to run smoothly on modern and older hardware alike without unnecessary background services or bloatware. The desktop environment and core utilities are written natively in **C and C++** using **Qt6**, running on top of a stripped-down **Debian 13** base.

Every pre-installed application is lightweight and 100% open source.

---

## Preview

<div align="center">
  <img src="assets/login.png" alt="T OS Login Screen" width="80%" />
  <br />
  <sub><i>T OS Login Screen</i></sub>
</div>

---

## Features

* **Zero Bloatware** — Only essential system components and lightweight open-source apps are included.
* **Native Performance** — Built in C/C++ with Qt6 for low memory usage and high-refresh-rate desktop responsiveness.
* **Multi-Architecture** — Supports both `x86_64 (amd64)` and `arm64` UEFI systems.
* **Built-in Core Suite** — Comes with a native Terminal, Browser, File Manager, Code Editor, Task Manager, and System Installer.

---

## Customization

T OS is built to be easily modified from the desktop down to the system level:

* **Appearance & Themes** — Customize desktop wallpapers, dark/light styling, and Qt6 UI elements directly from your user configuration.
* **Display & Refresh Rate** — Supports high-refresh-rate monitors out of the box when running on native hardware.
* **Modular Open-Source Apps** — Swap out or add any Debian 13 package using `apt` without breaking the core desktop environment.
* **Custom Boot Modes** — Switch between standard hardware-accelerated boot and safe framebuffer graphics directly from the GRUB menu.

> [!TIP]
> Since T OS is built on Debian 13, you can install additional fonts, icons, or CLI tools anytime using `sudo apt install <package>`.

---

## System Requirements

| Component | Minimum | Recommended |
| :--- | :--- | :--- |
| **Architecture** | `x86_64` or `arm64` (UEFI) | `x86_64` with UEFI |
| **RAM** | 2 GB | 4 GB+ |
| **Storage** | 8 GB | 20 GB+ SSD |
| **Graphics** | Basic Framebuffer / UEFI | OpenGL-capable GPU |

---

## Getting Started

### Boot on Real Hardware (USB)
1. Download the latest ISO from the [Releases](../../releases) page.
2. Flash it to a USB drive using **Ventoy**, **Rufus**, or `dd`:
   ```bash
   sudo dd if=tos-amd64.iso of=/dev/sdX bs=4M status=progress oflag=sync

 * Boot from the USB drive in UEFI mode and select T OS from the GRUB menu.
> [!CAUTION]
> Double-check the target device path (/dev/sdX) before running dd. Selecting the wrong drive will permanently erase all data on it.
> 
> [!NOTE]
> If you are testing in a virtual machine or on a GPU with driver issues, select T OS QEMU in GRUB to boot with safe graphics (nomodeset).
> 
<details>
<summary><b>Test in QEMU (amd64 with KVM)</b></summary>
qemu-system-x86_64 \
  -enable-kvm -m 2048 -smp 2 \
  -bios /usr/share/OVMF/OVMF_CODE.fd \
  -cdrom tos-amd64.iso \
  -vga virtio

</details>
License
This project is licensed under the GNU General Public License v3.0 (GPL-3.0). See the LICENSE file for details.

### Quick Ways to Tweak This README Later
* **Change badge colors:** Replace the hex codes at the end of the `img.shields.io` URLs (e.g., `00599C` or `41CD52`) with any hex color you want.
* **Add more alert types:** GitHub supports five colored callouts—`[!NOTE]` (blue), `[!TIP]` (green), `[!IMPORTANT]` (purple), `[!WARNING]` (yellow), and `[!CAUTION]` (red).
* **Add a desktop screenshot:** Drop `desktop.png` into `assets/` and add another `<img src="assets/desktop.png" width="80%" />` inside the **Preview** `<div>`.

