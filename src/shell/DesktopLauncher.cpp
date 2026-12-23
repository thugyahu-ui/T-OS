#include "Desktop.hpp"
#include <QApplication>
#include <QColor>
#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QFontMetrics>
#include <QIcon>
#include <QMenu>

void DesktopShell::updateStartMenuGeometry() {
    if (!m_startMenu) return;
    int rw = (m_desktop && m_desktop->width() > 200) ? m_desktop->width() : qMax(800, width());
    int rh = (m_desktop && m_desktop->height() > 200) ? m_desktop->height() : qMax(500, height());
    m_startMenu->setFixedSize(
        qMin(qMax(500, rw - 32), m_theme.scaled(640)),
        qMin(qMax(380, rh - currentTaskbarH() - 28), m_theme.scaled(490)));
}

void DesktopShell::rebuildKickoffCategories() {
    if (!m_smCatLayout) return;
    QLayoutItem* it;
    while ((it = m_smCatLayout->takeAt(0)) != nullptr) {
        if (it->widget()) it->widget()->deleteLater();
        delete it;
    }

    QSet<QString> populated;
    for (const auto& a : allStartMenuApps()) {
        populated.insert(a.category);
        if (a.id.startsWith("tapp:") || a.id.startsWith("plugin:")) populated.insert("T OS Apps");
        if (a.id.startsWith("linux:") || a.id.startsWith("termux:")) populated.insert("Linux Apps");
    }

    const QStringList cats = {
        "Favorites", "All Applications", "Development", "Internet",
        "Multimedia", "System", "Utilities", "Linux Apps", "T OS Apps"
    };

    QColor acc(m_theme.effectiveAccent());
    QString actBg = QString("rgba(%1,%2,%3,45)").arg(acc.red()).arg(acc.green()).arg(acc.blue());
    QString actBd = QString("rgba(%1,%2,%3,170)").arg(acc.red()).arg(acc.green()).arg(acc.blue());

    for (const QString& cat : cats) {
        bool active = (!m_launcherPlacesMode && m_activeCategory == cat);
        auto* btn = new QPushButton(m_smCatPane);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setFixedHeight(m_theme.scaled(34));
        btn->setStyleSheet(QString(
            "QPushButton { background: %1; border: 1px solid %2; border-radius: 7px; text-align: left; padding: 0 10px; }"
            "QPushButton:hover { background: %3; }")
            .arg(active ? actBg : "transparent", active ? actBd : "transparent", active ? actBg : m_theme.hoverOverlay()));

        auto* rl = new QHBoxLayout(btn);
        rl->setContentsMargins(8, 0, 8, 0);
        rl->setSpacing(8);

        auto* lbl = new QLabel(cat, btn);
        lbl->setAttribute(Qt::WA_TransparentForMouseEvents);
        lbl->setStyleSheet(QString("color: %1; font-size: %2px; font-weight: %3; background: transparent;")
            .arg(active ? m_theme.textPrimary() : m_theme.textSecondary())
            .arg(m_theme.scaledFont(12))
            .arg(active ? "600" : "500"));
        rl->addWidget(lbl, 1);

        if (populated.contains(cat) && cat != "Favorites" && cat != "All Applications") {
            auto* dot = new QLabel(btn);
            dot->setFixedSize(6, 6);
            dot->setAttribute(Qt::WA_TransparentForMouseEvents);
            dot->setStyleSheet("background: #10b981; border-radius: 3px;");
            rl->addWidget(dot);
        }

        connect(btn, &QPushButton::clicked, this, [this, cat]() {
            closeUserSwitchMenu();
            m_launcherPlacesMode = false;
            m_activeCategory = cat;
            if (m_startSearch) m_startSearch->clear();
            rebuildKickoffCategories();
            rebuildKickoffGrid("");
            updateLauncherFooterTabs();
        });
        m_smCatLayout->addWidget(btn);
    }
    m_smCatLayout->addStretch();
}

void DesktopShell::rebuildKickoffGrid(const QString& filter) {
    if (!m_startGridLayout) return;
    QLayoutItem* it;
    while ((it = m_startGridLayout->takeAt(0)) != nullptr) {
        if (it->widget()) it->widget()->deleteLater();
        delete it;
    }
    m_filteredStartApps.clear();

    if (m_launcherPlacesMode) {
        buildPlacesGrid();
        return;
    }

    QString q = filter.trimmed().toLower();
    for (const auto& app : allStartMenuApps()) {
        if (!q.isEmpty()) {
            if (!app.name.toLower().contains(q) && !app.id.toLower().contains(q) && !app.category.toLower().contains(q)) continue;
        } else if (m_activeCategory == "Favorites") {
            if (!m_favorites.contains(app.id)) continue;
        } else if (m_activeCategory == "Linux Apps") {
            if (!app.id.startsWith("linux:") && !app.id.startsWith("termux:")) continue;
        } else if (m_activeCategory == "T OS Apps") {
            if (!app.id.startsWith("tapp:") && !app.id.startsWith("plugin:")) continue;
        } else if (m_activeCategory != "All Applications") {
            if (app.category != m_activeCategory) continue;
        }
        m_filteredStartApps.push_back(app);
    }

    if (m_filteredStartApps.isEmpty()) {
        auto* none = new QLabel("No applications.", m_startGridContent);
        none->setAlignment(Qt::AlignCenter);
        none->setStyleSheet(QString("color: %1; font-size: 12px; padding: 36px; background: transparent;")
            .arg(m_theme.textSecondary()));
        m_startGridLayout->addWidget(none, 0, 0, 1, 4);
        return;
    }

    QColor acc(m_theme.effectiveAccent());
    QString hvBg = QString("rgba(%1,%2,%3,45)").arg(acc.red()).arg(acc.green()).arg(acc.blue());
    QString hvBd = QString("rgba(%1,%2,%3,175)").arg(acc.red()).arg(acc.green()).arg(acc.blue());

    const int cols = 4;
    const int tileW = m_theme.scaled(100);
    const int tileH = m_theme.scaled(98);
    const int lblW = tileW - m_theme.scaled(10);
    const int fpx = m_theme.scaledFont(10);
    QFont lf = font();
    lf.setPixelSize(fpx);
    lf.setWeight(QFont::Medium);
    QFontMetrics fm(lf);

    auto wrapName = [&](const QString& raw) -> QString {
        if (fm.horizontalAdvance(raw) <= lblW) return raw;
        QStringList words = raw.split(' ', Qt::SkipEmptyParts);
        if (words.size() <= 1) return fm.elidedText(raw, Qt::ElideRight, lblW);
        QString l1, l2;
        int idx = 0;
        while (idx < words.size()) {
            QString c = l1.isEmpty() ? words[idx] : (l1 + " " + words[idx]);
            if (!l1.isEmpty() && fm.horizontalAdvance(c) > lblW) break;
            l1 = c;
            ++idx;
        }
        if (fm.horizontalAdvance(l1) > lblW) l1 = fm.elidedText(l1, Qt::ElideRight, lblW);
        if (idx < words.size()) {
            l2 = words.mid(idx).join(' ');
            if (fm.horizontalAdvance(l2) > lblW) l2 = fm.elidedText(l2, Qt::ElideRight, lblW);
            return l1 + "\n" + l2;
        }
        return l1;
    };

    for (int i = 0; i < m_filteredStartApps.size(); ++i) {
        const AppSpec& app = m_filteredStartApps[i];
        auto* tile = new QPushButton(m_startGridContent);
        tile->setCursor(Qt::PointingHandCursor);
        tile->setToolTip(app.name);
        tile->setFixedSize(tileW, tileH);
        tile->setStyleSheet(QString(
            "QPushButton { background: transparent; border: 1px solid transparent; border-radius: 9px; }"
            "QPushButton:hover { background: %1; border-color: %2; }").arg(hvBg, hvBd));

        auto* tl = new QVBoxLayout(tile);
        tl->setContentsMargins(5, 8, 5, 6);
        tl->setSpacing(5);
        tl->setAlignment(Qt::AlignTop | Qt::AlignHCenter);

        auto badge = appBadgeStyle(app.id);
        QString bTxt = app.icon.isEmpty() ? badge.first : app.icon;
        QString bCol = app.badgeColor.isEmpty() ? badge.second : app.badgeColor;
        int icoPx = m_theme.scaled(42);
        auto* icoBox = new QLabel(tile);
        icoBox->setFixedSize(icoPx, icoPx);
        icoBox->setAlignment(Qt::AlignCenter);
        icoBox->setAttribute(Qt::WA_TransparentForMouseEvents);
        icoBox->setStyleSheet("background: transparent; border: none;");
        QPixmap pm;
        QString ico = resolveAppIconPath(app.id);
        if (!ico.isEmpty()) {
            QPixmap loaded(ico);
            if (loaded.isNull()) loaded = QIcon(ico).pixmap(icoPx, icoPx);
            if (!loaded.isNull()) pm = loaded.scaled(icoPx, icoPx, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
        icoBox->setPixmap(!pm.isNull()
            ? pm
            : OSIcons::pixmap(app.id, icoPx, m_theme.darkMode, QColor(m_theme.effectiveAccent()), bTxt, bCol));

        auto* lbl = new QLabel(wrapName(app.name), tile);
        lbl->setTextFormat(Qt::PlainText);
        lbl->setFont(lf);
        lbl->setFixedWidth(lblW);
        lbl->setFixedHeight(m_theme.scaled(32));
        lbl->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
        lbl->setWordWrap(false);
        lbl->setAttribute(Qt::WA_TransparentForMouseEvents);
        lbl->setStyleSheet(QString("color: %1; font-size: %2px; font-weight: 500; background: transparent;")
            .arg(m_theme.textPrimary()).arg(fpx));

        tl->addWidget(icoBox, 0, Qt::AlignHCenter);
        tl->addWidget(lbl, 0, Qt::AlignHCenter);

        connect(tile, &QPushButton::clicked, this, [this, app]() {
            closeStartMenu();
            launchApp(app);
        });

        tile->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(tile, &QPushButton::customContextMenuRequested, this, [this, tile, app](const QPoint& pos) {
            QMenu menu(this);
            menu.setStyleSheet(desktopMenuStyle());
            bool fav = m_favorites.contains(app.id);
            QAction* aFav = menu.addAction(fav ? "Remove from Favorites" : "Pin to Favorites");
            QAction* aDesk = nullptr;
            if (app.id.startsWith("linux:")) aDesk = menu.addAction(m_pinnedLinuxApps.contains(app.id) ? "Remove from Desktop" : "Pin to Desktop");
            else if (app.id.startsWith("termux:")) aDesk = menu.addAction(m_pinnedTermuxApps.contains(app.id) ? "Remove from Desktop" : "Pin to Desktop");
            else if (app.id.startsWith("tapp:")) aDesk = menu.addAction(m_pinnedTApps.contains(app.id) ? "Remove from Desktop" : "Pin to Desktop");
            else if (!app.id.startsWith("plugin:")) aDesk = menu.addAction(m_hiddenApps.contains(app.id) ? "Show on Desktop" : "Hide from Desktop");

            menu.addSeparator();
            QAction* aMore = menu.addAction("Settings...");
            QAction* pick = menu.exec(tile->mapToGlobal(pos));
            if (pick == aFav) {
                if (fav) m_favorites.remove(app.id); else m_favorites.insert(app.id);
                scheduleSaveConfig();
                rebuildKickoffGrid(m_startSearch ? m_startSearch->text() : "");
            } else if (aDesk && pick == aDesk) {
                auto toggleSet = [&](QSet<QString>& s) {
                    if (s.contains(app.id)) s.remove(app.id); else s.insert(app.id);
                };
                if (app.id.startsWith("linux:")) toggleSet(m_pinnedLinuxApps);
                else if (app.id.startsWith("termux:")) toggleSet(m_pinnedTermuxApps);
                else if (app.id.startsWith("tapp:")) toggleSet(m_pinnedTApps);
                else toggleSet(m_hiddenApps);
                rebuildDesktopIcons();
                scheduleSaveConfig();
            } else if (pick == aMore) {
                closeStartMenu();
                openAppSettingsDialog(app);
            }
        });

        m_startGridLayout->addWidget(tile, i / cols, i % cols, Qt::AlignTop | Qt::AlignLeft);
    }
}

void DesktopShell::buildPlacesGrid() {
    struct Place { QString name; QString code; std::function<void()> fn; };
    QList<Place> places = {
        {"Home",           "HM",  [this]() { launchApp(findAppSpec("file_manager")); }},
        {"File System",    "/",   [this]() { launchApp(findAppSpec("file_manager"), m_theme.sandboxMode ? OSPath::sandboxRoot() : "/"); }},
        {"Desktop",        "DK",  [this]() { launchApp(findAppSpec("file_manager"), activeDesktopDir()); }},
        {"Installer",      "PKG", [this]() { launchApp(findAppSpec("installer")); }},
        {"Wallpaper",      "WP",  [this]() { chooseWallpaper(); }},
        {"Themes & Icons", "THM", [this]() { openAppearancePacksDialog(); }},
        {"Area Snip",      "SN",  [this]() { startRegionScreenshot(); }},
        {"Screenshot",     "SC",  [this]() { takeDesktopScreenshot(); }},
        {"Settings",       "CFG", [this]() { launchApp(findAppSpec("settings")); }}
    };

    QColor acc(m_theme.effectiveAccent());
    QString hvBg = QString("rgba(%1,%2,%3,45)").arg(acc.red()).arg(acc.green()).arg(acc.blue());
    QString hvBd = QString("rgba(%1,%2,%3,175)").arg(acc.red()).arg(acc.green()).arg(acc.blue());

    const int cols = 3;
    for (int i = 0; i < places.size(); ++i) {
        const auto& pl = places[i];
        auto* tile = new QPushButton(m_startGridContent);
        tile->setCursor(Qt::PointingHandCursor);
        tile->setFixedSize(m_theme.scaled(124), m_theme.scaled(88));
        tile->setStyleSheet(QString(
            "QPushButton { background: transparent; border: 1px solid transparent; border-radius: 9px; }"
            "QPushButton:hover { background: %1; border-color: %2; }").arg(hvBg, hvBd));

        auto* tl = new QVBoxLayout(tile);
        tl->setAlignment(Qt::AlignCenter);
        tl->setSpacing(6);

        auto* b = new QLabel(pl.code, tile);
        b->setFixedSize(m_theme.scaled(38), m_theme.scaled(32));
        b->setAlignment(Qt::AlignCenter);
        b->setAttribute(Qt::WA_TransparentForMouseEvents);
        b->setStyleSheet(QString("background: %1; color: %2; border: 1px solid %3; border-radius: 7px; font-size: 11px; font-weight: 700;")
            .arg(m_theme.surfaceElevated(), m_theme.textPrimary(), m_theme.borderHex()));

        auto* l = new QLabel(pl.name, tile);
        l->setAlignment(Qt::AlignCenter);
        l->setAttribute(Qt::WA_TransparentForMouseEvents);
        l->setStyleSheet(QString("color: %1; font-size: 11px; font-weight: 500; background: transparent;").arg(m_theme.textPrimary()));

        tl->addWidget(b, 0, Qt::AlignCenter);
        tl->addWidget(l, 0, Qt::AlignCenter);

        auto fn = pl.fn;
        connect(tile, &QPushButton::clicked, this, [this, fn]() {
            closeStartMenu();
            fn();
        });
        m_startGridLayout->addWidget(tile, i / cols, i % cols, Qt::AlignTop | Qt::AlignLeft);
    }
}

void DesktopShell::updateLauncherFooterTabs() {
    auto styleTab = [&](QPushButton* btn, bool active) {
        if (!btn) return;
        btn->setStyleSheet(QString(
            "QPushButton { background: transparent; color: %1; border: none; border-top: 2px solid %2; "
            "padding: 6px 12px; font-size: %3px; font-weight: %4; }"
            "QPushButton:hover { color: %5; }")
            .arg(active ? m_theme.textPrimary() : m_theme.textSecondary(),
                 active ? m_theme.effectiveAccent() : "transparent")
            .arg(m_theme.scaledFont(11))
            .arg(active ? "600" : "500")
            .arg(m_theme.textPrimary()));
    };
    styleTab(m_smTabApps, !m_launcherPlacesMode);
    styleTab(m_smTabPlaces, m_launcherPlacesMode);
}

void DesktopShell::refreshAccountBadge() {
    OSAccount cur = m_accounts.activeAccount();
    QString customUserFile = QDir(OSPath::sandboxRoot()).filePath(".os_etc/username");
    if (!QFileInfo::exists(customUserFile) && !cur.username.isEmpty()) {
        qputenv("TOS_USER", cur.username.toUtf8());
    }
    if (!m_smAvatar || !m_smUserLbl) return;
    QColor avCol(cur.avatarColor.isEmpty() ? "#10b981" : cur.avatarColor);
    m_smAvatar->setText("");
    m_smAvatar->setStyleSheet("background: transparent; border: none;");
    m_smAvatar->setPixmap(OSIcons::accountAvatarPixmap(cur.avatarPath, 28, avCol));
    m_smUserLbl->setText(cur.displayName);
}

void DesktopShell::showLoginScreen(const QString& preselectUser) {
    closeStartMenu(true);
    if (m_controlPopupOpen) { m_controlPopupOpen = false; m_controlPopup->hide(); }
    if (!m_loginOverlay) return;
    m_loginOverlay->present(m_accounts, m_theme, preselectUser);
    if (isStandaloneOS()) {
        syncStandaloneWindowLayers(m_activeWin);
        reclaimX11Focus(m_loginOverlay);
    } else {
        reclaimX11Focus(this);
        updateEmbeddedX11Masks(true);
    }
}

void DesktopShell::switchAccountTo(const QString& username) {
    int idx = m_accounts.indexOf(username);
    if (idx < 0) return;
    const OSAccount& target = m_accounts.accounts[idx];
    if (target.hasPassword()) { showLoginScreen(target.username); return; }
    m_accounts.activeUsername = target.username;
    m_accounts.save();
    refreshAccountBadge();
    showCaptureToast(QPixmap(), "Switched Account", target.displayName);
}

void DesktopShell::closeUserSwitchMenu() {
    m_userSwitchOpen = false;
    if (m_userSwitchPopup) m_userSwitchPopup->hide();
    if (m_smUserCaret) m_smUserCaret->setText("v");
}

void DesktopShell::openAccountSwitcherMenu() {
    if (!m_startMenu || !m_smUserBtn) return;
    if (m_userSwitchOpen) { closeUserSwitchMenu(); return; }

    if (!m_userSwitchPopup) {
        m_userSwitchPopup = new QFrame(m_startMenu);
        m_userSwitchPopup->setObjectName("UserSwitchPopup");
        m_userSwitchLayout = new QVBoxLayout(m_userSwitchPopup);
        m_userSwitchLayout->setContentsMargins(8, 8, 8, 8);
        m_userSwitchLayout->setSpacing(4);
    }

    QLayoutItem* it;
    while ((it = m_userSwitchLayout->takeAt(0)) != nullptr) {
        if (it->widget()) it->widget()->deleteLater();
        delete it;
    }

    m_userSwitchPopup->setStyleSheet(QString(
        "QFrame#UserSwitchPopup { background: %1; border: 1px solid %2; border-radius: 9px; }")
        .arg(m_theme.darkMode ? "#1c1e26" : "#ffffff", m_theme.borderHex()));

    QString rowCss = QString(
        "QPushButton { background: transparent; color: %1; border: 1px solid transparent; border-radius: 6px; "
        "padding: 6px 10px; text-align: left; font-size: 12px; font-weight: 500; }"
        "QPushButton:hover { background: %2; border-color: %3; }")
        .arg(m_theme.textPrimary(), m_theme.hoverOverlay(), m_theme.effectiveAccent());

    OSAccount cur = m_accounts.activeAccount();
    auto* curBtn = new QPushButton(QString("%1 (@%2)").arg(cur.displayName, cur.username), m_userSwitchPopup);
    curBtn->setCursor(Qt::PointingHandCursor);
    curBtn->setStyleSheet(QString(
        "QPushButton { background: %1; color: %2; border: none; border-radius: 6px; "
        "padding: 6px 10px; text-align: left; font-size: 12px; font-weight: 600; }")
        .arg(m_theme.hoverOverlay(), m_theme.textPrimary()));
    connect(curBtn, &QPushButton::clicked, this, [this]() { closeUserSwitchMenu(); });
    m_userSwitchLayout->addWidget(curBtn);

    for (const OSAccount& acc : m_accounts.accounts) {
        if (acc.username.compare(cur.username, Qt::CaseInsensitive) == 0) continue;
        QString label = acc.displayName + " (@" + acc.username + ")" + (acc.hasPassword() ? " [Locked]" : "");
        auto* b = new QPushButton(label, m_userSwitchPopup);
        b->setCursor(Qt::PointingHandCursor);
        b->setStyleSheet(rowCss);
        connect(b, &QPushButton::clicked, this, [this, u = acc.username]() {
            closeUserSwitchMenu();
            closeStartMenu();
            switchAccountTo(u);
        });
        m_userSwitchLayout->addWidget(b);
    }

    auto* sep = new QFrame(m_userSwitchPopup);
    sep->setFixedHeight(1);
    sep->setStyleSheet(QString("background: %1;").arg(m_theme.borderHex()));
    m_userSwitchLayout->addWidget(sep);

    auto* btnLock = new QPushButton("Lock", m_userSwitchPopup);
    auto* btnOut = new QPushButton("Sign Out", m_userSwitchPopup);
    for (auto* b : {btnLock, btnOut}) {
        b->setCursor(Qt::PointingHandCursor);
        b->setStyleSheet(rowCss);
        m_userSwitchLayout->addWidget(b);
    }
    connect(btnLock, &QPushButton::clicked, this, [this]() {
        closeUserSwitchMenu();
        showLoginScreen(m_accounts.activeAccount().username);
    });
    connect(btnOut, &QPushButton::clicked, this, [this]() {
        closeUserSwitchMenu();
        if (isStandaloneOS()) { saveConfigNow(); qApp->quit(); return; }
        showLoginScreen();
    });

    m_userSwitchPopup->setMinimumWidth(m_theme.scaled(220));
    m_userSwitchPopup->adjustSize();

    QPoint pos = m_smUserBtn->mapTo(m_startMenu, QPoint(0, m_smUserBtn->height() + 4));
    int maxX = qMax(8, m_startMenu->width() - m_userSwitchPopup->width() - 8);
    int maxY = qMax(8, m_startMenu->height() - m_userSwitchPopup->height() - 8);
    m_userSwitchPopup->move(qBound(8, pos.x(), maxX), qBound(8, pos.y(), maxY));

    m_userSwitchOpen = true;
    if (m_smUserCaret) m_smUserCaret->setText("^");
    m_userSwitchPopup->show();
    m_userSwitchPopup->raise();
}

void DesktopShell::toggleStartMenu() {
    if (m_startMenuOpen) { closeStartMenu(false); return; }
    if (m_controlPopupOpen) {
        m_controlPopupOpen = false;
        if (m_ctrlAnim) { m_ctrlAnim->stop(); m_ctrlAnim->deleteLater(); m_ctrlAnim = nullptr; }
        m_controlPopup->hide();
    }
    rescanSystemAppsIfChanged(false);
    m_startMenuOpen = true;
    refreshStartButtonStyle();
    bool midClose = (m_menuAnim != nullptr && m_startMenu->isVisible());

    updateStartMenuGeometry();
    m_startSearch->clear();
    rebuildKickoffCategories();
    rebuildKickoffGrid("");
    if (m_startMenu->graphicsEffect()) m_startMenu->setGraphicsEffect(nullptr);

    QPoint dst(12, m_desktop->height() - currentTaskbarH() - m_startMenu->height() - 10);
    QPoint src = midClose ? m_startMenu->pos() : QPoint(12, dst.y() + 24);
    m_startMenu->move(isStandaloneOS() ? dst : src);
    m_startMenu->show();
    m_startMenu->raise();
    if (isStandaloneOS()) {
        m_startMenu->activateWindow();
        syncStandaloneWindowLayers(m_activeWin);
        reclaimX11Focus(m_startMenu);
        m_startSearch->setFocus();
        m_startMenu->update();
    } else {
        reclaimX11Focus(this);
        m_startSearch->setFocus();
        slideWidget(m_startMenu, src, dst, m_theme.animMs(165), QEasingCurve::OutQuint, m_menuAnim, [this]() {
            if (m_startMenuOpen) m_startMenu->update();
        });
    }
}

void DesktopShell::closeStartMenu(bool immediate) {
    if (!m_startMenuOpen) {
        if (immediate && m_startMenu && m_startMenu->isVisible()) {
            if (m_menuAnim) { m_menuAnim->stop(); m_menuAnim->deleteLater(); m_menuAnim = nullptr; }
            m_startMenu->hide();
            updateEmbeddedX11Masks();
        }
        return;
    }
    m_startMenuOpen = false;
    refreshStartButtonStyle();
    if (m_startMenu->graphicsEffect()) m_startMenu->setGraphicsEffect(nullptr);
    closeUserSwitchMenu();

    int ms = (immediate || isStandaloneOS()) ? 0 : m_theme.animMs(130);
    if (!m_startMenu->isVisible() || ms <= 0) {
        if (m_menuAnim) { m_menuAnim->stop(); m_menuAnim->deleteLater(); m_menuAnim = nullptr; }
        m_startMenu->hide();
        updateEmbeddedX11Masks();
        return;
    }

    QPoint src = m_startMenu->pos();
    slideWidget(m_startMenu, src, QPoint(src.x(), src.y() + 24), ms, QEasingCurve::InCubic, m_menuAnim, [this]() {
        if (!m_startMenuOpen) m_startMenu->hide();
    });
}
