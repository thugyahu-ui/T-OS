#pragma once

#include "BootScreen.hpp"
#include "Browser.hpp"
#include "Cleaner.hpp"
#include "CodeEditor.hpp"
#include "FileManager.hpp"
#include "Installer.hpp"
#include "MediaViewer.hpp"
#include "OSWindow.hpp"
#if __has_include("screen_recorder/ScreenRecorder.hpp")
#include "screen_recorder/ScreenRecorder.hpp"
#elif __has_include("../apps/screen_recorder/ScreenRecorder.hpp")
#include "../apps/screen_recorder/ScreenRecorder.hpp"
#else
#include "ScreenRecorder.hpp"
#endif
#include "Settings.hpp"
#include "TaskManager.hpp"
#include "TLang.hpp"
#include "Terminal.hpp"
#include "Theme.hpp"
#include "os_core.h"
#include "plugin_core.h"
#include "tos_container.h"
#include "tos_uapi.h"
#include <QApplication>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFileSystemWatcher>
#include <QGraphicsBlurEffect>
#include <QGraphicsPixmapItem>
#include <QGraphicsScene>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHash>
#include <QImage>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLinearGradient>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QMetaObject>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QPixmapCache>
#include <QPointer>
#include <QPolygon>
#include <QProcess>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QRadialGradient>
#include <QResizeEvent>
#include <QScreen>
#include <QScrollArea>
#include <QSet>
#include <QCheckBox>
#include <QDialog>
#include <QPlainTextEdit>
#include <QSlider>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <QVector>
#include <algorithm>
#include <thread>
#include "X11AppContainer.hpp"

class DesktopCanvas : public QWidget {
public:
    std::function<void(bool)> onLeftClick;
    std::function<void(const QRect&, bool)> onDragSelect;
    std::function<void()> onDragSelectEnd;
    std::function<void(QPoint)> onRightClick;
    std::function<void()> onResized;

    explicit DesktopCanvas(QWidget* parent = nullptr) : QWidget(parent) {
        m_clock.start();
        m_lastTickNs = m_clock.nsecsElapsed();

        m_pacingTimer = new QTimer(this);
        m_pacingTimer->setTimerType(Qt::PreciseTimer);
        m_pacingTimer->setInterval(8);
        connect(m_pacingTimer, &QTimer::timeout, this, &DesktopCanvas::sampleFrameTick);
        m_pacingTimer->start();
    }

    void setTargetIntervalMs(int ms) {
        if (m_pacingTimer) m_pacingTimer->setInterval(qBound(4, ms, 250));
    }

    double measuredFps() const { return m_fps; }
    double measuredFrameMs() const { return m_frameMs; }

    void sampleFrameTick() {
        qint64 now = m_clock.nsecsElapsed();
        qint64 deltaNs = now - m_lastTickNs;
        m_lastTickNs = now;

        if (deltaNs > 0) {
            double ms = deltaNs / 1e6;
            m_frameMs = m_frameMs * 0.75 + ms * 0.25;
        }

        m_frameStamps.push_back(now);
        const qint64 windowNs = 500000000LL;
        while (!m_frameStamps.isEmpty() && (now - m_frameStamps.first()) > windowNs) {
            m_frameStamps.removeFirst();
        }
        if (m_frameStamps.size() >= 2) {
            double spanSec = double(m_frameStamps.last() - m_frameStamps.first()) / 1e9;
            if (spanSec > 0.05) {
                m_fps = double(m_frameStamps.size() - 1) / spanSec;
            }
        }
    }

protected:
    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() == Qt::LeftButton) {
            bool ctrl = (e->modifiers() & Qt::ControlModifier);
            m_selecting = true;
            m_selOrigin = e->position().toPoint();
            if (onLeftClick) onLeftClick(ctrl);
            e->accept();
            return;
        }
        QWidget::mousePressEvent(e);
    }

    void mouseMoveEvent(QMouseEvent* e) override {
        if (m_selecting && (e->buttons() & Qt::LeftButton)) {
            QRect r = QRect(m_selOrigin, e->position().toPoint()).normalized();
            if (r.width() >= 4 || r.height() >= 4) {
                if (onDragSelect) onDragSelect(r, (e->modifiers() & Qt::ControlModifier));
            }
            e->accept();
            return;
        }
        QWidget::mouseMoveEvent(e);
    }

    void mouseReleaseEvent(QMouseEvent* e) override {
        if (m_selecting && e->button() == Qt::LeftButton) {
            m_selecting = false;
            if (onDragSelectEnd) onDragSelectEnd();
            e->accept();
            return;
        }
        QWidget::mouseReleaseEvent(e);
    }

    void contextMenuEvent(QContextMenuEvent* e) override {
        if (onRightClick) {
            onRightClick(e->globalPos());
            e->accept();
            return;
        }
        QWidget::contextMenuEvent(e);
    }

    void resizeEvent(QResizeEvent* e) override {
        QWidget::resizeEvent(e);
        if (onResized) onResized();
    }

private:
    QElapsedTimer m_clock;
    QTimer* m_pacingTimer = nullptr;
    QVector<qint64> m_frameStamps;
    qint64 m_lastTickNs = 0;
    double m_fps = 0.0;
    double m_frameMs = 8.3;
    bool m_selecting = false;
    QPoint m_selOrigin;
};

class SelectionBoxOverlay : public QWidget {
public:
    explicit SelectionBoxOverlay(QWidget* parent = nullptr) : QWidget(parent) {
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
        QColor fill(m_accent.red(), m_accent.green(), m_accent.blue(), 42);
        QColor border(m_accent.red(), m_accent.green(), m_accent.blue(), 210);
        p.fillRect(rect(), fill);
        p.setPen(QPen(border, 1.3));
        p.drawRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5));
    }

private:
    QColor m_accent = QColor("#3b82f6");
};

class RegionSnipOverlay : public QWidget {
public:
    std::function<void(const QPixmap&, const QRect&)> onCaptured;
    std::function<void()> onCancelled;

    explicit RegionSnipOverlay(QWidget* parent = nullptr) : QWidget(parent) {
        setFocusPolicy(Qt::StrongFocus);
        setMouseTracking(true);
        setCursor(Qt::CrossCursor);
        hide();
    }

    void begin(const QPixmap& frozenFrame, const QRect& bounds, const QColor& accent) {
        m_frozen = frozenFrame;
        m_accent = accent;
        m_dragging = false;
        m_selRect = QRect();
        setGeometry(bounds);
        show();
        raise();
        setFocus();
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        if (!m_frozen.isNull()) {
            p.drawPixmap(rect(), m_frozen);
        }
        p.fillRect(rect(), QColor(0, 0, 0, 125));

        if (m_dragging && m_selRect.width() > 2 && m_selRect.height() > 2) {
            if (!m_frozen.isNull()) {
                p.drawPixmap(m_selRect, m_frozen, m_selRect);
            }
            p.setPen(QPen(m_accent, 1.8));
            p.setBrush(Qt::NoBrush);
            p.drawRect(QRectF(m_selRect).adjusted(0.5, 0.5, -0.5, -0.5));

            QString dims = QString("%1 × %2").arg(m_selRect.width()).arg(m_selRect.height());
            QFont f = font();
            f.setPointSize(9);
            f.setBold(true);
            p.setFont(f);
            QRect txtBox = p.fontMetrics().boundingRect(dims).adjusted(-8, -4, 8, 4);
            int bx = m_selRect.left();
            int by = m_selRect.top() - txtBox.height() - 6;
            if (by < 8) by = m_selRect.bottom() + 6;
            QRect badgeRect(bx, by, txtBox.width(), txtBox.height());
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(18, 18, 22, 225));
            p.drawRoundedRect(badgeRect, 5, 5);
            p.setPen(QColor("#ffffff"));
            p.drawText(badgeRect, Qt::AlignCenter, dims);
        }

        QString hint = "Drag to select screenshot area  ·  Esc or Right-Click to cancel";
        QFont hf = font();
        hf.setPointSize(10);
        hf.setWeight(QFont::DemiBold);
        p.setFont(hf);
        QRect hb = p.fontMetrics().boundingRect(hint).adjusted(-16, -7, 16, 7);
        QRect pill((width() - hb.width()) / 2, 18, hb.width(), hb.height());
        p.setPen(QPen(QColor(255, 255, 255, 40), 1.0));
        p.setBrush(QColor(16, 16, 20, 220));
        p.drawRoundedRect(pill, 8, 8);
        p.setPen(QColor("#f4f4f5"));
        p.drawText(pill, Qt::AlignCenter, hint);
    }

    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() == Qt::RightButton) {
            cancel();
            return;
        }
        if (e->button() == Qt::LeftButton) {
            m_dragging = true;
            m_origin = e->position().toPoint();
            m_selRect = QRect(m_origin, QSize(0, 0));
            update();
        }
    }

    void mouseMoveEvent(QMouseEvent* e) override {
        if (m_dragging) {
            m_selRect = QRect(m_origin, e->position().toPoint()).normalized().intersected(rect());
            update();
        }
    }

    void mouseReleaseEvent(QMouseEvent* e) override {
        if (m_dragging && e->button() == Qt::LeftButton) {
            m_dragging = false;
            QRect finalRect = m_selRect.normalized().intersected(rect());
            hide();
            if (finalRect.width() >= 8 && finalRect.height() >= 8 && !m_frozen.isNull()) {
                QPixmap cropped = m_frozen.copy(finalRect);
                if (onCaptured) onCaptured(cropped, finalRect);
            } else {
                if (onCancelled) onCancelled();
            }
        }
    }

    void keyPressEvent(QKeyEvent* e) override {
        if (e->key() == Qt::Key_Escape) {
            cancel();
            return;
        }
        QWidget::keyPressEvent(e);
    }

private:
    QPixmap m_frozen;
    QColor m_accent = QColor("#3b82f6");
    bool m_dragging = false;
    QPoint m_origin;
    QRect m_selRect;

    void cancel() {
        m_dragging = false;
        hide();
        if (onCancelled) onCancelled();
    }
};

class ScreenshotFlashOverlay : public QWidget {
public:
    explicit ScreenshotFlashOverlay(QWidget* parent = nullptr) : QWidget(parent) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_TranslucentBackground);
        hide();
    }

    void trigger(const QRect& bounds) {
        setGeometry(bounds);
        m_alpha = 215;
        show();
        raise();

        if (m_anim) {
            m_anim->stop();
            m_anim->deleteLater();
        }
        m_anim = new QVariantAnimation(this);
        m_anim->setDuration(240);
        m_anim->setStartValue(215);
        m_anim->setEndValue(0);
        m_anim->setEasingCurve(QEasingCurve::OutQuad);
        connect(m_anim, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
            m_alpha = v.toInt();
            update();
        });
        connect(m_anim, &QVariantAnimation::finished, this, [this]() {
            hide();
        });
        m_anim->start(QAbstractAnimation::DeleteWhenStopped);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        if (m_alpha <= 0) return;
        QPainter p(this);
        p.fillRect(rect(), QColor(255, 255, 255, m_alpha));
    }

private:
    int m_alpha = 0;
    QPointer<QVariantAnimation> m_anim;
};

class ShareFloatingBar : public QFrame {
public:
    explicit ShareFloatingBar(QWidget* parent = nullptr) : QFrame(parent) {
        setCursor(Qt::OpenHandCursor);
    }

protected:
    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() == Qt::LeftButton) {
            m_dragging = true;
            m_dragOffset = e->globalPosition().toPoint() - pos();
            setCursor(Qt::ClosedHandCursor);
            raise();
            e->accept();
            return;
        }
        QFrame::mousePressEvent(e);
    }

    void mouseMoveEvent(QMouseEvent* e) override {
        if (m_dragging && (e->buttons() & Qt::LeftButton)) {
            QPoint next = e->globalPosition().toPoint() - m_dragOffset;
            if (QWidget* p = parentWidget()) {
                next.setX(qBound(8, next.x(), qMax(8, p->width() - width() - 8)));
                next.setY(qBound(8, next.y(), qMax(8, p->height() - height() - 8)));
            }
            move(next);
            e->accept();
            return;
        }
        QFrame::mouseMoveEvent(e);
    }

    void mouseReleaseEvent(QMouseEvent* e) override {
        if (m_dragging && e->button() == Qt::LeftButton) {
            m_dragging = false;
            setCursor(Qt::OpenHandCursor);
            e->accept();
            return;
        }
        QFrame::mouseReleaseEvent(e);
    }

private:
    bool m_dragging = false;
    QPoint m_dragOffset;
};

struct AppOverrideConfig {
    QString startupCommand;
    QString extraArgs;
    QString envVars;
    QString customIconPath;
    int winWidth = 0;
    int winHeight = 0;
    bool embedInOS = true;
    bool autostart = false;
    bool enableNetwork = true;
    bool enableLandlock = true;
};

class X11FocusReclaimFilter : public QObject {
public:
    std::function<void(QWidget*)> onReclaim;

    explicit X11FocusReclaimFilter(QObject* parent = nullptr) : QObject(parent) {}

protected:
    bool eventFilter(QObject* obj, QEvent* ev) override {
        if (ev->type() != QEvent::MouseButtonPress && ev->type() != QEvent::FocusIn) {
            return false;
        }
        auto* w = qobject_cast<QWidget*>(obj);
        if (!w || !onReclaim) return false;

        for (QWidget* cur = w; cur != nullptr; cur = cur->parentWidget()) {
            if (dynamic_cast<X11AppContainer*>(cur) != nullptr) {
                return false;
            }
        }
        onReclaim(w->window());
        return false;
    }
};

class DesktopShell : public QMainWindow {
public:
    DesktopShell() {
        setWindowTitle("T OS Desktop");
        m_defaultFontFamily = qApp->font().family();
        setWindowIcon(QIcon(OSIcons::tosLogoPixmap(64, true)));
        qApp->installEventFilter(new DialogDragFilter(this));
        auto* x11FocusFilter = new X11FocusReclaimFilter(this);
        x11FocusFilter->onReclaim = [this](QWidget* targetWin) {
            if (!m_x11Embeds.isEmpty()) {
                reclaimX11Focus(targetWin);
            }
        };
        qApp->installEventFilter(x11FocusFilter);

        QRect avail = QGuiApplication::primaryScreen()
            ? QGuiApplication::primaryScreen()->availableGeometry()
            : QRect(0, 0, 1280, 720);
        int startW = qMin(1480, avail.width());
        int startH = qMin(820, avail.height());
        resize(startW, startH);
        move(avail.x() + (avail.width() - startW) / 2,
             avail.y() + (avail.height() - startH) / 2);
        setMinimumSize(qMin(800, avail.width()), qMin(500, avail.height()));

        m_apps = {
            {"browser",      "Browser",         "WEB", 1040, 640, "Internet",    "#2563eb"},
            {"code_editor",  "Code Editor",     "</>", 920,  620, "Development", "#6366f1"},
            {"cleaner",      "Desktop Cleaner", "CL",  660,  500, "Utilities",   "#10b981"},
            {"file_manager", "File Manager",    "FM",  880,  520, "Utilities",   "#f59e0b"},
            {"installer",    "Installer",       "PKG", 780,  560, "System",      "#0ea5e9"},
            {"media_viewer", "Media Studio",    "AV",  880,  560, "Multimedia",  "#9333ea"},
            {"screen_recorder", "Screen Recorder", "REC", 540, 460, "Multimedia", "#ef4444"},
            {"settings",     "Settings",        "CFG", 920,  640, "System",      "#0284c7"},
            {"task_manager", "Task Manager",    "TM",  760,  520, "System",      "#059669"},
            {"terminal",     "Terminal",        ">_",  780,  460, "Development", "#52525b"},
        };

        m_favorites = {"browser", "file_manager", "terminal", "code_editor", "settings", "installer"};

        m_blurDebounce = new QTimer(this);
        m_blurDebounce->setSingleShot(true);
        m_blurDebounce->setInterval(75);
        connect(m_blurDebounce, &QTimer::timeout, this, [this]() {
            rebuildBlurredBackdrop();
        });

        m_saveDebounce = new QTimer(this);
        m_saveDebounce->setSingleShot(true);
        m_saveDebounce->setInterval(400);
        connect(m_saveDebounce, &QTimer::timeout, this, &DesktopShell::saveConfigNow);

        m_desktopWatcher = new QFileSystemWatcher(this);
        connect(m_desktopWatcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString&) {
            rebuildDesktopIcons();
        });

        m_accounts.load();
        initUapiChannel();
        loadInstalledApps();
        setupTosFetchBranding();
        tos_ensure_virtual_os_files(OSPath::sandboxRoot().toUtf8().constData());
        buildUI();
        loadConfig();
        if (m_savedWinW >= 640 && m_savedWinH >= 480) {
            int rw = qMin(m_savedWinW, avail.width());
            int rh = qMin(m_savedWinH, avail.height());
            resize(rw, rh);
            move(avail.x() + (avail.width() - rw) / 2,
                 avail.y() + (avail.height() - rh) / 2);
        }
        applyThemeAll(false);
        if (m_savedFullscreen || isStandaloneOS()) {
            QTimer::singleShot(0, this, [this]() { showFullScreen(); });
        }

        auto* clockTimer = new QTimer(this);
        connect(clockTimer, &QTimer::timeout, this, &DesktopShell::updateClock);
        clockTimer->start(1000);
        updateClock();

        m_hudTimer = new QTimer(this);
        connect(m_hudTimer, &QTimer::timeout, this, &DesktopShell::updatePerfHud);
        m_hudTimer->start(600);

        if (m_accounts.requireLoginOnBoot && m_loginOverlay) {
            m_loginOverlay->present(m_accounts, m_theme, "", false);
        }

        m_bootScreen = new BootScreen(this);
        m_bootScreen->setGeometry(rect());

#ifdef CPPOS_HAS_WEBENGINE
        m_webEngineKeepAlive = new QWebEngineView(m_desktop);
        m_webEngineKeepAlive->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        m_webEngineKeepAlive->setFocusPolicy(Qt::NoFocus);
        m_webEngineKeepAlive->setGeometry(-10, -10, 1, 1);
        m_webEngineKeepAlive->lower();
        m_webEngineKeepAlive->show();
        m_bootScreen->onFinished = [this]() {
            if (m_accounts.requireLoginOnBoot && m_loginOverlay) m_loginOverlay->focusInput();
            startX11WindowCatcher();
            runAutostartApps();
        };
#else
        m_bootScreen->onFinished = [this]() {
            if (m_accounts.requireLoginOnBoot && m_loginOverlay) m_loginOverlay->focusInput();
            startX11WindowCatcher();
            runAutostartApps();
        };
#endif

        m_bootScreen->start();
    }

    ~DesktopShell() override {
        if (m_uapiTimer) m_uapiTimer->stop();
        tos_ipc_close(&m_uapiIpc, 1);
        stopScreenRecording(false);
        saveConfigNow();
        tos_unload_plugins(m_plugins, m_pluginCount);
    }

protected:
    void keyPressEvent(QKeyEvent* e) override {
        if (e->key() == Qt::Key_F11) {
            isFullScreen() ? showNormal() : showFullScreen();
            m_savedFullscreen = isFullScreen();
            scheduleSaveConfig();
            return;
        }
        if ((e->modifiers() & Qt::ControlModifier) && e->key() == Qt::Key_Space) {
            toggleStartMenu();
            return;
        }
        if ((e->modifiers() & Qt::ControlModifier) && (e->modifiers() & Qt::ShiftModifier) && e->key() == Qt::Key_S) {
            takeDesktopScreenshot();
            return;
        }
        if ((e->modifiers() & Qt::ControlModifier) && (e->modifiers() & Qt::ShiftModifier) && e->key() == Qt::Key_A) {
            startRegionScreenshot();
            return;
        }
        if ((e->modifiers() & Qt::ControlModifier) && (e->modifiers() & Qt::ShiftModifier) && e->key() == Qt::Key_R) {
            toggleScreenRecording();
            return;
        }
        if ((e->modifiers() & Qt::ControlModifier) && m_activeWin && !m_activeWin->isMinimized) {
            if (e->key() == Qt::Key_Left) { m_activeWin->snapLeft(); return; }
            if (e->key() == Qt::Key_Right) { m_activeWin->snapRight(); return; }
        }
        if (e->key() == Qt::Key_Escape) {
            if (m_startMenuOpen) { closeStartMenu(); return; }
            if (m_controlPopupOpen) { m_controlPopupOpen = false; m_controlPopup->hide(); return; }
            if (!m_selectedKeys.isEmpty()) { clearDesktopSelection(); return; }
            if (isFullScreen()) { showNormal(); return; }
        }
        if (!m_activeWin) {
            if ((e->modifiers() & Qt::ControlModifier) && e->key() == Qt::Key_A) {
                selectAllDesktopIcons();
                return;
            }
            if ((e->modifiers() & Qt::ControlModifier) && e->key() == Qt::Key_C && !m_selectedKeys.isEmpty()) {
                copySelectedDesktopFiles(false);
                return;
            }
            if ((e->modifiers() & Qt::ControlModifier) && e->key() == Qt::Key_X && !m_selectedKeys.isEmpty()) {
                copySelectedDesktopFiles(true);
                return;
            }
            if (e->key() == Qt::Key_Delete && !m_selectedKeys.isEmpty()) {
                deleteSelectedDesktopFiles();
                return;
            }
            if ((e->modifiers() & Qt::ControlModifier) && e->key() == Qt::Key_V && OSClipboard::hasFiles()) {
                pasteToDesktop();
                return;
            }
        }
        QMainWindow::keyPressEvent(e);
    }

    void resizeEvent(QResizeEvent* e) override {
        QMainWindow::resizeEvent(e);
        if (m_loginOverlay && m_loginOverlay->isVisible()) {
            m_loginOverlay->setGeometry(rect());
            m_loginOverlay->raise();
        }
        if (m_bootScreen) {
            m_bootScreen->setGeometry(rect());
            m_bootScreen->raise();
        }
    }

private:
    OSTheme m_theme;
    QVector<AppSpec> m_apps;
    QVector<TAppManifest> m_tapps;
    QVector<LinuxAppManifest> m_linuxApps;
    QVector<LinuxAppManifest> m_termuxApps;
    QVector<OSWindow*> m_windows;
    QHash<OSWindow*, QPushButton*> m_taskbarBtns;
    OSWindow* m_activeWin = nullptr;

    DesktopCanvas* m_desktop = nullptr;
    QLabel* m_wallpaperLabel = nullptr;
    QLabel* m_perfHud = nullptr;
    QTimer* m_hudTimer = nullptr;
    QVector<DesktopAppIcon*> m_desktopIcons;
    QHash<QString, QPoint> m_iconGridPos;
    QSet<QString> m_selectedKeys;
    QHash<QString, QString> m_fileIconPaths;
    SelectionBoxOverlay* m_selBoxOverlay = nullptr;
    RegionSnipOverlay* m_snipOverlay = nullptr;
    QSet<QString> m_hiddenApps;
    QSet<QString> m_pinnedTApps;
    QSet<QString> m_pinnedLinuxApps;
    QSet<QString> m_pinnedTermuxApps;
    QSet<QString> m_favorites;
    QHash<QString, AppOverrideConfig> m_appOverrides;
    QHash<OSWindow*, X11AppContainer*> m_x11Embeds;
    QSet<Window> m_knownX11Windows;
    QTimer* m_x11CatcherTimer = nullptr;
    QTimer* m_x11MaskTimer = nullptr;
    bool m_x11NeedRestack = false;
    int m_pendingX11Launches = 0;
    QFileSystemWatcher* m_desktopWatcher = nullptr;
    QString m_watchedDesktopDir;
    QPointer<BootScreen> m_bootScreen;
#ifdef CPPOS_HAS_WEBENGINE
    QWebEngineView* m_webEngineKeepAlive = nullptr;
#endif

    GlassFrame* m_startMenu = nullptr;
    AccountStore m_accounts;
    LoginOverlay* m_loginOverlay = nullptr;

    QFrame* m_smTopBar = nullptr;
    ClickableAccountTile* m_smUserBtn = nullptr;
    QLabel* m_smAvatar = nullptr;
    QLabel* m_smUserLbl = nullptr;
    QLabel* m_smUserCaret = nullptr;
    QLineEdit* m_startSearch = nullptr;
    QPushButton* m_smSettingsQuick = nullptr;
    QPushButton* m_smSnipQuick = nullptr;
    QPushButton* m_smShotQuick = nullptr;

    QFrame* m_smCatPane = nullptr;
    QVBoxLayout* m_smCatLayout = nullptr;
    QFrame* m_smVertDiv = nullptr;
    QScrollArea* m_startScroll = nullptr;
    QWidget* m_startGridContent = nullptr;
    QGridLayout* m_startGridLayout = nullptr;
    QString m_activeCategory = "Favorites";
    bool m_launcherPlacesMode = false;
    QFrame* m_userSwitchPopup = nullptr;
    QVBoxLayout* m_userSwitchLayout = nullptr;
    bool m_userSwitchOpen = false;
    QVector<AppSpec> m_filteredStartApps;

    QFrame* m_smFooter = nullptr;
    QPushButton* m_smTabApps = nullptr;
    QPushButton* m_smTabPlaces = nullptr;
    QPushButton* m_smHibernateBtn = nullptr;
    QPushButton* m_smRestartBtn = nullptr;
    QPushButton* m_quitBtn = nullptr;
    QPointer<QAbstractAnimation> m_menuAnim;
    QPointer<QAbstractAnimation> m_ctrlAnim;
    bool m_startMenuOpen = false;

    ScreenshotFlashOverlay* m_shotFlash = nullptr;
    QFrame* m_shotToast = nullptr;
    QLabel* m_shotThumb = nullptr;
    QLabel* m_shotTitle = nullptr;
    QLabel* m_shotSub = nullptr;
    QPushButton* m_shotOpenBtn = nullptr;
    QTimer* m_shotToastTimer = nullptr;
    QString m_lastCapturePath;

    QFrame* m_sharePrompt = nullptr;
    QLabel* m_sharePromptTitle = nullptr;
    QLabel* m_sharePromptImg = nullptr;
    QPushButton* m_sharePromptDeny = nullptr;
    QPushButton* m_sharePromptAllow = nullptr;
    QTimer* m_sharePromptTimer = nullptr;
    QPointer<QPropertyAnimation> m_sharePromptAnim;
    std::function<void(bool)> m_pendingShareDecision;

    QFrame* m_shareNotif = nullptr;
    QLabel* m_shareNotifTitle = nullptr;
    QLabel* m_shareNotifImg = nullptr;
    QPushButton* m_shareNotifHide = nullptr;
    QPushButton* m_shareNotifStop = nullptr;
    bool m_shareNotifUserHidden = false;

    ShareFloatingBar* m_shareBar = nullptr;
    QLabel* m_shareBarLbl = nullptr;
    QPushButton* m_shareBarPrevBtn = nullptr;
    QPushButton* m_shareBarHideBtn = nullptr;
    QPushButton* m_shareBarStopBtn = nullptr;
    bool m_shareActive = false;
    bool m_shareBarHidden = false;

    RecorderSettings m_recSettings;
    QProcess* m_recProc = nullptr;
    QTimer* m_recUiTimer = nullptr;
    QElapsedTimer m_recClock;
    QString m_recOutputPath;
    QString m_recErrLog;
    QTimer* m_recFrameTimer = nullptr;
    QSize m_recFrameSize;
    bool m_recPipeMode = false;
    bool m_recording = false;
    bool m_memCacheCleared = false;

    GlassFrame* m_taskbar = nullptr;
    QPushButton* m_startBtn = nullptr;
    QHBoxLayout* m_taskbarAppsLayout = nullptr;
    QLabel* m_hibBadge = nullptr;
    QPushButton* m_recBtn = nullptr;
    QPushButton* m_shareBtn = nullptr;
    QPointer<BrowserWidget> m_activeShareBrowser;
    QPushButton* m_trayBtn = nullptr;
    QLabel* m_clockLabel = nullptr;

    TosLoadedPlugin m_plugins[32];
    int m_pluginCount = 0;
    TosIpcChannel m_uapiIpc{-1, 0, nullptr};
    QTimer* m_uapiTimer = nullptr;

    GlassFrame* m_controlPopup = nullptr;
    bool m_controlPopupOpen = false;
    QLabel* m_netLabel = nullptr;
    QPushButton* m_wifiBtn = nullptr;
    QSlider* m_volSlider = nullptr;
    QLabel* m_volVal = nullptr;
    QSlider* m_briSlider = nullptr;
    QLabel* m_briVal = nullptr;
    QString m_lastClockText;

    QPixmap m_wallpaperRaw;
    QPixmap m_renderedBackdrop;
    QPixmap m_blurredBackdrop;
    QSize m_lastBackdropSize;
    QString m_lastBaseKey;
    int m_lastBlurRadius = -1;
    QString m_lastAppStyleKey;
    QString m_defaultFontFamily;
    QString m_lastFontKey;
    QString m_lastCursorKey;
    QString m_lastIconLayoutKey;
    int m_savedWinW = 0;
    int m_savedWinH = 0;
    bool m_savedFullscreen = false;

    QString configFilePath() const {
        return QDir(OSPath::sandboxRoot()).filePath("config.json");
    }

    void updateStartMenuGeometry() {
        if (!m_startMenu) return;
        int refW = (m_desktop && m_desktop->width() > 200) ? m_desktop->width() : qMax(800, width());
        int refH = (m_desktop && m_desktop->height() > 200) ? m_desktop->height() : qMax(500, height());
        int maxMenuW = qMax(500, refW - 32);
        int maxMenuH = qMax(380, refH - currentTaskbarH() - 28);
        m_startMenu->setFixedSize(qMin(maxMenuW, m_theme.scaled(640)), qMin(maxMenuH, m_theme.scaled(490)));
    }
    QTimer* m_blurDebounce = nullptr;
    QTimer* m_saveDebounce = nullptr;
    int m_cascade = 0;

    int currentTaskbarH() const {
        return m_theme.scaled(m_theme.taskbarHeight);
    }

    QRect desktopWorkArea() const {
        if (!m_desktop) return rect();
        return QRect(0, 0, m_desktop->width(), qMax(200, m_desktop->height() - currentTaskbarH()));
    }

    void positionTaskbar() {
        if (!m_desktop || !m_taskbar) return;
        int h = currentTaskbarH();
        m_taskbar->setGeometry(0, m_desktop->height() - h, m_desktop->width(), h);
        m_taskbar->raise();
        if (m_perfHud && m_perfHud->isVisible()) {
            m_perfHud->adjustSize();
            m_perfHud->move(m_desktop->width() - m_perfHud->width() - 12, 12);
            m_perfHud->raise();
        }
        if (m_startMenu && m_startMenuOpen) m_startMenu->raise();
        if (m_controlPopup && m_controlPopupOpen) m_controlPopup->raise();
    }

    PerfSnapshot capturePerfSnapshot() const {
        PerfSnapshot s;
        s.fps = m_desktop ? m_desktop->measuredFps() : 60.0;
        s.frameMs = m_desktop ? m_desktop->measuredFrameMs() : 16.6;
        s.winW = width();
        s.winH = height();
        if (QScreen* sc = screen() ? screen() : QGuiApplication::primaryScreen()) {
            s.screenW = sc->geometry().width();
            s.screenH = sc->geometry().height();
            s.screenHz = qRound(sc->refreshRate());
        }
        s.openWindows = m_windows.size();
        return s;
    }

    void updatePerfHud() {
        if (!m_perfHud) return;
        if (!m_theme.showPerfHud) {
            if (m_perfHud->isVisible()) m_perfHud->hide();
            return;
        }
        PerfSnapshot s = capturePerfSnapshot();
        double rssMb = 0.0;
        QFile sf("/proc/self/status");
        if (sf.open(QIODevice::ReadOnly | QIODevice::Text)) {
            for (const QByteArray& line : sf.readAll().split('\n')) {
                if (line.startsWith("VmRSS:")) {
                    QStringList p = QString::fromUtf8(line).split(' ', Qt::SkipEmptyParts);
                    if (p.size() >= 2) rssMb = p[1].toDouble() / 1024.0;
                    break;
                }
            }
        }
        m_perfHud->setText(QString("%1 FPS  ·  %2×%3  ·  %4 MB")
            .arg(qRound(s.fps)).arg(s.winW).arg(s.winH).arg(qRound(rssMb)));
        m_perfHud->adjustSize();
        m_perfHud->move(m_desktop->width() - m_perfHud->width() - 12, 12);
        if (!m_perfHud->isVisible()) m_perfHud->show();
        m_perfHud->raise();
    }

    void showCaptureToast(const QPixmap& thumb, const QString& title, const QString& filePath) {
        if (!m_shotToast || !m_desktop) return;
        m_lastCapturePath = filePath;
        if (!thumb.isNull()) {
            m_shotThumb->setPixmap(thumb.scaled(84, 52, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation));
            m_shotThumb->show();
        } else {
            m_shotThumb->hide();
        }
        m_shotTitle->setText(title);
        m_shotSub->setText(QFileInfo(filePath).fileName());
        m_shotToast->adjustSize();

        int targetX = m_desktop->width() - m_shotToast->width() - 14;
        int targetY = m_desktop->height() - currentTaskbarH() - m_shotToast->height() - 12;
        m_shotToast->move(targetX, targetY + 18);
        m_shotToast->show();
        m_shotToast->raise();

        auto* anim = new QPropertyAnimation(m_shotToast, "pos", this);
        anim->setDuration(180);
        anim->setStartValue(QPoint(targetX, targetY + 18));
        anim->setEndValue(QPoint(targetX, targetY));
        anim->setEasingCurve(QEasingCurve::OutQuint);
        anim->start(QAbstractAnimation::DeleteWhenStopped);

        if (m_shotToastTimer) m_shotToastTimer->start(3200);
    }

    QPixmap grabTosPreviewPixmap() {
        auto isBlack = [](const QPixmap& p) {
            if (p.isNull() || p.width() < 4 || p.height() < 4) return true;
            QImage tiny = p.scaled(12, 12, Qt::IgnoreAspectRatio, Qt::FastTransformation).toImage();
            for (int y = 0; y < tiny.height(); ++y) {
                for (int x = 0; x < tiny.width(); ++x) {
                    QColor c = tiny.pixelColor(x, y);
                    if (c.red() > 8 || c.green() > 8 || c.blue() > 8) return false;
                }
            }
            return true;
        };
        if (QScreen* scr = screen() ? screen() : QGuiApplication::primaryScreen()) {
            QPixmap pm = scr->grabWindow(winId());
            if (!isBlack(pm)) return pm;
            QPoint tl = mapToGlobal(QPoint(0, 0));
            QPixmap crop = scr->grabWindow(0, tl.x(), tl.y(), width(), height());
            if (!isBlack(crop)) return crop;
        }
        return grab();
    }

    void positionShareOverlays() {
        if (!m_desktop) return;
        if (m_shareNotif && m_shareNotif->isVisible()) {
            int nx = m_desktop->width() - m_shareNotif->width() - 14;
            int ny = m_desktop->height() - currentTaskbarH() - m_shareNotif->height() - 12;
            m_shareNotif->move(qMax(10, nx), qMax(10, ny));
            m_shareNotif->raise();
        }
        if (m_shareBar && m_shareBar->isVisible()) {
            int bx = qBound(8, m_shareBar->x(), qMax(8, m_desktop->width() - m_shareBar->width() - 8));
            int by = qBound(8, m_shareBar->y(), qMax(8, m_desktop->height() - currentTaskbarH() - m_shareBar->height() - 8));
            m_shareBar->move(bx, by);
            m_shareBar->raise();
        }
        if (m_sharePrompt && m_sharePrompt->isVisible()) {
            m_sharePrompt->move((m_desktop->width() - m_sharePrompt->width()) / 2, m_sharePrompt->y());
            m_sharePrompt->raise();
        }
    }

    void dismissSharePrompt(bool accepted) {
        if (m_sharePromptTimer) m_sharePromptTimer->stop();
        auto cb = std::move(m_pendingShareDecision);
        m_pendingShareDecision = nullptr;

        if (m_sharePrompt && m_sharePrompt->isVisible()) {
            if (m_sharePromptAnim) { m_sharePromptAnim->stop(); m_sharePromptAnim->deleteLater(); }
            int targetX = (m_desktop->width() - m_sharePrompt->width()) / 2;
            int ms = m_theme.animMs(135);
            if (ms <= 0) {
                m_sharePrompt->hide();
            } else {
                auto* anim = new QPropertyAnimation(m_sharePrompt, "pos", this);
                anim->setDuration(ms);
                anim->setStartValue(m_sharePrompt->pos());
                anim->setEndValue(QPoint(targetX, -m_sharePrompt->height() - 10));
                anim->setEasingCurve(QEasingCurve::InCubic);
                connect(anim, &QPropertyAnimation::finished, this, [this]() {
                    if (m_sharePrompt) m_sharePrompt->hide();
                });
                m_sharePromptAnim = anim;
                anim->start(QAbstractAnimation::DeleteWhenStopped);
            }
        }
        if (cb) cb(accepted);
    }

    void showShareRequestBanner(const QString& host, std::function<void(bool)> onDecision) {
        if (!m_sharePrompt || !m_desktop) {
            if (onDecision) onDecision(false);
            return;
        }
        if (m_pendingShareDecision) {
            auto prev = std::move(m_pendingShareDecision);
            m_pendingShareDecision = nullptr;
            prev(false);
        }
        m_pendingShareDecision = std::move(onDecision);
        m_sharePromptTitle->setText(QString("%1 wants to share your T OS screen").arg(host.isEmpty() ? "This site" : host));

        auto refreshThumb = [this]() {
            if (!m_sharePromptImg) return;
            QPixmap snap = grabTosPreviewPixmap();
            if (!snap.isNull()) {
                m_sharePromptImg->setPixmap(snap.scaled(m_sharePromptImg->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
            }
        };
        refreshThumb();
        if (!m_sharePromptTimer) {
            m_sharePromptTimer = new QTimer(this);
            m_sharePromptTimer->setInterval(180);
            connect(m_sharePromptTimer, &QTimer::timeout, this, [this]() {
                if (!m_sharePrompt || !m_sharePrompt->isVisible()) { m_sharePromptTimer->stop(); return; }
                QPixmap snap = grabTosPreviewPixmap();
                if (!snap.isNull() && m_sharePromptImg) {
                    m_sharePromptImg->setPixmap(snap.scaled(m_sharePromptImg->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
                }
            });
        }
        m_sharePromptTimer->start();

        m_sharePrompt->adjustSize();
        int targetX = (m_desktop->width() - m_sharePrompt->width()) / 2;
        int targetY = 14;
        int ms = m_theme.animMs(190);

        if (m_sharePromptAnim) { m_sharePromptAnim->stop(); m_sharePromptAnim->deleteLater(); }
        m_sharePrompt->move(targetX, -m_sharePrompt->height() - 10);
        m_sharePrompt->show();
        m_sharePrompt->raise();

        if (ms <= 0) {
            m_sharePrompt->move(targetX, targetY);
            return;
        }
        auto* anim = new QPropertyAnimation(m_sharePrompt, "pos", this);
        anim->setDuration(ms);
        anim->setStartValue(QPoint(targetX, -m_sharePrompt->height() - 10));
        anim->setEndValue(QPoint(targetX, targetY));
        anim->setEasingCurve(QEasingCurve::OutQuint);
        m_sharePromptAnim = anim;
        anim->start(QAbstractAnimation::DeleteWhenStopped);
    }

    void setScreenShareOverlayActive(bool active, const QString& host) {
        m_shareActive = active;
        if (!active) {
            m_shareBarHidden = false;
            m_shareNotifUserHidden = false;
            if (m_shareBtn) m_shareBtn->hide();
            if (m_shareBar) m_shareBar->hide();
            if (m_shareNotif) m_shareNotif->hide();
            return;
        }

        if (m_shareBtn) {
            m_shareBtn->setText("LIVE · Share");
            m_shareBtn->setToolTip(QString("Sharing T OS with %1 — click to show/hide floating bar").arg(host));
            m_shareBtn->show();
        }
        if (m_shareBar) {
            m_shareBarLbl->setText("Sharing T OS · " + host.left(18));
            m_shareBar->adjustSize();
            if (!m_shareBar->isVisible() && !m_shareBarHidden) {
                int bx = (m_desktop->width() - m_shareBar->width()) / 2;
                m_shareBar->move(qMax(10, bx), 12);
                m_shareBar->show();
                m_shareBar->raise();
            }
        }
        if (m_shareNotif) {
            m_shareNotifTitle->setText("Sharing · " + host.left(16));
            if (!m_shareNotifUserHidden) {
                m_shareNotif->show();
                positionShareOverlays();
            }
        }
    }

    void takeDesktopScreenshot() {
        closeStartMenu();
        if (m_shotToast) m_shotToast->hide();

        QPixmap shot = grab();
        QString fileName = "screenshot_" + QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss") + ".png";
        QString dest = QDir(activeDesktopDir()).filePath(fileName);

        if (m_shotFlash && m_desktop) {
            m_shotFlash->trigger(m_desktop->rect());
        }
        QApplication::clipboard()->setPixmap(shot);
        if (shot.save(dest, "PNG")) {
            rebuildDesktopIcons();
            showCaptureToast(shot, "Screenshot Saved & Copied", dest);
        }
    }

    void startRegionScreenshot() {
        closeStartMenu();
        if (m_controlPopupOpen) { m_controlPopupOpen = false; m_controlPopup->hide(); }
        if (m_shotToast) m_shotToast->hide();
        if (!m_snipOverlay) return;

        QTimer::singleShot(40, this, [this]() {
            QPixmap frozen = grab();
            m_snipOverlay->begin(frozen, rect(), QColor(m_theme.effectiveAccent()));
        });
    }

    void updateRecordButtonStyle() {
        if (!m_recBtn) return;
        if (m_recording) {
            qint64 secs = m_recClock.elapsed() / 1000;
            QString mmss = QString("%1:%2").arg(secs / 60, 2, 10, QChar('0')).arg(secs % 60, 2, 10, QChar('0'));
            m_recBtn->setText("STOP " + mmss);
            m_recBtn->setStyleSheet(QString(
                "QPushButton { background: #dc2626; color: #ffffff; border: none; border-radius: 7px; "
                "padding: %1px %2px; font-size: %3px; font-weight: 700; }"
                "QPushButton:hover { background: #b91c1c; }")
                .arg(m_theme.scaled(5)).arg(m_theme.scaled(10)).arg(m_theme.scaledFont(11)));
            m_recBtn->show();
        } else {
            m_recBtn->hide();
        }
        if (m_shareBtn) {
            m_shareBtn->setStyleSheet(QString(
                "QPushButton { background: #059669; color: #ffffff; border: none; border-radius: 7px; "
                "padding: %1px %2px; font-size: %3px; font-weight: 700; }"
                "QPushButton:hover { background: #dc2626; }")
                .arg(m_theme.scaled(5)).arg(m_theme.scaled(10)).arg(m_theme.scaledFont(11)));
        }
    }

    void toggleScreenRecording() {
        if (m_recording) stopScreenRecording(true);
        else startScreenRecording();
    }

    static QString detectFfmpegEncoder(const QString& ffmpegBin) {
        QProcess p;
        p.start(ffmpegBin, {"-hide_banner", "-encoders"});
        if (p.waitForFinished(1500)) {
            QString out = QString::fromUtf8(p.readAllStandardOutput());
            if (out.contains("libx264")) return "libx264";
            if (out.contains("libopenh264")) return "libopenh264";
        }
        return "mpeg4";
    }

    static bool ffmpegSupportsX11Grab(const QString& ffmpegBin) {
        QProcess p;
        p.start(ffmpegBin, {"-hide_banner", "-devices"});
        if (p.waitForFinished(1500)) {
            QString out = QString::fromUtf8(p.readAllStandardOutput());
            return out.contains("x11grab");
        }
        return false;
    }

    void pushRecordingFrame() {
        if (!m_recording || !m_recPipeMode || !m_recProc || m_recProc->state() != QProcess::Running) return;
        if (m_recProc->bytesToWrite() > 8 * 1024 * 1024) return;
        QPixmap pm = grabTosPreviewPixmap();
        if (pm.isNull()) return;
        QImage img = pm.toImage().convertToFormat(QImage::Format_ARGB32);
        if (img.size() != m_recFrameSize) {
            img = img.scaled(m_recFrameSize, Qt::IgnoreAspectRatio, Qt::FastTransformation);
        }
        m_recProc->write(reinterpret_cast<const char*>(img.constBits()), img.sizeInBytes());
    }

    void startScreenRecording() {
        closeStartMenu();
        if (m_recording) return;

        QString ffmpegBin = QStandardPaths::findExecutable("ffmpeg");
        if (ffmpegBin.isEmpty()) {
            QMessageBox::warning(this, "Screen Recorder",
                "FFmpeg is required for screen recording.\nInstall it with: pkg install ffmpeg (Termux) or sudo apt install ffmpeg (Linux)");
            return;
        }

        int fps = qBound(15, m_recSettings.fps, 60);
        QString fileName = "recording_" + QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss") + ".mp4";
        m_recOutputPath = QDir(activeDesktopDir()).filePath(fileName);
        m_recErrLog.clear();

        QString encoder = detectFfmpegEncoder(ffmpegBin);
        bool isTermux = qEnvironmentVariableIsSet("TERMUX_VERSION");
        bool useX11Grab = (!isTermux && m_recSettings.fullDisplay && ffmpegSupportsX11Grab(ffmpegBin));

        QStringList args;
        m_recPipeMode = !useX11Grab;

        if (useX11Grab) {
            QScreen* scr = screen() ? screen() : QGuiApplication::primaryScreen();
            QRect screenRect = scr ? scr->geometry() : QRect(0, 0, 1920, 1080);
            int x = qMax(0, screenRect.x());
            int y = qMax(0, screenRect.y());
            int w = qMax(64, (screenRect.width() & ~1));
            int h = qMax(64, (screenRect.height() & ~1));
            if (x + w > screenRect.x() + screenRect.width()) w = qMax(64, ((screenRect.x() + screenRect.width() - x) & ~1));
            if (y + h > screenRect.y() + screenRect.height()) h = qMax(64, ((screenRect.y() + screenRect.height() - y) & ~1));

            QString displayEnv = qEnvironmentVariable("DISPLAY", ":0");
            QString inputStr = QString("%1+%2,%3").arg(displayEnv).arg(x).arg(y);
            QString vf = (m_recSettings.scaleHeight > 0 && h > m_recSettings.scaleHeight)
                ? QString("scale=-2:%1:flags=fast_bilinear,format=yuv420p").arg(m_recSettings.scaleHeight)
                : "format=yuv420p";

            args = {
                "-nostats", "-loglevel", "error", "-y",
                "-f", "x11grab",
                "-framerate", QString::number(fps),
                "-video_size", QString("%1x%2").arg(w).arg(h),
                "-i", inputStr,
                "-vf", vf
            };
        } else {
            // pipe Qt frames straight into ffmpeg so x11grab/XFixes/BadMatch never break on Termux or XWayland
            int w = qMax(64, width() & ~1);
            int h = qMax(64, height() & ~1);
            if (m_recSettings.scaleHeight > 0 && h > m_recSettings.scaleHeight) {
                QSize sc = QSize(w, h).scaled(w, m_recSettings.scaleHeight, Qt::KeepAspectRatio);
                w = qMax(64, sc.width() & ~1);
                h = qMax(64, sc.height() & ~1);
            }
            m_recFrameSize = QSize(w, h);

            args = {
                "-nostats", "-loglevel", "error", "-y",
                "-f", "rawvideo",
                "-pix_fmt", "bgra",
                "-s", QString("%1x%2").arg(w).arg(h),
                "-r", QString::number(fps),
                "-i", "pipe:0",
                "-vf", "format=yuv420p"
            };
        }

        if (encoder == "libx264") {
            args << "-c:v" << "libx264" << "-preset" << "ultrafast" << "-crf" << "24" << "-pix_fmt" << "yuv420p";
        } else if (encoder == "libopenh264") {
            args << "-c:v" << "libopenh264" << "-b:v" << "3M" << "-pix_fmt" << "yuv420p";
        } else {
            args << "-c:v" << "mpeg4" << "-q:v" << "5" << "-pix_fmt" << "yuv420p";
        }
        args << "-movflags" << "+faststart" << m_recOutputPath;

        m_recProc = new QProcess(this);
        m_recProc->setProcessChannelMode(QProcess::MergedChannels);
        connect(m_recProc, &QProcess::readyReadStandardOutput, this, [this]() {
            if (!m_recProc) return;
            m_recErrLog += QString::fromUtf8(m_recProc->readAllStandardOutput());
            if (m_recErrLog.size() > 1024) m_recErrLog = m_recErrLog.right(1024);
        });

        m_recProc->start(ffmpegBin, args);
        if (!m_recProc->waitForStarted(2500)) {
            m_recProc->deleteLater();
            m_recProc = nullptr;
            QMessageBox::critical(this, "Screen Recorder", "Failed to start FFmpeg.");
            return;
        }

        m_recording = true;
        m_recClock.restart();
        updateRecordButtonStyle();

        if (m_recPipeMode) {
            if (!m_recFrameTimer) {
                m_recFrameTimer = new QTimer(this);
                connect(m_recFrameTimer, &QTimer::timeout, this, &DesktopShell::pushRecordingFrame);
            }
            m_recFrameTimer->start(qMax(16, 1000 / fps));
            pushRecordingFrame();
        }

        if (!m_recUiTimer) {
            m_recUiTimer = new QTimer(this);
            connect(m_recUiTimer, &QTimer::timeout, this, [this]() {
                if (!m_recording) { m_recUiTimer->stop(); return; }
                if (!m_recProc || m_recProc->state() == QProcess::NotRunning) {
                    QString err = m_recErrLog.trimmed();
                    stopScreenRecording(false);
                    if (!err.isEmpty()) {
                        QMessageBox::warning(this, "Screen Recorder Stopped",
                            "FFmpeg stopped unexpectedly:\n" + err);
                    }
                    return;
                }
                updateRecordButtonStyle();
            });
        }
        m_recUiTimer->start(500);
    }

    void stopScreenRecording(bool notify) {
        if (!m_recording) return;
        m_recording = false;
        if (m_recFrameTimer) m_recFrameTimer->stop();
        if (m_recUiTimer) m_recUiTimer->stop();

        if (m_recProc) {
            if (m_recProc->state() != QProcess::NotRunning) {
                if (!m_recPipeMode) {
                    m_recProc->write("q\n");
                }
                m_recProc->closeWriteChannel();
                if (!m_recProc->waitForFinished(5000)) {
                    m_recProc->terminate();
                    if (!m_recProc->waitForFinished(2000)) m_recProc->kill();
                }
            }
            m_recProc->deleteLater();
            m_recProc = nullptr;
        }
        m_recPipeMode = false;
        updateRecordButtonStyle();

        if (notify && QFileInfo::exists(m_recOutputPath)) {
            rebuildDesktopIcons();
            showCaptureToast(grab(), "Recording Saved", m_recOutputPath);
        }
    }

    static bool isStandaloneOS() {
        return qEnvironmentVariableIntValue("TOS_STANDALONE") == 1;
    }

    void shutdownTOS() {
        saveConfigNow();
        if (isStandaloneOS()) {
            if (!QProcess::startDetached("systemctl", {"poweroff"})) {
                QProcess::startDetached("poweroff", {});
            }
            return;
        }
        close();
    }

    void restartTOS() {
        saveConfigNow();
        if (isStandaloneOS()) {
            if (!QProcess::startDetached("systemctl", {"reboot"})) {
                QProcess::startDetached("reboot", {});
            }
            return;
        }
        QString exe = QCoreApplication::applicationFilePath();
        QStringList args = QCoreApplication::arguments().mid(1);
        QProcess::startDetached(exe, args);
        qApp->quit();
    }

    void suspendOrHibernate() {
        if (isStandaloneOS()) {
            closeStartMenu();
            saveConfigNow();
            if (!QProcess::startDetached("systemctl", {"suspend"})) {
                QProcess::startDetached("loginctl", {"suspend"});
            }
            return;
        }
        triggerHibernate();
    }

    void triggerHibernate() {
        closeStartMenu();
        m_theme.hibernateMode = !m_theme.hibernateMode;

        if (m_theme.hibernateMode) {
            QVector<OSWindow*> toClose;
            for (OSWindow* w : m_windows) {
                if (w != m_activeWin || w->isMinimized) toClose.push_back(w);
            }
            for (OSWindow* w : toClose) {
                if (w->onBeforeClose) w->onBeforeClose();
                m_windows.removeOne(w);
                if (auto* btn = m_taskbarBtns.take(w)) {
                    m_taskbarAppsLayout->removeWidget(btn);
                    btn->deleteLater();
                }
                w->hide();
                w->deleteLater();
            }
            QPixmapCache::clear();
            m_blurredBackdrop = QPixmap();
        } else {
            rebuildBlurredBackdrop();
        }
        applyThemeAll(true);
    }

    void initUapiChannel() {
        if (tos_ipc_create(&m_uapiIpc, 65536) != 0) return;
        qputenv("TOS_IPC_FD", QByteArray::number(m_uapiIpc.fd));
        m_uapiTimer = new QTimer(this);
        connect(m_uapiTimer, &QTimer::timeout, this, &DesktopShell::pollUapiMessages);
        m_uapiTimer->start(120);
    }

    void pollUapiMessages() {
        if (!m_uapiIpc.hdr) return;
        while (tos_ipc_available_read(&m_uapiIpc) >= sizeof(TosUapiMsgHeader)) {
            TosUapiMsgHeader hdr{};
            if (tos_ipc_read(&m_uapiIpc, &hdr, sizeof(hdr)) != sizeof(hdr)) break;
            if (hdr.magic != TOS_UAPI_MAGIC || hdr.version != TOS_UAPI_VERSION || hdr.payload_len > TOS_UAPI_MAX_PAYLOAD) {
                continue;
            }
            QByteArray payload;
            if (hdr.payload_len > 0) {
                payload.resize(static_cast<int>(hdr.payload_len));
                if (tos_ipc_read(&m_uapiIpc, payload.data(), hdr.payload_len) != hdr.payload_len) break;
            }
            if (hdr.opcode == TOS_UAPI_NOTIFY && payload.size() >= static_cast<int>(sizeof(TosUapiNotifyPayload))) {
                const auto* p = reinterpret_cast<const TosUapiNotifyPayload*>(payload.constData());
                QString title = QString::fromUtf8(p->title, strnlen(p->title, sizeof(p->title)));
                QString msg   = QString::fromUtf8(p->message, strnlen(p->message, sizeof(p->message)));
                showCaptureToast(QPixmap(), title.isEmpty() ? "T OS App" : title, msg);
            } else if (hdr.opcode == TOS_UAPI_LAUNCH_APP && payload.size() >= static_cast<int>(sizeof(TosUapiTextPayload))) {
                const auto* p = reinterpret_cast<const TosUapiTextPayload*>(payload.constData());
                QString appId = QString::fromUtf8(p->text, strnlen(p->text, sizeof(p->text))).trimmed();
                if (!appId.isEmpty()) launchApp(findAppSpec(appId));
            } else if (hdr.opcode == TOS_UAPI_OPEN_URL && payload.size() >= static_cast<int>(sizeof(TosUapiTextPayload))) {
                const auto* p = reinterpret_cast<const TosUapiTextPayload*>(payload.constData());
                QString url = QString::fromUtf8(p->text, strnlen(p->text, sizeof(p->text))).trimmed();
                if (!url.isEmpty()) {
                    AppSpec bSpec = findAppSpec("browser");
                    launchApp(bSpec);
                    for (int i = m_windows.size() - 1; i >= 0; --i) {
                        if (m_windows[i]->spec.id == "browser") {
                            for (QObject* child : m_windows[i]->contentWidget()->children()) {
                                if (auto* bw = dynamic_cast<BrowserWidget*>(child)) {
                                    bw->openUrl(url);
                                    break;
                                }
                            }
                            break;
                        }
                    }
                }
            } else if (hdr.opcode == TOS_UAPI_CLIPBOARD_SET && payload.size() >= static_cast<int>(sizeof(TosUapiTextPayload))) {
                const auto* p = reinterpret_cast<const TosUapiTextPayload*>(payload.constData());
                QString txt = QString::fromUtf8(p->text, strnlen(p->text, sizeof(p->text)));
                if (auto* cb = QApplication::clipboard()) cb->setText(txt);
            } else if (hdr.opcode == TOS_UAPI_SET_VOLUME && payload.size() >= static_cast<int>(sizeof(TosUapiIntPayload))) {
                const auto* p = reinterpret_cast<const TosUapiIntPayload*>(payload.constData());
                tos_set_volume(qBound(0, p->value, 100));
            } else if (hdr.opcode == TOS_UAPI_SET_BRIGHTNESS && payload.size() >= static_cast<int>(sizeof(TosUapiIntPayload))) {
                const auto* p = reinterpret_cast<const TosUapiIntPayload*>(payload.constData());
                tos_set_brightness(qBound(15, p->value, 100));
            }
        }
    }

    QString pluginsDir() const {
        QString dir = QDir(OSPath::sandboxRoot()).filePath("Apps");
        QDir().mkpath(dir);
        return QDir::cleanPath(dir);
    }

    void setupTosFetchBranding() {
        QString fetchDir = QDir(OSPath::sandboxRoot()).filePath(".fetch");
        QString binDir   = QDir(fetchDir).filePath("bin");
        QDir().mkpath(binDir);

        QString logoPng = QDir(fetchDir).filePath("tos_logo.png");
        OSIcons::tosLogoPixmap(256, true).save(logoPng, "PNG");

        QString logoTxt = QDir(fetchDir).filePath("tos_logo.txt");
        {
            QFile lf(logoTxt);
            if (lf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                QByteArray art =
            "              \033[38;5;66m░░░░░░░░░░\033[0m              \n"
            "         \033[38;5;66m░░░░░░░\033[1;97m·\033[38;5;66m░░░░\033[1;97m·\033[38;5;66m░░░░░░░\033[0m         \n"
            "       \033[38;5;66m░░░\033[1;97m·\033[38;5;66m░░░░░░░░░░░░░░░░░░░░\033[0m       \n"
            "     \033[38;5;66m░░░░░░░░░░░░░\033[1;97m·\033[38;5;66m░░░░░░░\033[1;97m·\033[38;5;66m░░░░░░\033[0m     \n"
            "   \033[38;5;66m░░░░\033[1;97m·\033[38;5;66m░░░░░░░░░░░░░░░\033[1;97m·\033[38;5;66m░░░░░░\033[1;97m·\033[38;5;66m░░░░\033[0m   \n"
            "  \033[38;5;66m░░\033[1;97m·\033[38;5;66m░░░░░░░░░\033[1;97m·\033[38;5;66m░░░░░░░░░░\033[97m█████\033[38;5;66m░░░\033[1;97m·\033[38;5;66m░░\033[0m  \n"
            " \033[38;5;66m░░░░░\033[1;97m·\033[38;5;66m░░░░\033[97m██\033[38;5;66m░░░░░░░░░░\033[97m███████\033[38;5;66m░░░░░░░\033[0m \n"
            " \033[38;5;66m░░░░░░░░░░\033[97m██████████████████\033[38;5;66m░░░░░░░░\033[0m \n"
            "\033[38;5;66m░░░░\033[97m███████\033[38;5;66m░\033[97m██████\033[38;5;232m◆◆\033[97m████████\033[38;5;66m░░\033[1;97m·\033[38;5;66m░░\033[1;97m·\033[38;5;66m░░░░\033[0m\n"
            "\033[38;5;66m░░░\033[97m█████████████████████████\033[38;5;66m░░░░░░░░░░\033[0m\n"
            "\033[38;5;66m░░░\033[1;97m·\033[38;5;66m░\033[97m███████████████████████\033[38;5;66m░░░░░\033[1;97m·\033[38;5;66m░░░░\033[0m\n"
            " \033[38;5;66m░░░░░░\033[97m█████████████████████\033[38;5;66m░░\033[1;97m·\033[38;5;66m░░░░░░\033[0m \n"
            " \033[38;5;66m░░░░\033[1;97m·\033[38;5;66m░░░\033[97m███████████████████\033[38;5;66m░░░░░░░░░\033[0m \n"
            "  \033[38;5;66m░░░░░\033[1;97m·\033[38;5;66m░░░\033[97m█████████████████\033[38;5;66m░░░░\033[1;97m·\033[38;5;66m░░░\033[0m  \n"
            "   \033[38;5;66m░░░░░░░░\033[97m██████████████████\033[38;5;66m░░░░░░\033[0m   \n"
            "     \033[38;5;66m░\033[1;97m·\033[38;5;66m░░░░\033[97m██████████████████\033[38;5;66m░\033[1;97m·\033[38;5;66m░░\033[0m     \n"
            "       \033[38;5;66m░░░\033[97m████████████████████\033[38;5;66m░\033[0m       \n"
            "         \033[38;5;66m░\033[97m███████████████████\033[0m         \n"
            "              \033[97m██████████\033[0m              \n";
                lf.write(art);
                lf.close();
            }
        }

        QString shBin = resolveShellBinary();
        auto writeExecScript = [&](const QString& name, const QString& body) {
            QString p = QDir(binDir).filePath(name);
            QFile f(p);
            if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                f.write(("#!" + shBin + "\n" + body).toUtf8());
                f.close();
                QFile::setPermissions(p,
                    QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
                    QFileDevice::ReadGroup | QFileDevice::ExeGroup |
                    QFileDevice::ReadOther | QFileDevice::ExeOther);
            }
        };

        QString tosfetchBody = QString(
            "LOGO=\"%1\"\n"
            "OS_ETC=\"%2\"\n"
            "USER_NAME=\"${TOS_USER:-}\"\n"
            "[ -z \"$USER_NAME\" ] && [ -f \"$OS_ETC/username\" ] && USER_NAME=\"$(tr -d '\r\n' < \"$OS_ETC/username\")\"\n"
            "[ -z \"$USER_NAME\" ] && USER_NAME=\"${USER:-user}\"\n"
            "HOST_NAME=\"${TOS_HOST:-}\"\n"
            "[ -z \"$HOST_NAME\" ] && [ -f \"$OS_ETC/hostname\" ] && HOST_NAME=\"$(tr -d '\r\n' < \"$OS_ETC/hostname\")\"\n"
            "[ -z \"$HOST_NAME\" ] && HOST_NAME=\"tos\"\n"
            "K_SYS=\"$(uname -s 2>/dev/null || echo Linux)\"\n"
            "K_VER=\"$(uname -r 2>/dev/null | cut -d'-' -f1 | cut -d'+' -f1)\"\n"
            "KERNEL=\"${K_SYS}${K_VER:+ $K_VER}\"\n"
            "ARCH=\"$(uname -m 2>/dev/null || echo unknown)\"\n"
            "SHELL_NAME=\"$(basename \"${SHELL:-sh}\")\"\n"
            "UPTIME_STR=\"$(uptime -p 2>/dev/null | sed 's/^up //' || echo active)\"\n"
            "MEM_STR=\"$(awk '/MemTotal/{t=$2} /MemAvailable/{a=$2} END{if(t>0) printf \"%dMiB / %dMiB\", (t-a)/1024, t/1024}' /proc/meminfo 2>/dev/null)\"\n"
            "C_TITLE='\033[1;36m'\n"
            "C_KEY='\033[1;97m'\n"
            "C_VAL='\033[0;37m'\n"
            "C_RST='\033[0m'\n"
            "i=0\n"
            "while IFS= read -r line; do\n"
            "  i=$((i + 1))\n"
            "  info=''\n"
            "  case $i in\n"
            "    3)  info=\"${C_TITLE}${USER_NAME}${C_RST}@${C_TITLE}${HOST_NAME}${C_RST}\" ;;\n"
            "    4)  info=\"------------------------\" ;;\n"
            "    5)  info=\"${C_KEY}OS:${C_RST} ${C_VAL}T OS Desktop ($ARCH)${C_RST}\" ;;\n"
            "    6)  info=\"${C_KEY}Kernel:${C_RST} ${C_VAL}${KERNEL}${C_RST}\" ;;\n"
            "    7)  info=\"${C_KEY}Uptime:${C_RST} ${C_VAL}${UPTIME_STR}${C_RST}\" ;;\n"
            "    8)  info=\"${C_KEY}Shell:${C_RST} ${C_VAL}${SHELL_NAME}${C_RST}\" ;;\n"
            "    9)  info=\"${C_KEY}DE:${C_RST} ${C_VAL}T OS (Qt6 / X11)${C_RST}\" ;;\n"
            "    10) info=\"${C_KEY}WM:${C_RST} ${C_VAL}T OS Compositor${C_RST}\" ;;\n"
            "    11) [ -n \"$MEM_STR\" ] && info=\"${C_KEY}Memory:${C_RST} ${C_VAL}${MEM_STR}${C_RST}\" ;;\n"
            "    13) info=\"\033[40m   \033[41m   \033[42m   \033[43m   \033[44m   \033[45m   \033[46m   \033[47m   \033[0m\" ;;\n"
            "  esac\n"
            "  printf '%b   %b\\n' \"$line\" \"$info\"\n"
            "done < \"$LOGO\"\n"
        ).arg(logoTxt, QDir(OSPath::sandboxRoot()).filePath(".os_etc"));
        writeExecScript("tosfetch", tosfetchBody);

        QString findRealPrefix = QString(
            "BIN_DIR=\"%1\"\n"
            "CLEAN_PATH=$(printf '%s' \"$PATH\" | tr ':' '\\n' | grep -vxF \"$BIN_DIR\" | paste -sd ':' -)\n"
        ).arg(binDir);

        QString neofetchBody = findRealPrefix + QString(
            "if [ \"${TOS_TERMINAL:-0}\" = \"1\" ]; then\n"
            "  exec \"%2/tosfetch\"\n"
            "fi\n"
            "REAL=$(PATH=\"$CLEAN_PATH\" command -v neofetch 2>/dev/null)\n"
            "if [ -n \"$REAL\" ] && [ -x \"$REAL\" ]; then\n"
            "  exec \"$REAL\" --ascii \"%1\" \"$@\"\n"
            "else\n"
            "  exec \"%2/tosfetch\"\n"
            "fi\n"
        ).arg(logoTxt, binDir);
        writeExecScript("neofetch", neofetchBody);

        QString fastfetchBody = findRealPrefix + QString(
            "if [ \"${TOS_TERMINAL:-0}\" = \"1\" ]; then\n"
            "  exec \"%2/tosfetch\"\n"
            "fi\n"
            "REAL=$(PATH=\"$CLEAN_PATH\" command -v fastfetch 2>/dev/null)\n"
            "if [ -n \"$REAL\" ] && [ -x \"$REAL\" ]; then\n"
            "  exec \"$REAL\" --file-raw \"%1\" \"$@\"\n"
            "else\n"
            "  exec \"%2/tosfetch\"\n"
            "fi\n"
        ).arg(logoTxt, binDir);
        writeExecScript("fastfetch", fastfetchBody);

        QString altFetchBody = QString("exec \"%1/tosfetch\"\n").arg(binDir);
        writeExecScript("pfetch", altFetchBody);
        writeExecScript("screenfetch", altFetchBody);

        QString curPath = qEnvironmentVariable("PATH");
        if (!curPath.split(':', Qt::SkipEmptyParts).contains(binDir)) {
            qputenv("PATH", (binDir + (curPath.isEmpty() ? "" : (":" + curPath))).toUtf8());
        }
        qputenv("TOS_LOGO_ASCII", logoTxt.toUtf8());
        qputenv("TOS_LOGO_PNG", logoPng.toUtf8());
    }

    void loadInstalledApps() {
        tos_unload_plugins(m_plugins, m_pluginCount);
        QByteArray dirBytes = pluginsDir().toUtf8();
        m_pluginCount = tos_load_plugins(dirBytes.constData(), m_plugins, 32);
        m_tapps = TAppPackage::scanInstalled(pluginsDir());
        m_linuxApps = LinuxAppPackage::scanInstalled(pluginsDir());
        scanTermuxApps();
    }

    QVector<AppSpec> pluginAppSpecs() const {
        QVector<AppSpec> list;
        for (int i = 0; i < m_pluginCount; ++i) {
            const auto& meta = m_plugins[i].meta;
            QString name = QString::fromUtf8(meta.name);
            QString code = name.left(2).toUpper();
            list.push_back(AppSpec{
                QString("plugin:%1").arg(QString::fromUtf8(meta.id)),
                name,
                code.isEmpty() ? "SO" : code,
                meta.width > 200 ? meta.width : 520,
                meta.height > 150 ? meta.height : 360,
                "T OS Apps",
                "#8b5cf6"
            });
        }
        return list;
    }

    QVector<AppSpec> allStartMenuApps() const {
        QVector<AppSpec> all = m_apps;
        for (const auto& m : m_tapps) {
            all.push_back(AppSpec{
                "tapp:" + m.id,
                m.name,
                m.iconCode.isEmpty() ? m.name.left(3).toUpper() : m.iconCode,
                520, 420,
                m.category.isEmpty() ? "Utilities" : m.category,
                m.iconColor.isEmpty() ? "#10b981" : m.iconColor
            });
        }
        QSet<QString> termuxNames;
        for (const auto& tm : m_termuxApps) termuxNames.insert(tm.name.toLower());

        for (const auto& m : m_linuxApps) {
            QString displayName = termuxNames.contains(m.name.toLower())
                ? (m.name + " (Container)")
                : m.name;
            all.push_back(AppSpec{
                "linux:" + m.id,
                displayName,
                m.iconCode.isEmpty() ? m.name.left(3).toUpper() : m.iconCode,
                960, 640,
                m.category.isEmpty() ? "Utilities" : m.category,
                m.iconColor.isEmpty() ? "#f97316" : m.iconColor
            });
        }
        for (const auto& m : m_termuxApps) {
            all.push_back(AppSpec{
                "termux:" + m.id,
                m.name,
                m.iconCode.isEmpty() ? m.name.left(3).toUpper() : m.iconCode,
                960, 640,
                m.category.isEmpty() ? "Utilities" : m.category,
                m.iconColor.isEmpty() ? "#10b981" : m.iconColor
            });
        }
        for (const auto& p : pluginAppSpecs()) all.push_back(p);

        std::sort(all.begin(), all.end(), [](const AppSpec& a, const AppSpec& b) {
            return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
        });
        return all;
    }

    QString resolveAppIconPath(const QString& appId) const {
        if (m_appOverrides.contains(appId)) {
            QString ovIco = OSPath::fromTosSpacePath(m_appOverrides.value(appId).customIconPath);
            if (!ovIco.isEmpty() && QFileInfo::exists(ovIco)) return ovIco;
        }
        if (appId.startsWith("linux:")) {
            QString lid = appId.mid(6);
            for (const auto& lm : m_linuxApps) {
                if (lm.id == lid && !lm.iconPath.isEmpty() && QFileInfo::exists(lm.iconPath)) return lm.iconPath;
            }
        } else if (appId.startsWith("termux:")) {
            QString tid = appId.mid(7);
            for (const auto& tm : m_termuxApps) {
                if (tm.id == tid && !tm.iconPath.isEmpty() && QFileInfo::exists(tm.iconPath)) return tm.iconPath;
            }
        } else if (appId.startsWith("tapp:")) {
            QString tid = appId.mid(5);
            for (const auto& tm : m_tapps) {
                if (tm.id == tid) {
                    for (const QString& cand : QStringList{"icon.png", "icon.svg", "icon.webp", "icon.jpg"}) {
                        QString p = QDir(tm.installDir).filePath(cand);
                        if (QFileInfo::exists(p)) return p;
                    }
                    break;
                }
            }
        }
        return {};
    }

    void rebuildKickoffCategories() {
        if (!m_smCatLayout) return;
        QLayoutItem* item;
        while ((item = m_smCatLayout->takeAt(0)) != nullptr) {
            if (item->widget()) item->widget()->deleteLater();
            delete item;
        }

        QVector<AppSpec> all = allStartMenuApps();
        QSet<QString> populated;
        for (const auto& a : all) {
            populated.insert(a.category);
            if (a.id.startsWith("tapp:") || a.id.startsWith("plugin:")) populated.insert("T OS Apps");
            if (a.id.startsWith("linux:") || a.id.startsWith("termux:")) populated.insert("Linux Apps");
        }

        QStringList cats = {
            "Favorites", "All Applications", "Development", "Internet",
            "Multimedia", "System", "Utilities", "Linux Apps", "T OS Apps"
        };

        QColor acc(m_theme.effectiveAccent());
        QString activeBg = QString("rgba(%1,%2,%3,45)").arg(acc.red()).arg(acc.green()).arg(acc.blue());
        QString activeBd = QString("rgba(%1,%2,%3,170)").arg(acc.red()).arg(acc.green()).arg(acc.blue());

        for (const QString& cat : cats) {
            bool active = (!m_launcherPlacesMode && m_activeCategory == cat);
            auto* btn = new QPushButton(m_smCatPane);
            btn->setCursor(Qt::PointingHandCursor);
            btn->setFixedHeight(m_theme.scaled(34));
            btn->setStyleSheet(QString(
                "QPushButton { background: %1; border: 1px solid %2; border-radius: 7px; text-align: left; padding: 0 10px; }"
                "QPushButton:hover { background: %3; }")
                .arg(active ? activeBg : "transparent",
                     active ? activeBd : "transparent",
                     active ? activeBg : m_theme.hoverOverlay()));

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

    void rebuildKickoffGrid(const QString& filter = "") {
        if (!m_startGridLayout) return;
        QLayoutItem* item;
        while ((item = m_startGridLayout->takeAt(0)) != nullptr) {
            if (item->widget()) item->widget()->deleteLater();
            delete item;
        }

        m_filteredStartApps.clear();

        if (m_launcherPlacesMode) {
            buildPlacesGrid();
            return;
        }

        QString q = filter.trimmed().toLower();
        QVector<AppSpec> all = allStartMenuApps();

        for (const auto& app : all) {
            if (!q.isEmpty()) {
                if (!app.name.toLower().contains(q) && !app.id.toLower().contains(q) && !app.category.toLower().contains(q)) {
                    continue;
                }
            } else {
                if (m_activeCategory == "Favorites") {
                    if (!m_favorites.contains(app.id)) continue;
                } else if (m_activeCategory == "Linux Apps") {
                    if (!app.id.startsWith("linux:") && !app.id.startsWith("termux:")) continue;
                } else if (m_activeCategory == "T OS Apps") {
                    if (!app.id.startsWith("tapp:") && !app.id.startsWith("plugin:")) continue;
                } else if (m_activeCategory != "All Applications") {
                    if (app.category != m_activeCategory) continue;
                }
            }
            m_filteredStartApps.push_back(app);
        }

        if (m_filteredStartApps.isEmpty()) {
            auto* none = new QLabel("No applications in this view.", m_startGridContent);
            none->setAlignment(Qt::AlignCenter);
            none->setStyleSheet(QString("color: %1; font-size: 12px; padding: 36px; background: transparent;")
                                    .arg(m_theme.textSecondary()));
            m_startGridLayout->addWidget(none, 0, 0, 1, 4);
            return;
        }

        QColor acc(m_theme.effectiveAccent());
        QString hoverBg = QString("rgba(%1,%2,%3,45)").arg(acc.red()).arg(acc.green()).arg(acc.blue());
        QString hoverBd = QString("rgba(%1,%2,%3,175)").arg(acc.red()).arg(acc.green()).arg(acc.blue());

        const int cols = 4;
        const int tileW = m_theme.scaled(100);
        const int tileH = m_theme.scaled(98);
        const int labelW = tileW - m_theme.scaled(10);
        const int labelFontPx = m_theme.scaledFont(10);
        QFont labelFont = font();
        labelFont.setPixelSize(labelFontPx);
        labelFont.setWeight(QFont::Medium);
        QFontMetrics labelFm(labelFont);

        auto formatTileName = [&](const QString& raw) -> QString {
            if (labelFm.horizontalAdvance(raw) <= labelW) return raw;
            QStringList words = raw.split(' ', Qt::SkipEmptyParts);
            if (words.size() <= 1) {
                return labelFm.elidedText(raw, Qt::ElideRight, labelW);
            }
            QString line1, line2;
            int idx = 0;
            while (idx < words.size()) {
                QString cand = line1.isEmpty() ? words[idx] : (line1 + " " + words[idx]);
                if (!line1.isEmpty() && labelFm.horizontalAdvance(cand) > labelW) break;
                line1 = cand;
                ++idx;
            }
            if (labelFm.horizontalAdvance(line1) > labelW) {
                line1 = labelFm.elidedText(line1, Qt::ElideRight, labelW);
            }
            if (idx < words.size()) {
                line2 = words.mid(idx).join(' ');
                if (labelFm.horizontalAdvance(line2) > labelW) {
                    line2 = labelFm.elidedText(line2, Qt::ElideRight, labelW);
                }
                return line1 + "\n" + line2;
            }
            return line1;
        };

        for (int i = 0; i < m_filteredStartApps.size(); ++i) {
            const AppSpec& app = m_filteredStartApps[i];
            auto* tile = new QPushButton(m_startGridContent);
            tile->setCursor(Qt::PointingHandCursor);
            tile->setToolTip(app.name);
            tile->setFixedSize(tileW, tileH);
            tile->setStyleSheet(QString(
                "QPushButton { background: transparent; border: 1px solid transparent; border-radius: 9px; }"
                "QPushButton:hover { background: %1; border-color: %2; }")
                .arg(hoverBg, hoverBd));

            auto* tl = new QVBoxLayout(tile);
            tl->setContentsMargins(5, 8, 5, 6);
            tl->setSpacing(5);
            tl->setAlignment(Qt::AlignTop | Qt::AlignHCenter);

            auto badge = appBadgeStyle(app.id);
            QString bTxt = app.icon.isEmpty() ? badge.first : app.icon;
            QString bCol = app.badgeColor.isEmpty() ? badge.second : app.badgeColor;
            int icoPx = m_theme.scaled(42);
            auto* iconBox = new QLabel(tile);
            iconBox->setFixedSize(icoPx, icoPx);
            iconBox->setAlignment(Qt::AlignCenter);
            iconBox->setAttribute(Qt::WA_TransparentForMouseEvents);
            iconBox->setStyleSheet("background: transparent; border: none;");
            QPixmap customPm;
            QString resolvedIco = resolveAppIconPath(app.id);
            if (!resolvedIco.isEmpty()) {
                QPixmap loaded(resolvedIco);
                if (loaded.isNull()) loaded = QIcon(resolvedIco).pixmap(icoPx, icoPx);
                if (!loaded.isNull()) {
                    customPm = loaded.scaled(icoPx, icoPx, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                }
            }
            iconBox->setPixmap(!customPm.isNull()
                ? customPm
                : OSIcons::pixmap(app.id, icoPx, m_theme.darkMode, QColor(m_theme.effectiveAccent()), bTxt, bCol));

            auto* nameLbl = new QLabel(formatTileName(app.name), tile);
            nameLbl->setFont(labelFont);
            nameLbl->setFixedWidth(labelW);
            nameLbl->setFixedHeight(m_theme.scaled(32));
            nameLbl->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
            nameLbl->setWordWrap(false);
            nameLbl->setAttribute(Qt::WA_TransparentForMouseEvents);
            nameLbl->setStyleSheet(QString(
                "color: %1; font-size: %2px; font-weight: 500; background: transparent;")
                .arg(m_theme.textPrimary()).arg(labelFontPx));

            tl->addWidget(iconBox, 0, Qt::AlignHCenter);
            tl->addWidget(nameLbl, 0, Qt::AlignHCenter);

            connect(tile, &QPushButton::clicked, this, [this, app]() {
                closeStartMenu();
                launchApp(app);
            });

            tile->setContextMenuPolicy(Qt::CustomContextMenu);
            connect(tile, &QPushButton::customContextMenuRequested, this, [this, tile, app](const QPoint& pos) {
                QMenu menu(this);
                menu.setStyleSheet(desktopMenuStyle());
                bool isFav = m_favorites.contains(app.id);
                QAction* actFav = menu.addAction(isFav ? "Remove from Favorites" : "Pin to Favorites");
                QAction* actDesk = nullptr;
                if (app.id.startsWith("linux:")) {
                    bool pinned = m_pinnedLinuxApps.contains(app.id);
                    actDesk = menu.addAction(pinned ? "Remove from Desktop" : "Pin to Desktop");
                } else if (app.id.startsWith("termux:")) {
                    bool pinned = m_pinnedTermuxApps.contains(app.id);
                    actDesk = menu.addAction(pinned ? "Remove from Desktop" : "Pin to Desktop");
                } else if (app.id.startsWith("tapp:")) {
                    bool pinned = m_pinnedTApps.contains(app.id);
                    actDesk = menu.addAction(pinned ? "Remove from Desktop" : "Pin to Desktop");
                } else if (!app.id.startsWith("plugin:")) {
                    bool hidden = m_hiddenApps.contains(app.id);
                    actDesk = menu.addAction(hidden ? "Show on Desktop" : "Hide from Desktop");
                }
                menu.addSeparator();
                QAction* actMore = menu.addAction("More Settings...");
                QAction* chosen = menu.exec(tile->mapToGlobal(pos));
                if (chosen == actFav) {
                    if (isFav) m_favorites.remove(app.id);
                    else m_favorites.insert(app.id);
                    scheduleSaveConfig();
                    rebuildKickoffGrid(m_startSearch ? m_startSearch->text() : "");
                } else if (actDesk && chosen == actDesk) {
                    if (app.id.startsWith("linux:")) {
                        if (m_pinnedLinuxApps.contains(app.id)) m_pinnedLinuxApps.remove(app.id);
                        else m_pinnedLinuxApps.insert(app.id);
                    } else if (app.id.startsWith("termux:")) {
                        if (m_pinnedTermuxApps.contains(app.id)) m_pinnedTermuxApps.remove(app.id);
                        else m_pinnedTermuxApps.insert(app.id);
                    } else if (app.id.startsWith("tapp:")) {
                        if (m_pinnedTApps.contains(app.id)) m_pinnedTApps.remove(app.id);
                        else m_pinnedTApps.insert(app.id);
                    } else {
                        if (m_hiddenApps.contains(app.id)) m_hiddenApps.remove(app.id);
                        else m_hiddenApps.insert(app.id);
                    }
                    rebuildDesktopIcons();
                    scheduleSaveConfig();
                } else if (chosen == actMore) {
                    closeStartMenu();
                    openAppSettingsDialog(app);
                }
            });

            m_startGridLayout->addWidget(tile, i / cols, i % cols, Qt::AlignTop | Qt::AlignLeft);
        }
    }

    void buildPlacesGrid() {
        QList<QPair<QString, QPair<QString, std::function<void()>>>> places = {
            {"Home (TOS)",  {"HM", [this]() { launchApp(findAppSpec("file_manager")); }}},
            {"Desktop",     {"DK", [this]() { launchApp(findAppSpec("file_manager")); }}},
            {"Installer",   {"PKG", [this]() { launchApp(findAppSpec("installer")); }}},
            {"Wallpaper",   {"WP", [this]() { chooseWallpaper(); }}},
            {"Area Snip",   {"SN", [this]() { startRegionScreenshot(); }}},
            {"Screenshot",  {"SC", [this]() { takeDesktopScreenshot(); }}},
            {"Settings",    {"CFG", [this]() { launchApp(findAppSpec("settings")); }}}
        };

        QColor acc(m_theme.effectiveAccent());
        QString hoverBg = QString("rgba(%1,%2,%3,45)").arg(acc.red()).arg(acc.green()).arg(acc.blue());
        QString hoverBd = QString("rgba(%1,%2,%3,175)").arg(acc.red()).arg(acc.green()).arg(acc.blue());

        const int cols = 3;
        for (int i = 0; i < places.size(); ++i) {
            const auto& item = places[i];
            auto* tile = new QPushButton(m_startGridContent);
            tile->setCursor(Qt::PointingHandCursor);
            tile->setFixedSize(m_theme.scaled(124), m_theme.scaled(88));
            tile->setStyleSheet(QString(
                "QPushButton { background: transparent; border: 1px solid transparent; border-radius: 9px; }"
                "QPushButton:hover { background: %1; border-color: %2; }")
                .arg(hoverBg, hoverBd));

            auto* tl = new QVBoxLayout(tile);
            tl->setAlignment(Qt::AlignCenter);
            tl->setSpacing(6);

            auto* b = new QLabel(item.second.first, tile);
            b->setFixedSize(m_theme.scaled(38), m_theme.scaled(32));
            b->setAlignment(Qt::AlignCenter);
            b->setAttribute(Qt::WA_TransparentForMouseEvents);
            b->setStyleSheet(QString("background: %1; color: %2; border-radius: 8px; font-size: 11px; font-weight: 700;")
                .arg(m_theme.surfaceElevated(), m_theme.textPrimary()));

            auto* l = new QLabel(item.first, tile);
            l->setAlignment(Qt::AlignCenter);
            l->setAttribute(Qt::WA_TransparentForMouseEvents);
            l->setStyleSheet(QString("color: %1; font-size: 11px; font-weight: 500; background: transparent;").arg(m_theme.textPrimary()));

            tl->addWidget(b, 0, Qt::AlignCenter);
            tl->addWidget(l, 0, Qt::AlignCenter);

            auto fn = item.second.second;
            connect(tile, &QPushButton::clicked, this, [this, fn]() {
                closeStartMenu();
                fn();
            });
            m_startGridLayout->addWidget(tile, i / cols, i % cols, Qt::AlignTop | Qt::AlignLeft);
        }
    }

    void updateLauncherFooterTabs() {
        auto styleTab = [&](QPushButton* btn, bool active) {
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
        if (m_smTabApps) styleTab(m_smTabApps, !m_launcherPlacesMode);
        if (m_smTabPlaces) styleTab(m_smTabPlaces, m_launcherPlacesMode);
    }

    QString queryActiveNetwork() const {
        QProcess p;
        p.start("nmcli", {"-t", "-f", "NAME,TYPE", "connection", "show", "--active"});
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

    void refreshControlCenter() {
        if (!m_controlPopup) return;
        m_netLabel->setText("Network: " + queryActiveNetwork());

        int vol = tos_get_volume();
        m_volSlider->blockSignals(true);
        m_volSlider->setValue(vol >= 0 ? vol : 50);
        m_volVal->setText(vol >= 0 ? QString::number(vol) + "%" : "N/A");
        m_volSlider->blockSignals(false);

        int bri = tos_get_brightness();
        m_briSlider->blockSignals(true);
        m_briSlider->setEnabled(bri >= 0);
        m_briSlider->setValue(bri >= 0 ? bri : 100);
        m_briVal->setText(bri >= 0 ? QString::number(bri) + "%" : "N/A");
        m_briSlider->blockSignals(false);
    }

    static QStringList splitNmcliEscaped(const QString& line) {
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

    void openWifiManager() {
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
            QProcess rp;
            rp.start("nmcli", {"radio", "wifi"});
            if (rp.waitForFinished(500)) {
                return QString::fromUtf8(rp.readAllStandardOutput()).trimmed().toLower();
            }
            return {};
        };

        auto connectToWifi = [this, safeWin, safeActive, safeStatus, scanFn](const QString& ssid, const QString& security) {
            if (!safeWin || ssid.isEmpty()) return;

            bool hasSavedProfile = false;
            {
                QProcess chk;
                chk.start("nmcli", {"-t", "-f", "NAME", "connection", "show"});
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
            cp->start("nmcli", args);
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
            QString cur = queryRadioState();
            QString next = (cur == "enabled") ? "off" : "on";
            QProcess::execute("nmcli", {"radio", "wifi", next});
            if (safeStatus) safeStatus->setText(next == "on" ? "Wi-Fi enabled. Scanning..." : "Wi-Fi turned off.");
            QTimer::singleShot(450, win, [scanFn, next]() {
                if (*scanFn) (*scanFn)(next == "on");
            });
        });
        connect(btnDisc, &QPushButton::clicked, win, [this, safeActive, safeStatus, scanFn]() {
            QProcess p;
            p.start("nmcli", {"-t", "-f", "DEVICE,TYPE,STATE", "device"});
            if (p.waitForFinished(600)) {
                for (const QString& line : QString::fromUtf8(p.readAllStandardOutput()).split('\n', Qt::SkipEmptyParts)) {
                    QStringList c = line.split(':');
                    if (c.size() >= 3 && c[1] == "wifi" && c[2] == "connected") {
                        QProcess::execute("nmcli", {"device", "disconnect", c[0]});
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


    void refreshAccountBadge() {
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

    void showLoginScreen(const QString& preselectUser = "") {
        closeStartMenu();
        if (m_controlPopupOpen) { m_controlPopupOpen = false; m_controlPopup->hide(); }
        if (!m_loginOverlay) return;
        reclaimX11Focus(this);
        m_loginOverlay->present(m_accounts, m_theme, preselectUser);
    }

    void switchAccountTo(const QString& username) {
        int idx = m_accounts.indexOf(username);
        if (idx < 0) return;
        const OSAccount& target = m_accounts.accounts[idx];
        if (target.hasPassword()) {
            showLoginScreen(target.username);
            return;
        }
        m_accounts.activeUsername = target.username;
        m_accounts.save();
        refreshAccountBadge();
        showCaptureToast(QPixmap(), "Switched Account", "Signed in as " + target.displayName);
    }

    void closeUserSwitchMenu() {
        m_userSwitchOpen = false;
        if (m_userSwitchPopup) m_userSwitchPopup->hide();
        if (m_smUserCaret) m_smUserCaret->setText("▾");
    }

    void openAccountSwitcherMenu() {
        if (!m_startMenu || !m_smUserBtn) return;

        if (m_userSwitchOpen) {
            closeUserSwitchMenu();
            return;
        }

        if (!m_userSwitchPopup) {
            m_userSwitchPopup = new QFrame(m_startMenu);
            m_userSwitchPopup->setObjectName("UserSwitchPopup");
            m_userSwitchLayout = new QVBoxLayout(m_userSwitchPopup);
            m_userSwitchLayout->setContentsMargins(8, 8, 8, 8);
            m_userSwitchLayout->setSpacing(4);
        }

        QLayoutItem* item;
        while ((item = m_userSwitchLayout->takeAt(0)) != nullptr) {
            if (item->widget()) item->widget()->deleteLater();
            delete item;
        }

        m_userSwitchPopup->setStyleSheet(QString(
            "QFrame#UserSwitchPopup { background: %1; border: 1px solid %2; border-radius: 9px; }")
            .arg(m_theme.darkMode ? "#1c1e26" : "#ffffff", m_theme.borderHex()));

        QString rowBtnCss = QString(
            "QPushButton { background: transparent; color: %1; border: 1px solid transparent; border-radius: 6px; "
            "padding: 6px 10px; text-align: left; font-size: 12px; font-weight: 500; }"
            "QPushButton:hover { background: %2; border-color: %3; }")
            .arg(m_theme.textPrimary(), m_theme.hoverOverlay(), m_theme.effectiveAccent());

        OSAccount cur = m_accounts.activeAccount();

        auto* curBtn = new QPushButton(QString("%1 (@%2)  ·  Active").arg(cur.displayName, cur.username), m_userSwitchPopup);
        curBtn->setCursor(Qt::PointingHandCursor);
        curBtn->setStyleSheet(QString(
            "QPushButton { background: %1; color: %2; border: none; border-radius: 6px; "
            "padding: 6px 10px; text-align: left; font-size: 12px; font-weight: 600; }")
            .arg(m_theme.hoverOverlay(), m_theme.textPrimary()));
        connect(curBtn, &QPushButton::clicked, this, [this]() { closeUserSwitchMenu(); });
        m_userSwitchLayout->addWidget(curBtn);

        for (const OSAccount& acc : m_accounts.accounts) {
            if (acc.username.compare(cur.username, Qt::CaseInsensitive) == 0) continue;
            QString label = acc.displayName + " (@" + acc.username + ")"
                          + (acc.hasPassword() ? "  [Locked]" : "");
            auto* b = new QPushButton(label, m_userSwitchPopup);
            b->setCursor(Qt::PointingHandCursor);
            b->setStyleSheet(rowBtnCss);
            QString targetU = acc.username;
            connect(b, &QPushButton::clicked, this, [this, targetU]() {
                closeUserSwitchMenu();
                closeStartMenu();
                switchAccountTo(targetU);
            });
            m_userSwitchLayout->addWidget(b);
        }

        auto* sep = new QFrame(m_userSwitchPopup);
        sep->setFixedHeight(1);
        sep->setStyleSheet(QString("background: %1;").arg(m_theme.borderHex()));
        m_userSwitchLayout->addWidget(sep);

        auto* btnLock = new QPushButton("Lock Screen", m_userSwitchPopup);
        auto* btnOut  = new QPushButton("Sign Out", m_userSwitchPopup);
        for (auto* b : {btnLock, btnOut}) {
            b->setCursor(Qt::PointingHandCursor);
            b->setStyleSheet(rowBtnCss);
            m_userSwitchLayout->addWidget(b);
        }
        connect(btnLock, &QPushButton::clicked, this, [this]() {
            closeUserSwitchMenu();
            showLoginScreen(m_accounts.activeAccount().username);
        });
        connect(btnOut, &QPushButton::clicked, this, [this]() {
            closeUserSwitchMenu();
            showLoginScreen();
        });

        m_userSwitchPopup->setMinimumWidth(m_theme.scaled(220));
        m_userSwitchPopup->adjustSize();

        QPoint posInMenu = m_smUserBtn->mapTo(m_startMenu, QPoint(0, m_smUserBtn->height() + 4));
        int maxX = qMax(8, m_startMenu->width() - m_userSwitchPopup->width() - 8);
        int maxY = qMax(8, m_startMenu->height() - m_userSwitchPopup->height() - 8);
        m_userSwitchPopup->move(qBound(8, posInMenu.x(), maxX), qBound(8, posInMenu.y(), maxY));

        m_userSwitchOpen = true;
        if (m_smUserCaret) m_smUserCaret->setText("▴");
        m_userSwitchPopup->show();
        m_userSwitchPopup->raise();
    }

    void toggleControlPopup() {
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

    QString activeDesktopDir() const {
        QString dir = QDir(OSPath::activeHome(m_theme.sandboxMode)).filePath("Desktop");
        QDir().mkpath(dir);
        return QDir::cleanPath(dir);
    }

    int gridMargin() const { return m_theme.scaled(20); }
    int gridCellW() const { return m_theme.scaled(m_theme.iconSize) + m_theme.scaled(14); }
    int gridCellH() const { return qRound(m_theme.scaled(m_theme.iconSize) * 0.96) + m_theme.scaled(14); }

    int gridMaxCols() const {
        int w = (m_desktop && m_desktop->width() > 200) ? m_desktop->width() : width();
        return qMax(1, (w - gridMargin() * 2) / qMax(1, gridCellW()));
    }

    int gridMaxRows() const {
        int h = (m_desktop && m_desktop->height() > 200) ? (m_desktop->height() - currentTaskbarH()) : qMax(400, height() - 60);
        return qMax(1, (h - gridMargin() * 2) / qMax(1, gridCellH()));
    }

    QPoint gridToPixel(const QPoint& cell) const {
        return QPoint(gridMargin() + cell.x() * gridCellW(),
                      gridMargin() + cell.y() * gridCellH());
    }

    QPoint pixelToGrid(const QPoint& px) const {
        int c = qBound(0, qRound(double(px.x() - gridMargin()) / qMax(1, gridCellW())), gridMaxCols() - 1);
        int r = qBound(0, qRound(double(px.y() - gridMargin()) / qMax(1, gridCellH())), gridMaxRows() - 1);
        return QPoint(c, r);
    }

    QString iconKeyAtCell(const QPoint& cell, const QString& ignoreKey = "") const {
        for (auto* icon : m_desktopIcons) {
            if (icon->key() == ignoreKey) continue;
            if (m_iconGridPos.value(icon->key(), QPoint(-1, -1)) == cell) return icon->key();
        }
        return {};
    }

    QPoint findFreeCell(const QString& ignoreKey = "") const {
        int rows = gridMaxRows();
        for (int c = 0; c < 40; ++c) {
            for (int r = 0; r < rows; ++r) {
                QPoint candidate(c, r);
                if (iconKeyAtCell(candidate, ignoreKey).isEmpty()) return candidate;
            }
        }
        return QPoint(0, 0);
    }

    QString desktopMenuStyle() const {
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

    void restackDesktopLayer() {
        for (auto* icon : m_desktopIcons) icon->lower();
        if (m_wallpaperLabel) m_wallpaperLabel->lower();
        if (m_taskbar) m_taskbar->raise();
        if (m_perfHud && m_perfHud->isVisible()) m_perfHud->raise();
        if (m_startMenu && m_startMenuOpen) m_startMenu->raise();
        if (m_controlPopup && m_controlPopupOpen) m_controlPopup->raise();
    }

    void syncDesktopWatcher() {
        QString target = activeDesktopDir();
        if (m_watchedDesktopDir == target) return;
        if (!m_desktopWatcher->directories().isEmpty()) {
            m_desktopWatcher->removePaths(m_desktopWatcher->directories());
        }
        m_watchedDesktopDir = target;
        m_desktopWatcher->addPath(target);
    }

    void handleIconDropped(DesktopAppIcon* icon, const QPoint& droppedPx) {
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

    void layoutDesktopIcons() {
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

    void autoArrangeDesktopIcons() {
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

    void clearDesktopSelection() {
        m_selectedKeys.clear();
        for (auto* icon : m_desktopIcons) icon->setSelected(false);
    }

    void selectAllDesktopIcons() {
        m_selectedKeys.clear();
        for (auto* icon : m_desktopIcons) {
            m_selectedKeys.insert(icon->key());
            icon->setSelected(true);
        }
    }

    void toggleDesktopIconSelection(const QString& key) {
        if (m_selectedKeys.contains(key)) m_selectedKeys.remove(key);
        else m_selectedKeys.insert(key);
        for (auto* icon : m_desktopIcons) {
            icon->setSelected(m_selectedKeys.contains(icon->key()));
        }
    }

    void updateDesktopSelectionRect(const QRect& selRect, bool additive) {
        if (!additive) m_selectedKeys.clear();
        for (auto* icon : m_desktopIcons) {
            bool hit = icon->isVisible() && icon->geometry().intersects(selRect);
            if (hit) m_selectedKeys.insert(icon->key());
            icon->setSelected(m_selectedKeys.contains(icon->key()));
        }
    }

    QStringList selectedDesktopFilePaths() const {
        QStringList paths;
        for (const QString& key : m_selectedKeys) {
            if (m_fileIconPaths.contains(key)) {
                paths.push_back(m_fileIconPaths.value(key));
            }
        }
        return paths;
    }

    void copySelectedDesktopFiles(bool cut) {
        QStringList paths = selectedDesktopFilePaths();
        if (paths.isEmpty()) return;
        OSClipboard::copyPaths(paths, cut);
    }

    void deleteSelectedDesktopFiles() {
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

    void rebuildDesktopIcons() {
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
            iconWidget->onContextMenu = [this, app](const QPoint& globalPos) {
                closeStartMenu();
                QMenu menu(this);
                menu.setStyleSheet(desktopMenuStyle());
                QAction* actOpen = menu.addAction("Open " + app.name);
                QAction* actMore = menu.addAction("More Settings...");
                menu.addSeparator();
                QAction* actRemove = menu.addAction("Remove from Desktop");
                QAction* chosen = menu.exec(globalPos);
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
            iconWidget->onClicked = [this, appId]() {
                closeStartMenu();
                clearDesktopSelection();
                launchApp(findAppSpec(appId));
            };
            iconWidget->onDropped = [this, iconWidget](const QPoint& pt) { handleIconDropped(iconWidget, pt); };
            iconWidget->onContextMenu = [this, m, appId](const QPoint& globalPos) {
                closeStartMenu();
                QMenu menu(this);
                menu.setStyleSheet(desktopMenuStyle());
                QAction* actOpen = menu.addAction("Open " + m.name);
                QAction* actMore = menu.addAction("More Settings...");
                menu.addSeparator();
                QAction* actUnpin = menu.addAction("Unpin from Desktop");
                QAction* chosen = menu.exec(globalPos);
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
            iconWidget->onClicked = [this, appId]() {
                closeStartMenu();
                clearDesktopSelection();
                launchApp(findAppSpec(appId));
            };
            iconWidget->onDropped = [this, iconWidget](const QPoint& pt) { handleIconDropped(iconWidget, pt); };
            iconWidget->onContextMenu = [this, m, appId](const QPoint& globalPos) {
                closeStartMenu();
                QMenu menu(this);
                menu.setStyleSheet(desktopMenuStyle());
                QAction* actOpen = menu.addAction("Open " + m.name);
                QAction* actMore = menu.addAction("More Settings...");
                menu.addSeparator();
                QAction* actUnpin = menu.addAction("Unpin from Desktop");
                QAction* chosen = menu.exec(globalPos);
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
            iconWidget->onClicked = [this, appId]() {
                closeStartMenu();
                launchApp(findAppSpec(appId));
            };
            iconWidget->onDropped = [this, iconWidget](const QPoint& pt) { handleIconDropped(iconWidget, pt); };
            iconWidget->onContextMenu = [this, m, appId](const QPoint& globalPos) {
                closeStartMenu();
                QMenu menu(this);
                menu.setStyleSheet(desktopMenuStyle());
                QAction* actOpen = menu.addAction("Open " + m.name);
                QAction* actMore = menu.addAction("More Settings...");
                menu.addSeparator();
                QAction* actUnpin = menu.addAction("Unpin from Desktop");
                QAction* chosen = menu.exec(globalPos);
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
            iconWidget->onContextMenu = [this, fullPath, key](const QPoint& globalPos) {
                closeStartMenu();
                showDesktopFileMenu(fullPath, key, globalPos);
            };
            m_desktopIcons.push_back(iconWidget);
        }

        layoutDesktopIcons();
        restackDesktopLayer();
    }

    void openDesktopPath(const QString& target) {
        QFileInfo info(target);
        if (!info.exists()) { rebuildDesktopIcons(); return; }
        if (info.isDir()) { launchApp(findAppSpec("file_manager")); return; }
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

    void createDesktopFile(const QString& defaultExt, const QString& defaultName, const QString& templateText = "") {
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

    void createDesktopFolder() {
        bool ok = false;
        QString name = QInputDialog::getText(nullptr, "New Desktop Folder", "Folder name:", QLineEdit::Normal, "", &ok);
        name = name.trimmed();
        if (!ok || name.isEmpty() || name.contains('/')) return;
        if (QDir(activeDesktopDir()).mkdir(name)) rebuildDesktopIcons();
    }

    void pasteToDesktop() {
        QString err;
        int n = OSClipboard::pasteInto(activeDesktopDir(), m_theme.sandboxMode, &err);
        if (!err.isEmpty()) QMessageBox::warning(nullptr, "Paste", err);
        if (n > 0) rebuildDesktopIcons();
    }

    void showDesktopFileMenu(const QString& fullPath, const QString& key, const QPoint& globalPos) {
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

    static QPixmap blurPixmap(const QPixmap& src, int radius) {
        if (src.isNull() || radius <= 0) return src;
        QSize smallSize(qMax(1, src.width() / 4), qMax(1, src.height() / 4));
        QPixmap small = src.scaled(smallSize, Qt::IgnoreAspectRatio, Qt::FastTransformation);

        QGraphicsScene scene;
        QGraphicsPixmapItem item(small);
        auto* blur = new QGraphicsBlurEffect();
        blur->setBlurRadius(radius / 4.0);
        blur->setBlurHints(QGraphicsBlurEffect::PerformanceHint);
        item.setGraphicsEffect(blur);
        scene.addItem(&item);

        QPixmap result(smallSize);
        result.fill(Qt::transparent);
        QPainter painter(&result);
        scene.render(&painter, QRectF(), QRectF(0, 0, smallSize.width(), smallSize.height()));
        painter.end();

        return result.scaled(src.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }

    QString currentBaseKey() const {
        return QString("%1|%2|%3").arg(m_theme.darkMode ? 1 : 0)
                                  .arg(m_theme.backdropPreset)
                                  .arg(m_theme.wallpaperPath);
    }

    void rebuildBlurredBackdrop() {
        m_memCacheCleared = false;
        if (!m_theme.glassEnabled || m_theme.hibernateMode) {
            m_blurredBackdrop = QPixmap();
            m_lastBlurRadius = -1;
        } else if (!m_renderedBackdrop.isNull()) {
            m_blurredBackdrop = blurPixmap(m_renderedBackdrop, m_theme.glassBlur);
            m_lastBlurRadius = m_theme.glassBlur;
        }
        for (OSWindow* w : m_windows) {
            if (w->isVisible()) w->update();
        }
        if (m_taskbar) m_taskbar->update();
        if (m_startMenu && m_startMenu->isVisible()) m_startMenu->update();
        if (m_controlPopup && m_controlPopup->isVisible()) m_controlPopup->update();
    }

    void rebuildBackdrops(bool deferBlur = false) {
        if (!m_desktop || m_desktop->width() <= 0 || m_desktop->height() <= 0) return;
        QSize sz = m_desktop->size();
        QString baseKey = currentBaseKey();

        bool needsBaseRebuild = (sz != m_lastBackdropSize || baseKey != m_lastBaseKey || m_renderedBackdrop.isNull());
        if (needsBaseRebuild) {
            m_lastBackdropSize = sz;
            m_lastBaseKey = baseKey;

            if (m_theme.backdropPreset == "image" && !m_wallpaperRaw.isNull()) {
                QPixmap scaled = m_wallpaperRaw.scaled(
                    sz, Qt::KeepAspectRatioByExpanding,
                    deferBlur ? Qt::FastTransformation : Qt::SmoothTransformation);
                int x = (scaled.width() - sz.width()) / 2;
                int y = (scaled.height() - sz.height()) / 2;
                m_renderedBackdrop = scaled.copy(x, y, sz.width(), sz.height());
            } else {
                m_renderedBackdrop = QPixmap(sz);
                QPainter p(&m_renderedBackdrop);
                p.setRenderHint(QPainter::Antialiasing);

                auto drawOrb = [&](QPointF center, qreal radius, QColor c) {
                    QRadialGradient rg(center, radius);
                    rg.setColorAt(0.0, c);
                    c.setAlpha(0);
                    rg.setColorAt(1.0, c);
                    p.setPen(Qt::NoPen);
                    p.setBrush(rg);
                    p.drawEllipse(center, radius, radius);
                };

                if (m_theme.darkMode) {
                    if (m_theme.backdropPreset == "white") m_renderedBackdrop.fill(QColor("#09090b"));
                    else if (m_theme.backdropPreset == "paper") m_renderedBackdrop.fill(QColor("#141417"));
                    else if (m_theme.backdropPreset == "mist") m_renderedBackdrop.fill(QColor("#11131f"));
                    else if (m_theme.backdropPreset == "sand") m_renderedBackdrop.fill(QColor("#1a1714"));
                    else {
                        QLinearGradient base(0, 0, sz.width(), sz.height());
                        base.setColorAt(0.0, QColor("#18181b"));
                        base.setColorAt(1.0, QColor("#09090b"));
                        p.fillRect(0, 0, sz.width(), sz.height(), base);
                        drawOrb(QPointF(sz.width() * 0.32, sz.height() * 0.34), 320, QColor(56, 189, 248, 65));
                        drawOrb(QPointF(sz.width() * 0.68, sz.height() * 0.38), 340, QColor(168, 85, 247, 65));
                        drawOrb(QPointF(sz.width() * 0.50, sz.height() * 0.72), 340, QColor(244, 63, 94, 55));
                    }
                } else {
                    if (m_theme.backdropPreset == "white") m_renderedBackdrop.fill(QColor("#ffffff"));
                    else if (m_theme.backdropPreset == "paper") m_renderedBackdrop.fill(QColor("#fafaf9"));
                    else if (m_theme.backdropPreset == "mist") m_renderedBackdrop.fill(QColor("#eef2ff"));
                    else if (m_theme.backdropPreset == "sand") m_renderedBackdrop.fill(QColor("#fef3c7"));
                    else {
                        QLinearGradient base(0, 0, sz.width(), sz.height());
                        base.setColorAt(0.0, QColor("#ffffff"));
                        base.setColorAt(1.0, QColor("#f4f4f5"));
                        p.fillRect(0, 0, sz.width(), sz.height(), base);
                        drawOrb(QPointF(sz.width() * 0.32, sz.height() * 0.34), 310, QColor(125, 211, 252, 135));
                        drawOrb(QPointF(sz.width() * 0.68, sz.height() * 0.38), 330, QColor(196, 181, 253, 125));
                        drawOrb(QPointF(sz.width() * 0.50, sz.height() * 0.72), 340, QColor(253, 186, 116, 115));
                    }
                }
            }
            m_wallpaperLabel->setPixmap(m_renderedBackdrop);
        }

        bool blurChanged = (m_theme.glassBlur != m_lastBlurRadius) || needsBaseRebuild || m_blurredBackdrop.isNull();
        if (!m_theme.glassEnabled || m_theme.hibernateMode) {
            m_blurDebounce->stop();
            m_blurredBackdrop = QPixmap();
            m_lastBlurRadius = -1;
            if (m_taskbar) m_taskbar->update();
        } else if (blurChanged) {
            if (deferBlur && !m_blurredBackdrop.isNull()) {
                m_blurDebounce->start();
            } else {
                m_blurDebounce->stop();
                rebuildBlurredBackdrop();
            }
        }
    }

    void applyCustomCursor(bool enabled) {
        if (!enabled) { unsetCursor(); return; }
        auto [pm, hotspot] = OSIcons::cursorPixmap(m_theme);
        setCursor(QCursor(pm, hotspot.x(), hotspot.y()));
    }

    void buildUI() {
        auto* central = new QWidget(this);
        setCentralWidget(central);
        auto* root = new QVBoxLayout(central);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(0);

        m_desktop = new DesktopCanvas(central);
        root->addWidget(m_desktop, 1);

        m_wallpaperLabel = new QLabel(m_desktop);
        m_wallpaperLabel->setAttribute(Qt::WA_OpaquePaintEvent, true);
        m_wallpaperLabel->lower();

        m_perfHud = new QLabel(m_desktop);
        m_perfHud->setAttribute(Qt::WA_TransparentForMouseEvents);
        m_perfHud->hide();

        m_selBoxOverlay = new SelectionBoxOverlay(m_desktop);

        m_shotFlash = new ScreenshotFlashOverlay(m_desktop);
        m_snipOverlay = new RegionSnipOverlay(this);
        m_snipOverlay->onCaptured = [this](const QPixmap& cropped, const QRect& region) {
            QApplication::clipboard()->setPixmap(cropped);
            QString fileName = "snip_" + QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss") + ".png";
            QString dest = QDir(activeDesktopDir()).filePath(fileName);
            if (m_shotFlash) m_shotFlash->trigger(region);
            if (cropped.save(dest, "PNG")) {
                rebuildDesktopIcons();
                showCaptureToast(cropped, "Area Snip Saved & Copied", dest);
            }
        };

        m_loginOverlay = new LoginOverlay(this);
        m_loginOverlay->backdropProvider = [this]() -> const QPixmap* {
            return !m_blurredBackdrop.isNull() ? &m_blurredBackdrop : &m_renderedBackdrop;
        };
        m_loginOverlay->onSignedIn = [this](const QString& username) {
            m_accounts.activeUsername = username;
            m_accounts.save();
            refreshAccountBadge();
        };
        m_loginOverlay->onRestart = [this]() { restartTOS(); };
        m_loginOverlay->onShutdown = [this]() { shutdownTOS(); };

        m_shotToast = new QFrame(m_desktop);
        m_shotToast->setObjectName("ShotToast");
        m_shotToast->hide();
        auto* stLay = new QHBoxLayout(m_shotToast);
        stLay->setContentsMargins(10, 8, 10, 8);
        stLay->setSpacing(10);

        m_shotThumb = new QLabel(m_shotToast);
        m_shotThumb->setFixedSize(84, 52);
        m_shotThumb->setStyleSheet("border-radius: 5px; background: #000000;");
        stLay->addWidget(m_shotThumb);

        auto* stText = new QVBoxLayout();
        stText->setSpacing(2);
        m_shotTitle = new QLabel("Screenshot Saved", m_shotToast);
        m_shotSub = new QLabel("", m_shotToast);
        stText->addWidget(m_shotTitle);
        stText->addWidget(m_shotSub);
        stLay->addLayout(stText);

        m_shotOpenBtn = new QPushButton("Open", m_shotToast);
        m_shotOpenBtn->setCursor(Qt::PointingHandCursor);
        connect(m_shotOpenBtn, &QPushButton::clicked, this, [this]() {
            m_shotToast->hide();
            if (!m_lastCapturePath.isEmpty()) openDesktopPath(m_lastCapturePath);
        });
        stLay->addWidget(m_shotOpenBtn);

        m_shotToastTimer = new QTimer(this);
        m_shotToastTimer->setSingleShot(true);
        connect(m_shotToastTimer, &QTimer::timeout, this, [this]() {
            if (m_shotToast) m_shotToast->hide();
        });

        m_sharePrompt = new QFrame(m_desktop);
        m_sharePrompt->setObjectName("SharePrompt");
        m_sharePrompt->setFixedWidth(360);
        m_sharePrompt->hide();
        auto* spLay = new QVBoxLayout(m_sharePrompt);
        spLay->setContentsMargins(14, 12, 14, 12);
        spLay->setSpacing(8);

        m_sharePromptTitle = new QLabel("Site wants to share your T OS screen", m_sharePrompt);
        m_sharePromptTitle->setWordWrap(true);
        spLay->addWidget(m_sharePromptTitle);

        m_sharePromptImg = new QLabel(m_sharePrompt);
        m_sharePromptImg->setFixedSize(332, 168);
        m_sharePromptImg->setAlignment(Qt::AlignCenter);
        m_sharePromptImg->setStyleSheet("background: #09090b; border-radius: 7px;");
        spLay->addWidget(m_sharePromptImg, 0, Qt::AlignCenter);

        auto* spHint = new QLabel("T OS Desktop (Window Only) · Host desktop stays private", m_sharePrompt);
        spHint->setAlignment(Qt::AlignCenter);
        spHint->setStyleSheet("color: #a1a1aa; font-size: 10px; background: transparent;");
        spLay->addWidget(spHint);

        auto* spBtnRow = new QHBoxLayout();
        spBtnRow->setSpacing(8);
        spBtnRow->addStretch();
        m_sharePromptDeny  = new QPushButton("Deny", m_sharePrompt);
        m_sharePromptAllow = new QPushButton("Share Screen", m_sharePrompt);
        m_sharePromptDeny->setCursor(Qt::PointingHandCursor);
        m_sharePromptAllow->setCursor(Qt::PointingHandCursor);
        connect(m_sharePromptDeny,  &QPushButton::clicked, this, [this]() { dismissSharePrompt(false); });
        connect(m_sharePromptAllow, &QPushButton::clicked, this, [this]() { dismissSharePrompt(true); });
        spBtnRow->addWidget(m_sharePromptDeny);
        spBtnRow->addWidget(m_sharePromptAllow);
        spLay->addLayout(spBtnRow);

        m_shareNotif = new QFrame(m_desktop);
        m_shareNotif->setObjectName("ShareNotif");
        m_shareNotif->setFixedSize(244, 174);
        m_shareNotif->hide();
        auto* snLay = new QVBoxLayout(m_shareNotif);
        snLay->setContentsMargins(8, 6, 8, 8);
        snLay->setSpacing(5);

        auto* snHdr = new QHBoxLayout();
        snHdr->setContentsMargins(0, 0, 0, 0);
        snHdr->setSpacing(6);
        auto* snDot = new QLabel(m_shareNotif);
        snDot->setFixedSize(8, 8);
        snDot->setStyleSheet("background: #10b981; border-radius: 4px;");
        m_shareNotifTitle = new QLabel("Sharing T OS", m_shareNotif);
        m_shareNotifHide = new QPushButton("Hide", m_shareNotif);
        m_shareNotifStop = new QPushButton("Stop", m_shareNotif);
        m_shareNotifHide->setCursor(Qt::PointingHandCursor);
        m_shareNotifStop->setCursor(Qt::PointingHandCursor);
        connect(m_shareNotifHide, &QPushButton::clicked, this, [this]() {
            m_shareNotifUserHidden = true;
            if (m_shareNotif) m_shareNotif->hide();
        });
        connect(m_shareNotifStop, &QPushButton::clicked, this, [this]() {
            if (m_activeShareBrowser) m_activeShareBrowser->stopScreenShare();
            m_activeShareBrowser = nullptr;
            setScreenShareOverlayActive(false, "");
        });
        snHdr->addWidget(snDot);
        snHdr->addWidget(m_shareNotifTitle, 1);
        snHdr->addWidget(m_shareNotifHide);
        snHdr->addWidget(m_shareNotifStop);
        snLay->addLayout(snHdr);

        m_shareNotifImg = new QLabel(m_shareNotif);
        m_shareNotifImg->setFixedSize(228, 128);
        m_shareNotifImg->setAlignment(Qt::AlignCenter);
        m_shareNotifImg->setStyleSheet("background: #09090b; border-radius: 6px;");
        snLay->addWidget(m_shareNotifImg, 0, Qt::AlignCenter);

        m_shareBar = new ShareFloatingBar(m_desktop);
        m_shareBar->setObjectName("ShareBar");
        m_shareBar->hide();
        auto* sbLay = new QHBoxLayout(m_shareBar);
        sbLay->setContentsMargins(10, 6, 8, 6);
        sbLay->setSpacing(8);

        auto* sbGrip = new QLabel("⋮⋮", m_shareBar);
        sbGrip->setStyleSheet("color: #71717a; font-size: 12px; font-weight: 700; background: transparent;");
        auto* sbDot = new QLabel(m_shareBar);
        sbDot->setFixedSize(8, 8);
        sbDot->setStyleSheet("background: #10b981; border-radius: 4px;");
        m_shareBarLbl = new QLabel("Sharing T OS", m_shareBar);

        m_shareBarPrevBtn = new QPushButton("Preview", m_shareBar);
        m_shareBarHideBtn = new QPushButton("Hide", m_shareBar);
        m_shareBarStopBtn = new QPushButton("Stop", m_shareBar);
        for (auto* b : {m_shareBarPrevBtn, m_shareBarHideBtn, m_shareBarStopBtn}) {
            b->setCursor(Qt::PointingHandCursor);
        }
        connect(m_shareBarPrevBtn, &QPushButton::clicked, this, [this]() {
            if (!m_shareNotif) return;
            if (m_shareNotif->isVisible()) {
                m_shareNotifUserHidden = true;
                m_shareNotif->hide();
            } else {
                m_shareNotifUserHidden = false;
                m_shareNotif->show();
                positionShareOverlays();
            }
        });
        connect(m_shareBarHideBtn, &QPushButton::clicked, this, [this]() {
            m_shareBarHidden = true;
            if (m_shareBar) m_shareBar->hide();
        });
        connect(m_shareBarStopBtn, &QPushButton::clicked, this, [this]() {
            if (m_activeShareBrowser) m_activeShareBrowser->stopScreenShare();
            m_activeShareBrowser = nullptr;
            setScreenShareOverlayActive(false, "");
        });

        sbLay->addWidget(sbGrip);
        sbLay->addWidget(sbDot);
        sbLay->addWidget(m_shareBarLbl);
        sbLay->addWidget(m_shareBarPrevBtn);
        sbLay->addWidget(m_shareBarHideBtn);
        sbLay->addWidget(m_shareBarStopBtn);

        m_taskbar = new GlassFrame(m_desktop);
        m_taskbar->sharedBackdropProvider = [this]() -> const QPixmap* { return &m_blurredBackdrop; };
        auto* tb = new QHBoxLayout(m_taskbar);
        tb->setContentsMargins(12, 4, 16, 4);
        tb->setSpacing(8);

        m_startBtn = new QPushButton("T OS", m_taskbar);
        m_startBtn->setCursor(Qt::PointingHandCursor);
        connect(m_startBtn, &QPushButton::clicked, this, &DesktopShell::toggleStartMenu);
        tb->addWidget(m_startBtn);

        auto* appStrip = new QWidget(m_taskbar);
        appStrip->setStyleSheet("background: transparent; border: none;");
        m_taskbarAppsLayout = new QHBoxLayout(appStrip);
        m_taskbarAppsLayout->setContentsMargins(4, 0, 4, 0);
        m_taskbarAppsLayout->setSpacing(6);
        m_taskbarAppsLayout->addStretch();
        tb->addWidget(appStrip, 1);

        m_hibBadge = new QLabel("HIBERNATE", m_taskbar);
        m_hibBadge->setAlignment(Qt::AlignCenter);
        m_hibBadge->hide();
        tb->addWidget(m_hibBadge);

        m_recBtn = new QPushButton("STOP 00:00", m_taskbar);
        m_recBtn->setToolTip("Stop Screen Recording (Ctrl+Shift+R)");
        m_recBtn->setCursor(Qt::PointingHandCursor);
        m_recBtn->hide();
        connect(m_recBtn, &QPushButton::clicked, this, &DesktopShell::toggleScreenRecording);
        tb->addWidget(m_recBtn);

        m_shareBtn = new QPushButton("LIVE · Share", m_taskbar);
        m_shareBtn->setToolTip("T OS screen is being shared — click to show/hide floating bar");
        m_shareBtn->setCursor(Qt::PointingHandCursor);
        m_shareBtn->hide();
        connect(m_shareBtn, &QPushButton::clicked, this, [this]() {
            if (!m_shareActive || !m_shareBar) return;
            if (m_shareBar->isVisible()) {
                m_shareBarHidden = true;
                m_shareBar->hide();
            } else {
                m_shareBarHidden = false;
                m_shareBar->show();
                positionShareOverlays();
            }
        });
        tb->addWidget(m_shareBtn);

        m_trayBtn = new QPushButton("Controls", m_taskbar);
        m_trayBtn->setCursor(Qt::PointingHandCursor);
        connect(m_trayBtn, &QPushButton::clicked, this, &DesktopShell::toggleControlPopup);
        tb->addWidget(m_trayBtn);

        m_clockLabel = new QLabel(m_taskbar);
        m_clockLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        tb->addWidget(m_clockLabel);

        m_startMenu = new GlassFrame(m_desktop);
        m_startMenu->sharedBackdropProvider = [this]() -> const QPixmap* { return &m_blurredBackdrop; };
        m_startMenu->hide();

        auto* smRoot = new QVBoxLayout(m_startMenu);
        smRoot->setContentsMargins(0, 0, 0, 0);
        smRoot->setSpacing(0);

        m_smTopBar = new QFrame(m_startMenu);
        auto* topLay = new QHBoxLayout(m_smTopBar);
        topLay->setContentsMargins(14, 10, 12, 10);
        topLay->setSpacing(10);

        m_smUserBtn = new ClickableAccountTile(m_smTopBar);
        m_smUserBtn->setObjectName("MenuUserPill");
        m_smUserBtn->setFixedHeight(36);
        auto* ubLay = new QHBoxLayout(m_smUserBtn);
        ubLay->setContentsMargins(6, 3, 10, 3);
        ubLay->setSpacing(8);

        m_smAvatar = new QLabel("U", m_smUserBtn);
        m_smAvatar->setFixedSize(28, 28);
        m_smAvatar->setAlignment(Qt::AlignCenter);
        m_smAvatar->setAttribute(Qt::WA_TransparentForMouseEvents);

        m_smUserLbl = new QLabel("T OS User", m_smUserBtn);
        m_smUserLbl->setAttribute(Qt::WA_TransparentForMouseEvents);

        m_smUserCaret = new QLabel("▾", m_smUserBtn);
        m_smUserCaret->setAttribute(Qt::WA_TransparentForMouseEvents);

        ubLay->addWidget(m_smAvatar);
        ubLay->addWidget(m_smUserLbl);
        ubLay->addWidget(m_smUserCaret);
        m_smUserBtn->onClicked = [this]() { openAccountSwitcherMenu(); };

        m_startSearch = new QLineEdit(m_smTopBar);
        m_startSearch->setPlaceholderText("Search...");
        connect(m_startSearch, &QLineEdit::textChanged, this, [this](const QString& txt) {
            if (!txt.isEmpty()) closeUserSwitchMenu();
            if (!txt.isEmpty() && m_launcherPlacesMode) {
                m_launcherPlacesMode = false;
                updateLauncherFooterTabs();
            }
            rebuildKickoffGrid(txt);
        });
        connect(m_startSearch, &QLineEdit::returnPressed, this, [this]() {
            if (!m_filteredStartApps.isEmpty()) {
                AppSpec first = m_filteredStartApps.first();
                closeStartMenu();
                launchApp(first);
            }
        });

        m_smSettingsQuick = new QPushButton("CFG", m_smTopBar);
        m_smSettingsQuick->setToolTip("System Settings");
        m_smSettingsQuick->setCursor(Qt::PointingHandCursor);
        m_smSettingsQuick->setFixedSize(34, 28);
        connect(m_smSettingsQuick, &QPushButton::clicked, this, [this]() {
            closeStartMenu();
            launchApp(findAppSpec("settings"));
        });

        m_smSnipQuick = new QPushButton("SNIP", m_smTopBar);
        m_smSnipQuick->setToolTip("Area Screenshot (Ctrl+Shift+A)");
        m_smSnipQuick->setCursor(Qt::PointingHandCursor);
        m_smSnipQuick->setFixedSize(40, 28);
        connect(m_smSnipQuick, &QPushButton::clicked, this, &DesktopShell::startRegionScreenshot);

        m_smShotQuick = new QPushButton("SC", m_smTopBar);
        m_smShotQuick->setToolTip("Full Screenshot (Ctrl+Shift+S)");
        m_smShotQuick->setCursor(Qt::PointingHandCursor);
        m_smShotQuick->setFixedSize(32, 28);
        connect(m_smShotQuick, &QPushButton::clicked, this, &DesktopShell::takeDesktopScreenshot);

        topLay->addWidget(m_smUserBtn);
        topLay->addWidget(m_startSearch, 1);
        topLay->addWidget(m_smSettingsQuick);
        topLay->addWidget(m_smSnipQuick);
        topLay->addWidget(m_smShotQuick);
        smRoot->addWidget(m_smTopBar);

        auto* bodyRow = new QHBoxLayout();
        bodyRow->setContentsMargins(0, 0, 0, 0);
        bodyRow->setSpacing(0);

        m_smCatPane = new QFrame(m_startMenu);
        m_smCatPane->setStyleSheet("background: transparent;");
        m_smCatLayout = new QVBoxLayout(m_smCatPane);
        m_smCatLayout->setContentsMargins(10, 10, 10, 10);
        m_smCatLayout->setSpacing(3);
        bodyRow->addWidget(m_smCatPane);

        m_smVertDiv = new QFrame(m_startMenu);
        m_smVertDiv->setFixedWidth(1);
        bodyRow->addWidget(m_smVertDiv);

        m_startScroll = new QScrollArea(m_startMenu);
        m_startScroll->setWidgetResizable(true);
        m_startScroll->setFrameShape(QFrame::NoFrame);
        m_startScroll->viewport()->setAutoFillBackground(false);
        m_startScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

        m_startGridContent = new QWidget(m_startScroll);
        m_startGridContent->setStyleSheet("background: transparent;");
        m_startGridLayout = new QGridLayout(m_startGridContent);
        m_startGridLayout->setContentsMargins(14, 12, 14, 12);
        m_startGridLayout->setSpacing(8);
        m_startGridLayout->setAlignment(Qt::AlignTop | Qt::AlignLeft);
        m_startScroll->setWidget(m_startGridContent);
        bodyRow->addWidget(m_startScroll, 1);

        smRoot->addLayout(bodyRow, 1);

        m_smFooter = new QFrame(m_startMenu);
        auto* footLay = new QHBoxLayout(m_smFooter);
        footLay->setContentsMargins(12, 6, 12, 6);
        footLay->setSpacing(6);

        m_smTabApps   = new QPushButton("Applications", m_smFooter);
        m_smTabPlaces = new QPushButton("Places", m_smFooter);
        m_smHibernateBtn = new QPushButton("Sleep", m_smFooter);
        m_smRestartBtn   = new QPushButton("Restart", m_smFooter);
        m_quitBtn        = new QPushButton("Shut Down", m_smFooter);

        for (auto* b : {m_smTabApps, m_smTabPlaces, m_smHibernateBtn, m_smRestartBtn, m_quitBtn}) {
            b->setCursor(Qt::PointingHandCursor);
        }

        connect(m_smTabApps, &QPushButton::clicked, this, [this]() {
            closeUserSwitchMenu();
            m_launcherPlacesMode = false;
            updateLauncherFooterTabs();
            rebuildKickoffCategories();
            rebuildKickoffGrid(m_startSearch ? m_startSearch->text() : "");
        });
        connect(m_smTabPlaces, &QPushButton::clicked, this, [this]() {
            closeUserSwitchMenu();
            m_launcherPlacesMode = true;
            updateLauncherFooterTabs();
            rebuildKickoffCategories();
            rebuildKickoffGrid("");
        });
        connect(m_smHibernateBtn, &QPushButton::clicked, this, &DesktopShell::suspendOrHibernate);
        connect(m_smRestartBtn, &QPushButton::clicked, this, &DesktopShell::restartTOS);
        connect(m_quitBtn, &QPushButton::clicked, this, &DesktopShell::shutdownTOS);

        footLay->addWidget(m_smTabApps);
        footLay->addWidget(m_smTabPlaces);
        footLay->addStretch();
        footLay->addWidget(m_smHibernateBtn);
        footLay->addWidget(m_smRestartBtn);
        footLay->addWidget(m_quitBtn);
        smRoot->addWidget(m_smFooter);

        m_controlPopup = new GlassFrame(m_desktop);
        m_controlPopup->sharedBackdropProvider = [this]() -> const QPixmap* { return &m_blurredBackdrop; };
        m_controlPopup->hide();

        auto* cpLay = new QVBoxLayout(m_controlPopup);
        cpLay->setContentsMargins(14, 12, 14, 12);
        cpLay->setSpacing(10);

        auto* netRow = new QHBoxLayout();
        netRow->setSpacing(8);
        m_netLabel = new QLabel("Network: Checking...", m_controlPopup);
        m_netLabel->setStyleSheet("font-size: 12px; font-weight: 600; background: transparent;");
        m_wifiBtn = new QPushButton("Wi-Fi...", m_controlPopup);
        m_wifiBtn->setCursor(Qt::PointingHandCursor);
        connect(m_wifiBtn, &QPushButton::clicked, this, [this]() {
            if (m_controlPopupOpen) {
                m_controlPopupOpen = false;
                m_controlPopup->hide();
                updateEmbeddedX11Masks(false);
            }
            openWifiManager();
        });
        netRow->addWidget(m_netLabel, 1);
        netRow->addWidget(m_wifiBtn);
        cpLay->addLayout(netRow);

        auto addSliderRow = [&](const QString& title, int minV, QSlider*& slider, QLabel*& valLbl) {
            auto* row = new QHBoxLayout();
            auto* lbl = new QLabel(title, m_controlPopup);
            lbl->setFixedWidth(72);
            lbl->setStyleSheet("font-size: 11px; background: transparent;");
            slider = new QSlider(Qt::Horizontal, m_controlPopup);
            slider->setRange(minV, 100);
            valLbl = new QLabel("--%", m_controlPopup);
            valLbl->setFixedWidth(36);
            valLbl->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            valLbl->setStyleSheet("font-size: 11px; background: transparent;");
            row->addWidget(lbl);
            row->addWidget(slider, 1);
            row->addWidget(valLbl);
            cpLay->addLayout(row);
        };

        addSliderRow("Volume", 0, m_volSlider, m_volVal);
        addSliderRow("Brightness", 5, m_briSlider, m_briVal);

        connect(m_volSlider, &QSlider::valueChanged, this, [this](int v) {
            m_volVal->setText(QString::number(v) + "%");
            tos_set_volume(v);
        });
        connect(m_briSlider, &QSlider::valueChanged, this, [this](int v) {
            m_briVal->setText(QString::number(v) + "%");
            tos_set_brightness(v);
        });

        m_desktop->onLeftClick = [this](bool ctrlHeld) {
            closeStartMenu();
            if (m_controlPopupOpen) {
                m_controlPopupOpen = false;
                m_controlPopup->hide();
            }
            if (!ctrlHeld) clearDesktopSelection();
            if (m_activeWin) {
                m_activeWin->setActiveStyle(false);
                m_activeWin = nullptr;
                refreshTaskbarStyles();
            }
            reclaimX11Focus(this);
            setFocus();
        };
        m_desktop->onDragSelect = [this](const QRect& r, bool additive) {
            if (m_selBoxOverlay) m_selBoxOverlay->updateBox(r, QColor(m_theme.effectiveAccent()));
            updateDesktopSelectionRect(r, additive);
        };
        m_desktop->onDragSelectEnd = [this]() {
            if (m_selBoxOverlay) m_selBoxOverlay->hide();
        };
        m_desktop->onResized = [this]() {
            if (m_wallpaperLabel) {
                m_wallpaperLabel->setGeometry(m_desktop->rect());
                rebuildBackdrops(true);
            }
            positionTaskbar();
            layoutDesktopIcons();
            for (OSWindow* win : m_windows) {
                if (win->isMaximized) win->setGeometry(desktopWorkArea());
            }
            updateStartMenuGeometry();
            if (m_startMenuOpen && m_startMenu) {
                m_startMenu->move(12, m_desktop->height() - currentTaskbarH() - m_startMenu->height() - 10);
            }
            if (m_controlPopupOpen && m_controlPopup) {
                m_controlPopup->move(m_desktop->width() - m_controlPopup->width() - 10,
                                     m_desktop->height() - currentTaskbarH() - m_controlPopup->height() - 10);
            }
            positionShareOverlays();
            scheduleEmbeddedX11Masks(false);
        };
        m_desktop->onRightClick = [this](QPoint globalPos) {
            closeStartMenu();
            QMenu menu(this);
            menu.setStyleSheet(desktopMenuStyle());

            QMenu* newMenu = menu.addMenu("New File");
            newMenu->setStyleSheet(desktopMenuStyle());
            connect(newMenu->addAction("Text File (.txt)"), &QAction::triggered, this, [this]() {
                createDesktopFile("txt", "notes.txt");
            });
            connect(newMenu->addAction("T OS Script (.tos)"), &QAction::triggered, this, [this]() {
                createDesktopFile("tos", "app.tos", "window \"My App\" 360 240\ntext \"Hello from T OS!\"\n");
            });
            connect(newMenu->addAction("Python Script (.py)"), &QAction::triggered, this, [this]() {
                createDesktopFile("py", "script.py", "print(\"Hello from T OS!\")\n");
            });
            connect(newMenu->addAction("C++ Source (.cpp)"), &QAction::triggered, this, [this]() {
                createDesktopFile("cpp", "main.cpp", "#include <iostream>\nint main() { std::cout << \"Hello!\\n\"; }\n");
            });

            connect(menu.addAction("New Folder"), &QAction::triggered, this, &DesktopShell::createDesktopFolder);
            QAction* actPasteDesk = menu.addAction("Paste");
            actPasteDesk->setEnabled(OSClipboard::hasFiles());
            connect(actPasteDesk, &QAction::triggered, this, &DesktopShell::pasteToDesktop);
            menu.addSeparator();

            if (!m_hiddenApps.isEmpty()) {
                QMenu* addMenu = menu.addMenu("Restore App Icon");
                addMenu->setStyleSheet(desktopMenuStyle());
                for (const auto& app : m_apps) {
                    if (!m_hiddenApps.contains(app.id)) continue;
                    connect(addMenu->addAction(app.name), &QAction::triggered, this, [this, id = app.id]() {
                        m_hiddenApps.remove(id);
                        rebuildDesktopIcons();
                        scheduleSaveConfig();
                    });
                }
            }

            connect(menu.addAction("Auto-Arrange Icons"), &QAction::triggered, this, &DesktopShell::autoArrangeDesktopIcons);
            connect(menu.addAction("Open Installer"), &QAction::triggered, this, [this]() {
                launchApp(findAppSpec("installer"));
            });
            connect(menu.addAction("Screenshot Area (Ctrl+Shift+A)"), &QAction::triggered, this, &DesktopShell::startRegionScreenshot);
            connect(menu.addAction("Take Screenshot (Ctrl+Shift+S)"), &QAction::triggered, this, &DesktopShell::takeDesktopScreenshot);
            connect(menu.addAction(m_recording ? "Stop Screen Recording" : "Record Screen (Ctrl+Shift+R)"),
                    &QAction::triggered, this, &DesktopShell::toggleScreenRecording);
            menu.addSeparator();
            connect(menu.addAction("Change Wallpaper..."), &QAction::triggered, this, &DesktopShell::chooseWallpaper);
            connect(menu.addAction("Settings"), &QAction::triggered, this, [this]() {
                launchApp(findAppSpec("settings"));
            });
            connect(menu.addAction("Toggle Fullscreen (F11)"), &QAction::triggered, this, [this]() {
                isFullScreen() ? showNormal() : showFullScreen();
            });
            menu.exec(globalPos);
        };
    }

    void applyThemeAll(bool save = true) {
        if (m_desktop) m_desktop->setTargetIntervalMs(m_theme.showPerfHud ? m_theme.frameIntervalMs() : 250);
        QString cursorKey = QString("%1|%2|%3|%4|%5|%6")
            .arg(m_theme.customCursor ? 1 : 0).arg(m_theme.darkMode ? 1 : 0)
            .arg(m_theme.cursorStyle).arg(m_theme.cursorSize)
            .arg(m_theme.cursorColorMode, m_theme.effectiveAccent());
        if (cursorKey != m_lastCursorKey) {
            m_lastCursorKey = cursorKey;
            applyCustomCursor(m_theme.customCursor);
        }
        rebuildBackdrops(true);

        QString fontKey = QString("%1|%2").arg(m_theme.fontFamily, m_theme.customFontPath);
        if (fontKey != m_lastFontKey) {
            m_lastFontKey = fontKey;
            if (!m_theme.customFontPath.isEmpty() && QFileInfo::exists(m_theme.customFontPath)) {
                QString loaded = loadCustomFontFile(m_theme.customFontPath);
                if (!loaded.isEmpty() && m_theme.fontFamily.isEmpty()) {
                    m_theme.fontFamily = loaded;
                }
            }
            QFont appFont = qApp->font();
            appFont.setFamily(m_theme.fontFamily.trimmed().isEmpty() ? m_defaultFontFamily : m_theme.fontFamily.trimmed());
            qApp->setFont(appFont);
            for (auto* icon : m_desktopIcons) icon->update();
        }

        QString appStyleKey = QString("%1|%2|%3").arg(m_theme.darkMode ? 1 : 0).arg(m_theme.accentHex, m_theme.fontFamily);
        if (appStyleKey != m_lastAppStyleKey) {
            m_lastAppStyleKey = appStyleKey;

            QPalette pal;
            if (m_theme.darkMode) {
                pal.setColor(QPalette::Window, QColor("#18181c"));
                pal.setColor(QPalette::WindowText, QColor("#f4f4f5"));
                pal.setColor(QPalette::Base, QColor("#24242b"));
                pal.setColor(QPalette::AlternateBase, QColor("#1f1f26"));
                pal.setColor(QPalette::Text, QColor("#f4f4f5"));
                pal.setColor(QPalette::Button, QColor("#27272f"));
                pal.setColor(QPalette::ButtonText, QColor("#f4f4f5"));
                pal.setColor(QPalette::PlaceholderText, QColor("#71717a"));
            } else {
                pal.setColor(QPalette::Window, QColor("#ffffff"));
                pal.setColor(QPalette::WindowText, QColor("#18181b"));
                pal.setColor(QPalette::Base, QColor("#f4f4f5"));
                pal.setColor(QPalette::AlternateBase, QColor("#fafafa"));
                pal.setColor(QPalette::Text, QColor("#18181b"));
                pal.setColor(QPalette::Button, QColor("#f4f4f5"));
                pal.setColor(QPalette::ButtonText, QColor("#18181b"));
                pal.setColor(QPalette::PlaceholderText, QColor("#71717a"));
            }
            pal.setColor(QPalette::Highlight, QColor(m_theme.effectiveAccent()));
            pal.setColor(QPalette::HighlightedText, QColor(m_theme.accentButtonText()));
            qApp->setPalette(pal);
            qApp->setStyleSheet(buildGlobalDialogStyle(m_theme));
        }

        if (m_shotToast) {
            m_shotToast->setStyleSheet(QString(
                "QFrame#ShotToast { background: %1; border: 1px solid %2; border-radius: 10px; }")
                .arg(m_theme.darkMode ? "rgba(20,20,25,238)" : "rgba(255,255,255,245)", m_theme.borderHex()));
            m_shotTitle->setStyleSheet(QString("color: %1; font-size: 12px; font-weight: 700; background: transparent;").arg(m_theme.textPrimary()));
            m_shotSub->setStyleSheet(QString("color: %1; font-size: 10px; background: transparent;").arg(m_theme.textSecondary()));
            m_shotOpenBtn->setStyleSheet(QString(
                "QPushButton { background: %1; color: %2; border: none; border-radius: 6px; padding: 5px 10px; font-size: 11px; font-weight: 600; }"
                "QPushButton:hover { background: %3; }")
                .arg(m_theme.effectiveAccent(), m_theme.accentButtonText(), m_theme.accentHoverHex()));
        }
        if (m_sharePrompt) {
            m_sharePrompt->setStyleSheet(QString(
                "QFrame#SharePrompt { background: %1; border: 1px solid %2; border-radius: 12px; }")
                .arg(m_theme.darkMode ? "rgba(18,19,25,244)" : "rgba(255,255,255,248)", m_theme.borderHex()));
            m_sharePromptTitle->setStyleSheet(QString("color: %1; font-size: 13px; font-weight: 700; background: transparent;").arg(m_theme.textPrimary()));
            m_sharePromptDeny->setStyleSheet(QString(
                "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 7px; padding: 6px 14px; font-size: 11px; font-weight: 600; }"
                "QPushButton:hover { border-color: %4; }")
                .arg(m_theme.surfaceElevated(), m_theme.textPrimary(), m_theme.borderHex(), m_theme.effectiveAccent()));
            m_sharePromptAllow->setStyleSheet(QString(
                "QPushButton { background: %1; color: %2; border: none; border-radius: 7px; padding: 6px 14px; font-size: 11px; font-weight: 700; }"
                "QPushButton:hover { background: %3; }")
                .arg(m_theme.effectiveAccent(), m_theme.accentButtonText(), m_theme.accentHoverHex()));
        }
        if (m_shareNotif) {
            m_shareNotif->setStyleSheet(QString(
                "QFrame#ShareNotif { background: %1; border: 1px solid rgba(16,185,129,165); border-radius: 10px; }")
                .arg(m_theme.darkMode ? "rgba(18,19,25,240)" : "rgba(255,255,255,245)"));
            m_shareNotifTitle->setStyleSheet(QString("color: %1; font-size: 10px; font-weight: 700; background: transparent;").arg(m_theme.textPrimary()));
            m_shareNotifHide->setStyleSheet(QString(
                "QPushButton { background: %1; color: %2; border: none; border-radius: 4px; padding: 2px 7px; font-size: 10px; font-weight: 600; }"
                "QPushButton:hover { background: %3; }")
                .arg(m_theme.hoverOverlay(), m_theme.textPrimary(), m_theme.borderHex()));
            m_shareNotifStop->setStyleSheet(
                "QPushButton { background: #dc2626; color: #ffffff; border: none; border-radius: 4px; padding: 2px 8px; font-size: 10px; font-weight: 700; }"
                "QPushButton:hover { background: #b91c1c; }");
        }
        if (m_shareBar) {
            m_shareBar->setStyleSheet(QString(
                "QFrame#ShareBar { background: %1; border: 1px solid rgba(16,185,129,185); border-radius: 11px; }")
                .arg(m_theme.darkMode ? "rgba(18,19,25,242)" : "rgba(255,255,255,246)"));
            m_shareBarLbl->setStyleSheet(QString("color: %1; font-size: 11px; font-weight: 700; background: transparent;").arg(m_theme.textPrimary()));
            QString sbSubCss = QString(
                "QPushButton { background: %1; color: %2; border: none; border-radius: 6px; padding: 4px 9px; font-size: 10px; font-weight: 600; }"
                "QPushButton:hover { background: %3; }")
                .arg(m_theme.hoverOverlay(), m_theme.textPrimary(), m_theme.borderHex());
            m_shareBarPrevBtn->setStyleSheet(sbSubCss);
            m_shareBarHideBtn->setStyleSheet(sbSubCss);
            m_shareBarStopBtn->setStyleSheet(
                "QPushButton { background: #dc2626; color: #ffffff; border: none; border-radius: 6px; padding: 4px 10px; font-size: 10px; font-weight: 700; }"
                "QPushButton:hover { background: #b91c1c; }");
        }
        updateRecordButtonStyle();

        QString iconLayoutKey = QString("%1|%2|%3|%4|%5")
            .arg(m_theme.desktopScale, 0, 'f', 2).arg(m_theme.iconSize)
            .arg(m_theme.showDesktopIcons ? 1 : 0).arg(m_theme.darkMode ? 1 : 0)
            .arg(m_theme.effectiveAccent());
        if (m_watchedDesktopDir != activeDesktopDir()) {
            m_lastIconLayoutKey = iconLayoutKey;
            syncDesktopWatcher();
            rebuildDesktopIcons();
        } else if (iconLayoutKey != m_lastIconLayoutKey) {
            m_lastIconLayoutKey = iconLayoutKey;
            layoutDesktopIcons();
        }

        m_perfHud->setStyleSheet(QString(
            "background: %1; color: %2; border: 1px solid %3; border-radius: 7px; "
            "padding: 4px 10px; font-family: monospace; font-size: 11px; font-weight: 600;")
            .arg(m_theme.darkMode ? "rgba(14,14,18,210)" : "rgba(255,255,255,220)",
                 m_theme.textPrimary(), m_theme.borderHex()));
        updatePerfHud();

        positionTaskbar();
        int tbAlpha = qBound(30, qRound((m_theme.taskbarOpacity / 100.0) * 255.0), 255);
        m_taskbar->setGlassAppearance(
            m_theme.glassEnabled && !m_theme.hibernateMode,
            m_theme.darkMode, 0, m_theme.taskbarTintColor(), Qt::transparent, false, tbAlpha);

        {
            int logoPx = m_theme.scaled(22);
            m_startBtn->setIcon(QIcon(OSIcons::tosLogoPixmap(logoPx, true)));
            m_startBtn->setIconSize(QSize(logoPx, logoPx));
            m_startBtn->setText(" T OS");
        }
        m_startBtn->setStyleSheet(QString(
            "QPushButton { background: %1; color: %2; font-weight: 700; border: none; "
            "border-radius: 8px; padding: %3px %4px %3px %5px; font-size: %6px; letter-spacing: 0.4px; }"
            "QPushButton:hover { background: %7; }")
            .arg(m_theme.effectiveAccent(), m_theme.accentButtonText())
            .arg(m_theme.scaled(4)).arg(m_theme.scaled(12)).arg(m_theme.scaled(8)).arg(m_theme.scaledFont(12))
            .arg(m_theme.accentHoverHex()));

        m_hibBadge->setVisible(m_theme.hibernateMode);
        m_hibBadge->setStyleSheet(QString(
            "background: rgba(16,185,129,40); color: #10b981; border: none; "
            "border-radius: 7px; padding: 3px 8px; font-size: %1px; font-weight: 700;")
            .arg(m_theme.scaledFont(10)));

        m_trayBtn->setStyleSheet(QString(
            "QPushButton { background: transparent; color: %1; border: none; "
            "border-radius: 7px; padding: %2px %3px; font-size: %4px; font-weight: 500; }"
            "QPushButton:hover { background: %5; }")
            .arg(m_theme.textPrimary())
            .arg(m_theme.scaled(5)).arg(m_theme.scaled(10)).arg(m_theme.scaledFont(11))
            .arg(m_theme.hoverOverlay()));

        m_clockLabel->setStyleSheet(QString("color: %1; font-size: %2px; font-weight: 500; background: transparent;")
            .arg(m_theme.textPrimary()).arg(m_theme.scaledFont(11)));
        updateClock();

        m_controlPopup->setFixedSize(m_theme.scaled(310), m_theme.scaled(152));
        if (m_wifiBtn) {
            m_wifiBtn->setStyleSheet(QString(
                "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 6px; "
                "padding: 3px 9px; font-size: %4px; font-weight: 600; }"
                "QPushButton:hover { border-color: %5; }")
                .arg(m_theme.surfaceElevated(), m_theme.textPrimary(), m_theme.borderHex())
                .arg(m_theme.scaledFont(10))
                .arg(m_theme.effectiveAccent()));
        }
        m_controlPopup->setGlassAppearance(
            m_theme.glassEnabled && !m_theme.hibernateMode, m_theme.darkMode, m_theme.cornerRadius,
            QColor(m_theme.darkMode ? "#18181b" : "#ffffff"),
            QColor(m_theme.darkMode ? "#2e2e34" : "#e4e4e7"));
        m_controlPopup->setStyleSheet(QString(
            "QLabel { color: %1; background: transparent; }"
            "QSlider::groove:horizontal { height: 6px; background: %2; border-radius: 3px; }"
            "QSlider::sub-page:horizontal { background: %3; border-radius: 3px; }"
            "QSlider::handle:horizontal { width: 14px; height: 14px; margin: -4px 0; "
            "border-radius: 7px; background: %3; border: 2px solid %4; }")
            .arg(m_theme.textPrimary(),
                 m_theme.darkMode ? "#3f3f46" : "#d4d4d8",
                 m_theme.effectiveAccent(),
                 m_theme.darkMode ? "#18181b" : "#ffffff"));

        int clampedRad = qBound(0, m_theme.cornerRadius, 20);
        int innerRad = qMax(0, clampedRad - 1);
        updateStartMenuGeometry();
        m_startMenu->setGlassAppearance(
            m_theme.glassEnabled && !m_theme.hibernateMode, m_theme.darkMode, clampedRad,
            QColor(m_theme.darkMode ? "#16181e" : "#ffffff"),
            QColor(m_theme.darkMode ? "#2c303a" : "#d4d4d8"));

        m_smCatPane->setFixedWidth(m_theme.scaled(188));
        m_smVertDiv->setStyleSheet(QString("background: %1;").arg(m_theme.borderHex()));
        m_smTopBar->setStyleSheet(QString(
            "background: %1; border-bottom: 1px solid %2; "
            "border-top-left-radius: %3px; border-top-right-radius: %3px;")
            .arg(m_theme.darkMode ? "rgba(18,20,26,140)" : "rgba(244,244,246,160)", m_theme.borderHex()).arg(innerRad));
        m_smFooter->setStyleSheet(QString(
            "background: %1; border-top: 1px solid %2; "
            "border-bottom-left-radius: %3px; border-bottom-right-radius: %3px;")
            .arg(m_theme.darkMode ? "rgba(18,20,26,155)" : "rgba(244,244,246,170)", m_theme.borderHex()).arg(innerRad));

        if (m_smUserBtn) {
            m_smUserBtn->setStyleSheet(QString(
                "QFrame#MenuUserPill { background: transparent; border: 1px solid transparent; border-radius: 9px; }"
                "QFrame#MenuUserPill:hover { background: %1; border-color: %2; }")
                .arg(m_theme.hoverOverlay(), m_theme.borderHex()));
        }
        m_smUserLbl->setStyleSheet(QString("color: %1; font-size: %2px; font-weight: 600; background: transparent;")
            .arg(m_theme.textPrimary()).arg(m_theme.scaledFont(12)));
        if (m_smUserCaret) {
            m_smUserCaret->setStyleSheet(QString("color: %1; font-size: 11px; background: transparent;").arg(m_theme.textSecondary()));
        }
        refreshAccountBadge();

        m_startSearch->setStyleSheet(QString(
            "QLineEdit { background: %1; color: %2; border: 1px solid %3; border-radius: 7px; "
            "padding: 5px 11px; font-size: %4px; }"
            "QLineEdit:focus { border: 1px solid %5; }")
            .arg(m_theme.darkMode ? "rgba(12,13,17,210)" : "#ffffff",
                 m_theme.textPrimary(), m_theme.borderHex())
            .arg(m_theme.scaledFont(12))
            .arg(m_theme.effectiveAccent()));

        QString iconBtnStyle = QString(
            "QPushButton { background: transparent; color: %1; border: 1px solid transparent; "
            "border-radius: 6px; font-size: 10px; font-weight: 700; }"
            "QPushButton:hover { background: %2; border-color: %3; color: %4; }")
            .arg(m_theme.textSecondary(), m_theme.hoverOverlay(), m_theme.borderHex(), m_theme.textPrimary());
        m_smSettingsQuick->setStyleSheet(iconBtnStyle);
        m_smSnipQuick->setStyleSheet(iconBtnStyle);
        m_smShotQuick->setStyleSheet(iconBtnStyle);

        m_startScroll->setStyleSheet(QString(
            "QScrollArea { background: transparent; border: none; }"
            "QScrollBar:vertical { width: 5px; background: transparent; }"
            "QScrollBar::handle:vertical { background: %1; border-radius: 2px; min-height: 24px; }"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }")
            .arg(m_theme.borderHex()));

        QString footActionStyle = QString(
            "QPushButton { background: transparent; color: %1; border: none; border-radius: 6px; "
            "padding: 6px 10px; font-size: %2px; font-weight: 500; }"
            "QPushButton:hover { background: %3; color: %4; }")
            .arg(m_theme.textSecondary()).arg(m_theme.scaledFont(11))
            .arg(m_theme.hoverOverlay(), m_theme.textPrimary());
        m_smHibernateBtn->setText(isStandaloneOS() ? "Sleep" : (m_theme.hibernateMode ? "Wake" : "Sleep"));
        m_smHibernateBtn->setStyleSheet(footActionStyle);
        m_smRestartBtn->setStyleSheet(footActionStyle);
        m_quitBtn->setStyleSheet(QString(
            "QPushButton { background: transparent; color: %1; border: none; border-radius: 6px; "
            "padding: 6px 10px; font-size: %2px; font-weight: 600; }"
            "QPushButton:hover { background: rgba(239,68,68,38); color: #fca5a5; }")
            .arg(m_theme.darkMode ? "#fca5a5" : "#dc2626").arg(m_theme.scaledFont(11)));

        updateLauncherFooterTabs();
        if (m_startMenuOpen) {
            rebuildKickoffCategories();
            rebuildKickoffGrid(m_startSearch ? m_startSearch->text() : "");
        }

        for (OSWindow* win : m_windows) {
            win->applyTheme(m_theme);
            if (win->isMaximized) win->setGeometry(desktopWorkArea());
        }

        refreshTaskbarStyles();
        if (save) scheduleSaveConfig();
    }

    AppSpec findAppSpec(const QString& id) const {
        for (const auto& a : allStartMenuApps()) {
            if (a.id == id) return a;
        }
        return m_apps.first();
    }

    OSWindow* spawnScriptWindow(const QString& title, int w, int h, QVBoxLayout*& outLayout,
                                const QString& badge = "TL", const QString& badgeCol = "#10b981") {
        AppSpec spec{"script", title, badge, qMax(220, w), qMax(140, h), "T OS Apps", badgeCol};
        auto* win = new OSWindow(spec, m_theme, m_desktop);
        win->sharedBackdropProvider = [this]() -> const QPixmap* { return &m_blurredBackdrop; };
        win->workAreaProvider = [this]() { return desktopWorkArea(); };

        QRect work = desktopWorkArea();
        int maxW = qMax(300, work.width() - 32);
        int maxH = qMax(200, work.height() - 32);
        if (win->width() > maxW || win->height() > maxH) {
            win->resize(qMin(win->width(), maxW), qMin(win->height(), maxH));
        }

        int off = (m_cascade++ % 6) * 24;
        int x = qBound(16, 160 + off, qMax(16, work.width() - win->width() - 16));
        int y = qBound(16, 50 + off, qMax(16, work.height() - win->height() - 16));
        win->move(x, y);

        outLayout = new QVBoxLayout(win->contentWidget());
        outLayout->setContentsMargins(14, 14, 14, 14);
        outLayout->setSpacing(10);

        auto* tbBtn = new QPushButton(spec.name);
        tbBtn->setCursor(Qt::PointingHandCursor);
        connect(tbBtn, &QPushButton::clicked, this, [this, win]() {
            closeStartMenu();
            if (win->isMinimized) win->restore();
            else if (win == m_activeWin) win->minimize();
            else win->focusWindow();
        });
        m_taskbarAppsLayout->insertWidget(m_windows.size(), tbBtn);
        m_taskbarBtns.insert(win, tbBtn);

        win->onGeometryChanged = [this](OSWindow*) { scheduleEmbeddedX11Masks(false); };
        win->onVisibilityChanged = [this](OSWindow*, bool) { updateEmbeddedX11Masks(); };
        win->onFocus = [this](OSWindow* w) {
            m_activeWin = w;
            for (OSWindow* item : m_windows) item->setActiveStyle(item == w);
            if (m_taskbar) m_taskbar->raise();
            refreshTaskbarStyles();
            updateEmbeddedX11Masks();
            reclaimX11Focus(this);
        };
        win->onMinimize = [this](OSWindow* w) {
            if (m_activeWin == w) m_activeWin = nullptr;
            refreshTaskbarStyles();
            updateEmbeddedX11Masks();
        };
        win->onClose = [this](OSWindow* w) {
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
        };

        m_windows.push_back(win);
        win->focusWindow();
        win->animateOpen();
        if (m_taskbar) m_taskbar->raise();
        return win;
    }

    void runScriptFile(const QString& filePath, const QString& badge = "TL", const QString& badgeCol = "#10b981") {
        auto outputLog = std::make_shared<QStringList>();
        auto openedWin = std::make_shared<QPointer<OSWindow>>();

        TLang::Hooks hooks;
        hooks.onPrint = [outputLog](const QString& msg) { outputLog->append(msg); };
        hooks.onOpenWindow = [this, openedWin, badge, badgeCol](const QString& title, int w, int h) -> QVBoxLayout* {
            QVBoxLayout* lay = nullptr;
            *openedWin = spawnScriptWindow(title, w, h, lay, badge, badgeCol);
            return lay;
        };
        hooks.onCloseWindow = [openedWin]() {
            if (*openedWin) (*openedWin)->closeWindow();
        };
        hooks.onLaunchApp = [this](const QString& appId) {
            launchApp(findAppSpec(appId));
        };
        hooks.onSetVolume = [](int v) { tos_set_volume(v); };
        hooks.onSetBrightness = [](int v) { tos_set_brightness(v); };

        auto vm = std::make_shared<TLang>(hooks, OSPath::sandboxRoot());
        vm->runFile(filePath);

        if (!*openedWin && !outputLog->isEmpty()) {
            QMessageBox::information(nullptr, QFileInfo(filePath).fileName(), outputLog->join("\n"));
        }
    }

    void launchTApp(const TAppManifest& m) {
        QString entryPath = QDir(m.installDir).filePath(m.entry);
        runScriptFile(entryPath, m.iconCode.isEmpty() ? m.name.left(3).toUpper() : m.iconCode,
                      m.iconColor.isEmpty() ? "#10b981" : m.iconColor);
    }

    static int ignoreX11FocusError(Display*, XErrorEvent*) { return 0; }

    void reclaimX11Focus(QWidget* targetWin = nullptr) {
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

    QSet<Window> alreadyEmbeddedX11Windows() const {
        QSet<Window> s;
        for (auto* embed : m_x11Embeds) {
            if (embed && embed->embeddedWindowId() != 0) {
                s.insert(embed->embeddedWindowId());
            }
        }
        return s;
    }

    bool isPidSharedByOtherEmbed(OSWindow* selfWin, pid_t pid) const {
        if (pid <= 1) return false;
        for (auto it = m_x11Embeds.constBegin(); it != m_x11Embeds.constEnd(); ++it) {
            if (it.key() == selfWin || !it.value()) continue;
            if (it.value()->attachedPid() == pid) return true;
        }
        return false;
    }

    void scheduleEmbeddedX11Masks(bool restack = false) {
        if (m_x11Embeds.isEmpty() || !m_desktop) return;
        if (restack) m_x11NeedRestack = true;
        if (!m_x11MaskTimer) {
            m_x11MaskTimer = new QTimer(this);
            m_x11MaskTimer->setSingleShot(true);
            m_x11MaskTimer->setInterval(16);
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

    void updateEmbeddedX11Masks(bool restack = true) {
        if (m_x11Embeds.isEmpty() || !m_desktop) return;
        const QObjectList& kids = m_desktop->children();

        if (restack) {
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

            if (win->isMinimized || !win->isVisible()) {
                embed->setEmbeddedVisible(false);
                continue;
            }
            embed->setEmbeddedVisible(true);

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

            embed->setVisibleClipRegion(vis);
        }
    }

    void startX11WindowCatcher() {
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

    void pollExternalX11Windows() {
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

    void adoptExternalX11Window(Window xid) {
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

    OSWindow* createEmbeddedX11Window(const AppSpec& spec, const AppOverrideConfig* ov = nullptr, std::function<void()> onLaunchSettled = nullptr) {
        AppSpec finalSpec = spec;
        if (ov && ov->winWidth >= 320) finalSpec.width = ov->winWidth;
        if (ov && ov->winHeight >= 240) finalSpec.height = ov->winHeight;

        auto* win = new OSWindow(finalSpec, m_theme, m_desktop);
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
                Window xid = m_x11Embeds.value(safeWin)->embeddedWindowId();
                if (xid != 0) m_knownX11Windows.insert(xid);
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
        win->onVisibilityChanged = [this, embed](OSWindow*, bool vis) {
            embed->setEmbeddedVisible(vis);
            updateEmbeddedX11Masks();
        };
        win->onGeometryChanged = [this, embed](OSWindow*) {
            if (embed) embed->syncPosition();
            scheduleEmbeddedX11Masks(false);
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

    void openFileWithCustomCommand(const QString& filePath) {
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

    static QString resolveShellBinary() {
        QString prefix = qEnvironmentVariable("PREFIX");
        if (!prefix.isEmpty()) {
            QString termuxSh = QDir(prefix).filePath("bin/sh");
            if (QFileInfo(termuxSh).isExecutable()) return termuxSh;
        }
        if (QFileInfo("/bin/sh").isExecutable()) return "/bin/sh";
        if (QFileInfo("/system/bin/sh").isExecutable()) return "/system/bin/sh";
        return "sh";
    }

    QString appLogPathFor(const QString& appId) const {
        if (appId.startsWith("linux:")) {
            return QDir(OSPath::sandboxRoot()).filePath(".appdata/" + appId.mid(6) + "/last_launch.log");
        }
        if (appId.startsWith("termux:") || appId.startsWith("x11:") || m_appOverrides.contains(appId)) {
            QString safeId = TAppPackage::sanitizeId(appId);
            return QDir(OSPath::sandboxRoot()).filePath(".appdata/" + safeId + "/last_launch.log");
        }
        return {};
    }

    std::function<void()> beginPendingX11Launch() {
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

    void launchCustomCommandApp(const AppSpec& spec, const AppOverrideConfig& ov, const QString& fileArg = "") {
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

    void runAutostartApps() {
        for (auto it = m_appOverrides.constBegin(); it != m_appOverrides.constEnd(); ++it) {
            if (it.value().autostart) {
                QString id = it.key();
                QTimer::singleShot(300, this, [this, id]() {
                    launchApp(findAppSpec(id));
                });
            }
        }
    }

    void openLaunchLogWindow(const QString& title, const QString& logPath) {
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

        auto* pathLbl = new QLabel(OSPath::toTosSpacePath(logPath), win->contentWidget());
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

    static qint64 computePathBytes(const QString& path) {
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

    static QString formatBytesShort(qint64 bytes) {
        if (bytes <= 0) return "0 B";
        const double kb = 1024.0;
        const double mb = kb * 1024.0;
        const double gb = mb * 1024.0;
        if (bytes >= gb) return QString("%1 GB").arg(bytes / gb, 0, 'f', 2);
        if (bytes >= mb) return QString("%1 MB").arg(bytes / mb, 0, 'f', 1);
        if (bytes >= kb) return QString("%1 KB").arg(qRound(bytes / kb));
        return QString("%1 B").arg(bytes);
    }

    void openAppSettingsDialog(const AppSpec& app) {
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
        auto* icoEdit = new QLineEdit(OSPath::toTosSpacePath(ov.customIconPath), body);
        icoEdit->setPlaceholderText("Optional custom icon (.png / .svg / .jpg)");
        icoEdit->setStyleSheet(inpCss);
        auto* icoPickBtn = new QPushButton("Browse...", body);
        icoPickBtn->setCursor(Qt::PointingHandCursor);
        icoPickBtn->setStyleSheet(secBtnCss);
        connect(icoPickBtn, &QPushButton::clicked, win, [this, icoEdit]() {
            QString p = pickOpenFile(m_theme, "Choose App Icon", OSPath::activeHome(m_theme.sandboxMode),
                                     "Images (*.png *.svg *.jpg *.jpeg *.webp *.ico)");
            if (!p.isEmpty()) icoEdit->setText(OSPath::toTosSpacePath(p));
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

    void scanTermuxApps() {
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

    void launchTermuxApp(const LinuxAppManifest& m, const QString& fileArg = "") {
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

    void launchLinuxApp(const LinuxAppManifest& m, const QString& fileArg = "") {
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

    void launchApp(const AppSpec& spec, const QString& initialFile = "") {
        if (m_appOverrides.contains(spec.id)) {
            const AppOverrideConfig& ov = m_appOverrides.value(spec.id);
            if (!ov.startupCommand.trimmed().isEmpty()) {
                launchCustomCommandApp(spec, ov, initialFile);
                return;
            }
        }
        if (spec.id.startsWith("linux:")) {
            QString lid = spec.id.mid(6);
            for (const auto& m : m_linuxApps) {
                if (m.id == lid) { launchLinuxApp(m, initialFile); return; }
            }
            return;
        }
        if (spec.id.startsWith("termux:")) {
            QString tid = spec.id.mid(7);
            for (const auto& m : m_termuxApps) {
                if (m.id == tid) { launchTermuxApp(m, initialFile); return; }
            }
            return;
        }
        if (spec.id.startsWith("tapp:")) {
            QString tid = spec.id.mid(5);
            for (const auto& m : m_tapps) {
                if (m.id == tid) { launchTApp(m); return; }
            }
            return;
        }

        auto* win = new OSWindow(spec, m_theme, m_desktop);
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

        if (spec.id == "file_manager") {
            auto* fm = new FileManagerWidget(win, m_theme);
            fm->onOpenMediaFile = [this](const QString& filePath) { launchApp(findAppSpec("media_viewer"), filePath); };
            fm->onOpenCodeFile = [this](const QString& filePath) { launchApp(findAppSpec("code_editor"), filePath); };
            fm->onRunScriptFile = [this](const QString& filePath) { runScriptFile(filePath); };
            fm->getOpenWithApps = [this]() { return allStartMenuApps(); };
            fm->onOpenWithApp = [this](const QString& appId, const QString& filePath) {
                launchApp(findAppSpec(appId), filePath);
            };
            fm->onOpenWithCustomCommand = [this](const QString& filePath) {
                openFileWithCustomCommand(filePath);
            };
            contentLay->addWidget(fm);
            win->onThemeChanged = [fm](const OSTheme& t) { fm->applyTheme(t); };
        } else if (spec.id == "terminal") {
            auto* term = new TerminalWidget(win, m_theme);
            term->onOpenScriptWindow = [this](const QString& title, int w, int h) -> QVBoxLayout* {
                QVBoxLayout* lay = nullptr;
                spawnScriptWindow(title, w, h, lay);
                return lay;
            };
            term->onLaunchApp = [this](const QString& appId) { launchApp(findAppSpec(appId)); };
            contentLay->addWidget(term);
            win->onThemeChanged = [term](const OSTheme& t) { term->applyTheme(t); };
        } else if (spec.id == "browser") {
            auto* br = new BrowserWidget(win, m_theme);
            QPointer<BrowserWidget> safeBr(br);
            br->onRequestScreenShare = [this](const QString& host, std::function<void(bool)> onDecision) {
                showShareRequestBanner(host, std::move(onDecision));
            };
            br->onScreenShareChanged = [this, safeBr](bool active, const QString& host) {
                if (active) {
                    m_activeShareBrowser = safeBr;
                    setScreenShareOverlayActive(true, host);
                } else if (!m_activeShareBrowser || m_activeShareBrowser == safeBr) {
                    m_activeShareBrowser = nullptr;
                    setScreenShareOverlayActive(false, "");
                }
            };
            br->onScreenShareFrame = [this](const QPixmap& frame) {
                if (m_shareNotif && m_shareNotif->isVisible() && m_shareNotifImg && !frame.isNull()) {
                    m_shareNotifImg->setPixmap(frame.scaled(m_shareNotifImg->size(), Qt::KeepAspectRatio, Qt::FastTransformation));
                }
            };
            contentLay->addWidget(br);
            win->onThemeChanged = [br](const OSTheme& t) { br->applyTheme(t); };
        } else if (spec.id == "media_viewer") {
            auto* mv = new MediaViewerWidget(win, m_theme, initialFile);
            contentLay->addWidget(mv);
            win->onThemeChanged = [mv](const OSTheme& t) { mv->applyTheme(t); };
        } else if (spec.id == "screen_recorder") {
            ScreenRecorderWidget::Hooks hooks{
                [this]() { return m_theme; },
                [this]() { return m_recording; },
                [this]() -> qint64 { return m_recording ? m_recClock.elapsed() : 0; },
                [this]() { return activeDesktopDir(); },
                [this]() { return m_recSettings; },
                [this](const RecorderSettings& s) { m_recSettings = s; },
                [this]() { startScreenRecording(); },
                [this]() { stopScreenRecording(true); },
                [this](const QString& path) { openDesktopPath(path); }
            };
            auto* rec = new ScreenRecorderWidget(win, std::move(hooks));
            contentLay->addWidget(rec);
            win->onThemeChanged = [rec](const OSTheme& t) { rec->applyTheme(t); };
        } else if (spec.id == "code_editor") {
            auto* ed = new CodeEditorWidget(win, m_theme, initialFile);
            ed->onRunScriptFile = [this](const QString& filePath) {
                runScriptFile(filePath);
            };
            ed->onOpenHtmlFile = [this](const QString& filePath) {
                QDesktopServices::openUrl(QUrl::fromLocalFile(filePath));
            };
            contentLay->addWidget(ed);
            win->onThemeChanged = [ed](const OSTheme& t) { ed->applyTheme(t); };
        } else if (spec.id == "installer") {
            InstallerWidget::Hooks hooks{
                [this]() { return m_theme; },
                [this]() { return pluginsDir(); },
                [this]() { return m_tapps; },
                [this]() { return m_linuxApps; },
                [this]() { return pluginAppSpecs(); },
                [this](const QString& appId) {
                    return appId.startsWith("linux:") ? m_pinnedLinuxApps.contains(appId) : m_pinnedTApps.contains(appId);
                },
                [this](const QString& appId, bool pinned) {
                    auto& target = appId.startsWith("linux:") ? m_pinnedLinuxApps : m_pinnedTApps;
                    if (pinned) target.insert(appId);
                    else target.remove(appId);
                    scheduleSaveConfig();
                },
                [this]() {
                    loadInstalledApps();
                    rebuildDesktopIcons();
                    if (m_startMenuOpen) {
                        rebuildKickoffCategories();
                        rebuildKickoffGrid(m_startSearch ? m_startSearch->text() : "");
                    }
                },
                [this](const QString& appId) { launchApp(findAppSpec(appId)); }
            };
            auto* inst = new InstallerWidget(win, std::move(hooks), initialFile);
            contentLay->addWidget(inst);
            win->onThemeChanged = [inst](const OSTheme& t) { inst->applyTheme(t); };
        } else if (spec.id == "cleaner") {
            auto pixmapBytes = [](const QPixmap& pm) -> qint64 {
                return pm.isNull() ? 0 : qint64(pm.width()) * pm.height() * (pm.depth() / 8);
            };
            CleanerWidget::Hooks hooks{
                [this, pixmapBytes]() -> qint64 {
                    if (m_memCacheCleared) return 0;
                    return pixmapBytes(m_blurredBackdrop) + (qint64(QPixmapCache::cacheLimit()) * 1024LL / 8);
                },
                [this, pixmapBytes]() -> qint64 {
                    if (m_memCacheCleared) return 0;
                    qint64 freed = pixmapBytes(m_blurredBackdrop) + (qint64(QPixmapCache::cacheLimit()) * 1024LL / 8);
                    QPixmapCache::clear();
                    m_blurredBackdrop = QPixmap();
                    if (m_theme.glassEnabled && !m_theme.hibernateMode) rebuildBlurredBackdrop();
                    m_memCacheCleared = true;
                    return freed;
                }
            };
            auto* cleaner = new CleanerWidget(win, m_theme, std::move(hooks));
            contentLay->addWidget(cleaner);
            win->onThemeChanged = [cleaner](const OSTheme& t) { cleaner->applyTheme(t); };
        } else if (spec.id == "settings") {
            SettingsWidget::Hooks hooks{
                [this]() { return m_theme; },
                [this](const OSTheme& updated) { m_theme = updated; applyThemeAll(true); },
                [this]() { chooseWallpaper(); },
                [this]() {
                    isFullScreen() ? showNormal() : showFullScreen();
                    m_savedFullscreen = isFullScreen();
                    scheduleSaveConfig();
                },
                [this](int w, int h) {
                    showNormal();
                    m_savedFullscreen = false;
                    m_savedWinW = w;
                    m_savedWinH = h;
                    resize(w, h);
                    scheduleSaveConfig();
                },
                [this]() { triggerHibernate(); },
                [this]() {
                    m_theme = OSTheme{};
                    m_wallpaperRaw = QPixmap();
                    m_hiddenApps.clear();
                    m_iconGridPos.clear();
                    m_watchedDesktopDir.clear();
                    applyThemeAll(true);
                },
                [this]() { return capturePerfSnapshot(); },
                [this]() { return m_accounts; },
                [this](const AccountStore& updated) {
                    m_accounts = updated;
                    m_accounts.save();
                    refreshAccountBadge();
                },
                [this](const QString& username) { switchAccountTo(username); },
                [this]() { showLoginScreen(m_accounts.activeAccount().username); }
            };
            auto* set = new SettingsWidget(win, std::move(hooks));
            if (!initialFile.isEmpty()) set->openTabByName(initialFile);
            contentLay->addWidget(set);
            win->onThemeChanged = [set](const OSTheme& t) { set->applyTheme(t); };
        } else if (spec.id == "task_manager") {
            auto* tm = new TaskManagerWidget(win, m_theme);
            tm->getTrackedPids = [this]() {
                QSet<int> pids;
                for (auto* embed : m_x11Embeds) {
                    if (embed && embed->attachedPid() > 1) pids.insert(static_cast<int>(embed->attachedPid()));
                }
                if (m_recProc && m_recProc->processId() > 1) pids.insert(static_cast<int>(m_recProc->processId()));
                return pids;
            };
            contentLay->addWidget(tm);
            win->onThemeChanged = [tm](const OSTheme& t) { tm->applyTheme(t); };
        } else if (spec.id.startsWith("plugin:")) {
            QString pid = spec.id.mid(7);
            for (int i = 0; i < m_pluginCount; ++i) {
                if (QString::fromUtf8(m_plugins[i].meta.id) == pid && m_plugins[i].create_widget) {
                    auto* w = static_cast<QWidget*>(m_plugins[i].create_widget(win->contentWidget()));
                    if (w) contentLay->addWidget(w);
                    break;
                }
            }
        }

        auto* tbBtn = new QPushButton(spec.name);
        tbBtn->setCursor(Qt::PointingHandCursor);
        connect(tbBtn, &QPushButton::clicked, this, [this, win]() {
            closeStartMenu();
            if (win->isMinimized) win->restore();
            else if (win == m_activeWin) win->minimize();
            else win->focusWindow();
        });
        m_taskbarAppsLayout->insertWidget(m_windows.size(), tbBtn);
        m_taskbarBtns.insert(win, tbBtn);

        win->onGeometryChanged = [this](OSWindow*) { scheduleEmbeddedX11Masks(false); };
        win->onVisibilityChanged = [this](OSWindow*, bool) { updateEmbeddedX11Masks(); };
        win->onFocus = [this](OSWindow* w) {
            m_activeWin = w;
            for (OSWindow* item : m_windows) item->setActiveStyle(item == w);
            if (m_taskbar) m_taskbar->raise();
            refreshTaskbarStyles();
            updateEmbeddedX11Masks();
            reclaimX11Focus(this);
        };
        win->onMinimize = [this](OSWindow* w) {
            if (m_activeWin == w) m_activeWin = nullptr;
            refreshTaskbarStyles();
            updateEmbeddedX11Masks();
        };
        win->onClose = [this](OSWindow* w) {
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
        };

        m_windows.push_back(win);
        win->focusWindow();
        win->animateOpen();
        if (m_taskbar) m_taskbar->raise();
    }

    void refreshTaskbarStyles() {
        for (OSWindow* w : m_windows) {
            QPushButton* btn = m_taskbarBtns.value(w, nullptr);
            if (!btn) continue;

            bool active = (w == m_activeWin) && !w->isMinimized;
            bool minimized = w->isMinimized;

            QString bg = active
                ? (m_theme.darkMode ? "rgba(255, 255, 255, 22)" : "rgba(24, 24, 27, 16)")
                : "transparent";
            QString fg = minimized ? m_theme.textSecondary() : m_theme.textPrimary();
            QString bottomBorder = active ? m_theme.effectiveAccent() : "transparent";

            int tbIco = m_theme.scaled(18);
            auto badge = appBadgeStyle(w->spec.id);
            QString bTxt = w->spec.icon.isEmpty() ? badge.first : w->spec.icon;
            QString bCol = w->spec.badgeColor.isEmpty() ? badge.second : w->spec.badgeColor;
            btn->setIcon(QIcon(OSIcons::pixmap(w->spec.id, tbIco, m_theme.darkMode, QColor(m_theme.effectiveAccent()), bTxt, bCol)));
            btn->setIconSize(QSize(tbIco, tbIco));
            btn->setStyleSheet(QString(
                "QPushButton { background: %1; color: %2; border: none; border-bottom: 2px solid %3; "
                "border-radius: 7px; padding: %4px %5px; font-size: %6px; font-weight: %7; }"
                "QPushButton:hover { background: %8; }")
                .arg(bg, fg, bottomBorder)
                .arg(m_theme.scaled(5)).arg(m_theme.scaled(10)).arg(m_theme.scaledFont(11))
                .arg(active ? "600" : "normal").arg(m_theme.hoverOverlay()));
        }
    }

    void toggleStartMenu() {
        if (m_startMenuOpen) { closeStartMenu(false); return; }
        if (m_controlPopupOpen) {
            m_controlPopupOpen = false;
            if (m_ctrlAnim) { m_ctrlAnim->stop(); m_ctrlAnim->deleteLater(); m_ctrlAnim = nullptr; }
            m_controlPopup->hide();
        }
        m_startMenuOpen = true;
        bool wasMidClose = (m_menuAnim != nullptr && m_startMenu->isVisible());
        if (m_menuAnim) { m_menuAnim->stop(); m_menuAnim->deleteLater(); m_menuAnim = nullptr; }

        updateStartMenuGeometry();
        m_startSearch->clear();
        rebuildKickoffCategories();
        rebuildKickoffGrid("");

        if (m_startMenu->graphicsEffect()) m_startMenu->setGraphicsEffect(nullptr);
        int tbH = currentTaskbarH();
        QPoint targetPos(12, m_desktop->height() - tbH - m_startMenu->height() - 10);
        int ms = m_theme.animMs(170);

        if (ms <= 0) {
            m_startMenu->move(targetPos);
            m_startMenu->show();
            m_startMenu->raise();
            m_startMenu->update();
            updateEmbeddedX11Masks(false);
            reclaimX11Focus(this);
            m_startSearch->setFocus();
            return;
        }

        QPoint startPos = wasMidClose ? m_startMenu->pos() : QPoint(12, targetPos.y() + 24);
        m_startMenu->move(startPos);
        m_startMenu->show();
        m_startMenu->raise();
        updateEmbeddedX11Masks(false);
        reclaimX11Focus(this);
        m_startSearch->setFocus();

        auto* posAnim = new QPropertyAnimation(m_startMenu, "pos", this);
        posAnim->setDuration(ms);
        posAnim->setStartValue(startPos);
        posAnim->setEndValue(targetPos);
        posAnim->setEasingCurve(QEasingCurve::OutQuint);
        connect(posAnim, &QPropertyAnimation::valueChanged, this, [this]() {
            scheduleEmbeddedX11Masks(false);
        });
        connect(posAnim, &QPropertyAnimation::finished, this, [this]() {
            if (m_startMenuOpen) {
                m_startMenu->update();
                updateEmbeddedX11Masks(false);
            }
        });
        m_menuAnim = posAnim;
        posAnim->start(QAbstractAnimation::DeleteWhenStopped);
    }

    void closeStartMenu(bool immediate = false) {
        if (!m_startMenuOpen) {
            if (immediate && m_startMenu && m_startMenu->isVisible()) {
                if (m_menuAnim) { m_menuAnim->stop(); m_menuAnim->deleteLater(); m_menuAnim = nullptr; }
                m_startMenu->hide();
                updateEmbeddedX11Masks();
            }
            return;
        }
        m_startMenuOpen = false;
        if (m_menuAnim) { m_menuAnim->stop(); m_menuAnim->deleteLater(); m_menuAnim = nullptr; }
        if (m_startMenu->graphicsEffect()) m_startMenu->setGraphicsEffect(nullptr);
        closeUserSwitchMenu();

        int ms = immediate ? 0 : m_theme.animMs(135);
        if (ms <= 0 || !m_startMenu->isVisible()) {
            m_startMenu->hide();
            updateEmbeddedX11Masks();
            return;
        }

        QPoint startPos = m_startMenu->pos();
        QPoint endPos(startPos.x(), startPos.y() + 24);
        auto* posAnim = new QPropertyAnimation(m_startMenu, "pos", this);
        posAnim->setDuration(ms);
        posAnim->setStartValue(startPos);
        posAnim->setEndValue(endPos);
        posAnim->setEasingCurve(QEasingCurve::InCubic);
        connect(posAnim, &QPropertyAnimation::valueChanged, this, [this]() {
            scheduleEmbeddedX11Masks(false);
        });
        connect(posAnim, &QPropertyAnimation::finished, this, [this]() {
            if (!m_startMenuOpen) {
                m_startMenu->hide();
                updateEmbeddedX11Masks(false);
            }
        });
        m_menuAnim = posAnim;
        posAnim->start(QAbstractAnimation::DeleteWhenStopped);
    }

    void chooseWallpaper() {
        QString file = pickOpenFile(m_theme, "Choose Wallpaper", OSPath::activeHome(m_theme.sandboxMode),
                                    "Images (*.png *.jpg *.jpeg *.webp *.bmp)");
        if (!file.isEmpty() && m_wallpaperRaw.load(file)) {
            m_theme.wallpaperPath = file;
            m_theme.backdropPreset = "image";
            applyThemeAll(true);
        }
    }

    void scheduleSaveConfig() {
        if (m_saveDebounce) m_saveDebounce->start();
    }

    void loadConfig() {
        QString path = configFilePath();
        if (!QFileInfo::exists(path) && QFileInfo::exists("config.json")) {
            path = "config.json";
        }
        QFile f(path);
        if (f.open(QIODevice::ReadOnly)) {
            QJsonObject obj = QJsonDocument::fromJson(f.readAll()).object();
            m_theme.darkMode          = obj.value("darkMode").toBool(true);
            m_theme.glassEnabled      = obj.value("glassEnabled").toBool(true);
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
            m_theme.sandboxMode       = obj.value("sandboxMode").toBool(true);
            m_theme.backdropPreset    = obj.value("backdropPreset").toString("studio");
            m_theme.wallpaperPath     = obj.value("wallpaperPath").toString();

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
                    m_theme.backdropPreset = "studio";
                    m_theme.wallpaperPath.clear();
                }
            }
        }
    }

    void saveConfigNow() {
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

    void updateClock() {
        QString next = m_theme.formattedClock();
        if (next != m_lastClockText) {
            m_lastClockText = next;
            m_clockLabel->setText(next);
        }
    }
};
