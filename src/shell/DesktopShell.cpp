#include "Desktop.hpp"
#include "Cleaner.hpp"
#include "CodeEditor.hpp"
#include "FileManager.hpp"
#include "MediaViewer.hpp"
#include "TLang.hpp"
#include "TaskManager.hpp"
#include "Terminal.hpp"
#include <QApplication>
#include <QClipboard>
#include <QColor>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QGraphicsBlurEffect>
#include <QGraphicsPixmapItem>
#include <QGraphicsScene>
#include <QGuiApplication>
#include <QIcon>
#include <QLinearGradient>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPalette>
#include <QPixmapCache>
#include <QPlainTextEdit>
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
            connect(sc, &QScreen::geometryChanged, this, [this](const QRect& g) { setGeometry(g); });
        }
    }

    m_theme.glassEnabled = false;
    m_defaultFontFamily = qApp->font().family();
    m_defaultIconThemeName = QIcon::themeName();
    initIconThemeSearchPaths();

    QString logo = resolveDefaultLogo();
    setWindowIcon(!logo.isEmpty() ? QIcon(logo) : QIcon(OSIcons::tosLogoPixmap(64, true)));

    qApp->installEventFilter(new DialogDragFilter(this));
    auto* focusFilter = new X11FocusReclaimFilter(this);
    focusFilter->onWidgetClicked = [this](QWidget* clicked) {
        if (!clicked) return;
        if (auto* ow = dynamic_cast<OSWindow*>(clicked->window())) {
            if (m_windows.contains(ow)) {
                if (m_startMenuOpen) closeStartMenu();
                if (m_controlPopupOpen) { m_controlPopupOpen = false; m_controlPopup->hide(); }
                if (ow != m_activeWin) ow->focusWindow();
            }
        }
    };
    focusFilter->onGlobalKey = [this](QKeyEvent* e) -> bool {
        if (!isStandaloneOS() || !e) return false;
        if (QApplication::activeModalWidget()) return false;
        auto mod = e->modifiers();
        bool ctrl = mod & Qt::ControlModifier;
        bool shift = mod & Qt::ShiftModifier;
        if (ctrl && e->key() == Qt::Key_Space) { toggleStartMenu(); return true; }
        if (ctrl && shift && e->key() == Qt::Key_S) { takeDesktopScreenshot(); return true; }
        if (ctrl && shift && e->key() == Qt::Key_A) { startRegionScreenshot(); return true; }
        if (ctrl && shift && e->key() == Qt::Key_R) { toggleScreenRecording(); return true; }
        if (e->key() == Qt::Key_Escape) {
            if (m_startMenuOpen) { closeStartMenu(); return true; }
            if (m_controlPopupOpen) { m_controlPopupOpen = false; m_controlPopup->hide(); return true; }
        }
        return false;
    };
    focusFilter->onReclaim = [this](QWidget* targetWin) {
        if (!m_x11Embeds.isEmpty() || isStandaloneOS()) reclaimX11Focus(targetWin);
    };
    qApp->installEventFilter(focusFilter);

    QRect avail = QGuiApplication::primaryScreen()
        ? QGuiApplication::primaryScreen()->availableGeometry()
        : QRect(0, 0, 1280, 720);
    int sw = qMin(1480, avail.width());
    int sh = qMin(820, avail.height());
    resize(sw, sh);
    move(avail.x() + (avail.width() - sw) / 2, avail.y() + (avail.height() - sh) / 2);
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
    connect(m_blurDebounce, &QTimer::timeout, this, &DesktopShell::rebuildBlurredBackdrop);

    m_saveDebounce = new QTimer(this);
    m_saveDebounce->setSingleShot(true);
    m_saveDebounce->setInterval(400);
    connect(m_saveDebounce, &QTimer::timeout, this, &DesktopShell::saveConfigNow);

    m_desktopWatcher = new QFileSystemWatcher(this);
    connect(m_desktopWatcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString&) {
        rebuildDesktopIcons();
    });

    m_appsRescanTimer = new QTimer(this);
    m_appsRescanTimer->setSingleShot(true);
    m_appsRescanTimer->setInterval(450);
    connect(m_appsRescanTimer, &QTimer::timeout, this, [this]() {
        rescanSystemAppsIfChanged(true);
    });
    m_appsWatcher = new QFileSystemWatcher(this);
    connect(m_appsWatcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString&) {
        if (m_appsRescanTimer) m_appsRescanTimer->start();
    });
    syncAppsDirectoryWatcher();

    m_accounts.load();
    initUapiChannel();
    loadInstalledApps();
    setupTosFetchBranding();
    tos_ensure_virtual_os_files(OSPath::sandboxRoot().toUtf8().constData());
    seedDefaultThemePacks();
    buildUI();
#ifdef CPPOS_HAS_WEBENGINE
    if (!isStandaloneOS()) {
        m_webEngineKeepAlive = new QWebEngineView(m_desktop);
        m_webEngineKeepAlive->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        m_webEngineKeepAlive->setFocusPolicy(Qt::NoFocus);
        m_webEngineKeepAlive->setGeometry(-10, -10, 1, 1);
        m_webEngineKeepAlive->lower();
        m_webEngineKeepAlive->show();
    }
#endif
    loadConfig();

    if (!isStandaloneOS() && m_savedWinW >= 640 && m_savedWinH >= 480) {
        int rw = qMin(m_savedWinW, avail.width());
        int rh = qMin(m_savedWinH, avail.height());
        resize(rw, rh);
        move(avail.x() + (avail.width() - rw) / 2, avail.y() + (avail.height() - rh) / 2);
    }

    applyThemeAll(false);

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

    if (m_accounts.requireLoginOnBoot && !isStandaloneOS() && m_loginOverlay) {
        m_loginOverlay->present(m_accounts, m_theme, "", false);
    }

    if (isStandaloneOS()) {
        X11AppContainer::ensureX11EventMonitor();
        Window deskId = static_cast<Window>(winId());
        X11AppContainer::desktopWindowId() = deskId;
        X11AppContainer::setEwmhWindowType(deskId, "_NET_WM_WINDOW_TYPE_DESKTOP");
        if (m_taskbar) {
            Window dockId = static_cast<Window>(m_taskbar->winId());
            X11AppContainer::dockWindowId() = dockId;
            X11AppContainer::setEwmhWindowType(dockId, "_NET_WM_WINDOW_TYPE_DOCK");
        }
    } else if (m_savedFullscreen) {
        QTimer::singleShot(0, this, [this]() { showFullScreen(); });
    }

    m_bootScreen = new BootScreen(isStandaloneOS() ? nullptr : static_cast<QWidget*>(this));
    if (isStandaloneOS()) {
        QRect sr = QGuiApplication::primaryScreen() ? QGuiApplication::primaryScreen()->geometry() : rect();
        m_bootScreen->setGeometry(sr);
        X11AppContainer::topOverlayWindows().insert(static_cast<Window>(m_bootScreen->winId()));
    } else {
        m_bootScreen->setGeometry(rect());
    }
    m_bootScreen->onFinished = [this]() {
        if (isStandaloneOS() && m_bootScreen) {
            X11AppContainer::topOverlayWindows().remove(static_cast<Window>(m_bootScreen->winId()));
        }
        if (isStandaloneOS() && !isVisible()) {
            if (QScreen* sc = screen() ? screen() : QGuiApplication::primaryScreen()) setGeometry(sc->geometry());
            show();
        }
        if (m_loginOverlay && m_loginOverlay->isVisible()) m_loginOverlay->focusInput();
        positionTaskbar();
        if (m_taskbar) {
            if (isStandaloneOS()) m_taskbar->show();
            m_taskbar->update();
        }
        syncStandaloneWindowLayers();
        if (isStandaloneOS()) reclaimX11Focus(this);
        updateEmbeddedX11Masks(true);
        startX11WindowCatcher();
        runAutostartApps();
    };
    m_bootScreen->start();

    if (isStandaloneOS()) {
        syncStandaloneWindowLayers();
        // Map desktop & taskbar behind the already-visible BootScreen so the desktop
        // never flashes before boot, and is already painted when BootScreen finishes.
        QTimer::singleShot(120, this, [this]() {
            if (QScreen* sc = screen() ? screen() : QGuiApplication::primaryScreen()) setGeometry(sc->geometry());
            show();
            positionTaskbar();
            if (m_taskbar) {
                m_taskbar->show();
                m_taskbar->update();
            }
            syncStandaloneWindowLayers();
        });
    }
}

DesktopShell::~DesktopShell() {
    if (m_uapiTimer) m_uapiTimer->stop();
    tos_ipc_close(&m_uapiIpc, 1);
    stopScreenRecording(false);
    saveConfigNow();
    if (isStandaloneOS()) {
        const QVector<OSWindow*> wins = m_windows;
        m_windows.clear();
        for (OSWindow* w : wins) {
            if (!w) continue;
            if (auto* emb = m_x11Embeds.take(w)) emb->stopAttached(true);
            w->hide();
            delete w;
        }
        for (QWidget* w : QList<QWidget*>{m_taskbar, m_startMenu, m_controlPopup, m_perfHud,
                                          m_shotToast, m_sharePrompt, m_shareNotif, m_shareBar,
                                          m_loginOverlay, m_snipOverlay, m_shotFlash}) {
            if (w && !w->parentWidget()) {
                w->hide();
                delete w;
            }
        }
    }
    tos_unload_plugins(m_plugins, m_pluginCount);
}

void DesktopShell::closeEvent(QCloseEvent* e) {
    QMainWindow::closeEvent(e);
    if (isStandaloneOS()) qApp->quit();
}

void DesktopShell::showEvent(QShowEvent* e) {
    QMainWindow::showEvent(e);
    if (m_desktop && m_wallpaperLabel) {
        m_wallpaperLabel->setGeometry(m_desktop->rect());
        rebuildBackdrops(false);
    }
    positionTaskbar();
    if (m_taskbar) m_taskbar->update();
}

void DesktopShell::keyPressEvent(QKeyEvent* e) {
    auto mod = e->modifiers();
    bool ctrl = mod & Qt::ControlModifier;
    bool shift = mod & Qt::ShiftModifier;

    if (e->key() == Qt::Key_F11) {
        if (!isStandaloneOS()) {
            isFullScreen() ? showNormal() : showFullScreen();
            m_savedFullscreen = isFullScreen();
            scheduleSaveConfig();
        }
        return;
    }
    if (ctrl && e->key() == Qt::Key_Space) { toggleStartMenu(); return; }
    if (ctrl && shift && e->key() == Qt::Key_S) { takeDesktopScreenshot(); return; }
    if (ctrl && shift && e->key() == Qt::Key_A) { startRegionScreenshot(); return; }
    if (ctrl && shift && e->key() == Qt::Key_R) { toggleScreenRecording(); return; }

    if (ctrl && m_activeWin && !m_activeWin->isMinimized) {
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
        if (ctrl && e->key() == Qt::Key_A) { selectAllDesktopIcons(); return; }
        if (ctrl && e->key() == Qt::Key_C && !m_selectedKeys.isEmpty()) { copySelectedDesktopFiles(false); return; }
        if (ctrl && e->key() == Qt::Key_X && !m_selectedKeys.isEmpty()) { copySelectedDesktopFiles(true); return; }
        if (e->key() == Qt::Key_Delete && !m_selectedKeys.isEmpty()) { deleteSelectedDesktopFiles(); return; }
        if (ctrl && e->key() == Qt::Key_V && OSClipboard::hasFiles()) { pasteToDesktop(); return; }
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
    int w = qMax(1, m_desktop->width());
    int dh = qMax(h, m_desktop->height());
    m_taskbar->setGeometry(0, dh - h, w, h);
    if (isStandaloneOS() && !m_taskbar->isVisible()) {
        m_taskbar->show();
    }
    m_taskbar->raise();
    if (m_perfHud && m_perfHud->isVisible()) {
        m_perfHud->adjustSize();
        m_perfHud->move(w - m_perfHud->width() - 12, 12);
        m_perfHud->raise();
    }
    if (m_startMenu && m_startMenuOpen) m_startMenu->raise();
    if (m_controlPopup && m_controlPopupOpen) m_controlPopup->raise();
    if (isStandaloneOS()) syncStandaloneWindowLayers(m_activeWin);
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

bool DesktopShell::hasVisibleSettingsWindow() const {
    for (OSWindow* w : m_windows) {
        if (w && w->spec.id == "settings" && !w->isMinimized && w->isVisible()) return true;
    }
    return false;
}

void DesktopShell::updatePerfHud() {
    if (!m_perfHud) return;
    const bool needPacing = m_theme.showPerfHud || hasVisibleSettingsWindow();
    if (m_desktop) m_desktop->setPacingEnabled(needPacing);
    if (!m_theme.showPerfHud) {
        if (m_perfHud->isVisible()) m_perfHud->hide();
        if (m_hudTimer && m_hudTimer->isActive()) m_hudTimer->stop();
        return;
    }
    if (m_hudTimer && !m_hudTimer->isActive()) m_hudTimer->start(600);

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
    m_perfHud->setText(QString("%1 FPS | %2x%3 | %4 MB")
        .arg(qRound(s.fps)).arg(s.winW).arg(s.winH).arg(qRound(rssMb)));
    m_perfHud->adjustSize();
    m_perfHud->move(m_desktop->width() - m_perfHud->width() - 12, 12);
    if (!m_perfHud->isVisible()) m_perfHud->show();
    m_perfHud->raise();
}

void DesktopShell::slideWidget(QWidget* w, const QPoint& from, const QPoint& to, int ms,
                               QEasingCurve::Type curve, QPointer<QAbstractAnimation>& slot,
                               std::function<void()> onDone) {
    if (!w) return;
    if (slot) { slot->stop(); slot->deleteLater(); slot = nullptr; }
    if (ms <= 0) {
        w->move(to);
        if (onDone) onDone();
        updateEmbeddedX11Masks(false);
        return;
    }
    w->move(from);
    auto* anim = new QPropertyAnimation(w, "pos", this);
    anim->setDuration(ms);
    anim->setStartValue(from);
    anim->setEndValue(to);
    anim->setEasingCurve(curve);
    connect(anim, &QPropertyAnimation::valueChanged, this, [this]() { scheduleEmbeddedX11Masks(false); });
    connect(anim, &QPropertyAnimation::finished, this, [this, onDone]() {
        if (onDone) onDone();
        updateEmbeddedX11Masks(false);
    });
    slot = anim;
    anim->start(QAbstractAnimation::DeleteWhenStopped);
}

void DesktopShell::placeWindow(OSWindow* win, int baseX, int baseY, int minW, int minH) {
    QRect work = desktopWorkArea();
    int maxW = qMax(minW, work.width() - 32);
    int maxH = qMax(minH, work.height() - 32);
    if (win->width() > maxW || win->height() > maxH) {
        win->resize(qMin(win->width(), maxW), qMin(win->height(), maxH));
    }
    int off = (m_cascade++ % 6) * 24;
    int x = qBound(16, baseX + off, qMax(16, work.width() - win->width() - 16));
    int y = qBound(16, baseY + off, qMax(16, work.height() - win->height() - 16));
    win->move(x, y);
}

void DesktopShell::wireWindow(OSWindow* win, X11AppContainer* embed, std::function<void()> onLaunchSettled) {
    auto* btn = new QPushButton(win->spec.name);
    btn->setCursor(Qt::PointingHandCursor);
    connect(btn, &QPushButton::clicked, this, [this, win]() {
        closeStartMenu();
        if (win->isMinimized) win->restore();
        else if (win == m_activeWin) win->minimize();
        else win->focusWindow();
    });
    m_taskbarAppsLayout->insertWidget(m_windows.size(), btn);
    m_taskbarBtns.insert(win, btn);

    if (embed) {
        win->onBeforeClose = [this, win, embed, onLaunchSettled]() {
            if (onLaunchSettled) onLaunchSettled();
            Window xid = embed->embeddedWindowId();
            if (xid != 0) m_knownX11Windows.remove(xid);
            embed->stopAttached(!isPidSharedByOtherEmbed(win, embed->attachedPid()));
        };
    }

    if (isStandaloneOS()) {
        X11AppContainer::appFrameWindows().insert(static_cast<Window>(win->winId()));
    }

    win->onGeometryChanged = [this, embed](OSWindow*) {
        if (embed) {
            embed->syncPosition();
            if (!isStandaloneOS()) updateEmbeddedX11Masks(false);
        } else if (!isStandaloneOS()) {
            scheduleEmbeddedX11Masks(false);
        }
    };
    win->onVisibilityChanged = [this, embed](OSWindow*, bool) {
        if (embed) m_x11LastVisible.remove(embed);
        if (!isStandaloneOS()) updateEmbeddedX11Masks();
        else syncStandaloneWindowLayers(m_activeWin);
        updatePerfHud();
    };
    win->onFocus = [this, embed](OSWindow* w) {
        m_activeWin = w;
        if (m_windows.removeOne(w)) m_windows.push_back(w);
        if (m_startMenuOpen) closeStartMenu();
        if (m_controlPopupOpen) { m_controlPopupOpen = false; m_controlPopup->hide(); }
        for (OSWindow* item : m_windows) item->setActiveStyle(item == w);
        if (isStandaloneOS()) {
            for (auto it = m_x11Embeds.begin(); it != m_x11Embeds.end(); ++it) {
                if (it.value()) it.value()->setClickToFocusArmed(it.key() != w);
            }
            syncStandaloneWindowLayers(w);
        } else {
            if (m_taskbar) m_taskbar->raise();
            updateEmbeddedX11Masks();
        }
        refreshTaskbarStyles();
        if (embed) {
            if (embed->isEmbedded()) embed->focusNativeWindow();
        } else {
            reclaimX11Focus(isStandaloneOS() ? static_cast<QWidget*>(w) : static_cast<QWidget*>(this));
        }
    };
    win->onMinimize = [this, embed](OSWindow* w) {
        if (m_activeWin == w) m_activeWin = nullptr;
        if (isStandaloneOS() && embed) embed->setClickToFocusArmed(false);
        refreshTaskbarStyles();
        if (isStandaloneOS()) syncStandaloneWindowLayers();
        else updateEmbeddedX11Masks();
        updatePerfHud();
        if (embed || isStandaloneOS()) reclaimX11Focus(this);
    };
    win->onClose = [this, embed, onLaunchSettled](OSWindow* w) {
        if (isStandaloneOS()) {
            Window fid = static_cast<Window>(w->winId());
            X11AppContainer::appFrameWindows().remove(fid);
            if (X11AppContainer::fullscreenAppWindowId() == fid) {
                X11AppContainer::fullscreenAppWindowId() = 0;
            }
        }
        if (embed) {
            if (onLaunchSettled) onLaunchSettled();
            Window xid = embed->embeddedWindowId();
            if (xid != 0) m_knownX11Windows.remove(xid);
            bool killProc = !isPidSharedByOtherEmbed(w, embed->attachedPid());
            m_x11Embeds.remove(w);
            m_x11LastClip.remove(embed);
            m_x11LastVisible.remove(embed);
            embed->stopAttached(killProc);
        }

        m_windows.removeOne(w);
        m_taskbarStyleState.remove(w);
        if (auto* tb = m_taskbarBtns.take(w)) {
            m_taskbarAppsLayout->removeWidget(tb);
            tb->deleteLater();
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
        if (wasBrowser && !isStandaloneOS()) {
            QTimer::singleShot(60, this, [this]() {
                if (m_desktop) m_desktop->update();
                if (m_taskbar) m_taskbar->update();
            });
        }

        if (m_activeWin) {
            m_activeWin->setActiveStyle(true);
            if (isStandaloneOS()) {
                for (auto it = m_x11Embeds.begin(); it != m_x11Embeds.end(); ++it) {
                    if (it.value()) it.value()->setClickToFocusArmed(it.key() != m_activeWin);
                }
                syncStandaloneWindowLayers(m_activeWin);
            }
            if (auto* emb = m_x11Embeds.value(m_activeWin, nullptr)) {
                if (emb->isEmbedded()) emb->focusNativeWindow();
            } else {
                reclaimX11Focus(isStandaloneOS() ? static_cast<QWidget*>(m_activeWin) : static_cast<QWidget*>(this));
            }
        } else {
            if (isStandaloneOS()) syncStandaloneWindowLayers();
            reclaimX11Focus(this);
        }
        refreshTaskbarStyles();
        positionTaskbar();
        if (m_taskbar) m_taskbar->update();
        if (m_desktop) m_desktop->update();
        if (!isStandaloneOS()) updateEmbeddedX11Masks();
        updatePerfHud();
    };

    m_windows.push_back(win);
    win->focusWindow();
    win->animateOpen();
    if (win->spec.id == "settings") updatePerfHud();
    if (m_taskbar) {
        m_taskbar->raise();
        m_taskbar->update();
    }
    if (isStandaloneOS()) syncStandaloneWindowLayers(win);
    else if (embed) updateEmbeddedX11Masks();
}

bool DesktopShell::isStandaloneOS() {
    return qEnvironmentVariableIntValue("TOS_STANDALONE") == 1;
}

QWidget* DesktopShell::windowHostParent() const {
    return isStandaloneOS() ? nullptr : static_cast<QWidget*>(m_desktop);
}

void DesktopShell::configureStandaloneOverlay(QWidget* w, bool isTopOverlay, bool noFocus) {
    if (!w || !isStandaloneOS()) return;
    Qt::WindowFlags fl = Qt::Window | Qt::FramelessWindowHint;
    if (noFocus) fl |= Qt::WindowDoesNotAcceptFocus;
    w->setWindowFlags(fl);
    if (noFocus) w->setAttribute(Qt::WA_ShowWithoutActivating, true);
    Window xid = static_cast<Window>(w->winId());
    if (xid != 0) {
        if (isTopOverlay) X11AppContainer::topOverlayWindows().insert(xid);
        else X11AppContainer::popupLayerWindows().insert(xid);
    }
}

void DesktopShell::syncStandaloneWindowLayers(OSWindow* focusWin) {
    if (!isStandaloneOS()) return;
    QGuiApplication::sync();
    Window focusId = (focusWin && focusWin->isVisible() && !focusWin->isMinimized)
        ? static_cast<Window>(focusWin->winId())
        : 0;
    X11AppContainer::restackStandaloneLayers(focusId);
}

void DesktopShell::syncAppsDirectoryWatcher() {
    if (!m_appsWatcher) return;
    QStringList dirs;
    QString prefix = qEnvironmentVariable("PREFIX");
    if (prefix.isEmpty() && qEnvironmentVariableIsSet("TERMUX_VERSION")) {
        prefix = "/data/data/com.termux/files/usr";
    }
    if (!prefix.isEmpty()) {
        dirs << QDir(prefix).filePath("share/applications");
    } else {
        dirs << "/usr/share/applications"
             << "/usr/local/share/applications"
             << QDir::home().filePath(".local/share/applications");
    }
    qint64 stamp = 0;
    for (const QString& d : dirs) {
        QFileInfo fi(d);
        if (fi.exists() && fi.isDir()) {
            if (!m_appsWatcher->directories().contains(d)) m_appsWatcher->addPath(d);
            stamp ^= fi.lastModified().toMSecsSinceEpoch();
        }
    }
    m_lastAppsDirStamp = stamp;
}

void DesktopShell::rescanSystemAppsIfChanged(bool force) {
    QStringList dirs;
    QString prefix = qEnvironmentVariable("PREFIX");
    if (prefix.isEmpty() && qEnvironmentVariableIsSet("TERMUX_VERSION")) {
        prefix = "/data/data/com.termux/files/usr";
    }
    if (!prefix.isEmpty()) {
        dirs << QDir(prefix).filePath("share/applications");
    } else {
        dirs << "/usr/share/applications"
             << "/usr/local/share/applications"
             << QDir::home().filePath(".local/share/applications");
    }
    qint64 stamp = 0;
    for (const QString& d : dirs) {
        QFileInfo fi(d);
        if (fi.exists() && fi.isDir()) {
            if (m_appsWatcher && !m_appsWatcher->directories().contains(d)) m_appsWatcher->addPath(d);
            stamp ^= fi.lastModified().toMSecsSinceEpoch();
            stamp ^= static_cast<qint64>(QDir(d).entryList(QStringList{"*.desktop"}, QDir::Files).size()) * 1315423911LL;
        }
    }
    if (!force && stamp == m_lastAppsDirStamp) return;
    m_lastAppsDirStamp = stamp;
    scanTermuxApps();
    if (m_startMenuOpen) {
        rebuildKickoffCategories();
        rebuildKickoffGrid(m_startSearch ? m_startSearch->text() : "");
    }
}

void DesktopShell::shutdownTOS() {
    saveConfigNow();
    if (isStandaloneOS()) {
        if (!QProcess::startDetached("systemctl", {"poweroff"})) QProcess::startDetached("poweroff", {});
        return;
    }
    close();
}

void DesktopShell::restartTOS() {
    saveConfigNow();
    if (isStandaloneOS()) {
        if (!QProcess::startDetached("systemctl", {"reboot"})) QProcess::startDetached("reboot", {});
        return;
    }
    QProcess::startDetached(QCoreApplication::applicationFilePath(), QCoreApplication::arguments().mid(1));
    qApp->quit();
}

void DesktopShell::suspendOrHibernate() {
    if (isStandaloneOS()) {
        closeStartMenu();
        saveConfigNow();
        if (!QProcess::startDetached("systemctl", {"suspend"})) QProcess::startDetached("loginctl", {"suspend"});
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
            if (auto* emb = m_x11Embeds.take(w)) {
                m_x11LastClip.remove(emb);
                m_x11LastVisible.remove(emb);
            }
            if (m_activeWin == w) m_activeWin = nullptr;
            m_windows.removeOne(w);
            m_taskbarStyleState.remove(w);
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
            QString title = sanitizeSingleLine(QString::fromUtf8(p->title, strnlen(p->title, sizeof(p->title))), 48);
            QString msg = sanitizeSingleLine(QString::fromUtf8(p->message, strnlen(p->message, sizeof(p->message))), 88);
            showCaptureToast(QPixmap(), title.isEmpty() ? "T OS" : title, msg);
        } else if (hdr.opcode == TOS_UAPI_LAUNCH_APP && payload.size() >= static_cast<int>(sizeof(TosUapiTextPayload))) {
            const auto* p = reinterpret_cast<const TosUapiTextPayload*>(payload.constData());
            QString appId = QString::fromUtf8(p->text, strnlen(p->text, sizeof(p->text))).trimmed();
            if (hasAppSpec(appId)) launchApp(findAppSpec(appId));
        } else if (hdr.opcode == TOS_UAPI_OPEN_URL && payload.size() >= static_cast<int>(sizeof(TosUapiTextPayload))) {
            const auto* p = reinterpret_cast<const TosUapiTextPayload*>(payload.constData());
            QString rawUrl = QString::fromUtf8(p->text, strnlen(p->text, sizeof(p->text))).trimmed();
            QUrl parsed(rawUrl);
            QString sch = parsed.scheme().toLower();
            if (parsed.isValid() && (sch == "http" || sch == "https" || sch == "about")) {
                launchApp(findAppSpec("browser"));
                for (int i = m_windows.size() - 1; i >= 0; --i) {
                    if (m_windows[i]->spec.id != "browser") continue;
                    for (QObject* ch : m_windows[i]->contentWidget()->children()) {
                        if (auto* bw = dynamic_cast<BrowserWidget*>(ch)) { bw->openUrl(parsed.toString()); break; }
                    }
                    break;
                }
            }
        } else if (hdr.opcode == TOS_UAPI_CLIPBOARD_SET && payload.size() >= static_cast<int>(sizeof(TosUapiTextPayload))) {
            const auto* p = reinterpret_cast<const TosUapiTextPayload*>(payload.constData());
            if (auto* cb = QApplication::clipboard()) {
                cb->setText(QString::fromUtf8(p->text, strnlen(p->text, sizeof(p->text))));
            }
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
    QString binDir = QDir(fetchDir).filePath("bin");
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
        }
    }

    QString sh = resolveShellBinary();
    auto writeScript = [&](const QString& name, const QString& body) {
        QString p = QDir(binDir).filePath(name);
        QFile f(p);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
        f.write(("#!" + sh + "\n" + body).toUtf8());
        f.close();
        QFile::setPermissions(p,
            QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
            QFileDevice::ReadGroup | QFileDevice::ExeGroup |
            QFileDevice::ReadOther | QFileDevice::ExeOther);
    };

    QString fetchBody = QString(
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

    writeScript("tosfetch", fetchBody);

    QString wrap = QString(
        "BIN_DIR=\"%1\"\n"
        "CLEAN_PATH=$(printf '%s' \"$PATH\" | tr ':' '\\n' | grep -vxF \"$BIN_DIR\" | paste -sd ':' -)\n"
        "REAL=$(PATH=\"$CLEAN_PATH\" command -v %2 2>/dev/null)\n"
        "if [ -n \"$REAL\" ] && [ -x \"$REAL\" ]; then exec \"$REAL\" \"$@\"; else exec \"%1/tosfetch\"; fi\n");
    writeScript("neofetch", wrap.arg(binDir, "neofetch"));
    writeScript("fastfetch", wrap.arg(binDir, "fastfetch"));

    QString alt = QString("exec \"%1/tosfetch\"\n").arg(binDir);
    writeScript("pfetch", alt);
    writeScript("screenfetch", alt);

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
            "plugin:" + QString::fromUtf8(meta.id),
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
            "tapp:" + m.id, m.name,
            m.iconCode.isEmpty() ? m.name.left(3).toUpper() : m.iconCode,
            520, 420,
            m.category.isEmpty() ? "Utilities" : m.category,
            m.iconColor.isEmpty() ? "#10b981" : m.iconColor
        });
    }

    QSet<QString> sysNames;
    for (const auto& tm : m_termuxApps) sysNames.insert(tm.name.toLower());

    for (const auto& m : m_linuxApps) {
        QString disp = sysNames.contains(m.name.toLower()) ? (m.name + " (Container)") : m.name;
        all.push_back(AppSpec{
            "linux:" + m.id, disp,
            m.iconCode.isEmpty() ? m.name.left(3).toUpper() : m.iconCode,
            960, 640,
            m.category.isEmpty() ? "Utilities" : m.category,
            m.iconColor.isEmpty() ? "#f97316" : m.iconColor
        });
    }
    for (const auto& m : m_termuxApps) {
        all.push_back(AppSpec{
            "termux:" + m.id, m.name,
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
        QDir(appDir).filePath("assets"),
        QDir(appDir).filePath("../assets"),
        QDir::current().filePath("assets"),
        QDir(OSPath::sandboxRoot()).filePath("assets"),
        QDir::home().filePath("storage/shared/T-OS Linux/assets"),
        QDir::home().filePath("T-OS/assets"),
        "/usr/share/tos/assets"
    };
    QString env = qEnvironmentVariable("TOS_ASSETS_DIR").trimmed();
    if (!env.isEmpty()) roots.prepend(env);

    for (const QString& root : roots) {
        QString cand = QDir::cleanPath(QDir(root).filePath(relativePath));
        if (QFileInfo::exists(cand) && QFileInfo(cand).isFile()) return cand;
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
            "wallpapers/wallpaper.png", "wallpapers/wallpaper.jpg", "wallpapers/default.png", "wallpapers/default.jpg"}) {
        QString p = findAssetPath(name);
        if (!p.isEmpty()) return p;
    }
    return {};
}

QString DesktopShell::resolveAppIconPath(const QString& appId) const {
    if (m_appOverrides.contains(appId)) {
        QString ov = OSPath::fromTosSpacePath(m_appOverrides.value(appId).customIconPath);
        if (!ov.isEmpty() && QFileInfo::exists(ov)) return ov;
    }

    auto findAssetIcon = [&](const QStringList& names) -> QString {
        for (const QString& n : names) {
            for (const QString& ext : QStringList{"png", "svg", "webp", "jpg", "ico"}) {
                QString p = findAssetPath("icons/" + n + "." + ext);
                if (!p.isEmpty()) return p;
            }
        }
        return {};
    };

    if (appId == "file_folder" || appId == "file_doc") {
        if (!m_iconThemeName.isEmpty()) {
            QString th = resolveFreedesktopIconFile(appId);
            if (!th.isEmpty()) return th;
        }
        return findAssetIcon(appId == "file_folder"
            ? QStringList{"file_folder", "folder", "file_manager"}
            : QStringList{"file_doc", "file"});
    }
    if (appId.startsWith("linux:")) {
        QString id = appId.mid(6);
        if (!m_iconThemeName.isEmpty()) {
            QString th = resolveFreedesktopIconFile(id);
            if (!th.isEmpty()) return th;
        }
        for (const auto& lm : m_linuxApps) {
            if (lm.id == id && !lm.iconPath.isEmpty() && QFileInfo::exists(lm.iconPath)) return lm.iconPath;
        }
    } else if (appId.startsWith("termux:")) {
        QString id = appId.mid(7);
        if (!m_iconThemeName.isEmpty()) {
            QString th = resolveFreedesktopIconFile(id);
            if (!th.isEmpty()) return th;
        }
        for (const auto& tm : m_termuxApps) {
            if (tm.id == id && !tm.iconPath.isEmpty() && QFileInfo::exists(tm.iconPath)) return tm.iconPath;
        }
    } else if (appId.startsWith("tapp:")) {
        QString id = appId.mid(5);
        for (const auto& tm : m_tapps) {
            if (tm.id != id) continue;
            for (const QString& c : QStringList{"icon.png", "icon.svg", "icon.webp", "icon.jpg"}) {
                QString p = QDir(tm.installDir).filePath(c);
                if (QFileInfo::exists(p)) return p;
            }
            break;
        }
    } else if (!appId.startsWith("plugin:")) {
        if (!m_iconThemeName.isEmpty()) {
            QString th = resolveFreedesktopIconFile(appId);
            if (!th.isEmpty()) return th;
        }
        return findAssetIcon({appId});
    }
    return {};
}

QPixmap DesktopShell::blurPixmap(const QPixmap& src, int radius) {
    if (src.isNull() || radius <= 0) return src;
    QSize smallSz(qMax(1, src.width() / 4), qMax(1, src.height() / 4));
    QPixmap small = src.scaled(smallSz, Qt::IgnoreAspectRatio, Qt::FastTransformation);

    QGraphicsScene scene;
    QGraphicsPixmapItem item(small);
    auto* blur = new QGraphicsBlurEffect();
    blur->setBlurRadius(radius / 4.0);
    blur->setBlurHints(QGraphicsBlurEffect::PerformanceHint);
    item.setGraphicsEffect(blur);
    scene.addItem(&item);

    QPixmap out(smallSz);
    out.fill(Qt::transparent);
    QPainter p(&out);
    scene.render(&p, QRectF(), QRectF(0, 0, smallSz.width(), smallSz.height()));
    p.end();
    return out.scaled(src.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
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
    BackdropState nextBase{sz, m_theme.darkMode, m_theme.backdropPreset, m_theme.wallpaperPath, true};

    bool needBase = (!(nextBase == m_backdropState) || m_renderedBackdrop.isNull());
    if (needBase) {
        m_backdropState = nextBase;

        if (m_theme.backdropPreset == "image" && !m_wallpaperRaw.isNull()) {
            QPixmap sc = m_wallpaperRaw.scaled(sz, Qt::KeepAspectRatioByExpanding,
                deferBlur ? Qt::FastTransformation : Qt::SmoothTransformation);
            m_renderedBackdrop = sc.copy((sc.width() - sz.width()) / 2, (sc.height() - sz.height()) / 2, sz.width(), sz.height());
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
        if (m_taskbar) m_taskbar->update();
    }

    if (!m_theme.glassEnabled || m_theme.hibernateMode) {
        m_blurDebounce->stop();
        if (!m_blurredBackdrop.isNull()) {
            m_blurredBackdrop = QPixmap();
            m_lastBlurRadius = -1;
            if (m_taskbar) m_taskbar->update();
        }
    } else if (m_theme.glassBlur != m_lastBlurRadius || needBase || m_blurredBackdrop.isNull()) {
        if (deferBlur && !m_blurredBackdrop.isNull()) m_blurDebounce->start();
        else { m_blurDebounce->stop(); rebuildBlurredBackdrop(); }
    }
}

void DesktopShell::applyCustomCursor(bool enabled) {
    if (!enabled) { unsetCursor(); return; }
    auto [pm, hot] = OSIcons::cursorPixmap(m_theme);
    setCursor(QCursor(pm, hot.x(), hot.y()));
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

    m_perfHud = new QLabel(windowHostParent());
    m_perfHud->setAttribute(Qt::WA_TransparentForMouseEvents);
    if (isStandaloneOS()) {
        m_perfHud->setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus);
        m_perfHud->setAttribute(Qt::WA_ShowWithoutActivating, true);
        X11AppContainer::popupLayerWindows().insert(static_cast<Window>(m_perfHud->winId()));
    }
    m_perfHud->hide();

    m_selBoxOverlay = new SelectionBoxOverlay(m_desktop);

    m_shotFlash = new ScreenshotFlashOverlay(windowHostParent());
    if (isStandaloneOS()) X11AppContainer::topOverlayWindows().insert(static_cast<Window>(m_shotFlash->winId()));
    m_shotFlash->onVisibilityChanged = [this](bool) { syncStandaloneWindowLayers(m_activeWin); updateEmbeddedX11Masks(true); };

    m_snipOverlay = new RegionSnipOverlay(isStandaloneOS() ? nullptr : static_cast<QWidget*>(this));
    configureStandaloneOverlay(m_snipOverlay, true, false);
    m_snipOverlay->onVisibilityChanged = [this](bool) { syncStandaloneWindowLayers(m_activeWin); updateEmbeddedX11Masks(true); };
    m_snipOverlay->onCaptured = [this](const QPixmap& crop, const QPixmap& full, const QRect& rc) {
        QApplication::clipboard()->setPixmap(crop);
        QString dest = QDir(activeDesktopDir()).filePath("snip_" + QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss") + ".png");
        if (m_shotFlash && m_desktop) m_shotFlash->trigger(m_desktop->rect(), full, rc);
        if (crop.save(dest, "PNG")) {
            rebuildDesktopIcons();
            QTimer::singleShot(240, this, [this, crop, dest]() {
                showCaptureToast(crop, "Area Snip Saved", dest);
            });
        }
    };

    m_loginOverlay = new LoginOverlay(isStandaloneOS() ? nullptr : static_cast<QWidget*>(this));
    configureStandaloneOverlay(m_loginOverlay, true, false);
    m_loginOverlay->backdropProvider = [this]() -> const QPixmap* {
        return !m_blurredBackdrop.isNull() ? &m_blurredBackdrop : &m_renderedBackdrop;
    };
    m_loginOverlay->onSignedIn = [this](const QString& user) {
        m_accounts.activeUsername = user;
        m_accounts.save();
        refreshAccountBadge();
        updateEmbeddedX11Masks(true);
    };
    m_loginOverlay->onRestart = [this]() { restartTOS(); };
    m_loginOverlay->onShutdown = [this]() { shutdownTOS(); };

    m_shotToast = new QFrame(windowHostParent());
    configureStandaloneOverlay(m_shotToast, false, true);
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
    m_shotTitle->setTextFormat(Qt::PlainText);
    m_shotSub = new QLabel("", m_shotToast);
    m_shotSub->setTextFormat(Qt::PlainText);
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

    m_sharePrompt = new QFrame(windowHostParent());
    configureStandaloneOverlay(m_sharePrompt, false, false);
    m_sharePrompt->setObjectName("SharePrompt");
    m_sharePrompt->setFixedWidth(360);
    m_sharePrompt->hide();
    auto* spLay = new QVBoxLayout(m_sharePrompt);
    spLay->setContentsMargins(14, 12, 14, 12);
    spLay->setSpacing(8);

    m_sharePromptTitle = new QLabel("Screen share request", m_sharePrompt);
    m_sharePromptTitle->setTextFormat(Qt::PlainText);
    m_sharePromptTitle->setWordWrap(true);
    m_sharePromptTitle->setMaximumHeight(52);
    spLay->addWidget(m_sharePromptTitle);

    m_sharePromptImg = new QLabel(m_sharePrompt);
    m_sharePromptImg->setFixedSize(332, 168);
    m_sharePromptImg->setAlignment(Qt::AlignCenter);
    m_sharePromptImg->setStyleSheet("background: #09090b; border-radius: 7px;");
    spLay->addWidget(m_sharePromptImg, 0, Qt::AlignCenter);

    m_sharePromptHint = new QLabel("T OS desktop only", m_sharePrompt);
    m_sharePromptHint->setAlignment(Qt::AlignCenter);
    spLay->addWidget(m_sharePromptHint);

    auto* spBtnRow = new QHBoxLayout();
    spBtnRow->setSpacing(8);
    spBtnRow->addStretch();
    m_sharePromptDeny = new QPushButton("Deny", m_sharePrompt);
    m_sharePromptAllow = new QPushButton("Share", m_sharePrompt);
    m_sharePromptDeny->setCursor(Qt::PointingHandCursor);
    m_sharePromptAllow->setCursor(Qt::PointingHandCursor);
    connect(m_sharePromptDeny, &QPushButton::clicked, this, [this]() { dismissSharePrompt(false); });
    connect(m_sharePromptAllow, &QPushButton::clicked, this, [this]() { dismissSharePrompt(true); });
    spBtnRow->addWidget(m_sharePromptDeny);
    spBtnRow->addWidget(m_sharePromptAllow);
    spLay->addLayout(spBtnRow);

    m_shareNotif = new QFrame(windowHostParent());
    configureStandaloneOverlay(m_shareNotif, false, true);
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
    m_shareNotifTitle = new QLabel("Sharing", m_shareNotif);
    m_shareNotifTitle->setTextFormat(Qt::PlainText);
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

    m_shareBar = new ShareFloatingBar(windowHostParent());
    configureStandaloneOverlay(m_shareBar, false, true);
    m_shareBar->setObjectName("ShareBar");
    m_shareBar->hide();
    auto* sbLay = new QHBoxLayout(m_shareBar);
    sbLay->setContentsMargins(10, 6, 8, 6);
    sbLay->setSpacing(8);

    auto* sbGrip = new QLabel("::", m_shareBar);
    sbGrip->setStyleSheet("color: #71717a; font-size: 12px; font-weight: 700; background: transparent;");
    auto* sbDot = new QLabel(m_shareBar);
    sbDot->setFixedSize(8, 8);
    sbDot->setStyleSheet("background: #10b981; border-radius: 4px;");
    m_shareBarLbl = new QLabel("Sharing", m_shareBar);
    m_shareBarLbl->setTextFormat(Qt::PlainText);

    m_shareBarPrevBtn = new QPushButton("Preview", m_shareBar);
    m_shareBarHideBtn = new QPushButton("Hide", m_shareBar);
    m_shareBarStopBtn = new QPushButton("Stop", m_shareBar);
    for (auto* b : {m_shareBarPrevBtn, m_shareBarHideBtn, m_shareBarStopBtn}) b->setCursor(Qt::PointingHandCursor);

    connect(m_shareBarPrevBtn, &QPushButton::clicked, this, [this]() {
        if (!m_shareNotif) return;
        m_shareNotifUserHidden = m_shareNotif->isVisible();
        m_shareNotif->setVisible(!m_shareNotifUserHidden);
        if (!m_shareNotifUserHidden) positionShareOverlays();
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

    m_taskbar = new GlassFrame(windowHostParent());
    if (isStandaloneOS()) {
        m_taskbar->setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
    }
    m_taskbar->sharedBackdropProvider = [this]() -> const QPixmap* {
        if (m_theme.glassEnabled && !m_theme.hibernateMode && !m_blurredBackdrop.isNull()) return &m_blurredBackdrop;
        return &m_renderedBackdrop;
    };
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
    m_recBtn->setToolTip("Stop recording (Ctrl+Shift+R)");
    m_recBtn->setCursor(Qt::PointingHandCursor);
    m_recBtn->hide();
    connect(m_recBtn, &QPushButton::clicked, this, &DesktopShell::toggleScreenRecording);
    tb->addWidget(m_recBtn);

    m_shareBtn = new QPushButton("LIVE", m_taskbar);
    m_shareBtn->setToolTip("Toggle screen share bar");
    m_shareBtn->setCursor(Qt::PointingHandCursor);
    m_shareBtn->hide();
    connect(m_shareBtn, &QPushButton::clicked, this, [this]() {
        if (!m_shareActive || !m_shareBar) return;
        m_shareBarHidden = m_shareBar->isVisible();
        m_shareBar->setVisible(!m_shareBarHidden);
        if (!m_shareBarHidden) positionShareOverlays();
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

    m_startMenu = new GlassFrame(windowHostParent());
    configureStandaloneOverlay(m_startMenu, false, false);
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

    m_smUserCaret = new QLabel("v", m_smUserBtn);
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
    m_smSettingsQuick->setToolTip("Settings");
    m_smSettingsQuick->setCursor(Qt::PointingHandCursor);
    m_smSettingsQuick->setFixedSize(34, 28);
    connect(m_smSettingsQuick, &QPushButton::clicked, this, [this]() {
        closeStartMenu();
        launchApp(findAppSpec("settings"));
    });

    m_smSnipQuick = new QPushButton("SNIP", m_smTopBar);
    m_smSnipQuick->setToolTip("Area Snip (Ctrl+Shift+A)");
    m_smSnipQuick->setCursor(Qt::PointingHandCursor);
    m_smSnipQuick->setFixedSize(40, 28);
    connect(m_smSnipQuick, &QPushButton::clicked, this, &DesktopShell::startRegionScreenshot);

    m_smShotQuick = new QPushButton("SC", m_smTopBar);
    m_smShotQuick->setToolTip("Screenshot (Ctrl+Shift+S)");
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

    m_smTabApps = new QPushButton("Applications", m_smFooter);
    m_smTabPlaces = new QPushButton("Places", m_smFooter);
    m_smHibernateBtn = new QPushButton("Sleep", m_smFooter);
    m_smRestartBtn = new QPushButton("Restart", m_smFooter);
    m_quitBtn = new QPushButton("Shut Down", m_smFooter);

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

    m_controlPopup = new GlassFrame(windowHostParent());
    configureStandaloneOverlay(m_controlPopup, false, false);
    m_controlPopup->sharedBackdropProvider = [this]() -> const QPixmap* { return &m_blurredBackdrop; };
    m_controlPopup->hide();

    auto* cpLay = new QVBoxLayout(m_controlPopup);
    cpLay->setContentsMargins(14, 12, 14, 14);
    cpLay->setSpacing(10);

    auto* hdrRow = new QHBoxLayout();
    m_ctrlHeader = new QLabel("Quick Settings", m_controlPopup);
    hdrRow->addWidget(m_ctrlHeader, 1);
    m_ctrlSettingsBtn = new QPushButton("Settings", m_controlPopup);
    m_ctrlSettingsBtn->setCursor(Qt::PointingHandCursor);
    connect(m_ctrlSettingsBtn, &QPushButton::clicked, this, [this]() {
        if (m_controlPopupOpen) {
            m_controlPopupOpen = false;
            m_controlPopup->hide();
            updateEmbeddedX11Masks(false);
        }
        launchApp(findAppSpec("settings"));
    });
    hdrRow->addWidget(m_ctrlSettingsBtn);
    cpLay->addLayout(hdrRow);

    auto* qRow = new QHBoxLayout();
    qRow->setSpacing(6);
    m_ctrlDarkBtn = new QPushButton("Dark", m_controlPopup);
    m_ctrlGlassBtn = new QPushButton("Glass", m_controlPopup);
    m_ctrlMuteBtn = new QPushButton("Audio", m_controlPopup);
    for (auto* b : {m_ctrlDarkBtn, m_ctrlGlassBtn, m_ctrlMuteBtn}) {
        b->setCursor(Qt::PointingHandCursor);
        b->setFixedHeight(32);
        qRow->addWidget(b, 1);
    }
    connect(m_ctrlDarkBtn, &QPushButton::clicked, this, [this]() {
        m_theme.darkMode = !m_theme.darkMode;
        applyThemeAll(true);
        refreshControlQuickButtons();
    });
    connect(m_ctrlGlassBtn, &QPushButton::clicked, this, [this]() {
        m_theme.glassEnabled = !m_theme.glassEnabled;
        applyThemeAll(true);
        refreshControlQuickButtons();
    });
    connect(m_ctrlMuteBtn, &QPushButton::clicked, this, [this]() {
        if (!m_volSlider) return;
        int cur = m_volSlider->value();
        if (cur > 0) {
            m_lastUnmutedVol = cur;
            m_volSlider->setValue(0);
        } else {
            m_volSlider->setValue(qBound(15, m_lastUnmutedVol, 100));
        }
        refreshControlQuickButtons();
    });
    cpLay->addLayout(qRow);

    m_ctrlNetCard = new QFrame(m_controlPopup);
    auto* netRow = new QHBoxLayout(m_ctrlNetCard);
    netRow->setContentsMargins(10, 7, 8, 7);
    netRow->setSpacing(8);
    m_netLabel = new QLabel("Network: ...", m_ctrlNetCard);
    m_netLabel->setTextFormat(Qt::PlainText);
    m_wifiBtn = new QPushButton("Wi-Fi", m_ctrlNetCard);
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
    cpLay->addWidget(m_ctrlNetCard);

    auto addSlider = [&](const QString& title, int minV, QSlider*& sl, QLabel*& val) {
        auto* row = new QHBoxLayout();
        row->setSpacing(8);
        auto* lbl = new QLabel(title, m_controlPopup);
        lbl->setFixedWidth(68);
        lbl->setStyleSheet("font-size: 11px; font-weight: 500; background: transparent;");
        sl = new QSlider(Qt::Horizontal, m_controlPopup);
        sl->setCursor(Qt::PointingHandCursor);
        sl->setRange(minV, 100);
        val = new QLabel("--%", m_controlPopup);
        val->setFixedWidth(36);
        val->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        val->setStyleSheet("font-size: 11px; font-weight: 600; background: transparent;");
        row->addWidget(lbl);
        row->addWidget(sl, 1);
        row->addWidget(val);
        cpLay->addLayout(row);
    };
    addSlider("Volume", 0, m_volSlider, m_volVal);
    addSlider("Brightness", 20, m_briSlider, m_briVal);

    auto* volDeb = new QTimer(this);
    volDeb->setSingleShot(true);
    volDeb->setInterval(35);
    connect(volDeb, &QTimer::timeout, this, [this]() {
        if (m_volSlider) tos_set_volume(m_volSlider->value());
    });

    auto* briDeb = new QTimer(this);
    briDeb->setSingleShot(true);
    briDeb->setInterval(35);
    connect(briDeb, &QTimer::timeout, this, [this]() {
        if (m_briSlider) tos_set_brightness(qBound(20, m_briSlider->value(), 100));
    });

    connect(m_volSlider, &QSlider::valueChanged, this, [this, volDeb](int v) {
        m_volVal->setText(QString::number(v) + "%");
        if (v > 0) m_lastUnmutedVol = v;
        refreshControlQuickButtons();
        volDeb->start();
    });
    connect(m_briSlider, &QSlider::valueChanged, this, [this, briDeb](int v) {
        int safeV = qBound(20, v, 100);
        m_briVal->setText(QString::number(safeV) + "%");
        briDeb->start();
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
        if (isStandaloneOS()) {
            for (auto* emb : m_x11Embeds) { if (emb) emb->setClickToFocusArmed(true); }
            syncStandaloneWindowLayers();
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
        for (auto* emb : m_x11Embeds) {
            if (emb) emb->syncPosition();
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
        connect(newMenu->addAction("Script (.tos)"), &QAction::triggered, this, [this]() {
            createDesktopFile("tos", "app.tos", "window \"App\" 360 240\ntext \"Ready\"\n");
        });
        connect(newMenu->addAction("Python (.py)"), &QAction::triggered, this, [this]() {
            createDesktopFile("py", "script.py", "print(\"hello\")\n");
        });
        connect(newMenu->addAction("C++ (.cpp)"), &QAction::triggered, this, [this]() {
            createDesktopFile("cpp", "main.cpp", "#include <iostream>\nint main() { return 0; }\n");
        });

        connect(menu.addAction("New Folder"), &QAction::triggered, this, &DesktopShell::createDesktopFolder);
        QAction* actPaste = menu.addAction("Paste");
        actPaste->setEnabled(OSClipboard::hasFiles());
        connect(actPaste, &QAction::triggered, this, &DesktopShell::pasteToDesktop);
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
        connect(menu.addAction("Installer"), &QAction::triggered, this, [this]() { launchApp(findAppSpec("installer")); });
        QAction* actSnip = menu.addAction("Area Snip (Ctrl+Shift+A)");
        QAction* actShot = menu.addAction("Screenshot (Ctrl+Shift+S)");
        connect(menu.addAction(m_recording ? "Stop Recording" : "Record Screen (Ctrl+Shift+R)"),
                &QAction::triggered, this, &DesktopShell::toggleScreenRecording);
        menu.addSeparator();
        connect(menu.addAction("Change Wallpaper..."), &QAction::triggered, this, &DesktopShell::chooseWallpaper);
        connect(menu.addAction("Themes & Icons..."), &QAction::triggered, this, &DesktopShell::openAppearancePacksDialog);
        connect(menu.addAction("Settings"), &QAction::triggered, this, [this]() { launchApp(findAppSpec("settings")); });
        if (!isStandaloneOS()) {
            connect(menu.addAction("Toggle Fullscreen (F11)"), &QAction::triggered, this, [this]() {
                isFullScreen() ? showNormal() : showFullScreen();
            });
        }

        QAction* chosen = menu.exec(globalPos);
        if (chosen == actSnip) startRegionScreenshot();
        else if (chosen == actShot) takeDesktopScreenshot();
    };
}

void DesktopShell::applyThemeAll(bool save) {
    if (m_desktop) m_desktop->setTargetIntervalMs(m_theme.frameIntervalMs());

    CursorState nextCursor{
        m_theme.customCursor, m_theme.darkMode, m_theme.cursorSize,
        m_theme.cursorStyle, m_theme.cursorColorMode, m_theme.effectiveAccent(), true
    };
    if (!(nextCursor == m_cursorState)) {
        m_cursorState = nextCursor;
        applyCustomCursor(m_theme.customCursor);
    }

    rebuildBackdrops(true);

    FontState nextFont{m_theme.fontFamily, m_theme.customFontPath, true};
    if (!(nextFont == m_fontState)) {
        m_fontState = nextFont;
        if (!m_theme.customFontPath.isEmpty() && QFileInfo::exists(m_theme.customFontPath)) {
            QString loaded = loadCustomFontFile(m_theme.customFontPath);
            if (!loaded.isEmpty() && m_theme.fontFamily.isEmpty()) m_theme.fontFamily = loaded;
        }
        QFont f = qApp->font();
        f.setFamily(m_theme.fontFamily.trimmed().isEmpty() ? m_defaultFontFamily : m_theme.fontFamily.trimmed());
        qApp->setFont(f);
        for (auto* icon : m_desktopIcons) icon->update();
    }

    AppPaletteState nextAppPal{
        m_theme.darkMode, m_theme.sandboxMode, m_theme.effectiveAccent(), m_theme.fontFamily, true
    };
    if (!(nextAppPal == m_appPaletteState)) {
        m_appPaletteState = nextAppPal;
        QPalette pal;
        if (m_theme.darkMode) {
            pal.setColor(QPalette::Window, QColor("#18181d"));
            pal.setColor(QPalette::WindowText, QColor("#f4f4f5"));
            pal.setColor(QPalette::Base, QColor("#23232a"));
            pal.setColor(QPalette::AlternateBase, QColor("#1e1e24"));
            pal.setColor(QPalette::Text, QColor("#f4f4f5"));
            pal.setColor(QPalette::Button, QColor("#27272f"));
            pal.setColor(QPalette::ButtonText, QColor("#f4f4f5"));
            pal.setColor(QPalette::PlaceholderText, QColor("#71717a"));
        } else {
            pal.setColor(QPalette::Window, QColor("#ffffff"));
            pal.setColor(QPalette::WindowText, QColor("#18181b"));
            pal.setColor(QPalette::Base, QColor("#f4f4f6"));
            pal.setColor(QPalette::AlternateBase, QColor("#fafafa"));
            pal.setColor(QPalette::Text, QColor("#18181b"));
            pal.setColor(QPalette::Button, QColor("#f4f4f6"));
            pal.setColor(QPalette::ButtonText, QColor("#18181b"));
            pal.setColor(QPalette::PlaceholderText, QColor("#71717a"));
        }
        pal.setColor(QPalette::Highlight, QColor(m_theme.effectiveAccent()));
        pal.setColor(QPalette::HighlightedText, QColor(m_theme.accentButtonText()));
        qApp->setPalette(pal);
        qApp->setStyleSheet(buildGlobalDialogStyle(m_theme));
    }

    IconLayoutState nextIcons{
        qRound(m_theme.desktopScale * 100.0), m_theme.iconSize,
        m_theme.showDesktopIcons, m_theme.darkMode, m_theme.effectiveAccent(), true
    };
    if (m_watchedDesktopDir != activeDesktopDir()) {
        m_iconLayoutState = nextIcons;
        syncDesktopWatcher();
        rebuildDesktopIcons();
    } else if (!(nextIcons == m_iconLayoutState)) {
        m_iconLayoutState = nextIcons;
        layoutDesktopIcons();
    }

    ChromeState nextChrome{
        m_theme.darkMode, m_theme.glassEnabled, m_theme.hibernateMode,
        m_theme.cornerRadius, m_theme.taskbarHeight, m_theme.taskbarOpacity,
        qRound(m_theme.desktopScale * 100.0), m_theme.effectiveAccent(), true
    };
    if (!(nextChrome == m_chromeState)) {
        m_chromeState = nextChrome;

        bool useGlass = m_theme.glassEnabled && !m_theme.hibernateMode;
        QString popupBg = m_theme.darkMode ? "rgba(20,21,27,242)" : "rgba(255,255,255,248)";

        if (m_shotToast) {
            m_shotToast->setStyleSheet(QString("QFrame#ShotToast { background: %1; border: 1px solid %2; border-radius: 10px; }")
                .arg(popupBg, m_theme.borderHex()));
            m_shotTitle->setStyleSheet(QString("color: %1; font-size: 12px; font-weight: 700; background: transparent;").arg(m_theme.textPrimary()));
            m_shotSub->setStyleSheet(QString("color: %1; font-size: 10px; background: transparent;").arg(m_theme.textSecondary()));
            m_shotOpenBtn->setStyleSheet(OSStyle::btn(m_theme, true, 5, 10, 11));
        }
        if (m_sharePrompt) {
            m_sharePrompt->setStyleSheet(QString("QFrame#SharePrompt { background: %1; border: 1px solid %2; border-radius: 12px; }")
                .arg(popupBg, m_theme.borderHex()));
            m_sharePromptTitle->setStyleSheet(QString("color: %1; font-size: 13px; font-weight: 700; background: transparent;").arg(m_theme.textPrimary()));
            if (m_sharePromptHint) {
                m_sharePromptHint->setStyleSheet(QString("color: %1; font-size: 10px; background: transparent;").arg(m_theme.textSecondary()));
            }
            m_sharePromptDeny->setStyleSheet(OSStyle::btn(m_theme, false, 6, 14, 11));
            m_sharePromptAllow->setStyleSheet(OSStyle::btn(m_theme, true, 6, 14, 11));
        }
        if (m_shareNotif) {
            m_shareNotif->setStyleSheet(QString("QFrame#ShareNotif { background: %1; border: 1px solid rgba(16,185,129,165); border-radius: 10px; }")
                .arg(popupBg));
            m_shareNotifTitle->setStyleSheet(QString("color: %1; font-size: 10px; font-weight: 700; background: transparent;").arg(m_theme.textPrimary()));
            m_shareNotifHide->setStyleSheet(OSStyle::flatBtn(m_theme, 2, 7, 10));
            m_shareNotifStop->setStyleSheet(
                "QPushButton { background: #dc2626; color: #ffffff; border: none; border-radius: 4px; padding: 2px 8px; font-size: 10px; font-weight: 700; }"
                "QPushButton:hover { background: #b91c1c; }");
        }
        if (m_shareBar) {
            m_shareBar->setStyleSheet(QString("QFrame#ShareBar { background: %1; border: 1px solid rgba(16,185,129,185); border-radius: 11px; }")
                .arg(popupBg));
            m_shareBarLbl->setStyleSheet(QString("color: %1; font-size: 11px; font-weight: 700; background: transparent;").arg(m_theme.textPrimary()));
            QString subCss = OSStyle::flatBtn(m_theme, 4, 9, 10);
            m_shareBarPrevBtn->setStyleSheet(subCss);
            m_shareBarHideBtn->setStyleSheet(subCss);
            m_shareBarStopBtn->setStyleSheet(
                "QPushButton { background: #dc2626; color: #ffffff; border: none; border-radius: 6px; padding: 4px 10px; font-size: 10px; font-weight: 700; }"
                "QPushButton:hover { background: #b91c1c; }");
        }

        m_perfHud->setStyleSheet(QString(
            "background: %1; color: %2; border: 1px solid %3; border-radius: 7px; "
            "padding: 4px 10px; font-family: monospace; font-size: 11px; font-weight: 600;")
            .arg(m_theme.darkMode ? "rgba(14,14,18,220)" : "rgba(255,255,255,230)",
                 m_theme.textPrimary(), m_theme.borderHex()));

        positionTaskbar();
        m_taskbar->setStyleSheet("");
        if (useGlass) {
            m_taskbar->setGlassAppearance(
                true, m_theme.darkMode, 0,
                m_theme.taskbarTintColor(),
                Qt::transparent, false, m_theme.taskbarTintColor().alpha());
        } else {
            m_taskbar->setSolidBar(
                m_theme.taskbarTintColor(),
                m_theme.darkMode ? QColor(255, 255, 255, 24) : QColor(24, 24, 27, 26));
        }

        int logoPx = m_theme.scaled(20);
        QString logo = resolveDefaultLogo();
        m_startBtn->setIcon(!logo.isEmpty() ? QIcon(logo) : QIcon(OSIcons::tosLogoPixmap(logoPx, false)));
        m_startBtn->setIconSize(QSize(logoPx, logoPx));
        m_startBtn->setText(" T OS");
        refreshStartButtonStyle();

        m_hibBadge->setVisible(m_theme.hibernateMode);
        m_hibBadge->setStyleSheet(QString(
            "background: rgba(16,185,129,40); color: %1; border: none; "
            "border-radius: 7px; padding: 3px 8px; font-size: %2px; font-weight: 700;")
            .arg(m_theme.darkMode ? "#10b981" : "#047857").arg(m_theme.scaledFont(10)));

        m_trayBtn->setStyleSheet(QString(
            "QPushButton { background: transparent; color: %1; border: none; "
            "border-radius: 7px; padding: %2px %3px; font-size: %4px; font-weight: 500; }"
            "QPushButton:hover { background: %5; }")
            .arg(m_theme.textPrimary())
            .arg(m_theme.scaled(5)).arg(m_theme.scaled(10)).arg(m_theme.scaledFont(11))
            .arg(m_theme.hoverOverlay()));

        m_clockLabel->setStyleSheet(QString("color: %1; font-size: %2px; font-weight: 500; background: transparent;")
            .arg(m_theme.textPrimary()).arg(m_theme.scaledFont(11)));

        m_controlPopup->setFixedSize(m_theme.scaled(324), m_theme.scaled(222));
        if (m_ctrlHeader) {
            m_ctrlHeader->setStyleSheet(QString("color: %1; font-size: %2px; font-weight: 700; background: transparent;")
                .arg(m_theme.textPrimary()).arg(m_theme.scaledFont(12)));
        }
        if (m_ctrlSettingsBtn) m_ctrlSettingsBtn->setStyleSheet(OSStyle::flatBtn(m_theme, 3, 8, m_theme.scaledFont(10)));
        if (m_ctrlNetCard) m_ctrlNetCard->setStyleSheet(OSStyle::card(m_theme));
        if (m_netLabel) {
            m_netLabel->setStyleSheet(QString("color: %1; font-size: %2px; font-weight: 600; background: transparent; border: none;")
                .arg(m_theme.textPrimary()).arg(m_theme.scaledFont(11)));
        }
        if (m_wifiBtn) m_wifiBtn->setStyleSheet(OSStyle::btn(m_theme, false, 4, 10, m_theme.scaledFont(10)));
        m_controlPopup->setGlassAppearance(
            useGlass, m_theme.darkMode, m_theme.cornerRadius,
            QColor(m_theme.darkMode ? "#181920" : "#ffffff"),
            QColor(m_theme.darkMode ? "#2e303c" : "#d4d4dc"));
        m_controlPopup->setStyleSheet(QString("QLabel { color: %1; background: transparent; } ").arg(m_theme.textPrimary()) + OSStyle::slider(m_theme));
        refreshControlQuickButtons();

        int rad = qBound(0, m_theme.cornerRadius, 20);
        int innerRad = qMax(0, rad - 1);
        updateStartMenuGeometry();
        m_startMenu->setGlassAppearance(
            useGlass, m_theme.darkMode, rad,
            QColor(m_theme.darkMode ? "#16181e" : "#ffffff"),
            QColor(m_theme.darkMode ? "#2c303a" : "#d4d4dc"));

        m_smCatPane->setFixedWidth(m_theme.scaled(188));
        m_smVertDiv->setStyleSheet(QString("background: %1;").arg(m_theme.borderHex()));

        QString barTopBg = useGlass
            ? (m_theme.darkMode ? "rgba(18,20,26,145)" : "rgba(244,244,246,165)")
            : (m_theme.darkMode ? "#1e2028" : "#f4f4f6");
        QString barBotBg = useGlass
            ? (m_theme.darkMode ? "rgba(18,20,26,160)" : "rgba(244,244,246,175)")
            : (m_theme.darkMode ? "#1b1d24" : "#f0f0f4");

        m_smTopBar->setStyleSheet(QString(
            "background: %1; border-bottom: 1px solid %2; "
            "border-top-left-radius: %3px; border-top-right-radius: %3px;")
            .arg(barTopBg, m_theme.borderHex()).arg(innerRad));
        m_smFooter->setStyleSheet(QString(
            "background: %1; border-top: 1px solid %2; "
            "border-bottom-left-radius: %3px; border-bottom-right-radius: %3px;")
            .arg(barBotBg, m_theme.borderHex()).arg(innerRad));

        if (m_smUserBtn) {
            m_smUserBtn->setStyleSheet(QString(
                "QFrame#MenuUserPill { background: transparent; border: 1px solid transparent; border-radius: 9px; }"
                "QFrame#MenuUserPill:hover { background: %1; border-color: %2; }")
                .arg(m_theme.hoverOverlay(), m_theme.borderHex()));
        }
        m_smUserLbl->setStyleSheet(QString("color: %1; font-size: %2px; font-weight: 600; background: transparent;")
            .arg(m_theme.textPrimary()).arg(m_theme.scaledFont(12)));
        if (m_smUserCaret) {
            m_smUserCaret->setStyleSheet(QString("color: %1; font-size: 10px; background: transparent;").arg(m_theme.textSecondary()));
        }
        refreshAccountBadge();

        m_startSearch->setStyleSheet(QString(
            "QLineEdit { background: %1; color: %2; border: 1px solid %3; border-radius: 7px; "
            "padding: 5px 10px; font-size: %4px; }"
            "QLineEdit:focus { border: 1px solid %5; }")
            .arg(m_theme.darkMode ? "#121318" : "#ffffff", m_theme.textPrimary(), m_theme.borderHex())
            .arg(m_theme.scaledFont(12)).arg(m_theme.effectiveAccent()));

        QString qBtnCss = QString(
            "QPushButton { background: transparent; color: %1; border: 1px solid transparent; "
            "border-radius: 6px; font-size: 10px; font-weight: 700; }"
            "QPushButton:hover { background: %2; border-color: %3; color: %4; }")
            .arg(m_theme.textSecondary(), m_theme.hoverOverlay(), m_theme.borderHex(), m_theme.textPrimary());
        m_smSettingsQuick->setStyleSheet(qBtnCss);
        m_smSnipQuick->setStyleSheet(qBtnCss);
        m_smShotQuick->setStyleSheet(qBtnCss);

        m_startScroll->setStyleSheet(OSStyle::scroll(m_theme));

        QString footCss = OSStyle::flatBtn(m_theme, 6, 10, m_theme.scaledFont(11));
        m_smHibernateBtn->setText(isStandaloneOS() ? "Sleep" : (m_theme.hibernateMode ? "Wake" : "Sleep"));
        m_smHibernateBtn->setStyleSheet(footCss);
        m_smRestartBtn->setStyleSheet(footCss);
        m_quitBtn->setStyleSheet(QString(
            "QPushButton { background: transparent; color: %1; border: none; border-radius: 6px; "
            "padding: 6px 10px; font-size: %2px; font-weight: 600; }"
            "QPushButton:hover { background: rgba(220,38,38,38); color: %3; }")
            .arg(m_theme.darkMode ? "#f87171" : "#dc2626").arg(m_theme.scaledFont(11))
            .arg(m_theme.darkMode ? "#fca5a5" : "#991b1b"));

        updateLauncherFooterTabs();
        if (m_startMenuOpen) {
            rebuildKickoffCategories();
            rebuildKickoffGrid(m_startSearch ? m_startSearch->text() : "");
        }
        updateRecordButtonStyle();
        m_batteryState = {};
    }

    updatePerfHud();
    updateClock();
    updateBattery();

    for (OSWindow* win : m_windows) {
        win->applyTheme(m_theme);
        if (win->isMaximized) win->setGeometry(desktopWorkArea());
    }

    syncGtkThemeEnvironment();
    refreshTaskbarStyles();
    if (save) scheduleSaveConfig();
}

bool DesktopShell::hasAppSpec(const QString& id) const {
    if (id.isEmpty()) return false;
    for (const auto& a : allStartMenuApps()) {
        if (a.id == id) return true;
    }
    return false;
}

AppSpec DesktopShell::findAppSpec(const QString& id) const {
    for (const auto& a : allStartMenuApps()) {
        if (a.id == id) return a;
    }
    return m_apps.first();
}

OSWindow* DesktopShell::spawnScriptWindow(const QString& title, int w, int h, QVBoxLayout*& outLayout,
                                          const QString& badge, const QString& badgeCol) {
    AppSpec spec{"script", sanitizeSingleLine(title, 64), badge, qMax(220, w), qMax(140, h), "T OS Apps", badgeCol};
    auto* win = new OSWindow(spec, m_theme, windowHostParent());
    win->setCustomIconPath(resolveAppIconPath(spec.id));
    win->sharedBackdropProvider = [this]() -> const QPixmap* { return &m_blurredBackdrop; };
    win->workAreaProvider = [this]() { return desktopWorkArea(); };
    placeWindow(win, 160, 50, 300, 200);

    outLayout = new QVBoxLayout(win->contentWidget());
    outLayout->setContentsMargins(14, 14, 14, 14);
    outLayout->setSpacing(10);

    wireWindow(win);
    return win;
}

void DesktopShell::showTextWindow(const QString& title, const QString& text,
                                  const QString& badge, const QString& badgeCol) {
    QVBoxLayout* lay = nullptr;
    OSWindow* win = spawnScriptWindow(title, 540, 360, lay, badge, badgeCol);
    if (!lay) return;

    auto* te = new QPlainTextEdit(win->contentWidget());
    te->setReadOnly(true);
    te->setPlainText(text);
    lay->addWidget(te, 1);

    auto* row = new QHBoxLayout();
    auto* btnCopy = new QPushButton("Copy", win->contentWidget());
    auto* btnClose = new QPushButton("Close", win->contentWidget());
    btnCopy->setCursor(Qt::PointingHandCursor);
    btnClose->setCursor(Qt::PointingHandCursor);
    connect(btnCopy, &QPushButton::clicked, win, [te]() { QApplication::clipboard()->setText(te->toPlainText()); });
    connect(btnClose, &QPushButton::clicked, win, [win]() { win->closeWindow(); });
    row->addWidget(btnCopy);
    row->addStretch();
    row->addWidget(btnClose);
    lay->addLayout(row);

    auto applySt = [te, btnCopy, btnClose](const OSTheme& t) {
        te->setStyleSheet(QString(
            "QPlainTextEdit { background: %1; color: %2; border: 1px solid %3; border-radius: 6px; "
            "font-family: 'DejaVu Sans Mono', monospace; font-size: 11px; padding: 8px; }")
            .arg(t.surfaceElevated(), t.textPrimary(), t.borderHex()));
        QString bCss = OSStyle::btn(t, false, 5, 12, 11);
        btnCopy->setStyleSheet(bCss);
        btnClose->setStyleSheet(bCss);
    };
    applySt(m_theme);
    win->onThemeChanged = applySt;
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
        if (hasAppSpec(appId)) launchApp(findAppSpec(appId));
    };
    hooks.onSetVolume = [](int v) { tos_set_volume(qBound(0, v, 100)); };
    hooks.onSetBrightness = [](int v) { tos_set_brightness(qBound(20, v, 100)); };

    auto vm = std::make_shared<TLang>(hooks, OSPath::sandboxRoot());
    vm->runFile(filePath);

    if (!*openedWin && !outputLog->isEmpty()) {
        showTextWindow(QFileInfo(filePath).fileName(), outputLog->join("\n"), badge, badgeCol);
    }
}

void DesktopShell::launchTApp(const TAppManifest& m) {
    QString entry = QDir(m.installDir).filePath(m.entry);
    runScriptFile(entry, m.iconCode.isEmpty() ? m.name.left(3).toUpper() : m.iconCode,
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
        QString id = spec.id.mid(6);
        for (const auto& m : m_linuxApps) {
            if (m.id == id) { launchLinuxApp(m, initialFile); return; }
        }
        return;
    }
    if (spec.id.startsWith("termux:")) {
        QString id = spec.id.mid(7);
        for (const auto& m : m_termuxApps) {
            if (m.id == id) { launchTermuxApp(m, initialFile); return; }
        }
        return;
    }
    if (spec.id.startsWith("tapp:")) {
        QString id = spec.id.mid(5);
        for (const auto& m : m_tapps) {
            if (m.id == id) { launchTApp(m); return; }
        }
        return;
    }

    auto* win = new OSWindow(spec, m_theme, windowHostParent());
    win->setCustomIconPath(resolveAppIconPath(spec.id));
    win->sharedBackdropProvider = [this]() -> const QPixmap* { return &m_blurredBackdrop; };
    win->workAreaProvider = [this]() { return desktopWorkArea(); };
    placeWindow(win, 140, 30, 360, 260);

    auto* lay = new QVBoxLayout(win->contentWidget());
    lay->setContentsMargins(0, 0, 0, 0);

    if (spec.id == "file_manager") {
        auto* fm = new FileManagerWidget(win, m_theme, initialFile,
            [this](const QString& k) { return resolveAppIconPath(k); });
        fm->onOpenMediaFile = [this](const QString& p) { launchApp(findAppSpec("media_viewer"), p); };
        fm->onOpenCodeFile = [this](const QString& p) { launchApp(findAppSpec("code_editor"), p); };
        fm->onRunScriptFile = [this](const QString& p) { runScriptFile(p); };
        fm->getOpenWithApps = [this]() { return allStartMenuApps(); };
        fm->onOpenWithApp = [this](const QString& appId, const QString& p) { launchApp(findAppSpec(appId), p); };
        fm->onOpenWithCustomCommand = [this](const QString& p) { openFileWithCustomCommand(p); };
        lay->addWidget(fm);
        win->onThemeChanged = [fm](const OSTheme& t) { fm->applyTheme(t); };
    } else if (spec.id == "terminal") {
        auto* term = new TerminalWidget(win, m_theme);
        term->onOpenScriptWindow = [this](const QString& title, int w, int h) -> QVBoxLayout* {
            QVBoxLayout* sl = nullptr;
            spawnScriptWindow(title, w, h, sl);
            return sl;
        };
        term->onLaunchApp = [this](const QString& id) {
            if (hasAppSpec(id)) launchApp(findAppSpec(id));
        };
        lay->addWidget(term);
        win->onThemeChanged = [term](const OSTheme& t) { term->applyTheme(t); };
    } else if (spec.id == "browser") {
        auto* br = new BrowserWidget(win, m_theme);
        QPointer<BrowserWidget> safeBr(br);
        br->onRequestScreenShare = [this](const QString& host, std::function<void(bool)> onDec) {
            showShareRequestBanner(host, std::move(onDec));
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
        QPointer<OSWindow> safeBrWin(win);
        br->onFullscreenChanged = [this, safeBrWin](bool on) {
            if (!isStandaloneOS() || !safeBrWin) return;
            Window wid = static_cast<Window>(safeBrWin->winId());
            X11AppContainer::fullscreenAppWindowId() = on ? wid : 0;
            syncStandaloneWindowLayers(safeBrWin);
        };
        lay->addWidget(br);
        win->onThemeChanged = [br](const OSTheme& t) { br->applyTheme(t); };
    } else if (spec.id == "media_viewer") {
        auto* mv = new MediaViewerWidget(win, m_theme, initialFile);
        lay->addWidget(mv);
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
            [this](const QString& p) { openDesktopPath(p); }
        };
        auto* rec = new ScreenRecorderWidget(win, std::move(hooks));
        lay->addWidget(rec);
        win->onThemeChanged = [rec](const OSTheme& t) { rec->applyTheme(t); };
    } else if (spec.id == "code_editor") {
        auto* ed = new CodeEditorWidget(win, m_theme, initialFile);
        ed->onRunScriptFile = [this](const QString& p) { runScriptFile(p); };
        ed->onOpenHtmlFile = [this](const QString& p) {
            QString url = QUrl::fromLocalFile(p).toString();
            launchApp(findAppSpec("browser"));
            for (int i = m_windows.size() - 1; i >= 0; --i) {
                if (m_windows[i]->spec.id != "browser") continue;
                for (QObject* ch : m_windows[i]->contentWidget()->children()) {
                    if (auto* bw = dynamic_cast<BrowserWidget*>(ch)) { bw->openUrl(url); break; }
                }
                break;
            }
        };
        lay->addWidget(ed);
        win->onThemeChanged = [ed](const OSTheme& t) { ed->applyTheme(t); };
    } else if (spec.id == "installer") {
        InstallerWidget::Hooks hooks{
            [this]() { return m_theme; },
            [this]() { return pluginsDir(); },
            [this]() { return m_tapps; },
            [this]() { return m_linuxApps; },
            [this]() { return pluginAppSpecs(); },
            [this](const QString& id) {
                if (id.startsWith("linux:")) return m_pinnedLinuxApps.contains(id);
                if (id.startsWith("termux:")) return m_pinnedTermuxApps.contains(id);
                return m_pinnedTApps.contains(id);
            },
            [this](const QString& id, bool pin) {
                auto& set = id.startsWith("linux:") ? m_pinnedLinuxApps
                          : (id.startsWith("termux:") ? m_pinnedTermuxApps : m_pinnedTApps);
                if (pin) set.insert(id); else set.remove(id);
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
            [this](const QString& id) { launchApp(findAppSpec(id)); }
        };
        auto* inst = new InstallerWidget(win, std::move(hooks), initialFile);
        lay->addWidget(inst);
        win->onThemeChanged = [inst](const OSTheme& t) { inst->applyTheme(t); };
    } else if (spec.id == "cleaner") {
        auto pmBytes = [](const QPixmap& pm) -> qint64 {
            return pm.isNull() ? 0 : qint64(pm.width()) * pm.height() * (pm.depth() / 8);
        };
        CleanerWidget::Hooks hooks{
            [this, pmBytes]() -> qint64 {
                if (m_memCacheCleared) return 0;
                return pmBytes(m_blurredBackdrop) + (qint64(QPixmapCache::cacheLimit()) * 1024LL / 8);
            },
            [this, pmBytes]() -> qint64 {
                if (m_memCacheCleared) return 0;
                qint64 freed = pmBytes(m_blurredBackdrop) + (qint64(QPixmapCache::cacheLimit()) * 1024LL / 8);
                QPixmapCache::clear();
                m_blurredBackdrop = QPixmap();
                if (m_theme.glassEnabled && !m_theme.hibernateMode) rebuildBlurredBackdrop();
                m_memCacheCleared = true;
                return freed;
            }
        };
        auto* cl = new CleanerWidget(win, m_theme, std::move(hooks));
        lay->addWidget(cl);
        win->onThemeChanged = [cl](const OSTheme& t) { cl->applyTheme(t); };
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
                        "[ -n \"$OUT\" ] && xrandr --output \"$OUT\" --mode %1x%2 2>/dev/null").arg(w).arg(h);
                    QProcess::startDetached(resolveShellBinary(), {"-c", cmd});
                    m_savedWinW = w;
                    m_savedWinH = h;
                    m_savedFullscreen = true;
                    QTimer::singleShot(300, this, [this]() {
                        if (QScreen* sc = screen() ? screen() : QGuiApplication::primaryScreen()) setGeometry(sc->geometry());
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
                m_hiddenApps = {"code_editor", "cleaner", "installer", "media_viewer", "screen_recorder", "task_manager"};
                m_iconGridPos.clear();
                m_iconGridPos["file_manager"] = QPoint(0, 0);
                m_iconGridPos["settings"] = QPoint(0, 1);
                m_iconGridPos["terminal"] = QPoint(0, 2);
                m_iconGridPos["browser"] = QPoint(0, 3);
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
            [this](const QString& user) { switchAccountTo(user); },
            [this]() { showLoginScreen(m_accounts.activeAccount().username); }
        };
        auto* set = new SettingsWidget(win, std::move(hooks));
        if (!initialFile.isEmpty()) set->openTabByName(initialFile);
        lay->addWidget(set);
        win->onThemeChanged = [set](const OSTheme& t) { set->applyTheme(t); };
    } else if (spec.id == "task_manager") {
        auto* tm = new TaskManagerWidget(win, m_theme);
        tm->getTrackedPids = [this]() {
            QSet<int> pids;
            for (auto* emb : m_x11Embeds) {
                if (emb && emb->attachedPid() > 1) pids.insert(static_cast<int>(emb->attachedPid()));
            }
            if (m_recProc && m_recProc->processId() > 1) pids.insert(static_cast<int>(m_recProc->processId()));
            return pids;
        };
        lay->addWidget(tm);
        win->onThemeChanged = [tm](const OSTheme& t) { tm->applyTheme(t); };
    } else if (spec.id.startsWith("plugin:")) {
        QString pid = spec.id.mid(7);
        for (int i = 0; i < m_pluginCount; ++i) {
            if (QString::fromUtf8(m_plugins[i].meta.id) == pid && m_plugins[i].create_widget) {
                if (auto* w = static_cast<QWidget*>(m_plugins[i].create_widget(win->contentWidget()))) lay->addWidget(w);
                break;
            }
        }
    }

    wireWindow(win);
}

void DesktopShell::refreshStartButtonStyle() {
    if (!m_startBtn) return;
    QString bg = m_startMenuOpen
        ? (m_theme.darkMode ? "rgba(255, 255, 255, 26)" : "rgba(24, 24, 27, 18)")
        : "transparent";
    QString bd = m_startMenuOpen
        ? (m_theme.darkMode ? "rgba(255, 255, 255, 24)" : "rgba(24, 24, 27, 22)")
        : "transparent";
    m_startBtn->setStyleSheet(QString(
        "QPushButton { background: %1; color: %2; font-weight: 600; border: 1px solid %3; "
        "border-radius: 7px; padding: %4px %5px %4px %6px; font-size: %7px; letter-spacing: 0.3px; }"
        "QPushButton:hover { background: %8; }")
        .arg(bg, m_theme.textPrimary(), bd)
        .arg(m_theme.scaled(4)).arg(m_theme.scaled(10)).arg(m_theme.scaled(7)).arg(m_theme.scaledFont(12))
        .arg(m_theme.hoverOverlay()));
}

void DesktopShell::refreshTaskbarStyles() {
    for (OSWindow* w : m_windows) {
        QPushButton* btn = m_taskbarBtns.value(w, nullptr);
        if (!btn) continue;

        bool active = (w == m_activeWin) && !w->isMinimized;
        bool minimized = w->isMinimized;
        QString ico = resolveAppIconPath(w->spec.id);
        TaskbarBtnState next{active, minimized, m_theme.darkMode, qRound(m_theme.desktopScale * 100.0), m_theme.effectiveAccent(), ico};
        if (m_taskbarStyleState.contains(w) && m_taskbarStyleState.value(w) == next) continue;
        m_taskbarStyleState.insert(w, next);

        QString bg = active
            ? (m_theme.darkMode ? "rgba(255, 255, 255, 26)" : "rgba(24, 24, 27, 16)")
            : "transparent";
        QString bd = active
            ? (m_theme.darkMode ? "rgba(255, 255, 255, 22)" : "rgba(24, 24, 27, 22)")
            : "transparent";
        QString fg = minimized ? m_theme.textSecondary() : m_theme.textPrimary();

        int px = m_theme.scaled(18);
        w->setCustomIconPath(ico);
        if (!ico.isEmpty()) {
            btn->setIcon(QIcon(ico));
        } else {
            auto badge = appBadgeStyle(w->spec.id);
            QString bTxt = w->spec.icon.isEmpty() ? badge.first : w->spec.icon;
            QString bCol = w->spec.badgeColor.isEmpty() ? badge.second : w->spec.badgeColor;
            btn->setIcon(QIcon(OSIcons::pixmap(w->spec.id, px, m_theme.darkMode, QColor(m_theme.effectiveAccent()), bTxt, bCol)));
        }
        btn->setIconSize(QSize(px, px));
        btn->setStyleSheet(QString(
            "QPushButton { background: %1; color: %2; border: 1px solid %3; "
            "border-radius: 7px; padding: %4px %5px; font-size: %6px; font-weight: %7; }"
            "QPushButton:hover { background: %8; }")
            .arg(bg, fg, bd)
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
    QString root = m_theme.sandboxMode ? OSPath::sandboxRoot() : QString("/");
    tos_get_sys_stats(&st, root.toUtf8().constData());
    if (st.battery_percent < 0) {
        if (m_batteryLabel->isVisible()) m_batteryLabel->hide();
        return;
    }

    QString text = st.battery_charging
        ? QString("CHG %1%").arg(st.battery_percent)
        : QString("BAT %1%").arg(st.battery_percent);
    QString col = st.battery_charging
        ? (m_theme.darkMode ? "#10b981" : "#047857")
        : (st.battery_percent <= 15 ? "#dc2626" : m_theme.textPrimary());
    BatteryState next{text, col, m_theme.scaledFont(11)};
    if (!(next == m_batteryState)) {
        m_batteryState = next;
        m_batteryLabel->setText(text);
        m_batteryLabel->setStyleSheet(QString("color: %1; font-size: %2px; font-weight: 600; padding: 0 6px; background: transparent;")
            .arg(col).arg(next.fontPx));
    }
    if (!m_batteryLabel->isVisible()) m_batteryLabel->show();
}
