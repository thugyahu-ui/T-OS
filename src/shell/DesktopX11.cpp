#include "Desktop.hpp"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QInputDialog>
#include <QMessageBox>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegion>
#include <QStandardPaths>
#include <QTimer>
#include <memory>

int DesktopShell::ignoreX11FocusError(Display*, XErrorEvent*) { return 0; }

void DesktopShell::reclaimX11Focus(QWidget* targetWin) {
    if (m_x11Embeds.isEmpty()) return;
    QWidget* top = (targetWin && targetWin->window()) ? targetWin->window() : static_cast<QWidget*>(this);
    if (!top || !top->isVisible()) top = this;
    Window targetXid = static_cast<Window>(top->winId());
    if (targetXid == 0) return;

    static Display* s_dpy = nullptr;
    if (!s_dpy) s_dpy = XOpenDisplay(nullptr);
    if (!s_dpy) return;

    Window curFocus = 0;
    int revert = 0;
    XGetInputFocus(s_dpy, &curFocus, &revert);
    if (curFocus == targetXid) return;

    XErrorHandler prev = XSetErrorHandler(ignoreX11FocusError);
    XWindowAttributes attr{};
    if (XGetWindowAttributes(s_dpy, targetXid, &attr) && attr.map_state == IsViewable) {
        XSetInputFocus(s_dpy, targetXid, RevertToParent, CurrentTime);
        XFlush(s_dpy);
    }
    XSetErrorHandler(prev);
}

QSet<Window> DesktopShell::alreadyEmbeddedX11Windows() const {
    QSet<Window> s;
    for (auto* embed : m_x11Embeds) {
        if (embed && embed->embeddedWindowId() != 0) {
            s.insert(embed->embeddedWindowId());
        }
    }
    return s;
}

bool DesktopShell::isPidSharedByOtherEmbed(OSWindow* selfWin, pid_t pid) const {
    if (pid <= 1) return false;
    for (auto it = m_x11Embeds.constBegin(); it != m_x11Embeds.constEnd(); ++it) {
        if (it.key() == selfWin || !it.value()) continue;
        if (it.value()->attachedPid() == pid) return true;
    }
    return false;
}

void DesktopShell::scheduleEmbeddedX11Masks(bool restack) {
    if (m_x11Embeds.isEmpty() || !m_desktop) return;
    if (restack) m_x11NeedRestack = true;
    if (!m_x11MaskTimer) {
        m_x11MaskTimer = new QTimer(this);
        m_x11MaskTimer->setSingleShot(true);
        m_x11MaskTimer->setInterval(0);
        connect(m_x11MaskTimer, &QTimer::timeout, this, [this]() {
            bool doRestack = m_x11NeedRestack;
            m_x11NeedRestack = false;
            updateEmbeddedX11Masks(doRestack);
        });
    }
    if (!m_x11MaskTimer->isActive()) {
        m_x11MaskTimer->start();
    }
}

void DesktopShell::updateEmbeddedX11Masks(bool restack) {
    if (m_x11Embeds.isEmpty() || !m_desktop) return;
    const QObjectList& kids = m_desktop->children();

    const bool fullOverlayActive =
        (m_snipOverlay && m_snipOverlay->isVisible()) ||
        (m_shotFlash && m_shotFlash->isVisible()) ||
        (m_loginOverlay && m_loginOverlay->isVisible()) ||
        (m_bootScreen && m_bootScreen->isVisible());

    if (restack && !fullOverlayActive) {
        for (int i = 0; i < kids.size(); ++i) {
            auto* win = dynamic_cast<OSWindow*>(kids[i]);
            if (!win || win->isMinimized || !win->isVisible()) continue;
            auto* embed = m_x11Embeds.value(win, nullptr);
            if (embed && embed->isEmbedded()) {
                embed->raiseNativeWindow();
            }
        }
    }

    for (auto it = m_x11Embeds.begin(); it != m_x11Embeds.end(); ++it) {
        OSWindow* win = it.key();
        X11AppContainer* embed = it.value();
        if (!win || !embed) continue;

        const bool wantVis = !fullOverlayActive && !win->isMinimized && win->isVisible();
        const bool hadVis = m_x11LastVisible.contains(embed) && m_x11LastVisible.value(embed);
        if (!wantVis) {
            if (!m_x11LastVisible.contains(embed) || hadVis) {
                embed->setEmbeddedVisible(false);
                m_x11LastVisible.insert(embed, false);
            }
            continue;
        }
        if (!m_x11LastVisible.contains(embed) || !hadVis) {
            embed->syncPosition();
            embed->setEmbeddedVisible(true);
            m_x11LastVisible.insert(embed, true);
            m_x11LastClip.remove(embed);
        }

        QRegion vis(embed->rect());
        int winIdx = kids.indexOf(win);

        auto subtractWidget = [&](QWidget* occluder) {
            if (!occluder || !occluder->isVisible() || occluder == win) return;
            QPoint topLeft = embed->mapFrom(m_desktop, occluder->pos());
            QRect occRect(topLeft, occluder->size());
            if (occRect.intersects(embed->rect())) {
                vis -= occRect;
            }
        };

        for (int i = winIdx + 1; i < kids.size(); ++i) {
            if (auto* otherWin = dynamic_cast<OSWindow*>(kids[i])) {
                if (m_windows.contains(otherWin) && !otherWin->isMinimized && otherWin->isVisible()) {
                    subtractWidget(otherWin);
                }
            }
        }
        if (m_startMenu && m_startMenu->isVisible()) subtractWidget(m_startMenu);
        if (m_controlPopup && m_controlPopup->isVisible()) subtractWidget(m_controlPopup);
        if (m_taskbar && m_taskbar->isVisible()) subtractWidget(m_taskbar);
        if (m_sharePrompt && m_sharePrompt->isVisible()) subtractWidget(m_sharePrompt);
        if (m_shareNotif && m_shareNotif->isVisible()) subtractWidget(m_shareNotif);
        if (m_shareBar && m_shareBar->isVisible()) subtractWidget(m_shareBar);
        if (m_shotToast && m_shotToast->isVisible()) subtractWidget(m_shotToast);

        if (!m_x11LastClip.contains(embed) || m_x11LastClip.value(embed) != vis) {
            embed->setVisibleClipRegion(vis);
            m_x11LastClip.insert(embed, vis);
        }
    }
}

void DesktopShell::startX11WindowCatcher() {
    const bool isX11 = QGuiApplication::platformName().contains("xcb", Qt::CaseInsensitive)
                    || !qEnvironmentVariableIsEmpty("DISPLAY");
    if (!isX11 || m_x11CatcherTimer) return;

    m_knownX11Windows = X11AppContainer::snapshotTopLevelWindows();
    m_knownX11Windows.insert(static_cast<Window>(winId()));

    X11AppContainer::ensureX11EventMonitor();
    X11AppContainer::onRootMapNotify() = [this]() {
        pollExternalX11Windows();
    };

    m_x11CatcherTimer = new QTimer(this);
    connect(m_x11CatcherTimer, &QTimer::timeout, this, &DesktopShell::pollExternalX11Windows);
    m_x11CatcherTimer->start(450);
}

void DesktopShell::pollExternalX11Windows() {
    X11AppContainer::pruneDeadWindows(m_knownX11Windows);
    Window selfWin = static_cast<Window>(winId());
    m_knownX11Windows.insert(selfWin);
    if (m_pendingX11Launches > 0) return;
    QSet<Window> ignoreSet = m_knownX11Windows;
    QSet<pid_t> embeddedPids;
    ignoreSet.insert(selfWin);
    for (auto* embed : m_x11Embeds) {
        if (!embed) continue;
        if (embed->embeddedWindowId() != 0) {
            ignoreSet.insert(embed->embeddedWindowId());
        }
        if (embed->attachedPid() > 1) {
            embeddedPids.insert(embed->attachedPid());
        }
    }

    QVector<Window> fresh = X11AppContainer::findNewExternalWindows(selfWin, ignoreSet, embeddedPids);
    for (Window w : fresh) {
        m_knownX11Windows.insert(w);
        adoptExternalX11Window(w);
    }
}

void DesktopShell::adoptExternalX11Window(Window xid) {
    QString title = X11AppContainer::getWindowTitle(xid);
    if (title.isEmpty()) title = "X11 App";

    QSize nat = X11AppContainer::getWindowSize(xid);
    int w = (nat.width() >= 320 && nat.width() <= 1600) ? (nat.width() + 10) : 820;
    int h = (nat.height() >= 220 && nat.height() <= 1000) ? (nat.height() + 42) : 560;

    AppSpec spec{
        QString("x11:%1").arg(static_cast<qulonglong>(xid)),
        title,
        title.left(3).toUpper(),
        w, h,
        "Linux Apps",
        "#0ea5e9"
    };

    auto* win = createEmbeddedX11Window(spec);
    auto* embed = m_x11Embeds.value(win, nullptr);
    if (embed) {
        embed->attachToWindow(xid);
    }
    updateEmbeddedX11Masks();
}

OSWindow* DesktopShell::createEmbeddedX11Window(const AppSpec& spec, const AppOverrideConfig* ov,
                                                std::function<void()> onLaunchSettled) {
    AppSpec finalSpec = spec;
    if (ov && ov->winWidth >= 320) finalSpec.width = ov->winWidth;
    if (ov && ov->winHeight >= 240) finalSpec.height = ov->winHeight;

    auto* win = new OSWindow(finalSpec, m_theme, m_desktop);
    win->setCustomIconPath(resolveAppIconPath(finalSpec.id));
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

    auto* embed = new X11AppContainer(win->contentWidget());
    QPointer<OSWindow> safeWin(win);
    embed->onProcessExited = [safeWin]() {
        if (safeWin) safeWin->closeWindow();
    };
    embed->onEmbedded = [this, safeWin, onLaunchSettled]() {
        if (onLaunchSettled) onLaunchSettled();
        if (safeWin && m_x11Embeds.contains(safeWin)) {
            X11AppContainer* emb = m_x11Embeds.value(safeWin);
            Window xid = emb->embeddedWindowId();
            if (xid != 0) m_knownX11Windows.insert(xid);
            m_x11LastClip.remove(emb);
            m_x11LastVisible.remove(emb);
            emb->syncPosition();
        }
        updateEmbeddedX11Masks();
    };
    embed->onNativeFocus = [this, safeWin]() {
        if (safeWin && !safeWin->isMinimized && safeWin != m_activeWin) {
            safeWin->focusWindow();
        }
    };
    embed->onEarlyExitNoWindow = [this, safeWin, specId = finalSpec.id]() {
        if (!safeWin) return;
        for (OSWindow* existing : m_windows) {
            if (existing != safeWin && existing->spec.id == specId) {
                safeWin->closeWindow();
                existing->focusWindow();
                return;
            }
        }
    };
    contentLay->addWidget(embed);
    m_x11Embeds.insert(win, embed);

    auto* tbBtn = new QPushButton(finalSpec.name);
    tbBtn->setCursor(Qt::PointingHandCursor);
    connect(tbBtn, &QPushButton::clicked, this, [this, win]() {
        closeStartMenu();
        if (win->isMinimized) win->restore();
        else if (win == m_activeWin) win->minimize();
        else win->focusWindow();
    });
    m_taskbarAppsLayout->insertWidget(m_windows.size(), tbBtn);
    m_taskbarBtns.insert(win, tbBtn);

    win->onBeforeClose = [this, win, embed, onLaunchSettled]() {
        if (onLaunchSettled) onLaunchSettled();
        Window oldXid = embed->embeddedWindowId();
        if (oldXid != 0) m_knownX11Windows.remove(oldXid);
        bool killProc = !isPidSharedByOtherEmbed(win, embed->attachedPid());
        embed->stopAttached(killProc);
    };
    win->onVisibilityChanged = [this, embed](OSWindow*, bool) {
        if (embed) m_x11LastVisible.remove(embed);
        updateEmbeddedX11Masks();
    };
    win->onGeometryChanged = [this, embed](OSWindow*) {
        if (embed) embed->syncPosition();
        updateEmbeddedX11Masks(false);
    };
    win->onFocus = [this, embed](OSWindow* w) {
        m_activeWin = w;
        for (OSWindow* item : m_windows) item->setActiveStyle(item == w);
        if (m_taskbar) m_taskbar->raise();
        refreshTaskbarStyles();
        updateEmbeddedX11Masks();
        if (embed && embed->isEmbedded()) embed->focusNativeWindow();
    };
    win->onMinimize = [this](OSWindow* w) {
        if (m_activeWin == w) m_activeWin = nullptr;
        refreshTaskbarStyles();
        updateEmbeddedX11Masks();
        reclaimX11Focus(this);
    };
    win->onClose = [this, embed, onLaunchSettled](OSWindow* w) {
        if (onLaunchSettled) onLaunchSettled();
        Window oldXid = embed->embeddedWindowId();
        if (oldXid != 0) m_knownX11Windows.remove(oldXid);
        bool killProc = !isPidSharedByOtherEmbed(w, embed->attachedPid());
        m_x11Embeds.remove(w);
        m_x11LastClip.remove(embed);
        m_x11LastVisible.remove(embed);
        embed->stopAttached(killProc);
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
        if (m_activeWin) m_activeWin->setActiveStyle(true);
        refreshTaskbarStyles();
        updateEmbeddedX11Masks();
        if (!m_activeWin || !m_x11Embeds.contains(m_activeWin)) {
            reclaimX11Focus(this);
        }
    };

    m_windows.push_back(win);
    win->focusWindow();
    win->animateOpen();
    if (m_taskbar) m_taskbar->raise();
    updateEmbeddedX11Masks();
    return win;
}

void DesktopShell::openFileWithCustomCommand(const QString& filePath) {
    bool ok = false;
    QString cmd = QInputDialog::getText(
        this, "Open With Custom Command",
        "Command to open '" + QFileInfo(filePath).fileName() + "':",
        QLineEdit::Normal, "", &ok).trimmed();
    if (!ok || cmd.isEmpty()) return;

    AppSpec spec{
        "x11:custom_" + QFileInfo(cmd.split(' ', Qt::SkipEmptyParts).first()).fileName(),
        QFileInfo(cmd.split(' ', Qt::SkipEmptyParts).first()).fileName(),
        "APP", 920, 620, "Utilities", "#0ea5e9"
    };
    AppOverrideConfig ov;
    ov.startupCommand = cmd;
    ov.embedInOS = true;
    launchCustomCommandApp(spec, ov, filePath);
}

QString DesktopShell::resolveShellBinary() {
    QString prefix = qEnvironmentVariable("PREFIX");
    if (!prefix.isEmpty()) {
        QString termuxSh = QDir(prefix).filePath("bin/sh");
        if (QFileInfo(termuxSh).isExecutable()) return termuxSh;
    }
    if (QFileInfo("/bin/sh").isExecutable()) return "/bin/sh";
    if (QFileInfo("/system/bin/sh").isExecutable()) return "/system/bin/sh";
    return "sh";
}

QString DesktopShell::appLogPathFor(const QString& appId) const {
    if (appId.startsWith("linux:")) {
        return QDir(OSPath::sandboxRoot()).filePath(".appdata/" + appId.mid(6) + "/last_launch.log");
    }
    if (appId.startsWith("termux:") || appId.startsWith("x11:") || m_appOverrides.contains(appId)) {
        QString safeId = TAppPackage::sanitizeId(appId);
        return QDir(OSPath::sandboxRoot()).filePath(".appdata/" + safeId + "/last_launch.log");
    }
    return {};
}

std::function<void()> DesktopShell::beginPendingX11Launch() {
    ++m_pendingX11Launches;
    auto released = std::make_shared<bool>(false);
    auto releaseFn = [this, released]() {
        if (*released) return;
        *released = true;
        m_pendingX11Launches = qMax(0, m_pendingX11Launches - 1);
    };
    QTimer::singleShot(12000, this, releaseFn);
    return releaseFn;
}

void DesktopShell::launchCustomCommandApp(const AppSpec& spec, const AppOverrideConfig& ov, const QString& fileArg) {
    QString cmd = ov.startupCommand.trimmed();
    if (!ov.extraArgs.trimmed().isEmpty()) cmd += " " + ov.extraArgs.trimmed();
    if (!fileArg.isEmpty()) {
        QString quoted = fileArg;
        quoted.replace("'", "'\\''");
        cmd += " '" + quoted + "'";
    }

    QString display = qEnvironmentVariable("DISPLAY");
    if (display.isEmpty()) display = ":0";
    qputenv("DISPLAY", display.toUtf8());
    qputenv("QT_QPA_PLATFORM", "xcb");
    qputenv("GDK_BACKEND", "x11");

    QProcessEnvironment penv = QProcessEnvironment::systemEnvironment();
    penv.insert("DISPLAY", display);
    penv.insert("QT_QPA_PLATFORM", "xcb");
    penv.insert("GDK_BACKEND", "x11");
    for (const QString& tok : ov.envVars.split(' ', Qt::SkipEmptyParts)) {
        int eq = tok.indexOf('=');
        if (eq > 0) penv.insert(tok.left(eq), tok.mid(eq + 1));
    }

    const bool hasShellOps = cmd.contains("&&") || cmd.contains("||") || cmd.contains(';') || cmd.contains('|');
    const QStringList cmdTokens = cmd.split(' ', Qt::SkipEmptyParts);
    const bool hasLeadingEnv = !cmdTokens.isEmpty() && cmdTokens.first().contains('=');
    QString fullShellCmd = (hasShellOps || hasLeadingEnv) ? cmd : ("exec " + cmd);

    QString logPath = appLogPathFor(spec.id);
    if (!logPath.isEmpty()) {
        QDir().mkpath(QFileInfo(logPath).absolutePath());
    }

    const bool canEmbedX11 = ov.embedInOS &&
        (QGuiApplication::platformName().contains("xcb", Qt::CaseInsensitive)
         || !qEnvironmentVariableIsEmpty("DISPLAY"));

    QSet<Window> preLaunch = canEmbedX11 ? X11AppContainer::snapshotTopLevelWindows() : QSet<Window>{};

    QProcess proc;
    proc.setProgram(resolveShellBinary());
    proc.setArguments({"-c", fullShellCmd});
    proc.setProcessEnvironment(penv);
    proc.setWorkingDirectory(OSPath::activeHome(m_theme.sandboxMode));
    if (!logPath.isEmpty()) {
        proc.setStandardOutputFile(logPath, QIODevice::Truncate);
        proc.setStandardErrorFile(logPath, QIODevice::Append);
    }

    std::function<void()> releasePending = canEmbedX11 ? beginPendingX11Launch() : nullptr;
    qint64 pid = 0;
    bool ok = proc.startDetached(&pid);
    if (!ok || pid <= 0) {
        if (releasePending) releasePending();
        QMessageBox::warning(this, "Launch Failed", "Could not start custom command:\n" + cmd);
        return;
    }

    if (!canEmbedX11) return;

    AppSpec embedSpec = spec;
    if (!embedSpec.id.startsWith("x11:") && !embedSpec.id.startsWith("linux:") && !embedSpec.id.startsWith("termux:")) {
        embedSpec.id = "x11:" + spec.id;
    }
    OSWindow* win = createEmbeddedX11Window(embedSpec, &ov, releasePending);
    if (auto* embed = m_x11Embeds.value(win, nullptr)) {
        embed->attachToPid(static_cast<pid_t>(pid), preLaunch, alreadyEmbeddedX11Windows());
    }
}

void DesktopShell::runAutostartApps() {
    for (auto it = m_appOverrides.constBegin(); it != m_appOverrides.constEnd(); ++it) {
        if (it.value().autostart) {
            QString id = it.key();
            QTimer::singleShot(300, this, [this, id]() {
                launchApp(findAppSpec(id));
            });
        }
    }
}

void DesktopShell::scanTermuxApps() {
    m_termuxApps.clear();
    QString prefix = qEnvironmentVariable("PREFIX");
    if (prefix.isEmpty() && qEnvironmentVariableIsSet("TERMUX_VERSION")) {
        prefix = "/data/data/com.termux/files/usr";
    }
    if (prefix.isEmpty()) return;

    QDir appsDir(QDir(prefix).filePath("share/applications"));
    if (!appsDir.exists()) return;

    for (const QFileInfo& fi : appsDir.entryInfoList(QStringList{"*.desktop"}, QDir::Files, QDir::Name)) {
        QString name, execLine, iconName, cats;
        if (!LinuxAppPackage::parseDesktopFile(fi.absoluteFilePath(), name, execLine, iconName, cats)) {
            continue;
        }
        QStringList tokens = execLine.split(' ', Qt::SkipEmptyParts);
        QString binToken;
        for (const QString& tok : tokens) {
            if (tok.startsWith('%')) continue;
            if (tok.contains('=')) continue;
            binToken = tok;
            break;
        }
        binToken.remove('"');
        if (binToken.isEmpty()) continue;

        QString resolvedBin = binToken;
        if (!QDir::isAbsolutePath(resolvedBin)) {
            QString cand = QDir(prefix).filePath("bin/" + binToken);
            if (QFileInfo::exists(cand)) resolvedBin = cand;
            else resolvedBin = QStandardPaths::findExecutable(binToken);
        }
        if (resolvedBin.isEmpty() || !QFileInfo::exists(resolvedBin)) continue;

        LinuxAppManifest m;
        m.id = fi.completeBaseName();
        m.name = name.isEmpty() ? fi.completeBaseName() : name;
        m.version = "Termux";
        m.category = LinuxAppPackage::mapCategory(cats);
        m.type = "termux";
        m.appDir = QDir(prefix).filePath("bin");
        m.execRel = QFileInfo(resolvedBin).fileName();
        m.iconPath = LinuxAppPackage::findBestIcon(prefix, iconName);
        m.iconCode = m.name.left(3).toUpper();
        m.iconColor = "#10b981";
        m.installDir = resolvedBin;
        m_termuxApps.push_back(m);
    }
}

void DesktopShell::launchTermuxApp(const LinuxAppManifest& m, const QString& fileArg) {
    QString display = qEnvironmentVariable("DISPLAY");
    if (display.isEmpty()) display = ":0";
    qputenv("DISPLAY", display.toUtf8());
    qputenv("QT_QPA_PLATFORM", "xcb");
    qputenv("GDK_BACKEND", "x11");

    QString prefix = qEnvironmentVariable("PREFIX");
    if (prefix.isEmpty()) prefix = "/data/data/com.termux/files/usr";
    QString curLd = qEnvironmentVariable("LD_LIBRARY_PATH");
    QString termuxLib = QDir(prefix).filePath("lib");
    if (!curLd.split(':', Qt::SkipEmptyParts).contains(termuxLib)) {
        qputenv("LD_LIBRARY_PATH",
                (curLd.isEmpty() ? termuxLib : (termuxLib + ":" + curLd)).toUtf8());
    }

    const bool canEmbedX11 = QGuiApplication::platformName().contains("xcb", Qt::CaseInsensitive)
                          || !qEnvironmentVariableIsEmpty("DISPLAY");
    QSet<Window> preLaunchWindows = canEmbedX11
        ? X11AppContainer::snapshotTopLevelWindows()
        : QSet<Window>{};

    QString binPath = QFileInfo::exists(m.installDir)
        ? m.installDir
        : QDir(m.appDir).filePath(m.execRel);

    AppOverrideConfig ov = m_appOverrides.value("termux:" + m.id);
    QStringList args = ov.extraArgs.split(' ', Qt::SkipEmptyParts);
    if (!fileArg.isEmpty()) args.append(fileArg);
    const bool wantEmbed = canEmbedX11 && ov.embedInOS;

    QProcess proc;
    proc.setProgram(binPath);
    proc.setArguments(args);
    proc.setWorkingDirectory(OSPath::activeHome(m_theme.sandboxMode));

    QProcessEnvironment penv = QProcessEnvironment::systemEnvironment();
    penv.insert("DISPLAY", display);
    penv.insert("QT_QPA_PLATFORM", "xcb");
    penv.insert("GDK_BACKEND", "x11");
    for (const QString& tok : ov.envVars.split(' ', Qt::SkipEmptyParts)) {
        int eq = tok.indexOf('=');
        if (eq > 0) penv.insert(tok.left(eq), tok.mid(eq + 1));
    }
    proc.setProcessEnvironment(penv);

    QString logPath = appLogPathFor("termux:" + m.id);
    if (!logPath.isEmpty()) {
        QDir().mkpath(QFileInfo(logPath).absolutePath());
        proc.setStandardOutputFile(logPath, QIODevice::Truncate);
        proc.setStandardErrorFile(logPath, QIODevice::Append);
    }

    std::function<void()> releasePending = wantEmbed ? beginPendingX11Launch() : nullptr;
    qint64 childPid = 0;
    bool started = proc.startDetached(&childPid);
    if (!started || childPid <= 0) {
        if (releasePending) releasePending();
        return;
    }
    if (!wantEmbed) return;

    AppSpec spec{
        "termux:" + m.id,
        m.name,
        m.iconCode.isEmpty() ? m.name.left(3).toUpper() : m.iconCode,
        960, 640,
        m.category.isEmpty() ? "Utilities" : m.category,
        m.iconColor.isEmpty() ? "#10b981" : m.iconColor
    };

    OSWindow* win = createEmbeddedX11Window(spec, &ov, releasePending);
    if (auto* embed = m_x11Embeds.value(win, nullptr)) {
        embed->attachToPid(static_cast<pid_t>(childPid), preLaunchWindows, alreadyEmbeddedX11Windows());
    }
}

void DesktopShell::launchLinuxApp(const LinuxAppManifest& m, const QString& fileArg) {
    QString tosRoot = OSPath::sandboxRoot();
    QString appData = QDir(tosRoot).filePath(".appdata/" + m.id);
    QDir().mkpath(appData);

    auto ensureExecutable = [](const QString& path) {
        if (QFileInfo::exists(path)) {
            QFile::setPermissions(path,
                QFile::permissions(path) | QFileDevice::ExeOwner | QFileDevice::ExeUser);
        }
    };
    ensureExecutable(QDir(m.appDir).filePath(m.execRel));
    ensureExecutable(QDir(m.appDir).filePath("AppRun"));
    ensureExecutable(QDir(m.appDir).filePath("squashfs-root/AppRun"));

    const bool canEmbedX11 = QGuiApplication::platformName().contains("xcb", Qt::CaseInsensitive)
                          || !qEnvironmentVariableIsEmpty("DISPLAY");

    QSet<Window> preLaunchWindows;
    if (canEmbedX11) {
        qputenv("QT_QPA_PLATFORM", "xcb");
        qputenv("GDK_BACKEND", "x11");
        preLaunchWindows = X11AppContainer::snapshotTopLevelWindows();
    }

    QByteArray idB   = m.id.toUtf8();
    QByteArray dirB  = m.appDir.toUtf8();
    QByteArray execB = m.execRel.toUtf8();
    QByteArray rootB = tosRoot.toUtf8();
    QByteArray dataB = appData.toUtf8();

    AppOverrideConfig ov = m_appOverrides.value("linux:" + m.id);

    TosContainerConfig cfg{};
    cfg.app_id          = idB.constData();
    cfg.app_dir         = dirB.constData();
    cfg.exec_rel        = execB.constData();
    cfg.tos_space_dir   = rootB.constData();
    cfg.appdata_dir     = dataB.constData();
    cfg.is_deb_overlay  = (m.type == "deb") ? 1 : 0;
    cfg.enable_seccomp  = 1;
    cfg.enable_network  = ov.enableNetwork ? 1 : 0;
    cfg.ipc_memfd       = m_uapiIpc.fd;
    cfg.enable_landlock = ov.enableLandlock ? 1 : 0;
    QVector<QPair<QByteArray, QPair<bool, QByteArray>>> savedEnv;
    for (const QString& tok : ov.envVars.split(' ', Qt::SkipEmptyParts)) {
        int eq = tok.indexOf('=');
        if (eq > 0) {
            QByteArray k = tok.left(eq).toUtf8();
            bool existed = qEnvironmentVariableIsSet(k.constData());
            savedEnv.push_back({k, {existed, existed ? qgetenv(k.constData()) : QByteArray()}});
            qputenv(k.constData(), tok.mid(eq + 1).toUtf8());
        }
    }

    if (!fileArg.isEmpty()) qputenv("TOS_LAUNCH_FILE", fileArg.toUtf8());
    else qunsetenv("TOS_LAUNCH_FILE");

    char errBuf[256] = {0};
    pid_t pid = tos_container_launch(&cfg, errBuf, sizeof(errBuf));
    qunsetenv("TOS_LAUNCH_FILE");
    for (const auto& entry : savedEnv) {
        if (entry.second.first) qputenv(entry.first.constData(), entry.second.second);
        else qunsetenv(entry.first.constData());
    }
    if (pid <= 0) {
        QMessageBox::critical(this, "Sandboxed Launch Failed",
            QString("Failed to launch %1 in T OS container:\n%2")
                .arg(m.name, QString::fromUtf8(errBuf)));
        return;
    }

    if (!canEmbedX11 || !ov.embedInOS) {
        return;
    }

    auto releasePending = beginPendingX11Launch();
    AppSpec spec{
        "linux:" + m.id,
        m.name,
        m.iconCode.isEmpty() ? m.name.left(3).toUpper() : m.iconCode,
        960, 640,
        m.category.isEmpty() ? "Utilities" : m.category,
        m.iconColor.isEmpty() ? "#f97316" : m.iconColor
    };

    OSWindow* win = createEmbeddedX11Window(spec, &ov, releasePending);
    if (auto* embed = m_x11Embeds.value(win, nullptr)) {
        embed->attachToPid(pid, preLaunchWindows, alreadyEmbeddedX11Windows());
    }
}
