#include "Desktop.hpp"
#include <QApplication>
#include <QCoreApplication>
#include <QtGlobal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <unistd.h>

static bool is_termux_env() {
    if (std::getenv("TERMUX_VERSION") != nullptr) return true;
    const char* prefix = std::getenv("PREFIX");
    return (prefix != nullptr && std::strstr(prefix, "com.termux") != nullptr);
}

static bool has_drm_render_node() {
    DIR* d = opendir("/dev/dri");
    if (!d) return false;
    bool found = false;
    struct dirent* ent = nullptr;
    while ((ent = readdir(d)) != nullptr) {
        if (std::strncmp(ent->d_name, "renderD", 7) == 0) {
            char path[128];
            std::snprintf(path, sizeof(path), "/dev/dri/%s", ent->d_name);
            if (access(path, R_OK | W_OK) == 0) {
                found = true;
                break;
            }
        }
    }
    closedir(d);
    return found;
}

static void launch_termux_x11() {
    if (is_termux_env()) {
        setenv("DISPLAY", ":0", 1);
        setenv("LP_NUM_THREADS", "8", 1);

        // Start PulseAudio first, then ensure TCP module is loaded
        std::system("pulseaudio --check >/dev/null 2>&1 || pulseaudio --start --load=\"module-native-protocol-tcp auth-ip-acl=127.0.0.1 auth-anonymous=1\" --exit-idle-time=-1 >/dev/null 2>&1");
        std::system("pactl list short modules 2>/dev/null | grep -q module-native-protocol-tcp || "
                    "pactl load-module module-native-protocol-tcp auth-ip-acl=127.0.0.1 auth-anonymous=1 >/dev/null 2>&1");
        setenv("PULSE_SERVER", "127.0.0.1", 1);

        std::system("termux-x11 :0 >/dev/null 2>&1 &");
        std::system("am start --user 0 -n com.termux.x11/com.termux.x11.MainActivity >/dev/null 2>&1");
        usleep(1500000);
    }
}

int main(int argc, char* argv[]) {
    launch_termux_x11();

    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);

    const bool isTermux = is_termux_env();
    const bool safeGraphics = !isTermux && (
        qEnvironmentVariableIntValue("TOS_SAFE_GRAPHICS") == 1 || !has_drm_render_node()
    );

    if (safeGraphics) {
        if (qEnvironmentVariableIsEmpty("LIBGL_ALWAYS_SOFTWARE")) {
            qputenv("LIBGL_ALWAYS_SOFTWARE", "1");
        }
    } else if (!isTermux && qEnvironmentVariableIsEmpty("QT_XCB_GL_INTEGRATION")) {
        // Use EGL on X11 for hardware-accelerated WebEngine video decode & compositing (Desktop Linux only)
        qputenv("QT_XCB_GL_INTEGRATION", "xcb_egl");
    }

    if (qEnvironmentVariableIsEmpty("QTWEBENGINE_CHROMIUM_FLAGS")) {
        if (isTermux) {
            // Termux: multi-threaded CPU rasterization + audio/autoplay without broken Mali GPU flags
            qputenv("QTWEBENGINE_CHROMIUM_FLAGS",
                    "--no-sandbox "
                    "--disable-dev-shm-usage "
                    "--disable-smooth-scrolling "
                    "--num-raster-threads=4 "
                    "--disable-features=AudioServiceOutOfProcess "
                    "--autoplay-policy=no-user-gesture-required "
                    "--disable-background-networking "
                    "--disable-sync "
                    "--disable-speech-api "
                    "--js-flags=--max-old-space-size=1024");
        } else if (safeGraphics) {
            // QEMU / Software-GL fallback: avoid broken EGL/VAAPI in virtual GPUs
            qputenv("QTWEBENGINE_CHROMIUM_FLAGS",
                    "--disable-gpu "
                    "--disable-gpu-compositing "
                    "--disable-dev-shm-usage "
                    "--num-raster-threads=4 "
                    "--disable-features=AudioServiceOutOfProcess "
                    "--autoplay-policy=no-user-gesture-required "
                    "--disable-background-networking "
                    "--disable-sync "
                    "--disable-speech-api "
                    "--js-flags=--max-old-space-size=1024");
        } else {
            // Desktop PC: full EGL + VAAPI hardware acceleration
            qputenv("QTWEBENGINE_CHROMIUM_FLAGS",
                    "--disable-features=AudioServiceOutOfProcess "
                    "--autoplay-policy=no-user-gesture-required "
                    "--enable-gpu-rasterization "
                    "--enable-zero-copy "
                    "--ignore-gpu-blocklist "
                    "--enable-features=VaapiVideoDecodeLinuxGL,VaapiVideoDecoder "
                    "--disable-background-networking "
                    "--disable-sync "
                    "--disable-speech-api "
                    "--js-flags=--max-old-space-size=1024");
        }
    }

    QApplication app(argc, argv);
    app.setApplicationName("T OS");

    DesktopShell shell;
    shell.show();
    return app.exec();
}
