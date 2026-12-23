#include "Desktop.hpp"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QApplication>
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
    if (m_x11Embeds.isEmpty() && !isStandaloneOS()) return;
    if (QApplication::activePopupWidget()) return;
    if (targetWin && m_taskbar && targetWin->window() == m_taskbar) return;
    QWidget* top = (targetWin && targetWin->window()) ? targetWin->window() : static_cast<QWidget*>(this);
    if (QWidget* modal = QApplication::activeModalWidget(); modal && modal->isVisible()) {
        QWidget* mw = modal->window();
        if (mw && mw->isVisible() && top != mw) top = mw;
    }
    if (!top || !top->isVisible()) top = this;
    Window xid = static_cast<Window>(top->winId());
    if (xid == 0) return;

    Display* dpy = X11AppContainer::sharedDisplay();
    if (!dpy) return;

    Window cur = 0;
    int rev = 0;
    XGetInputFocus(dpy, &cur, &rev);
    if (cur == xid) return;

    XErrorHandler prev = XSetErrorHandler(ignoreX11FocusError);
    XWindowAttributes attr{};
    if (XGetWindowAttributes(dpy, xid, &attr) && attr.map_state == IsViewable) {
        XSetInputFocus(dpy, xid, RevertToParent, CurrentTime);
        XFlush(dpy);
    }
    XSetErrorHandler(prev);
}

QSet<Window> DesktopShell::alreadyEmbeddedX11Windows() const {
    QSet<Window> s;
    for (auto* emb : m_x11Embeds) {
        if (emb && emb->embeddedWindowId() != 0) s.insert(emb->embeddedWindowId());
    }
    return s;
}

bool DesktopShell::isPidSharedByOtherEmbed(OSWindow* selfWin, pid_t pid) const {
    if (pid <= 1) return false;
    for (auto it = m_x11Embeds.constBegin(); it != m_x11Embeds.constEnd(); ++it) {
        if (it.key() != selfWin && it.value() && it.value()->attachedPid() == pid) return true;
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
    if (!m_x11MaskTimer->isActive()) m_x11MaskTimer->start();
}

void DesktopShell::updateEmbeddedX11Masks(bool restack) {
    if (isStandaloneOS()) return;
    if (m_x11Embeds.isEmpty() || !m_desktop) return;
    const QObjectList& kids = m_desktop->children();

    const bool fullOverlay =
        (m_snipOverlay && m_snipOverlay->isVisible()) ||
        (m_shotFlash && m_shotFlash->isVisible()) ||
        (m_loginOverlay && m_loginOverlay->isVisible()) ||
        (m_bootScreen && m_bootScreen->isVisible());

    if (restack && !fullOverlay) {
        for (int i = 0; i < kids.size(); ++i) {
            auto* win = dynamic_cast<OSWindow*>(kids[i]);
            if (!win || win->isMinimized || !win->isVisible()) continue;
            if (auto* emb = m_x11Embeds.value(win, nullptr); emb && emb->isEmbedded()) emb->raiseNativeWindow();
        }
    }

    for (auto it = m_x11Embeds.begin(); it != m_x11Embeds.end(); ++it) {
        OSWindow* win = it.key();
        X11AppContainer* emb = it.value();
        if (!win || !emb) continue;

        bool wantVis = !fullOverlay && !win->isMinimized && win->isVisible();
        bool hadVis = m_x11LastVisible.contains(emb) && m_x11LastVisible.value(emb);
        if (!wantVis) {
            if (!m_x11LastVisible.contains(emb) || hadVis) {
                emb->setEmbeddedVisible(false);
                m_x11LastVisible.insert(emb, false);
            }
            continue;
        }
        if (!m_x11LastVisible.contains(emb) || !hadVis) {
            emb->syncPosition();
            emb->setEmbeddedVisible(true);
            m_x11LastVisible.insert(emb, true);
            m_x11LastClip.remove(emb);
        }

        QRegion vis(emb->rect());
        int winIdx = kids.indexOf(win);

        auto clipOut = [&](QWidget* occ) {
            if (!occ || !occ->isVisible() || occ == win) return;
            QRect r(emb->mapFrom(m_desktop, occ->pos()), occ->size());
            if (r.intersects(emb->rect())) vis -= r;
        };

        for (int i = winIdx + 1; i < kids.size(); ++i) {
            if (auto* ow = dynamic_cast<OSWindow*>(kids[i])) {
                if (m_windows.contains(ow) && !ow->isMinimized && ow->isVisible()) clipOut(ow);
            }
        }
        for (QWidget* ov : QList<QWidget*>{m_startMenu, m_controlPopup, m_taskbar, m_sharePrompt, m_shareNotif, m_shareBar, m_shotToast}) {
            clipOut(ov);
        }

        if (!m_x11LastClip.contains(emb) || m_x11LastClip.value(emb) != vis) {
            emb->setVisibleClipRegion(vis);
            m_x11LastClip.insert(emb, vis);
        }
    }
}

void DesktopShell::startX11WindowCatcher() {
    bool isX11 = QGuiApplication::platformName().contains("xcb", Qt::CaseInsensitive)
              || !qEnvironmentVariableIsEmpty("DISPLAY");
    if (!isX11 || m_x11CatcherTimer) return;

    m_knownX11Windows = X11AppContainer::snapshotTopLevelWindows();
    m_knownX11Windows.insert(static_cast<Window>(winId()));

    X11AppContainer::ensureX11EventMonitor();
    X11AppContainer::onRootMapNotify() = [this]() { pollExternalX11Windows(); };
    X11AppContainer::onHostButtonPress() = [this](Window hostXid) {
        for (auto it = m_x11Embeds.begin(); it != m_x11Embeds.end(); ++it) {
            if (it.value() && it.value()->hostWindowId() == hostXid) {
                if (OSWindow* w = it.key(); w && !w->isMinimized) w->focusWindow();
                break;
            }
        }
    };

    m_x11CatcherTimer = new QTimer(this);
    connect(m_x11CatcherTimer, &QTimer::timeout, this, &DesktopShell::pollExternalX11Windows);
    m_x11CatcherTimer->start(450);
}

void DesktopShell::pollExternalX11Windows() {
    X11AppContainer::pruneDeadWindows(m_knownX11Windows);
    Window self = static_cast<Window>(winId());
    m_knownX11Windows.insert(self);
    if (m_pendingX11Launches > 0) return;

    QSet<Window> ignore = m_knownX11Windows;
    QSet<pid_t> pids;
    for (auto* emb : m_x11Embeds) {
        if (!emb) continue;
        if (emb->embeddedWindowId() != 0) ignore.insert(emb->embeddedWindowId());
        if (emb->attachedPid() > 1) pids.insert(emb->attachedPid());
    }

    for (Window w : X11AppContainer::findNewExternalWindows(self, ignore, pids)) {
        m_knownX11Windows.insert(w);
        adoptExternalX11Window(w);
    }
}

void DesktopShell::adoptExternalX11Window(Window xid) {
    QString title = sanitizeSingleLine(X11AppContainer::getWindowTitle(xid), 64);
    if (title.isEmpty()) title = "X11 App";

    QSize nat = X11AppContainer::getWindowSize(xid);
    int w = (nat.width() >= 120 && nat.width() <= 1600) ? qMax(320, nat.width() + 10) : 820;
    int h = (nat.height() >= 80 && nat.height() <= 1000) ? qMax(220, nat.height() + 42) : 560;

    AppSpec spec{
        QString("x11:%1").arg(static_cast<qulonglong>(xid)),
        title, title.left(3).toUpper(), w, h, "Linux Apps", "#0ea5e9"
    };

    OSWindow* win = createEmbeddedX11Window(spec);
    if (auto* emb = m_x11Embeds.value(win, nullptr)) emb->attachToWindow(xid);
    updateEmbeddedX11Masks();
}

OSWindow* DesktopShell::createEmbeddedX11Window(const AppSpec& spec, const AppOverrideConfig* ov,
                                                std::function<void()> onLaunchSettled) {
    AppSpec s = spec;
    if (ov && ov->winWidth >= 320) s.width = ov->winWidth;
    if (ov && ov->winHeight >= 240) s.height = ov->winHeight;

    auto* win = new OSWindow(s, m_theme, windowHostParent());
    win->setCustomIconPath(resolveAppIconPath(s.id));
    win->sharedBackdropProvider = [this]() -> const QPixmap* { return &m_blurredBackdrop; };
    win->workAreaProvider = [this]() { return desktopWorkArea(); };
    placeWindow(win, 140, 30, 360, 260);

    auto* lay = new QVBoxLayout(win->contentWidget());
    lay->setContentsMargins(0, 0, 0, 0);

    auto* emb = new X11AppContainer(win->contentWidget());
    QPointer<OSWindow> safeWin(win);
    emb->onProcessExited = [safeWin]() { if (safeWin) safeWin->closeWindow(); };
    emb->onEmbedded = [this, safeWin, onLaunchSettled]() {
        if (onLaunchSettled) onLaunchSettled();
        if (safeWin && m_x11Embeds.contains(safeWin)) {
            X11AppContainer* e = m_x11Embeds.value(safeWin);
            if (Window xid = e->embeddedWindowId(); xid != 0) m_knownX11Windows.insert(xid);
            m_x11LastClip.remove(e);
            m_x11LastVisible.remove(e);
            e->syncPosition();
            if (isStandaloneOS()) {
                e->setClickToFocusArmed(safeWin != m_activeWin);
                syncStandaloneWindowLayers(m_activeWin);
                if (safeWin == m_activeWin) e->focusNativeWindow();
            }
        }
        if (!isStandaloneOS()) updateEmbeddedX11Masks();
    };
    emb->onNativeFocus = [this, safeWin]() {
        if (safeWin && !safeWin->isMinimized && safeWin != m_activeWin) safeWin->focusWindow();
    };
    emb->onEarlyExitNoWindow = [this, safeWin, specId = s.id]() {
        if (!safeWin) return;
        for (OSWindow* ex : m_windows) {
            if (ex != safeWin && ex->spec.id == specId) {
                safeWin->closeWindow();
                ex->focusWindow();
                return;
            }
        }
    };
    lay->addWidget(emb);
    m_x11Embeds.insert(win, emb);

    wireWindow(win, emb, onLaunchSettled);
    return win;
}

void DesktopShell::openFileWithCustomCommand(const QString& filePath) {
    bool ok = false;
    QString cmd = QInputDialog::getText(
        this, "Open With",
        "Command for '" + sanitizeSingleLine(QFileInfo(filePath).fileName(), 48) + "':",
        QLineEdit::Normal, "", &ok).trimmed();
    if (!ok || cmd.isEmpty()) return;

    QString bin = QFileInfo(cmd.split(' ', Qt::SkipEmptyParts).first()).fileName();
    AppSpec spec{"x11:custom_" + bin, bin, "APP", 920, 620, "Utilities", "#0ea5e9"};
    AppOverrideConfig ov;
    ov.startupCommand = cmd;
    ov.embedInOS = true;
    launchCustomCommandApp(spec, ov, filePath);
}

QString DesktopShell::resolveShellBinary() {
    QString prefix = qEnvironmentVariable("PREFIX");
    if (!prefix.isEmpty()) {
        QString sh = QDir(prefix).filePath("bin/sh");
        if (QFileInfo(sh).isExecutable()) return sh;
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
        return QDir(OSPath::sandboxRoot()).filePath(".appdata/" + TAppPackage::sanitizeId(appId) + "/last_launch.log");
    }
    return {};
}

std::function<void()> DesktopShell::beginPendingX11Launch() {
    ++m_pendingX11Launches;
    auto done = std::make_shared<bool>(false);
    auto release = [this, done]() {
        if (*done) return;
        *done = true;
        m_pendingX11Launches = qMax(0, m_pendingX11Launches - 1);
    };
    QTimer::singleShot(12000, this, release);
    return release;
}

void DesktopShell::launchCustomCommandApp(const AppSpec& spec, const AppOverrideConfig& ov, const QString& fileArg) {
    QString cmd = ov.startupCommand.trimmed();
    if (!ov.extraArgs.trimmed().isEmpty()) cmd += " " + ov.extraArgs.trimmed();
    if (!fileArg.isEmpty()) {
        QString q = fileArg;
        q.replace("'", "'\\''");
        cmd += " '" + q + "'";
    }

    QString disp = qEnvironmentVariable("DISPLAY");
    if (disp.isEmpty()) disp = ":0";
    qputenv("DISPLAY", disp.toUtf8());
    qputenv("QT_QPA_PLATFORM", "xcb");
    qputenv("GDK_BACKEND", "x11");

    QProcessEnvironment penv = QProcessEnvironment::systemEnvironment();
    penv.insert("DISPLAY", disp);
    penv.insert("QT_QPA_PLATFORM", "xcb");
    penv.insert("GDK_BACKEND", "x11");
    for (const QString& tok : ov.envVars.split(' ', Qt::SkipEmptyParts)) {
        int eq = tok.indexOf('=');
        if (eq > 0) penv.insert(tok.left(eq), tok.mid(eq + 1));
    }

    bool shellOps = cmd.contains("&&") || cmd.contains("||") || cmd.contains(';') || cmd.contains('|');
    QStringList toks = cmd.split(' ', Qt::SkipEmptyParts);
    bool leadEnv = !toks.isEmpty() && toks.first().contains('=');
    QString shCmd = (shellOps || leadEnv) ? cmd : ("exec " + cmd);

    QString logPath = appLogPathFor(spec.id);
    if (!logPath.isEmpty()) QDir().mkpath(QFileInfo(logPath).absolutePath());

    bool canEmbed = ov.embedInOS &&
        (QGuiApplication::platformName().contains("xcb", Qt::CaseInsensitive) || !qEnvironmentVariableIsEmpty("DISPLAY"));
    QSet<Window> pre = canEmbed ? X11AppContainer::snapshotTopLevelWindows() : QSet<Window>{};

    QProcess proc;
    proc.setProgram(resolveShellBinary());
    proc.setArguments({"-c", shCmd});
    proc.setProcessEnvironment(penv);
    proc.setWorkingDirectory(OSPath::activeHome(m_theme.sandboxMode));
    if (!logPath.isEmpty()) {
        proc.setStandardOutputFile(logPath, QIODevice::Truncate);
        proc.setStandardErrorFile(logPath, QIODevice::Append);
    }

    auto release = canEmbed ? beginPendingX11Launch() : nullptr;
    qint64 pid = 0;
    if (!proc.startDetached(&pid) || pid <= 0) {
        if (release) release();
        QMessageBox::warning(this, "Launch Failed", "Could not start command:\n" + sanitizeSingleLine(cmd, 120));
        return;
    }
    if (!canEmbed) return;

    AppSpec s = spec;
    if (!s.id.startsWith("x11:") && !s.id.startsWith("linux:") && !s.id.startsWith("termux:")) s.id = "x11:" + spec.id;
    OSWindow* win = createEmbeddedX11Window(s, &ov, release);
    if (auto* emb = m_x11Embeds.value(win, nullptr)) {
        emb->attachToPid(static_cast<pid_t>(pid), pre, alreadyEmbeddedX11Windows());
    }
}

void DesktopShell::runAutostartApps() {
    for (auto it = m_appOverrides.constBegin(); it != m_appOverrides.constEnd(); ++it) {
        if (!it.value().autostart) continue;
        QString id = it.key();
        QTimer::singleShot(300, this, [this, id]() {
            if (hasAppSpec(id)) launchApp(findAppSpec(id));
        });
    }
}

void DesktopShell::scanTermuxApps() {
    m_termuxApps.clear();
    QString prefix = qEnvironmentVariable("PREFIX");
    if (prefix.isEmpty() && qEnvironmentVariableIsSet("TERMUX_VERSION")) {
        prefix = "/data/data/com.termux/files/usr";
    }

    QList<QPair<QString, QString>> scanRoots;
    if (!prefix.isEmpty()) {
        scanRoots.push_back({prefix, QDir(prefix).filePath("share/applications")});
    } else {
        scanRoots.push_back({"/usr", "/usr/share/applications"});
        scanRoots.push_back({"/usr/local", "/usr/local/share/applications"});
        scanRoots.push_back({QDir::home().filePath(".local"), QDir::home().filePath(".local/share/applications")});
    }

    QSet<QString> seen;
    for (const auto& pair : scanRoots) {
        QDir appsDir(pair.second);
        if (!appsDir.exists()) continue;

        for (const QFileInfo& fi : appsDir.entryInfoList(QStringList{"*.desktop"}, QDir::Files, QDir::Name)) {
            QString baseId = fi.completeBaseName();
            if (seen.contains(baseId)) continue;

            bool skip = false;
            {
                QFile df(fi.absoluteFilePath());
                if (df.open(QIODevice::ReadOnly | QIODevice::Text)) {
                    bool inMain = false;
                    while (!df.atEnd()) {
                        QString line = QString::fromUtf8(df.readLine()).trimmed();
                        if (line.isEmpty() || line.startsWith('#')) continue;
                        if (line.startsWith('[')) {
                            inMain = (line == "[Desktop Entry]");
                            continue;
                        }
                        if (!inMain) continue;
                        if (line.compare("NoDisplay=true", Qt::CaseInsensitive) == 0 ||
                            line.compare("Hidden=true", Qt::CaseInsensitive) == 0 ||
                            line.compare("Terminal=true", Qt::CaseInsensitive) == 0) {
                            skip = true;
                            break;
                        }
                    }
                }
            }
            if (skip) continue;

            QString name, execLine, iconName, cats;
            if (!LinuxAppPackage::parseDesktopFile(fi.absoluteFilePath(), name, execLine, iconName, cats)) continue;

            QString binTok;
            for (const QString& tok : execLine.split(' ', Qt::SkipEmptyParts)) {
                if (tok.startsWith('%') || tok.contains('=')) continue;
                QString clean = tok;
                clean.remove('"');
                if (clean == "env" || clean == "/usr/bin/env") continue;
                binTok = clean;
                break;
            }
            binTok.remove('"');
            if (binTok.isEmpty()) continue;

            QString binBase = QFileInfo(binTok).fileName().toLower();
            if (binBase == "cppos" || binBase == "tos-session") continue;

            QString resolved = binTok;
            if (!QDir::isAbsolutePath(resolved)) {
                QString cand = QDir(pair.first).filePath("bin/" + binTok);
                resolved = QFileInfo::exists(cand) ? cand : QStandardPaths::findExecutable(binTok);
            }
            if (resolved.isEmpty() || !QFileInfo::exists(resolved)) continue;

            seen.insert(baseId);
            LinuxAppManifest m;
            m.id = baseId;
            m.name = name.isEmpty() ? baseId : name;
            m.version = prefix.isEmpty() ? "System" : "Termux";
            m.category = LinuxAppPackage::mapCategory(cats);
            m.type = prefix.isEmpty() ? "system" : "termux";
            m.appDir = QFileInfo(resolved).absolutePath();
            m.execRel = QFileInfo(resolved).fileName();
            if (!iconName.isEmpty() && QFileInfo::exists(iconName) && QFileInfo(iconName).isFile()) {
                m.iconPath = iconName;
            }
            if (m.iconPath.isEmpty() && !iconName.isEmpty()) {
                for (const QString& sub : QStringList{
                        "share/icons/hicolor/scalable/apps", "share/icons/hicolor/128x128/apps",
                        "share/icons/hicolor/64x64/apps", "share/icons/hicolor/48x48/apps",
                        "share/pixmaps"}) {
                    for (const QString& ext : QStringList{".svg", ".png", ".xpm"}) {
                        QString p = QDir(pair.first).filePath(sub + "/" + iconName + ext);
                        if (QFileInfo::exists(p) && QFileInfo(p).isFile()) { m.iconPath = p; break; }
                    }
                    if (!m.iconPath.isEmpty()) break;
                }
            }
            if (m.iconPath.isEmpty() && !iconName.isEmpty()) {
                for (const QString& ext : QStringList{".png", ".svg", ".xpm"}) {
                    QString p = "/usr/share/pixmaps/" + iconName + ext;
                    if (QFileInfo::exists(p)) { m.iconPath = p; break; }
                }
            }
            m.iconCode = m.name.left(3).toUpper();
            m.iconColor = "#10b981";
            m.installDir = resolved;
            m_termuxApps.push_back(m);
        }
    }
}

void DesktopShell::launchTermuxApp(const LinuxAppManifest& m, const QString& fileArg) {
    QString disp = qEnvironmentVariable("DISPLAY");
    if (disp.isEmpty()) disp = ":0";
    qputenv("DISPLAY", disp.toUtf8());
    qputenv("QT_QPA_PLATFORM", "xcb");
    qputenv("GDK_BACKEND", "x11");

    QString prefix = qEnvironmentVariable("PREFIX");
    if (!prefix.isEmpty() || qEnvironmentVariableIsSet("TERMUX_VERSION")) {
        if (prefix.isEmpty()) prefix = "/data/data/com.termux/files/usr";
        QString curLd = qEnvironmentVariable("LD_LIBRARY_PATH");
        QString tlib = QDir(prefix).filePath("lib");
        if (!curLd.split(':', Qt::SkipEmptyParts).contains(tlib)) {
            qputenv("LD_LIBRARY_PATH", (curLd.isEmpty() ? tlib : (tlib + ":" + curLd)).toUtf8());
        }
    }

    bool canEmbed = QGuiApplication::platformName().contains("xcb", Qt::CaseInsensitive)
                 || !qEnvironmentVariableIsEmpty("DISPLAY");
    QSet<Window> pre = canEmbed ? X11AppContainer::snapshotTopLevelWindows() : QSet<Window>{};

    QString bin = QFileInfo::exists(m.installDir) ? m.installDir : QDir(m.appDir).filePath(m.execRel);
    AppOverrideConfig ov = m_appOverrides.value("termux:" + m.id);
    QStringList args = ov.extraArgs.split(' ', Qt::SkipEmptyParts);
    if (!fileArg.isEmpty()) args.append(fileArg);
    bool wantEmbed = canEmbed && ov.embedInOS;

    QProcess proc;
    proc.setProgram(bin);
    proc.setArguments(args);
    proc.setWorkingDirectory(OSPath::activeHome(m_theme.sandboxMode));

    QProcessEnvironment penv = QProcessEnvironment::systemEnvironment();
    penv.insert("DISPLAY", disp);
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

    auto release = wantEmbed ? beginPendingX11Launch() : nullptr;
    qint64 pid = 0;
    if (!proc.startDetached(&pid) || pid <= 0) {
        if (release) release();
        return;
    }
    if (!wantEmbed) return;

    AppSpec spec{
        "termux:" + m.id, m.name,
        m.iconCode.isEmpty() ? m.name.left(3).toUpper() : m.iconCode,
        960, 640,
        m.category.isEmpty() ? "Utilities" : m.category,
        m.iconColor.isEmpty() ? "#10b981" : m.iconColor
    };
    OSWindow* win = createEmbeddedX11Window(spec, &ov, release);
    if (auto* emb = m_x11Embeds.value(win, nullptr)) {
        emb->attachToPid(static_cast<pid_t>(pid), pre, alreadyEmbeddedX11Windows());
    }
}

void DesktopShell::launchLinuxApp(const LinuxAppManifest& m, const QString& fileArg) {
    QString root = OSPath::sandboxRoot();
    QString appData = QDir(root).filePath(".appdata/" + m.id);
    QDir().mkpath(appData);

    auto markExec = [](const QString& p) {
        if (QFileInfo::exists(p)) {
            QFile::setPermissions(p, QFile::permissions(p) | QFileDevice::ExeOwner | QFileDevice::ExeUser);
        }
    };
    markExec(QDir(m.appDir).filePath(m.execRel));
    markExec(QDir(m.appDir).filePath("AppRun"));
    markExec(QDir(m.appDir).filePath("squashfs-root/AppRun"));

    bool canEmbed = QGuiApplication::platformName().contains("xcb", Qt::CaseInsensitive)
                 || !qEnvironmentVariableIsEmpty("DISPLAY");
    QSet<Window> pre;
    if (canEmbed) {
        qputenv("QT_QPA_PLATFORM", "xcb");
        qputenv("GDK_BACKEND", "x11");
        pre = X11AppContainer::snapshotTopLevelWindows();
    }

    QByteArray idB = m.id.toUtf8();
    QByteArray dirB = m.appDir.toUtf8();
    QByteArray execB = m.execRel.toUtf8();
    QByteArray rootB = root.toUtf8();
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
            bool ex = qEnvironmentVariableIsSet(k.constData());
            savedEnv.push_back({k, {ex, ex ? qgetenv(k.constData()) : QByteArray()}});
            qputenv(k.constData(), tok.mid(eq + 1).toUtf8());
        }
    }

    if (!fileArg.isEmpty()) qputenv("TOS_LAUNCH_FILE", fileArg.toUtf8());
    else qunsetenv("TOS_LAUNCH_FILE");

    char err[256] = {0};
    pid_t pid = tos_container_launch(&cfg, err, sizeof(err));
    qunsetenv("TOS_LAUNCH_FILE");
    for (const auto& e : savedEnv) {
        if (e.second.first) qputenv(e.first.constData(), e.second.second);
        else qunsetenv(e.first.constData());
    }
    if (pid <= 0) {
        QMessageBox::critical(this, "Launch Failed",
            QString("Could not start %1:\n%2").arg(sanitizeSingleLine(m.name, 48), QString::fromUtf8(err)));
        return;
    }
    if (!canEmbed || !ov.embedInOS) return;

    auto release = beginPendingX11Launch();
    AppSpec spec{
        "linux:" + m.id, m.name,
        m.iconCode.isEmpty() ? m.name.left(3).toUpper() : m.iconCode,
        960, 640,
        m.category.isEmpty() ? "Utilities" : m.category,
        m.iconColor.isEmpty() ? "#f97316" : m.iconColor
    };
    OSWindow* win = createEmbeddedX11Window(spec, &ov, release);
    if (auto* emb = m_x11Embeds.value(win, nullptr)) {
        emb->attachToPid(pid, pre, alreadyEmbeddedX11Windows());
    }
}
