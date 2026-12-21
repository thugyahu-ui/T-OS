#include "Desktop.hpp"
#include "CodeEditor.hpp"
#include "MediaViewer.hpp"
#include <QApplication>
#include <QDesktopServices>
#include <QDir>
#include <QEvent>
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
    return QPoint(gridMargin() + cell.x() * gridCellW(), gridMargin() + cell.y() * gridCellH());
}

QPoint DesktopShell::pixelToGrid(const QPoint& px) const {
    int c = qBound(0, qRound(double(px.x() - gridMargin()) / qMax(1, gridCellW())), gridMaxCols() - 1);
    int r = qBound(0, qRound(double(px.y() - gridMargin()) / qMax(1, gridCellH())), gridMaxRows() - 1);
    return QPoint(c, r);
}

QString DesktopShell::iconKeyAtCell(const QPoint& cell, const QString& ignoreKey) const {
    for (auto* ic : m_desktopIcons) {
        if (ic->key() == ignoreKey) continue;
        if (m_iconGridPos.value(ic->key(), QPoint(-1, -1)) == cell) return ic->key();
    }
    return {};
}

QPoint DesktopShell::findFreeCell(const QString& ignoreKey) const {
    int rows = gridMaxRows();
    for (int c = 0; c < 40; ++c) {
        for (int r = 0; r < rows; ++r) {
            if (iconKeyAtCell(QPoint(c, r), ignoreKey).isEmpty()) return QPoint(c, r);
        }
    }
    return QPoint(0, 0);
}

QString DesktopShell::desktopMenuStyle() const {
    return OSStyle::menu(m_theme);
}

void DesktopShell::restackDesktopLayer() {
    for (auto* ic : m_desktopIcons) ic->lower();
    if (m_wallpaperLabel) m_wallpaperLabel->lower();
    if (m_taskbar) m_taskbar->raise();
    if (m_perfHud && m_perfHud->isVisible()) m_perfHud->raise();
    if (m_startMenu && m_startMenuOpen) m_startMenu->raise();
    if (m_controlPopup && m_controlPopupOpen) m_controlPopup->raise();
}

void DesktopShell::syncDesktopWatcher() {
    QString tgt = activeDesktopDir();
    if (m_watchedDesktopDir == tgt) return;
    if (!m_desktopWatcher->directories().isEmpty()) {
        m_desktopWatcher->removePaths(m_desktopWatcher->directories());
    }
    m_watchedDesktopDir = tgt;
    m_desktopWatcher->addPath(tgt);
}

void DesktopShell::handleIconDropped(DesktopAppIcon* icon, const QPoint& droppedPx) {
    QString key = icon->key();
    QPoint oldCell = m_iconGridPos.value(key, QPoint(0, 0));
    QPoint newCell = pixelToGrid(droppedPx);
    QString occ = iconKeyAtCell(newCell, key);
    if (!occ.isEmpty()) m_iconGridPos[occ] = oldCell;
    m_iconGridPos[key] = newCell;
    layoutDesktopIcons();
    restackDesktopLayer();
    scheduleSaveConfig();
}

void DesktopShell::layoutDesktopIcons() {
    int px = m_theme.scaled(m_theme.iconSize);
    int maxC = gridMaxCols();
    int maxR = gridMaxRows();

    for (auto* ic : m_desktopIcons) {
        ic->updateAppearance(px, m_theme.effectiveAccent(), m_theme.darkMode);
        ic->setVisible(m_theme.showDesktopIcons);
        QPoint cell = m_iconGridPos.value(ic->key(), QPoint(-1, -1));
        if (cell.x() < 0 || cell.y() < 0) {
            cell = findFreeCell(ic->key());
            m_iconGridPos[ic->key()] = cell;
        }
        ic->move(gridToPixel(QPoint(qBound(0, cell.x(), maxC - 1), qBound(0, cell.y(), maxR - 1))));
    }
}

void DesktopShell::autoArrangeDesktopIcons() {
    int rows = gridMaxRows();
    int i = 0;
    for (auto* ic : m_desktopIcons) {
        m_iconGridPos[ic->key()] = QPoint(i / rows, i % rows);
        ++i;
    }
    layoutDesktopIcons();
    restackDesktopLayer();
    scheduleSaveConfig();
}

void DesktopShell::clearDesktopSelection() {
    m_selectedKeys.clear();
    for (auto* ic : m_desktopIcons) ic->setSelected(false);
}

void DesktopShell::selectAllDesktopIcons() {
    m_selectedKeys.clear();
    for (auto* ic : m_desktopIcons) {
        m_selectedKeys.insert(ic->key());
        ic->setSelected(true);
    }
}

void DesktopShell::toggleDesktopIconSelection(const QString& key) {
    if (m_selectedKeys.contains(key)) m_selectedKeys.remove(key);
    else m_selectedKeys.insert(key);
    for (auto* ic : m_desktopIcons) ic->setSelected(m_selectedKeys.contains(ic->key()));
}

void DesktopShell::updateDesktopSelectionRect(const QRect& selRect, bool additive) {
    if (!additive) m_selectedKeys.clear();
    for (auto* ic : m_desktopIcons) {
        if (ic->isVisible() && ic->geometry().intersects(selRect)) m_selectedKeys.insert(ic->key());
        ic->setSelected(m_selectedKeys.contains(ic->key()));
    }
}

QStringList DesktopShell::selectedDesktopFilePaths() const {
    QStringList paths;
    for (const QString& k : m_selectedKeys) {
        if (m_fileIconPaths.contains(k)) paths.push_back(m_fileIconPaths.value(k));
    }
    return paths;
}

void DesktopShell::copySelectedDesktopFiles(bool cut) {
    QStringList paths = selectedDesktopFilePaths();
    if (!paths.isEmpty()) OSClipboard::copyPaths(paths, cut);
}

void DesktopShell::deleteSelectedDesktopFiles() {
    QStringList paths = selectedDesktopFilePaths();
    if (paths.isEmpty()) return;
    QString prompt = (paths.size() == 1)
        ? ("Delete '" + sanitizeSingleLine(QFileInfo(paths.first()).fileName(), 60) + "'?")
        : QString("Delete %1 selected items?").arg(paths.size());
    if (QMessageBox::question(this, "Confirm Delete", prompt,
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;

    bool any = false;
    for (const QString& p : paths) {
        QFileInfo fi(p);
        bool ok = fi.isDir() ? QDir(p).removeRecursively() : QFile::remove(p);
        if (ok) {
            QString key = "file:" + fi.fileName();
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
    for (auto* ic : m_desktopIcons) {
        ic->hide();
        ic->deleteLater();
    }
    m_desktopIcons.clear();
    m_fileIconPaths.clear();

    auto addAppIcon = [&](const QString& appId, const QString& name, const QString& kind,
                          const QString& badge, const QString& col,
                          const QString& removeLabel, std::function<void()> onRemove) {
        auto* ic = new DesktopAppIcon(appId, name, m_desktop, kind, badge, col);
        ic->setCustomIconPath(resolveAppIconPath(appId));
        ic->setSelected(m_selectedKeys.contains(appId));
        ic->onSelectToggle = [this, appId](bool) { closeStartMenu(); toggleDesktopIconSelection(appId); };
        ic->onClicked = [this, appId]() { closeStartMenu(); clearDesktopSelection(); launchApp(findAppSpec(appId)); };
        ic->onDropped = [this, ic](const QPoint& pt) { handleIconDropped(ic, pt); };
        ic->onContextMenu = [this, appId, name, removeLabel, onRemove, ic](const QPoint& gpos) {
            closeStartMenu();
            QPointer<DesktopAppIcon> safe(ic);
            QMenu menu(this);
            menu.setStyleSheet(desktopMenuStyle());
            QAction* aOpen = menu.addAction("Open " + name);
            QAction* aMore = menu.addAction("Settings...");
            menu.addSeparator();
            QAction* aRem = menu.addAction(removeLabel);
            QAction* pick = menu.exec(gpos);
            clearDesktopSelection();
            if (safe) {
                QEvent ev(QEvent::Leave);
                QApplication::sendEvent(safe, &ev);
                safe->update();
            }
            if (pick == aOpen) launchApp(findAppSpec(appId));
            else if (pick == aMore) openAppSettingsDialog(findAppSpec(appId));
            else if (pick == aRem && onRemove) {
                onRemove();
                rebuildDesktopIcons();
                scheduleSaveConfig();
            }
        };
        m_desktopIcons.push_back(ic);
    };

    for (const auto& app : m_apps) {
        if (m_hiddenApps.contains(app.id)) continue;
        addAppIcon(app.id, app.name, app.id, "", "", "Remove from Desktop",
                   [this, id = app.id]() { m_hiddenApps.insert(id); });
    }
    for (const auto& m : m_tapps) {
        QString id = "tapp:" + m.id;
        if (!m_pinnedTApps.contains(id)) continue;
        addAppIcon(id, m.name, "tapp", m.iconCode, m.iconColor, "Unpin",
                   [this, id]() { m_pinnedTApps.remove(id); });
    }
    for (const auto& m : m_linuxApps) {
        QString id = "linux:" + m.id;
        if (!m_pinnedLinuxApps.contains(id)) continue;
        addAppIcon(id, m.name, "tapp", m.iconCode, m.iconColor, "Unpin",
                   [this, id]() { m_pinnedLinuxApps.remove(id); });
    }
    for (const auto& m : m_termuxApps) {
        QString id = "termux:" + m.id;
        if (!m_pinnedTermuxApps.contains(id)) continue;
        addAppIcon(id, m.name, "tapp", m.iconCode, m.iconColor, "Unpin",
                   [this, id]() { m_pinnedTermuxApps.remove(id); });
    }

    QDir desk(activeDesktopDir());
    for (const QFileInfo& fi : desk.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot, QDir::DirsFirst | QDir::IgnoreCase | QDir::Name)) {
        QString key = "file:" + fi.fileName();
        QString full = fi.absoluteFilePath();
        QString kind = fi.isDir() ? "file_folder" : "file_doc";
        QString badge = fi.isDir() ? "" : fi.suffix().toUpper();

        m_fileIconPaths.insert(key, full);
        auto* ic = new DesktopAppIcon(key, fi.fileName(), m_desktop, kind, badge);
        ic->setCustomIconPath(resolveAppIconPath(kind));
        ic->setSelected(m_selectedKeys.contains(key));
        ic->onSelectToggle = [this, key](bool) { closeStartMenu(); toggleDesktopIconSelection(key); };
        ic->onClicked = [this, full]() { closeStartMenu(); clearDesktopSelection(); openDesktopPath(full); };
        ic->onDropped = [this, ic](const QPoint& pt) { handleIconDropped(ic, pt); };
        ic->onContextMenu = [this, full, key, ic](const QPoint& gpos) {
            closeStartMenu();
            QPointer<DesktopAppIcon> safe(ic);
            showDesktopFileMenu(full, key, gpos);
            clearDesktopSelection();
            if (safe) {
                QEvent ev(QEvent::Leave);
                QApplication::sendEvent(safe, &ev);
                safe->update();
            }
        };
        m_desktopIcons.push_back(ic);
    }

    layoutDesktopIcons();
    restackDesktopLayer();
}

void DesktopShell::openDesktopPath(const QString& target) {
    QFileInfo fi(target);
    if (!fi.exists()) { rebuildDesktopIcons(); return; }
    if (fi.isDir()) { launchApp(findAppSpec("file_manager"), fi.absoluteFilePath()); return; }

    QString ext = fi.suffix().toLower();
    if (ext == "tapp" || ext == "so" || ext == "appimage" || ext == "deb") {
        launchApp(findAppSpec("installer"), fi.absoluteFilePath());
        return;
    }
    if (MediaViewerWidget::isImageExtension(ext) || MediaViewerWidget::isVideoExtension(ext)) {
        launchApp(findAppSpec("media_viewer"), fi.absoluteFilePath());
        return;
    }
    if (ext == "tos") { runScriptFile(fi.absoluteFilePath()); return; }
    if (CodeEditorWidget::isCodeExtension(ext)) { launchApp(findAppSpec("code_editor"), fi.absoluteFilePath()); return; }
    QDesktopServices::openUrl(QUrl::fromLocalFile(fi.absoluteFilePath()));
}

void DesktopShell::createDesktopFile(const QString& defaultExt, const QString& defaultName, const QString& templateText) {
    bool ok = false;
    QString name = sanitizeSingleLine(
        QInputDialog::getText(this, "New File", "File name:", QLineEdit::Normal, defaultName, &ok), 120);
    if (!ok || name.isEmpty() || name.contains('/') || name.contains('\\') || name == "." || name == "..") return;
    if (!defaultExt.isEmpty() && !name.contains('.')) name += "." + defaultExt;

    QString full = QDir(activeDesktopDir()).filePath(name);
    if (QFileInfo::exists(full)) {
        QMessageBox::warning(this, "File Exists", "'" + name + "' already exists.");
        return;
    }
    QFile f(full);
    if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        if (!templateText.isEmpty()) f.write(templateText.toUtf8());
        f.close();
        rebuildDesktopIcons();
    }
}

void DesktopShell::createDesktopFolder() {
    bool ok = false;
    QString name = sanitizeSingleLine(
        QInputDialog::getText(this, "New Folder", "Folder name:", QLineEdit::Normal, "", &ok), 120);
    if (!ok || name.isEmpty() || name.contains('/') || name.contains('\\') || name == "." || name == "..") return;
    if (QDir(activeDesktopDir()).mkdir(name)) rebuildDesktopIcons();
}

void DesktopShell::pasteToDesktop() {
    QString err;
    int n = OSClipboard::pasteInto(activeDesktopDir(), m_theme.sandboxMode, &err);
    if (!err.isEmpty()) QMessageBox::warning(this, "Paste", err);
    if (n > 0) rebuildDesktopIcons();
}

void DesktopShell::showDesktopFileMenu(const QString& fullPath, const QString& key, const QPoint& globalPos) {
    QFileInfo fi(fullPath);
    if (!fi.exists()) { rebuildDesktopIcons(); return; }

    QStringList sel = selectedDesktopFilePaths();
    if (sel.size() > 1 && m_selectedKeys.contains(key)) {
        QMenu menu(this);
        menu.setStyleSheet(desktopMenuStyle());
        QAction* aCopy = menu.addAction(QString("Copy (%1)").arg(sel.size()));
        QAction* aCut = menu.addAction(QString("Cut (%1)").arg(sel.size()));
        menu.addSeparator();
        QAction* aDel = menu.addAction(QString("Delete (%1)").arg(sel.size()));
        QAction* pick = menu.exec(globalPos);
        if (pick == aCopy) copySelectedDesktopFiles(false);
        else if (pick == aCut) copySelectedDesktopFiles(true);
        else if (pick == aDel) deleteSelectedDesktopFiles();
        return;
    }

    QMenu menu(this);
    menu.setStyleSheet(desktopMenuStyle());
    QAction* aOpen = menu.addAction("Open");
    QHash<QAction*, QString> owMap;
    QAction* aCustom = nullptr;

    if (!fi.isDir()) {
        QMenu* ow = menu.addMenu("Open With");
        ow->setStyleSheet(desktopMenuStyle());
        owMap.insert(ow->addAction("Media Studio"), "media_viewer");
        owMap.insert(ow->addAction("Code Editor"), "code_editor");
        QString ext = fi.suffix().toLower();
        if (ext == "appimage" || ext == "deb" || ext == "tapp" || ext == "so") {
            owMap.insert(ow->addAction("Installer"), "installer");
        }
        bool sep = false;
        for (const AppSpec& a : allStartMenuApps()) {
            if (!a.id.startsWith("linux:") && !a.id.startsWith("termux:")) continue;
            if (!sep) { ow->addSeparator(); sep = true; }
            owMap.insert(ow->addAction(a.name), a.id);
        }
        ow->addSeparator();
        aCustom = ow->addAction("Custom Command...");
    }

    QString ext = fi.suffix().toLower();
    QAction* aEdit = fi.isDir() ? nullptr : menu.addAction("Edit");
    QAction* aInst = (ext == "tapp" || ext == "so" || ext == "appimage" || ext == "deb") ? menu.addAction("Install...") : nullptr;
    QAction* aPkg = (ext == "tos") ? menu.addAction("Package (.tapp)...") : nullptr;
    menu.addSeparator();
    QAction* aCopy = menu.addAction("Copy");
    QAction* aCut = menu.addAction("Cut");
    menu.addSeparator();
    QAction* aRen = menu.addAction("Rename");
    QAction* aDel = menu.addAction("Delete");

    QAction* pick = menu.exec(globalPos);
    if (!pick) return;

    if (pick == aOpen) openDesktopPath(fullPath);
    else if (owMap.contains(pick)) launchApp(findAppSpec(owMap.value(pick)), fullPath);
    else if (aCustom && pick == aCustom) openFileWithCustomCommand(fullPath);
    else if (aEdit && pick == aEdit) launchApp(findAppSpec("code_editor"), fullPath);
    else if (aInst && pick == aInst) launchApp(findAppSpec("installer"), fullPath);
    else if (aPkg && pick == aPkg) launchApp(findAppSpec("installer"));
    else if (pick == aCopy) OSClipboard::copyPath(fullPath, false);
    else if (pick == aCut) OSClipboard::copyPath(fullPath, true);
    else if (pick == aRen) {
        bool ok = false;
        QString next = sanitizeSingleLine(
            QInputDialog::getText(this, "Rename", "New name:", QLineEdit::Normal, fi.fileName(), &ok), 120);
        if (!ok || next.isEmpty() || next == fi.fileName() || next.contains('/') || next.contains('\\') || next == "." || next == "..") return;
        if (QFile::rename(fullPath, fi.absolutePath() + "/" + next)) {
            if (m_iconGridPos.contains(key)) {
                m_iconGridPos["file:" + next] = m_iconGridPos.take(key);
                scheduleSaveConfig();
            }
            rebuildDesktopIcons();
        }
    } else if (pick == aDel) {
        QString prompt = "Delete '" + sanitizeSingleLine(fi.fileName(), 60) + "'?";
        if (QMessageBox::question(this, "Confirm Delete", prompt,
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes) {
            bool ok = fi.isDir() ? QDir(fullPath).removeRecursively() : QFile::remove(fullPath);
            if (ok) {
                m_iconGridPos.remove(key);
                scheduleSaveConfig();
                rebuildDesktopIcons();
            }
        }
    }
}
