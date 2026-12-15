#!/usr/bin/env bash
set -e

BOLD='\033[1m'
DIM='\033[2m'
GREEN='\033[0;32m'
RED='\033[0;31m'
RESET='\033[0m'

if command -v apt-get >/dev/null 2>&1; then
    PKG_MGR="apt"
elif command -v pacman >/dev/null 2>&1; then
    PKG_MGR="pacman"
elif command -v dnf >/dev/null 2>&1; then
    PKG_MGR="dnf"
else
    echo -e "${RED}Unsupported distro.${RESET} Install Qt6 (Widgets, Multimedia), CMake, and g++/clang manually."
    exit 1
fi

echo -e "${BOLD}T OS Setup${RESET}"
echo -e "${DIM}Detected package manager: $PKG_MGR${RESET}"
echo

if [ -x "./build/cppos" ]; then
    echo "Existing build found (./build/cppos)."
    read -rp "Launch it now instead of reinstalling? [Y/n]: " quick_run
    if [[ -z "$quick_run" || "${quick_run,,}" == "y" || "${quick_run,,}" == "yes" ]]; then
        exec ./build/cppos
    fi
    echo
fi

echo "1) Browser Engine (Qt6 WebEngine)"
echo -e "   ${DIM}Optional. Adds ~250MB to the download. Core OS works without it.${RESET}"
read -rp "   Install Privacy Browser engine? [y/N]: " ans_browser
WITH_BROWSER=0
if [[ "${ans_browser,,}" == "y" || "${ans_browser,,}" == "yes" ]]; then
    WITH_BROWSER=1
fi
echo

echo "2) C++ Compiler"
echo "   1) g++ (default)"
echo "   2) clang++"
read -rp "   Choose [1/2]: " ans_comp
if [[ "$ans_comp" == "2" ]]; then
    COMPILER="clang++"
else
    COMPILER="g++"
fi
echo

echo "Ready to install dependencies and compile T OS:"
echo "  Compiler : $COMPILER"
echo "  Browser  : $([ "$WITH_BROWSER" -eq 1 ] && echo "Yes (Qt6 WebEngine)" || echo "No (Core only)")"
echo
read -rp "Continue? (requires sudo + internet) [Y/n]: " confirm
if [[ -n "$confirm" && "${confirm,,}" != "y" && "${confirm,,}" != "yes" ]]; then
    echo "Aborted."
    exit 0
fi

echo
echo -e "${BOLD}[1/3] Installing packages...${RESET}"

if [ "$PKG_MGR" = "apt" ]; then
    PKGS=(
        cmake make
        qt6-base-dev qt6-image-formats-plugins qt6-svg-dev
        qt6-multimedia-dev ffmpeg
        gstreamer1.0-libav gstreamer1.0-plugins-base
        gstreamer1.0-plugins-good gstreamer1.0-plugins-bad
        gstreamer1.0-plugins-ugly
    )
    if [ "$COMPILER" = "clang++" ]; then
        PKGS+=(clang)
    else
        PKGS+=(g++)
    fi
    [ "$WITH_BROWSER" -eq 1 ] && PKGS+=(qt6-webengine-dev)

    sudo apt-get update
    sudo apt-get install -y "${PKGS[@]}"

elif [ "$PKG_MGR" = "pacman" ]; then
    PKGS=(
        cmake make
        qt6-base qt6-imageformats qt6-svg qt6-multimedia
        ffmpeg gst-libav gst-plugins-base gst-plugins-good
        gst-plugins-bad gst-plugins-ugly
    )
    if [ "$COMPILER" = "clang++" ]; then
        PKGS+=(clang)
    else
        PKGS+=(gcc)
    fi
    [ "$WITH_BROWSER" -eq 1 ] && PKGS+=(qt6-webengine)

    sudo pacman -S --needed --noconfirm "${PKGS[@]}"

elif [ "$PKG_MGR" = "dnf" ]; then
    PKGS=(
        cmake make
        qt6-qtbase-devel qt6-qtimageformats qt6-qtsvg-devel
        qt6-qtmultimedia-devel ffmpeg
        gstreamer1-plugins-base gstreamer1-plugins-good
        gstreamer1-plugins-bad-free gstreamer1-libav
    )
    if [ "$COMPILER" = "clang++" ]; then
        PKGS+=(clang)
    else
        PKGS+=(gcc-c++)
    fi
    [ "$WITH_BROWSER" -eq 1 ] && PKGS+=(qt6-qtwebengine-devel)

    sudo dnf install -y --skip-unavailable "${PKGS[@]}"
fi

echo
echo -e "${BOLD}[2/3] Configuring with CMake ($COMPILER)...${RESET}"
rm -rf build
cmake -B build -DCMAKE_CXX_COMPILER="$COMPILER"

echo
echo -e "${BOLD}[3/3] Compiling T OS...${RESET}"
cmake --build build -j"$(nproc)"

echo
echo -e "${GREEN}Build complete.${RESET} Next time you can run T OS offline with: ./build/cppos"
read -rp "Launch T OS now? [Y/n]: " run_now
if [[ -z "$run_now" || "${run_now,,}" == "y" || "${run_now,,}" == "yes" ]]; then
    exec ./build/cppos
fi
