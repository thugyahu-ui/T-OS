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
    if (!is_termux_env()) return;
    setenv("DISPLAY", ":0", 1);
    setenv("LP_NUM_THREADS", "8", 1);

    std::system("pulseaudio --check >/dev/null 2>&1 || pulseaudio --start --load=\"module-native-protocol-tcp auth-ip-acl=127.0.0.1 auth-anonymous=1\" --exit-idle-time=-1 >/dev/null 2>&1");
    std::system("pactl list short modules 2>/dev/null | grep -q module-native-protocol-tcp || "
                "pactl load-module module-native-protocol-tcp auth-ip-acl=127.0.0.1 auth-anonymous=1 >/dev/null 2>&1");
    setenv("PULSE_SERVER", "127.0.0.1", 1);

    std::system("termux-x11 :0 >/dev/null 2>&1 &");
    std::system("am start --user 0 -n com.termux.x11/com.termux.x11.MainActivity >/dev/null 2>&1");
    usleep(1500000);
}

int main(int argc, char* argv[]) {
    launch_termux_x11();

    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);

    const bool isTermux = is_termux_env();
    const bool standalone = (qEnvironmentVariableIntValue("TOS_STANDALONE") == 1);
    if (standalone && qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "xcb");
    }

    const bool safeGraphics = !isTermux && (
        qEnvironmentVariableIntValue("TOS_SAFE_GRAPHICS") == 1 || !has_drm_render_node()
    );

    if (safeGraphics) {
        if (qEnvironmentVariableIsEmpty("LIBGL_ALWAYS_SOFTWARE")) {
            qputenv("LIBGL_ALWAYS_SOFTWARE", "1");
        }
        if (qEnvironmentVariableIsEmpty("LP_NUM_THREADS")) {
            long cores = sysconf(_SC_NPROCESSORS_ONLN);
            if (cores < 1) cores = 1;
            if (cores > 16) cores = 16;
            qputenv("LP_NUM_THREADS", QByteArray::number(static_cast<qlonglong>(cores)));
        }
    } else if (!isTermux && qEnvironmentVariableIsEmpty("QT_XCB_GL_INTEGRATION")) {
        qputenv("QT_XCB_GL_INTEGRATION", "xcb_egl");
    }

    if (qEnvironmentVariableIsEmpty("QTWEBENGINE_CHROMIUM_FLAGS")) {
        if (isTermux) {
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
            qputenv("QTWEBENGINE_CHROMIUM_FLAGS",
                    "--disable-dev-shm-usage "
                    "--disable-features=AudioServiceOutOfProcess "
                    "--autoplay-policy=no-user-gesture-required "
                    "--enable-gpu-rasterization "
                    "--ignore-gpu-blocklist "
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
