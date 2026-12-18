#include "Desktop.hpp"
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QIcon>
#include <QInputDialog>
#include <QListWidget>
#include <QListWidgetItem>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QMetaObject>
#include <QPlainTextEdit>
#include <QSpinBox>
#include <thread>

void DesktopShell::openLaunchLogWindow(const QString& title, const QString& logPath) {
    AppSpec spec{"log_viewer:" + TAppPackage::sanitizeId(logPath), title, "LOG", 620, 400, "System", "#0ea5e9"};
    for (OSWindow* existing : m_windows) {
        if (existing->spec.id == spec.id) {
            if (existing->isMinimized) existing->restore();
            else existing->focusWindow();
            return;
        }
    }

    QVBoxLayout* ll = nullptr;
    OSWindow* win = spawnScriptWindow(title, 620, 400, ll, "LOG", "#0ea5e9");
    win->spec.id = spec.id;
    if (!ll) return;

    auto* pathLbl = new QLabel(m_theme.sandboxMode ? OSPath::toTosSpacePath(logPath) : logPath, win->contentWidget());
    pathLbl->setWordWrap(true);
    pathLbl->setStyleSheet(QString("font-size: 10px; color: %1; background: transparent;").arg(m_theme.textSecondary()));
    ll->addWidget(pathLbl);

    auto* te = new QPlainTextEdit(win->contentWidget());
    te->setReadOnly(true);
    te->setStyleSheet(QString(
        "QPlainTextEdit { background: %1; color: %2; border: 1px solid %3; border-radius: 6px; "
        "font-family: 'DejaVu Sans Mono', monospace; font-size: 11px; padding: 8px; }")
        .arg(m_theme.surfaceElevated(), m_theme.textPrimary(), m_theme.borderHex()));
    ll->addWidget(te, 1);

    auto reloadLog = [logPath, te]() {
        QFile lf(logPath);
        if (!lf.exists()) {
            te->setPlainText("No launch log yet. Launch the app once and click Refresh.");
        } else if (lf.open(QIODevice::ReadOnly | QIODevice::Text)) {
            QString txt = QString::fromUtf8(lf.readAll());
            te->setPlainText(txt.isEmpty() ? "(Empty log)" : txt);
        } else {
            te->setPlainText("Failed to read log file.");
        }
    };
    reloadLog();

    QString btnCss = QString(
        "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 6px; padding: 6px 12px; font-size: 11px; }"
        "QPushButton:hover { border-color: %4; }")
        .arg(m_theme.surfaceElevated(), m_theme.textPrimary(), m_theme.borderHex(), m_theme.effectiveAccent());

    auto* row = new QHBoxLayout();
    auto* btnRefresh = new QPushButton("Refresh", win->contentWidget());
    auto* btnCopy    = new QPushButton("Copy", win->contentWidget());
    auto* btnClear   = new QPushButton("Clear Log", win->contentWidget());
    auto* btnClose   = new QPushButton("Close", win->contentWidget());
    for (auto* b : {btnRefresh, btnCopy, btnClear, btnClose}) {
        b->setCursor(Qt::PointingHandCursor);
        b->setStyleSheet(btnCss);
    }

    connect(btnRefresh, &QPushButton::clicked, win, reloadLog);
    connect(btnCopy, &QPushButton::clicked, win, [te]() {
        QApplication::clipboard()->setText(te->toPlainText());
    });
    connect(btnClear, &QPushButton::clicked, win, [logPath, reloadLog]() {
        QFile lf(logPath);
        if (lf.open(QIODevice::WriteOnly | QIODevice::Truncate)) lf.close();
        reloadLog();
    });
    connect(btnClose, &QPushButton::clicked, win, [win]() { win->closeWindow(); });

    row->addWidget(btnRefresh);
    row->addWidget(btnCopy);
    row->addWidget(btnClear);
    row->addStretch();
    row->addWidget(btnClose);
    ll->addLayout(row);
}

qint64 DesktopShell::computePathBytes(const QString& path) {
    if (path.isEmpty()) return 0;
    QFileInfo fi(path);
    if (!fi.exists()) return 0;
    if (fi.isFile() || fi.isSymLink()) return fi.size();
    qint64 total = 0;
    QDirIterator it(path, QDir::Files | QDir::Hidden | QDir::System | QDir::NoSymLinks,
                    QDirIterator::Subdirectories);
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
    QString winIdKey = "app_settings:" + app.id;
    for (OSWindow* existing : m_windows) {
        if (existing->spec.id == winIdKey) {
            if (existing->isMinimized) existing->restore();
            else existing->focusWindow();
            return;
        }
    }

    AppOverrideConfig ov = m_appOverrides.value(app.id);

    QVBoxLayout* outerLay = nullptr;
    OSWindow* win = spawnScriptWindow(app.name + " — More Settings", 560, 480, outerLay, "CFG", "#0284c7");
    win->spec.id = winIdKey;
    if (!outerLay) return;
    outerLay->setContentsMargins(0, 0, 0, 0);
    outerLay->setSpacing(0);

    auto* scroll = new QScrollArea(win->contentWidget());
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->viewport()->setAutoFillBackground(false);
    scroll->setStyleSheet("QScrollArea { background: transparent; border: none; }");

    auto* body = new QWidget(scroll);
    body->setStyleSheet("background: transparent;");
    auto* lay = new QVBoxLayout(body);
    lay->setContentsMargins(18, 16, 18, 16);
    lay->setSpacing(10);

    QString inpCss = QString(
        "QLineEdit, QSpinBox { background: %1; color: %2; border: 1px solid %3; border-radius: 6px; padding: 6px 9px; font-size: 11px; }"
        "QLineEdit:focus, QSpinBox:focus { border-color: %4; }")
        .arg(m_theme.surfaceElevated(), m_theme.textPrimary(), m_theme.borderHex(), m_theme.effectiveAccent());
    QString chkCss = QString("QCheckBox { color: %1; spacing: 8px; font-size: 11px; background: transparent; }")
        .arg(m_theme.textPrimary());
    QString secBtnCss = QString(
        "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 6px; padding: 6px 12px; font-size: 11px; }"
        "QPushButton:hover { border-color: %4; }")
        .arg(m_theme.surfaceElevated(), m_theme.textPrimary(), m_theme.borderHex(), m_theme.effectiveAccent());
    QString priBtnCss = QString(
        "QPushButton { background: %1; color: %2; border: none; border-radius: 6px; padding: 6px 14px; font-size: 11px; font-weight: 600; }"
        "QPushButton:hover { background: %3; }")
        .arg(m_theme.effectiveAccent(), m_theme.accentButtonText(), m_theme.accentHoverHex());

    QString installInfo = "Built-in T OS Application";
    QString appFolder;
    QString appSizePath;
    QString dataSizePath;
    bool canChmodFolder = false;
    QString logPath = appLogPathFor(app.id);

    if (app.id.startsWith("linux:")) {
        QString lid = app.id.mid(6);
        dataSizePath = QDir(OSPath::sandboxRoot()).filePath(".appdata/" + lid);
        for (const auto& lm : m_linuxApps) {
            if (lm.id == lid) {
                appFolder = lm.appDir;
                appSizePath = lm.appDir;
                canChmodFolder = true;
                installInfo = QString("Linux Application (%1 · Sandboxed)").arg(lm.type.toUpper());
                break;
            }
        }
    } else if (app.id.startsWith("termux:")) {
        QString tid = app.id.mid(7);
        dataSizePath = QDir(OSPath::sandboxRoot()).filePath(".appdata/" + TAppPackage::sanitizeId(app.id));
        for (const auto& tm : m_termuxApps) {
            if (tm.id == tid) {
                QFileInfo binFi(tm.installDir);
                QString canon = binFi.canonicalFilePath();
                QFileInfo realFi(canon.isEmpty() ? tm.installDir : canon);
                QString parentName = realFi.dir().dirName().toLower();
                if (realFi.isFile() && parentName != "bin" && parentName != "sbin" && parentName != "usr" && parentName != "lib") {
                    appSizePath = realFi.absolutePath();
                } else {
                    appSizePath = realFi.absoluteFilePath();
                }
                installInfo = "Linux Application";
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
                canChmodFolder = true;
                installInfo = "T OS Application (.tapp)";
                break;
            }
        }
    } else if (app.id.startsWith("plugin:")) {
        installInfo = "T OS Plugin";
    } else if (app.id == "browser") {
        dataSizePath = QDir(OSPath::sandboxRoot()).filePath("BrowserData");
    } else if (!logPath.isEmpty()) {
        dataSizePath = QFileInfo(logPath).absolutePath();
    }

    auto* titleLbl = new QLabel(app.name, body);
    titleLbl->setStyleSheet(QString("font-size: 14px; font-weight: 700; color: %1; background: transparent;").arg(m_theme.textPrimary()));
    auto* infoLbl = new QLabel(installInfo, body);
    infoLbl->setWordWrap(true);
    infoLbl->setStyleSheet(QString("font-size: 11px; color: %1; background: transparent;").arg(m_theme.textSecondary()));

    auto* storageLbl = new QLabel("Storage Used: Calculating...", body);
    storageLbl->setWordWrap(true);
    storageLbl->setStyleSheet(QString(
        "font-size: 11px; font-weight: 600; color: %1; background: %2; "
        "border: 1px solid %3; border-radius: 6px; padding: 6px 10px;")
        .arg(m_theme.textPrimary(), m_theme.surfaceElevated(), m_theme.borderHex()));

    auto refreshStorage = [storageLbl, appSizePath, dataSizePath, appId = app.id]() {
        QPointer<QLabel> safeLbl(storageLbl);
        if (safeLbl) safeLbl->setText("Storage Used: Calculating...");
        std::thread([safeLbl, appSizePath, dataSizePath, appId]() {
            qint64 appBytes  = DesktopShell::computePathBytes(appSizePath);
            qint64 dataBytes = (dataSizePath != appSizePath) ? DesktopShell::computePathBytes(dataSizePath) : 0;
            qint64 total     = appBytes + dataBytes;

            QString text;
            if (appId == "browser") {
                text = QString("Storage Used: %1  (BrowserData & Cache)").arg(DesktopShell::formatBytesShort(total));
            } else if (appSizePath.isEmpty() && dataBytes == 0) {
                text = "Storage Used: Built-in (shared with T OS)";
            } else if (appBytes > 0 && dataBytes > 0) {
                text = QString("Storage Used: %1  (App: %2 · Data & Cache: %3)")
                    .arg(DesktopShell::formatBytesShort(total),
                         DesktopShell::formatBytesShort(appBytes),
                         DesktopShell::formatBytesShort(dataBytes));
            } else {
                text = QString("Storage Used: %1").arg(DesktopShell::formatBytesShort(total));
            }

            QMetaObject::invokeMethod(qApp, [safeLbl, text]() {
                if (safeLbl) safeLbl->setText(text);
            }, Qt::QueuedConnection);
        }).detach();
    };
    refreshStorage();

    lay->addWidget(titleLbl);
    lay->addWidget(infoLbl);
    lay->addWidget(storageLbl);

    auto addRow = [&](const QString& label, QWidget* w) {
        auto* r = new QHBoxLayout();
        auto* l = new QLabel(label, body);
        l->setFixedWidth(128);
        l->setStyleSheet(QString("color: %1; font-size: 11px; background: transparent;").arg(m_theme.textSecondary()));
        r->addWidget(l);
        r->addWidget(w, 1);
        lay->addLayout(r);
    };

    auto* cmdEdit = new QLineEdit(ov.startupCommand, body);
    cmdEdit->setPlaceholderText("Optional custom command (e.g. GEGL_USE_OPENCL=no gimp --no-shm --no-splash)");
    cmdEdit->setStyleSheet(inpCss);
    addRow("Startup Command", cmdEdit);

    auto* argsEdit = new QLineEdit(ov.extraArgs, body);
    argsEdit->setPlaceholderText("Optional flags (e.g. --no-shm --no-splash)");
    argsEdit->setStyleSheet(inpCss);
    addRow("Extra Arguments", argsEdit);

    auto* envEdit = new QLineEdit(ov.envVars, body);
    envEdit->setPlaceholderText("KEY=VALUE pairs (e.g. GEGL_USE_OPENCL=no LIBGL_ALWAYS_SOFTWARE=1)");
    envEdit->setStyleSheet(inpCss);
    addRow("Environment Vars", envEdit);

    auto* icoRow = new QHBoxLayout();
    icoRow->setContentsMargins(0, 0, 0, 0);
    icoRow->setSpacing(6);
    auto* icoEdit = new QLineEdit(m_theme.sandboxMode ? OSPath::toTosSpacePath(ov.customIconPath) : ov.customIconPath, body);
    icoEdit->setPlaceholderText("Optional custom icon (.png / .svg / .jpg)");
    icoEdit->setStyleSheet(inpCss);
    auto* icoPickBtn = new QPushButton("Browse...", body);
    icoPickBtn->setCursor(Qt::PointingHandCursor);
    icoPickBtn->setStyleSheet(secBtnCss);
    connect(icoPickBtn, &QPushButton::clicked, win, [this, icoEdit]() {
        QString p = pickOpenFile(m_theme, "Choose App Icon", OSPath::activeHome(m_theme.sandboxMode),
                                 "Images (*.png *.svg *.jpg *.jpeg *.webp *.ico)");
        if (!p.isEmpty()) icoEdit->setText(m_theme.sandboxMode ? OSPath::toTosSpacePath(p) : p);
    });
    icoRow->addWidget(icoEdit, 1);
    icoRow->addWidget(icoPickBtn);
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
    wSpin->setStyleSheet(inpCss);
    auto* hSpin = new QSpinBox(body);
    hSpin->setRange(0, 2160);
    hSpin->setSpecialValueText("Default");
    hSpin->setPrefix("H: ");
    hSpin->setValue(ov.winHeight);
    hSpin->setStyleSheet(inpCss);
    sizeRow->addWidget(wSpin);
    sizeRow->addWidget(hSpin);
    auto* sizeWrap = new QWidget(body);
    sizeWrap->setStyleSheet("background: transparent;");
    sizeWrap->setLayout(sizeRow);
    addRow("Window Size", sizeWrap);

    auto* embedChk = new QCheckBox("Embed window inside T OS (uncheck to launch native)", body);
    embedChk->setChecked(ov.embedInOS);
    embedChk->setStyleSheet(chkCss);
    lay->addWidget(embedChk);

    auto* autoChk = new QCheckBox("Auto-launch this app when T OS boots", body);
    autoChk->setChecked(ov.autostart);
    autoChk->setStyleSheet(chkCss);
    lay->addWidget(autoChk);

    auto* netChk = new QCheckBox("Allow network access (uncheck for offline container)", body);
    netChk->setChecked(ov.enableNetwork);
    netChk->setStyleSheet(chkCss);
    auto* landlockChk = new QCheckBox("Enable kernel Landlock LSM filesystem sandbox", body);
    landlockChk->setChecked(ov.enableLandlock);
    landlockChk->setStyleSheet(chkCss);
    if (app.id.startsWith("linux:")) {
        lay->addWidget(netChk);
        lay->addWidget(landlockChk);
    } else {
        netChk->hide();
        landlockChk->hide();
    }

    bool isPinnedDesk = app.id.startsWith("linux:")  ? m_pinnedLinuxApps.contains(app.id)
                      : app.id.startsWith("termux:") ? m_pinnedTermuxApps.contains(app.id)
                      : app.id.startsWith("tapp:")   ? m_pinnedTApps.contains(app.id)
                      : !m_hiddenApps.contains(app.id);
    auto* pinDeskChk = new QCheckBox("Show shortcut on Desktop", body);
    pinDeskChk->setChecked(isPinnedDesk);
    pinDeskChk->setStyleSheet(chkCss);
    lay->addWidget(pinDeskChk);

    auto* pinFavChk = new QCheckBox("Pin to Launcher Favorites", body);
    pinFavChk->setChecked(m_favorites.contains(app.id));
    pinFavChk->setStyleSheet(chkCss);
    lay->addWidget(pinFavChk);

    auto* statusLbl = new QLabel("", body);
    statusLbl->setStyleSheet("color: #10b981; font-size: 11px; background: transparent;");
    lay->addWidget(statusLbl);

    auto* toolsRow = new QHBoxLayout();
    if (canChmodFolder && !appFolder.isEmpty()) {
        auto* chmodBtn = new QPushButton("Fix Permissions", body);
        chmodBtn->setCursor(Qt::PointingHandCursor);
        chmodBtn->setStyleSheet(secBtnCss);
        connect(chmodBtn, &QPushButton::clicked, win, [appFolder, statusLbl]() {
            const auto perms = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
                               QFileDevice::ReadGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::ExeOther;
            int count = 0;
            for (const QString& sub : QStringList{".", "usr/bin", "bin", "shared/bin", "usr/games"}) {
                QDir d(QDir(appFolder).filePath(sub));
                if (!d.exists()) continue;
                for (const QFileInfo& fi : d.entryInfoList(QDir::Files | QDir::NoSymLinks)) {
                    if (sub == "." && fi.fileName() != "AppRun" && fi.fileName() != "sharun") continue;
                    if (QFile::setPermissions(fi.absoluteFilePath(), perms)) ++count;
                }
            }
            statusLbl->setText(QString("Marked %1 binary/script file(s) executable.").arg(count));
        });
        toolsRow->addWidget(chmodBtn);
    }
    if (!logPath.isEmpty()) {
        auto* logBtn = new QPushButton("View Launch Log", body);
        logBtn->setCursor(Qt::PointingHandCursor);
        logBtn->setStyleSheet(secBtnCss);
        connect(logBtn, &QPushButton::clicked, win, [this, appName = app.name, logPath]() {
            openLaunchLogWindow(appName + " — Launch Log", logPath);
        });
        toolsRow->addWidget(logBtn);
    }
    if (app.id.startsWith("linux:")) {
        QString lid = app.id.mid(6);
        auto* wipeDataBtn = new QPushButton("Reset App Data", body);
        wipeDataBtn->setCursor(Qt::PointingHandCursor);
        wipeDataBtn->setStyleSheet(secBtnCss);
        connect(wipeDataBtn, &QPushButton::clicked, win, [win, lid, appName = app.name, statusLbl, refreshStorage]() {
            if (QMessageBox::question(win, "Reset App Data",
                    QString("Clear all sandboxed config/cache data for %1?\nThe app itself stays installed.").arg(appName))
                != QMessageBox::Yes) return;
            QString dataDir = QDir(OSPath::sandboxRoot()).filePath(".appdata/" + lid);
            QDir(dataDir).removeRecursively();
            QDir().mkpath(dataDir);
            statusLbl->setText("Sandboxed app data reset cleanly.");
            refreshStorage();
        });
        toolsRow->addWidget(wipeDataBtn);
    }
    auto* resetBtn = new QPushButton("Reset Defaults", body);
    resetBtn->setCursor(Qt::PointingHandCursor);
    resetBtn->setStyleSheet(secBtnCss);
    connect(resetBtn, &QPushButton::clicked, win, [cmdEdit, argsEdit, envEdit, icoEdit, wSpin, hSpin, embedChk, autoChk, netChk, landlockChk, statusLbl]() {
        cmdEdit->clear();
        argsEdit->clear();
        envEdit->clear();
        icoEdit->clear();
        wSpin->setValue(0);
        hSpin->setValue(0);
        embedChk->setChecked(true);
        autoChk->setChecked(false);
        netChk->setChecked(true);
        landlockChk->setChecked(true);
        statusLbl->setText("Defaults restored. Click Save Settings to apply.");
    });
    toolsRow->addWidget(resetBtn);
    toolsRow->addStretch();
    lay->addLayout(toolsRow);

    lay->addStretch();

    auto* btnRow = new QHBoxLayout();
    btnRow->addStretch();
    auto* cancelBtn = new QPushButton("Cancel", body);
    auto* saveBtn   = new QPushButton("Save Settings", body);
    cancelBtn->setCursor(Qt::PointingHandCursor);
    saveBtn->setCursor(Qt::PointingHandCursor);
    cancelBtn->setStyleSheet(secBtnCss);
    saveBtn->setStyleSheet(priBtnCss);
    connect(cancelBtn, &QPushButton::clicked, win, [win]() { win->closeWindow(); });
    connect(saveBtn, &QPushButton::clicked, win, [this, win, app, cmdEdit, argsEdit, envEdit, icoEdit, wSpin, hSpin, embedChk, autoChk, netChk, landlockChk, pinDeskChk, pinFavChk]() {
        AppOverrideConfig next;
        next.startupCommand = cmdEdit->text().trimmed();
        next.extraArgs      = argsEdit->text().trimmed();
        next.envVars        = envEdit->text().trimmed();
        next.customIconPath = OSPath::fromTosSpacePath(icoEdit->text().trimmed());
        next.winWidth       = wSpin->value();
        next.winHeight      = hSpin->value();
        next.embedInOS      = embedChk->isChecked();
        next.autostart      = autoChk->isChecked();
        next.enableNetwork  = netChk->isChecked();
        next.enableLandlock = landlockChk->isChecked();

        if (next.startupCommand.isEmpty() && next.extraArgs.isEmpty() && next.envVars.isEmpty() &&
            next.customIconPath.isEmpty() &&
            next.winWidth == 0 && next.winHeight == 0 && next.embedInOS && !next.autostart &&
            next.enableNetwork && next.enableLandlock) {
            m_appOverrides.remove(app.id);
        } else {
            m_appOverrides.insert(app.id, next);
        }

        if (pinFavChk->isChecked()) m_favorites.insert(app.id);
        else m_favorites.remove(app.id);

        if (app.id.startsWith("linux:")) {
            if (pinDeskChk->isChecked()) m_pinnedLinuxApps.insert(app.id);
            else m_pinnedLinuxApps.remove(app.id);
        } else if (app.id.startsWith("termux:")) {
            if (pinDeskChk->isChecked()) m_pinnedTermuxApps.insert(app.id);
            else m_pinnedTermuxApps.remove(app.id);
        } else if (app.id.startsWith("tapp:")) {
            if (pinDeskChk->isChecked()) m_pinnedTApps.insert(app.id);
            else m_pinnedTApps.remove(app.id);
        } else {
            if (pinDeskChk->isChecked()) m_hiddenApps.remove(app.id);
            else m_hiddenApps.insert(app.id);
        }

        rebuildDesktopIcons();
        scheduleSaveConfig();
        win->closeWindow();
    });
    btnRow->addWidget(cancelBtn);
    btnRow->addWidget(saveBtn);
    lay->addLayout(btnRow);

    scroll->setWidget(body);
    outerLay->addWidget(scroll, 1);
}

void DesktopShell::scheduleSaveConfig() {
    if (m_saveDebounce) m_saveDebounce->start();
}

void DesktopShell::loadConfig() {
    QString path = configFilePath();
    if (!QFileInfo::exists(path) && QFileInfo::exists("config.json")) {
        path = "config.json";
    }
    bool loadedFile = false;
    QFile f(path);
    if (f.open(QIODevice::ReadOnly)) {
        loadedFile = true;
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
            QString loaded = loadCustomFontFile(m_theme.customFontPath);
            if (!loaded.isEmpty() && m_theme.fontFamily.isEmpty()) m_theme.fontFamily = loaded;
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

        m_hiddenApps.clear();
        for (const auto& v : obj.value("hiddenDesktopApps").toArray()) m_hiddenApps.insert(v.toString());

        m_pinnedTApps.clear();
        for (const auto& v : obj.value("pinnedTApps").toArray()) m_pinnedTApps.insert(v.toString());

        m_pinnedLinuxApps.clear();
        for (const auto& v : obj.value("pinnedLinuxApps").toArray()) m_pinnedLinuxApps.insert(v.toString());

        m_pinnedTermuxApps.clear();
        for (const auto& v : obj.value("pinnedTermuxApps").toArray()) m_pinnedTermuxApps.insert(v.toString());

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

        if (obj.contains("favorites")) {
            m_favorites.clear();
            for (const auto& v : obj.value("favorites").toArray()) m_favorites.insert(v.toString());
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

    if (!loadedFile) {
        m_theme.glassEnabled = false;
        m_iconThemeName.clear();
        m_hiddenApps = {
            "code_editor", "cleaner", "installer",
            "media_viewer", "screen_recorder", "task_manager"
        };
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
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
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

        QJsonArray hiddenArr;
        for (const QString& id : m_hiddenApps) hiddenArr.append(id);
        obj["hiddenDesktopApps"] = hiddenArr;

        QJsonArray pinnedArr;
        for (const QString& id : m_pinnedTApps) pinnedArr.append(id);
        obj["pinnedTApps"] = pinnedArr;

        QJsonArray pinnedLinuxArr;
        for (const QString& id : m_pinnedLinuxApps) pinnedLinuxArr.append(id);
        obj["pinnedLinuxApps"] = pinnedLinuxArr;

        QJsonArray pinnedTermuxArr;
        for (const QString& id : m_pinnedTermuxApps) pinnedTermuxArr.append(id);
        obj["pinnedTermuxApps"] = pinnedTermuxArr;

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

        QJsonArray favArr;
        for (const QString& id : m_favorites) favArr.append(id);
        obj["favorites"] = favArr;

        QJsonObject posObj;
        for (auto it = m_iconGridPos.begin(); it != m_iconGridPos.end(); ++it) {
            posObj[it.key()] = QJsonArray{it.value().x(), it.value().y()};
        }
        obj["iconPositions"] = posObj;

        f.write(QJsonDocument(obj).toJson());
    }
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
    if (!prefix.isEmpty()) {
        extra.prepend(QDir(prefix).filePath("share/icons"));
    }
    for (const QString& p : extra) {
        if (!paths.contains(p)) paths.append(p);
    }
    QIcon::setThemeSearchPaths(paths);
}

QStringList DesktopShell::availableIconThemes() const {
    QSet<QString> seen;
    QStringList result;
    QStringList searchDirs = {
        "/usr/share/icons",
        "/usr/local/share/icons",
        QDir::home().filePath(".local/share/icons"),
        QDir::home().filePath(".icons"),
        QDir(OSPath::sandboxRoot()).filePath("icons")
    };
    QString prefix = qEnvironmentVariable("PREFIX");
    if (!prefix.isEmpty()) {
        searchDirs.prepend(QDir(prefix).filePath("share/icons"));
    }
    for (const QString& base : searchDirs) {
        QDir d(base);
        if (!d.exists()) continue;
        for (const QFileInfo& fi : d.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase)) {
            QString name = fi.fileName();
            if (name == "default" || name == "hicolor" || name == "locolor" || seen.contains(name)) continue;
            QString idxFile = QDir(fi.absoluteFilePath()).filePath("index.theme");
            if (!QFileInfo::exists(idxFile)) continue;
            QFile f(idxFile);
            if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
                QString content = QString::fromUtf8(f.readAll());
                if (!content.contains("Directories=")) continue;
            }
            seen.insert(name);
            result.push_back(name);
        }
    }
    result.sort(Qt::CaseInsensitive);
    return result;
}

QStringList DesktopShell::availableGtkThemes() const {
    QSet<QString> seen;
    QStringList result;
    QStringList searchDirs = {
        "/usr/share/themes",
        "/usr/local/share/themes",
        QDir::home().filePath(".local/share/themes"),
        QDir::home().filePath(".themes"),
        QDir(OSPath::sandboxRoot()).filePath("themes")
    };
    QString prefix = qEnvironmentVariable("PREFIX");
    if (!prefix.isEmpty()) {
        searchDirs.prepend(QDir(prefix).filePath("share/themes"));
    }
    for (const QString& base : searchDirs) {
        QDir d(base);
        if (!d.exists()) continue;
        for (const QFileInfo& fi : d.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase)) {
            QString name = fi.fileName();
            if (seen.contains(name)) continue;
            QDir td(fi.absoluteFilePath());
            if (!td.exists("gtk-3.0") && !td.exists("gtk-4.0") && !td.exists("index.theme")) continue;
            seen.insert(name);
            result.push_back(name);
        }
    }
    result.sort(Qt::CaseInsensitive);
    return result;
}

QString DesktopShell::findDirectThemeIconFile(const QString& themeName, const QString& iconName) const {
    if (themeName.isEmpty() || iconName.isEmpty()) return {};
    QStringList searchDirs = {
        QDir(OSPath::sandboxRoot()).filePath("icons"),
        QDir::home().filePath(".local/share/icons"),
        QDir::home().filePath(".icons"),
        "/usr/local/share/icons",
        "/usr/share/icons"
    };
    QString prefix = qEnvironmentVariable("PREFIX");
    if (!prefix.isEmpty()) {
        searchDirs.prepend(QDir(prefix).filePath("share/icons"));
    }
    const QStringList subDirs = {
        "128x128/apps", "64x64/apps", "48x48/apps", "scalable/apps",
        "apps/128", "apps/64", "apps/48", "apps/scalable",
        "128x128/places", "64x64/places", "48x48/places", "scalable/places",
        "places/128", "places/64", "places/48", "places/scalable",
        "128x128/mimetypes", "64x64/mimetypes", "48x48/mimetypes", "scalable/mimetypes",
        "mimetypes/128", "mimetypes/64", "mimetypes/48", "mimetypes/scalable",
        "128x128/categories", "64x64/categories", "48x48/categories", "scalable/categories"
    };
    const QStringList exts = {".png", ".svg", ".webp"};
    for (const QString& base : searchDirs) {
        QDir themeRoot(QDir(base).filePath(themeName));
        if (!themeRoot.exists()) continue;
        for (const QString& sub : subDirs) {
            QDir sd(themeRoot.filePath(sub));
            if (!sd.exists()) continue;
            for (const QString& ext : exts) {
                QString cand = sd.filePath(iconName + ext);
                if (QFileInfo::exists(cand) && QFileInfo(cand).isFile()) {
                    return cand;
                }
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

    QStringList candidates = kMap.value(iconKey);
    if (candidates.isEmpty()) {
        candidates.push_back(iconKey);
        candidates.push_back(iconKey.toLower());
    }

    QString safeTheme = TAppPackage::sanitizeId(m_iconThemeName);
    QString safeId    = TAppPackage::sanitizeId(iconKey);
    QString cacheDir  = QDir(OSPath::sandboxRoot()).filePath(".cache/icontheme/" + safeTheme);
    QString cachedPng = QDir(cacheDir).filePath(safeId + ".png");
    if (QFileInfo::exists(cachedPng)) return cachedPng;

    if (QIcon::themeName() != m_iconThemeName) {
        QIcon::setThemeName(m_iconThemeName);
    }

    for (const QString& cand : candidates) {
        QString direct = findDirectThemeIconFile(m_iconThemeName, cand);
        if (!direct.isEmpty()) {
            QPixmap pm(direct);
            if (pm.isNull()) pm = QIcon(direct).pixmap(128, 128);
            if (!pm.isNull()) {
                QDir().mkpath(cacheDir);
                if (pm.scaled(128, 128, Qt::KeepAspectRatio, Qt::SmoothTransformation).save(cachedPng, "PNG")) {
                    return cachedPng;
                }
                return direct;
            }
        }
        QIcon ico = QIcon::fromTheme(cand);
        if (ico.isNull()) continue;
        QPixmap pm = ico.pixmap(128, 128);
        if (pm.isNull()) continue;
        QDir().mkpath(cacheDir);
        if (pm.save(cachedPng, "PNG")) {
            return cachedPng;
        }
    }
    return {};
}

void DesktopShell::applyIconPack(const QString& themeName, bool rebuild) {
    m_iconThemeName = themeName.trimmed();
    initIconThemeSearchPaths();
    if (m_iconThemeName.isEmpty()) {
        QIcon::setThemeName(m_defaultIconThemeName);
    } else {
        QIcon::setThemeName(m_iconThemeName);
    }
    syncGtkThemeEnvironment(true);
    if (rebuild) {
        rebuildDesktopIcons();
        refreshTaskbarStyles();
        if (m_startMenuOpen) {
            rebuildKickoffGrid(m_startSearch ? m_startSearch->text() : "");
        }
        scheduleSaveConfig();
    }
}

void DesktopShell::syncGtkThemeEnvironment(bool force) {
    QString key = QString("%1|%2|%3|%4")
        .arg(m_theme.darkMode ? 1 : 0)
        .arg(m_gtkThemeName.trimmed(), m_iconThemeName)
        .arg(m_theme.sandboxMode ? 1 : 0);
    if (!force && key == m_lastGtkSyncKey) return;
    m_lastGtkSyncKey = key;

    QString gtkTheme = m_gtkThemeName.trimmed();
    if (gtkTheme.isEmpty()) {
        gtkTheme = m_theme.darkMode ? "Adwaita:dark" : "Adwaita";
    }
    qputenv("GTK_THEME", gtkTheme.toUtf8());
    if (!m_iconThemeName.isEmpty()) {
        qputenv("ICON_THEME", m_iconThemeName.toUtf8());
    } else {
        qunsetenv("ICON_THEME");
    }

    QStringList cfgHomes = {QDir(OSPath::sandboxRoot()).filePath(".config")};
    if (isStandaloneOS() || !m_theme.sandboxMode) {
        QString realCfg = QDir::home().filePath(".config");
        if (!cfgHomes.contains(realCfg)) cfgHomes.push_back(realCfg);
    }
    for (const QString& cfgRoot : cfgHomes) {
        for (const QString& sub : QStringList{"gtk-3.0", "gtk-4.0"}) {
            QString dir = QDir(cfgRoot).filePath(sub);
            QDir().mkpath(dir);
            QFile f(QDir(dir).filePath("settings.ini"));
            if (f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
                QString ini = "[Settings]\n";
                ini += QString("gtk-application-prefer-dark-theme=%1\n").arg(m_theme.darkMode ? 1 : 0);
                if (!m_gtkThemeName.trimmed().isEmpty()) {
                    ini += QString("gtk-theme-name=%1\n").arg(m_gtkThemeName.trimmed());
                }
                if (!m_iconThemeName.isEmpty()) {
                    ini += QString("gtk-icon-theme-name=%1\n").arg(m_iconThemeName);
                }
                f.write(ini.toUtf8());
                f.close();
            }
        }
    }
}

void DesktopShell::seedDefaultThemePacks() const {
    QString userThemes = QDir(OSPath::sandboxRoot()).filePath("themes");
    QDir().mkpath(userThemes);
    QDir d(userThemes);
    if (!d.entryList(QStringList{"*.json"}, QDir::Files).isEmpty()) return;

    struct SeedPack {
        const char* file;
        const char* name;
        bool dark;
        const char* accent;
        const char* backdrop;
        int blur;
        int radius;
        int tbOpacity;
    };
    const SeedPack packs[] = {
        {"nord_frost.json",   "Nord Frost",   true,  "#88c0d0", "mist",   30, 12, 62},
        {"gruvbox_dark.json", "Gruvbox Dark", true,  "#fabd2f", "sand",   24, 10, 68},
        {"paper_light.json",  "Paper Light",  false, "#2563eb", "paper",  26, 12, 58}
    };
    for (const auto& sp : packs) {
        QJsonObject obj;
        obj["name"]           = sp.name;
        obj["darkMode"]       = sp.dark;
        obj["accentHex"]      = sp.accent;
        obj["glassEnabled"]   = true;
        obj["glassBlur"]      = sp.blur;
        obj["cornerRadius"]   = sp.radius;
        obj["taskbarOpacity"] = sp.tbOpacity;
        obj["taskbarHeight"]  = 46;
        obj["backdropPreset"] = sp.backdrop;
        obj["wallpaper"]      = "";
        obj["iconPack"]       = "";
        obj["gtkTheme"]       = "";
        QFile f(d.filePath(sp.file));
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            f.write(QJsonDocument(obj).toJson());
            f.close();
        }
    }
}

QStringList DesktopShell::availableThemePackFiles() const {
    QStringList files;
    const QStringList dirs = {
        QDir(OSPath::sandboxRoot()).filePath("themes"),
        "/usr/share/tos/themes"
    };
    for (const QString& dirPath : dirs) {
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
    QJsonObject obj = doc.object();

    if (obj.contains("darkMode"))       m_theme.darkMode       = obj.value("darkMode").toBool(m_theme.darkMode);
    if (obj.contains("accentHex"))      m_theme.accentHex      = obj.value("accentHex").toString(m_theme.accentHex);
    if (obj.contains("glassEnabled"))   m_theme.glassEnabled   = obj.value("glassEnabled").toBool(m_theme.glassEnabled);
    if (obj.contains("glassBlur"))      m_theme.glassBlur      = qBound(0, obj.value("glassBlur").toInt(m_theme.glassBlur), 60);
    if (obj.contains("cornerRadius"))   m_theme.cornerRadius   = qBound(0, obj.value("cornerRadius").toInt(m_theme.cornerRadius), 20);
    if (obj.contains("taskbarOpacity")) m_theme.taskbarOpacity = qBound(20, obj.value("taskbarOpacity").toInt(m_theme.taskbarOpacity), 100);
    if (obj.contains("taskbarHeight"))  m_theme.taskbarHeight  = qBound(34, obj.value("taskbarHeight").toInt(m_theme.taskbarHeight), 68);
    if (obj.contains("backdropPreset")) m_theme.backdropPreset = obj.value("backdropPreset").toString(m_theme.backdropPreset);
    QString packGtk = obj.value("gtkTheme").toString().trimmed();
    if (!packGtk.isEmpty()) m_gtkThemeName = packGtk;

    QString wp = obj.value("wallpaper").toString().trimmed();
    if (!wp.isEmpty()) {
        QString resolvedWp = wp;
        if (!QFileInfo::exists(resolvedWp)) {
            resolvedWp = QDir(QFileInfo(jsonPath).absolutePath()).filePath(wp);
        }
        if (!QFileInfo::exists(resolvedWp)) {
            resolvedWp = findAssetPath(wp);
        }
        if (!resolvedWp.isEmpty() && QFileInfo::exists(resolvedWp) && m_wallpaperRaw.load(resolvedWp)) {
            m_theme.wallpaperPath = resolvedWp;
            m_theme.backdropPreset = "image";
        }
    } else if (m_theme.backdropPreset != "image") {
        m_theme.wallpaperPath.clear();
        m_wallpaperRaw = QPixmap();
    }

    QString packIcon = obj.value("iconPack").toString().trimmed();
    if (!packIcon.isEmpty()) {
        applyIconPack(packIcon, false);
    }

    applyThemeAll(true);
    rebuildDesktopIcons();
    refreshTaskbarStyles();
    if (m_startMenuOpen) {
        rebuildKickoffGrid(m_startSearch ? m_startSearch->text() : "");
    }
    return true;
}

bool DesktopShell::saveCurrentThemePackFile(const QString& name, const QString& outPath) const {
    QJsonObject obj;
    obj["name"]           = name;
    obj["darkMode"]       = m_theme.darkMode;
    obj["accentHex"]      = m_theme.accentHex;
    obj["glassEnabled"]   = m_theme.glassEnabled;
    obj["glassBlur"]      = m_theme.glassBlur;
    obj["cornerRadius"]   = m_theme.cornerRadius;
    obj["taskbarOpacity"] = m_theme.taskbarOpacity;
    obj["taskbarHeight"]  = m_theme.taskbarHeight;
    obj["backdropPreset"] = m_theme.backdropPreset;
    obj["wallpaper"]      = m_theme.wallpaperPath;
    obj["iconPack"]       = m_iconThemeName;
    obj["gtkTheme"]       = m_gtkThemeName;

    QDir().mkpath(QFileInfo(outPath).absolutePath());
    QFile f(outPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    f.write(QJsonDocument(obj).toJson());
    f.close();
    return true;
}

void DesktopShell::openAppearancePacksDialog() {
    const QString winIdKey = "appearance_packs";
    for (OSWindow* existing : m_windows) {
        if (existing->spec.id == winIdKey) {
            if (existing->isMinimized) existing->restore();
            else existing->focusWindow();
            return;
        }
    }

    QVBoxLayout* lay = nullptr;
    OSWindow* win = spawnScriptWindow("Icon Packs & Theme Packs", 560, 500, lay, "THM", "#8b5cf6");
    win->spec.id = winIdKey;
    refreshTaskbarStyles();
    if (!lay) return;
    lay->setContentsMargins(18, 16, 18, 16);
    lay->setSpacing(10);

    auto* icoCard = new QFrame(win->contentWidget());
    auto* icLay = new QVBoxLayout(icoCard);
    icLay->setContentsMargins(12, 10, 12, 10);
    icLay->setSpacing(8);

    auto* icTitle = new QLabel("System Icon Pack (/usr/share/icons, $PREFIX/share/icons, ~/TOS_Space/icons)", icoCard);
    icLay->addWidget(icTitle);

    auto* icRow = new QHBoxLayout();
    auto* iconCombo = new QComboBox(icoCard);
    auto* btnRescanIcons = new QPushButton("Rescan", icoCard);
    auto* btnApplyIcons  = new QPushButton("Apply Icons", icoCard);
    btnRescanIcons->setCursor(Qt::PointingHandCursor);
    btnApplyIcons->setCursor(Qt::PointingHandCursor);
    icRow->addWidget(iconCombo, 1);
    icRow->addWidget(btnRescanIcons);
    icRow->addWidget(btnApplyIcons);
    icLay->addLayout(icRow);

    auto* gtkRow = new QHBoxLayout();
    auto* gtkLbl = new QLabel("GTK App Theme:", icoCard);
    auto* gtkCombo = new QComboBox(icoCard);
    gtkCombo->setEditable(true);
    gtkRow->addWidget(gtkLbl);
    gtkRow->addWidget(gtkCombo, 1);
    icLay->addLayout(gtkRow);

    lay->addWidget(icoCard);

    auto populateIconCombo = [this, iconCombo]() {
        iconCombo->clear();
        iconCombo->addItem("T OS Built-in (Default)", "");
        for (const QString& name : availableIconThemes()) {
            iconCombo->addItem(name, name);
        }
        int idx = iconCombo->findData(m_iconThemeName);
        if (idx >= 0) iconCombo->setCurrentIndex(idx);
    };
    auto populateGtkCombo = [this, gtkCombo]() {
        gtkCombo->clear();
        gtkCombo->addItem("Auto (Adwaita / Adwaita:dark)", "");
        for (const QString& name : availableGtkThemes()) {
            gtkCombo->addItem(name, name);
        }
        if (m_gtkThemeName.isEmpty()) {
            gtkCombo->setCurrentIndex(0);
        } else {
            int idx = gtkCombo->findData(m_gtkThemeName);
            if (idx >= 0) gtkCombo->setCurrentIndex(idx);
            else gtkCombo->setEditText(m_gtkThemeName);
        }
    };
    populateIconCombo();
    populateGtkCombo();

    auto* thmCard = new QFrame(win->contentWidget());
    auto* thLay = new QVBoxLayout(thmCard);
    thLay->setContentsMargins(12, 10, 12, 10);
    thLay->setSpacing(8);

    auto* thTitle = new QLabel("T OS Theme Packs (~/TOS_Space/themes & /usr/share/tos/themes)", thmCard);
    thLay->addWidget(thTitle);

    auto* themeList = new QListWidget(thmCard);
    thLay->addWidget(themeList, 1);

    auto populateThemes = [this, themeList]() {
        themeList->clear();
        auto* defIt = new QListWidgetItem("T OS Default  ·  Dark  ·  Custom Icons & Wallpaper", themeList);
        defIt->setData(Qt::UserRole, "__tos_default__");
        for (const QString& path : availableThemePackFiles()) {
            QFile f(path);
            QString label = QFileInfo(path).completeBaseName();
            if (f.open(QIODevice::ReadOnly)) {
                QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
                QString n = o.value("name").toString();
                bool dm = o.value("darkMode").toBool(true);
                QString acc = o.value("accentHex").toString();
                if (!n.isEmpty()) {
                    label = QString("%1  ·  %2  ·  Accent %3").arg(n, dm ? "Dark" : "Light", acc);
                }
            }
            auto* it = new QListWidgetItem(label, themeList);
            it->setData(Qt::UserRole, path);
        }
        if (themeList->count() > 0) themeList->setCurrentRow(0);
    };
    populateThemes();

    auto* thBtnRow = new QHBoxLayout();
    auto* btnApplyTheme   = new QPushButton("Apply Theme Pack", thmCard);
    auto* btnDefaultTheme = new QPushButton("T OS Default", thmCard);
    auto* btnImportTheme  = new QPushButton("Import .json...", thmCard);
    auto* btnExportTheme  = new QPushButton("Save Current as Pack...", thmCard);
    btnApplyTheme->setCursor(Qt::PointingHandCursor);
    btnDefaultTheme->setCursor(Qt::PointingHandCursor);
    btnImportTheme->setCursor(Qt::PointingHandCursor);
    btnExportTheme->setCursor(Qt::PointingHandCursor);
    thBtnRow->addWidget(btnApplyTheme);
    thBtnRow->addWidget(btnDefaultTheme);
    thBtnRow->addWidget(btnImportTheme);
    thBtnRow->addWidget(btnExportTheme);
    thBtnRow->addStretch();
    thLay->addLayout(thBtnRow);

    lay->addWidget(thmCard, 1);

    auto* statusLbl = new QLabel("", win->contentWidget());
    statusLbl->setStyleSheet("color: #10b981; font-size: 11px; background: transparent;");
    lay->addWidget(statusLbl);

    auto applyDialogTheme = [icoCard, thmCard, icTitle, thTitle, gtkLbl, iconCombo, gtkCombo, themeList,
                             btnRescanIcons, btnApplyIcons, btnApplyTheme, btnDefaultTheme, btnImportTheme, btnExportTheme](const OSTheme& t) {
        QString cardCss = QString("QFrame { background: %1; border: 1px solid %2; border-radius: 9px; }")
            .arg(t.surfaceElevated(), t.borderHex());
        QString secBtnCss = QString(
            "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 6px; padding: 6px 12px; font-size: 11px; }"
            "QPushButton:hover { border-color: %4; }")
            .arg(t.surfaceElevated(), t.textPrimary(), t.borderHex(), t.effectiveAccent());
        QString priBtnCss = QString(
            "QPushButton { background: %1; color: %2; border: none; border-radius: 6px; padding: 6px 14px; font-size: 11px; font-weight: 600; }"
            "QPushButton:hover { background: %3; }")
            .arg(t.effectiveAccent(), t.accentButtonText(), t.accentHoverHex());
        QString comboCss = QString(
            "QComboBox, QLineEdit { background: %1; color: %2; border: 1px solid %3; border-radius: 6px; padding: 5px 10px; font-size: 11px; }"
            "QComboBox QAbstractItemView { background: %4; color: %2; selection-background-color: %5; selection-color: %6; border: 1px solid %3; }")
            .arg(t.surfaceElevated(), t.textPrimary(), t.borderHex(),
                 t.darkMode ? "#18181b" : "#ffffff", t.effectiveAccent(), t.accentButtonText());

        icoCard->setStyleSheet(cardCss);
        thmCard->setStyleSheet(cardCss);
        icTitle->setStyleSheet(QString("color: %1; font-size: 12px; font-weight: 700; background: transparent; border: none;").arg(t.textPrimary()));
        thTitle->setStyleSheet(QString("color: %1; font-size: 12px; font-weight: 700; background: transparent; border: none;").arg(t.textPrimary()));
        gtkLbl->setStyleSheet(QString("color: %1; font-size: 11px; background: transparent; border: none;").arg(t.textSecondary()));
        iconCombo->setStyleSheet(comboCss);
        gtkCombo->setStyleSheet(comboCss);
        btnRescanIcons->setStyleSheet(secBtnCss);
        btnApplyIcons->setStyleSheet(priBtnCss);
        btnApplyTheme->setStyleSheet(priBtnCss);
        btnDefaultTheme->setStyleSheet(secBtnCss);
        btnImportTheme->setStyleSheet(secBtnCss);
        btnExportTheme->setStyleSheet(secBtnCss);
        themeList->setStyleSheet(QString(
            "QListWidget { background: %1; color: %2; border: 1px solid %3; border-radius: 7px; padding: 4px; font-size: 11px; }"
            "QListWidget::item { padding: 7px 10px; border-radius: 5px; }"
            "QListWidget::item:selected { background: %4; color: %5; }")
            .arg(t.darkMode ? "#141418" : "#ffffff", t.textPrimary(), t.borderHex(),
                 t.effectiveAccent(), t.accentButtonText()));
    };
    applyDialogTheme(m_theme);
    win->onThemeChanged = applyDialogTheme;

    connect(btnRescanIcons, &QPushButton::clicked, win, [this, populateIconCombo, populateGtkCombo, statusLbl]() {
        QDir(QDir(OSPath::sandboxRoot()).filePath(".cache/icontheme")).removeRecursively();
        populateIconCombo();
        populateGtkCombo();
        statusLbl->setText("Cleared icon cache and rescanned icon & GTK theme directories.");
    });
    connect(btnApplyIcons, &QPushButton::clicked, win, [this, iconCombo, gtkCombo, statusLbl]() {
        int gIdx = gtkCombo->currentIndex();
        if (gIdx == 0 && gtkCombo->currentText() == gtkCombo->itemText(0)) {
            m_gtkThemeName.clear();
        } else if (gIdx >= 0 && gtkCombo->currentText() == gtkCombo->itemText(gIdx)) {
            m_gtkThemeName = gtkCombo->itemData(gIdx).toString().trimmed();
        } else {
            m_gtkThemeName = gtkCombo->currentText().trimmed();
        }
        QString chosen = iconCombo->currentData().toString();
        applyIconPack(chosen, true);
        statusLbl->setText(chosen.isEmpty()
            ? "Applied T OS built-in icons & synced GTK theme."
            : ("Applied icon pack: " + chosen));
    });
    auto restoreTosDefaultTheme = [this, populateIconCombo, populateGtkCombo, statusLbl]() {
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
        QString defWp = resolveDefaultWallpaper();
        if (!defWp.isEmpty() && m_wallpaperRaw.load(defWp)) {
            m_theme.backdropPreset = "image";
            m_theme.wallpaperPath = defWp;
        }
        applyThemeAll(true);
        rebuildDesktopIcons();
        refreshTaskbarStyles();
        if (m_startMenuOpen) {
            rebuildKickoffGrid(m_startSearch ? m_startSearch->text() : "");
        }
        populateIconCombo();
        populateGtkCombo();
        statusLbl->setText("Restored T OS Default theme, icons, and wallpaper.");
    };

    connect(btnDefaultTheme, &QPushButton::clicked, win, restoreTosDefaultTheme);

    connect(btnApplyTheme, &QPushButton::clicked, win, [this, themeList, populateIconCombo, populateGtkCombo, statusLbl, restoreTosDefaultTheme]() {
        auto* it = themeList->currentItem();
        if (!it) return;
        QString path = it->data(Qt::UserRole).toString();
        if (path == "__tos_default__") {
            restoreTosDefaultTheme();
            return;
        }
        if (applyThemePackFile(path)) {
            populateIconCombo();
            populateGtkCombo();
            statusLbl->setText("Applied theme pack: " + QFileInfo(path).fileName());
        } else {
            statusLbl->setText("Failed to read theme pack JSON.");
        }
    });
    connect(btnImportTheme, &QPushButton::clicked, win, [this, populateThemes, statusLbl]() {
        QString src = pickOpenFile(m_theme, "Import Theme Pack", OSPath::activeHome(m_theme.sandboxMode), "Theme Packs (*.json)");
        if (src.isEmpty()) return;
        QString dstDir = QDir(OSPath::sandboxRoot()).filePath("themes");
        QDir().mkpath(dstDir);
        QString dst = QDir(dstDir).filePath(QFileInfo(src).fileName());
        QFile::remove(dst);
        if (QFile::copy(src, dst)) {
            populateThemes();
            statusLbl->setText("Imported theme pack: " + QFileInfo(dst).fileName());
        }
    });
    connect(btnExportTheme, &QPushButton::clicked, win, [this, win, populateThemes, statusLbl]() {
        bool ok = false;
        QString packName = QInputDialog::getText(
            win, "Save Theme Pack", "Theme pack name:", QLineEdit::Normal,
            "My Theme " + QDateTime::currentDateTime().toString("MMM d"), &ok).trimmed();
        if (!ok || packName.isEmpty()) return;
        QString dstDir = QDir(OSPath::sandboxRoot()).filePath("themes");
        QDir().mkpath(dstDir);
        QString base = TAppPackage::sanitizeId(packName) + ".json";
        QString outPath = QDir(dstDir).filePath(base);
        if (saveCurrentThemePackFile(packName, outPath)) {
            populateThemes();
            statusLbl->setText("Saved theme pack to " + base);
        }
    });
}
