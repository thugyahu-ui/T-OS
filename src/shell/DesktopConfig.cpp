#include "Desktop.hpp"
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMessageBox>
#include <QMetaObject>
#include <QPlainTextEdit>
#include <QSpinBox>
#include <thread>

void DesktopShell::openLaunchLogWindow(const QString& title, const QString& logPath) {
    AppSpec spec{"log_viewer:" + TAppPackage::sanitizeId(logPath), title, "LOG", 620, 400, "System", "#0ea5e9"};
    for (OSWindow* ex : m_windows) {
        if (ex->spec.id == spec.id) {
            if (ex->isMinimized) ex->restore();
            else ex->focusWindow();
            return;
        }
    }

    QVBoxLayout* ll = nullptr;
    OSWindow* win = spawnScriptWindow(title, 620, 400, ll, "LOG", "#0ea5e9");
    win->spec.id = spec.id;
    if (!ll) return;

    auto* pathLbl = new QLabel(m_theme.sandboxMode ? OSPath::toTosSpacePath(logPath) : logPath, win->contentWidget());
    pathLbl->setTextFormat(Qt::PlainText);
    pathLbl->setWordWrap(true);
    ll->addWidget(pathLbl);

    auto* te = new QPlainTextEdit(win->contentWidget());
    te->setReadOnly(true);
    ll->addWidget(te, 1);

    auto reload = [logPath, te]() {
        QFile lf(logPath);
        if (!lf.exists()) te->setPlainText("No launch log yet.");
        else if (lf.open(QIODevice::ReadOnly | QIODevice::Text)) {
            QString txt = QString::fromUtf8(lf.readAll());
            te->setPlainText(txt.isEmpty() ? "(Empty log)" : txt);
        } else {
            te->setPlainText("Failed to read log file.");
        }
    };
    reload();

    auto* row = new QHBoxLayout();
    auto* btnRefresh = new QPushButton("Refresh", win->contentWidget());
    auto* btnCopy = new QPushButton("Copy", win->contentWidget());
    auto* btnClear = new QPushButton("Clear", win->contentWidget());
    auto* btnClose = new QPushButton("Close", win->contentWidget());
    for (auto* b : {btnRefresh, btnCopy, btnClear, btnClose}) b->setCursor(Qt::PointingHandCursor);

    connect(btnRefresh, &QPushButton::clicked, win, reload);
    connect(btnCopy, &QPushButton::clicked, win, [te]() { QApplication::clipboard()->setText(te->toPlainText()); });
    connect(btnClear, &QPushButton::clicked, win, [logPath, reload]() {
        QFile lf(logPath);
        if (lf.open(QIODevice::WriteOnly | QIODevice::Truncate)) lf.close();
        reload();
    });
    connect(btnClose, &QPushButton::clicked, win, [win]() { win->closeWindow(); });

    row->addWidget(btnRefresh);
    row->addWidget(btnCopy);
    row->addWidget(btnClear);
    row->addStretch();
    row->addWidget(btnClose);
    ll->addLayout(row);

    auto styleWin = [pathLbl, te, btnRefresh, btnCopy, btnClear, btnClose](const OSTheme& t) {
        pathLbl->setStyleSheet(QString("font-size: 10px; color: %1; background: transparent;").arg(t.textSecondary()));
        te->setStyleSheet(QString(
            "QPlainTextEdit { background: %1; color: %2; border: 1px solid %3; border-radius: 6px; "
            "font-family: 'DejaVu Sans Mono', monospace; font-size: 11px; padding: 8px; }")
            .arg(t.surfaceElevated(), t.textPrimary(), t.borderHex()));
        QString bCss = OSStyle::btn(t, false, 6, 12, 11);
        for (auto* b : {btnRefresh, btnCopy, btnClear, btnClose}) b->setStyleSheet(bCss);
    };
    styleWin(m_theme);
    win->onThemeChanged = styleWin;
}

qint64 DesktopShell::computePathBytes(const QString& path) {
    if (path.isEmpty()) return 0;
    QFileInfo fi(path);
    if (!fi.exists()) return 0;
    if (fi.isFile() || fi.isSymLink()) return fi.size();
    qint64 total = 0;
    QDirIterator it(path, QDir::Files | QDir::Hidden | QDir::System | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        total += it.fileInfo().size();
    }
    return total;
}

QString DesktopShell::formatBytesShort(qint64 bytes) {
    if (bytes <= 0) return "0 B";
    const double kb = 1024.0;
    const double mb = kb * 1024.0;
    const double gb = mb * 1024.0;
    if (bytes >= gb) return QString("%1 GB").arg(bytes / gb, 0, 'f', 2);
    if (bytes >= mb) return QString("%1 MB").arg(bytes / mb, 0, 'f', 1);
    if (bytes >= kb) return QString("%1 KB").arg(qRound(bytes / kb));
    return QString("%1 B").arg(bytes);
}

void DesktopShell::openAppSettingsDialog(const AppSpec& app) {
    QString key = "app_settings:" + app.id;
    for (OSWindow* ex : m_windows) {
        if (ex->spec.id == key) {
            if (ex->isMinimized) ex->restore();
            else ex->focusWindow();
            return;
        }
    }

    AppOverrideConfig ov = m_appOverrides.value(app.id);

    QVBoxLayout* outer = nullptr;
    OSWindow* win = spawnScriptWindow(app.name + " Settings", 560, 480, outer, "CFG", "#0284c7");
    win->spec.id = key;
    if (!outer) return;
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    auto* scroll = new QScrollArea(win->contentWidget());
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->viewport()->setAutoFillBackground(false);

    auto* body = new QWidget(scroll);
    body->setStyleSheet("background: transparent;");
    auto* lay = new QVBoxLayout(body);
    lay->setContentsMargins(18, 16, 18, 16);
    lay->setSpacing(10);

    QString info = "Built-in App";
    QString appFolder, appSizePath, dataSizePath;
    bool canChmod = false;
    QString logPath = appLogPathFor(app.id);

    if (app.id.startsWith("linux:")) {
        QString lid = app.id.mid(6);
        dataSizePath = QDir(OSPath::sandboxRoot()).filePath(".appdata/" + lid);
        for (const auto& lm : m_linuxApps) {
            if (lm.id == lid) {
                appFolder = lm.appDir;
                appSizePath = lm.appDir;
                canChmod = true;
                info = QString("Container App (%1)").arg(lm.type.toUpper());
                break;
            }
        }
    } else if (app.id.startsWith("termux:")) {
        QString tid = app.id.mid(7);
        dataSizePath = QDir(OSPath::sandboxRoot()).filePath(".appdata/" + TAppPackage::sanitizeId(app.id));
        for (const auto& tm : m_termuxApps) {
            if (tm.id == tid) {
                QFileInfo fi(tm.installDir);
                QString canon = fi.canonicalFilePath();
                QFileInfo rf(canon.isEmpty() ? tm.installDir : canon);
                QString pn = rf.dir().dirName().toLower();
                appSizePath = (rf.isFile() && pn != "bin" && pn != "sbin" && pn != "usr" && pn != "lib")
                    ? rf.absolutePath() : rf.absoluteFilePath();
                info = "Linux App";
                break;
            }
        }
    } else if (app.id.startsWith("tapp:")) {
        QString tid = app.id.mid(5);
        dataSizePath = QDir(OSPath::sandboxRoot()).filePath(".appdata/" + TAppPackage::sanitizeId(app.id));
        for (const auto& tm : m_tapps) {
            if (tm.id == tid) {
                appFolder = tm.installDir;
                appSizePath = tm.installDir;
                canChmod = true;
                info = "T OS App (.tapp)";
                break;
            }
        }
    } else if (app.id.startsWith("plugin:")) {
        info = "Plugin";
    } else if (app.id == "browser") {
        dataSizePath = QDir(OSPath::sandboxRoot()).filePath("BrowserData");
    } else if (!logPath.isEmpty()) {
        dataSizePath = QFileInfo(logPath).absolutePath();
    }

    auto* titleLbl = new QLabel(app.name, body);
    titleLbl->setTextFormat(Qt::PlainText);
    auto* infoLbl = new QLabel(info, body);
    infoLbl->setWordWrap(true);
    auto* storageLbl = new QLabel("Storage: ...", body);
    storageLbl->setWordWrap(true);

    auto refreshStorage = [storageLbl, appSizePath, dataSizePath, appId = app.id]() {
        QPointer<QLabel> safe(storageLbl);
        if (safe) safe->setText("Storage: calculating...");
        std::thread([safe, appSizePath, dataSizePath, appId]() {
            qint64 appB = DesktopShell::computePathBytes(appSizePath);
            qint64 datB = (dataSizePath != appSizePath) ? DesktopShell::computePathBytes(dataSizePath) : 0;
            qint64 tot = appB + datB;
            QString txt;
            if (appId == "browser") txt = "Storage: " + DesktopShell::formatBytesShort(tot) + " (BrowserData)";
            else if (appSizePath.isEmpty() && datB == 0) txt = "Storage: Built-in";
            else if (appB > 0 && datB > 0) {
                txt = QString("Storage: %1 (App %2, Data %3)")
                    .arg(DesktopShell::formatBytesShort(tot),
                         DesktopShell::formatBytesShort(appB),
                         DesktopShell::formatBytesShort(datB));
            } else {
                txt = "Storage: " + DesktopShell::formatBytesShort(tot);
            }
            QMetaObject::invokeMethod(qApp, [safe, txt]() { if (safe) safe->setText(txt); }, Qt::QueuedConnection);
        }).detach();
    };
    refreshStorage();

    lay->addWidget(titleLbl);
    lay->addWidget(infoLbl);
    lay->addWidget(storageLbl);

    QVector<QLabel*> rowLabels;
    auto addRow = [&](const QString& label, QWidget* w) {
        auto* r = new QHBoxLayout();
        auto* l = new QLabel(label, body);
        l->setFixedWidth(124);
        rowLabels.push_back(l);
        r->addWidget(l);
        r->addWidget(w, 1);
        lay->addLayout(r);
    };

    auto* cmdEdit = new QLineEdit(ov.startupCommand, body);
    cmdEdit->setPlaceholderText("Custom command");
    addRow("Startup Command", cmdEdit);

    auto* argsEdit = new QLineEdit(ov.extraArgs, body);
    argsEdit->setPlaceholderText("Extra flags");
    addRow("Arguments", argsEdit);

    auto* envEdit = new QLineEdit(ov.envVars, body);
    envEdit->setPlaceholderText("KEY=VALUE pairs");
    addRow("Environment", envEdit);

    auto* icoRow = new QHBoxLayout();
    icoRow->setContentsMargins(0, 0, 0, 0);
    icoRow->setSpacing(6);
    auto* icoEdit = new QLineEdit(m_theme.sandboxMode ? OSPath::toTosSpacePath(ov.customIconPath) : ov.customIconPath, body);
    icoEdit->setPlaceholderText("Custom icon path");
    auto* icoPick = new QPushButton("Browse...", body);
    icoPick->setCursor(Qt::PointingHandCursor);
    connect(icoPick, &QPushButton::clicked, win, [this, icoEdit]() {
        QString p = pickOpenFile(m_theme, "Choose Icon", OSPath::activeHome(m_theme.sandboxMode),
                                 "Images (*.png *.svg *.jpg *.jpeg *.webp *.ico)");
        if (!p.isEmpty()) icoEdit->setText(m_theme.sandboxMode ? OSPath::toTosSpacePath(p) : p);
    });
    icoRow->addWidget(icoEdit, 1);
    icoRow->addWidget(icoPick);
    auto* icoWrap = new QWidget(body);
    icoWrap->setStyleSheet("background: transparent;");
    icoWrap->setLayout(icoRow);
    addRow("Custom Icon", icoWrap);

    auto* sizeRow = new QHBoxLayout();
    sizeRow->setContentsMargins(0, 0, 0, 0);
    auto* wSpin = new QSpinBox(body);
    wSpin->setRange(0, 3840);
    wSpin->setSpecialValueText("Default");
    wSpin->setPrefix("W: ");
    wSpin->setValue(ov.winWidth);
    auto* hSpin = new QSpinBox(body);
    hSpin->setRange(0, 2160);
    hSpin->setSpecialValueText("Default");
    hSpin->setPrefix("H: ");
    hSpin->setValue(ov.winHeight);
    sizeRow->addWidget(wSpin);
    sizeRow->addWidget(hSpin);
    auto* sizeWrap = new QWidget(body);
    sizeWrap->setStyleSheet("background: transparent;");
    sizeWrap->setLayout(sizeRow);
    addRow("Window Size", sizeWrap);

    auto* embedChk = new QCheckBox("Embed inside desktop", body);
    embedChk->setChecked(ov.embedInOS);
    auto* autoChk = new QCheckBox("Autostart on login", body);
    autoChk->setChecked(ov.autostart);
    auto* netChk = new QCheckBox("Allow network", body);
    netChk->setChecked(ov.enableNetwork);
    auto* llChk = new QCheckBox("Enable Landlock sandbox", body);
    llChk->setChecked(ov.enableLandlock);

    lay->addWidget(embedChk);
    lay->addWidget(autoChk);
    if (app.id.startsWith("linux:")) {
        lay->addWidget(netChk);
        lay->addWidget(llChk);
    } else {
        netChk->hide();
        llChk->hide();
    }

    bool pinnedDesk = app.id.startsWith("linux:")  ? m_pinnedLinuxApps.contains(app.id)
                    : app.id.startsWith("termux:") ? m_pinnedTermuxApps.contains(app.id)
                    : app.id.startsWith("tapp:")   ? m_pinnedTApps.contains(app.id)
                    : !m_hiddenApps.contains(app.id);
    auto* pinDeskChk = new QCheckBox("Show on desktop", body);
    pinDeskChk->setChecked(pinnedDesk);
    auto* pinFavChk = new QCheckBox("Pin to Favorites", body);
    pinFavChk->setChecked(m_favorites.contains(app.id));
    lay->addWidget(pinDeskChk);
    lay->addWidget(pinFavChk);

    auto* statusLbl = new QLabel("", body);
    statusLbl->setStyleSheet("color: #10b981; font-size: 11px; background: transparent;");
    lay->addWidget(statusLbl);

    QVector<QPushButton*> secBtns;
    secBtns.push_back(icoPick);
    auto* toolsRow = new QHBoxLayout();

    if (canChmod && !appFolder.isEmpty()) {
        auto* b = new QPushButton("Fix Perms", body);
        b->setCursor(Qt::PointingHandCursor);
        secBtns.push_back(b);
        connect(b, &QPushButton::clicked, win, [appFolder, statusLbl]() {
            const auto perms = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
                               QFileDevice::ReadGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::ExeOther;
            int n = 0;
            for (const QString& sub : QStringList{".", "usr/bin", "bin", "shared/bin", "usr/games"}) {
                QDir d(QDir(appFolder).filePath(sub));
                if (!d.exists()) continue;
                for (const QFileInfo& fi : d.entryInfoList(QDir::Files | QDir::NoSymLinks)) {
                    if (sub == "." && fi.fileName() != "AppRun" && fi.fileName() != "sharun") continue;
                    if (QFile::setPermissions(fi.absoluteFilePath(), perms)) ++n;
                }
            }
            statusLbl->setText(QString("Updated %1 executable(s).").arg(n));
        });
        toolsRow->addWidget(b);
    }
    if (!logPath.isEmpty()) {
        auto* b = new QPushButton("Launch Log", body);
        b->setCursor(Qt::PointingHandCursor);
        secBtns.push_back(b);
        connect(b, &QPushButton::clicked, win, [this, nm = app.name, logPath]() {
            openLaunchLogWindow(nm + " Log", logPath);
        });
        toolsRow->addWidget(b);
    }
    if (app.id.startsWith("linux:")) {
        QString lid = app.id.mid(6);
        auto* b = new QPushButton("Reset Data", body);
        b->setCursor(Qt::PointingHandCursor);
        secBtns.push_back(b);
        connect(b, &QPushButton::clicked, win, [win, lid, nm = app.name, statusLbl, refreshStorage]() {
            if (QMessageBox::question(win, "Reset Data",
                    "Clear saved data for " + sanitizeSingleLine(nm, 40) + "?",
                    QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
            QString d = QDir(OSPath::sandboxRoot()).filePath(".appdata/" + lid);
            QDir(d).removeRecursively();
            QDir().mkpath(d);
            statusLbl->setText("App data cleared.");
            refreshStorage();
        });
        toolsRow->addWidget(b);
    }
    auto* resetBtn = new QPushButton("Defaults", body);
    resetBtn->setCursor(Qt::PointingHandCursor);
    secBtns.push_back(resetBtn);
    connect(resetBtn, &QPushButton::clicked, win, [cmdEdit, argsEdit, envEdit, icoEdit, wSpin, hSpin, embedChk, autoChk, netChk, llChk, statusLbl]() {
        cmdEdit->clear();
        argsEdit->clear();
        envEdit->clear();
        icoEdit->clear();
        wSpin->setValue(0);
        hSpin->setValue(0);
        embedChk->setChecked(true);
        autoChk->setChecked(false);
        netChk->setChecked(true);
        llChk->setChecked(true);
        statusLbl->setText("Defaults loaded. Click Save.");
    });
    toolsRow->addWidget(resetBtn);
    toolsRow->addStretch();
    lay->addLayout(toolsRow);
    lay->addStretch();

    auto* btnRow = new QHBoxLayout();
    btnRow->addStretch();
    auto* cancelBtn = new QPushButton("Cancel", body);
    auto* saveBtn = new QPushButton("Save", body);
    cancelBtn->setCursor(Qt::PointingHandCursor);
    saveBtn->setCursor(Qt::PointingHandCursor);
    secBtns.push_back(cancelBtn);

    connect(cancelBtn, &QPushButton::clicked, win, [win]() { win->closeWindow(); });
    connect(saveBtn, &QPushButton::clicked, win, [this, win, app, cmdEdit, argsEdit, envEdit, icoEdit, wSpin, hSpin, embedChk, autoChk, netChk, llChk, pinDeskChk, pinFavChk]() {
        AppOverrideConfig next;
        next.startupCommand = cmdEdit->text().trimmed();
        next.extraArgs = argsEdit->text().trimmed();
        next.envVars = envEdit->text().trimmed();
        next.customIconPath = OSPath::fromTosSpacePath(icoEdit->text().trimmed());
        next.winWidth = wSpin->value();
        next.winHeight = hSpin->value();
        next.embedInOS = embedChk->isChecked();
        next.autostart = autoChk->isChecked();
        next.enableNetwork = netChk->isChecked();
        next.enableLandlock = llChk->isChecked();

        bool isDef = next.startupCommand.isEmpty() && next.extraArgs.isEmpty() && next.envVars.isEmpty() &&
                     next.customIconPath.isEmpty() && next.winWidth == 0 && next.winHeight == 0 &&
                     next.embedInOS && !next.autostart && next.enableNetwork && next.enableLandlock;
        if (isDef) m_appOverrides.remove(app.id);
        else m_appOverrides.insert(app.id, next);

        if (pinFavChk->isChecked()) m_favorites.insert(app.id);
        else m_favorites.remove(app.id);

        if (app.id.startsWith("linux:")) {
            if (pinDeskChk->isChecked()) m_pinnedLinuxApps.insert(app.id); else m_pinnedLinuxApps.remove(app.id);
        } else if (app.id.startsWith("termux:")) {
            if (pinDeskChk->isChecked()) m_pinnedTermuxApps.insert(app.id); else m_pinnedTermuxApps.remove(app.id);
        } else if (app.id.startsWith("tapp:")) {
            if (pinDeskChk->isChecked()) m_pinnedTApps.insert(app.id); else m_pinnedTApps.remove(app.id);
        } else {
            if (pinDeskChk->isChecked()) m_hiddenApps.remove(app.id); else m_hiddenApps.insert(app.id);
        }

        rebuildDesktopIcons();
        scheduleSaveConfig();
        win->closeWindow();
    });
    btnRow->addWidget(cancelBtn);
    btnRow->addWidget(saveBtn);
    lay->addLayout(btnRow);

    scroll->setWidget(body);
    outer->addWidget(scroll, 1);

    auto styleWin = [scroll, titleLbl, infoLbl, storageLbl, rowLabels,
                     cmdEdit, argsEdit, envEdit, icoEdit, wSpin, hSpin,
                     embedChk, autoChk, netChk, llChk, pinDeskChk, pinFavChk,
                     secBtns, saveBtn](const OSTheme& t) {
        scroll->setStyleSheet(OSStyle::scroll(t));
        titleLbl->setStyleSheet(QString("font-size: 14px; font-weight: 700; color: %1; background: transparent;").arg(t.textPrimary()));
        infoLbl->setStyleSheet(QString("font-size: 11px; color: %1; background: transparent;").arg(t.textSecondary()));
        storageLbl->setStyleSheet(QString(
            "font-size: 11px; font-weight: 600; color: %1; background: %2; "
            "border: 1px solid %3; border-radius: 6px; padding: 6px 10px;")
            .arg(t.textPrimary(), t.surfaceElevated(), t.borderHex()));
        QString rlCss = QString("color: %1; font-size: 11px; background: transparent;").arg(t.textSecondary());
        for (auto* l : rowLabels) l->setStyleSheet(rlCss);

        QString inpCss = OSStyle::input(t, 11);
        for (QWidget* w : QList<QWidget*>{cmdEdit, argsEdit, envEdit, icoEdit, wSpin, hSpin}) w->setStyleSheet(inpCss);

        QString chkCss = QString("QCheckBox { color: %1; spacing: 8px; font-size: 11px; background: transparent; }").arg(t.textPrimary());
        for (auto* c : {embedChk, autoChk, netChk, llChk, pinDeskChk, pinFavChk}) c->setStyleSheet(chkCss);

        QString sCss = OSStyle::btn(t, false, 6, 12, 11);
        for (auto* b : secBtns) b->setStyleSheet(sCss);
        saveBtn->setStyleSheet(OSStyle::btn(t, true, 6, 14, 11));
    };
    styleWin(m_theme);
    win->onThemeChanged = styleWin;
}

void DesktopShell::scheduleSaveConfig() {
    if (m_saveDebounce) m_saveDebounce->start();
}

void DesktopShell::loadConfig() {
    QString path = configFilePath();
    if (!QFileInfo::exists(path) && QFileInfo::exists("config.json")) path = "config.json";

    bool loaded = false;
    QFile f(path);
    if (f.open(QIODevice::ReadOnly)) {
        loaded = true;
        QJsonObject obj = QJsonDocument::fromJson(f.readAll()).object();
        m_theme.darkMode          = obj.value("darkMode").toBool(true);
        m_theme.glassEnabled      = obj.value("glassEnabled").toBool(false);
        m_theme.desktopScale      = obj.value("desktopScale").toDouble(1.0);
        m_theme.iconSize          = obj.value("iconSize").toInt(96);
        m_theme.accentHex         = obj.value("accentHex").toString("#3b82f6");
        m_theme.cornerRadius      = obj.value("cornerRadius").toInt(12);
        m_theme.fontSize          = obj.value("fontSize").toInt(13);
        m_theme.fontFamily        = obj.value("fontFamily").toString();
        m_theme.customFontPath    = obj.value("customFontPath").toString();
        if (!m_theme.customFontPath.isEmpty() && QFileInfo::exists(m_theme.customFontPath)) {
            QString fam = loadCustomFontFile(m_theme.customFontPath);
            if (!fam.isEmpty() && m_theme.fontFamily.isEmpty()) m_theme.fontFamily = fam;
        }
        m_theme.showDesktopIcons  = obj.value("showDesktopIcons").toBool(true);
        m_theme.customCursor      = obj.value("customCursor").toBool(true);
        m_theme.cursorStyle       = obj.value("cursorStyle").toString("arrow");
        m_theme.cursorSize        = qBound(18, obj.value("cursorSize").toInt(24), 40);
        m_theme.cursorColorMode   = obj.value("cursorColorMode").toString("auto");
        m_theme.sandboxMode       = obj.value("sandboxMode").toBool(false);
        m_theme.backdropPreset    = obj.value("backdropPreset").toString("studio");
        m_theme.wallpaperPath     = obj.value("wallpaperPath").toString();
        m_iconThemeName           = obj.value("iconThemeName").toString();
        m_gtkThemeName            = obj.value("gtkThemeName").toString();
        m_theme.targetHz          = obj.value("targetHz").toInt(120);
        m_theme.animSpeed         = obj.value("animSpeed").toDouble(1.0);
        m_theme.glassBlur         = obj.value("glassBlur").toInt(28);
        m_theme.showPerfHud       = obj.value("showPerfHud").toBool(false);
        m_theme.taskbarOpacity    = obj.value("taskbarOpacity").toInt(58);
        m_theme.taskbarHeight     = obj.value("taskbarHeight").toInt(46);
        m_theme.timeZoneId        = obj.value("timeZoneId").toString("Local");
        m_theme.use24HourClock    = obj.value("use24HourClock").toBool(false);
        m_theme.showSeconds       = obj.value("showSeconds").toBool(false);
        m_theme.dateFormat        = obj.value("dateFormat").toString("dd MMM yyyy");
        m_theme.dateOffsetDays    = obj.value("dateOffsetDays").toInt(0);
        m_theme.timeOffsetMinutes = obj.value("timeOffsetMinutes").toInt(0);
        m_theme.hibernateMode     = obj.value("hibernateMode").toBool(false);
        m_savedWinW               = obj.value("winWidth").toInt(0);
        m_savedWinH               = obj.value("winHeight").toInt(0);
        m_savedFullscreen         = obj.value("fullscreen").toBool(false);

        auto loadSet = [&](const char* k, QSet<QString>& dst) {
            dst.clear();
            for (const auto& v : obj.value(k).toArray()) dst.insert(v.toString());
        };
        loadSet("hiddenDesktopApps", m_hiddenApps);
        loadSet("pinnedTApps", m_pinnedTApps);
        loadSet("pinnedLinuxApps", m_pinnedLinuxApps);
        loadSet("pinnedTermuxApps", m_pinnedTermuxApps);
        if (obj.contains("favorites")) loadSet("favorites", m_favorites);

        m_appOverrides.clear();
        QJsonObject ovObj = obj.value("appOverrides").toObject();
        for (auto it = ovObj.begin(); it != ovObj.end(); ++it) {
            QJsonObject o = it.value().toObject();
            AppOverrideConfig c;
            c.startupCommand = o.value("startupCommand").toString();
            c.extraArgs      = o.value("extraArgs").toString();
            c.envVars        = o.value("envVars").toString();
            c.customIconPath = o.value("customIconPath").toString();
            c.winWidth       = o.value("winWidth").toInt(0);
            c.winHeight      = o.value("winHeight").toInt(0);
            c.embedInOS      = o.value("embedInOS").toBool(true);
            c.autostart      = o.value("autostart").toBool(false);
            c.enableNetwork  = o.value("enableNetwork").toBool(true);
            c.enableLandlock = o.value("enableLandlock").toBool(true);
            m_appOverrides.insert(it.key(), c);
        }

        m_iconGridPos.clear();
        QJsonObject posObj = obj.value("iconPositions").toObject();
        for (auto it = posObj.begin(); it != posObj.end(); ++it) {
            QJsonArray arr = it.value().toArray();
            if (arr.size() == 2) m_iconGridPos[it.key()] = QPoint(arr[0].toInt(), arr[1].toInt());
        }

        if (m_theme.backdropPreset == "image" && !m_theme.wallpaperPath.isEmpty()) {
            if (!QFileInfo::exists(m_theme.wallpaperPath) || !m_wallpaperRaw.load(m_theme.wallpaperPath)) {
                QString defWp = resolveDefaultWallpaper();
                if (!defWp.isEmpty() && m_wallpaperRaw.load(defWp)) {
                    m_theme.backdropPreset = "image";
                    m_theme.wallpaperPath = defWp;
                } else {
                    m_theme.backdropPreset = "studio";
                    m_theme.wallpaperPath.clear();
                }
            }
        }
    }

    if (!loaded) {
        m_theme.darkMode = true;
        m_theme.glassEnabled = false;
        m_iconThemeName.clear();
        m_hiddenApps = {"code_editor", "cleaner", "installer", "media_viewer", "screen_recorder", "task_manager"};
        m_iconGridPos["file_manager"] = QPoint(0, 0);
        m_iconGridPos["settings"]     = QPoint(0, 1);
        m_iconGridPos["terminal"]     = QPoint(0, 2);
        m_iconGridPos["browser"]      = QPoint(0, 3);
        QString defWp = resolveDefaultWallpaper();
        if (!defWp.isEmpty() && m_wallpaperRaw.load(defWp)) {
            m_theme.backdropPreset = "image";
            m_theme.wallpaperPath = defWp;
        }
    }
    applyIconPack(m_iconThemeName, false);
}

void DesktopShell::saveConfigNow() {
    QFile f(configFilePath());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;

    QJsonObject obj;
    obj["darkMode"]          = m_theme.darkMode;
    obj["glassEnabled"]      = m_theme.glassEnabled;
    obj["desktopScale"]      = m_theme.desktopScale;
    obj["iconSize"]          = m_theme.iconSize;
    obj["accentHex"]         = m_theme.accentHex;
    obj["cornerRadius"]      = m_theme.cornerRadius;
    obj["fontSize"]          = m_theme.fontSize;
    obj["fontFamily"]        = m_theme.fontFamily;
    obj["customFontPath"]    = m_theme.customFontPath;
    obj["showDesktopIcons"]  = m_theme.showDesktopIcons;
    obj["customCursor"]      = m_theme.customCursor;
    obj["cursorStyle"]       = m_theme.cursorStyle;
    obj["cursorSize"]        = m_theme.cursorSize;
    obj["cursorColorMode"]   = m_theme.cursorColorMode;
    obj["sandboxMode"]       = m_theme.sandboxMode;
    obj["backdropPreset"]    = m_theme.backdropPreset;
    obj["wallpaperPath"]     = m_theme.wallpaperPath;
    obj["iconThemeName"]     = m_iconThemeName;
    obj["gtkThemeName"]      = m_gtkThemeName;
    obj["targetHz"]          = m_theme.targetHz;
    obj["animSpeed"]         = m_theme.animSpeed;
    obj["glassBlur"]         = m_theme.glassBlur;
    obj["showPerfHud"]       = m_theme.showPerfHud;
    obj["taskbarOpacity"]    = m_theme.taskbarOpacity;
    obj["taskbarHeight"]     = m_theme.taskbarHeight;
    obj["timeZoneId"]        = m_theme.timeZoneId;
    obj["use24HourClock"]    = m_theme.use24HourClock;
    obj["showSeconds"]       = m_theme.showSeconds;
    obj["dateFormat"]        = m_theme.dateFormat;
    obj["dateOffsetDays"]    = m_theme.dateOffsetDays;
    obj["timeOffsetMinutes"] = m_theme.timeOffsetMinutes;
    obj["hibernateMode"]     = m_theme.hibernateMode;
    obj["winWidth"]          = isFullScreen() ? (m_savedWinW > 0 ? m_savedWinW : 1480) : width();
    obj["winHeight"]         = isFullScreen() ? (m_savedWinH > 0 ? m_savedWinH : 820) : height();
    obj["fullscreen"]        = isFullScreen();

    auto toArr = [](const QSet<QString>& s) {
        QJsonArray a;
        for (const QString& x : s) a.append(x);
        return a;
    };
    obj["hiddenDesktopApps"] = toArr(m_hiddenApps);
    obj["pinnedTApps"]       = toArr(m_pinnedTApps);
    obj["pinnedLinuxApps"]   = toArr(m_pinnedLinuxApps);
    obj["pinnedTermuxApps"]  = toArr(m_pinnedTermuxApps);
    obj["favorites"]         = toArr(m_favorites);

    QJsonObject ovObj;
    for (auto it = m_appOverrides.constBegin(); it != m_appOverrides.constEnd(); ++it) {
        QJsonObject o;
        o["startupCommand"] = it.value().startupCommand;
        o["extraArgs"]      = it.value().extraArgs;
        o["envVars"]        = it.value().envVars;
        o["customIconPath"] = it.value().customIconPath;
        o["winWidth"]       = it.value().winWidth;
        o["winHeight"]      = it.value().winHeight;
        o["embedInOS"]      = it.value().embedInOS;
        o["autostart"]      = it.value().autostart;
        o["enableNetwork"]  = it.value().enableNetwork;
        o["enableLandlock"] = it.value().enableLandlock;
        ovObj[it.key()] = o;
    }
    obj["appOverrides"] = ovObj;

    QJsonObject posObj;
    for (auto it = m_iconGridPos.constBegin(); it != m_iconGridPos.constEnd(); ++it) {
        posObj[it.key()] = QJsonArray{it.value().x(), it.value().y()};
    }
    obj["iconPositions"] = posObj;

    f.write(QJsonDocument(obj).toJson());
}

void DesktopShell::initIconThemeSearchPaths() {
    QStringList paths = QIcon::themeSearchPaths();
    QStringList extra = {
        "/usr/share/icons",
        "/usr/local/share/icons",
        QDir::home().filePath(".local/share/icons"),
        QDir::home().filePath(".icons"),
        QDir(OSPath::sandboxRoot()).filePath("icons")
    };
    QString prefix = qEnvironmentVariable("PREFIX");
    if (!prefix.isEmpty()) extra.prepend(QDir(prefix).filePath("share/icons"));
    for (const QString& p : extra) {
        if (!paths.contains(p)) paths.append(p);
    }
    QIcon::setThemeSearchPaths(paths);
}

QStringList DesktopShell::availableIconThemes() const {
    QSet<QString> seen;
    QStringList res;
    QStringList dirs = {
        "/usr/share/icons", "/usr/local/share/icons",
        QDir::home().filePath(".local/share/icons"), QDir::home().filePath(".icons"),
        QDir(OSPath::sandboxRoot()).filePath("icons")
    };
    QString prefix = qEnvironmentVariable("PREFIX");
    if (!prefix.isEmpty()) dirs.prepend(QDir(prefix).filePath("share/icons"));

    for (const QString& base : dirs) {
        QDir d(base);
        if (!d.exists()) continue;
        for (const QFileInfo& fi : d.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase)) {
            QString name = fi.fileName();
            if (name == "default" || name == "hicolor" || name == "locolor" || seen.contains(name)) continue;
            QFile f(QDir(fi.absoluteFilePath()).filePath("index.theme"));
            if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
            if (!QString::fromUtf8(f.readAll()).contains("Directories=")) continue;
            seen.insert(name);
            res.push_back(name);
        }
    }
    res.sort(Qt::CaseInsensitive);
    return res;
}

QStringList DesktopShell::availableGtkThemes() const {
    QSet<QString> seen;
    QStringList res;
    QStringList dirs = {
        "/usr/share/themes", "/usr/local/share/themes",
        QDir::home().filePath(".local/share/themes"), QDir::home().filePath(".themes"),
        QDir(OSPath::sandboxRoot()).filePath("themes")
    };
    QString prefix = qEnvironmentVariable("PREFIX");
    if (!prefix.isEmpty()) dirs.prepend(QDir(prefix).filePath("share/themes"));

    for (const QString& base : dirs) {
        QDir d(base);
        if (!d.exists()) continue;
        for (const QFileInfo& fi : d.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase)) {
            QString name = fi.fileName();
            if (seen.contains(name)) continue;
            QDir td(fi.absoluteFilePath());
            if (!td.exists("gtk-3.0") && !td.exists("gtk-4.0") && !td.exists("index.theme")) continue;
            seen.insert(name);
            res.push_back(name);
        }
    }
    res.sort(Qt::CaseInsensitive);
    return res;
}

QString DesktopShell::findDirectThemeIconFile(const QString& themeName, const QString& iconName) const {
    if (themeName.isEmpty() || iconName.isEmpty()) return {};
    QStringList dirs = {
        QDir(OSPath::sandboxRoot()).filePath("icons"),
        QDir::home().filePath(".local/share/icons"),
        QDir::home().filePath(".icons"),
        "/usr/local/share/icons", "/usr/share/icons"
    };
    QString prefix = qEnvironmentVariable("PREFIX");
    if (!prefix.isEmpty()) dirs.prepend(QDir(prefix).filePath("share/icons"));

    const QStringList subs = {
        "128x128/apps", "64x64/apps", "48x48/apps", "scalable/apps",
        "apps/128", "apps/64", "apps/48", "apps/scalable",
        "128x128/places", "64x64/places", "48x48/places", "scalable/places",
        "places/128", "places/64", "places/48", "places/scalable",
        "128x128/mimetypes", "64x64/mimetypes", "48x48/mimetypes", "scalable/mimetypes",
        "mimetypes/128", "mimetypes/64", "mimetypes/48", "mimetypes/scalable",
        "128x128/categories", "64x64/categories", "48x48/categories", "scalable/categories"
    };
    const QStringList exts = {".png", ".svg", ".webp"};
    for (const QString& base : dirs) {
        QDir root(QDir(base).filePath(themeName));
        if (!root.exists()) continue;
        for (const QString& sub : subs) {
            QDir sd(root.filePath(sub));
            if (!sd.exists()) continue;
            for (const QString& ext : exts) {
                QString cand = sd.filePath(iconName + ext);
                if (QFileInfo::exists(cand) && QFileInfo(cand).isFile()) return cand;
            }
        }
    }
    return {};
}

QString DesktopShell::resolveFreedesktopIconFile(const QString& iconKey) const {
    if (m_iconThemeName.isEmpty() || iconKey.isEmpty()) return {};

    static const QHash<QString, QStringList> kMap = {
        {"browser",         {"web-browser", "internet-web-browser", "firefox", "chromium", "google-chrome"}},
        {"file_manager",    {"system-file-manager", "folder", "Thunar", "org.gnome.Nautilus", "dolphin"}},
        {"terminal",        {"utilities-terminal", "terminal", "xfce4-terminal", "org.gnome.Terminal", "konsole"}},
        {"code_editor",     {"accessories-text-editor", "text-editor", "code", "kate", "mousepad"}},
        {"settings",        {"preferences-system", "preferences-desktop", "systemsettings", "xfce4-settings"}},
        {"media_viewer",    {"multimedia-video-player", "multimedia-photo-viewer", "vlc", "mpv", "eog"}},
        {"screen_recorder", {"camera-video", "media-record", "simplescreenrecorder", "obs"}},
        {"task_manager",    {"utilities-system-monitor", "system-monitor", "htop", "xfce4-taskmanager"}},
        {"cleaner",         {"edit-clear-all", "user-trash", "user-trash-full", "bleachbit"}},
        {"installer",       {"system-software-install", "package-x-generic", "synaptic", "gdebi"}},
        {"file_folder",     {"folder", "inode-directory"}},
        {"file_doc",        {"text-x-generic", "application-x-generic"}}
    };

    QStringList cands = kMap.value(iconKey);
    if (cands.isEmpty()) cands << iconKey << iconKey.toLower();

    QString cacheDir = QDir(OSPath::sandboxRoot()).filePath(".cache/icontheme/" + TAppPackage::sanitizeId(m_iconThemeName));
    QString cachedPng = QDir(cacheDir).filePath(TAppPackage::sanitizeId(iconKey) + ".png");
    if (QFileInfo::exists(cachedPng)) return cachedPng;

    if (QIcon::themeName() != m_iconThemeName) QIcon::setThemeName(m_iconThemeName);

    for (const QString& c : cands) {
        QString direct = findDirectThemeIconFile(m_iconThemeName, c);
        if (!direct.isEmpty()) {
            QPixmap pm(direct);
            if (pm.isNull()) pm = QIcon(direct).pixmap(128, 128);
            if (!pm.isNull()) {
                QDir().mkpath(cacheDir);
                if (pm.scaled(128, 128, Qt::KeepAspectRatio, Qt::SmoothTransformation).save(cachedPng, "PNG")) return cachedPng;
                return direct;
            }
        }
        QIcon ico = QIcon::fromTheme(c);
        if (ico.isNull()) continue;
        QPixmap pm = ico.pixmap(128, 128);
        if (pm.isNull()) continue;
        QDir().mkpath(cacheDir);
        if (pm.save(cachedPng, "PNG")) return cachedPng;
    }
    return {};
}

void DesktopShell::applyIconPack(const QString& themeName, bool rebuild) {
    m_iconThemeName = themeName.trimmed();
    initIconThemeSearchPaths();
    QIcon::setThemeName(m_iconThemeName.isEmpty() ? m_defaultIconThemeName : m_iconThemeName);
    syncGtkThemeEnvironment(true);
    if (rebuild) {
        rebuildDesktopIcons();
        refreshTaskbarStyles();
        if (m_startMenuOpen) rebuildKickoffGrid(m_startSearch ? m_startSearch->text() : "");
        scheduleSaveConfig();
    }
}

void DesktopShell::syncGtkThemeEnvironment(bool force) {
    QString key = QString("%1|%2|%3|%4")
        .arg(m_theme.darkMode ? 1 : 0).arg(m_gtkThemeName.trimmed(), m_iconThemeName)
        .arg(m_theme.sandboxMode ? 1 : 0);
    if (!force && key == m_lastGtkSyncKey) return;
    m_lastGtkSyncKey = key;

    QString gtk = m_gtkThemeName.trimmed();
    if (gtk.isEmpty()) gtk = m_theme.darkMode ? "Adwaita:dark" : "Adwaita";
    qputenv("GTK_THEME", gtk.toUtf8());
    if (!m_iconThemeName.isEmpty()) qputenv("ICON_THEME", m_iconThemeName.toUtf8());
    else qunsetenv("ICON_THEME");

    QStringList cfgHomes = {QDir(OSPath::sandboxRoot()).filePath(".config")};
    if (isStandaloneOS() || !m_theme.sandboxMode) {
        QString realCfg = QDir::home().filePath(".config");
        if (!cfgHomes.contains(realCfg)) cfgHomes.push_back(realCfg);
    }
    for (const QString& root : cfgHomes) {
        for (const QString& sub : QStringList{"gtk-3.0", "gtk-4.0"}) {
            QString dir = QDir(root).filePath(sub);
            QDir().mkpath(dir);
            QFile f(QDir(dir).filePath("settings.ini"));
            if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) continue;
            QString ini = "[Settings]\n";
            ini += QString("gtk-application-prefer-dark-theme=%1\n").arg(m_theme.darkMode ? 1 : 0);
            if (!m_gtkThemeName.trimmed().isEmpty()) ini += "gtk-theme-name=" + m_gtkThemeName.trimmed() + "\n";
            if (!m_iconThemeName.isEmpty()) ini += "gtk-icon-theme-name=" + m_iconThemeName + "\n";
            f.write(ini.toUtf8());
        }
    }
}

void DesktopShell::seedDefaultThemePacks() const {
    QString dir = QDir(OSPath::sandboxRoot()).filePath("themes");
    QDir().mkpath(dir);
    QDir d(dir);
    if (!d.entryList(QStringList{"*.json"}, QDir::Files).isEmpty()) return;

    struct Seed { const char* file; const char* name; bool dark; const char* acc; const char* bg; int blur; int rad; int op; };
    const Seed packs[] = {
        {"nord_frost.json",   "Nord Frost",   true,  "#88c0d0", "mist",  30, 12, 62},
        {"gruvbox_dark.json", "Gruvbox Dark", true,  "#fabd2f", "sand",  24, 10, 68},
        {"paper_light.json",  "Paper Light",  false, "#2563eb", "paper", 26, 12, 58}
    };
    for (const auto& sp : packs) {
        QJsonObject o;
        o["name"] = sp.name;
        o["darkMode"] = sp.dark;
        o["accentHex"] = sp.acc;
        o["glassEnabled"] = false;
        o["glassBlur"] = sp.blur;
        o["cornerRadius"] = sp.rad;
        o["taskbarOpacity"] = sp.op;
        o["taskbarHeight"] = 46;
        o["backdropPreset"] = sp.bg;
        o["wallpaper"] = "";
        o["iconPack"] = "";
        o["gtkTheme"] = "";
        QFile f(d.filePath(sp.file));
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) f.write(QJsonDocument(o).toJson());
    }
}

QStringList DesktopShell::availableThemePackFiles() const {
    QStringList files;
    for (const QString& dirPath : QStringList{QDir(OSPath::sandboxRoot()).filePath("themes"), "/usr/share/tos/themes"}) {
        QDir d(dirPath);
        if (!d.exists()) continue;
        for (const QFileInfo& fi : d.entryInfoList(QStringList{"*.json"}, QDir::Files, QDir::Name | QDir::IgnoreCase)) {
            files.push_back(fi.absoluteFilePath());
        }
    }
    return files;
}

bool DesktopShell::applyThemePackFile(const QString& jsonPath) {
    QFile f(jsonPath);
    if (!f.open(QIODevice::ReadOnly)) return false;
    QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) return false;
    QJsonObject o = doc.object();

    if (o.contains("darkMode"))       m_theme.darkMode       = o.value("darkMode").toBool(m_theme.darkMode);
    if (o.contains("accentHex"))      m_theme.accentHex      = o.value("accentHex").toString(m_theme.accentHex);
    if (o.contains("glassEnabled"))   m_theme.glassEnabled   = o.value("glassEnabled").toBool(m_theme.glassEnabled);
    if (o.contains("glassBlur"))      m_theme.glassBlur      = qBound(0, o.value("glassBlur").toInt(m_theme.glassBlur), 60);
    if (o.contains("cornerRadius"))   m_theme.cornerRadius   = qBound(0, o.value("cornerRadius").toInt(m_theme.cornerRadius), 20);
    if (o.contains("taskbarOpacity")) m_theme.taskbarOpacity = qBound(20, o.value("taskbarOpacity").toInt(m_theme.taskbarOpacity), 100);
    if (o.contains("taskbarHeight"))  m_theme.taskbarHeight  = qBound(34, o.value("taskbarHeight").toInt(m_theme.taskbarHeight), 68);
    if (o.contains("backdropPreset")) m_theme.backdropPreset = o.value("backdropPreset").toString(m_theme.backdropPreset);

    QString gtk = o.value("gtkTheme").toString().trimmed();
    if (!gtk.isEmpty()) m_gtkThemeName = gtk;

    QString wp = o.value("wallpaper").toString().trimmed();
    if (!wp.isEmpty()) {
        QString res = wp;
        if (!QFileInfo::exists(res)) res = QDir(QFileInfo(jsonPath).absolutePath()).filePath(wp);
        if (!QFileInfo::exists(res)) res = findAssetPath(wp);
        if (!res.isEmpty() && QFileInfo::exists(res) && m_wallpaperRaw.load(res)) {
            m_theme.wallpaperPath = res;
            m_theme.backdropPreset = "image";
        }
    } else if (m_theme.backdropPreset != "image") {
        m_theme.wallpaperPath.clear();
        m_wallpaperRaw = QPixmap();
    }

    QString ico = o.value("iconPack").toString().trimmed();
    if (!ico.isEmpty()) applyIconPack(ico, false);

    applyThemeAll(true);
    rebuildDesktopIcons();
    refreshTaskbarStyles();
    if (m_startMenuOpen) rebuildKickoffGrid(m_startSearch ? m_startSearch->text() : "");
    return true;
}

bool DesktopShell::saveCurrentThemePackFile(const QString& name, const QString& outPath) const {
    QJsonObject o;
    o["name"] = name;
    o["darkMode"] = m_theme.darkMode;
    o["accentHex"] = m_theme.accentHex;
    o["glassEnabled"] = m_theme.glassEnabled;
    o["glassBlur"] = m_theme.glassBlur;
    o["cornerRadius"] = m_theme.cornerRadius;
    o["taskbarOpacity"] = m_theme.taskbarOpacity;
    o["taskbarHeight"] = m_theme.taskbarHeight;
    o["backdropPreset"] = m_theme.backdropPreset;
    o["wallpaper"] = m_theme.wallpaperPath;
    o["iconPack"] = m_iconThemeName;
    o["gtkTheme"] = m_gtkThemeName;

    QDir().mkpath(QFileInfo(outPath).absolutePath());
    QFile f(outPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    f.write(QJsonDocument(o).toJson());
    return true;
}

void DesktopShell::openAppearancePacksDialog() {
    const QString key = "appearance_packs";
    for (OSWindow* ex : m_windows) {
        if (ex->spec.id == key) {
            if (ex->isMinimized) ex->restore();
            else ex->focusWindow();
            return;
        }
    }

    QVBoxLayout* lay = nullptr;
    OSWindow* win = spawnScriptWindow("Themes & Icons", 560, 500, lay, "THM", "#8b5cf6");
    win->spec.id = key;
    refreshTaskbarStyles();
    if (!lay) return;
    lay->setContentsMargins(18, 16, 18, 16);
    lay->setSpacing(10);

    auto* icoCard = new QFrame(win->contentWidget());
    auto* icLay = new QVBoxLayout(icoCard);
    icLay->setContentsMargins(12, 10, 12, 10);
    icLay->setSpacing(8);

    auto* icTitle = new QLabel("Icon Pack & GTK Theme", icoCard);
    icLay->addWidget(icTitle);

    auto* icRow = new QHBoxLayout();
    auto* iconCombo = new QComboBox(icoCard);
    auto* btnRescan = new QPushButton("Rescan", icoCard);
    auto* btnApplyIco = new QPushButton("Apply", icoCard);
    btnRescan->setCursor(Qt::PointingHandCursor);
    btnApplyIco->setCursor(Qt::PointingHandCursor);
    icRow->addWidget(iconCombo, 1);
    icRow->addWidget(btnRescan);
    icRow->addWidget(btnApplyIco);
    icLay->addLayout(icRow);

    auto* gtkRow = new QHBoxLayout();
    auto* gtkLbl = new QLabel("GTK Theme:", icoCard);
    auto* gtkCombo = new QComboBox(icoCard);
    gtkCombo->setEditable(true);
    gtkRow->addWidget(gtkLbl);
    gtkRow->addWidget(gtkCombo, 1);
    icLay->addLayout(gtkRow);
    lay->addWidget(icoCard);

    auto fillIcons = [this, iconCombo]() {
        iconCombo->clear();
        iconCombo->addItem("T OS Built-in", "");
        for (const QString& n : availableIconThemes()) iconCombo->addItem(n, n);
        int idx = iconCombo->findData(m_iconThemeName);
        if (idx >= 0) iconCombo->setCurrentIndex(idx);
    };
    auto fillGtk = [this, gtkCombo]() {
        gtkCombo->clear();
        gtkCombo->addItem("Auto", "");
        for (const QString& n : availableGtkThemes()) gtkCombo->addItem(n, n);
        if (m_gtkThemeName.isEmpty()) gtkCombo->setCurrentIndex(0);
        else {
            int idx = gtkCombo->findData(m_gtkThemeName);
            if (idx >= 0) gtkCombo->setCurrentIndex(idx);
            else gtkCombo->setEditText(m_gtkThemeName);
        }
    };
    fillIcons();
    fillGtk();

    auto* thmCard = new QFrame(win->contentWidget());
    auto* thLay = new QVBoxLayout(thmCard);
    thLay->setContentsMargins(12, 10, 12, 10);
    thLay->setSpacing(8);

    auto* thTitle = new QLabel("Theme Packs", thmCard);
    thLay->addWidget(thTitle);

    auto* themeList = new QListWidget(thmCard);
    thLay->addWidget(themeList, 1);

    auto fillThemes = [this, themeList]() {
        themeList->clear();
        auto* def = new QListWidgetItem("T OS Default", themeList);
        def->setData(Qt::UserRole, "__tos_default__");
        for (const QString& path : availableThemePackFiles()) {
            QFile f(path);
            QString label = QFileInfo(path).completeBaseName();
            if (f.open(QIODevice::ReadOnly)) {
                QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
                QString n = o.value("name").toString();
                if (!n.isEmpty()) {
                    label = QString("%1 | %2 | %3").arg(n, o.value("darkMode").toBool(true) ? "Dark" : "Light", o.value("accentHex").toString());
                }
            }
            auto* it = new QListWidgetItem(label, themeList);
            it->setData(Qt::UserRole, path);
        }
        if (themeList->count() > 0) themeList->setCurrentRow(0);
    };
    fillThemes();

    auto* thRow = new QHBoxLayout();
    auto* btnApplyThm = new QPushButton("Apply Pack", thmCard);
    auto* btnDefThm = new QPushButton("Default", thmCard);
    auto* btnImport = new QPushButton("Import...", thmCard);
    auto* btnExport = new QPushButton("Save Current...", thmCard);
    for (auto* b : {btnApplyThm, btnDefThm, btnImport, btnExport}) {
        b->setCursor(Qt::PointingHandCursor);
        thRow->addWidget(b);
    }
    thRow->addStretch();
    thLay->addLayout(thRow);
    lay->addWidget(thmCard, 1);

    auto* statusLbl = new QLabel("", win->contentWidget());
    statusLbl->setStyleSheet("color: #10b981; font-size: 11px; background: transparent;");
    lay->addWidget(statusLbl);

    auto styleWin = [icoCard, thmCard, icTitle, thTitle, gtkLbl, iconCombo, gtkCombo, themeList,
                     btnRescan, btnApplyIco, btnApplyThm, btnDefThm, btnImport, btnExport](const OSTheme& t) {
        QString cCss = OSStyle::card(t);
        icoCard->setStyleSheet(cCss);
        thmCard->setStyleSheet(cCss);
        QString hdrCss = QString("color: %1; font-size: 12px; font-weight: 700; background: transparent; border: none;").arg(t.textPrimary());
        icTitle->setStyleSheet(hdrCss);
        thTitle->setStyleSheet(hdrCss);
        gtkLbl->setStyleSheet(QString("color: %1; font-size: 11px; background: transparent; border: none;").arg(t.textSecondary()));

        QString cbCss = OSStyle::combo(t, 11);
        iconCombo->setStyleSheet(cbCss);
        gtkCombo->setStyleSheet(cbCss);

        QString secCss = OSStyle::btn(t, false, 6, 12, 11);
        QString priCss = OSStyle::btn(t, true, 6, 14, 11);
        btnRescan->setStyleSheet(secCss);
        btnDefThm->setStyleSheet(secCss);
        btnImport->setStyleSheet(secCss);
        btnExport->setStyleSheet(secCss);
        btnApplyIco->setStyleSheet(priCss);
        btnApplyThm->setStyleSheet(priCss);

        themeList->setStyleSheet(QString(
            "QListWidget { background: %1; color: %2; border: 1px solid %3; border-radius: 7px; padding: 4px; font-size: 11px; }"
            "QListWidget::item { padding: 7px 10px; border-radius: 5px; }"
            "QListWidget::item:selected { background: %4; color: %5; }")
            .arg(t.darkMode ? "#141418" : "#ffffff", t.textPrimary(), t.borderHex(),
                 t.effectiveAccent(), t.accentButtonText()));
    };
    styleWin(m_theme);
    win->onThemeChanged = styleWin;

    connect(btnRescan, &QPushButton::clicked, win, [this, fillIcons, fillGtk, statusLbl]() {
        QDir(QDir(OSPath::sandboxRoot()).filePath(".cache/icontheme")).removeRecursively();
        fillIcons();
        fillGtk();
        statusLbl->setText("Rescanned icon and GTK themes.");
    });
    connect(btnApplyIco, &QPushButton::clicked, win, [this, iconCombo, gtkCombo, statusLbl]() {
        int gi = gtkCombo->currentIndex();
        if (gi == 0 && gtkCombo->currentText() == gtkCombo->itemText(0)) m_gtkThemeName.clear();
        else if (gi >= 0 && gtkCombo->currentText() == gtkCombo->itemText(gi)) m_gtkThemeName = gtkCombo->itemData(gi).toString().trimmed();
        else m_gtkThemeName = gtkCombo->currentText().trimmed();
        QString chosen = iconCombo->currentData().toString();
        applyIconPack(chosen, true);
        statusLbl->setText(chosen.isEmpty() ? "Applied built-in icons." : ("Applied icon pack: " + chosen));
    });

    auto restoreDef = [this, fillIcons, fillGtk, statusLbl]() {
        OSTheme def;
        def.glassEnabled = false;
        def.desktopScale = m_theme.desktopScale;
        def.iconSize = m_theme.iconSize;
        def.showDesktopIcons = m_theme.showDesktopIcons;
        def.sandboxMode = m_theme.sandboxMode;
        m_theme = def;
        m_wallpaperRaw = QPixmap();
        m_iconThemeName.clear();
        m_gtkThemeName.clear();
        applyIconPack("", false);
        QString wp = resolveDefaultWallpaper();
        if (!wp.isEmpty() && m_wallpaperRaw.load(wp)) {
            m_theme.backdropPreset = "image";
            m_theme.wallpaperPath = wp;
        }
        applyThemeAll(true);
        rebuildDesktopIcons();
        refreshTaskbarStyles();
        if (m_startMenuOpen) rebuildKickoffGrid(m_startSearch ? m_startSearch->text() : "");
        fillIcons();
        fillGtk();
        statusLbl->setText("Restored T OS Default theme.");
    };

    connect(btnDefThm, &QPushButton::clicked, win, restoreDef);
    connect(btnApplyThm, &QPushButton::clicked, win, [this, themeList, fillIcons, fillGtk, statusLbl, restoreDef]() {
        auto* it = themeList->currentItem();
        if (!it) return;
        QString path = it->data(Qt::UserRole).toString();
        if (path == "__tos_default__") { restoreDef(); return; }
        if (applyThemePackFile(path)) {
            fillIcons();
            fillGtk();
            statusLbl->setText("Applied: " + QFileInfo(path).fileName());
        } else {
            statusLbl->setText("Invalid theme JSON.");
        }
    });
    connect(btnImport, &QPushButton::clicked, win, [this, fillThemes, statusLbl]() {
        QString src = pickOpenFile(m_theme, "Import Theme Pack", OSPath::activeHome(m_theme.sandboxMode), "Theme Packs (*.json)");
        if (src.isEmpty()) return;
        QString dstDir = QDir(OSPath::sandboxRoot()).filePath("themes");
        QDir().mkpath(dstDir);
        QString dst = QDir(dstDir).filePath(QFileInfo(src).fileName());
        QFile::remove(dst);
        if (QFile::copy(src, dst)) {
            fillThemes();
            statusLbl->setText("Imported " + QFileInfo(dst).fileName());
        }
    });
    connect(btnExport, &QPushButton::clicked, win, [this, win, fillThemes, statusLbl]() {
        bool ok = false;
        QString name = QInputDialog::getText(
            win, "Save Theme Pack", "Pack name:", QLineEdit::Normal,
            "Theme " + QDateTime::currentDateTime().toString("MMM d"), &ok).trimmed();
        if (!ok || name.isEmpty()) return;
        QString dstDir = QDir(OSPath::sandboxRoot()).filePath("themes");
        QDir().mkpath(dstDir);
        QString base = TAppPackage::sanitizeId(name) + ".json";
        if (saveCurrentThemePackFile(name, QDir(dstDir).filePath(base))) {
            fillThemes();
            statusLbl->setText("Saved " + base);
        }
    });
}
