#include "Desktop.hpp"
#include "CodeEditor.hpp"
#include "MediaViewer.hpp"
#include <QApplication>
#include <QDesktopServices>
#include <QEvent>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QInputDialog>
#include <QMenu>
#include <QMessageBox>
#include <QUrl>

QString DesktopShell::activeDesktopDir() const {
    QString dir = QDir(OSPath::activeHome(m_theme.sandboxMode)).filePath("Desktop");
    QDir().mkpath(dir);
    return QDir::cleanPath(dir);
}

int DesktopShell::gridMargin() const { return m_theme.scaled(20); }
int DesktopShell::gridCellW() const { return m_theme.scaled(m_theme.iconSize) + m_theme.scaled(14); }
int DesktopShell::gridCellH() const { return qRound(m_theme.scaled(m_theme.iconSize) * 0.96) + m_theme.scaled(14); }

int DesktopShell::gridMaxCols() const {
    int w = (m_desktop && m_desktop->width() > 200) ? m_desktop->width() : width();
    return qMax(1, (w - gridMargin() * 2) / qMax(1, gridCellW()));
}

int DesktopShell::gridMaxRows() const {
    int h = (m_desktop && m_desktop->height() > 200) ? (m_desktop->height() - currentTaskbarH()) : qMax(400, height() - 60);
    return qMax(1, (h - gridMargin() * 2) / qMax(1, gridCellH()));
}

QPoint DesktopShell::gridToPixel(const QPoint& cell) const {
    return QPoint(gridMargin() + cell.x() * gridCellW(),
                  gridMargin() + cell.y() * gridCellH());
}

QPoint DesktopShell::pixelToGrid(const QPoint& px) const {
    int c = qBound(0, qRound(double(px.x() - gridMargin()) / qMax(1, gridCellW())), gridMaxCols() - 1);
    int r = qBound(0, qRound(double(px.y() - gridMargin()) / qMax(1, gridCellH())), gridMaxRows() - 1);
    return QPoint(c, r);
}

QString DesktopShell::iconKeyAtCell(const QPoint& cell, const QString& ignoreKey) const {
    for (auto* icon : m_desktopIcons) {
        if (icon->key() == ignoreKey) continue;
        if (m_iconGridPos.value(icon->key(), QPoint(-1, -1)) == cell) return icon->key();
    }
    return {};
}

QPoint DesktopShell::findFreeCell(const QString& ignoreKey) const {
    int rows = gridMaxRows();
    for (int c = 0; c < 40; ++c) {
        for (int r = 0; r < rows; ++r) {
            QPoint candidate(c, r);
            if (iconKeyAtCell(candidate, ignoreKey).isEmpty()) return candidate;
        }
    }
    return QPoint(0, 0);
}

QString DesktopShell::desktopMenuStyle() const {
    return QString(
        "QMenu { background: %1; color: %2; border: 1px solid %3; border-radius: 9px; padding: 5px; }"
        "QMenu::item { padding: 6px 14px; border-radius: 5px; }"
        "QMenu::item:selected { background: %4; color: %5; }"
        "QMenu::item:disabled { color: #71717a; }"
        "QMenu::separator { height: 1px; background: %3; margin: 4px 6px; }")
        .arg(m_theme.darkMode ? "#18181b" : "#ffffff",
             m_theme.textPrimary(),
             m_theme.borderHex(),
             m_theme.effectiveAccent(),
             m_theme.accentButtonText());
}

void DesktopShell::restackDesktopLayer() {
    for (auto* icon : m_desktopIcons) icon->lower();
    if (m_wallpaperLabel) m_wallpaperLabel->lower();
    if (m_taskbar) m_taskbar->raise();
    if (m_perfHud && m_perfHud->isVisible()) m_perfHud->raise();
    if (m_startMenu && m_startMenuOpen) m_startMenu->raise();
    if (m_controlPopup && m_controlPopupOpen) m_controlPopup->raise();
}

void DesktopShell::syncDesktopWatcher() {
    QString target = activeDesktopDir();
    if (m_watchedDesktopDir == target) return;
    if (!m_desktopWatcher->directories().isEmpty()) {
        m_desktopWatcher->removePaths(m_desktopWatcher->directories());
    }
    m_watchedDesktopDir = target;
    m_desktopWatcher->addPath(target);
}

void DesktopShell::handleIconDropped(DesktopAppIcon* icon, const QPoint& droppedPx) {
    QString key = icon->key();
    QPoint oldCell = m_iconGridPos.value(key, QPoint(0, 0));
    QPoint newCell = pixelToGrid(droppedPx);

    QString occupantKey = iconKeyAtCell(newCell, key);
    if (!occupantKey.isEmpty()) m_iconGridPos[occupantKey] = oldCell;
    m_iconGridPos[key] = newCell;

    layoutDesktopIcons();
    restackDesktopLayer();
    scheduleSaveConfig();
}

void DesktopShell::layoutDesktopIcons() {
    int effectiveIconPx = m_theme.scaled(m_theme.iconSize);
    int maxC = gridMaxCols();
    int maxR = gridMaxRows();

    for (auto* icon : m_desktopIcons) {
        icon->updateAppearance(effectiveIconPx, m_theme.effectiveAccent(), m_theme.darkMode);
        icon->setVisible(m_theme.showDesktopIcons);

        QPoint cell = m_iconGridPos.value(icon->key(), QPoint(-1, -1));
        if (cell.x() < 0 || cell.y() < 0) {
            cell = findFreeCell(icon->key());
            m_iconGridPos[icon->key()] = cell;
        }
        icon->move(gridToPixel(QPoint(qBound(0, cell.x(), maxC - 1), qBound(0, cell.y(), maxR - 1))));
    }
}

void DesktopShell::autoArrangeDesktopIcons() {
    int rows = gridMaxRows();
    int idx = 0;
    for (auto* icon : m_desktopIcons) {
        m_iconGridPos[icon->key()] = QPoint(idx / rows, idx % rows);
        ++idx;
    }
    layoutDesktopIcons();
    restackDesktopLayer();
    scheduleSaveConfig();
}

void DesktopShell::clearDesktopSelection() {
    m_selectedKeys.clear();
    for (auto* icon : m_desktopIcons) icon->setSelected(false);
}

void DesktopShell::selectAllDesktopIcons() {
    m_selectedKeys.clear();
    for (auto* icon : m_desktopIcons) {
        m_selectedKeys.insert(icon->key());
        icon->setSelected(true);
    }
}

void DesktopShell::toggleDesktopIconSelection(const QString& key) {
    if (m_selectedKeys.contains(key)) m_selectedKeys.remove(key);
    else m_selectedKeys.insert(key);
    for (auto* icon : m_desktopIcons) {
        icon->setSelected(m_selectedKeys.contains(icon->key()));
    }
}

void DesktopShell::updateDesktopSelectionRect(const QRect& selRect, bool additive) {
    if (!additive) m_selectedKeys.clear();
    for (auto* icon : m_desktopIcons) {
        bool hit = icon->isVisible() && icon->geometry().intersects(selRect);
        if (hit) m_selectedKeys.insert(icon->key());
        icon->setSelected(m_selectedKeys.contains(icon->key()));
    }
}

QStringList DesktopShell::selectedDesktopFilePaths() const {
    QStringList paths;
    for (const QString& key : m_selectedKeys) {
        if (m_fileIconPaths.contains(key)) {
            paths.push_back(m_fileIconPaths.value(key));
        }
    }
    return paths;
}

void DesktopShell::copySelectedDesktopFiles(bool cut) {
    QStringList paths = selectedDesktopFilePaths();
    if (paths.isEmpty()) return;
    OSClipboard::copyPaths(paths, cut);
}

void DesktopShell::deleteSelectedDesktopFiles() {
    QStringList paths = selectedDesktopFilePaths();
    if (paths.isEmpty()) return;
    QString prompt = (paths.size() == 1)
        ? ("Permanently delete '" + QFileInfo(paths.first()).fileName() + "'?")
        : QString("Permanently delete %1 selected desktop files?").arg(paths.size());
    if (QMessageBox::question(nullptr, "Confirm Delete", prompt) != QMessageBox::Yes) return;

    bool any = false;
    for (const QString& fullPath : paths) {
        QFileInfo info(fullPath);
        bool ok = info.isDir() ? QDir(fullPath).removeRecursively() : QFile::remove(fullPath);
        if (ok) {
            QString key = "file:" + info.fileName();
            m_iconGridPos.remove(key);
            m_selectedKeys.remove(key);
            any = true;
        }
    }
    if (any) {
        scheduleSaveConfig();
        rebuildDesktopIcons();
    }
}

void DesktopShell::rebuildDesktopIcons() {
    for (auto* icon : m_desktopIcons) {
        icon->hide();
        icon->deleteLater();
    }
    m_desktopIcons.clear();
    m_fileIconPaths.clear();

    for (const auto& app : m_apps) {
        if (m_hiddenApps.contains(app.id)) continue;

        auto* iconWidget = new DesktopAppIcon(app.id, app.name, m_desktop, app.id);
        iconWidget->setCustomIconPath(resolveAppIconPath(app.id));
        iconWidget->setSelected(m_selectedKeys.contains(app.id));
        iconWidget->onSelectToggle = [this, id = app.id](bool) {
            closeStartMenu();
            toggleDesktopIconSelection(id);
        };
        iconWidget->onClicked = [this, app]() {
            closeStartMenu();
            clearDesktopSelection();
            launchApp(app);
        };
        iconWidget->onDropped = [this, iconWidget](const QPoint& pt) { handleIconDropped(iconWidget, pt); };
        iconWidget->onContextMenu = [this, app, iconWidget](const QPoint& globalPos) {
            closeStartMenu();
            QPointer<DesktopAppIcon> safeIcon(iconWidget);
            QMenu menu(this);
            menu.setStyleSheet(desktopMenuStyle());
            QAction* actOpen = menu.addAction("Open " + app.name);
            QAction* actMore = menu.addAction("More Settings...");
            menu.addSeparator();
            QAction* actRemove = menu.addAction("Remove from Desktop");
            QAction* chosen = menu.exec(globalPos);
            clearDesktopSelection();
            if (safeIcon) {
                QEvent leaveEv(QEvent::Leave);
                QApplication::sendEvent(safeIcon, &leaveEv);
                safeIcon->update();
            }
            if (chosen == actOpen) launchApp(app);
            else if (chosen == actMore) openAppSettingsDialog(app);
            else if (chosen == actRemove) {
                m_hiddenApps.insert(app.id);
                rebuildDesktopIcons();
                scheduleSaveConfig();
            }
        };
        m_desktopIcons.push_back(iconWidget);
    }

    for (const auto& m : m_tapps) {
        QString appId = "tapp:" + m.id;
        if (!m_pinnedTApps.contains(appId)) continue;

        auto* iconWidget = new DesktopAppIcon(appId, m.name, m_desktop, "tapp", m.iconCode, m.iconColor);
        iconWidget->setCustomIconPath(resolveAppIconPath(appId));
        iconWidget->setSelected(m_selectedKeys.contains(appId));
        iconWidget->onSelectToggle = [this, appId](bool) {
            closeStartMenu();
            toggleDesktopIconSelection(appId);
        };
        iconWidget->onClicked = [this, appId]() {
            closeStartMenu();
            clearDesktopSelection();
            launchApp(findAppSpec(appId));
        };
        iconWidget->onDropped = [this, iconWidget](const QPoint& pt) { handleIconDropped(iconWidget, pt); };
        iconWidget->onContextMenu = [this, m, appId, iconWidget](const QPoint& globalPos) {
            closeStartMenu();
            QPointer<DesktopAppIcon> safeIcon(iconWidget);
            QMenu menu(this);
            menu.setStyleSheet(desktopMenuStyle());
            QAction* actOpen = menu.addAction("Open " + m.name);
            QAction* actMore = menu.addAction("More Settings...");
            menu.addSeparator();
            QAction* actUnpin = menu.addAction("Unpin from Desktop");
            QAction* chosen = menu.exec(globalPos);
            clearDesktopSelection();
            if (safeIcon) {
                QEvent leaveEv(QEvent::Leave);
                QApplication::sendEvent(safeIcon, &leaveEv);
                safeIcon->update();
            }
            if (chosen == actOpen) launchApp(findAppSpec(appId));
            else if (chosen == actMore) openAppSettingsDialog(findAppSpec(appId));
            else if (chosen == actUnpin) {
                m_pinnedTApps.remove(appId);
                rebuildDesktopIcons();
                scheduleSaveConfig();
            }
        };
        m_desktopIcons.push_back(iconWidget);
    }

    for (const auto& m : m_linuxApps) {
        QString appId = "linux:" + m.id;
        if (!m_pinnedLinuxApps.contains(appId)) continue;

        auto* iconWidget = new DesktopAppIcon(appId, m.name, m_desktop, "tapp", m.iconCode, m.iconColor);
        iconWidget->setCustomIconPath(resolveAppIconPath(appId));
        iconWidget->setSelected(m_selectedKeys.contains(appId));
        iconWidget->onSelectToggle = [this, appId](bool) {
            closeStartMenu();
            toggleDesktopIconSelection(appId);
        };
        iconWidget->onClicked = [this, appId]() {
            closeStartMenu();
            clearDesktopSelection();
            launchApp(findAppSpec(appId));
        };
        iconWidget->onDropped = [this, iconWidget](const QPoint& pt) { handleIconDropped(iconWidget, pt); };
        iconWidget->onContextMenu = [this, m, appId, iconWidget](const QPoint& globalPos) {
            closeStartMenu();
            QPointer<DesktopAppIcon> safeIcon(iconWidget);
            QMenu menu(this);
            menu.setStyleSheet(desktopMenuStyle());
            QAction* actOpen = menu.addAction("Open " + m.name);
            QAction* actMore = menu.addAction("More Settings...");
            menu.addSeparator();
            QAction* actUnpin = menu.addAction("Unpin from Desktop");
            QAction* chosen = menu.exec(globalPos);
            clearDesktopSelection();
            if (safeIcon) {
                QEvent leaveEv(QEvent::Leave);
                QApplication::sendEvent(safeIcon, &leaveEv);
                safeIcon->update();
            }
            if (chosen == actOpen) launchApp(findAppSpec(appId));
            else if (chosen == actMore) openAppSettingsDialog(findAppSpec(appId));
            else if (chosen == actUnpin) {
                m_pinnedLinuxApps.remove(appId);
                rebuildDesktopIcons();
                scheduleSaveConfig();
            }
        };
        m_desktopIcons.push_back(iconWidget);
    }

    for (const auto& m : m_termuxApps) {
        QString appId = "termux:" + m.id;
        if (!m_pinnedTermuxApps.contains(appId)) continue;

        auto* iconWidget = new DesktopAppIcon(appId, m.name, m_desktop, "tapp", m.iconCode, m.iconColor);
        iconWidget->setCustomIconPath(resolveAppIconPath(appId));
        iconWidget->setSelected(m_selectedKeys.contains(appId));
        iconWidget->onSelectToggle = [this, appId](bool) {
            closeStartMenu();
            toggleDesktopIconSelection(appId);
        };
        iconWidget->onClicked = [this, appId]() {
            closeStartMenu();
            clearDesktopSelection();
            launchApp(findAppSpec(appId));
        };
        iconWidget->onDropped = [this, iconWidget](const QPoint& pt) { handleIconDropped(iconWidget, pt); };
        iconWidget->onContextMenu = [this, m, appId, iconWidget](const QPoint& globalPos) {
            closeStartMenu();
            QPointer<DesktopAppIcon> safeIcon(iconWidget);
            QMenu menu(this);
            menu.setStyleSheet(desktopMenuStyle());
            QAction* actOpen = menu.addAction("Open " + m.name);
            QAction* actMore = menu.addAction("More Settings...");
            menu.addSeparator();
            QAction* actUnpin = menu.addAction("Unpin from Desktop");
            QAction* chosen = menu.exec(globalPos);
            clearDesktopSelection();
            if (safeIcon) {
                QEvent leaveEv(QEvent::Leave);
                QApplication::sendEvent(safeIcon, &leaveEv);
                safeIcon->update();
            }
            if (chosen == actOpen) launchApp(findAppSpec(appId));
            else if (chosen == actMore) openAppSettingsDialog(findAppSpec(appId));
            else if (chosen == actUnpin) {
                m_pinnedTermuxApps.remove(appId);
                rebuildDesktopIcons();
                scheduleSaveConfig();
            }
        };
        m_desktopIcons.push_back(iconWidget);
    }

    QDir deskDir(activeDesktopDir());
    QFileInfoList entries = deskDir.entryInfoList(
        QDir::AllEntries | QDir::NoDotAndDotDot,
        QDir::DirsFirst | QDir::IgnoreCase | QDir::Name);

    for (const QFileInfo& info : entries) {
        QString key = "file:" + info.fileName();
        QString fullPath = info.absoluteFilePath();
        bool isDir = info.isDir();
        QString kind = isDir ? "file_folder" : "file_doc";
        QString badge = isDir ? "" : info.suffix().toUpper();

        m_fileIconPaths.insert(key, fullPath);
        auto* iconWidget = new DesktopAppIcon(key, info.fileName(), m_desktop, kind, badge);
        iconWidget->setCustomIconPath(resolveAppIconPath(kind));
        iconWidget->setSelected(m_selectedKeys.contains(key));
        iconWidget->onSelectToggle = [this, key](bool) {
            closeStartMenu();
            toggleDesktopIconSelection(key);
        };
        iconWidget->onClicked = [this, fullPath]() {
            closeStartMenu();
            clearDesktopSelection();
            openDesktopPath(fullPath);
        };
        iconWidget->onDropped = [this, iconWidget](const QPoint& pt) { handleIconDropped(iconWidget, pt); };
        iconWidget->onContextMenu = [this, fullPath, key, iconWidget](const QPoint& globalPos) {
            closeStartMenu();
            QPointer<DesktopAppIcon> safeIcon(iconWidget);
            showDesktopFileMenu(fullPath, key, globalPos);
            clearDesktopSelection();
            if (safeIcon) {
                QEvent leaveEv(QEvent::Leave);
                QApplication::sendEvent(safeIcon, &leaveEv);
                safeIcon->update();
            }
        };
        m_desktopIcons.push_back(iconWidget);
    }

    layoutDesktopIcons();
    restackDesktopLayer();
}

void DesktopShell::openDesktopPath(const QString& target) {
    QFileInfo info(target);
    if (!info.exists()) { rebuildDesktopIcons(); return; }
    if (info.isDir()) { launchApp(findAppSpec("file_manager"), info.absoluteFilePath()); return; }
    QString ext = info.suffix().toLower();
    if (ext == "tapp" || ext == "so" || ext == "appimage" || ext == "deb") {
        launchApp(findAppSpec("installer"), info.absoluteFilePath());
        return;
    }
    if (MediaViewerWidget::isImageExtension(ext) || MediaViewerWidget::isVideoExtension(ext)) {
        launchApp(findAppSpec("media_viewer"), info.absoluteFilePath());
        return;
    }
    if (ext == "tos") {
        runScriptFile(info.absoluteFilePath());
        return;
    }
    if (CodeEditorWidget::isCodeExtension(ext)) {
        launchApp(findAppSpec("code_editor"), info.absoluteFilePath());
        return;
    }
    QDesktopServices::openUrl(QUrl::fromLocalFile(info.absoluteFilePath()));
}

void DesktopShell::createDesktopFile(const QString& defaultExt, const QString& defaultName, const QString& templateText) {
    bool ok = false;
    QString name = QInputDialog::getText(nullptr, "New Desktop File", "File name:", QLineEdit::Normal, defaultName, &ok);
    name = name.trimmed();
    if (!ok || name.isEmpty()) return;
    if (name.contains('/') || name == "." || name == "..") return;
    if (!defaultExt.isEmpty() && !name.contains('.')) name += "." + defaultExt;

    QString fullPath = QDir(activeDesktopDir()).filePath(name);
    if (QFileInfo::exists(fullPath)) {
        QMessageBox::warning(nullptr, "File Exists", "'" + name + "' already exists on Desktop.");
        return;
    }
    QFile f(fullPath);
    if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        if (!templateText.isEmpty()) f.write(templateText.toUtf8());
        f.close();
        rebuildDesktopIcons();
    }
}

void DesktopShell::createDesktopFolder() {
    bool ok = false;
    QString name = QInputDialog::getText(nullptr, "New Desktop Folder", "Folder name:", QLineEdit::Normal, "", &ok);
    name = name.trimmed();
    if (!ok || name.isEmpty() || name.contains('/')) return;
    if (QDir(activeDesktopDir()).mkdir(name)) rebuildDesktopIcons();
}

void DesktopShell::pasteToDesktop() {
    QString err;
    int n = OSClipboard::pasteInto(activeDesktopDir(), m_theme.sandboxMode, &err);
    if (!err.isEmpty()) QMessageBox::warning(nullptr, "Paste", err);
    if (n > 0) rebuildDesktopIcons();
}

void DesktopShell::showDesktopFileMenu(const QString& fullPath, const QString& key, const QPoint& globalPos) {
    QFileInfo info(fullPath);
    if (!info.exists()) { rebuildDesktopIcons(); return; }

    QStringList selFiles = selectedDesktopFilePaths();
    if (selFiles.size() > 1 && m_selectedKeys.contains(key)) {
        QMenu menu(this);
        menu.setStyleSheet(desktopMenuStyle());
        QAction* actCopy = menu.addAction(QString("Copy (%1 items)").arg(selFiles.size()));
        QAction* actCut  = menu.addAction(QString("Cut (%1 items)").arg(selFiles.size()));
        menu.addSeparator();
        QAction* actDel  = menu.addAction(QString("Delete (%1 items)").arg(selFiles.size()));
        QAction* chosen = menu.exec(globalPos);
        if (chosen == actCopy) copySelectedDesktopFiles(false);
        else if (chosen == actCut) copySelectedDesktopFiles(true);
        else if (chosen == actDel) deleteSelectedDesktopFiles();
        return;
    }

    QMenu menu(this);
    menu.setStyleSheet(desktopMenuStyle());

    QAction* actOpen = menu.addAction("Open");
    QHash<QAction*, QString> openWithMap;
    QAction* actOpenWithCustom = nullptr;
    if (!info.isDir()) {
        QMenu* owMenu = menu.addMenu("Open With");
        owMenu->setStyleSheet(desktopMenuStyle());
        openWithMap.insert(owMenu->addAction("Media Studio"), "media_viewer");
        openWithMap.insert(owMenu->addAction("Code Editor"), "code_editor");
        QString extLow = info.suffix().toLower();
        if (extLow == "appimage" || extLow == "deb" || extLow == "tapp" || extLow == "so") {
            openWithMap.insert(owMenu->addAction("Installer"), "installer");
        }
        bool addedSep = false;
        for (const AppSpec& a : allStartMenuApps()) {
            if (!a.id.startsWith("linux:") && !a.id.startsWith("termux:")) continue;
            if (!addedSep) { owMenu->addSeparator(); addedSep = true; }
            openWithMap.insert(owMenu->addAction(a.name), a.id);
        }
        owMenu->addSeparator();
        actOpenWithCustom = owMenu->addAction("Custom Command...");
    }
    QAction* actEdit = info.isDir() ? nullptr : menu.addAction("Edit in Code Editor");
    QString lowExt = info.suffix().toLower();
    QAction* actInstall = (lowExt == "tapp" || lowExt == "so" || lowExt == "appimage" || lowExt == "deb")
        ? menu.addAction("Install via Installer...") : nullptr;
    QAction* actPackage = (info.suffix().toLower() == "tos")
        ? menu.addAction("Package as Verified App (.tapp)...") : nullptr;
    menu.addSeparator();
    QAction* actCopy = menu.addAction("Copy");
    QAction* actCut = menu.addAction("Cut");
    menu.addSeparator();
    QAction* actRename = menu.addAction("Rename");
    QAction* actDelete = menu.addAction("Delete");

    QAction* chosen = menu.exec(globalPos);
    if (!chosen) return;
    if (chosen == actOpen) openDesktopPath(fullPath);
    else if (openWithMap.contains(chosen)) launchApp(findAppSpec(openWithMap.value(chosen)), fullPath);
    else if (actOpenWithCustom && chosen == actOpenWithCustom) openFileWithCustomCommand(fullPath);
    else if (actEdit && chosen == actEdit) launchApp(findAppSpec("code_editor"), fullPath);
    else if (actInstall && chosen == actInstall) launchApp(findAppSpec("installer"), fullPath);
    else if (actPackage && chosen == actPackage) launchApp(findAppSpec("installer"));
    else if (chosen == actCopy) OSClipboard::copyPath(fullPath, false);
    else if (chosen == actCut) OSClipboard::copyPath(fullPath, true);
    else if (chosen == actRename) {
        bool ok = false;
        QString newName = QInputDialog::getText(nullptr, "Rename", "New name:", QLineEdit::Normal, info.fileName(), &ok);
        newName = newName.trimmed();
        if (!ok || newName.isEmpty() || newName == info.fileName() || newName.contains('/')) return;
        if (QFile::rename(fullPath, info.absolutePath() + "/" + newName)) {
            if (m_iconGridPos.contains(key)) {
                m_iconGridPos["file:" + newName] = m_iconGridPos.take(key);
                scheduleSaveConfig();
            }
            rebuildDesktopIcons();
        }
    } else if (chosen == actDelete) {
        if (QMessageBox::question(nullptr, "Confirm Delete", "Permanently delete '" + info.fileName() + "'?") == QMessageBox::Yes) {
            bool ok = info.isDir() ? QDir(fullPath).removeRecursively() : QFile::remove(fullPath);
            if (ok) {
                m_iconGridPos.remove(key);
                scheduleSaveConfig();
                rebuildDesktopIcons();
            }
        }
    }
}
