#include "Desktop.hpp"
#include "Cleaner.hpp"
#include "CodeEditor.hpp"
#include "FileManager.hpp"
#include "MediaViewer.hpp"
#include "TLang.hpp"
#include "TaskManager.hpp"
#include "Terminal.hpp"
#include <QApplication>
#include <QColor>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QIcon>
#include <QGraphicsBlurEffect>
#include <QGraphicsPixmapItem>
#include <QGraphicsScene>
#include <QGuiApplication>
#include <QLinearGradient>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPalette>
#include <QPixmapCache>
#include <QProcess>
#include <QRadialGradient>
#include <QScreen>
#include <QTimer>
#include <QUrl>
#include <algorithm>
#include <cstring>
#include <memory>

DesktopShell::DesktopShell() {
    setWindowTitle("T OS Desktop");
    if (isStandaloneOS()) {
        setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
        if (QScreen* sc = QGuiApplication::primaryScreen()) {
            setGeometry(sc->geometry());
            connect(sc, &QScreen::geometryChanged, this, [this](const QRect& g) {
                setGeometry(g);
            });
        }
    }
    m_theme.glassEnabled = false;
    m_defaultFontFamily = qApp->font().family();
    m_defaultIconThemeName = QIcon::themeName();
    initIconThemeSearchPaths();
    QString customLogo = resolveDefaultLogo();
    if (!customLogo.isEmpty()) {
        setWindowIcon(QIcon(customLogo));
    } else {
        setWindowIcon(QIcon(OSIcons::tosLogoPixmap(64, true)));
    }
    qApp->installEventFilter(new DialogDragFilter(this));
    auto* x11FocusFilter = new X11FocusReclaimFilter(this);
    x11FocusFilter->onReclaim = [this](QWidget* targetWin) {
        if (!m_x11Embeds.isEmpty() || isStandaloneOS()) {
            reclaimX11Focus(targetWin);
        }
    };
    qApp->installEventFilter(x11FocusFilter);

    QRect avail = QGuiApplication::primaryScreen()
        ? QGuiApplication::primaryScreen()->availableGeometry()
        : QRect(0, 0, 1280, 720);
    int startW = qMin(1480, avail.width());
    int startH = qMin(820, avail.height());
    resize(startW, startH);
    move(avail.x() + (avail.width() - startW) / 2,
         avail.y() + (avail.height() - startH) / 2);
    setMinimumSize(qMin(800, avail.width()), qMin(500, avail.height()));

    m_apps = {
        {"browser",         "Browser",         "WEB", 1040, 640, "Internet",    "#2563eb"},
        {"code_editor",     "Code Editor",     "</>", 920,  620, "Development", "#6366f1"},
        {"cleaner",         "Desktop Cleaner", "CL",  660,  500, "Utilities",   "#10b981"},
        {"file_manager",    "File Manager",    "FM",  880,  520, "Utilities",   "#f59e0b"},
        {"installer",       "Installer",       "PKG", 780,  560, "System",      "#0ea5e9"},
        {"media_viewer",    "Media Studio",    "AV",  880,  560, "Multimedia",  "#9333ea"},
        {"screen_recorder", "Screen Recorder", "REC", 540,  460, "Multimedia",  "#ef4444"},
        {"settings",        "Settings",        "CFG", 920,  640, "System",      "#0284c7"},
        {"task_manager",    "Task Manager",    "TM",  760,  520, "System",      "#059669"},
        {"terminal",        "Terminal",        ">_",  780,  460, "Development", "#52525b"},
    };

    m_favorites = {"browser", "file_manager", "terminal", "code_editor", "settings", "installer"};

    m_blurDebounce = new QTimer(this);
    m_blurDebounce->setSingleShot(true);
    m_blurDebounce->setInterval(75);
    connect(m_blurDebounce, &QTimer::timeout, this, [this]() {
        rebuildBlurredBackdrop();
    });

    m_saveDebounce = new QTimer(this);
    m_saveDebounce->setSingleShot(true);
    m_saveDebounce->setInterval(400);
    connect(m_saveDebounce, &QTimer::timeout, this, &DesktopShell::saveConfigNow);

    m_desktopWatcher = new QFileSystemWatcher(this);
    connect(m_desktopWatcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString&) {
        rebuildDesktopIcons();
    });

    m_accounts.load();
    initUapiChannel();
    loadInstalledApps();
    setupTosFetchBranding();
    tos_ensure_virtual_os_files(OSPath::sandboxRoot().toUtf8().constData());
    seedDefaultThemePacks();
    buildUI();
    loadConfig();
    if (!isStandaloneOS() && m_savedWinW >= 640 && m_savedWinH >= 480) {
        int rw = qMin(m_savedWinW, avail.width());
        int rh = qMin(m_savedWinH, avail.height());
        resize(rw, rh);
        move(avail.x() + (avail.width() - rw) / 2,
             avail.y() + (avail.height() - rh) / 2);
    }
    applyThemeAll(false);
    if (isStandaloneOS()) {
        QTimer::singleShot(0, this, [this]() {
            if (QScreen* sc = screen() ? screen() : QGuiApplication::primaryScreen()) {
                setGeometry(sc->geometry());
            }
            show();
            raise();
            activateWindow();
            X11AppContainer::ensureX11EventMonitor();
            reclaimX11Focus(this);
        });
    } else if (m_savedFullscreen) {
        QTimer::singleShot(0, this, [this]() { showFullScreen(); });
    }

    auto* clockTimer = new QTimer(this);
    connect(clockTimer, &QTimer::timeout, this, &DesktopShell::updateClock);
    clockTimer->start(1000);
    updateClock();

    m_batteryTimer = new QTimer(this);
    connect(m_batteryTimer, &QTimer::timeout, this, &DesktopShell::updateBattery);
    m_batteryTimer->start(15000);
    updateBattery();

    m_hudTimer = new QTimer(this);
    connect(m_hudTimer, &QTimer::timeout, this, &DesktopShell::updatePerfHud);
    m_hudTimer->start(600);

    if (m_accounts.requireLoginOnBoot && !isStandaloneOS() && m_loginOverlay) {
        m_loginOverlay->present(m_accounts, m_theme, "", false);
    }

    m_bootScreen = new BootScreen(this);
    m_bootScreen->setGeometry(rect());

#ifdef CPPOS_HAS_WEBENGINE
    m_webEngineKeepAlive = new QWebEngineView(m_desktop);
    m_webEngineKeepAlive->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    m_webEngineKeepAlive->setFocusPolicy(Qt::NoFocus);
    m_webEngineKeepAlive->setGeometry(-10, -10, 1, 1);
    m_webEngineKeepAlive->lower();
    m_webEngineKeepAlive->show();
    m_bootScreen->onFinished = [this]() {
        if (m_loginOverlay && m_loginOverlay->isVisible()) m_loginOverlay->focusInput();
        updateEmbeddedX11Masks(true);
        startX11WindowCatcher();
        runAutostartApps();
    };
#else
    m_bootScreen->onFinished = [this]() {
        if (m_loginOverlay && m_loginOverlay->isVisible()) m_loginOverlay->focusInput();
        updateEmbeddedX11Masks(true);
        startX11WindowCatcher();
        runAutostartApps();
    };
#endif

    m_bootScreen->start();
}

DesktopShell::~DesktopShell() {
    if (m_uapiTimer) m_uapiTimer->stop();
    tos_ipc_close(&m_uapiIpc, 1);
    stopScreenRecording(false);
    saveConfigNow();
    tos_unload_plugins(m_plugins, m_pluginCount);
}

void DesktopShell::keyPressEvent(QKeyEvent* e) {
    if (e->key() == Qt::Key_F11) {
        if (!isStandaloneOS()) {
            isFullScreen() ? showNormal() : showFullScreen();
            m_savedFullscreen = isFullScreen();
            scheduleSaveConfig();
        }
        return;
    }
    if ((e->modifiers() & Qt::ControlModifier) && e->key() == Qt::Key_Space) {
        toggleStartMenu();
        return;
    }
    if ((e->modifiers() & Qt::ControlModifier) && (e->modifiers() & Qt::ShiftModifier) && e->key() == Qt::Key_S) {
        takeDesktopScreenshot();
        return;
    }
    if ((e->modifiers() & Qt::ControlModifier) && (e->modifiers() & Qt::ShiftModifier) && e->key() == Qt::Key_A) {
        startRegionScreenshot();
        return;
    }
    if ((e->modifiers() & Qt::ControlModifier) && (e->modifiers() & Qt::ShiftModifier) && e->key() == Qt::Key_R) {
        toggleScreenRecording();
        return;
    }
    if ((e->modifiers() & Qt::ControlModifier) && m_activeWin && !m_activeWin->isMinimized) {
        if (e->key() == Qt::Key_Left) { m_activeWin->snapLeft(); return; }
        if (e->key() == Qt::Key_Right) { m_activeWin->snapRight(); return; }
    }
    if (e->key() == Qt::Key_Escape) {
        if (m_startMenuOpen) { closeStartMenu(); return; }
        if (m_controlPopupOpen) { m_controlPopupOpen = false; m_controlPopup->hide(); updateEmbeddedX11Masks(false); return; }
        if (!m_selectedKeys.isEmpty()) { clearDesktopSelection(); return; }
        if (!isStandaloneOS() && isFullScreen()) { showNormal(); return; }
    }
    if (!m_activeWin) {
        if ((e->modifiers() & Qt::ControlModifier) && e->key() == Qt::Key_A) {
            selectAllDesktopIcons();
            return;
        }
        if ((e->modifiers() & Qt::ControlModifier) && e->key() == Qt::Key_C && !m_selectedKeys.isEmpty()) {
            copySelectedDesktopFiles(false);
            return;
        }
        if ((e->modifiers() & Qt::ControlModifier) && e->key() == Qt::Key_X && !m_selectedKeys.isEmpty()) {
            copySelectedDesktopFiles(true);
            return;
        }
        if (e->key() == Qt::Key_Delete && !m_selectedKeys.isEmpty()) {
            deleteSelectedDesktopFiles();
            return;
        }
        if ((e->modifiers() & Qt::ControlModifier) && e->key() == Qt::Key_V && OSClipboard::hasFiles()) {
            pasteToDesktop();
            return;
        }
    }
    QMainWindow::keyPressEvent(e);
}

void DesktopShell::resizeEvent(QResizeEvent* e) {
    QMainWindow::resizeEvent(e);
    if (m_loginOverlay && m_loginOverlay->isVisible()) {
        m_loginOverlay->setGeometry(rect());
        m_loginOverlay->raise();
    }
    if (m_snipOverlay && m_snipOverlay->isVisible()) {
        m_snipOverlay->setGeometry(rect());
        m_snipOverlay->raise();
    }
    if (m_bootScreen) {
        m_bootScreen->setGeometry(rect());
        m_bootScreen->raise();
    }
}

QString DesktopShell::configFilePath() const {
    return QDir(OSPath::sandboxRoot()).filePath("config.json");
}

int DesktopShell::currentTaskbarH() const {
    return m_theme.scaled(m_theme.taskbarHeight);
}

QRect DesktopShell::desktopWorkArea() const {
    if (!m_desktop) return rect();
    return QRect(0, 0, m_desktop->width(), qMax(200, m_desktop->height() - currentTaskbarH()));
}

void DesktopShell::positionTaskbar() {
    if (!m_desktop || !m_taskbar) return;
    int h = currentTaskbarH();
    m_taskbar->setGeometry(0, m_desktop->height() - h, m_desktop->width(), h);
    m_taskbar->raise();
    if (m_perfHud && m_perfHud->isVisible()) {
        m_perfHud->adjustSize();
        m_perfHud->move(m_desktop->width() - m_perfHud->width() - 12, 12);
        m_perfHud->raise();
    }
    if (m_startMenu && m_startMenuOpen) m_startMenu->raise();
    if (m_controlPopup && m_controlPopupOpen) m_controlPopup->raise();
}

PerfSnapshot DesktopShell::capturePerfSnapshot() const {
    PerfSnapshot s;
    s.fps = m_desktop ? m_desktop->measuredFps() : 60.0;
    s.frameMs = m_desktop ? m_desktop->measuredFrameMs() : 16.6;
    s.winW = width();
    s.winH = height();
    if (QScreen* sc = screen() ? screen() : QGuiApplication::primaryScreen()) {
        s.screenW = sc->geometry().width();
        s.screenH = sc->geometry().height();
        s.screenHz = qRound(sc->refreshRate());
    }
    s.openWindows = m_windows.size();
    return s;
}

void DesktopShell::updatePerfHud() {
    if (!m_perfHud) return;
    if (!m_theme.showPerfHud) {
        if (m_perfHud->isVisible()) m_perfHud->hide();
        return;
    }
    PerfSnapshot s = capturePerfSnapshot();
    double rssMb = 0.0;
    QFile sf("/proc/self/status");
    if (sf.open(QIODevice::ReadOnly | QIODevice::Text)) {
        for (const QByteArray& line : sf.readAll().split('\n')) {
            if (line.startsWith("VmRSS:")) {
                QStringList p = QString::fromUtf8(line).split(' ', Qt::SkipEmptyParts);
                if (p.size() >= 2) rssMb = p[1].toDouble() / 1024.0;
                break;
            }
        }
    }
    m_perfHud->setText(QString("%1 FPS  ·  %2×%3  ·  %4 MB")
        .arg(qRound(s.fps)).arg(s.winW).arg(s.winH).arg(qRound(rssMb)));
    m_perfHud->adjustSize();
    m_perfHud->move(m_desktop->width() - m_perfHud->width() - 12, 12);
    if (!m_perfHud->isVisible()) m_perfHud->show();
    m_perfHud->raise();
}

bool DesktopShell::isStandaloneOS() {
    return qEnvironmentVariableIntValue("TOS_STANDALONE") == 1;
}

void DesktopShell::shutdownTOS() {
    saveConfigNow();
    if (isStandaloneOS()) {
        if (!QProcess::startDetached("systemctl", {"poweroff"})) {
            QProcess::startDetached("poweroff", {});
        }
        return;
    }
    close();
}

void DesktopShell::restartTOS() {
    saveConfigNow();
    if (isStandaloneOS()) {
        if (!QProcess::startDetached("systemctl", {"reboot"})) {
            QProcess::startDetached("reboot", {});
        }
        return;
    }
    QString exe = QCoreApplication::applicationFilePath();
    QStringList args = QCoreApplication::arguments().mid(1);
    QProcess::startDetached(exe, args);
    qApp->quit();
}

void DesktopShell::suspendOrHibernate() {
    if (isStandaloneOS()) {
        closeStartMenu();
        saveConfigNow();
        if (!QProcess::startDetached("systemctl", {"suspend"})) {
            QProcess::startDetached("loginctl", {"suspend"});
        }
        return;
    }
    triggerHibernate();
}

void DesktopShell::triggerHibernate() {
    closeStartMenu();
    m_theme.hibernateMode = !m_theme.hibernateMode;

    if (m_theme.hibernateMode) {
        QVector<OSWindow*> toClose;
        for (OSWindow* w : m_windows) {
            if (w != m_activeWin || w->isMinimized) toClose.push_back(w);
        }
        for (OSWindow* w : toClose) {
            if (w->onBeforeClose) w->onBeforeClose();
            if (auto* embed = m_x11Embeds.take(w)) {
                m_x11LastClip.remove(embed);
                m_x11LastVisible.remove(embed);
            }
            if (m_activeWin == w) m_activeWin = nullptr;
            m_windows.removeOne(w);
            if (auto* btn = m_taskbarBtns.take(w)) {
                m_taskbarAppsLayout->removeWidget(btn);
                btn->deleteLater();
            }
            w->hide();
            w->deleteLater();
        }
        QPixmapCache::clear();
        m_blurredBackdrop = QPixmap();
        updateEmbeddedX11Masks(true);
    } else {
        rebuildBlurredBackdrop();
    }
    applyThemeAll(true);
}

void DesktopShell::initUapiChannel() {
    if (tos_ipc_create(&m_uapiIpc, 65536) != 0) return;
    qputenv("TOS_IPC_FD", QByteArray::number(m_uapiIpc.fd));
    m_uapiTimer = new QTimer(this);
    connect(m_uapiTimer, &QTimer::timeout, this, &DesktopShell::pollUapiMessages);
    m_uapiTimer->start(120);
}

void DesktopShell::pollUapiMessages() {
    if (!m_uapiIpc.hdr) return;
    while (tos_ipc_available_read(&m_uapiIpc) >= sizeof(TosUapiMsgHeader)) {
        TosUapiMsgHeader hdr{};
        if (tos_ipc_read(&m_uapiIpc, &hdr, sizeof(hdr)) != sizeof(hdr)) break;
        if (hdr.magic != TOS_UAPI_MAGIC || hdr.version != TOS_UAPI_VERSION || hdr.payload_len > TOS_UAPI_MAX_PAYLOAD) {
            continue;
        }
        QByteArray payload;
        if (hdr.payload_len > 0) {
            payload.resize(static_cast<int>(hdr.payload_len));
            if (tos_ipc_read(&m_uapiIpc, payload.data(), hdr.payload_len) != hdr.payload_len) break;
        }
        if (hdr.opcode == TOS_UAPI_NOTIFY && payload.size() >= static_cast<int>(sizeof(TosUapiNotifyPayload))) {
            const auto* p = reinterpret_cast<const TosUapiNotifyPayload*>(payload.constData());
            QString title = QString::fromUtf8(p->title, strnlen(p->title, sizeof(p->title)));
            QString msg   = QString::fromUtf8(p->message, strnlen(p->message, sizeof(p->message)));
            showCaptureToast(QPixmap(), title.isEmpty() ? "T OS App" : title, msg);
        } else if (hdr.opcode == TOS_UAPI_LAUNCH_APP && payload.size() >= static_cast<int>(sizeof(TosUapiTextPayload))) {
            const auto* p = reinterpret_cast<const TosUapiTextPayload*>(payload.constData());
            QString appId = QString::fromUtf8(p->text, strnlen(p->text, sizeof(p->text))).trimmed();
            if (!appId.isEmpty()) launchApp(findAppSpec(appId));
        } else if (hdr.opcode == TOS_UAPI_OPEN_URL && payload.size() >= static_cast<int>(sizeof(TosUapiTextPayload))) {
            const auto* p = reinterpret_cast<const TosUapiTextPayload*>(payload.constData());
            QString url = QString::fromUtf8(p->text, strnlen(p->text, sizeof(p->text))).trimmed();
            if (!url.isEmpty()) {
                AppSpec bSpec = findAppSpec("browser");
                launchApp(bSpec);
                for (int i = m_windows.size() - 1; i >= 0; --i) {
                    if (m_windows[i]->spec.id == "browser") {
                        for (QObject* child : m_windows[i]->contentWidget()->children()) {
                            if (auto* bw = dynamic_cast<BrowserWidget*>(child)) {
                                bw->openUrl(url);
                                break;
                            }
                        }
                        break;
                    }
                }
            }
        } else if (hdr.opcode == TOS_UAPI_CLIPBOARD_SET && payload.size() >= static_cast<int>(sizeof(TosUapiTextPayload))) {
            const auto* p = reinterpret_cast<const TosUapiTextPayload*>(payload.constData());
            QString txt = QString::fromUtf8(p->text, strnlen(p->text, sizeof(p->text)));
            if (auto* cb = QApplication::clipboard()) cb->setText(txt);
        } else if (hdr.opcode == TOS_UAPI_SET_VOLUME && payload.size() >= static_cast<int>(sizeof(TosUapiIntPayload))) {
            const auto* p = reinterpret_cast<const TosUapiIntPayload*>(payload.constData());
            tos_set_volume(qBound(0, p->value, 100));
        } else if (hdr.opcode == TOS_UAPI_SET_BRIGHTNESS && payload.size() >= static_cast<int>(sizeof(TosUapiIntPayload))) {
            const auto* p = reinterpret_cast<const TosUapiIntPayload*>(payload.constData());
            tos_set_brightness(qBound(20, p->value, 100));
        }
    }
}

QString DesktopShell::pluginsDir() const {
    QString dir = QDir(OSPath::sandboxRoot()).filePath("Apps");
    QDir().mkpath(dir);
    return QDir::cleanPath(dir);
}

void DesktopShell::setupTosFetchBranding() {
    QString fetchDir = QDir(OSPath::sandboxRoot()).filePath(".fetch");
    QString binDir   = QDir(fetchDir).filePath("bin");
    QDir().mkpath(binDir);

    QString logoPng = QDir(fetchDir).filePath("tos_logo.png");
    QString customLogo = resolveDefaultLogo();
    QPixmap logoPm;
    if (!customLogo.isEmpty()) {
        logoPm.load(customLogo);
        if (logoPm.isNull()) logoPm = QIcon(customLogo).pixmap(256, 256);
    }
    if (!logoPm.isNull()) {
        logoPm.scaled(256, 256, Qt::KeepAspectRatio, Qt::SmoothTransformation).save(logoPng, "PNG");
    } else {
        OSIcons::tosLogoPixmap(256, true).save(logoPng, "PNG");
    }

    QString logoTxt = QDir(fetchDir).filePath("tos_logo.txt");
    {
        QFile lf(logoTxt);
        if (lf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            QByteArray art =
        "              \033[38;5;66m░░░░░░░░░░\033[0m              \n"
        "         \033[38;5;66m░░░░░░░\033[1;97m·\033[38;5;66m░░░░\033[1;97m·\033[38;5;66m░░░░░░░\033[0m         \n"
        "       \033[38;5;66m░░░\033[1;97m·\033[38;5;66m░░░░░░░░░░░░░░░░░░░░\033[0m       \n"
        "     \033[38;5;66m░░░░░░░░░░░░░\033[1;97m·\033[38;5;66m░░░░░░░\033[1;97m·\033[38;5;66m░░░░░░\033[0m     \n"
        "   \033[38;5;66m░░░░\033[1;97m·\033[38;5;66m░░░░░░░░░░░░░░░\033[1;97m·\033[38;5;66m░░░░░░\033[1;97m·\033[38;5;66m░░░░\033[0m   \n"
        "  \033[38;5;66m░░\033[1;97m·\033[38;5;66m░░░░░░░░░\033[1;97m·\033[38;5;66m░░░░░░░░░░\033[97m█████\033[38;5;66m░░░\033[1;97m·\033[38;5;66m░░\033[0m  \n"
        " \033[38;5;66m░░░░░\033[1;97m·\033[38;5;66m░░░░\033[97m██\033[38;5;66m░░░░░░░░░░\033[97m███████\033[38;5;66m░░░░░░░\033[0m \n"
        " \033[38;5;66m░░░░░░░░░░\033[97m██████████████████\033[38;5;66m░░░░░░░░\033[0m \n"
        "\033[38;5;66m░░░░\033[97m███████\033[38;5;66m░\033[97m██████\033[38;5;232m◆◆\033[97m████████\033[38;5;66m░░\033[1;97m·\033[38;5;66m░░\033[1;97m·\033[38;5;66m░░░░\033[0m\n"
        "\033[38;5;66m░░░\033[97m█████████████████████████\033[38;5;66m░░░░░░░░░░\033[0m\n"
        "\033[38;5;66m░░░\033[1;97m·\033[38;5;66m░\033[97m███████████████████████\033[38;5;66m░░░░░\033[1;97m·\033[38;5;66m░░░░\033[0m\n"
        " \033[38;5;66m░░░░░░\033[97m█████████████████████\033[38;5;66m░░\033[1;97m·\033[38;5;66m░░░░░░\033[0m \n"
        " \033[38;5;66m░░░░\033[1;97m·\033[38;5;66m░░░\033[97m███████████████████\033[38;5;66m░░░░░░░░░\033[0m \n"
        "  \033[38;5;66m░░░░░\033[1;97m·\033[38;5;66m░░░\033[97m█████████████████\033[38;5;66m░░░░\033[1;97m·\033[38;5;66m░░░\033[0m  \n"
        "   \033[38;5;66m░░░░░░░░\033[97m██████████████████\033[38;5;66m░░░░░░\033[0m   \n"
        "     \033[38;5;66m░\033[1;97m·\033[38;5;66m░░░░\033[97m██████████████████\033[38;5;66m░\033[1;97m·\033[38;5;66m░░\033[0m     \n"
        "       \033[38;5;66m░░░\033[97m████████████████████\033[38;5;66m░\033[0m       \n"
        "         \033[38;5;66m░\033[97m███████████████████\033[0m         \n"
        "              \033[97m██████████\033[0m              \n";
            lf.write(art);
            lf.close();
        }
    }

    QString shBin = resolveShellBinary();
    auto writeExecScript = [&](const QString& name, const QString& body) {
        QString p = QDir(binDir).filePath(name);
        QFile f(p);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            f.write(("#!" + shBin + "\n" + body).toUtf8());
            f.close();
            QFile::setPermissions(p,
                QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
                QFileDevice::ReadGroup | QFileDevice::ExeGroup |
                QFileDevice::ReadOther | QFileDevice::ExeOther);
        }
    };

    QString tosfetchBody = QString(
        "LOGO=\"%1\"\n"
        "OS_ETC=\"%2\"\n"
        "USER_NAME=\"${TOS_USER:-}\"\n"
        "[ -z \"$USER_NAME\" ] && [ -f \"$OS_ETC/username\" ] && USER_NAME=\"$(tr -d '\r\n' < \"$OS_ETC/username\")\"\n"
        "[ -z \"$USER_NAME\" ] && USER_NAME=\"${USER:-user}\"\n"
        "HOST_NAME=\"${TOS_HOST:-}\"\n"
        "[ -z \"$HOST_NAME\" ] && [ -f \"$OS_ETC/hostname\" ] && HOST_NAME=\"$(tr -d '\r\n' < \"$OS_ETC/hostname\")\"\n"
        "[ -z \"$HOST_NAME\" ] && HOST_NAME=\"tos\"\n"
        "K_SYS=\"$(uname -s 2>/dev/null || echo Linux)\"\n"
        "K_VER=\"$(uname -r 2>/dev/null | cut -d'-' -f1 | cut -d'+' -f1)\"\n"
        "KERNEL=\"${K_SYS}${K_VER:+ $K_VER}\"\n"
        "ARCH=\"$(uname -m 2>/dev/null || echo unknown)\"\n"
        "SHELL_NAME=\"$(basename \"${SHELL:-sh}\")\"\n"
        "UPTIME_STR=\"$(uptime -p 2>/dev/null | sed 's/^up //' || echo active)\"\n"
        "MEM_STR=\"$(awk '/MemTotal/{t=$2} /MemAvailable/{a=$2} END{if(t>0) printf \"%dMiB / %dMiB\", (t-a)/1024, t/1024}' /proc/meminfo 2>/dev/null)\"\n"
        "C_TITLE='\033[1;36m'\n"
        "C_KEY='\033[1;97m'\n"
        "C_VAL='\033[0;37m'\n"
        "C_RST='\033[0m'\n"
        "i=0\n"
        "while IFS= read -r line; do\n"
        "  i=$((i + 1))\n"
        "  info=''\n"
        "  case $i in\n"
        "    3)  info=\"${C_TITLE}${USER_NAME}${C_RST}@${C_TITLE}${HOST_NAME}${C_RST}\" ;;\n"
        "    4)  info=\"------------------------\" ;;\n"
        "    5)  info=\"${C_KEY}OS:${C_RST} ${C_VAL}T OS Desktop ($ARCH)${C_RST}\" ;;\n"
        "    6)  info=\"${C_KEY}Kernel:${C_RST} ${C_VAL}${KERNEL}${C_RST}\" ;;\n"
        "    7)  info=\"${C_KEY}Uptime:${C_RST} ${C_VAL}${UPTIME_STR}${C_RST}\" ;;\n"
        "    8)  info=\"${C_KEY}Shell:${C_RST} ${C_VAL}${SHELL_NAME}${C_RST}\" ;;\n"
        "    9)  info=\"${C_KEY}DE:${C_RST} ${C_VAL}T OS (Qt6 / X11)${C_RST}\" ;;\n"
        "    10) info=\"${C_KEY}WM:${C_RST} ${C_VAL}T OS Native (X11)${C_RST}\" ;;\n"
        "    11) [ -n \"$MEM_STR\" ] && info=\"${C_KEY}Memory:${C_RST} ${C_VAL}${MEM_STR}${C_RST}\" ;;\n"
        "    13) info=\"\033[40m   \033[41m   \033[42m   \033[43m   \033[44m   \033[45m   \033[46m   \033[47m   \033[0m\" ;;\n"
        "  esac\n"
        "  printf '%b   %b\\n' \"$line\" \"$info\"\n"
        "done < \"$LOGO\"\n"
    ).arg(logoTxt, QDir(OSPath::sandboxRoot()).filePath(".os_etc"));
    writeExecScript("tosfetch", tosfetchBody);

    QString findRealPrefix = QString(
        "BIN_DIR=\"%1\"\n"
        "CLEAN_PATH=$(printf '%s' \"$PATH\" | tr ':' '\\n' | grep -vxF \"$BIN_DIR\" | paste -sd ':' -)\n"
    ).arg(binDir);

    QString neofetchBody = findRealPrefix + QString(
        "REAL=$(PATH=\"$CLEAN_PATH\" command -v neofetch 2>/dev/null)\n"
        "if [ -n \"$REAL\" ] && [ -x \"$REAL\" ]; then\n"
        "  exec \"$REAL\" \"$@\"\n"
        "else\n"
        "  exec \"%1/tosfetch\"\n"
        "fi\n"
    ).arg(binDir);
    writeExecScript("neofetch", neofetchBody);

    QString fastfetchBody = findRealPrefix + QString(
        "REAL=$(PATH=\"$CLEAN_PATH\" command -v fastfetch 2>/dev/null)\n"
        "if [ -n \"$REAL\" ] && [ -x \"$REAL\" ]; then\n"
        "  exec \"$REAL\" \"$@\"\n"
        "else\n"
        "  exec \"%1/tosfetch\"\n"
        "fi\n"
    ).arg(binDir);
    writeExecScript("fastfetch", fastfetchBody);

    QString altFetchBody = QString("exec \"%1/tosfetch\"\n").arg(binDir);
    writeExecScript("pfetch", altFetchBody);
    writeExecScript("screenfetch", altFetchBody);

    QString curPath = qEnvironmentVariable("PATH");
    if (!curPath.split(':', Qt::SkipEmptyParts).contains(binDir)) {
        qputenv("PATH", (binDir + (curPath.isEmpty() ? "" : (":" + curPath))).toUtf8());
    }
    qputenv("TOS_LOGO_ASCII", logoTxt.toUtf8());
    qputenv("TOS_LOGO_PNG", logoPng.toUtf8());
}

void DesktopShell::loadInstalledApps() {
    tos_unload_plugins(m_plugins, m_pluginCount);
    QByteArray dirBytes = pluginsDir().toUtf8();
    m_pluginCount = tos_load_plugins(dirBytes.constData(), m_plugins, 32);
    m_tapps = TAppPackage::scanInstalled(pluginsDir());
    m_linuxApps = LinuxAppPackage::scanInstalled(pluginsDir());
    scanTermuxApps();
}

QVector<AppSpec> DesktopShell::pluginAppSpecs() const {
    QVector<AppSpec> list;
    for (int i = 0; i < m_pluginCount; ++i) {
        const auto& meta = m_plugins[i].meta;
        QString name = QString::fromUtf8(meta.name);
        QString code = name.left(2).toUpper();
        list.push_back(AppSpec{
            QString("plugin:%1").arg(QString::fromUtf8(meta.id)),
            name,
            code.isEmpty() ? "SO" : code,
            meta.width > 200 ? meta.width : 520,
            meta.height > 150 ? meta.height : 360,
            "T OS Apps",
            "#8b5cf6"
        });
    }
    return list;
}

QVector<AppSpec> DesktopShell::allStartMenuApps() const {
    QVector<AppSpec> all = m_apps;
    for (const auto& m : m_tapps) {
        all.push_back(AppSpec{
            "tapp:" + m.id,
            m.name,
            m.iconCode.isEmpty() ? m.name.left(3).toUpper() : m.iconCode,
            520, 420,
            m.category.isEmpty() ? "Utilities" : m.category,
            m.iconColor.isEmpty() ? "#10b981" : m.iconColor
        });
    }
    QSet<QString> termuxNames;
    for (const auto& tm : m_termuxApps) termuxNames.insert(tm.name.toLower());

    for (const auto& m : m_linuxApps) {
        QString displayName = termuxNames.contains(m.name.toLower())
            ? (m.name + " (Container)")
            : m.name;
        all.push_back(AppSpec{
            "linux:" + m.id,
            displayName,
            m.iconCode.isEmpty() ? m.name.left(3).toUpper() : m.iconCode,
            960, 640,
            m.category.isEmpty() ? "Utilities" : m.category,
            m.iconColor.isEmpty() ? "#f97316" : m.iconColor
        });
    }
    for (const auto& m : m_termuxApps) {
        all.push_back(AppSpec{
            "termux:" + m.id,
            m.name,
            m.iconCode.isEmpty() ? m.name.left(3).toUpper() : m.iconCode,
            960, 640,
            m.category.isEmpty() ? "Utilities" : m.category,
            m.iconColor.isEmpty() ? "#10b981" : m.iconColor
        });
    }
    for (const auto& p : pluginAppSpecs()) all.push_back(p);

    std::sort(all.begin(), all.end(), [](const AppSpec& a, const AppSpec& b) {
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    return all;
}

QString DesktopShell::findAssetPath(const QString& relativePath) const {
    if (relativePath.isEmpty()) return {};
    const QString appDir = QCoreApplication::applicationDirPath();
    QStringList roots = {
        QDir(OSPath::sandboxRoot()).filePath("assets"),
        QDir(appDir).filePath("assets"),
        QDir(appDir).filePath("../assets"),
        QDir::current().filePath("assets"),
        QDir::home().filePath("storage/shared/ThugMos/assets"),
        QDir::home().filePath("ThugMos/assets"),
        QDir::home().filePath("T-OS/assets"),
        "/usr/share/tos/assets"
    };
    QString envAssets = qEnvironmentVariable("TOS_ASSETS_DIR").trimmed();
    if (!envAssets.isEmpty()) {
        roots.prepend(envAssets);
    }
    for (const QString& root : roots) {
        QString cand = QDir::cleanPath(QDir(root).filePath(relativePath));
        if (QFileInfo::exists(cand) && QFileInfo(cand).isFile()) {
            return cand;
        }
    }
    return {};
}

QString DesktopShell::resolveDefaultLogo() const {
    for (const QString& name : QStringList{"logo.png", "logo.svg", "logo.webp", "logo.jpg", "icons/logo.png", "icons/logo.svg"}) {
        QString p = findAssetPath(name);
        if (!p.isEmpty()) return p;
    }
    return {};
}

QString DesktopShell::resolveDefaultWallpaper() const {
    for (const QString& name : QStringList{
        "wallpaper.png", "wallpaper.jpg", "wallpaper.jpeg", "wallpaper.webp", "wallpaper.bmp",
        "wallpapers/wallpaper.png", "wallpapers/wallpaper.jpg", "wallpapers/default.png", "wallpapers/default.jpg"
    }) {
        QString p = findAssetPath(name);
        if (!p.isEmpty()) return p;
    }
    return {};
}

QString DesktopShell::resolveAppIconPath(const QString& appId) const {
    if (m_appOverrides.contains(appId)) {
        QString ovIco = OSPath::fromTosSpacePath(m_appOverrides.value(appId).customIconPath);
        if (!ovIco.isEmpty() && QFileInfo::exists(ovIco)) return ovIco;
    }
    if (appId == "file_folder" || appId == "file_doc") {
        if (!m_iconThemeName.isEmpty()) {
            QString themed = resolveFreedesktopIconFile(appId);
            if (!themed.isEmpty()) return themed;
        }
        const QStringList names = (appId == "file_folder")
            ? QStringList{"file_folder", "folder", "file_manager"}
            : QStringList{"file_doc", "file"};
        for (const QString& n : names) {
            for (const QString& ext : QStringList{"png", "svg", "webp", "jpg", "ico"}) {
                QString assetIco = findAssetPath("icons/" + n + "." + ext);
                if (!assetIco.isEmpty()) return assetIco;
            }
        }
        return {};
    }
    if (appId.startsWith("linux:")) {
        QString lid = appId.mid(6);
        if (!m_iconThemeName.isEmpty()) {
            QString themed = resolveFreedesktopIconFile(lid);
            if (!themed.isEmpty()) return themed;
        }
        for (const auto& lm : m_linuxApps) {
            if (lm.id == lid && !lm.iconPath.isEmpty() && QFileInfo::exists(lm.iconPath)) return lm.iconPath;
        }
    } else if (appId.startsWith("termux:")) {
        QString tid = appId.mid(7);
        if (!m_iconThemeName.isEmpty()) {
            QString themed = resolveFreedesktopIconFile(tid);
            if (!themed.isEmpty()) return themed;
        }
        for (const auto& tm : m_termuxApps) {
            if (tm.id == tid && !tm.iconPath.isEmpty() && QFileInfo::exists(tm.iconPath)) return tm.iconPath;
        }
    } else if (appId.startsWith("tapp:")) {
        QString tid = appId.mid(5);
        for (const auto& tm : m_tapps) {
            if (tm.id == tid) {
                for (const QString& cand : QStringList{"icon.png", "icon.svg", "icon.webp", "icon.jpg"}) {
                    QString p = QDir(tm.installDir).filePath(cand);
                    if (QFileInfo::exists(p)) return p;
                }
                break;
            }
        }
    } else if (!appId.startsWith("plugin:")) {
        if (!m_iconThemeName.isEmpty()) {
            QString themed = resolveFreedesktopIconFile(appId);
            if (!themed.isEmpty()) return themed;
        }
        for (const QString& ext : QStringList{"png", "svg", "webp", "jpg", "ico"}) {
            QString assetIco = findAssetPath("icons/" + appId + "." + ext);
            if (!assetIco.isEmpty()) return assetIco;
        }
    }
    return {};
}

QPixmap DesktopShell::blurPixmap(const QPixmap& src, int radius) {
    if (src.isNull() || radius <= 0) return src;
    QSize smallSize(qMax(1, src.width() / 4), qMax(1, src.height() / 4));
    QPixmap small = src.scaled(smallSize, Qt::IgnoreAspectRatio, Qt::FastTransformation);

    QGraphicsScene scene;
    QGraphicsPixmapItem item(small);
    auto* blur = new QGraphicsBlurEffect();
    blur->setBlurRadius(radius / 4.0);
    blur->setBlurHints(QGraphicsBlurEffect::PerformanceHint);
    item.setGraphicsEffect(blur);
    scene.addItem(&item);

    QPixmap result(smallSize);
    result.fill(Qt::transparent);
    QPainter painter(&result);
    scene.render(&painter, QRectF(), QRectF(0, 0, smallSize.width(), smallSize.height()));
    painter.end();

    return result.scaled(src.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

QString DesktopShell::currentBaseKey() const {
    return QString("%1|%2|%3").arg(m_theme.darkMode ? 1 : 0)
                              .arg(m_theme.backdropPreset)
                              .arg(m_theme.wallpaperPath);
}

void DesktopShell::rebuildBlurredBackdrop() {
    m_memCacheCleared = false;
    if (!m_theme.glassEnabled || m_theme.hibernateMode) {
        m_blurredBackdrop = QPixmap();
        m_lastBlurRadius = -1;
    } else if (!m_renderedBackdrop.isNull()) {
        m_blurredBackdrop = blurPixmap(m_renderedBackdrop, m_theme.glassBlur);
        m_lastBlurRadius = m_theme.glassBlur;
    }
    for (OSWindow* w : m_windows) {
        if (w->isVisible()) w->update();
    }
    if (m_taskbar) m_taskbar->update();
    if (m_startMenu && m_startMenu->isVisible()) m_startMenu->update();
    if (m_controlPopup && m_controlPopup->isVisible()) m_controlPopup->update();
}

void DesktopShell::rebuildBackdrops(bool deferBlur) {
    if (!m_desktop || m_desktop->width() <= 0 || m_desktop->height() <= 0) return;
    QSize sz = m_desktop->size();
    QString baseKey = currentBaseKey();

    bool needsBaseRebuild = (sz != m_lastBackdropSize || baseKey != m_lastBaseKey || m_renderedBackdrop.isNull());
    if (needsBaseRebuild) {
        m_lastBackdropSize = sz;
        m_lastBaseKey = baseKey;

        if (m_theme.backdropPreset == "image" && !m_wallpaperRaw.isNull()) {
            QPixmap scaled = m_wallpaperRaw.scaled(
                sz, Qt::KeepAspectRatioByExpanding,
                deferBlur ? Qt::FastTransformation : Qt::SmoothTransformation);
            int x = (scaled.width() - sz.width()) / 2;
            int y = (scaled.height() - sz.height()) / 2;
            m_renderedBackdrop = scaled.copy(x, y, sz.width(), sz.height());
        } else {
            m_renderedBackdrop = QPixmap(sz);
            QPainter p(&m_renderedBackdrop);
            p.setRenderHint(QPainter::Antialiasing);

            auto drawOrb = [&](QPointF center, qreal radius, QColor c) {
                QRadialGradient rg(center, radius);
                rg.setColorAt(0.0, c);
                c.setAlpha(0);
                rg.setColorAt(1.0, c);
                p.setPen(Qt::NoPen);
                p.setBrush(rg);
                p.drawEllipse(center, radius, radius);
            };

            if (m_theme.darkMode) {
                if (m_theme.backdropPreset == "white") m_renderedBackdrop.fill(QColor("#09090b"));
                else if (m_theme.backdropPreset == "paper") m_renderedBackdrop.fill(QColor("#141417"));
                else if (m_theme.backdropPreset == "mist") m_renderedBackdrop.fill(QColor("#11131f"));
                else if (m_theme.backdropPreset == "sand") m_renderedBackdrop.fill(QColor("#1a1714"));
                else {
                    QLinearGradient base(0, 0, sz.width(), sz.height());
                    base.setColorAt(0.0, QColor("#18181b"));
                    base.setColorAt(1.0, QColor("#09090b"));
                    p.fillRect(0, 0, sz.width(), sz.height(), base);
                    drawOrb(QPointF(sz.width() * 0.32, sz.height() * 0.34), 320, QColor(56, 189, 248, 65));
                    drawOrb(QPointF(sz.width() * 0.68, sz.height() * 0.38), 340, QColor(168, 85, 247, 65));
                    drawOrb(QPointF(sz.width() * 0.50, sz.height() * 0.72), 340, QColor(244, 63, 94, 55));
                }
            } else {
                if (m_theme.backdropPreset == "white") m_renderedBackdrop.fill(QColor("#ffffff"));
                else if (m_theme.backdropPreset == "paper") m_renderedBackdrop.fill(QColor("#fafaf9"));
                else if (m_theme.backdropPreset == "mist") m_renderedBackdrop.fill(QColor("#eef2ff"));
                else if (m_theme.backdropPreset == "sand") m_renderedBackdrop.fill(QColor("#fef3c7"));
                else {
                    QLinearGradient base(0, 0, sz.width(), sz.height());
                    base.setColorAt(0.0, QColor("#ffffff"));
                    base.setColorAt(1.0, QColor("#f4f4f5"));
                    p.fillRect(0, 0, sz.width(), sz.height(), base);
                    drawOrb(QPointF(sz.width() * 0.32, sz.height() * 0.34), 310, QColor(125, 211, 252, 135));
                    drawOrb(QPointF(sz.width() * 0.68, sz.height() * 0.38), 330, QColor(196, 181, 253, 125));
                    drawOrb(QPointF(sz.width() * 0.50, sz.height() * 0.72), 340, QColor(253, 186, 116, 115));
                }
            }
        }
        m_wallpaperLabel->setPixmap(m_renderedBackdrop);
    }

    bool blurChanged = (m_theme.glassBlur != m_lastBlurRadius) || needsBaseRebuild || m_blurredBackdrop.isNull();
    if (!m_theme.glassEnabled || m_theme.hibernateMode) {
        m_blurDebounce->stop();
        m_blurredBackdrop = QPixmap();
        m_lastBlurRadius = -1;
        if (m_taskbar) m_taskbar->update();
    } else if (blurChanged) {
        if (deferBlur && !m_blurredBackdrop.isNull()) {
            m_blurDebounce->start();
        } else {
            m_blurDebounce->stop();
            rebuildBlurredBackdrop();
        }
    }
}

void DesktopShell::applyCustomCursor(bool enabled) {
    if (!enabled) { unsetCursor(); return; }
    auto [pm, hotspot] = OSIcons::cursorPixmap(m_theme);
    setCursor(QCursor(pm, hotspot.x(), hotspot.y()));
}

void DesktopShell::buildUI() {
    auto* central = new QWidget(this);
    setCentralWidget(central);
    auto* root = new QVBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    m_desktop = new DesktopCanvas(central);
    root->addWidget(m_desktop, 1);

    m_wallpaperLabel = new QLabel(m_desktop);
    m_wallpaperLabel->setAttribute(Qt::WA_OpaquePaintEvent, true);
    m_wallpaperLabel->lower();

    m_perfHud = new QLabel(m_desktop);
    m_perfHud->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_perfHud->hide();

    m_selBoxOverlay = new SelectionBoxOverlay(m_desktop);

    m_shotFlash = new ScreenshotFlashOverlay(m_desktop);
    m_shotFlash->onVisibilityChanged = [this](bool) {
        updateEmbeddedX11Masks(true);
    };
    m_snipOverlay = new RegionSnipOverlay(this);
    m_snipOverlay->onVisibilityChanged = [this](bool) {
        updateEmbeddedX11Masks(true);
    };
    m_snipOverlay->onCaptured = [this](const QPixmap& cropped, const QPixmap& fullFrozen, const QRect& region) {
        QApplication::clipboard()->setPixmap(cropped);
        QString fileName = "snip_" + QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss") + ".png";
        QString dest = QDir(activeDesktopDir()).filePath(fileName);
        if (m_shotFlash && m_desktop) {
            m_shotFlash->trigger(m_desktop->rect(), fullFrozen, region);
        }
        if (cropped.save(dest, "PNG")) {
            rebuildDesktopIcons();
            QTimer::singleShot(250, this, [this, cropped, dest]() {
                showCaptureToast(cropped, "Area Snip Saved & Copied", dest);
            });
        }
    };

    m_loginOverlay = new LoginOverlay(this);
    m_loginOverlay->backdropProvider = [this]() -> const QPixmap* {
        return !m_blurredBackdrop.isNull() ? &m_blurredBackdrop : &m_renderedBackdrop;
    };
    m_loginOverlay->onSignedIn = [this](const QString& username) {
        m_accounts.activeUsername = username;
        m_accounts.save();
        refreshAccountBadge();
        updateEmbeddedX11Masks(true);
    };
    m_loginOverlay->onRestart = [this]() { restartTOS(); };
    m_loginOverlay->onShutdown = [this]() { shutdownTOS(); };

    m_shotToast = new QFrame(m_desktop);
    m_shotToast->setObjectName("ShotToast");
    m_shotToast->hide();
    auto* stLay = new QHBoxLayout(m_shotToast);
    stLay->setContentsMargins(10, 8, 10, 8);
    stLay->setSpacing(10);

    m_shotThumb = new QLabel(m_shotToast);
    m_shotThumb->setFixedSize(84, 52);
    m_shotThumb->setStyleSheet("border-radius: 5px; background: #000000;");
    stLay->addWidget(m_shotThumb);

    auto* stText = new QVBoxLayout();
    stText->setSpacing(2);
    m_shotTitle = new QLabel("Screenshot Saved", m_shotToast);
    m_shotSub = new QLabel("", m_shotToast);
    stText->addWidget(m_shotTitle);
    stText->addWidget(m_shotSub);
    stLay->addLayout(stText);

    m_shotOpenBtn = new QPushButton("Open", m_shotToast);
    m_shotOpenBtn->setCursor(Qt::PointingHandCursor);
    connect(m_shotOpenBtn, &QPushButton::clicked, this, [this]() {
        m_shotToast->hide();
        updateEmbeddedX11Masks(false);
        if (!m_lastCapturePath.isEmpty()) openDesktopPath(m_lastCapturePath);
    });
    stLay->addWidget(m_shotOpenBtn);

    m_shotToastTimer = new QTimer(this);
    m_shotToastTimer->setSingleShot(true);
    connect(m_shotToastTimer, &QTimer::timeout, this, [this]() {
        if (m_shotToast) m_shotToast->hide();
        updateEmbeddedX11Masks(false);
    });

    m_sharePrompt = new QFrame(m_desktop);
    m_sharePrompt->setObjectName("SharePrompt");
    m_sharePrompt->setFixedWidth(360);
    m_sharePrompt->hide();
    auto* spLay = new QVBoxLayout(m_sharePrompt);
    spLay->setContentsMargins(14, 12, 14, 12);
    spLay->setSpacing(8);

    m_sharePromptTitle = new QLabel("Site wants to share your T OS screen", m_sharePrompt);
    m_sharePromptTitle->setWordWrap(true);
    spLay->addWidget(m_sharePromptTitle);

    m_sharePromptImg = new QLabel(m_sharePrompt);
    m_sharePromptImg->setFixedSize(332, 168);
    m_sharePromptImg->setAlignment(Qt::AlignCenter);
    m_sharePromptImg->setStyleSheet("background: #09090b; border-radius: 7px;");
    spLay->addWidget(m_sharePromptImg, 0, Qt::AlignCenter);

    auto* spHint = new QLabel("T OS Desktop (Window Only) · Host desktop stays private", m_sharePrompt);
    spHint->setAlignment(Qt::AlignCenter);
    spHint->setStyleSheet("color: #a1a1aa; font-size: 10px; background: transparent;");
    spLay->addWidget(spHint);

    auto* spBtnRow = new QHBoxLayout();
    spBtnRow->setSpacing(8);
    spBtnRow->addStretch();
    m_sharePromptDeny  = new QPushButton("Deny", m_sharePrompt);
    m_sharePromptAllow = new QPushButton("Share Screen", m_sharePrompt);
    m_sharePromptDeny->setCursor(Qt::PointingHandCursor);
    m_sharePromptAllow->setCursor(Qt::PointingHandCursor);
    connect(m_sharePromptDeny,  &QPushButton::clicked, this, [this]() { dismissSharePrompt(false); });
    connect(m_sharePromptAllow, &QPushButton::clicked, this, [this]() { dismissSharePrompt(true); });
    spBtnRow->addWidget(m_sharePromptDeny);
    spBtnRow->addWidget(m_sharePromptAllow);
    spLay->addLayout(spBtnRow);

    m_shareNotif = new QFrame(m_desktop);
    m_shareNotif->setObjectName("ShareNotif");
    m_shareNotif->setFixedSize(244, 174);
    m_shareNotif->hide();
    auto* snLay = new QVBoxLayout(m_shareNotif);
    snLay->setContentsMargins(8, 6, 8, 8);
    snLay->setSpacing(5);

    auto* snHdr = new QHBoxLayout();
    snHdr->setContentsMargins(0, 0, 0, 0);
    snHdr->setSpacing(6);
    auto* snDot = new QLabel(m_shareNotif);
    snDot->setFixedSize(8, 8);
    snDot->setStyleSheet("background: #10b981; border-radius: 4px;");
    m_shareNotifTitle = new QLabel("Sharing T OS", m_shareNotif);
    m_shareNotifHide = new QPushButton("Hide", m_shareNotif);
    m_shareNotifStop = new QPushButton("Stop", m_shareNotif);
    m_shareNotifHide->setCursor(Qt::PointingHandCursor);
    m_shareNotifStop->setCursor(Qt::PointingHandCursor);
    connect(m_shareNotifHide, &QPushButton::clicked, this, [this]() {
        m_shareNotifUserHidden = true;
        if (m_shareNotif) m_shareNotif->hide();
        updateEmbeddedX11Masks(false);
    });
    connect(m_shareNotifStop, &QPushButton::clicked, this, [this]() {
        if (m_activeShareBrowser) m_activeShareBrowser->stopScreenShare();
        m_activeShareBrowser = nullptr;
        setScreenShareOverlayActive(false, "");
    });
    snHdr->addWidget(snDot);
    snHdr->addWidget(m_shareNotifTitle, 1);
    snHdr->addWidget(m_shareNotifHide);
    snHdr->addWidget(m_shareNotifStop);
    snLay->addLayout(snHdr);

    m_shareNotifImg = new QLabel(m_shareNotif);
    m_shareNotifImg->setFixedSize(228, 128);
    m_shareNotifImg->setAlignment(Qt::AlignCenter);
    m_shareNotifImg->setStyleSheet("background: #09090b; border-radius: 6px;");
    snLay->addWidget(m_shareNotifImg, 0, Qt::AlignCenter);

    m_shareBar = new ShareFloatingBar(m_desktop);
    m_shareBar->setObjectName("ShareBar");
    m_shareBar->hide();
    auto* sbLay = new QHBoxLayout(m_shareBar);
    sbLay->setContentsMargins(10, 6, 8, 6);
    sbLay->setSpacing(8);

    auto* sbGrip = new QLabel("⋮⋮", m_shareBar);
    sbGrip->setStyleSheet("color: #71717a; font-size: 12px; font-weight: 700; background: transparent;");
    auto* sbDot = new QLabel(m_shareBar);
    sbDot->setFixedSize(8, 8);
    sbDot->setStyleSheet("background: #10b981; border-radius: 4px;");
    m_shareBarLbl = new QLabel("Sharing T OS", m_shareBar);

    m_shareBarPrevBtn = new QPushButton("Preview", m_shareBar);
    m_shareBarHideBtn = new QPushButton("Hide", m_shareBar);
    m_shareBarStopBtn = new QPushButton("Stop", m_shareBar);
    for (auto* b : {m_shareBarPrevBtn, m_shareBarHideBtn, m_shareBarStopBtn}) {
        b->setCursor(Qt::PointingHandCursor);
    }
    connect(m_shareBarPrevBtn, &QPushButton::clicked, this, [this]() {
        if (!m_shareNotif) return;
        if (m_shareNotif->isVisible()) {
            m_shareNotifUserHidden = true;
            m_shareNotif->hide();
        } else {
            m_shareNotifUserHidden = false;
            m_shareNotif->show();
            positionShareOverlays();
        }
        updateEmbeddedX11Masks(false);
    });
    connect(m_shareBarHideBtn, &QPushButton::clicked, this, [this]() {
        m_shareBarHidden = true;
        if (m_shareBar) m_shareBar->hide();
        updateEmbeddedX11Masks(false);
    });
    connect(m_shareBarStopBtn, &QPushButton::clicked, this, [this]() {
        if (m_activeShareBrowser) m_activeShareBrowser->stopScreenShare();
        m_activeShareBrowser = nullptr;
        setScreenShareOverlayActive(false, "");
    });

    sbLay->addWidget(sbGrip);
    sbLay->addWidget(sbDot);
    sbLay->addWidget(m_shareBarLbl);
    sbLay->addWidget(m_shareBarPrevBtn);
    sbLay->addWidget(m_shareBarHideBtn);
    sbLay->addWidget(m_shareBarStopBtn);

    m_taskbar = new GlassFrame(m_desktop);
    m_taskbar->sharedBackdropProvider = [this]() -> const QPixmap* { return &m_blurredBackdrop; };
    auto* tb = new QHBoxLayout(m_taskbar);
    tb->setContentsMargins(12, 4, 16, 4);
    tb->setSpacing(8);

    m_startBtn = new QPushButton("T OS", m_taskbar);
    m_startBtn->setCursor(Qt::PointingHandCursor);
    connect(m_startBtn, &QPushButton::clicked, this, &DesktopShell::toggleStartMenu);
    tb->addWidget(m_startBtn);

    auto* appStrip = new QWidget(m_taskbar);
    appStrip->setStyleSheet("background: transparent; border: none;");
    m_taskbarAppsLayout = new QHBoxLayout(appStrip);
    m_taskbarAppsLayout->setContentsMargins(4, 0, 4, 0);
    m_taskbarAppsLayout->setSpacing(6);
    m_taskbarAppsLayout->addStretch();
    tb->addWidget(appStrip, 1);

    m_hibBadge = new QLabel("HIBERNATE", m_taskbar);
    m_hibBadge->setAlignment(Qt::AlignCenter);
    m_hibBadge->hide();
    tb->addWidget(m_hibBadge);

    m_recBtn = new QPushButton("STOP 00:00", m_taskbar);
    m_recBtn->setToolTip("Stop Screen Recording (Ctrl+Shift+R)");
    m_recBtn->setCursor(Qt::PointingHandCursor);
    m_recBtn->hide();
    connect(m_recBtn, &QPushButton::clicked, this, &DesktopShell::toggleScreenRecording);
    tb->addWidget(m_recBtn);

    m_shareBtn = new QPushButton("LIVE · Share", m_taskbar);
    m_shareBtn->setToolTip("T OS screen is being shared — click to show/hide floating bar");
    m_shareBtn->setCursor(Qt::PointingHandCursor);
    m_shareBtn->hide();
    connect(m_shareBtn, &QPushButton::clicked, this, [this]() {
        if (!m_shareActive || !m_shareBar) return;
        if (m_shareBar->isVisible()) {
            m_shareBarHidden = true;
            m_shareBar->hide();
        } else {
            m_shareBarHidden = false;
            m_shareBar->show();
            positionShareOverlays();
        }
        updateEmbeddedX11Masks(false);
    });
    tb->addWidget(m_shareBtn);

    m_batteryLabel = new QLabel(m_taskbar);
    m_batteryLabel->setAlignment(Qt::AlignCenter);
    m_batteryLabel->hide();
    tb->addWidget(m_batteryLabel);

    m_trayBtn = new QPushButton("Controls", m_taskbar);
    m_trayBtn->setCursor(Qt::PointingHandCursor);
    connect(m_trayBtn, &QPushButton::clicked, this, &DesktopShell::toggleControlPopup);
    tb->addWidget(m_trayBtn);

    m_clockLabel = new QLabel(m_taskbar);
    m_clockLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    tb->addWidget(m_clockLabel);

    m_startMenu = new GlassFrame(m_desktop);
    m_startMenu->sharedBackdropProvider = [this]() -> const QPixmap* { return &m_blurredBackdrop; };
    m_startMenu->hide();

    auto* smRoot = new QVBoxLayout(m_startMenu);
    smRoot->setContentsMargins(0, 0, 0, 0);
    smRoot->setSpacing(0);

    m_smTopBar = new QFrame(m_startMenu);
    auto* topLay = new QHBoxLayout(m_smTopBar);
    topLay->setContentsMargins(14, 10, 12, 10);
    topLay->setSpacing(10);

    m_smUserBtn = new ClickableAccountTile(m_smTopBar);
    m_smUserBtn->setObjectName("MenuUserPill");
    m_smUserBtn->setFixedHeight(36);
    auto* ubLay = new QHBoxLayout(m_smUserBtn);
    ubLay->setContentsMargins(6, 3, 10, 3);
    ubLay->setSpacing(8);

    m_smAvatar = new QLabel("U", m_smUserBtn);
    m_smAvatar->setFixedSize(28, 28);
    m_smAvatar->setAlignment(Qt::AlignCenter);
    m_smAvatar->setAttribute(Qt::WA_TransparentForMouseEvents);

    m_smUserLbl = new QLabel("T OS User", m_smUserBtn);
    m_smUserLbl->setAttribute(Qt::WA_TransparentForMouseEvents);

    m_smUserCaret = new QLabel("▾", m_smUserBtn);
    m_smUserCaret->setAttribute(Qt::WA_TransparentForMouseEvents);

    ubLay->addWidget(m_smAvatar);
    ubLay->addWidget(m_smUserLbl);
    ubLay->addWidget(m_smUserCaret);
    m_smUserBtn->onClicked = [this]() { openAccountSwitcherMenu(); };

    m_startSearch = new QLineEdit(m_smTopBar);
    m_startSearch->setPlaceholderText("Search...");
    connect(m_startSearch, &QLineEdit::textChanged, this, [this](const QString& txt) {
        if (!txt.isEmpty()) closeUserSwitchMenu();
        if (!txt.isEmpty() && m_launcherPlacesMode) {
            m_launcherPlacesMode = false;
            updateLauncherFooterTabs();
        }
        rebuildKickoffGrid(txt);
    });
    connect(m_startSearch, &QLineEdit::returnPressed, this, [this]() {
        if (!m_filteredStartApps.isEmpty()) {
            AppSpec first = m_filteredStartApps.first();
            closeStartMenu();
            launchApp(first);
        }
    });

    m_smSettingsQuick = new QPushButton("CFG", m_smTopBar);
    m_smSettingsQuick->setToolTip("System Settings");
    m_smSettingsQuick->setCursor(Qt::PointingHandCursor);
    m_smSettingsQuick->setFixedSize(34, 28);
    connect(m_smSettingsQuick, &QPushButton::clicked, this, [this]() {
        closeStartMenu();
        launchApp(findAppSpec("settings"));
    });

    m_smSnipQuick = new QPushButton("SNIP", m_smTopBar);
    m_smSnipQuick->setToolTip("Area Screenshot (Ctrl+Shift+A)");
    m_smSnipQuick->setCursor(Qt::PointingHandCursor);
    m_smSnipQuick->setFixedSize(40, 28);
    connect(m_smSnipQuick, &QPushButton::clicked, this, &DesktopShell::startRegionScreenshot);

    m_smShotQuick = new QPushButton("SC", m_smTopBar);
    m_smShotQuick->setToolTip("Full Screenshot (Ctrl+Shift+S)");
    m_smShotQuick->setCursor(Qt::PointingHandCursor);
    m_smShotQuick->setFixedSize(32, 28);
    connect(m_smShotQuick, &QPushButton::clicked, this, &DesktopShell::takeDesktopScreenshot);

    topLay->addWidget(m_smUserBtn);
    topLay->addWidget(m_startSearch, 1);
    topLay->addWidget(m_smSettingsQuick);
    topLay->addWidget(m_smSnipQuick);
    topLay->addWidget(m_smShotQuick);
    smRoot->addWidget(m_smTopBar);

    auto* bodyRow = new QHBoxLayout();
    bodyRow->setContentsMargins(0, 0, 0, 0);
    bodyRow->setSpacing(0);

    m_smCatPane = new QFrame(m_startMenu);
    m_smCatPane->setStyleSheet("background: transparent;");
    m_smCatLayout = new QVBoxLayout(m_smCatPane);
    m_smCatLayout->setContentsMargins(10, 10, 10, 10);
    m_smCatLayout->setSpacing(3);
    bodyRow->addWidget(m_smCatPane);

    m_smVertDiv = new QFrame(m_startMenu);
    m_smVertDiv->setFixedWidth(1);
    bodyRow->addWidget(m_smVertDiv);

    m_startScroll = new QScrollArea(m_startMenu);
    m_startScroll->setWidgetResizable(true);
    m_startScroll->setFrameShape(QFrame::NoFrame);
    m_startScroll->viewport()->setAutoFillBackground(false);
    m_startScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    m_startGridContent = new QWidget(m_startScroll);
    m_startGridContent->setStyleSheet("background: transparent;");
    m_startGridLayout = new QGridLayout(m_startGridContent);
    m_startGridLayout->setContentsMargins(14, 12, 14, 12);
    m_startGridLayout->setSpacing(8);
    m_startGridLayout->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    m_startScroll->setWidget(m_startGridContent);
    bodyRow->addWidget(m_startScroll, 1);

    smRoot->addLayout(bodyRow, 1);

    m_smFooter = new QFrame(m_startMenu);
    auto* footLay = new QHBoxLayout(m_smFooter);
    footLay->setContentsMargins(12, 6, 12, 6);
    footLay->setSpacing(6);

    m_smTabApps   = new QPushButton("Applications", m_smFooter);
    m_smTabPlaces = new QPushButton("Places", m_smFooter);
    m_smHibernateBtn = new QPushButton("Sleep", m_smFooter);
    m_smRestartBtn   = new QPushButton("Restart", m_smFooter);
    m_quitBtn        = new QPushButton("Shut Down", m_smFooter);

    for (auto* b : {m_smTabApps, m_smTabPlaces, m_smHibernateBtn, m_smRestartBtn, m_quitBtn}) {
        b->setCursor(Qt::PointingHandCursor);
    }

    connect(m_smTabApps, &QPushButton::clicked, this, [this]() {
        closeUserSwitchMenu();
        m_launcherPlacesMode = false;
        updateLauncherFooterTabs();
        rebuildKickoffCategories();
        rebuildKickoffGrid(m_startSearch ? m_startSearch->text() : "");
    });
    connect(m_smTabPlaces, &QPushButton::clicked, this, [this]() {
        closeUserSwitchMenu();
        m_launcherPlacesMode = true;
        updateLauncherFooterTabs();
        rebuildKickoffCategories();
        rebuildKickoffGrid("");
    });
    connect(m_smHibernateBtn, &QPushButton::clicked, this, &DesktopShell::suspendOrHibernate);
    connect(m_smRestartBtn, &QPushButton::clicked, this, &DesktopShell::restartTOS);
    connect(m_quitBtn, &QPushButton::clicked, this, &DesktopShell::shutdownTOS);

    footLay->addWidget(m_smTabApps);
    footLay->addWidget(m_smTabPlaces);
    footLay->addStretch();
    footLay->addWidget(m_smHibernateBtn);
    footLay->addWidget(m_smRestartBtn);
    footLay->addWidget(m_quitBtn);
    smRoot->addWidget(m_smFooter);

    m_controlPopup = new GlassFrame(m_desktop);
    m_controlPopup->sharedBackdropProvider = [this]() -> const QPixmap* { return &m_blurredBackdrop; };
    m_controlPopup->hide();

    auto* cpLay = new QVBoxLayout(m_controlPopup);
    cpLay->setContentsMargins(14, 12, 14, 12);
    cpLay->setSpacing(10);

    auto* netRow = new QHBoxLayout();
    netRow->setSpacing(8);
    m_netLabel = new QLabel("Network: Checking...", m_controlPopup);
    m_netLabel->setStyleSheet("font-size: 12px; font-weight: 600; background: transparent;");
    m_wifiBtn = new QPushButton("Wi-Fi...", m_controlPopup);
    m_wifiBtn->setCursor(Qt::PointingHandCursor);
    connect(m_wifiBtn, &QPushButton::clicked, this, [this]() {
        if (m_controlPopupOpen) {
            m_controlPopupOpen = false;
            m_controlPopup->hide();
            updateEmbeddedX11Masks(false);
        }
        openWifiManager();
    });
    netRow->addWidget(m_netLabel, 1);
    netRow->addWidget(m_wifiBtn);
    cpLay->addLayout(netRow);

    auto addSliderRow = [&](const QString& title, int minV, QSlider*& slider, QLabel*& valLbl) {
        auto* row = new QHBoxLayout();
        auto* lbl = new QLabel(title, m_controlPopup);
        lbl->setFixedWidth(72);
        lbl->setStyleSheet("font-size: 11px; background: transparent;");
        slider = new QSlider(Qt::Horizontal, m_controlPopup);
        slider->setRange(minV, 100);
        valLbl = new QLabel("--%", m_controlPopup);
        valLbl->setFixedWidth(36);
        valLbl->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        valLbl->setStyleSheet("font-size: 11px; background: transparent;");
        row->addWidget(lbl);
        row->addWidget(slider, 1);
        row->addWidget(valLbl);
        cpLay->addLayout(row);
    };

    addSliderRow("Volume", 0, m_volSlider, m_volVal);
    addSliderRow("Brightness", 20, m_briSlider, m_briVal);

    auto* volDebounce = new QTimer(this);
    volDebounce->setSingleShot(true);
    volDebounce->setInterval(35);
    connect(volDebounce, &QTimer::timeout, this, [this]() {
        if (m_volSlider) tos_set_volume(m_volSlider->value());
    });

    auto* briDebounce = new QTimer(this);
    briDebounce->setSingleShot(true);
    briDebounce->setInterval(35);
    connect(briDebounce, &QTimer::timeout, this, [this]() {
        if (m_briSlider) tos_set_brightness(qBound(20, m_briSlider->value(), 100));
    });

    connect(m_volSlider, &QSlider::valueChanged, this, [this, volDebounce](int v) {
        m_volVal->setText(QString::number(v) + "%");
        volDebounce->start();
    });
    connect(m_briSlider, &QSlider::valueChanged, this, [this, briDebounce](int v) {
        int safeV = qBound(20, v, 100);
        m_briVal->setText(QString::number(safeV) + "%");
        briDebounce->start();
    });

    m_desktop->onLeftClick = [this](bool ctrlHeld) {
        closeStartMenu();
        if (m_controlPopupOpen) {
            m_controlPopupOpen = false;
            m_controlPopup->hide();
            updateEmbeddedX11Masks(false);
        }
        if (!ctrlHeld) clearDesktopSelection();
        if (m_activeWin) {
            m_activeWin->setActiveStyle(false);
            m_activeWin = nullptr;
            refreshTaskbarStyles();
        }
        reclaimX11Focus(this);
        setFocus();
    };
    m_desktop->onDragSelect = [this](const QRect& r, bool additive) {
        if (m_selBoxOverlay) m_selBoxOverlay->updateBox(r, QColor(m_theme.effectiveAccent()));
        updateDesktopSelectionRect(r, additive);
    };
    m_desktop->onDragSelectEnd = [this]() {
        if (m_selBoxOverlay) m_selBoxOverlay->hide();
    };
    m_desktop->onResized = [this]() {
        if (m_wallpaperLabel) {
            m_wallpaperLabel->setGeometry(m_desktop->rect());
            rebuildBackdrops(true);
        }
        positionTaskbar();
        layoutDesktopIcons();
        for (OSWindow* win : m_windows) {
            if (win->isMaximized) win->setGeometry(desktopWorkArea());
        }
        updateStartMenuGeometry();
        if (m_startMenuOpen && m_startMenu) {
            m_startMenu->move(12, m_desktop->height() - currentTaskbarH() - m_startMenu->height() - 10);
        }
        if (m_controlPopupOpen && m_controlPopup) {
            m_controlPopup->move(m_desktop->width() - m_controlPopup->width() - 10,
                                 m_desktop->height() - currentTaskbarH() - m_controlPopup->height() - 10);
        }
        positionShareOverlays();
        for (auto* embed : m_x11Embeds) {
            if (embed) embed->syncPosition();
        }
        updateEmbeddedX11Masks(false);
    };
    m_desktop->onRightClick = [this](QPoint globalPos) {
        closeStartMenu();
        QMenu menu(this);
        menu.setStyleSheet(desktopMenuStyle());

        QMenu* newMenu = menu.addMenu("New File");
        newMenu->setStyleSheet(desktopMenuStyle());
        connect(newMenu->addAction("Text File (.txt)"), &QAction::triggered, this, [this]() {
            createDesktopFile("txt", "notes.txt");
        });
        connect(newMenu->addAction("T OS Script (.tos)"), &QAction::triggered, this, [this]() {
            createDesktopFile("tos", "app.tos", "window \"My App\" 360 240\ntext \"Hello from T OS!\"\n");
        });
        connect(newMenu->addAction("Python Script (.py)"), &QAction::triggered, this, [this]() {
            createDesktopFile("py", "script.py", "print(\"Hello from T OS!\")\n");
        });
        connect(newMenu->addAction("C++ Source (.cpp)"), &QAction::triggered, this, [this]() {
            createDesktopFile("cpp", "main.cpp", "#include <iostream>\nint main() { std::cout << \"Hello!\\n\"; }\n");
        });

        connect(menu.addAction("New Folder"), &QAction::triggered, this, &DesktopShell::createDesktopFolder);
        QAction* actPasteDesk = menu.addAction("Paste");
        actPasteDesk->setEnabled(OSClipboard::hasFiles());
        connect(actPasteDesk, &QAction::triggered, this, &DesktopShell::pasteToDesktop);
        menu.addSeparator();

        if (!m_hiddenApps.isEmpty()) {
            QMenu* addMenu = menu.addMenu("Restore App Icon");
            addMenu->setStyleSheet(desktopMenuStyle());
            for (const auto& app : m_apps) {
                if (!m_hiddenApps.contains(app.id)) continue;
                connect(addMenu->addAction(app.name), &QAction::triggered, this, [this, id = app.id]() {
                    m_hiddenApps.remove(id);
                    rebuildDesktopIcons();
                    scheduleSaveConfig();
                });
            }
        }

        connect(menu.addAction("Auto-Arrange Icons"), &QAction::triggered, this, &DesktopShell::autoArrangeDesktopIcons);
        connect(menu.addAction("Open Installer"), &QAction::triggered, this, [this]() {
            launchApp(findAppSpec("installer"));
        });
        QAction* actSnip = menu.addAction("Screenshot Area (Ctrl+Shift+A)");
        QAction* actShot = menu.addAction("Take Screenshot (Ctrl+Shift+S)");
        connect(menu.addAction(m_recording ? "Stop Screen Recording" : "Record Screen (Ctrl+Shift+R)"),
                &QAction::triggered, this, &DesktopShell::toggleScreenRecording);
        menu.addSeparator();
        connect(menu.addAction("Change Wallpaper..."), &QAction::triggered, this, &DesktopShell::chooseWallpaper);
        connect(menu.addAction("Icon & Theme Packs..."), &QAction::triggered, this, &DesktopShell::openAppearancePacksDialog);
        connect(menu.addAction("Settings"), &QAction::triggered, this, [this]() {
            launchApp(findAppSpec("settings"));
        });
        connect(menu.addAction("Toggle Fullscreen (F11)"), &QAction::triggered, this, [this]() {
            isFullScreen() ? showNormal() : showFullScreen();
        });
        QAction* chosen = menu.exec(globalPos);
        if (chosen == actSnip) startRegionScreenshot();
        else if (chosen == actShot) takeDesktopScreenshot();
    };
}

void DesktopShell::applyThemeAll(bool save) {
    if (m_desktop) m_desktop->setTargetIntervalMs(m_theme.frameIntervalMs());
    QString cursorKey = QString("%1|%2|%3|%4|%5|%6")
        .arg(m_theme.customCursor ? 1 : 0).arg(m_theme.darkMode ? 1 : 0)
        .arg(m_theme.cursorStyle).arg(m_theme.cursorSize)
        .arg(m_theme.cursorColorMode, m_theme.effectiveAccent());
    if (cursorKey != m_lastCursorKey) {
        m_lastCursorKey = cursorKey;
        applyCustomCursor(m_theme.customCursor);
    }
    rebuildBackdrops(true);

    QString fontKey = QString("%1|%2").arg(m_theme.fontFamily, m_theme.customFontPath);
    if (fontKey != m_lastFontKey) {
        m_lastFontKey = fontKey;
        if (!m_theme.customFontPath.isEmpty() && QFileInfo::exists(m_theme.customFontPath)) {
            QString loaded = loadCustomFontFile(m_theme.customFontPath);
            if (!loaded.isEmpty() && m_theme.fontFamily.isEmpty()) {
                m_theme.fontFamily = loaded;
            }
        }
        QFont appFont = qApp->font();
        appFont.setFamily(m_theme.fontFamily.trimmed().isEmpty() ? m_defaultFontFamily : m_theme.fontFamily.trimmed());
        qApp->setFont(appFont);
        for (auto* icon : m_desktopIcons) icon->update();
    }

    QString appStyleKey = QString("%1|%2|%3").arg(m_theme.darkMode ? 1 : 0).arg(m_theme.accentHex, m_theme.fontFamily);
    if (appStyleKey != m_lastAppStyleKey) {
        m_lastAppStyleKey = appStyleKey;

        QPalette pal;
        if (m_theme.darkMode) {
            pal.setColor(QPalette::Window, QColor("#18181c"));
            pal.setColor(QPalette::WindowText, QColor("#f4f4f5"));
            pal.setColor(QPalette::Base, QColor("#24242b"));
            pal.setColor(QPalette::AlternateBase, QColor("#1f1f26"));
            pal.setColor(QPalette::Text, QColor("#f4f4f5"));
            pal.setColor(QPalette::Button, QColor("#27272f"));
            pal.setColor(QPalette::ButtonText, QColor("#f4f4f5"));
            pal.setColor(QPalette::PlaceholderText, QColor("#71717a"));
        } else {
            pal.setColor(QPalette::Window, QColor("#ffffff"));
            pal.setColor(QPalette::WindowText, QColor("#18181b"));
            pal.setColor(QPalette::Base, QColor("#f4f4f5"));
            pal.setColor(QPalette::AlternateBase, QColor("#fafafa"));
            pal.setColor(QPalette::Text, QColor("#18181b"));
            pal.setColor(QPalette::Button, QColor("#f4f4f5"));
            pal.setColor(QPalette::ButtonText, QColor("#18181b"));
            pal.setColor(QPalette::PlaceholderText, QColor("#71717a"));
        }
        pal.setColor(QPalette::Highlight, QColor(m_theme.effectiveAccent()));
        pal.setColor(QPalette::HighlightedText, QColor(m_theme.accentButtonText()));
        qApp->setPalette(pal);
        qApp->setStyleSheet(buildGlobalDialogStyle(m_theme));
    }

    if (m_shotToast) {
        m_shotToast->setStyleSheet(QString(
            "QFrame#ShotToast { background: %1; border: 1px solid %2; border-radius: 10px; }")
            .arg(m_theme.darkMode ? "rgba(20,20,25,238)" : "rgba(255,255,255,245)", m_theme.borderHex()));
        m_shotTitle->setStyleSheet(QString("color: %1; font-size: 12px; font-weight: 700; background: transparent;").arg(m_theme.textPrimary()));
        m_shotSub->setStyleSheet(QString("color: %1; font-size: 10px; background: transparent;").arg(m_theme.textSecondary()));
        m_shotOpenBtn->setStyleSheet(QString(
            "QPushButton { background: %1; color: %2; border: none; border-radius: 6px; padding: 5px 10px; font-size: 11px; font-weight: 600; }"
            "QPushButton:hover { background: %3; }")
            .arg(m_theme.effectiveAccent(), m_theme.accentButtonText(), m_theme.accentHoverHex()));
    }
    if (m_sharePrompt) {
        m_sharePrompt->setStyleSheet(QString(
            "QFrame#SharePrompt { background: %1; border: 1px solid %2; border-radius: 12px; }")
            .arg(m_theme.darkMode ? "rgba(18,19,25,244)" : "rgba(255,255,255,248)", m_theme.borderHex()));
        m_sharePromptTitle->setStyleSheet(QString("color: %1; font-size: 13px; font-weight: 700; background: transparent;").arg(m_theme.textPrimary()));
        m_sharePromptDeny->setStyleSheet(QString(
            "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 7px; padding: 6px 14px; font-size: 11px; font-weight: 600; }"
            "QPushButton:hover { border-color: %4; }")
            .arg(m_theme.surfaceElevated(), m_theme.textPrimary(), m_theme.borderHex(), m_theme.effectiveAccent()));
        m_sharePromptAllow->setStyleSheet(QString(
            "QPushButton { background: %1; color: %2; border: none; border-radius: 7px; padding: 6px 14px; font-size: 11px; font-weight: 700; }"
            "QPushButton:hover { background: %3; }")
            .arg(m_theme.effectiveAccent(), m_theme.accentButtonText(), m_theme.accentHoverHex()));
    }
    if (m_shareNotif) {
        m_shareNotif->setStyleSheet(QString(
            "QFrame#ShareNotif { background: %1; border: 1px solid rgba(16,185,129,165); border-radius: 10px; }")
            .arg(m_theme.darkMode ? "rgba(18,19,25,240)" : "rgba(255,255,255,245)"));
        m_shareNotifTitle->setStyleSheet(QString("color: %1; font-size: 10px; font-weight: 700; background: transparent;").arg(m_theme.textPrimary()));
        m_shareNotifHide->setStyleSheet(QString(
            "QPushButton { background: %1; color: %2; border: none; border-radius: 4px; padding: 2px 7px; font-size: 10px; font-weight: 600; }"
            "QPushButton:hover { background: %3; }")
            .arg(m_theme.hoverOverlay(), m_theme.textPrimary(), m_theme.borderHex()));
        m_shareNotifStop->setStyleSheet(
            "QPushButton { background: #dc2626; color: #ffffff; border: none; border-radius: 4px; padding: 2px 8px; font-size: 10px; font-weight: 700; }"
            "QPushButton:hover { background: #b91c1c; }");
    }
    if (m_shareBar) {
        m_shareBar->setStyleSheet(QString(
            "QFrame#ShareBar { background: %1; border: 1px solid rgba(16,185,129,185); border-radius: 11px; }")
            .arg(m_theme.darkMode ? "rgba(18,19,25,242)" : "rgba(255,255,255,246)"));
        m_shareBarLbl->setStyleSheet(QString("color: %1; font-size: 11px; font-weight: 700; background: transparent;").arg(m_theme.textPrimary()));
        QString sbSubCss = QString(
            "QPushButton { background: %1; color: %2; border: none; border-radius: 6px; padding: 4px 9px; font-size: 10px; font-weight: 600; }"
            "QPushButton:hover { background: %3; }")
            .arg(m_theme.hoverOverlay(), m_theme.textPrimary(), m_theme.borderHex());
        m_shareBarPrevBtn->setStyleSheet(sbSubCss);
        m_shareBarHideBtn->setStyleSheet(sbSubCss);
        m_shareBarStopBtn->setStyleSheet(
            "QPushButton { background: #dc2626; color: #ffffff; border: none; border-radius: 6px; padding: 4px 10px; font-size: 10px; font-weight: 700; }"
            "QPushButton:hover { background: #b91c1c; }");
    }
    updateRecordButtonStyle();

    QString iconLayoutKey = QString("%1|%2|%3|%4|%5")
        .arg(m_theme.desktopScale, 0, 'f', 2).arg(m_theme.iconSize)
        .arg(m_theme.showDesktopIcons ? 1 : 0).arg(m_theme.darkMode ? 1 : 0)
        .arg(m_theme.effectiveAccent());
    if (m_watchedDesktopDir != activeDesktopDir()) {
        m_lastIconLayoutKey = iconLayoutKey;
        syncDesktopWatcher();
        rebuildDesktopIcons();
    } else if (iconLayoutKey != m_lastIconLayoutKey) {
        m_lastIconLayoutKey = iconLayoutKey;
        layoutDesktopIcons();
    }

    m_perfHud->setStyleSheet(QString(
        "background: %1; color: %2; border: 1px solid %3; border-radius: 7px; "
        "padding: 4px 10px; font-family: monospace; font-size: 11px; font-weight: 600;")
        .arg(m_theme.darkMode ? "rgba(14,14,18,210)" : "rgba(255,255,255,220)",
             m_theme.textPrimary(), m_theme.borderHex()));
    updatePerfHud();

    positionTaskbar();
    int tbAlpha = qBound(30, qRound((m_theme.taskbarOpacity / 100.0) * 255.0), 255);
    m_taskbar->setGlassAppearance(
        m_theme.glassEnabled && !m_theme.hibernateMode,
        m_theme.darkMode, 0, m_theme.taskbarTintColor(), Qt::transparent, false, tbAlpha);

    {
        int logoPx = m_theme.scaled(22);
        QString customLogo = resolveDefaultLogo();
        if (!customLogo.isEmpty()) {
            m_startBtn->setIcon(QIcon(customLogo));
        } else {
            m_startBtn->setIcon(QIcon(OSIcons::tosLogoPixmap(logoPx, true)));
        }
        m_startBtn->setIconSize(QSize(logoPx, logoPx));
        m_startBtn->setText(" T OS");
    }
    m_startBtn->setStyleSheet(QString(
        "QPushButton { background: %1; color: %2; font-weight: 700; border: none; "
        "border-radius: 8px; padding: %3px %4px %3px %5px; font-size: %6px; letter-spacing: 0.4px; }"
        "QPushButton:hover { background: %7; }")
        .arg(m_theme.effectiveAccent(), m_theme.accentButtonText())
        .arg(m_theme.scaled(4)).arg(m_theme.scaled(12)).arg(m_theme.scaled(8)).arg(m_theme.scaledFont(12))
        .arg(m_theme.accentHoverHex()));

    m_hibBadge->setVisible(m_theme.hibernateMode);
    m_hibBadge->setStyleSheet(QString(
        "background: rgba(16,185,129,40); color: #10b981; border: none; "
        "border-radius: 7px; padding: 3px 8px; font-size: %1px; font-weight: 700;")
        .arg(m_theme.scaledFont(10)));

    m_trayBtn->setStyleSheet(QString(
        "QPushButton { background: transparent; color: %1; border: none; "
        "border-radius: 7px; padding: %2px %3px; font-size: %4px; font-weight: 500; }"
        "QPushButton:hover { background: %5; }")
        .arg(m_theme.textPrimary())
        .arg(m_theme.scaled(5)).arg(m_theme.scaled(10)).arg(m_theme.scaledFont(11))
        .arg(m_theme.hoverOverlay()));

    m_clockLabel->setStyleSheet(QString("color: %1; font-size: %2px; font-weight: 500; background: transparent;")
        .arg(m_theme.textPrimary()).arg(m_theme.scaledFont(11)));
    updateClock();
    updateBattery();

    m_controlPopup->setFixedSize(m_theme.scaled(310), m_theme.scaled(152));
    if (m_wifiBtn) {
        m_wifiBtn->setStyleSheet(QString(
            "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 6px; "
            "padding: 3px 9px; font-size: %4px; font-weight: 600; }"
            "QPushButton:hover { border-color: %5; }")
            .arg(m_theme.surfaceElevated(), m_theme.textPrimary(), m_theme.borderHex())
            .arg(m_theme.scaledFont(10))
            .arg(m_theme.effectiveAccent()));
    }
    m_controlPopup->setGlassAppearance(
        m_theme.glassEnabled && !m_theme.hibernateMode, m_theme.darkMode, m_theme.cornerRadius,
        QColor(m_theme.darkMode ? "#18181b" : "#ffffff"),
        QColor(m_theme.darkMode ? "#2e2e34" : "#e4e4e7"));
    m_controlPopup->setStyleSheet(QString(
        "QLabel { color: %1; background: transparent; }"
        "QSlider::groove:horizontal { height: 6px; background: %2; border-radius: 3px; }"
        "QSlider::sub-page:horizontal { background: %3; border-radius: 3px; }"
        "QSlider::handle:horizontal { width: 14px; height: 14px; margin: -4px 0; "
        "border-radius: 7px; background: %3; border: 2px solid %4; }")
        .arg(m_theme.textPrimary(),
             m_theme.darkMode ? "#3f3f46" : "#d4d4d8",
             m_theme.effectiveAccent(),
             m_theme.darkMode ? "#18181b" : "#ffffff"));

    int clampedRad = qBound(0, m_theme.cornerRadius, 20);
    int innerRad = qMax(0, clampedRad - 1);
    updateStartMenuGeometry();
    m_startMenu->setGlassAppearance(
        m_theme.glassEnabled && !m_theme.hibernateMode, m_theme.darkMode, clampedRad,
        QColor(m_theme.darkMode ? "#16181e" : "#ffffff"),
        QColor(m_theme.darkMode ? "#2c303a" : "#d4d4d8"));

    m_smCatPane->setFixedWidth(m_theme.scaled(188));
    m_smVertDiv->setStyleSheet(QString("background: %1;").arg(m_theme.borderHex()));
    m_smTopBar->setStyleSheet(QString(
        "background: %1; border-bottom: 1px solid %2; "
        "border-top-left-radius: %3px; border-top-right-radius: %3px;")
        .arg(m_theme.darkMode ? "rgba(18,20,26,140)" : "rgba(244,244,246,160)", m_theme.borderHex()).arg(innerRad));
    m_smFooter->setStyleSheet(QString(
        "background: %1; border-top: 1px solid %2; "
        "border-bottom-left-radius: %3px; border-bottom-right-radius: %3px;")
        .arg(m_theme.darkMode ? "rgba(18,20,26,155)" : "rgba(244,244,246,170)", m_theme.borderHex()).arg(innerRad));

    if (m_smUserBtn) {
        m_smUserBtn->setStyleSheet(QString(
            "QFrame#MenuUserPill { background: transparent; border: 1px solid transparent; border-radius: 9px; }"
            "QFrame#MenuUserPill:hover { background: %1; border-color: %2; }")
            .arg(m_theme.hoverOverlay(), m_theme.borderHex()));
    }
    m_smUserLbl->setStyleSheet(QString("color: %1; font-size: %2px; font-weight: 600; background: transparent;")
        .arg(m_theme.textPrimary()).arg(m_theme.scaledFont(12)));
    if (m_smUserCaret) {
        m_smUserCaret->setStyleSheet(QString("color: %1; font-size: 11px; background: transparent;").arg(m_theme.textSecondary()));
    }
    refreshAccountBadge();

    m_startSearch->setStyleSheet(QString(
        "QLineEdit { background: %1; color: %2; border: 1px solid %3; border-radius: 7px; "
        "padding: 5px 11px; font-size: %4px; }"
        "QLineEdit:focus { border: 1px solid %5; }")
        .arg(m_theme.darkMode ? "rgba(12,13,17,210)" : "#ffffff",
             m_theme.textPrimary(), m_theme.borderHex())
        .arg(m_theme.scaledFont(12))
        .arg(m_theme.effectiveAccent()));

    QString iconBtnStyle = QString(
        "QPushButton { background: transparent; color: %1; border: 1px solid transparent; "
        "border-radius: 6px; font-size: 10px; font-weight: 700; }"
        "QPushButton:hover { background: %2; border-color: %3; color: %4; }")
        .arg(m_theme.textSecondary(), m_theme.hoverOverlay(), m_theme.borderHex(), m_theme.textPrimary());
    m_smSettingsQuick->setStyleSheet(iconBtnStyle);
    m_smSnipQuick->setStyleSheet(iconBtnStyle);
    m_smShotQuick->setStyleSheet(iconBtnStyle);

    m_startScroll->setStyleSheet(QString(
        "QScrollArea { background: transparent; border: none; }"
        "QScrollBar:vertical { width: 5px; background: transparent; }"
        "QScrollBar::handle:vertical { background: %1; border-radius: 2px; min-height: 24px; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }")
        .arg(m_theme.borderHex()));

    QString footActionStyle = QString(
        "QPushButton { background: transparent; color: %1; border: none; border-radius: 6px; "
        "padding: 6px 10px; font-size: %2px; font-weight: 500; }"
        "QPushButton:hover { background: %3; color: %4; }")
        .arg(m_theme.textSecondary()).arg(m_theme.scaledFont(11))
        .arg(m_theme.hoverOverlay(), m_theme.textPrimary());
    m_smHibernateBtn->setText(isStandaloneOS() ? "Sleep" : (m_theme.hibernateMode ? "Wake" : "Sleep"));
    m_smHibernateBtn->setStyleSheet(footActionStyle);
    m_smRestartBtn->setStyleSheet(footActionStyle);
    m_quitBtn->setStyleSheet(QString(
        "QPushButton { background: transparent; color: %1; border: none; border-radius: 6px; "
        "padding: 6px 10px; font-size: %2px; font-weight: 600; }"
        "QPushButton:hover { background: rgba(239,68,68,38); color: #fca5a5; }")
        .arg(m_theme.darkMode ? "#fca5a5" : "#dc2626").arg(m_theme.scaledFont(11)));

    updateLauncherFooterTabs();
    if (m_startMenuOpen) {
        rebuildKickoffCategories();
        rebuildKickoffGrid(m_startSearch ? m_startSearch->text() : "");
    }

    for (OSWindow* win : m_windows) {
        win->applyTheme(m_theme);
        if (win->isMaximized) win->setGeometry(desktopWorkArea());
    }

    syncGtkThemeEnvironment();
    refreshTaskbarStyles();
    if (save) scheduleSaveConfig();
}

AppSpec DesktopShell::findAppSpec(const QString& id) const {
    for (const auto& a : allStartMenuApps()) {
        if (a.id == id) return a;
    }
    return m_apps.first();
}

OSWindow* DesktopShell::spawnScriptWindow(const QString& title, int w, int h, QVBoxLayout*& outLayout,
                                          const QString& badge, const QString& badgeCol) {
    AppSpec spec{"script", title, badge, qMax(220, w), qMax(140, h), "T OS Apps", badgeCol};
    auto* win = new OSWindow(spec, m_theme, m_desktop);
    win->setCustomIconPath(resolveAppIconPath(spec.id));
    win->sharedBackdropProvider = [this]() -> const QPixmap* { return &m_blurredBackdrop; };
    win->workAreaProvider = [this]() { return desktopWorkArea(); };

    QRect work = desktopWorkArea();
    int maxW = qMax(300, work.width() - 32);
    int maxH = qMax(200, work.height() - 32);
    if (win->width() > maxW || win->height() > maxH) {
        win->resize(qMin(win->width(), maxW), qMin(win->height(), maxH));
    }

    int off = (m_cascade++ % 6) * 24;
    int x = qBound(16, 160 + off, qMax(16, work.width() - win->width() - 16));
    int y = qBound(16, 50 + off, qMax(16, work.height() - win->height() - 16));
    win->move(x, y);

    outLayout = new QVBoxLayout(win->contentWidget());
    outLayout->setContentsMargins(14, 14, 14, 14);
    outLayout->setSpacing(10);

    auto* tbBtn = new QPushButton(spec.name);
    tbBtn->setCursor(Qt::PointingHandCursor);
    connect(tbBtn, &QPushButton::clicked, this, [this, win]() {
        closeStartMenu();
        if (win->isMinimized) win->restore();
        else if (win == m_activeWin) win->minimize();
        else win->focusWindow();
    });
    m_taskbarAppsLayout->insertWidget(m_windows.size(), tbBtn);
    m_taskbarBtns.insert(win, tbBtn);

    win->onGeometryChanged = [this](OSWindow*) { scheduleEmbeddedX11Masks(false); };
    win->onVisibilityChanged = [this](OSWindow*, bool) { updateEmbeddedX11Masks(); };
    win->onFocus = [this](OSWindow* w) {
        m_activeWin = w;
        for (OSWindow* item : m_windows) item->setActiveStyle(item == w);
        if (m_taskbar) m_taskbar->raise();
        refreshTaskbarStyles();
        updateEmbeddedX11Masks();
        reclaimX11Focus(this);
    };
    win->onMinimize = [this](OSWindow* w) {
        if (m_activeWin == w) m_activeWin = nullptr;
        refreshTaskbarStyles();
        updateEmbeddedX11Masks();
    };
    win->onClose = [this](OSWindow* w) {
        m_windows.removeOne(w);
        if (auto* btn = m_taskbarBtns.take(w)) {
            m_taskbarAppsLayout->removeWidget(btn);
            btn->deleteLater();
        }
        if (m_activeWin == w) {
            m_activeWin = nullptr;
            for (int i = m_windows.size() - 1; i >= 0; --i) {
                if (!m_windows[i]->isMinimized) { m_activeWin = m_windows[i]; break; }
            }
        }
        w->hide();
        w->deleteLater();
        if (m_activeWin) {
            m_activeWin->setActiveStyle(true);
            if (auto* emb = m_x11Embeds.value(m_activeWin, nullptr)) {
                if (emb->isEmbedded()) emb->focusNativeWindow();
            }
        }
        refreshTaskbarStyles();
        updateEmbeddedX11Masks();
    };

    m_windows.push_back(win);
    win->focusWindow();
    win->animateOpen();
    if (m_taskbar) m_taskbar->raise();
    return win;
}

void DesktopShell::runScriptFile(const QString& filePath, const QString& badge, const QString& badgeCol) {
    auto outputLog = std::make_shared<QStringList>();
    auto openedWin = std::make_shared<QPointer<OSWindow>>();

    TLang::Hooks hooks;
    hooks.onPrint = [outputLog](const QString& msg) { outputLog->append(msg); };
    hooks.onOpenWindow = [this, openedWin, badge, badgeCol](const QString& title, int w, int h) -> QVBoxLayout* {
        QVBoxLayout* lay = nullptr;
        *openedWin = spawnScriptWindow(title, w, h, lay, badge, badgeCol);
        return lay;
    };
    hooks.onCloseWindow = [openedWin]() {
        if (*openedWin) (*openedWin)->closeWindow();
    };
    hooks.onLaunchApp = [this](const QString& appId) {
        launchApp(findAppSpec(appId));
    };
    hooks.onSetVolume = [](int v) { tos_set_volume(v); };
    hooks.onSetBrightness = [](int v) { tos_set_brightness(v); };

    auto vm = std::make_shared<TLang>(hooks, OSPath::sandboxRoot());
    vm->runFile(filePath);

    if (!*openedWin && !outputLog->isEmpty()) {
        QMessageBox::information(this, QFileInfo(filePath).fileName(), outputLog->join("\n"));
    }
}

void DesktopShell::launchTApp(const TAppManifest& m) {
    QString entryPath = QDir(m.installDir).filePath(m.entry);
    runScriptFile(entryPath, m.iconCode.isEmpty() ? m.name.left(3).toUpper() : m.iconCode,
                  m.iconColor.isEmpty() ? "#10b981" : m.iconColor);
}

void DesktopShell::launchApp(const AppSpec& spec, const QString& initialFile) {
    if (m_appOverrides.contains(spec.id)) {
        const AppOverrideConfig& ov = m_appOverrides.value(spec.id);
        if (!ov.startupCommand.trimmed().isEmpty()) {
            launchCustomCommandApp(spec, ov, initialFile);
            return;
        }
    }
    if (spec.id.startsWith("linux:")) {
        QString lid = spec.id.mid(6);
        for (const auto& m : m_linuxApps) {
            if (m.id == lid) { launchLinuxApp(m, initialFile); return; }
        }
        return;
    }
    if (spec.id.startsWith("termux:")) {
        QString tid = spec.id.mid(7);
        for (const auto& m : m_termuxApps) {
            if (m.id == tid) { launchTermuxApp(m, initialFile); return; }
        }
        return;
    }
    if (spec.id.startsWith("tapp:")) {
        QString tid = spec.id.mid(5);
        for (const auto& m : m_tapps) {
            if (m.id == tid) { launchTApp(m); return; }
        }
        return;
    }

    auto* win = new OSWindow(spec, m_theme, m_desktop);
    win->setCustomIconPath(resolveAppIconPath(spec.id));
    win->sharedBackdropProvider = [this]() -> const QPixmap* { return &m_blurredBackdrop; };
    win->workAreaProvider = [this]() { return desktopWorkArea(); };

    QRect work = desktopWorkArea();
    int maxW = qMax(360, work.width() - 32);
    int maxH = qMax(260, work.height() - 32);
    if (win->width() > maxW || win->height() > maxH) {
        win->resize(qMin(win->width(), maxW), qMin(win->height(), maxH));
    }

    int off = (m_cascade++ % 6) * 24;
    int x = qBound(16, 140 + off, qMax(16, work.width() - win->width() - 16));
    int y = qBound(16, 30 + off, qMax(16, work.height() - win->height() - 16));
    win->move(x, y);

    auto* contentLay = new QVBoxLayout(win->contentWidget());
    contentLay->setContentsMargins(0, 0, 0, 0);

    if (spec.id == "file_manager") {
        auto* fm = new FileManagerWidget(win, m_theme, initialFile,
            [this](const QString& kind) { return resolveAppIconPath(kind); });
        fm->onOpenMediaFile = [this](const QString& filePath) { launchApp(findAppSpec("media_viewer"), filePath); };
        fm->onOpenCodeFile = [this](const QString& filePath) { launchApp(findAppSpec("code_editor"), filePath); };
        fm->onRunScriptFile = [this](const QString& filePath) { runScriptFile(filePath); };
        fm->getOpenWithApps = [this]() { return allStartMenuApps(); };
        fm->onOpenWithApp = [this](const QString& appId, const QString& filePath) {
            launchApp(findAppSpec(appId), filePath);
        };
        fm->onOpenWithCustomCommand = [this](const QString& filePath) {
            openFileWithCustomCommand(filePath);
        };
        contentLay->addWidget(fm);
        win->onThemeChanged = [fm](const OSTheme& t) { fm->applyTheme(t); };
    } else if (spec.id == "terminal") {
        auto* term = new TerminalWidget(win, m_theme);
        term->onOpenScriptWindow = [this](const QString& title, int w, int h) -> QVBoxLayout* {
            QVBoxLayout* lay = nullptr;
            spawnScriptWindow(title, w, h, lay);
            return lay;
        };
        term->onLaunchApp = [this](const QString& appId) { launchApp(findAppSpec(appId)); };
        contentLay->addWidget(term);
        win->onThemeChanged = [term](const OSTheme& t) { term->applyTheme(t); };
    } else if (spec.id == "browser") {
        auto* br = new BrowserWidget(win, m_theme);
        QPointer<BrowserWidget> safeBr(br);
        br->onRequestScreenShare = [this](const QString& host, std::function<void(bool)> onDecision) {
            showShareRequestBanner(host, std::move(onDecision));
        };
        br->onScreenShareChanged = [this, safeBr](bool active, const QString& host) {
            if (active) {
                m_activeShareBrowser = safeBr;
                setScreenShareOverlayActive(true, host);
            } else if (!m_activeShareBrowser || m_activeShareBrowser == safeBr) {
                m_activeShareBrowser = nullptr;
                setScreenShareOverlayActive(false, "");
            }
        };
        br->onScreenShareFrame = [this](const QPixmap& frame) {
            if (m_shareNotif && m_shareNotif->isVisible() && m_shareNotifImg && !frame.isNull()) {
                m_shareNotifImg->setPixmap(frame.scaled(m_shareNotifImg->size(), Qt::KeepAspectRatio, Qt::FastTransformation));
            }
        };
        contentLay->addWidget(br);
        win->onThemeChanged = [br](const OSTheme& t) { br->applyTheme(t); };
    } else if (spec.id == "media_viewer") {
        auto* mv = new MediaViewerWidget(win, m_theme, initialFile);
        contentLay->addWidget(mv);
        win->onThemeChanged = [mv](const OSTheme& t) { mv->applyTheme(t); };
    } else if (spec.id == "screen_recorder") {
        ScreenRecorderWidget::Hooks hooks{
            [this]() { return m_theme; },
            [this]() { return m_recording; },
            [this]() -> qint64 { return m_recording ? m_recClock.elapsed() : 0; },
            [this]() { return activeDesktopDir(); },
            [this]() { return m_recSettings; },
            [this](const RecorderSettings& s) { m_recSettings = s; },
            [this]() { startScreenRecording(); },
            [this]() { stopScreenRecording(true); },
            [this](const QString& path) { openDesktopPath(path); }
        };
        auto* rec = new ScreenRecorderWidget(win, std::move(hooks));
        contentLay->addWidget(rec);
        win->onThemeChanged = [rec](const OSTheme& t) { rec->applyTheme(t); };
    } else if (spec.id == "code_editor") {
        auto* ed = new CodeEditorWidget(win, m_theme, initialFile);
        ed->onRunScriptFile = [this](const QString& filePath) {
            runScriptFile(filePath);
        };
        ed->onOpenHtmlFile = [this](const QString& filePath) {
            QString url = QUrl::fromLocalFile(filePath).toString();
            launchApp(findAppSpec("browser"));
            for (int i = m_windows.size() - 1; i >= 0; --i) {
                if (m_windows[i]->spec.id == "browser") {
                    for (QObject* child : m_windows[i]->contentWidget()->children()) {
                        if (auto* bw = dynamic_cast<BrowserWidget*>(child)) {
                            bw->openUrl(url);
                            break;
                        }
                    }
                    break;
                }
            }
        };
        contentLay->addWidget(ed);
        win->onThemeChanged = [ed](const OSTheme& t) { ed->applyTheme(t); };
    } else if (spec.id == "installer") {
        InstallerWidget::Hooks hooks{
            [this]() { return m_theme; },
            [this]() { return pluginsDir(); },
            [this]() { return m_tapps; },
            [this]() { return m_linuxApps; },
            [this]() { return pluginAppSpecs(); },
            [this](const QString& appId) {
                return appId.startsWith("linux:") ? m_pinnedLinuxApps.contains(appId) : m_pinnedTApps.contains(appId);
            },
            [this](const QString& appId, bool pinned) {
                auto& target = appId.startsWith("linux:") ? m_pinnedLinuxApps : m_pinnedTApps;
                if (pinned) target.insert(appId);
                else target.remove(appId);
                scheduleSaveConfig();
            },
            [this]() {
                loadInstalledApps();
                rebuildDesktopIcons();
                if (m_startMenuOpen) {
                    rebuildKickoffCategories();
                    rebuildKickoffGrid(m_startSearch ? m_startSearch->text() : "");
                }
            },
            [this](const QString& appId) { launchApp(findAppSpec(appId)); }
        };
        auto* inst = new InstallerWidget(win, std::move(hooks), initialFile);
        contentLay->addWidget(inst);
        win->onThemeChanged = [inst](const OSTheme& t) { inst->applyTheme(t); };
    } else if (spec.id == "cleaner") {
        auto pixmapBytes = [](const QPixmap& pm) -> qint64 {
            return pm.isNull() ? 0 : qint64(pm.width()) * pm.height() * (pm.depth() / 8);
        };
        CleanerWidget::Hooks hooks{
            [this, pixmapBytes]() -> qint64 {
                if (m_memCacheCleared) return 0;
                return pixmapBytes(m_blurredBackdrop) + (qint64(QPixmapCache::cacheLimit()) * 1024LL / 8);
            },
            [this, pixmapBytes]() -> qint64 {
                if (m_memCacheCleared) return 0;
                qint64 freed = pixmapBytes(m_blurredBackdrop) + (qint64(QPixmapCache::cacheLimit()) * 1024LL / 8);
                QPixmapCache::clear();
                m_blurredBackdrop = QPixmap();
                if (m_theme.glassEnabled && !m_theme.hibernateMode) rebuildBlurredBackdrop();
                m_memCacheCleared = true;
                return freed;
            }
        };
        auto* cleaner = new CleanerWidget(win, m_theme, std::move(hooks));
        contentLay->addWidget(cleaner);
        win->onThemeChanged = [cleaner](const OSTheme& t) { cleaner->applyTheme(t); };
    } else if (spec.id == "settings") {
        SettingsWidget::Hooks hooks{
            [this]() { return m_theme; },
            [this](const OSTheme& updated) { m_theme = updated; applyThemeAll(true); },
            [this]() { chooseWallpaper(); },
            [this]() {
                if (isStandaloneOS()) return;
                isFullScreen() ? showNormal() : showFullScreen();
                m_savedFullscreen = isFullScreen();
                scheduleSaveConfig();
            },
            [this](int w, int h) {
                if (w < 640 || h < 480) return;
                if (isStandaloneOS()) {
                    QString cmd = QString(
                        "OUT=$(xrandr --query 2>/dev/null | awk '/ connected primary/{print $1; found=1; exit} / connected/{if(!first) first=$1} END{if(!found && first) print first}'); "
                        "[ -n \"$OUT\" ] && xrandr --output \"$OUT\" --mode %1x%2 2>/dev/null")
                        .arg(w).arg(h);
                    QProcess::startDetached(resolveShellBinary(), {"-c", cmd});
                    m_savedWinW = w;
                    m_savedWinH = h;
                    m_savedFullscreen = true;
                    QTimer::singleShot(300, this, [this]() {
                        if (QScreen* sc = screen() ? screen() : QGuiApplication::primaryScreen()) {
                            setGeometry(sc->geometry());
                        }
                        raise();
                    });
                    scheduleSaveConfig();
                    return;
                }
                showNormal();
                m_savedFullscreen = false;
                m_savedWinW = w;
                m_savedWinH = h;
                resize(w, h);
                scheduleSaveConfig();
            },
            [this]() { triggerHibernate(); },
            [this]() {
                m_theme = OSTheme{};
                m_theme.glassEnabled = false;
                m_wallpaperRaw = QPixmap();
                m_iconThemeName.clear();
                m_gtkThemeName.clear();
                applyIconPack("", false);
                QString defWp = resolveDefaultWallpaper();
                if (!defWp.isEmpty() && m_wallpaperRaw.load(defWp)) {
                    m_theme.backdropPreset = "image";
                    m_theme.wallpaperPath = defWp;
                }
                m_hiddenApps = {
                    "code_editor", "cleaner", "installer",
                    "media_viewer", "screen_recorder", "task_manager"
                };
                m_iconGridPos.clear();
                m_iconGridPos["file_manager"] = QPoint(0, 0);
                m_iconGridPos["settings"]     = QPoint(0, 1);
                m_iconGridPos["terminal"]     = QPoint(0, 2);
                m_iconGridPos["browser"]      = QPoint(0, 3);
                m_watchedDesktopDir.clear();
                applyThemeAll(true);
            },
            [this]() { return capturePerfSnapshot(); },
            [this]() { return m_accounts; },
            [this](const AccountStore& updated) {
                m_accounts = updated;
                m_accounts.save();
                refreshAccountBadge();
            },
            [this](const QString& username) { switchAccountTo(username); },
            [this]() { showLoginScreen(m_accounts.activeAccount().username); }
        };
        auto* set = new SettingsWidget(win, std::move(hooks));
        if (!initialFile.isEmpty()) set->openTabByName(initialFile);
        contentLay->addWidget(set);
        win->onThemeChanged = [set](const OSTheme& t) { set->applyTheme(t); };
    } else if (spec.id == "task_manager") {
        auto* tm = new TaskManagerWidget(win, m_theme);
        tm->getTrackedPids = [this]() {
            QSet<int> pids;
            for (auto* embed : m_x11Embeds) {
                if (embed && embed->attachedPid() > 1) pids.insert(static_cast<int>(embed->attachedPid()));
            }
            if (m_recProc && m_recProc->processId() > 1) pids.insert(static_cast<int>(m_recProc->processId()));
            return pids;
        };
        contentLay->addWidget(tm);
        win->onThemeChanged = [tm](const OSTheme& t) { tm->applyTheme(t); };
    } else if (spec.id.startsWith("plugin:")) {
        QString pid = spec.id.mid(7);
        for (int i = 0; i < m_pluginCount; ++i) {
            if (QString::fromUtf8(m_plugins[i].meta.id) == pid && m_plugins[i].create_widget) {
                auto* w = static_cast<QWidget*>(m_plugins[i].create_widget(win->contentWidget()));
                if (w) contentLay->addWidget(w);
                break;
            }
        }
    }

    auto* tbBtn = new QPushButton(spec.name);
    tbBtn->setCursor(Qt::PointingHandCursor);
    connect(tbBtn, &QPushButton::clicked, this, [this, win]() {
        closeStartMenu();
        if (win->isMinimized) win->restore();
        else if (win == m_activeWin) win->minimize();
        else win->focusWindow();
    });
    m_taskbarAppsLayout->insertWidget(m_windows.size(), tbBtn);
    m_taskbarBtns.insert(win, tbBtn);

    win->onGeometryChanged = [this](OSWindow*) { scheduleEmbeddedX11Masks(false); };
    win->onVisibilityChanged = [this](OSWindow*, bool) { updateEmbeddedX11Masks(); };
    win->onFocus = [this](OSWindow* w) {
        m_activeWin = w;
        for (OSWindow* item : m_windows) item->setActiveStyle(item == w);
        if (m_taskbar) m_taskbar->raise();
        refreshTaskbarStyles();
        updateEmbeddedX11Masks();
        reclaimX11Focus(this);
    };
    win->onMinimize = [this](OSWindow* w) {
        if (m_activeWin == w) m_activeWin = nullptr;
        refreshTaskbarStyles();
        updateEmbeddedX11Masks();
    };
    win->onClose = [this](OSWindow* w) {
        m_windows.removeOne(w);
        if (auto* btn = m_taskbarBtns.take(w)) {
            m_taskbarAppsLayout->removeWidget(btn);
            btn->deleteLater();
        }
        if (m_activeWin == w) {
            m_activeWin = nullptr;
            for (int i = m_windows.size() - 1; i >= 0; --i) {
                if (!m_windows[i]->isMinimized) { m_activeWin = m_windows[i]; break; }
            }
        }
        const bool wasBrowser = (w->spec.id == "browser");
        w->hide();
        w->deleteLater();
        if (m_activeWin) {
            m_activeWin->setActiveStyle(true);
            if (auto* emb = m_x11Embeds.value(m_activeWin, nullptr)) {
                if (emb->isEmbedded()) emb->focusNativeWindow();
            }
        }
        refreshTaskbarStyles();
        positionTaskbar();
        if (m_taskbar) m_taskbar->update();
        if (m_desktop) m_desktop->update();
        updateEmbeddedX11Masks();
        if (wasBrowser) {
            for (int delayMs : {35, 140}) {
                QTimer::singleShot(delayMs, this, [this]() {
                    refreshTaskbarStyles();
                    positionTaskbar();
                    if (m_taskbar) {
                        m_taskbar->raise();
                        m_taskbar->repaint();
                    }
                    if (m_desktop) m_desktop->update();
                });
            }
        }
    };

    m_windows.push_back(win);
    win->focusWindow();
    win->animateOpen();
    if (m_taskbar) {
        m_taskbar->raise();
        m_taskbar->update();
    }
}

void DesktopShell::refreshTaskbarStyles() {
    for (OSWindow* w : m_windows) {
        QPushButton* btn = m_taskbarBtns.value(w, nullptr);
        if (!btn) continue;

        bool active = (w == m_activeWin) && !w->isMinimized;
        bool minimized = w->isMinimized;

        QString bg = active
            ? (m_theme.darkMode ? "rgba(255, 255, 255, 22)" : "rgba(24, 24, 27, 16)")
            : "transparent";
        QString fg = minimized ? m_theme.textSecondary() : m_theme.textPrimary();
        QString bottomBorder = active ? m_theme.effectiveAccent() : "transparent";

        int tbIco = m_theme.scaled(18);
        QString resolvedIco = resolveAppIconPath(w->spec.id);
        w->setCustomIconPath(resolvedIco);
        if (!resolvedIco.isEmpty()) {
            btn->setIcon(QIcon(resolvedIco));
        } else {
            auto badge = appBadgeStyle(w->spec.id);
            QString bTxt = w->spec.icon.isEmpty() ? badge.first : w->spec.icon;
            QString bCol = w->spec.badgeColor.isEmpty() ? badge.second : w->spec.badgeColor;
            btn->setIcon(QIcon(OSIcons::pixmap(w->spec.id, tbIco, m_theme.darkMode, QColor(m_theme.effectiveAccent()), bTxt, bCol)));
        }
        btn->setIconSize(QSize(tbIco, tbIco));
        btn->setStyleSheet(QString(
            "QPushButton { background: %1; color: %2; border: none; border-bottom: 2px solid %3; "
            "border-radius: 7px; padding: %4px %5px; font-size: %6px; font-weight: %7; }"
            "QPushButton:hover { background: %8; }")
            .arg(bg, fg, bottomBorder)
            .arg(m_theme.scaled(5)).arg(m_theme.scaled(10)).arg(m_theme.scaledFont(11))
            .arg(active ? "600" : "normal").arg(m_theme.hoverOverlay()));
    }
}

void DesktopShell::chooseWallpaper() {
    QString file = pickOpenFile(m_theme, "Choose Wallpaper", OSPath::activeHome(m_theme.sandboxMode),
                                "Images (*.png *.jpg *.jpeg *.webp *.bmp)");
    if (!file.isEmpty() && m_wallpaperRaw.load(file)) {
        m_theme.wallpaperPath = file;
        m_theme.backdropPreset = "image";
        applyThemeAll(true);
    }
}

void DesktopShell::updateClock() {
    QString next = m_theme.formattedClock();
    if (next != m_lastClockText) {
        m_lastClockText = next;
        m_clockLabel->setText(next);
    }
}

void DesktopShell::updateBattery() {
    if (!m_batteryLabel) return;
    TosSysStats st{};
    QString diskRoot = m_theme.sandboxMode ? OSPath::sandboxRoot() : QString("/");
    tos_get_sys_stats(&st, diskRoot.toUtf8().constData());
    if (st.battery_percent < 0) {
        m_batteryLabel->hide();
        return;
    }
    QString text = st.battery_charging
        ? QString("CHG %1%").arg(st.battery_percent)
        : QString("BAT %1%").arg(st.battery_percent);
    QString col = st.battery_charging
        ? "#10b981"
        : (st.battery_percent <= 15 ? "#ef4444" : m_theme.textPrimary());
    m_batteryLabel->setText(text);
    m_batteryLabel->setStyleSheet(QString(
        "color: %1; font-size: %2px; font-weight: 600; padding: 0 6px; background: transparent;")
        .arg(col).arg(m_theme.scaledFont(11)));
    m_batteryLabel->show();
}
