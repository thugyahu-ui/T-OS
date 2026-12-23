#include "Desktop.hpp"
#include <QInputDialog>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>
#include <algorithm>
#include <memory>

QString DesktopShell::queryActiveNetwork() const {
    QString nmcli = QStandardPaths::findExecutable("nmcli");
    if (nmcli.isEmpty()) return "Unavailable";
    QProcess p;
    p.start(nmcli, {"-t", "-f", "NAME,TYPE", "connection", "show", "--active"});
    if (p.waitForFinished(400)) {
        for (const QString& line : QString::fromUtf8(p.readAllStandardOutput()).trimmed().split('\n', Qt::SkipEmptyParts)) {
            if (line.contains(":loopback")) continue;
            QStringList parts = splitNmcliEscaped(line);
            if (parts.size() >= 2) return sanitizeSingleLine(parts[0] + " (" + parts[1] + ")", 40);
            return sanitizeSingleLine(line, 40);
        }
    }
    return "Disconnected";
}

void DesktopShell::refreshControlQuickButtons() {
    auto stylePill = [this](QPushButton* b, bool active, const QString& label) {
        if (!b) return;
        b->setText(label);
        b->setStyleSheet(OSStyle::btn(m_theme, active, 5, 10, m_theme.scaledFont(11)));
    };
    bool muted = (m_volSlider && m_volSlider->value() == 0);
    stylePill(m_ctrlDarkBtn, m_theme.darkMode, m_theme.darkMode ? "Dark: On" : "Dark: Off");
    stylePill(m_ctrlGlassBtn, m_theme.glassEnabled, m_theme.glassEnabled ? "Glass: On" : "Glass: Off");
    stylePill(m_ctrlMuteBtn, !muted, muted ? "Muted" : "Sound: On");
}

void DesktopShell::refreshControlCenter() {
    if (!m_controlPopup) return;
    m_netLabel->setText(queryActiveNetwork());

    int vol = tos_get_volume();
    m_volSlider->blockSignals(true);
    m_volSlider->setValue(vol >= 0 ? vol : 50);
    m_volVal->setText(vol >= 0 ? QString::number(vol) + "%" : "N/A");
    m_volSlider->blockSignals(false);
    if (vol > 0) m_lastUnmutedVol = vol;

    int bri = tos_get_brightness();
    int safeBri = (bri >= 0) ? qBound(20, bri, 100) : 100;
    m_briSlider->blockSignals(true);
    m_briSlider->setEnabled(bri >= 0);
    m_briSlider->setValue(safeBri);
    m_briVal->setText(bri >= 0 ? QString::number(safeBri) + "%" : "N/A");
    m_briSlider->blockSignals(false);

    refreshControlQuickButtons();
}

QStringList DesktopShell::splitNmcliEscaped(const QString& line) {
    QStringList out;
    QString cur;
    bool esc = false;
    for (QChar c : line) {
        if (esc) { cur.append(c); esc = false; }
        else if (c == '\\') { esc = true; }
        else if (c == ':') { out.append(cur); cur.clear(); }
        else { cur.append(c); }
    }
    out.append(cur);
    return out;
}

void DesktopShell::openWifiManager() {
    const QString key = "wifi_manager";
    for (OSWindow* ex : m_windows) {
        if (ex->spec.id == key) {
            if (ex->isMinimized) ex->restore();
            else ex->focusWindow();
            return;
        }
    }

    QVBoxLayout* lay = nullptr;
    OSWindow* win = spawnScriptWindow("Network & Wi-Fi", 440, 470, lay, "NET", "#0ea5e9");
    win->spec.id = key;
    if (!lay) return;
    lay->setContentsMargins(16, 14, 16, 14);
    lay->setSpacing(10);

    auto* activeLbl = new QLabel("Active: " + queryActiveNetwork(), win->contentWidget());
    activeLbl->setTextFormat(Qt::PlainText);
    lay->addWidget(activeLbl);

    auto* statusLbl = new QLabel("Scanning...", win->contentWidget());
    statusLbl->setTextFormat(Qt::PlainText);
    statusLbl->setWordWrap(true);
    lay->addWidget(statusLbl);

    auto* ctrlRow = new QHBoxLayout();
    ctrlRow->setSpacing(6);
    auto* btnRadio = new QPushButton("Wi-Fi: ...", win->contentWidget());
    auto* btnRescan = new QPushButton("Rescan", win->contentWidget());
    auto* btnDisc = new QPushButton("Disconnect", win->contentWidget());
    for (auto* b : {btnRadio, btnRescan, btnDisc}) {
        b->setCursor(Qt::PointingHandCursor);
        ctrlRow->addWidget(b);
    }
    ctrlRow->addStretch();
    lay->addLayout(ctrlRow);

    auto* scroll = new QScrollArea(win->contentWidget());
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->viewport()->setAutoFillBackground(false);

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

    auto styleChrome = [activeLbl, statusLbl, btnRadio, btnRescan, btnDisc, scroll](const OSTheme& t) {
        activeLbl->setStyleSheet(QString("color: %1; font-size: 13px; font-weight: 700; background: transparent;").arg(t.textPrimary()));
        statusLbl->setStyleSheet(QString("color: %1; font-size: 11px; background: transparent;").arg(t.textSecondary()));
        QString bCss = OSStyle::btn(t, false, 6, 11, 11);
        for (auto* b : {btnRadio, btnRescan, btnDisc}) b->setStyleSheet(bCss);
        scroll->setStyleSheet(OSStyle::scroll(t));
    };
    styleChrome(m_theme);

    auto queryRadio = []() -> QString {
        QString nmcli = QStandardPaths::findExecutable("nmcli");
        if (nmcli.isEmpty()) return {};
        QProcess rp;
        rp.start(nmcli, {"radio", "wifi"});
        return rp.waitForFinished(500) ? QString::fromUtf8(rp.readAllStandardOutput()).trimmed().toLower() : QString();
    };

    auto connectWifi = [this, safeWin, safeActive, safeStatus, scanFn](const QString& ssid, const QString& sec) {
        if (!safeWin || ssid.isEmpty()) return;
        QString nmcli = QStandardPaths::findExecutable("nmcli");
        if (nmcli.isEmpty()) return;

        bool saved = false;
        {
            QProcess chk;
            chk.start(nmcli, {"-t", "-f", "NAME", "connection", "show"});
            if (chk.waitForFinished(600)) {
                saved = QString::fromUtf8(chk.readAllStandardOutput()).split('\n', Qt::SkipEmptyParts).contains(ssid);
            }
        }

        QStringList args = {"device", "wifi", "connect", ssid};
        if (!sec.isEmpty() && sec != "--" && !saved) {
            bool ok = false;
            QString pw = QInputDialog::getText(
                safeWin, "Connect Wi-Fi",
                QString("Password for %1 (%2):").arg(sanitizeSingleLine(ssid, 40), sanitizeSingleLine(sec, 24)),
                QLineEdit::Password, "", &ok);
            if (!ok) return;
            if (!pw.isEmpty()) args << "password" << pw;
        }

        if (safeStatus) safeStatus->setText("Connecting to " + sanitizeSingleLine(ssid, 40) + "...");
        auto* cp = new QProcess(safeWin);
        cp->setProcessChannelMode(QProcess::MergedChannels);
        connect(cp, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), safeWin,
                [this, cp, ssid, safeActive, safeStatus, scanFn](int code, QProcess::ExitStatus) {
            QString out = sanitizeSingleLine(QString::fromUtf8(cp->readAllStandardOutput()), 120);
            cp->deleteLater();
            QString net = queryActiveNetwork();
            if (safeActive) safeActive->setText("Active: " + net);
            if (m_netLabel) m_netLabel->setText("Network: " + net);
            if (safeStatus) {
                safeStatus->setText(code == 0
                    ? ("Connected to " + sanitizeSingleLine(ssid, 40))
                    : ("Failed: " + (out.isEmpty() ? "check password or adapter" : out)));
            }
            if (*scanFn) (*scanFn)(false);
        });
        cp->start(nmcli, args);
    };

    *scanFn = [this, safeWin, safeActive, safeStatus, safeRadio, safeRescan, safeHost, listLay,
               queryRadio, connectWifi](bool rescan) {
        if (!safeWin || !safeHost) return;
        QString nmcli = QStandardPaths::findExecutable("nmcli");
        if (nmcli.isEmpty()) {
            if (safeRadio) { safeRadio->setText("Wi-Fi: N/A"); safeRadio->setEnabled(false); }
            if (safeStatus) safeStatus->setText("nmcli not installed.");
            return;
        }

        QString radio = queryRadio();
        if (safeRadio) {
            safeRadio->setEnabled(true);
            safeRadio->setText(radio == "enabled" ? "Wi-Fi: On" : "Wi-Fi: Off");
        }
        if (safeActive) safeActive->setText("Active: " + queryActiveNetwork());
        if (safeRescan) safeRescan->setEnabled(false);
        if (safeStatus) safeStatus->setText(rescan ? "Scanning..." : "Refreshing...");

        auto* sp = new QProcess(safeWin);
        sp->setProcessChannelMode(QProcess::MergedChannels);
        QStringList args = {"-t", "-f", "IN-USE,SSID,SIGNAL,SECURITY", "device", "wifi", "list"};
        if (rescan) args << "--rescan" << "yes";

        connect(sp, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), safeWin,
                [this, sp, safeWin, safeStatus, safeRescan, safeHost, listLay, radio, connectWifi](int code, QProcess::ExitStatus) {
            QString out = QString::fromUtf8(sp->readAllStandardOutput());
            sp->deleteLater();
            if (safeRescan) safeRescan->setEnabled(true);
            if (!safeWin || !safeHost) return;

            QLayoutItem* it;
            while ((it = listLay->takeAt(0)) != nullptr) {
                if (it->widget()) it->widget()->deleteLater();
                delete it;
            }

            struct WifiNet { QString ssid; int sig = 0; QString sec; bool active = false; };
            QHash<QString, WifiNet> map;
            for (const QString& line : out.split('\n', Qt::SkipEmptyParts)) {
                QStringList cols = splitNmcliEscaped(line);
                if (cols.size() < 4) continue;
                QString ssid = cols[1].trimmed();
                if (ssid.isEmpty()) continue;
                WifiNet n{ssid, cols[2].trimmed().toInt(), cols[3].trimmed(), cols[0].trimmed() == "*"};
                if (!map.contains(ssid) || n.active || (!map[ssid].active && n.sig > map[ssid].sig)) map[ssid] = n;
            }

            QVector<WifiNet> nets;
            nets.reserve(map.size());
            for (auto i = map.constBegin(); i != map.constEnd(); ++i) nets.push_back(i.value());
            std::sort(nets.begin(), nets.end(), [](const WifiNet& a, const WifiNet& b) {
                return a.active != b.active ? a.active : (a.sig > b.sig);
            });

            if (nets.isEmpty()) {
                QString msg = (radio == "disabled") ? "Wi-Fi is off."
                    : (code != 0 ? "No Wi-Fi adapter detected." : "No networks found.");
                if (safeStatus) safeStatus->setText(msg);
                auto* lbl = new QLabel(msg, safeHost);
                lbl->setAlignment(Qt::AlignCenter);
                lbl->setWordWrap(true);
                lbl->setStyleSheet(QString("color: %1; font-size: 11px; padding: 24px 12px; background: transparent;")
                    .arg(m_theme.textSecondary()));
                listLay->addWidget(lbl);
                listLay->addStretch();
                return;
            }

            if (safeStatus) safeStatus->setText(QString("%1 network(s) found").arg(nets.size()));
            QString secCss = OSStyle::btn(m_theme, false, 5, 11, 11);
            QString priCss = OSStyle::btn(m_theme, true, 5, 12, 11);

            for (const WifiNet& net : nets) {
                auto* card = new QFrame(safeHost);
                card->setStyleSheet(OSStyle::card(m_theme, net.active ? m_theme.effectiveAccent() : ""));
                auto* rl = new QHBoxLayout(card);
                rl->setContentsMargins(12, 9, 10, 9);
                rl->setSpacing(8);

                auto* col = new QVBoxLayout();
                col->setSpacing(2);
                auto* nameLbl = new QLabel(sanitizeSingleLine(net.ssid, 40), card);
                nameLbl->setTextFormat(Qt::PlainText);
                nameLbl->setStyleSheet(QString("color: %1; font-size: 12px; font-weight: 600; background: transparent; border: none;")
                    .arg(m_theme.textPrimary()));
                QString secTxt = (net.sec.isEmpty() || net.sec == "--") ? "Open" : sanitizeSingleLine(net.sec, 20);
                auto* metaLbl = new QLabel(QString("%1%2 | %3%").arg(net.active ? "Connected | " : "", secTxt).arg(net.sig), card);
                metaLbl->setTextFormat(Qt::PlainText);
                metaLbl->setStyleSheet(QString("color: %1; font-size: 10px; background: transparent; border: none;")
                    .arg(net.active ? (m_theme.darkMode ? "#10b981" : "#047857") : m_theme.textSecondary()));
                col->addWidget(nameLbl);
                col->addWidget(metaLbl);

                auto* btn = new QPushButton(net.active ? "Connected" : "Connect", card);
                btn->setCursor(Qt::PointingHandCursor);
                btn->setEnabled(!net.active);
                btn->setStyleSheet(net.active ? secCss : priCss);
                if (!net.active) {
                    connect(btn, &QPushButton::clicked, safeWin, [connectWifi, s = net.ssid, sec = net.sec]() {
                        connectWifi(s, sec);
                    });
                }
                rl->addLayout(col, 1);
                rl->addWidget(btn);
                listLay->addWidget(card);
            }
            listLay->addStretch();
        });
        sp->start(nmcli, args);
    };

    win->onThemeChanged = [styleChrome, scanFn](const OSTheme& t) {
        styleChrome(t);
        if (*scanFn) (*scanFn)(false);
    };

    connect(btnRescan, &QPushButton::clicked, win, [scanFn]() { if (*scanFn) (*scanFn)(true); });
    connect(btnRadio, &QPushButton::clicked, win, [win, queryRadio, scanFn, safeStatus]() {
        QString nmcli = QStandardPaths::findExecutable("nmcli");
        if (nmcli.isEmpty()) return;
        QString next = (queryRadio() == "enabled") ? "off" : "on";
        QProcess rp;
        rp.start(nmcli, {"radio", "wifi", next});
        rp.waitForFinished(1500);
        if (safeStatus) safeStatus->setText(next == "on" ? "Wi-Fi on. Scanning..." : "Wi-Fi off.");
        QTimer::singleShot(450, win, [scanFn, next]() { if (*scanFn) (*scanFn)(next == "on"); });
    });
    connect(btnDisc, &QPushButton::clicked, win, [this, safeActive, safeStatus, scanFn]() {
        QString nmcli = QStandardPaths::findExecutable("nmcli");
        if (nmcli.isEmpty()) return;
        QProcess p;
        p.start(nmcli, {"-t", "-f", "DEVICE,TYPE,STATE", "device"});
        if (p.waitForFinished(600)) {
            for (const QString& line : QString::fromUtf8(p.readAllStandardOutput()).split('\n', Qt::SkipEmptyParts)) {
                QStringList c = line.split(':');
                if (c.size() >= 3 && c[1] == "wifi" && c[2] == "connected") {
                    QProcess dp;
                    dp.start(nmcli, {"device", "disconnect", c[0]});
                    dp.waitForFinished(1500);
                }
            }
        }
        QString net = queryActiveNetwork();
        if (safeActive) safeActive->setText("Active: " + net);
        if (m_netLabel) m_netLabel->setText("Network: " + net);
        if (safeStatus) safeStatus->setText("Disconnected.");
        if (*scanFn) (*scanFn)(false);
    });

    (*scanFn)(true);
}

void DesktopShell::toggleControlPopup() {
    if (m_controlPopup->graphicsEffect()) m_controlPopup->setGraphicsEffect(nullptr);

    if (m_controlPopupOpen) {
        m_controlPopupOpen = false;
        if (!m_controlPopup->isVisible()) { updateEmbeddedX11Masks(); return; }
        if (isStandaloneOS()) {
            if (m_ctrlAnim) { m_ctrlAnim->stop(); m_ctrlAnim->deleteLater(); m_ctrlAnim = nullptr; }
            m_controlPopup->hide();
            return;
        }
        QPoint cur = m_controlPopup->pos();
        slideWidget(m_controlPopup, cur, QPoint(cur.x(), cur.y() + 14),
                    m_theme.animMs(125), QEasingCurve::InCubic, m_ctrlAnim, [this]() {
            if (!m_controlPopupOpen) m_controlPopup->hide();
        });
        return;
    }

    closeStartMenu(true);
    refreshControlCenter();
    m_controlPopupOpen = true;
    QPoint dst(m_desktop->width() - m_controlPopup->width() - 10,
               m_desktop->height() - currentTaskbarH() - m_controlPopup->height() - 10);
    m_controlPopup->move(isStandaloneOS() ? dst : QPoint(dst.x(), dst.y() + 14));
    m_controlPopup->show();
    m_controlPopup->raise();
    if (isStandaloneOS()) {
        m_controlPopup->activateWindow();
        syncStandaloneWindowLayers(m_activeWin);
        reclaimX11Focus(m_controlPopup);
        m_controlPopup->update();
    } else {
        slideWidget(m_controlPopup, QPoint(dst.x(), dst.y() + 14), dst,
                    m_theme.animMs(160), QEasingCurve::OutExpo, m_ctrlAnim, [this]() {
            if (m_controlPopupOpen) m_controlPopup->update();
        });
    }
}
