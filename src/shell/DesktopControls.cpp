#include "Desktop.hpp"
#include <QInputDialog>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>
#include <algorithm>
#include <memory>

QString DesktopShell::queryActiveNetwork() const {
    QString nmcliBin = QStandardPaths::findExecutable("nmcli");
    if (nmcliBin.isEmpty()) return "Unavailable";
    QProcess p;
    p.start(nmcliBin, {"-t", "-f", "NAME,TYPE", "connection", "show", "--active"});
    if (p.waitForFinished(400)) {
        QString out = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
        for (const QString& line : out.split('\n', Qt::SkipEmptyParts)) {
            if (!line.contains(":loopback")) {
                QStringList parts = line.split(':');
                if (parts.size() >= 2) return parts[0] + " (" + parts[1] + ")";
                return line;
            }
        }
    }
    return "Disconnected";
}

void DesktopShell::refreshControlCenter() {
    if (!m_controlPopup) return;
    m_netLabel->setText("Network: " + queryActiveNetwork());

    int vol = tos_get_volume();
    m_volSlider->blockSignals(true);
    m_volSlider->setValue(vol >= 0 ? vol : 50);
    m_volVal->setText(vol >= 0 ? QString::number(vol) + "%" : "N/A");
    m_volSlider->blockSignals(false);

    int bri = tos_get_brightness();
    int safeBri = (bri >= 0) ? qBound(20, bri, 100) : 100;
    m_briSlider->blockSignals(true);
    m_briSlider->setEnabled(bri >= 0);
    m_briSlider->setValue(safeBri);
    m_briVal->setText(bri >= 0 ? QString::number(safeBri) + "%" : "N/A");
    m_briSlider->blockSignals(false);
}

QStringList DesktopShell::splitNmcliEscaped(const QString& line) {
    QStringList fields;
    QString cur;
    bool escaped = false;
    for (int i = 0; i < line.size(); ++i) {
        QChar c = line[i];
        if (escaped) {
            cur.append(c);
            escaped = false;
        } else if (c == '\\') {
            escaped = true;
        } else if (c == ':') {
            fields.append(cur);
            cur.clear();
        } else {
            cur.append(c);
        }
    }
    fields.append(cur);
    return fields;
}

void DesktopShell::openWifiManager() {
    const QString winIdKey = "wifi_manager";
    for (OSWindow* existing : m_windows) {
        if (existing->spec.id == winIdKey) {
            if (existing->isMinimized) existing->restore();
            else existing->focusWindow();
            return;
        }
    }

    QVBoxLayout* lay = nullptr;
    OSWindow* win = spawnScriptWindow("Network & Wi-Fi", 440, 470, lay, "NET", "#0ea5e9");
    win->spec.id = winIdKey;
    if (!lay) return;
    lay->setContentsMargins(16, 14, 16, 14);
    lay->setSpacing(10);

    QString secBtnCss = QString(
        "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 6px; padding: 6px 11px; font-size: 11px; font-weight: 600; }"
        "QPushButton:hover { border-color: %4; }"
        "QPushButton:disabled { opacity: 0.45; }")
        .arg(m_theme.surfaceElevated(), m_theme.textPrimary(), m_theme.borderHex(), m_theme.effectiveAccent());
    QString priBtnCss = QString(
        "QPushButton { background: %1; color: %2; border: none; border-radius: 6px; padding: 5px 12px; font-size: 11px; font-weight: 600; }"
        "QPushButton:hover { background: %3; }")
        .arg(m_theme.effectiveAccent(), m_theme.accentButtonText(), m_theme.accentHoverHex());

    auto* activeLbl = new QLabel("Active: " + queryActiveNetwork(), win->contentWidget());
    activeLbl->setStyleSheet(QString("color: %1; font-size: 13px; font-weight: 700; background: transparent;").arg(m_theme.textPrimary()));
    lay->addWidget(activeLbl);

    auto* statusLbl = new QLabel("Scanning Wi-Fi networks...", win->contentWidget());
    statusLbl->setWordWrap(true);
    statusLbl->setStyleSheet(QString("color: %1; font-size: 11px; background: transparent;").arg(m_theme.textSecondary()));
    lay->addWidget(statusLbl);

    auto* ctrlRow = new QHBoxLayout();
    ctrlRow->setSpacing(6);
    auto* btnRadio  = new QPushButton("Wi-Fi: ...", win->contentWidget());
    auto* btnRescan = new QPushButton("Rescan", win->contentWidget());
    auto* btnDisc   = new QPushButton("Disconnect", win->contentWidget());
    for (auto* b : {btnRadio, btnRescan, btnDisc}) {
        b->setCursor(Qt::PointingHandCursor);
        b->setStyleSheet(secBtnCss);
        ctrlRow->addWidget(b);
    }
    ctrlRow->addStretch();
    lay->addLayout(ctrlRow);

    auto* scroll = new QScrollArea(win->contentWidget());
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->viewport()->setAutoFillBackground(false);
    scroll->setStyleSheet(QString(
        "QScrollArea { background: transparent; border: none; }"
        "QScrollBar:vertical { width: 5px; background: transparent; }"
        "QScrollBar::handle:vertical { background: %1; border-radius: 2px; min-height: 24px; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }")
        .arg(m_theme.borderHex()));

    auto* listHost = new QWidget(scroll);
    listHost->setStyleSheet("background: transparent;");
    auto* listLay = new QVBoxLayout(listHost);
    listLay->setContentsMargins(0, 2, 2, 2);
    listLay->setSpacing(6);
    scroll->setWidget(listHost);
    lay->addWidget(scroll, 1);

    auto scanFn = std::make_shared<std::function<void(bool)>>();
    QPointer<OSWindow> safeWin(win);
    QPointer<QLabel> safeActive(activeLbl);
    QPointer<QLabel> safeStatus(statusLbl);
    QPointer<QPushButton> safeRadio(btnRadio);
    QPointer<QPushButton> safeRescan(btnRescan);
    QPointer<QWidget> safeHost(listHost);

    auto queryRadioState = []() -> QString {
        QString nmcliBin = QStandardPaths::findExecutable("nmcli");
        if (nmcliBin.isEmpty()) return {};
        QProcess rp;
        rp.start(nmcliBin, {"radio", "wifi"});
        if (rp.waitForFinished(500)) {
            return QString::fromUtf8(rp.readAllStandardOutput()).trimmed().toLower();
        }
        return {};
    };

    auto connectToWifi = [this, safeWin, safeActive, safeStatus, scanFn](const QString& ssid, const QString& security) {
        if (!safeWin || ssid.isEmpty()) return;
        QString nmcliBin = QStandardPaths::findExecutable("nmcli");
        if (nmcliBin.isEmpty()) return;

        bool hasSavedProfile = false;
        {
            QProcess chk;
            chk.start(nmcliBin, {"-t", "-f", "NAME", "connection", "show"});
            if (chk.waitForFinished(600)) {
                const QStringList saved = QString::fromUtf8(chk.readAllStandardOutput()).split('\n', Qt::SkipEmptyParts);
                hasSavedProfile = saved.contains(ssid);
            }
        }

        QStringList args = {"device", "wifi", "connect", ssid};
        bool needsPass = !security.isEmpty() && security != "--" && !hasSavedProfile;
        if (needsPass) {
            bool ok = false;
            QString pw = QInputDialog::getText(
                safeWin, "Connect to Wi-Fi",
                QString("Password for \"%1\" (%2):").arg(ssid, security),
                QLineEdit::Password, "", &ok);
            if (!ok) return;
            if (!pw.isEmpty()) {
                args << "password" << pw;
            }
        }

        if (safeStatus) safeStatus->setText("Connecting to " + ssid + "...");
        auto* cp = new QProcess(safeWin);
        cp->setProcessChannelMode(QProcess::MergedChannels);
        connect(cp, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), safeWin,
                [this, cp, ssid, safeActive, safeStatus, scanFn](int code, QProcess::ExitStatus) {
            QString out = QString::fromUtf8(cp->readAllStandardOutput()).trimmed();
            cp->deleteLater();
            QString activeNet = queryActiveNetwork();
            if (safeActive) safeActive->setText("Active: " + activeNet);
            if (m_netLabel) m_netLabel->setText("Network: " + activeNet);
            if (code == 0) {
                if (safeStatus) safeStatus->setText("Connected to " + ssid + ".");
            } else {
                if (safeStatus) safeStatus->setText("Connection failed: " + (out.isEmpty() ? "Check password or adapter." : out.left(140)));
            }
            if (*scanFn) (*scanFn)(false);
        });
        cp->start(nmcliBin, args);
    };

    *scanFn = [this, safeWin, safeActive, safeStatus, safeRadio, safeRescan, safeHost, listLay,
               secBtnCss, priBtnCss, queryRadioState, connectToWifi](bool forceRescan) {
        if (!safeWin || !safeHost) return;

        QString nmcliBin = QStandardPaths::findExecutable("nmcli");
        if (nmcliBin.isEmpty()) {
            if (safeRadio) { safeRadio->setText("Wi-Fi: N/A"); safeRadio->setEnabled(false); }
            if (safeStatus) safeStatus->setText("NetworkManager (nmcli) is not installed on this host.");
            return;
        }

        QString radio = queryRadioState();
        if (safeRadio) {
            safeRadio->setEnabled(true);
            safeRadio->setText(radio == "enabled" ? "Wi-Fi: On" : "Wi-Fi: Off");
        }
        if (safeActive) safeActive->setText("Active: " + queryActiveNetwork());
        if (safeRescan) safeRescan->setEnabled(false);
        if (safeStatus) safeStatus->setText(forceRescan ? "Scanning nearby Wi-Fi networks..." : "Refreshing Wi-Fi list...");

        auto* sp = new QProcess(safeWin);
        sp->setProcessChannelMode(QProcess::MergedChannels);
        QStringList args = {"-t", "-f", "IN-USE,SSID,SIGNAL,SECURITY", "device", "wifi", "list"};
        if (forceRescan) args << "--rescan" << "yes";

        connect(sp, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), safeWin,
                [this, sp, safeWin, safeStatus, safeRescan, safeHost, listLay,
                 secBtnCss, priBtnCss, radio, connectToWifi](int code, QProcess::ExitStatus) {
            QString out = QString::fromUtf8(sp->readAllStandardOutput());
            sp->deleteLater();
            if (safeRescan) safeRescan->setEnabled(true);
            if (!safeWin || !safeHost) return;

            QLayoutItem* item;
            while ((item = listLay->takeAt(0)) != nullptr) {
                if (item->widget()) item->widget()->deleteLater();
                delete item;
            }

            struct WifiNet {
                QString ssid;
                int signal = 0;
                QString security;
                bool active = false;
            };
            QHash<QString, WifiNet> bySsid;
            for (const QString& rawLine : out.split('\n', Qt::SkipEmptyParts)) {
                QStringList cols = splitNmcliEscaped(rawLine);
                if (cols.size() < 4) continue;
                QString ssid = cols[1].trimmed();
                if (ssid.isEmpty()) continue;
                WifiNet n;
                n.active   = (cols[0].trimmed() == "*");
                n.ssid     = ssid;
                n.signal   = cols[2].trimmed().toInt();
                n.security = cols[3].trimmed();
                if (!bySsid.contains(ssid) || n.active || (!bySsid[ssid].active && n.signal > bySsid[ssid].signal)) {
                    bySsid[ssid] = n;
                }
            }

            QVector<WifiNet> nets;
            nets.reserve(bySsid.size());
            for (auto it = bySsid.constBegin(); it != bySsid.constEnd(); ++it) nets.push_back(it.value());
            std::sort(nets.begin(), nets.end(), [](const WifiNet& a, const WifiNet& b) {
                if (a.active != b.active) return a.active;
                return a.signal > b.signal;
            });

            if (nets.isEmpty()) {
                QString msg = (radio == "disabled")
                    ? "Wi-Fi radio is turned off."
                    : (code != 0
                        ? "No Wi-Fi adapter detected (e.g. wired Ethernet or QEMU virtual NIC)."
                        : "No Wi-Fi networks found nearby.");
                if (safeStatus) safeStatus->setText(msg);
                auto* emptyLbl = new QLabel(msg, safeHost);
                emptyLbl->setAlignment(Qt::AlignCenter);
                emptyLbl->setWordWrap(true);
                emptyLbl->setStyleSheet(QString("color: %1; font-size: 11px; padding: 28px 12px; background: transparent;")
                    .arg(m_theme.textSecondary()));
                listLay->addWidget(emptyLbl);
                listLay->addStretch();
                return;
            }

            if (safeStatus) safeStatus->setText(QString("Found %1 Wi-Fi network(s).").arg(nets.size()));

            for (const WifiNet& net : nets) {
                auto* card = new QFrame(safeHost);
                card->setStyleSheet(QString(
                    "QFrame { background: %1; border: 1px solid %2; border-radius: 8px; }")
                    .arg(m_theme.surfaceCard(), net.active ? m_theme.effectiveAccent() : m_theme.borderHex()));
                auto* rl = new QHBoxLayout(card);
                rl->setContentsMargins(12, 9, 10, 9);
                rl->setSpacing(8);

                auto* infoCol = new QVBoxLayout();
                infoCol->setSpacing(2);
                auto* nameLbl = new QLabel(net.ssid, card);
                nameLbl->setStyleSheet(QString("color: %1; font-size: 12px; font-weight: 600; background: transparent; border: none;")
                    .arg(m_theme.textPrimary()));
                QString secTxt = (net.security.isEmpty() || net.security == "--") ? "Open" : net.security;
                QString metaTxt = QString("%1%2  ·  %3%")
                    .arg(net.active ? "Connected  ·  " : "", secTxt)
                    .arg(net.signal);
                auto* metaLbl = new QLabel(metaTxt, card);
                metaLbl->setStyleSheet(QString("color: %1; font-size: 10px; background: transparent; border: none;")
                    .arg(net.active ? "#10b981" : m_theme.textSecondary()));
                infoCol->addWidget(nameLbl);
                infoCol->addWidget(metaLbl);

                auto* connBtn = new QPushButton(net.active ? "Connected" : "Connect", card);
                connBtn->setCursor(Qt::PointingHandCursor);
                connBtn->setEnabled(!net.active);
                connBtn->setStyleSheet(net.active ? secBtnCss : priBtnCss);
                if (!net.active) {
                    QString sName = net.ssid;
                    QString sSec  = net.security;
                    connect(connBtn, &QPushButton::clicked, safeWin, [connectToWifi, sName, sSec]() {
                        connectToWifi(sName, sSec);
                    });
                }

                rl->addLayout(infoCol, 1);
                rl->addWidget(connBtn);
                listLay->addWidget(card);
            }
            listLay->addStretch();
        });
        sp->start(nmcliBin, args);
    };

    connect(btnRescan, &QPushButton::clicked, win, [scanFn]() {
        if (*scanFn) (*scanFn)(true);
    });
    connect(btnRadio, &QPushButton::clicked, win, [win, queryRadioState, scanFn, safeStatus]() {
        QString nmcliBin = QStandardPaths::findExecutable("nmcli");
        if (nmcliBin.isEmpty()) return;
        QString cur = queryRadioState();
        QString next = (cur == "enabled") ? "off" : "on";
        QProcess rp;
        rp.start(nmcliBin, {"radio", "wifi", next});
        rp.waitForFinished(1500);
        if (safeStatus) safeStatus->setText(next == "on" ? "Wi-Fi enabled. Scanning..." : "Wi-Fi turned off.");
        QTimer::singleShot(450, win, [scanFn, next]() {
            if (*scanFn) (*scanFn)(next == "on");
        });
    });
    connect(btnDisc, &QPushButton::clicked, win, [this, safeActive, safeStatus, scanFn]() {
        QString nmcliBin = QStandardPaths::findExecutable("nmcli");
        if (nmcliBin.isEmpty()) return;
        QProcess p;
        p.start(nmcliBin, {"-t", "-f", "DEVICE,TYPE,STATE", "device"});
        if (p.waitForFinished(600)) {
            for (const QString& line : QString::fromUtf8(p.readAllStandardOutput()).split('\n', Qt::SkipEmptyParts)) {
                QStringList c = line.split(':');
                if (c.size() >= 3 && c[1] == "wifi" && c[2] == "connected") {
                    QProcess dp;
                    dp.start(nmcliBin, {"device", "disconnect", c[0]});
                    dp.waitForFinished(1500);
                }
            }
        }
        QString activeNet = queryActiveNetwork();
        if (safeActive) safeActive->setText("Active: " + activeNet);
        if (m_netLabel) m_netLabel->setText("Network: " + activeNet);
        if (safeStatus) safeStatus->setText("Disconnected from Wi-Fi.");
        if (*scanFn) (*scanFn)(false);
    });

    (*scanFn)(true);
}

void DesktopShell::toggleControlPopup() {
    if (m_ctrlAnim) { m_ctrlAnim->stop(); m_ctrlAnim->deleteLater(); m_ctrlAnim = nullptr; }
    if (m_controlPopup->graphicsEffect()) m_controlPopup->setGraphicsEffect(nullptr);

    if (m_controlPopupOpen) {
        m_controlPopupOpen = false;
        int ms = m_theme.animMs(130);
        if (ms <= 0 || !m_controlPopup->isVisible()) {
            m_controlPopup->hide();
            updateEmbeddedX11Masks();
            return;
        }
        QPoint curPos = m_controlPopup->pos();
        QPoint endPos(curPos.x(), curPos.y() + 20);
        auto* posAnim = new QPropertyAnimation(m_controlPopup, "pos", this);
        posAnim->setDuration(ms);
        posAnim->setStartValue(curPos);
        posAnim->setEndValue(endPos);
        posAnim->setEasingCurve(QEasingCurve::InCubic);
        connect(posAnim, &QPropertyAnimation::valueChanged, this, [this]() {
            scheduleEmbeddedX11Masks(false);
        });
        connect(posAnim, &QPropertyAnimation::finished, this, [this]() {
            if (!m_controlPopupOpen) {
                m_controlPopup->hide();
                updateEmbeddedX11Masks(false);
            }
        });
        m_ctrlAnim = posAnim;
        posAnim->start(QAbstractAnimation::DeleteWhenStopped);
        return;
    }
    closeStartMenu(true);
    refreshControlCenter();
    m_controlPopupOpen = true;
    int tbH = currentTaskbarH();
    QPoint targetPos(m_desktop->width() - m_controlPopup->width() - 10,
                     m_desktop->height() - tbH - m_controlPopup->height() - 10);
    int ms = m_theme.animMs(155);
    if (ms <= 0) {
        m_controlPopup->move(targetPos);
        m_controlPopup->show();
        m_controlPopup->raise();
        updateEmbeddedX11Masks(false);
        return;
    }
    QPoint startPos(targetPos.x(), targetPos.y() + 20);
    m_controlPopup->move(startPos);
    m_controlPopup->show();
    m_controlPopup->raise();
    updateEmbeddedX11Masks(false);

    auto* posAnim = new QPropertyAnimation(m_controlPopup, "pos", this);
    posAnim->setDuration(ms);
    posAnim->setStartValue(startPos);
    posAnim->setEndValue(targetPos);
    posAnim->setEasingCurve(QEasingCurve::OutQuint);
    connect(posAnim, &QPropertyAnimation::valueChanged, this, [this]() {
        scheduleEmbeddedX11Masks(false);
    });
    connect(posAnim, &QPropertyAnimation::finished, this, [this]() {
        if (m_controlPopupOpen) {
            m_controlPopup->update();
            updateEmbeddedX11Masks(false);
        }
    });
    m_ctrlAnim = posAnim;
    posAnim->start(QAbstractAnimation::DeleteWhenStopped);
}
