#pragma once

#include "CodeEditor.hpp"
#include "MediaViewer.hpp"
#include "OSWindow.hpp"
#include <QAbstractItemView>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QShortcut>
#include <QStackedWidget>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <QVector>
#include <algorithm>

class MarqueeSelectionOverlay : public QWidget {
public:
    explicit MarqueeSelectionOverlay(QWidget* parent = nullptr) : QWidget(parent) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_TranslucentBackground);
        hide();
    }

    void updateBox(const QRect& r, const QColor& accent) {
        m_accent = accent;
        setGeometry(r);
        if (!isVisible()) show();
        raise();
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(), QColor(m_accent.red(), m_accent.green(), m_accent.blue(), 48));
        p.setPen(QPen(QColor(m_accent.red(), m_accent.green(), m_accent.blue(), 215), 1.3));
        p.drawRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5));
    }

private:
    QColor m_accent = QColor("#3b82f6");
};

class ViewportDragSelector : public QObject {
public:
    std::function<QColor()> accentProvider;
    std::function<void(const QRect&, bool)> onUpdateRect;

    explicit ViewportDragSelector(QWidget* viewport, QObject* parent = nullptr)
        : QObject(parent), m_vp(viewport) {
        m_box = new MarqueeSelectionOverlay(viewport);
        viewport->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject* obj, QEvent* ev) override {
        if (obj != m_vp) return false;
        if (ev->type() == QEvent::MouseButtonPress) {
            auto* me = static_cast<QMouseEvent*>(ev);
            if (me->button() == Qt::LeftButton) {
                m_armed = true;
                m_dragging = false;
                m_origin = me->position().toPoint();
            }
        } else if (ev->type() == QEvent::MouseMove) {
            auto* me = static_cast<QMouseEvent*>(ev);
            if (m_armed && (me->buttons() & Qt::LeftButton)) {
                QPoint cur = me->position().toPoint();
                if (!m_dragging && (cur - m_origin).manhattanLength() >= 6) {
                    m_dragging = true;
                }
                if (m_dragging) {
                    QRect r = QRect(m_origin, cur).normalized().intersected(m_vp->rect());
                    QColor acc = accentProvider ? accentProvider() : QColor("#3b82f6");
                    m_box->updateBox(r, acc);
                    if (onUpdateRect) onUpdateRect(r, (me->modifiers() & Qt::ControlModifier));
                    return true;
                }
            }
        } else if (ev->type() == QEvent::MouseButtonRelease) {
            if (m_armed) {
                bool wasDrag = m_dragging;
                m_armed = false;
                m_dragging = false;
                m_box->hide();
                if (wasDrag) return true;
            }
        }
        return false;
    }

private:
    QWidget* m_vp = nullptr;
    MarqueeSelectionOverlay* m_box = nullptr;
    bool m_armed = false;
    bool m_dragging = false;
    QPoint m_origin;
};

class FileManagerWidget : public QWidget {
public:
    std::function<void(const QString&)> onOpenMediaFile;
    std::function<void(const QString&)> onOpenCodeFile;
    std::function<void(const QString&)> onRunScriptFile;
    std::function<QVector<AppSpec>()> getOpenWithApps;
    std::function<void(const QString& appId, const QString& filePath)> onOpenWithApp;
    std::function<void(const QString& filePath)> onOpenWithCustomCommand;

    FileManagerWidget(OSWindow* win, const OSTheme& theme)
        : QWidget(win->contentWidget()), m_win(win), m_theme(theme) {
        setAttribute(Qt::WA_TranslucentBackground);
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(0);

        m_toolbar = new QFrame(this);
        auto* tb = new QHBoxLayout(m_toolbar);
        tb->setContentsMargins(8, 6, 10, 6);
        tb->setSpacing(5);

        auto toolBtn = [&](const QString& txt) {
            auto* b = new QPushButton(txt, m_toolbar);
            b->setCursor(Qt::PointingHandCursor);
            m_navButtons.push_back(b);
            return b;
        };

        auto* btnBack = toolBtn("←");
        auto* btnFwd  = toolBtn("→");
        auto* btnUp   = toolBtn("↑");
        auto* btnRef  = toolBtn("↻");

        m_pathEdit = new QLineEdit(m_toolbar);
        m_viewBtn = new QPushButton("Grid", m_toolbar);
        m_viewBtn->setCursor(Qt::PointingHandCursor);
        m_viewBtn->setToolTip("Switch between List and Grid/Box view");

        m_hiddenBtn = new QPushButton("Hidden: Off", m_toolbar);
        m_hiddenBtn->setCursor(Qt::PointingHandCursor);

        m_newDirBtn = new QPushButton("+ New Folder", m_toolbar);
        m_newDirBtn->setCursor(Qt::PointingHandCursor);

        tb->addWidget(btnBack);
        tb->addWidget(btnFwd);
        tb->addWidget(btnUp);
        tb->addWidget(btnRef);
        tb->addWidget(m_pathEdit, 1);
        tb->addWidget(m_viewBtn);
        tb->addWidget(m_hiddenBtn);
        tb->addWidget(m_newDirBtn);
        root->addWidget(m_toolbar);

        // Filter & Sort bar
        m_filterBar = new QFrame(this);
        auto* fb = new QHBoxLayout(m_filterBar);
        fb->setContentsMargins(10, 5, 10, 5);
        fb->setSpacing(6);

        m_searchEdit = new QLineEdit(m_filterBar);
        m_searchEdit->setPlaceholderText("Filter files by name...");
        m_searchEdit->setClearButtonEnabled(true);

        m_typeCombo = new QComboBox(m_filterBar);
        m_typeCombo->addItems({"All Types", "Folders", "Images", "Videos", "Code", "Scripts (.tos)"});

        m_sortCombo = new QComboBox(m_filterBar);
        m_sortCombo->addItems({"Sort: Name", "Sort: Size", "Sort: Type", "Sort: Modified"});

        m_sortOrderBtn = new QPushButton("Asc", m_filterBar);
        m_sortOrderBtn->setCursor(Qt::PointingHandCursor);
        m_sortOrderBtn->setFixedWidth(48);

        fb->addWidget(m_searchEdit, 1);
        fb->addWidget(m_typeCombo);
        fb->addWidget(m_sortCombo);
        fb->addWidget(m_sortOrderBtn);
        root->addWidget(m_filterBar);

        auto* body = new QHBoxLayout();
        body->setContentsMargins(0, 0, 0, 0);
        body->setSpacing(0);

        m_sidebar = new QFrame(this);
        m_sbLayout = new QVBoxLayout(m_sidebar);
        m_sbLayout->setContentsMargins(8, 10, 8, 10);
        m_sbLayout->setSpacing(3);

        auto* hdr = new QLabel("QUICK ACCESS", m_sidebar);
        hdr->setStyleSheet("color: #71717a; font-size: 10px; font-weight: 700; letter-spacing: 0.7px; padding: 4px 10px; background: transparent;");
        m_sbLayout->addWidget(hdr);
        m_sbLayout->addStretch();
        body->addWidget(m_sidebar);

        m_viewStack = new QStackedWidget(this);
        m_viewStack->setStyleSheet("background: transparent;");

        // Page 0: List view
        m_tree = new QTreeWidget(m_viewStack);
        m_tree->setColumnCount(4);
        m_tree->setHeaderLabels({"Name", "Type", "Size", "Modified"});
        m_tree->setRootIsDecorated(false);
        m_tree->setIndentation(0);
        m_tree->setAllColumnsShowFocus(false);
        m_tree->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
        m_tree->setDragEnabled(false);
        m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
        m_tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        m_tree->setColumnWidth(1, 90);
        m_tree->setColumnWidth(2, 95);
        m_tree->setColumnWidth(3, 145);
        m_viewStack->addWidget(m_tree);

        // Page 1: Grid / Box view
        m_grid = new QListWidget(m_viewStack);
        m_grid->setViewMode(QListView::IconMode);
        m_grid->setResizeMode(QListView::Adjust);
        m_grid->setMovement(QListView::Static);
        m_grid->setWrapping(true);
        m_grid->setWordWrap(true);
        m_grid->setUniformItemSizes(true);
        m_grid->setSpacing(10);
        m_grid->setIconSize(QSize(48, 48));
        m_grid->setGridSize(QSize(108, 102));
        m_grid->setSelectionMode(QAbstractItemView::ExtendedSelection);
        m_grid->setDragEnabled(false);
        m_grid->setContextMenuPolicy(Qt::CustomContextMenu);
        m_viewStack->addWidget(m_grid);

        body->addWidget(m_viewStack, 1);
        root->addLayout(body, 1);

        m_status = new QLabel("Ready", this);
        root->addWidget(m_status);

        // Rubber-band drag selector for both List & Grid views
        auto* treeDrag = new ViewportDragSelector(m_tree->viewport(), this);
        treeDrag->accentProvider = [this]() { return QColor(m_theme.effectiveAccent()); };
        treeDrag->onUpdateRect = [this](const QRect& r, bool additive) {
            if (!additive) m_tree->clearSelection();
            for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
                QTreeWidgetItem* it = m_tree->topLevelItem(i);
                QRect ir = m_tree->visualItemRect(it);
                ir.setLeft(0);
                ir.setRight(m_tree->viewport()->width());
                if (ir.intersects(r)) it->setSelected(true);
            }
            updateSelectionStatus();
        };

        auto* gridDrag = new ViewportDragSelector(m_grid->viewport(), this);
        gridDrag->accentProvider = [this]() { return QColor(m_theme.effectiveAccent()); };
        gridDrag->onUpdateRect = [this](const QRect& r, bool additive) {
            if (!additive) m_grid->clearSelection();
            for (int i = 0; i < m_grid->count(); ++i) {
                QListWidgetItem* it = m_grid->item(i);
                if (m_grid->visualItemRect(it).intersects(r)) it->setSelected(true);
            }
            updateSelectionStatus();
        };

        connect(btnBack, &QPushButton::clicked, this, [this]() { goBack(); });
        connect(btnFwd, &QPushButton::clicked, this, [this]() { goForward(); });
        connect(btnUp, &QPushButton::clicked, this, [this]() {
            if (m_theme.sandboxMode && QDir::cleanPath(m_currentPath) == OSPath::sandboxRoot()) return;
            QDir d(m_currentPath);
            if (d.cdUp()) loadDir(d.absolutePath());
        });
        connect(btnRef, &QPushButton::clicked, this, [this]() { loadDir(m_currentPath, false); });
        connect(m_pathEdit, &QLineEdit::returnPressed, this, [this]() {
            QString raw = m_pathEdit->text().trimmed();
            QString target = OSPath::fromVirtual(raw, m_theme.sandboxMode);
            if (m_theme.sandboxMode && !OSPath::isInsideSandbox(target)) {
                QMessageBox::warning(nullptr, "Sandbox Mode",
                    "Access outside T OS virtual root (/) is restricted while Sandbox Mode is enabled.");
                m_pathEdit->setText(displayPath(m_currentPath));
                return;
            }
            if (QFileInfo(target).isDir()) loadDir(target);
            else QMessageBox::warning(nullptr, "Not Found", "Directory does not exist:\n" + raw);
        });
        connect(m_viewBtn, &QPushButton::clicked, this, [this]() {
            m_gridMode = !m_gridMode;
            m_viewStack->setCurrentIndex(m_gridMode ? 1 : 0);
            m_viewBtn->setText(m_gridMode ? "List" : "Grid");
            populateViews();
        });
        connect(m_hiddenBtn, &QPushButton::clicked, this, [this]() {
            m_showHidden = !m_showHidden;
            m_hiddenBtn->setText(m_showHidden ? "Hidden: On" : "Hidden: Off");
            loadDir(m_currentPath, false);
        });
        connect(m_newDirBtn, &QPushButton::clicked, this, &FileManagerWidget::createFolder);

        connect(m_searchEdit, &QLineEdit::textChanged, this, [this]() { populateViews(); });
        connect(m_typeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() { populateViews(); });
        connect(m_sortCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() { populateViews(); });
        connect(m_sortOrderBtn, &QPushButton::clicked, this, [this]() {
            m_sortAsc = !m_sortAsc;
            m_sortOrderBtn->setText(m_sortAsc ? "Asc" : "Desc");
            populateViews();
        });

        connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item) {
            if (item) openPath(item->data(0, Qt::UserRole).toString());
        });
        connect(m_grid, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
            if (item) openPath(item->data(Qt::UserRole).toString());
        });
        connect(m_tree, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
            showContextMenu(pos, false);
        });
        connect(m_grid, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
            showContextMenu(pos, true);
        });
        connect(m_tree, &QTreeWidget::itemSelectionChanged, this, [this]() { updateSelectionStatus(); });
        connect(m_grid, &QListWidget::itemSelectionChanged, this, [this]() { updateSelectionStatus(); });

        auto addKey = [&](const QKeySequence& seq, auto fn) {
            auto* sc = new QShortcut(seq, this);
            sc->setContext(Qt::WidgetWithChildrenShortcut);
            connect(sc, &QShortcut::activated, this, fn);
        };
        addKey(QKeySequence::Copy,      [this]() { copySelected(false); });
        addKey(QKeySequence::Cut,       [this]() { copySelected(true); });
        addKey(QKeySequence::Paste,     [this]() { pasteHere(); });
        addKey(QKeySequence::SelectAll, [this]() {
            if (m_gridMode) m_grid->selectAll();
            else m_tree->selectAll();
        });
        addKey(QKeySequence::Delete,    [this]() { deleteSelected(); });
        addKey(QKeySequence(Qt::Key_F2), [this]() { renameSingleSelected(); });
        addKey(QKeySequence("Alt+Left"), [this]() { goBack(); });
        addKey(QKeySequence("Alt+Right"), [this]() { goForward(); });
        addKey(QKeySequence("Ctrl+F"), [this]() { m_searchEdit->setFocus(); m_searchEdit->selectAll(); });

        rebuildPlaces();
        applyTheme(theme);
        loadDir(OSPath::activeHome(theme.sandboxMode));
    }

    void applyTheme(const OSTheme& theme) {
        bool sandboxChanged = (m_theme.sandboxMode != theme.sandboxMode);
        m_theme = theme;

        if (sandboxChanged) {
            rebuildPlaces();
            if (!m_currentPath.isEmpty()) {
                if (m_theme.sandboxMode && !OSPath::isInsideSandbox(m_currentPath)) {
                    loadDir(OSPath::sandboxRoot());
                } else {
                    loadDir(m_currentPath, false);
                }
            }
        }

        m_toolbar->setFixedHeight(theme.scaled(44));
        m_filterBar->setFixedHeight(theme.scaled(36));
        m_sidebar->setFixedWidth(theme.scaled(160));

        QString border = theme.borderHex();
        QString barBg = theme.darkMode
            ? (theme.glassEnabled ? "rgba(22, 22, 26, 110)" : "#18181b")
            : (theme.glassEnabled ? "rgba(255, 255, 255, 90)" : "#fafafa");
        QString sideBg = theme.darkMode
            ? (theme.glassEnabled ? "rgba(18, 18, 22, 125)" : "#141417")
            : (theme.glassEnabled ? "rgba(244, 244, 245, 95)" : "#f4f4f5");
        QString treeBg = theme.darkMode
            ? (theme.glassEnabled ? "rgba(18, 18, 22, 55)" : "#18181b")
            : (theme.glassEnabled ? "rgba(255, 255, 255, 45)" : "#ffffff");
        QString hdrBg = theme.darkMode
            ? (theme.glassEnabled ? "rgba(32, 32, 38, 130)" : "#1f1f23")
            : (theme.glassEnabled ? "rgba(244, 244, 245, 115)" : "#f8fafc");
        QString inputBg = theme.surfaceElevated();

        QColor acc(theme.effectiveAccent());
        QString selBg = (theme.darkMode && acc.lightness() > 190)
            ? "rgba(255, 255, 255, 30)"
            : QString("rgba(%1, %2, %3, %4)").arg(acc.red()).arg(acc.green()).arg(acc.blue()).arg(theme.darkMode ? 65 : 42);

        m_toolbar->setStyleSheet(QString("background-color: %1; border-bottom: 1px solid %2;").arg(barBg, border));
        m_filterBar->setStyleSheet(QString("background-color: %1; border-bottom: 1px solid %2;").arg(sideBg, border));

        int navSz = theme.scaled(28);
        for (auto* b : m_navButtons) {
            b->setFixedSize(navSz, navSz);
            b->setStyleSheet(QString(
                "QPushButton { background: transparent; color: %1; border: none; border-radius: 7px; "
                "padding: 0px; font-size: %2px; font-weight: 600; }"
                "QPushButton:hover { background: %3; color: %4; }")
                .arg(theme.textSecondary())
                .arg(theme.scaledFont(13))
                .arg(theme.hoverOverlay(), theme.textPrimary()));
        }

        QString editCss = QString(
            "QLineEdit { background: %1; color: %2; border: 1px solid %3; "
            "border-radius: 7px; padding: 4px 10px; font-size: %4px; }"
            "QLineEdit:focus { border: 1px solid %5; }")
            .arg(inputBg, theme.textPrimary(), border)
            .arg(theme.scaledFont(12))
            .arg(theme.effectiveAccent());
        m_pathEdit->setStyleSheet(editCss);
        m_searchEdit->setStyleSheet(editCss);

        QString secBtnCss = QString(
            "QPushButton { background: %1; color: %2; border: 1px solid %3; "
            "border-radius: 7px; padding: 5px 10px; font-size: %4px; }"
            "QPushButton:hover { background: %5; border-color: %6; }")
            .arg(inputBg, theme.textPrimary(), border)
            .arg(theme.scaledFont(11))
            .arg(theme.hoverOverlay(), theme.effectiveAccent());
        m_viewBtn->setStyleSheet(secBtnCss);
        m_hiddenBtn->setStyleSheet(secBtnCss);
        m_sortOrderBtn->setStyleSheet(secBtnCss);

        QString comboCss = QString(
            "QComboBox { background: %1; color: %2; border: 1px solid %3; border-radius: 7px; padding: 4px 9px; font-size: %4px; }"
            "QComboBox QAbstractItemView { background: %5; color: %2; selection-background-color: %6; selection-color: %7; border: 1px solid %3; }")
            .arg(inputBg, theme.textPrimary(), border).arg(theme.scaledFont(11))
            .arg(theme.darkMode ? "#18181b" : "#ffffff", theme.effectiveAccent(), theme.accentButtonText());
        m_typeCombo->setStyleSheet(comboCss);
        m_sortCombo->setStyleSheet(comboCss);

        m_newDirBtn->setStyleSheet(QString(
            "QPushButton { background: %1; color: %2; border: none; "
            "border-radius: 7px; padding: 5px 12px; font-weight: 600; font-size: %3px; }"
            "QPushButton:hover { background: %4; }")
            .arg(theme.effectiveAccent(), theme.accentButtonText())
            .arg(theme.scaledFont(11))
            .arg(theme.accentHoverHex()));

        m_sidebar->setStyleSheet(QString("background-color: %1; border-right: 1px solid %2;").arg(sideBg, border));
        for (auto* b : m_placeButtons) {
            b->setStyleSheet(QString(
                "QPushButton { background: transparent; color: %1; text-align: left; "
                "border: none; border-radius: 6px; padding: 7px 10px; font-size: %2px; font-weight: 500; }"
                "QPushButton:hover { background: %3; }")
                .arg(theme.textPrimary())
                .arg(theme.scaledFont(12))
                .arg(theme.hoverOverlay()));
        }

        m_tree->viewport()->setAutoFillBackground(false);
        m_tree->setStyleSheet(QString(
            "QTreeWidget { background-color: %1; color: %2; border: none; outline: 0; font-size: %3px; }"
            "QTreeWidget::item { padding: 6px 8px; border: none; }"
            "QTreeWidget::item:hover { background-color: %4; }"
            "QTreeWidget::item:selected, QTreeWidget::item:selected:active, QTreeWidget::item:selected:!active { "
            "background-color: %5; color: %2; border: none; outline: none; }"
            "QTreeWidget::item:focus { outline: none; border: none; }"
            "QHeaderView::section { background-color: %6; color: %7; border: none; "
            "border-bottom: 1px solid %8; padding: 6px 8px; font-weight: 600; font-size: %9px; }"
            "QScrollBar:vertical { width: 6px; background: transparent; }"
            "QScrollBar::handle:vertical { background: %8; border-radius: 3px; min-height: 24px; }"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }")
            .arg(treeBg, theme.textPrimary())
            .arg(theme.scaledFont(theme.fontSize - 1))
            .arg(theme.hoverOverlay(), selBg, hdrBg, theme.textSecondary(), border)
            .arg(theme.scaledFont(11)));

        m_grid->viewport()->setAutoFillBackground(false);
        m_grid->setStyleSheet(QString(
            "QListWidget { background-color: %1; color: %2; border: none; outline: 0; padding: 8px; font-size: %3px; }"
            "QListWidget::item { background: %4; border: 1px solid %5; border-radius: 9px; padding: 6px; color: %2; }"
            "QListWidget::item:hover { background: %6; border-color: %7; }"
            "QListWidget::item:selected, QListWidget::item:selected:active, QListWidget::item:selected:!active { "
            "background: %8; border: 1.5px solid %7; color: %2; }"
            "QScrollBar:vertical { width: 6px; background: transparent; }"
            "QScrollBar::handle:vertical { background: %5; border-radius: 3px; min-height: 24px; }"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }")
            .arg(treeBg, theme.textPrimary())
            .arg(theme.scaledFont(11))
            .arg(theme.darkMode ? "rgba(28,28,34,120)" : "rgba(255,255,255,140)")
            .arg(border, theme.hoverOverlay(), theme.effectiveAccent(), selBg));

        m_status->setStyleSheet(QString(
            "background-color: %1; color: %2; border-top: 1px solid %3; font-size: %4px; padding: 4px 12px;")
            .arg(sideBg, theme.textSecondary(), border).arg(theme.scaledFont(11)));

        if (!m_rawEntries.isEmpty() && m_gridMode) populateViews();
    }

private:
    OSWindow* m_win = nullptr;
    OSTheme m_theme;
    QFrame* m_toolbar = nullptr;
    QFrame* m_filterBar = nullptr;
    QFrame* m_sidebar = nullptr;
    QVBoxLayout* m_sbLayout = nullptr;
    QLineEdit* m_pathEdit = nullptr;
    QLineEdit* m_searchEdit = nullptr;
    QComboBox* m_typeCombo = nullptr;
    QComboBox* m_sortCombo = nullptr;
    QPushButton* m_sortOrderBtn = nullptr;
    QPushButton* m_viewBtn = nullptr;
    QPushButton* m_hiddenBtn = nullptr;
    QPushButton* m_newDirBtn = nullptr;
    QVector<QPushButton*> m_navButtons;
    QVector<QPushButton*> m_placeButtons;
    QStackedWidget* m_viewStack = nullptr;
    QTreeWidget* m_tree = nullptr;
    QListWidget* m_grid = nullptr;
    QLabel* m_status = nullptr;

    QString m_currentPath;
    QFileInfoList m_rawEntries;
    QVector<QString> m_history;
    int m_histIdx = -1;
    bool m_showHidden = false;
    bool m_gridMode = false;
    bool m_sortAsc = true;

    QString displayPath(const QString& realPath) const {
        return m_theme.sandboxMode ? OSPath::toTosSpacePath(realPath) : realPath;
    }

    void goBack() {
        int idx = m_histIdx;
        while (idx > 0) {
            --idx;
            if (!m_theme.sandboxMode || OSPath::isInsideSandbox(m_history[idx])) {
                m_histIdx = idx;
                loadDir(m_history[m_histIdx], false);
                return;
            }
        }
    }

    void goForward() {
        int idx = m_histIdx;
        while (idx + 1 < m_history.size()) {
            ++idx;
            if (!m_theme.sandboxMode || OSPath::isInsideSandbox(m_history[idx])) {
                m_histIdx = idx;
                loadDir(m_history[m_histIdx], false);
                return;
            }
        }
    }

    void rebuildPlaces() {
        for (auto* b : m_placeButtons) {
            m_sbLayout->removeWidget(b);
            b->deleteLater();
        }
        m_placeButtons.clear();

        QString home = OSPath::activeHome(m_theme.sandboxMode);
        QList<QPair<QString, QString>> places;
        if (m_theme.sandboxMode) {
            places = {
                {"Root (/)",      home},
                {"Desktop",       home + "/Desktop"},
                {"Documents",     home + "/Documents"},
                {"Downloads",     home + "/Downloads"},
                {"Apps (/Apps)",  home + "/Apps"},
                {"System (/etc)", home + "/etc"},
                {"Bin (/bin)",    home + "/bin"}
            };
        } else {
            places = {
                {"Home",      home},
                {"Desktop",   home + "/Desktop"},
                {"Documents", home + "/Documents"},
                {"Downloads", home + "/Downloads"},
                {"Pictures",  home + "/Pictures"},
                {"Videos",    home + "/Videos"},
                {"Root (/)",  "/"}
            };
        }

        int insertPos = qMax(1, m_sbLayout->count() - 1);
        for (const auto& p : places) {
            if (QFileInfo::exists(p.second)) {
                auto* b = new QPushButton(p.first, m_sidebar);
                b->setCursor(Qt::PointingHandCursor);
                m_placeButtons.push_back(b);
                connect(b, &QPushButton::clicked, this, [this, path = p.second]() { loadDir(path); });
                m_sbLayout->insertWidget(insertPos++, b);
            }
        }
    }

    static QString formatSize(qint64 bytes) {
        const char* units[] = {"B", "KB", "MB", "GB", "TB"};
        double val = static_cast<double>(bytes);
        int idx = 0;
        while (val >= 1024.0 && idx < 4) {
            val /= 1024.0;
            idx++;
        }
        return idx == 0 ? QString::number(bytes) + " B"
                        : QString::number(val, 'f', 1) + " " + units[idx];
    }

    bool matchesTypeFilter(const QFileInfo& info) const {
        int idx = m_typeCombo ? m_typeCombo->currentIndex() : 0;
        if (idx <= 0) return true;
        if (idx == 1) return info.isDir();
        if (info.isDir()) return false;
        QString ext = info.suffix().toLower();
        if (idx == 2) return MediaViewerWidget::isImageExtension(ext);
        if (idx == 3) return MediaViewerWidget::isVideoExtension(ext);
        if (idx == 4) return CodeEditorWidget::isCodeExtension(ext);
        if (idx == 5) return ext == "tos" || ext == "tapp";
        return true;
    }

    void loadDir(const QString& path, bool pushHistory = true) {
        QString targetPath = path;
        if (m_theme.sandboxMode && !OSPath::isInsideSandbox(targetPath)) {
            targetPath = OSPath::sandboxRoot();
        }

        QDir dir(targetPath);
        if (!dir.exists() || !dir.isReadable()) {
            QMessageBox::critical(nullptr, "Access Denied",
                "Cannot open:\n" + displayPath(targetPath));
            return;
        }

        m_currentPath = dir.absolutePath();
        QString shownPath = displayPath(m_currentPath);
        m_pathEdit->setText(shownPath);

        QString titleName = (shownPath == "/") ? "/" : (dir.dirName().isEmpty() ? "/" : dir.dirName());
        m_win->setWindowTitleText("File Manager — " + titleName);

        if (pushHistory) {
            m_history.resize(m_histIdx + 1);
            m_history.push_back(m_currentPath);
            m_histIdx = m_history.size() - 1;
        }

        QDir::Filters filters = QDir::AllEntries | QDir::NoDotAndDotDot;
        if (m_showHidden) filters |= QDir::Hidden;

        m_rawEntries = dir.entryInfoList(filters, QDir::NoSort);
        populateViews();
    }

    void populateViews() {
        QString needle = m_searchEdit ? m_searchEdit->text().trimmed().toLower() : QString();
        QFileInfoList filtered;
        filtered.reserve(m_rawEntries.size());
        for (const QFileInfo& info : m_rawEntries) {
            if (!needle.isEmpty() && !info.fileName().toLower().contains(needle)) continue;
            if (!matchesTypeFilter(info)) continue;
            filtered.push_back(info);
        }

        int sortMode = m_sortCombo ? m_sortCombo->currentIndex() : 0;
        bool asc = m_sortAsc;
        std::sort(filtered.begin(), filtered.end(), [sortMode, asc](const QFileInfo& a, const QFileInfo& b) {
            if (a.isDir() != b.isDir()) return a.isDir();
            int cmp = 0;
            if (sortMode == 1) {
                cmp = (a.size() < b.size()) ? -1 : ((a.size() > b.size()) ? 1 : 0);
            } else if (sortMode == 2) {
                cmp = a.suffix().compare(b.suffix(), Qt::CaseInsensitive);
            } else if (sortMode == 3) {
                qint64 ta = a.lastModified().toMSecsSinceEpoch();
                qint64 tb = b.lastModified().toMSecsSinceEpoch();
                cmp = (ta < tb) ? -1 : ((ta > tb) ? 1 : 0);
            }
            if (cmp == 0) cmp = a.fileName().compare(b.fileName(), Qt::CaseInsensitive);
            return asc ? (cmp < 0) : (cmp > 0);
        });

        m_tree->clear();
        m_grid->clear();

        QColor acc(m_theme.effectiveAccent());
        for (const QFileInfo& info : filtered) {
            bool isDir = info.isDir();
            QString ext = info.suffix().toLower();
            QString tag = "FILE  ";
            if (isDir) tag = "DIR   ";
            else if (MediaViewerWidget::isImageExtension(ext)) tag = "IMG   ";
            else if (MediaViewerWidget::isVideoExtension(ext)) tag = "VID   ";
            else if (ext == "tos")                             tag = "TOS   ";
            else if (CodeEditorWidget::isCodeExtension(ext))   tag = "CODE  ";

            if (!m_gridMode) {
                auto* item = new QTreeWidgetItem(m_tree);
                item->setText(0, tag + info.fileName());
                item->setText(1, isDir ? "Folder" : (info.suffix().isEmpty() ? "File" : info.suffix().toUpper()));
                item->setText(2, isDir ? "--" : formatSize(info.size()));
                item->setText(3, info.lastModified().toString("yyyy-MM-dd hh:mm"));
                item->setData(0, Qt::UserRole, info.absoluteFilePath());
                if (isDir) {
                    QFont f = item->font(0);
                    f.setBold(true);
                    item->setFont(0, f);
                }
            } else {
                QString kind = isDir ? "file_folder" : "file_doc";
                QString badge = isDir ? "" : info.suffix().toUpper();
                QPixmap pm = OSIcons::pixmap(kind, 46, m_theme.darkMode, acc, badge);
                auto* git = new QListWidgetItem(QIcon(pm), info.fileName(), m_grid);
                git->setData(Qt::UserRole, info.absoluteFilePath());
                git->setToolTip(info.fileName() + (isDir ? " (Folder)" : (" · " + formatSize(info.size()))));
                git->setTextAlignment(Qt::AlignHCenter | Qt::AlignTop);
                git->setSizeHint(QSize(102, 94));
            }
        }

        updateSelectionStatus();
    }

    void openPath(const QString& target) {
        QFileInfo info(target);
        if (info.isDir()) {
            loadDir(info.absoluteFilePath());
            return;
        }
        QString ext = info.suffix().toLower();
        if ((MediaViewerWidget::isImageExtension(ext) || MediaViewerWidget::isVideoExtension(ext)) && onOpenMediaFile) {
            onOpenMediaFile(info.absoluteFilePath());
            return;
        }
        if (ext == "tos" && onRunScriptFile) {
            onRunScriptFile(info.absoluteFilePath());
            return;
        }
        if (CodeEditorWidget::isCodeExtension(ext) && onOpenCodeFile) {
            onOpenCodeFile(info.absoluteFilePath());
            return;
        }
        QDesktopServices::openUrl(QUrl::fromLocalFile(info.absoluteFilePath()));
    }

    void createFolder() {
        if (m_theme.sandboxMode && !OSPath::isInsideSandbox(m_currentPath)) {
            QMessageBox::warning(nullptr, "Sandbox Mode",
                "Cannot create folders outside T OS root (/) while Sandbox Mode is enabled.");
            return;
        }

        bool ok = false;
        QString name = QInputDialog::getText(nullptr, "New Folder", "Folder name:", QLineEdit::Normal, "", &ok);
        name = name.trimmed();
        if (!ok || name.isEmpty()) return;

        if (name.contains('/') || name == "." || name == "..") {
            QMessageBox::warning(nullptr, "Invalid Name", "Folder name cannot contain '/' or relative paths.");
            return;
        }

        QDir dir(m_currentPath);
        if (dir.mkdir(name)) loadDir(m_currentPath, false);
        else QMessageBox::critical(nullptr, "Error", "Failed to create folder.");
    }

    void createFile(const QString& defaultExt, const QString& defaultName, const QString& templateText = "") {
        if (m_theme.sandboxMode && !OSPath::isInsideSandbox(m_currentPath)) {
            QMessageBox::warning(nullptr, "Sandbox Mode",
                "Cannot create files outside T OS root (/) while Sandbox Mode is enabled.");
            return;
        }

        bool ok = false;
        QString name = QInputDialog::getText(nullptr, "New File", "File name:", QLineEdit::Normal, defaultName, &ok);
        name = name.trimmed();
        if (!ok || name.isEmpty()) return;

        if (name.contains('/') || name == "." || name == "..") {
            QMessageBox::warning(nullptr, "Invalid Name", "File name cannot contain '/' or relative paths.");
            return;
        }

        if (!defaultExt.isEmpty() && !name.contains('.')) {
            name += "." + defaultExt;
        }

        QString fullPath = QDir(m_currentPath).filePath(name);
        if (m_theme.sandboxMode && !OSPath::isInsideSandbox(fullPath)) {
            QMessageBox::warning(nullptr, "Sandbox Mode", "Cannot create files outside T OS root (/).");
            return;
        }
        if (QFileInfo::exists(fullPath)) {
            QMessageBox::warning(nullptr, "File Exists", "'" + name + "' already exists.");
            return;
        }

        QFile f(fullPath);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QMessageBox::critical(nullptr, "Error", "Failed to create file.");
            return;
        }
        if (!templateText.isEmpty()) f.write(templateText.toUtf8());
        f.close();

        loadDir(m_currentPath, false);
    }

    QString contextMenuStyle() const {
        return QString(
            "QMenu { background: %1; color: %2; border: 1px solid %3; border-radius: 8px; padding: 5px; }"
            "QMenu::item { padding: 6px 14px; border-radius: 5px; }"
            "QMenu::item:selected { background: %4; color: %5; }"
            "QMenu::separator { height: 1px; background: %3; margin: 4px 6px; }")
            .arg(m_theme.darkMode ? "#18181b" : "#ffffff",
                 m_theme.textPrimary(),
                 m_theme.borderHex(),
                 m_theme.effectiveAccent(),
                 m_theme.accentButtonText());
    }

    QStringList selectedPaths() const {
        QStringList paths;
        if (m_gridMode) {
            for (QListWidgetItem* it : m_grid->selectedItems()) {
                QString p = it->data(Qt::UserRole).toString();
                if (!p.isEmpty()) paths.push_back(p);
            }
            if (paths.isEmpty() && m_grid->currentItem()) {
                QString p = m_grid->currentItem()->data(Qt::UserRole).toString();
                if (!p.isEmpty()) paths.push_back(p);
            }
        } else {
            for (QTreeWidgetItem* it : m_tree->selectedItems()) {
                QString p = it->data(0, Qt::UserRole).toString();
                if (!p.isEmpty()) paths.push_back(p);
            }
            if (paths.isEmpty() && m_tree->currentItem()) {
                QString p = m_tree->currentItem()->data(0, Qt::UserRole).toString();
                if (!p.isEmpty()) paths.push_back(p);
            }
        }
        return paths;
    }

    void updateSelectionStatus() {
        int total = m_gridMode ? m_grid->count() : m_tree->topLevelItemCount();
        int sel = m_gridMode ? m_grid->selectedItems().size() : m_tree->selectedItems().size();
        QString shown = displayPath(m_currentPath);
        QString modeTag = m_theme.sandboxMode ? "   |   Sandbox" : "";
        if (sel > 1) {
            m_status->setText(QString("%1 items (%2 selected)   |   %3%4").arg(total).arg(sel).arg(shown, modeTag));
        } else {
            m_status->setText(QString("%1 items   |   %2%3").arg(total).arg(shown, modeTag));
        }
    }

    void copySelected(bool cut) {
        QStringList paths = selectedPaths();
        if (paths.isEmpty()) return;
        if (cut && m_theme.sandboxMode) {
            for (const QString& target : paths) {
                if (!OSPath::isInsideSandbox(target)) {
                    QMessageBox::warning(nullptr, "Sandbox Mode", "Cannot cut items outside T OS root (/).");
                    return;
                }
            }
        }
        OSClipboard::copyPaths(paths, cut);
        if (paths.size() == 1) {
            m_status->setText((cut ? "Cut: " : "Copied: ") + QFileInfo(paths.first()).fileName());
        } else {
            m_status->setText(QString("%1 %2 items").arg(cut ? "Cut" : "Copied").arg(paths.size()));
        }
    }

    void renamePath(const QString& target) {
        QFileInfo info(target);
        if (!info.exists()) return;
        if (m_theme.sandboxMode && !OSPath::isInsideSandbox(target)) {
            QMessageBox::warning(nullptr, "Sandbox Mode", "Cannot rename items outside T OS root (/).");
            return;
        }
        bool ok = false;
        QString newName = QInputDialog::getText(nullptr, "Rename", "New name:", QLineEdit::Normal, info.fileName(), &ok);
        newName = newName.trimmed();
        if (!ok || newName.isEmpty() || newName == info.fileName()) return;
        if (newName.contains('/') || newName == "." || newName == "..") {
            QMessageBox::warning(nullptr, "Invalid Name", "Name cannot contain '/' or relative paths.");
            return;
        }
        QString dest = info.absolutePath() + "/" + newName;
        if (m_theme.sandboxMode && !OSPath::isInsideSandbox(dest)) {
            QMessageBox::warning(nullptr, "Sandbox Mode", "Cannot move items outside T OS root (/).");
            return;
        }
        if (QFile::rename(target, dest)) loadDir(m_currentPath, false);
        else QMessageBox::critical(nullptr, "Error", "Rename failed.");
    }

    void renameSingleSelected() {
        QStringList paths = selectedPaths();
        if (paths.size() == 1) renamePath(paths.first());
    }

    void deleteSelected() {
        QStringList paths = selectedPaths();
        if (paths.isEmpty()) return;
        if (m_theme.sandboxMode) {
            for (const QString& target : paths) {
                if (!OSPath::isInsideSandbox(target)) {
                    QMessageBox::warning(nullptr, "Sandbox Mode", "Cannot delete items outside T OS root (/).");
                    return;
                }
            }
        }
        QString prompt = (paths.size() == 1)
            ? ("Permanently delete '" + QFileInfo(paths.first()).fileName() + "'?")
            : QString("Permanently delete %1 selected items?").arg(paths.size());
        if (QMessageBox::question(nullptr, "Confirm Delete", prompt) != QMessageBox::Yes) return;

        int deleted = 0;
        for (const QString& target : paths) {
            QFileInfo info(target);
            bool ok = info.isDir() ? QDir(target).removeRecursively() : QFile::remove(target);
            if (ok) ++deleted;
        }
        if (deleted > 0) loadDir(m_currentPath, false);
        else QMessageBox::critical(nullptr, "Error", "Delete failed.");
    }

    void pasteHere() {
        QString err;
        int n = OSClipboard::pasteInto(m_currentPath, m_theme.sandboxMode, &err);
        if (!err.isEmpty()) QMessageBox::warning(nullptr, "Paste", err);
        if (n > 0) loadDir(m_currentPath, false);
    }

    void showContextMenu(const QPoint& pos, bool fromGrid) {
        QWidget* vp = fromGrid ? m_grid->viewport() : m_tree->viewport();
        QString target;
        bool partOfMulti = false;
        int selCount = 0;

        if (fromGrid) {
            if (auto* it = m_grid->itemAt(pos)) {
                target = it->data(Qt::UserRole).toString();
                selCount = m_grid->selectedItems().size();
                partOfMulti = (selCount > 1 && it->isSelected());
            }
        } else {
            if (auto* it = m_tree->itemAt(pos)) {
                target = it->data(0, Qt::UserRole).toString();
                selCount = m_tree->selectedItems().size();
                partOfMulti = (selCount > 1 && it->isSelected());
            }
        }

        if (target.isEmpty()) {
            QMenu menu(this);
            menu.setStyleSheet(contextMenuStyle());

            QMenu* newMenu = menu.addMenu("New File");
            newMenu->setStyleSheet(contextMenuStyle());
            QAction* actTos = newMenu->addAction("T OS Script (.tos)");
            QAction* actTxt = newMenu->addAction("Text File (.txt)");
            QAction* actPy  = newMenu->addAction("Python Script (.py)");
            QAction* actCpp = newMenu->addAction("C++ Source (.cpp)");
            newMenu->addSeparator();
            QAction* actCustom = newMenu->addAction("Custom File...");

            QAction* actFolder = menu.addAction("New Folder");
            menu.addSeparator();
            QAction* actPaste = menu.addAction("Paste");
            actPaste->setEnabled(OSClipboard::hasFiles());
            menu.addSeparator();
            QAction* actRefresh = menu.addAction("Refresh");

            QAction* chosen = menu.exec(vp->mapToGlobal(pos));
            if (chosen == actTos) createFile("tos", "app.tos", "say Hello from T OS Lang!\n");
            else if (chosen == actTxt) createFile("txt", "notes.txt");
            else if (chosen == actPy) createFile("py", "script.py", "print(\"Hello from T OS!\")\n");
            else if (chosen == actCpp) createFile("cpp", "main.cpp",
                "#include <iostream>\n\nint main() {\n    std::cout << \"Hello from T OS!\" << std::endl;\n    return 0;\n}\n");
            else if (chosen == actCustom) createFile("", "untitled.txt");
            else if (chosen == actFolder) createFolder();
            else if (chosen == actPaste) pasteHere();
            else if (chosen == actRefresh) loadDir(m_currentPath, false);
            return;
        }

        if (partOfMulti) {
            QMenu menu(this);
            menu.setStyleSheet(contextMenuStyle());
            QAction* actCopy = menu.addAction(QString("Copy (%1 items)").arg(selCount));
            QAction* actCut  = menu.addAction(QString("Cut (%1 items)").arg(selCount));
            QAction* actPaste = menu.addAction("Paste");
            actPaste->setEnabled(OSClipboard::hasFiles());
            menu.addSeparator();
            QAction* actDel  = menu.addAction(QString("Delete (%1 items)").arg(selCount));

            QAction* chosen = menu.exec(vp->mapToGlobal(pos));
            if (chosen == actCopy) copySelected(false);
            else if (chosen == actCut) copySelected(true);
            else if (chosen == actPaste) pasteHere();
            else if (chosen == actDel) deleteSelected();
            return;
        }

        QFileInfo info(target);
        bool lockedBySandbox = m_theme.sandboxMode && !OSPath::isInsideSandbox(target);

        QMenu menu(this);
        menu.setStyleSheet(contextMenuStyle());

        QAction* actRun  = (!info.isDir() && info.suffix().toLower() == "tos" && onRunScriptFile) ? menu.addAction("Run Script") : nullptr;
        QAction* actOpen = menu.addAction("Open");

        QHash<QAction*, QString> openWithMap;
        QAction* actOpenWithCustom = nullptr;
        if (!info.isDir() && onOpenWithApp) {
            QMenu* owMenu = menu.addMenu("Open With");
            owMenu->setStyleSheet(contextMenuStyle());

            QString ext = info.suffix().toLower();
            QVector<AppSpec> candidates;
            if (getOpenWithApps) candidates = getOpenWithApps();

            auto addCandidate = [&](const QString& label, const QString& id) {
                QAction* a = owMenu->addAction(label);
                openWithMap.insert(a, id);
            };
            addCandidate("Media Studio", "media_viewer");
            addCandidate("Code Editor", "code_editor");
            if (ext == "appimage" || ext == "deb" || ext == "tapp" || ext == "so") {
                addCandidate("Installer", "installer");
            }

            bool addedExternalSep = false;
            for (const AppSpec& app : candidates) {
                if (app.id == "media_viewer" || app.id == "code_editor" || app.id == "installer") continue;
                if (!app.id.startsWith("linux:") && !app.id.startsWith("termux:")) continue;
                if (!addedExternalSep) {
                    owMenu->addSeparator();
                    addedExternalSep = true;
                }
                addCandidate(app.name, app.id);
            }

            if (onOpenWithCustomCommand) {
                owMenu->addSeparator();
                actOpenWithCustom = owMenu->addAction("Custom Command...");
            }
        }

        QAction* actEdit = (!info.isDir() && onOpenCodeFile) ? menu.addAction("Edit in Code Editor") : nullptr;
        menu.addSeparator();
        QAction* actCopy = menu.addAction("Copy");
        QAction* actCut = menu.addAction("Cut");
        QAction* actPaste = menu.addAction("Paste");
        actCut->setEnabled(!lockedBySandbox);
        actPaste->setEnabled(OSClipboard::hasFiles());
        menu.addSeparator();
        QAction* actRename = menu.addAction("Rename");
        QAction* actDelete = menu.addAction("Delete");
        actRename->setEnabled(!lockedBySandbox);
        actDelete->setEnabled(!lockedBySandbox);

        QAction* chosen = menu.exec(vp->mapToGlobal(pos));
        if (!chosen) return;
        if (actRun && chosen == actRun) onRunScriptFile(target);
        else if (chosen == actOpen) openPath(target);
        else if (openWithMap.contains(chosen) && onOpenWithApp) onOpenWithApp(openWithMap.value(chosen), target);
        else if (actOpenWithCustom && chosen == actOpenWithCustom && onOpenWithCustomCommand) onOpenWithCustomCommand(target);
        else if (actEdit && chosen == actEdit) onOpenCodeFile(target);
        else if (chosen == actCopy) { OSClipboard::copyPath(target, false); m_status->setText("Copied: " + info.fileName()); }
        else if (chosen == actCut) { OSClipboard::copyPath(target, true); m_status->setText("Cut: " + info.fileName()); }
        else if (chosen == actPaste) pasteHere();
        else if (chosen == actRename) renamePath(target);
        else if (chosen == actDelete) {
            auto ans = QMessageBox::question(nullptr, "Confirm Delete", "Permanently delete '" + info.fileName() + "'?");
            if (ans == QMessageBox::Yes) {
                bool ok = info.isDir() ? QDir(target).removeRecursively() : QFile::remove(target);
                if (ok) loadDir(m_currentPath, false);
                else QMessageBox::critical(nullptr, "Error", "Delete failed.");
            }
        }
    }
};
