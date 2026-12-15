#pragma once

#include "OSWindow.hpp"
#include <QAbstractListModel>
#include <QBuffer>
#include <QEventLoop>
#include <QGuiApplication>
#include <QScreen>
#include <QComboBox>
#include <QDialog>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QEasingCurve>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPointer>
#include <QProgressBar>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QShortcut>
#include <QSplitter>
#include <QStackedWidget>
#include <QTextStream>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QVector>
#include <QWheelEvent>
#include <QMetaObject>
#include <atomic>
#include <thread>
#include <functional>

#ifdef CPPOS_HAS_WEBENGINE
#include <QWebEngineCookieStore>
#include <QWebEngineDownloadRequest>
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
#include <QWebEngineDesktopMediaRequest>
#endif
#include <QWebEngineFullScreenRequest>
#include <QWebEnginePage>
#include <QWebEngineProfile>
#include <QWebEngineScript>
#include <QWebEngineScriptCollection>
#include <QWebEngineSettings>
#include <QWebEngineUrlRequestInfo>
#include <QWebEngineUrlRequestInterceptor>
#include <QWebEngineView>
#endif

struct BrowserConfig {
    bool blockTrackers = true;
    bool spoofDevice = false;
    bool spoofGpu = false;
    bool spoofTime = false;
    bool spoofCanvas = false;

    bool javascriptEnabled = true;
    bool localStorageEnabled = true;
    bool autoplayAudio = true;
    bool smoothScroll = false;
    bool webglEnabled = true;
    bool tabSleepEnabled = true;
    bool liteCssBoost = true;
    bool forceDarkWeb = false;
    bool showBookmarksBar = true;
    bool allowScreenShare = true;

    double defaultZoom = 1.0;
    QString searchEngine = "DuckDuckGo";
};

struct UserScriptEntry {
    QString fileName;
    QString filePath;
    QString displayName;
    bool enabled = true;
};

struct BookmarkEntry {
    QString title;
    QString url;
};

#ifdef CPPOS_HAS_WEBENGINE
class PrivacyInterceptor : public QWebEngineUrlRequestInterceptor {
public:
    std::atomic<bool> enabled{true};
    std::atomic<int> blockedCount{0};

    explicit PrivacyInterceptor(QObject* parent = nullptr)
        : QWebEngineUrlRequestInterceptor(parent) {}

    void interceptRequest(QWebEngineUrlRequestInfo& info) override {
        if (!enabled.load(std::memory_order_relaxed)) return;

        if (info.resourceType() == QWebEngineUrlRequestInfo::ResourceTypeMedia) return;
        QString firstParty = info.firstPartyUrl().host().toLower();
        if (firstParty.endsWith("youtube.com") || firstParty.endsWith("youtu.be")) return;

        info.setHttpHeader("DNT", "1");
        info.setHttpHeader("Sec-GPC", "1");

        static const QSet<QString> blockedDomains = {
            "doubleclick.net", "googlesyndication.com", "google-analytics.com",
            "googletagmanager.com", "googleadservices.com", "adservice.google.com",
            "connect.facebook.net", "pixel.facebook.com", "scorecardresearch.com",
            "hotjar.com", "mixpanel.com", "segment.io", "segment.com",
            "amplitude.com", "sentry.io", "criteo.com", "taboola.com",
            "outbrain.com", "quantserve.com", "adnxs.com", "rubiconproject.com",
            "pubmatic.com", "clarity.ms", "bat.bing.com", "analytics.tiktok.com",
            "datadoghq.com", "browser-intake-datadoghq.com", "branch.io",
            "alb.reddit.com", "events.redditmedia.com", "w3-reporting.reddit.com",
            "error-tracking.reddit.com"
        };

        QString host = info.requestUrl().host().toLower();
        int dot = 0;
        while (true) {
            QString suffix = (dot == 0) ? host : host.mid(dot);
            if (blockedDomains.contains(suffix)) {
                info.block(true);
                blockedCount.fetch_add(1, std::memory_order_relaxed);
                return;
            }
            int nextDot = host.indexOf('.', dot);
            if (nextDot < 0) break;
            dot = nextDot + 1;
        }
    }
};

struct SharedBrowserProfile {
    QWebEngineProfile* profile = nullptr;
    PrivacyInterceptor* interceptor = nullptr;

    static SharedBrowserProfile& instance() {
        static SharedBrowserProfile inst;
        if (!inst.profile) {
            QString browserDataDir = QDir(OSPath::sandboxRoot()).filePath("BrowserData");
            QDir().mkpath(browserDataDir);
            inst.profile = new QWebEngineProfile("tos_browser", qApp);
            inst.profile->setPersistentStoragePath(browserDataDir);
            inst.profile->setCachePath(QDir(browserDataDir).filePath("Cache"));
            inst.profile->setHttpCacheType(QWebEngineProfile::DiskHttpCache);
            inst.profile->setHttpCacheMaximumSize(256 * 1024 * 1024);
            inst.profile->setPersistentCookiesPolicy(QWebEngineProfile::AllowPersistentCookies);

            inst.interceptor = new PrivacyInterceptor(inst.profile);
            inst.profile->setUrlRequestInterceptor(inst.interceptor);
        }
        return inst;
    }
};

inline void applyTosFileDialogSandbox(QFileDialog& dlg, const OSTheme& t) {
    if (!t.sandboxMode) return;
    QString sbRoot = OSPath::sandboxRoot();
    QList<QUrl> urls;
    urls << QUrl::fromLocalFile(sbRoot);
    for (const QString& sub : QStringList{"Desktop", "Documents", "Downloads"}) {
        QString p = QDir(sbRoot).filePath(sub);
        QDir().mkpath(p);
        urls << QUrl::fromLocalFile(p);
    }
    dlg.setSidebarUrls(urls);
    QObject::connect(&dlg, &QFileDialog::directoryEntered, &dlg, [&dlg, sbRoot](const QString& dir) {
        if (!OSPath::isInsideSandbox(dir)) {
            dlg.setDirectory(sbRoot);
        }
    });
}

class TosWebPage : public QWebEnginePage {
public:
    std::function<OSTheme()> themeProvider;
    std::function<void(const QString&)> onTosBridgeSignal;

    TosWebPage(QWebEngineProfile* profile, QObject* parent = nullptr)
        : QWebEnginePage(profile, parent) {}

protected:
    void javaScriptConsoleMessage(JavaScriptConsoleMessageLevel level,
                                  const QString& message,
                                  int lineNumber,
                                  const QString& sourceID) override {
        if (message.startsWith("__TOS_SHARE_")) {
            if (onTosBridgeSignal) onTosBridgeSignal(message);
            return;
        }
        QWebEnginePage::javaScriptConsoleMessage(level, message, lineNumber, sourceID);
    }
    QStringList chooseFiles(FileSelectionMode mode,
                            const QStringList& oldFiles,
                            const QStringList& acceptedMimeTypes) override {
        Q_UNUSED(acceptedMimeTypes);
        OSTheme t = themeProvider ? themeProvider() : OSTheme{};
        QString startDir = OSPath::activeHome(t.sandboxMode);
        if (!oldFiles.isEmpty() && QFileInfo::exists(oldFiles.first())) {
            QString cand = QFileInfo(oldFiles.first()).absolutePath();
            if (!t.sandboxMode || OSPath::isInsideSandbox(cand)) startDir = cand;
        }

        QFileDialog dlg(nullptr, "Choose File", startDir);
        dlg.setOption(QFileDialog::DontUseNativeDialog, true);
        dlg.setWindowFlags(Qt::Dialog | Qt::WindowTitleHint | Qt::WindowCloseButtonHint);
        if (mode == QWebEnginePage::FileSelectOpenMultiple) {
            dlg.setFileMode(QFileDialog::ExistingFiles);
        } else {
            dlg.setFileMode(QFileDialog::ExistingFile);
        }
        dlg.setStyleSheet(buildGlobalDialogStyle(t));
        fixFileDialog(&dlg, t.darkMode);
        applyTosFileDialogSandbox(dlg, t);

        if (dlg.exec() == QDialog::Accepted) {
            return dlg.selectedFiles();
        }
        return {};
    }
};

class TosWebView : public QWebEngineView {
public:
    std::function<QString()> menuStyleProvider;
    std::function<QWebEngineView*(QWebEnginePage::WebWindowType)> onCreateWindow;
    std::function<void()> onInspectRequested;

    explicit TosWebView(QWidget* parent = nullptr) : QWebEngineView(parent) {}

protected:
    QWebEngineView* createWindow(QWebEnginePage::WebWindowType type) override {
        if (onCreateWindow) {
            if (auto* v = onCreateWindow(type)) return v;
        }
        return QWebEngineView::createWindow(type);
    }

    void contextMenuEvent(QContextMenuEvent* e) override {
        QMenu* menu = createStandardContextMenu();
        if (!menu) return;
        menu->addSeparator();
        QAction* actInspect = menu->addAction("Inspect Element");
        connect(actInspect, &QAction::triggered, this, [this]() {
            if (onInspectRequested) onInspectRequested();
            if (page()) page()->triggerAction(QWebEnginePage::InspectElement);
        });
        if (menuStyleProvider) {
            menu->setStyleSheet(menuStyleProvider());
        }
        menu->exec(e->globalPos());
        delete menu;
    }
};

class TabPillButton : public QPushButton {
public:
    std::function<void()> onMiddleClick;

    explicit TabPillButton(const QString& text, QWidget* parent = nullptr)
        : QPushButton(text, parent) {}

protected:
    void mouseReleaseEvent(QMouseEvent* e) override {
        if (e->button() == Qt::MiddleButton && onMiddleClick) {
            onMiddleClick();
            e->accept();
            return;
        }
        QPushButton::mouseReleaseEvent(e);
    }
};

class TabScrollArea : public QScrollArea {
public:
    explicit TabScrollArea(QWidget* parent = nullptr) : QScrollArea(parent) {
        setWidgetResizable(true);
        setFrameShape(QFrame::NoFrame);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        viewport()->setAutoFillBackground(false);
    }

protected:
    void wheelEvent(QWheelEvent* e) override {
        int delta = e->angleDelta().y() != 0 ? e->angleDelta().y() : e->angleDelta().x();
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - delta / 2);
        e->accept();
    }
};
#endif

class BrowserWidget : public QWidget {
public:
    std::function<void(bool, const QString&)> onScreenShareChanged;
    std::function<void(const QString&, std::function<void(bool)>)> onRequestScreenShare;
    std::function<void(const QPixmap&)> onScreenShareFrame;

    void stopScreenShare() {
#ifdef CPPOS_HAS_WEBENGINE
        stopFallbackCapture();
        const QSet<QWebEngineView*> active = m_sharingViews;
        for (auto* v : active) {
            if (v && v->page()) {
                v->page()->runJavaScript("if (window.__tosStopScreenShare) window.__tosStopScreenShare();");
            }
        }
        m_sharingViews.clear();
        m_sharingHost.clear();
        syncShareIndicator();
#endif
    }

    BrowserWidget(OSWindow* win, const OSTheme& theme)
        : QWidget(win->contentWidget()), m_win(win), m_theme(theme) {
        setAttribute(Qt::WA_TranslucentBackground);

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(0);

#ifdef CPPOS_HAS_WEBENGINE
        QString browserDataDir = QDir(OSPath::sandboxRoot()).filePath("BrowserData");
        m_configPath    = QDir(browserDataDir).filePath("browser_config.json");
        m_bookmarksPath = QDir(browserDataDir).filePath("bookmarks.json");
        m_scriptsDir    = QDir(browserDataDir).filePath("Userscripts");
        QDir().mkpath(browserDataDir);
        QDir().mkpath(m_scriptsDir);

        loadBrowserConfig();
        loadBookmarks();

        auto& shared = SharedBrowserProfile::instance();
        m_profile = shared.profile;
        m_interceptor = shared.interceptor;

        connect(m_profile, &QWebEngineProfile::downloadRequested, this,
                [this](QWebEngineDownloadRequest* dl) {
            if (!dl) return;
            bool ownsPage = false;
            if (dl->page()) {
                for (auto* v : m_views) {
                    if (v && v->page() == dl->page()) { ownsPage = true; break; }
                }
            } else {
                ownsPage = isVisible();
            }
            if (ownsPage) handleDownload(dl);
        });

        m_tabBar = new QFrame(this);
        auto* tabLay = new QHBoxLayout(m_tabBar);
        tabLay->setContentsMargins(8, 5, 8, 3);
        tabLay->setSpacing(6);

        m_tabScroll = new TabScrollArea(m_tabBar);
        m_tabStripHost = new QWidget(m_tabScroll);
        m_tabStripHost->setStyleSheet("background: transparent;");
        m_tabsStrip = new QHBoxLayout(m_tabStripHost);
        m_tabsStrip->setContentsMargins(0, 0, 0, 0);
        m_tabsStrip->setSpacing(4);
        m_tabsStrip->addStretch();
        m_tabScroll->setWidget(m_tabStripHost);
        tabLay->addWidget(m_tabScroll, 1);

        m_btnNewTab = new QPushButton("+", m_tabBar);
        m_btnNewTab->setToolTip("New Tab (Ctrl+T)");
        m_btnNewTab->setCursor(Qt::PointingHandCursor);
        tabLay->addWidget(m_btnNewTab);
        root->addWidget(m_tabBar);

        m_navBar = new QFrame(this);
        auto* nav = new QHBoxLayout(m_navBar);
        nav->setContentsMargins(8, 5, 10, 5);
        nav->setSpacing(5);

        auto makeNavBtn = [&](const QString& txt, const QString& tip) {
            auto* b = new QPushButton(txt, m_navBar);
            b->setToolTip(tip);
            b->setCursor(Qt::PointingHandCursor);
            m_navButtons.push_back(b);
            return b;
        };

        m_btnBack   = makeNavBtn("←", "Back (Alt+Left)");
        m_btnFwd    = makeNavBtn("→", "Forward (Alt+Right)");
        m_btnReload = makeNavBtn("↻", "Reload / Stop (Ctrl+R)");
        m_btnHome   = makeNavBtn("⌂", "Home");

        m_secBadge = new QLabel("NEW", m_navBar);
        m_secBadge->setAlignment(Qt::AlignCenter);
        m_secBadge->setFixedHeight(22);

        m_urlBar = new QLineEdit(m_navBar);
        m_urlBar->setPlaceholderText("Search with " + m_cfg.searchEngine + " or enter URL");

        m_btnBookmark = makeNavBtn("☆", "Bookmark Page (Ctrl+D)");

        m_btnZoomReset = new QPushButton(QString::number(qRound(m_cfg.defaultZoom * 100.0)) + "%", m_navBar);
        m_btnZoomReset->setToolTip("Page Zoom (Click to reset, Ctrl +/- to adjust)");
        m_btnZoomReset->setCursor(Qt::PointingHandCursor);

        m_btnShareStop = new QPushButton("SHARING · Stop", m_navBar);
        m_btnShareStop->setToolTip("T OS screen is being shared — click to stop");
        m_btnShareStop->setCursor(Qt::PointingHandCursor);
        m_btnShareStop->hide();

        m_btnAudio = new QPushButton("SND", m_navBar);
        m_btnAudio->setToolTip("Mute / Unmute Current Tab");
        m_btnAudio->setCursor(Qt::PointingHandCursor);

        m_btnShield = new QPushButton("⋮", m_navBar);
        m_btnShield->setToolTip("Browser Menu, DevTools & Privacy Shield");
        m_btnShield->setCursor(Qt::PointingHandCursor);

        nav->addWidget(m_btnBack);
        nav->addWidget(m_btnFwd);
        nav->addWidget(m_btnReload);
        nav->addWidget(m_btnHome);
        nav->addWidget(m_secBadge);
        nav->addWidget(m_urlBar, 1);
        nav->addWidget(m_btnShareStop);
        nav->addWidget(m_btnBookmark);
        nav->addWidget(m_btnZoomReset);
        nav->addWidget(m_btnAudio);
        nav->addWidget(m_btnShield);
        root->addWidget(m_navBar);

        m_bookmarksBar = new QFrame(this);
        m_bookmarksLay = new QHBoxLayout(m_bookmarksBar);
        m_bookmarksLay->setContentsMargins(10, 3, 8, 3);
        m_bookmarksLay->setSpacing(6);
        m_bookmarksLay->addStretch();
        m_btnCloseBookmarks = new QPushButton("×", m_bookmarksBar);
        m_btnCloseBookmarks->setToolTip("Hide Bookmarks Bar (Re-enable in ⋮ Menu)");
        m_btnCloseBookmarks->setCursor(Qt::PointingHandCursor);
        m_btnCloseBookmarks->setFixedSize(20, 20);
        connect(m_btnCloseBookmarks, &QPushButton::clicked, this, [this]() {
            m_cfg.showBookmarksBar = false;
            saveBrowserConfig();
            m_bookmarksBar->hide();
            if (m_bookmarksToggle) m_bookmarksToggle->setChecked(false, false);
        });
        m_bookmarksLay->addWidget(m_btnCloseBookmarks);
        root->addWidget(m_bookmarksBar);

        m_findBar = new QFrame(this);
        auto* findLay = new QHBoxLayout(m_findBar);
        findLay->setContentsMargins(10, 4, 10, 4);
        findLay->setSpacing(6);

        m_findEdit = new QLineEdit(m_findBar);
        m_findEdit->setPlaceholderText("Find in page...");
        m_btnFindPrev  = new QPushButton("Prev", m_findBar);
        m_btnFindNext  = new QPushButton("Next", m_findBar);
        m_btnFindClose = new QPushButton("×", m_findBar);
        for (auto* b : {m_btnFindPrev, m_btnFindNext, m_btnFindClose}) {
            b->setCursor(Qt::PointingHandCursor);
        }
        findLay->addWidget(m_findEdit, 1);
        findLay->addWidget(m_btnFindPrev);
        findLay->addWidget(m_btnFindNext);
        findLay->addWidget(m_btnFindClose);
        m_findBar->hide();
        root->addWidget(m_findBar);

        m_loadBar = new QProgressBar(this);
        m_loadBar->setRange(0, 100);
        m_loadBar->setValue(0);
        m_loadBar->setTextVisible(false);
        m_loadBar->setFixedHeight(2);
        root->addWidget(m_loadBar);

        m_loadAnim = new QPropertyAnimation(m_loadBar, "value", this);
        m_loadAnim->setDuration(120);
        m_loadAnim->setEasingCurve(QEasingCurve::OutCubic);

        auto* body = new QHBoxLayout();
        body->setContentsMargins(0, 0, 0, 0);
        body->setSpacing(0);

        m_webSplitter = new QSplitter(Qt::Horizontal, this);
        m_webSplitter->setHandleWidth(3);

        m_pages = new QStackedWidget(m_webSplitter);
        m_pages->setAttribute(Qt::WA_OpaquePaintEvent, true);
        m_webSplitter->addWidget(m_pages);

        m_devPanel = new QFrame(m_webSplitter);
        auto* devLay = new QVBoxLayout(m_devPanel);
        devLay->setContentsMargins(0, 0, 0, 0);
        devLay->setSpacing(0);

        m_devHeader = new QFrame(m_devPanel);
        auto* dh = new QHBoxLayout(m_devHeader);
        dh->setContentsMargins(10, 4, 8, 4);
        dh->setSpacing(6);
        m_devTitle = new QLabel("DEVTOOLS", m_devHeader);
        m_btnDevDock = new QPushButton("Bottom", m_devHeader);
        m_btnDevDock->setCursor(Qt::PointingHandCursor);
        m_btnDevClose = new QPushButton("×", m_devHeader);
        m_btnDevClose->setCursor(Qt::PointingHandCursor);
        dh->addWidget(m_devTitle);
        dh->addStretch();
        dh->addWidget(m_btnDevDock);
        dh->addWidget(m_btnDevClose);
        devLay->addWidget(m_devHeader);

        m_devBodyLay = new QVBoxLayout();
        m_devBodyLay->setContentsMargins(0, 0, 0, 0);
        devLay->addLayout(m_devBodyLay, 1);

        m_devPanel->hide();
        m_webSplitter->addWidget(m_devPanel);
        m_webSplitter->setStretchFactor(0, 3);
        m_webSplitter->setStretchFactor(1, 2);

        body->addWidget(m_webSplitter, 1);

        m_drawer = buildDrawer();
        m_drawer->setMinimumWidth(0);
        m_drawer->setMaximumWidth(0);
        m_drawer->hide();
        body->addWidget(m_drawer);
        root->addLayout(body, 1);

        m_dlBar = new QFrame(this);
        auto* dlLay = new QHBoxLayout(m_dlBar);
        dlLay->setContentsMargins(12, 5, 10, 5);
        dlLay->setSpacing(8);
        m_dlLabel = new QLabel("Download ready", m_dlBar);
        m_dlProg  = new QProgressBar(m_dlBar);
        m_dlProg->setRange(0, 100);
        m_dlProg->setFixedWidth(140);
        m_dlProg->setFixedHeight(8);
        m_dlProg->setTextVisible(false);
        m_btnDlOpen = new QPushButton("Open", m_dlBar);
        m_btnDlOpen->setCursor(Qt::PointingHandCursor);
        m_btnDlOpen->hide();
        m_btnDlCancel = new QPushButton("Cancel", m_dlBar);
        m_btnDlCancel->setCursor(Qt::PointingHandCursor);
        m_btnDlClose = new QPushButton("×", m_dlBar);
        m_btnDlClose->setCursor(Qt::PointingHandCursor);
        dlLay->addWidget(m_dlLabel, 1);
        dlLay->addWidget(m_dlProg);
        dlLay->addWidget(m_btnDlOpen);
        dlLay->addWidget(m_btnDlCancel);
        dlLay->addWidget(m_btnDlClose);
        m_dlBar->hide();
        root->addWidget(m_dlBar);

        m_drawerAnim = new QPropertyAnimation(m_drawer, "maximumWidth", this);
        m_drawerAnim->setEasingCurve(QEasingCurve::OutQuint);
        connect(m_drawerAnim, &QPropertyAnimation::finished, this, [this]() {
            if (!m_drawerOpen) m_drawer->hide();
        });

        connect(m_btnNewTab, &QPushButton::clicked, this, [this]() { newTab(""); });
        connect(m_btnBack, &QPushButton::clicked, this, [this]() {
            if (auto* v = currentView()) v->back();
        });
        connect(m_btnFwd, &QPushButton::clicked, this, [this]() {
            if (auto* v = currentView()) v->forward();
        });
        connect(m_btnReload, &QPushButton::clicked, this, [this]() {
            if (auto* v = currentView()) {
                if (m_isLoadingCurrent) v->stop();
                else v->reload();
            }
        });
        connect(m_btnHome, &QPushButton::clicked, this, [this]() {
            if (auto* v = currentView()) loadHomePage(v);
        });
        connect(m_urlBar, &QLineEdit::returnPressed, this, [this]() {
            openUrl(m_urlBar->text().trimmed());
        });
        connect(m_btnBookmark, &QPushButton::clicked, this, [this]() { toggleCurrentBookmark(); });
        connect(m_btnZoomReset, &QPushButton::clicked, this, [this]() { setZoom(m_cfg.defaultZoom); });
        connect(m_btnShareStop, &QPushButton::clicked, this, [this]() { stopScreenShare(); });
        connect(m_btnAudio, &QPushButton::clicked, this, [this]() { toggleCurrentTabMute(); });
        connect(m_btnShield, &QPushButton::clicked, this, [this]() { toggleDrawer(); });

        connect(m_btnDevDock, &QPushButton::clicked, this, [this]() {
            bool isHoriz = (m_webSplitter->orientation() == Qt::Horizontal);
            m_webSplitter->setOrientation(isHoriz ? Qt::Vertical : Qt::Horizontal);
            m_btnDevDock->setText(isHoriz ? "Right" : "Bottom");
        });
        connect(m_btnDevClose, &QPushButton::clicked, this, [this]() { closeDevTools(); });

        connect(m_findEdit, &QLineEdit::textChanged, this, [this](const QString& q) {
            if (auto* v = currentView()) v->findText(q);
        });
        connect(m_findEdit, &QLineEdit::returnPressed, this, [this]() {
            if (auto* v = currentView()) v->findText(m_findEdit->text());
        });
        connect(m_btnFindNext, &QPushButton::clicked, this, [this]() {
            if (auto* v = currentView()) v->findText(m_findEdit->text());
        });
        connect(m_btnFindPrev, &QPushButton::clicked, this, [this]() {
            if (auto* v = currentView()) v->findText(m_findEdit->text(), QWebEnginePage::FindBackward);
        });
        connect(m_btnFindClose, &QPushButton::clicked, this, [this]() { closeFindBar(); });

        connect(m_btnDlOpen, &QPushButton::clicked, this, [this]() {
            if (!m_lastDownloadPath.isEmpty()) {
                QDesktopServices::openUrl(QUrl::fromLocalFile(m_lastDownloadPath));
            }
        });
        connect(m_btnDlCancel, &QPushButton::clicked, this, [this]() {
            if (m_activeDownload && !m_activeDownload->isFinished()) {
                m_activeDownload->cancel();
            }
        });
        connect(m_btnDlClose, &QPushButton::clicked, this, [this]() { m_dlBar->hide(); });

        auto addKey = [&](const QKeySequence& seq, auto fn) {
            auto* sc = new QShortcut(seq, this);
            sc->setContext(Qt::WidgetWithChildrenShortcut);
            connect(sc, &QShortcut::activated, this, fn);
        };
        addKey(QKeySequence("Ctrl++"), [this]() { adjustZoom(0.10); });
        addKey(QKeySequence("Ctrl+="), [this]() { adjustZoom(0.10); });
        addKey(QKeySequence("Ctrl+-"), [this]() { adjustZoom(-0.10); });
        addKey(QKeySequence("Ctrl+0"), [this]() { setZoom(m_cfg.defaultZoom); });
        addKey(QKeySequence("Ctrl+T"), [this]() { newTab(""); });
        addKey(QKeySequence("Ctrl+W"), [this]() { closeTab(m_pages->currentIndex()); });
        addKey(QKeySequence("Ctrl+Shift+T"), [this]() { reopenClosedTab(); });
        addKey(QKeySequence("Ctrl+Tab"), [this]() {
            if (m_views.size() > 1) switchTab((m_pages->currentIndex() + 1) % m_views.size());
        });
        addKey(QKeySequence("Ctrl+Shift+Tab"), [this]() {
            if (m_views.size() > 1) switchTab((m_pages->currentIndex() - 1 + m_views.size()) % m_views.size());
        });
        addKey(QKeySequence("Ctrl+R"), [this]() { if (auto* v = currentView()) v->reload(); });
        addKey(QKeySequence(Qt::Key_F5), [this]() { if (auto* v = currentView()) v->reload(); });
        addKey(QKeySequence("Ctrl+L"), [this]() { m_urlBar->setFocus(); m_urlBar->selectAll(); });
        addKey(QKeySequence("Ctrl+F"), [this]() { openFindBar(); });
        addKey(QKeySequence("Ctrl+D"), [this]() { toggleCurrentBookmark(); });
        addKey(QKeySequence(Qt::Key_F12), [this]() { toggleDevTools(); });
        addKey(QKeySequence("Ctrl+Shift+I"), [this]() { toggleDevTools(); });
        addKey(QKeySequence(Qt::Key_Escape), [this]() {
            if (m_videoFullscreen) {
                if (auto* v = currentView(); v && v->page()) {
                    v->page()->triggerAction(QWebEnginePage::ExitFullScreen);
                }
                setVideoFullscreen(false);
            } else if (m_findBar->isVisible()) {
                closeFindBar();
            }
        });

        m_pollTimer = new QTimer(this);
        connect(m_pollTimer, &QTimer::timeout, this, [this]() {
            if (m_closing || !isVisible()) return;
            int n = m_interceptor->blockedCount.load(std::memory_order_relaxed);
            if (n != m_lastBlocked) {
                m_lastBlocked = n;
                m_btnShield->setToolTip(n > 0
                    ? QString("Browser Menu, DevTools & Privacy (%1 blocked)").arg(n)
                    : "Browser Menu, DevTools & Privacy Shield");
                if (m_blockedStat) {
                    m_blockedStat->setText(QString("Blocked trackers: %1").arg(n));
                }
            }
            enforceTabSleep();
            pollActiveScreenShares();
        });
        m_pollTimer->start(1500);

        m_win->onBeforeClose = [this]() {
            prepareForShutdown();
        };

        loadDisabledScripts();
        scanUserScripts();
        applyBrowserConfig(false);
        rebuildBookmarksBar();
        applyTheme(theme);
        newTab("");
#else
        auto* fallback = new QLabel(
            "T OS Browser requires Qt6 WebEngine.\n"
            "Install qt6-webengine-dev and rebuild T OS.",
            this);
        fallback->setAlignment(Qt::AlignCenter);
        fallback->setStyleSheet(QString("color: %1; font-size: 13px; background: transparent;")
            .arg(theme.textSecondary()));
        root->addWidget(fallback, 1);
#endif
    }

    ~BrowserWidget() override {
#ifdef CPPOS_HAS_WEBENGINE
        prepareForShutdown();

        if (m_devToolsView) {
            m_devToolsView->disconnect(this);
            if (m_devToolsView->page()) m_devToolsView->page()->disconnect(this);
            m_devToolsView->hide();
            m_devToolsView->setParent(nullptr);
            m_devToolsView->deleteLater();
            m_devToolsView = nullptr;
        }

        for (auto* v : m_views) {
            if (!v) continue;
            v->disconnect(this);
            if (auto* p = v->page()) {
                p->disconnect(this);
                p->setDevToolsPage(nullptr);
                p->setAudioMuted(true);
                p->triggerAction(QWebEnginePage::Stop);
            }
            if (m_pages) m_pages->removeWidget(v);
            v->hide();
            v->setParent(nullptr);
            v->deleteLater();
        }
        m_views.clear();
        m_tabPills.clear();
        m_tabTitleBtns.clear();
#endif
    }

    void openUrl(const QString& input) {
#ifdef CPPOS_HAS_WEBENGINE
        auto* v = currentView();
        if (!v) return;
        QString raw = input.trimmed();
        if (raw.isEmpty()) return;

        QUrl url;
        if (raw.startsWith("http://") || raw.startsWith("https://") || raw.startsWith("file://")) {
            url = QUrl(raw);
        } else if (raw.contains('.') && !raw.contains(' ')) {
            url = QUrl("https://" + raw);
        } else {
            url = QUrl(searchUrlFor(raw));
        }
        if (m_fallbackView == v) {
            stopFallbackCapture();
        }
        if (m_sharingViews.remove(v)) {
            syncShareIndicator();
        }
        m_homeViews.remove(v);
        v->setUrl(url);
#else
        Q_UNUSED(input);
#endif
    }

    QWebEngineView* newTab(const QString& url = "", bool switchTo = true) {
#ifdef CPPOS_HAS_WEBENGINE
        auto* view = new TosWebView(m_pages);
        view->menuStyleProvider = [this]() { return contextMenuStyle(); };
        view->onCreateWindow = [this](QWebEnginePage::WebWindowType) -> QWebEngineView* {
            return newTab("", true);
        };
        view->onInspectRequested = [this]() {
            if (!m_devToolsOpen) openDevTools();
        };
        view->setAttribute(Qt::WA_OpaquePaintEvent, true);

        auto* page = new TosWebPage(m_profile, view);
        page->themeProvider = [this]() { return m_theme; };
        page->onTosBridgeSignal = [this, view, page](const QString& msg) {
            if (msg == "__TOS_SHARE_FALLBACK_START__") {
                startFallbackCapture(view, page);
            } else if (msg == "__TOS_SHARE_FALLBACK_STOP__") {
                if (m_fallbackView == view) stopFallbackCapture();
                if (m_sharingViews.remove(view)) syncShareIndicator();
            }
        };
        view->setPage(page);

        page->setAudioMuted(false);
        applyPageSettings(page);
        view->setZoomFactor(m_cfg.defaultZoom);

        int idx = m_pages->addWidget(view);
        m_views.push_back(view);
        m_tabLastActiveMs[view] = m_uptime.elapsed();

        connect(view, &QWebEngineView::urlChanged, this, [this, view](const QUrl& u) {
            QString str = u.toString();
            if (!str.startsWith("data:") && str != "about:blank") {
                m_homeViews.remove(view);
            }
            if (view == currentView()) {
                syncUrlBar(u);
                syncBookmarkStar();
            }
        });

        connect(view, &QWebEngineView::loadStarted, this, [this, view]() {
            if (view == currentView()) {
                m_isLoadingCurrent = true;
                m_btnReload->setText("×");
            }
        });

        connect(view, &QWebEngineView::loadProgress, this, [this, view](int p) {
            if (view == currentView()) {
                animateLoadProgress(p);
            }
        });

        connect(view, &QWebEngineView::loadFinished, this, [this, view](bool) {
            if (view == currentView()) {
                m_isLoadingCurrent = false;
                m_btnReload->setText("↻");
                m_loadBar->setValue(0);
                syncBookmarkStar();
            }
        });

        connect(view, &QWebEngineView::titleChanged, this, [this, view](const QString& title) {
            updateTabTitle(view, title);
        });

        connect(page, &QWebEnginePage::recentlyAudibleChanged, this, [this, view](bool) {
            updateTabTitle(view, view->title());
            if (view == currentView()) syncAudioButton();
        });

        connect(page, &QWebEnginePage::audioMutedChanged, this, [this, view](bool) {
            updateTabTitle(view, view->title());
            if (view == currentView()) syncAudioButton();
        });

        connect(page, &QWebEnginePage::fullScreenRequested, this,
                [this](QWebEngineFullScreenRequest req) {
            req.accept();
            setVideoFullscreen(req.toggleOn());
        });

#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
        connect(page, &QWebEnginePage::desktopMediaRequested, this,
                [this, view, page](const QWebEngineDesktopMediaRequest& req) {
            handleDesktopMediaRequest(view, page, req);
        });
#endif

        connect(page, &QWebEnginePage::featurePermissionRequested, this,
                [this, view, page](const QUrl& origin, QWebEnginePage::Feature feature) {
            QString featName;
            bool isScreenShare = false;
            switch (feature) {
                case QWebEnginePage::MediaAudioCapture:        featName = "Microphone"; break;
                case QWebEnginePage::MediaVideoCapture:        featName = "Camera"; break;
                case QWebEnginePage::MediaAudioVideoCapture:   featName = "Camera & Microphone"; break;
                case QWebEnginePage::Notifications:            featName = "Notifications"; break;
                case QWebEnginePage::Geolocation:              featName = "Location"; break;
                case QWebEnginePage::DesktopVideoCapture:
                case QWebEnginePage::DesktopAudioVideoCapture:
                    if (!m_cfg.allowScreenShare) {
                        page->setFeaturePermission(origin, feature, QWebEnginePage::PermissionDeniedByUser);
                        return;
                    }
                    isScreenShare = true;
                    featName = "T OS Screen Sharing";
                    break;
                default:
                    page->setFeaturePermission(origin, feature, QWebEnginePage::PermissionGrantedByUser);
                    return;
            }
            QString host = origin.host().isEmpty() ? origin.toString() : origin.host();
            bool granted = isScreenShare
                ? confirmTosScreenShare(host)
                : (QMessageBox::question(
                    this, "Site Permission",
                    QString("%1 wants to use your %2.\nAllow access?").arg(host, featName)) == QMessageBox::Yes);
            page->setFeaturePermission(
                origin, feature,
                granted ? QWebEnginePage::PermissionGrantedByUser
                        : QWebEnginePage::PermissionDeniedByUser);
            if (isScreenShare && granted) {
                markTabSharing(view, host);
            }
        });

        addTabPill(view);
        if (switchTo) switchTab(idx);
        if (url.isEmpty()) {
            if (switchTo) loadHomePage(view);
        } else {
            m_homeViews.remove(view);
            view->setUrl(QUrl(url));
        }
        return view;
#else
        Q_UNUSED(url);
        Q_UNUSED(switchTo);
        return nullptr;
#endif
    }

    void applyTheme(const OSTheme& theme) {
        m_theme = theme;
#ifdef CPPOS_HAS_WEBENGINE
        QString border = theme.borderHex();
        QString barBg = theme.darkMode
            ? (theme.glassEnabled ? "rgba(20, 20, 24, 175)" : "#141418")
            : (theme.glassEnabled ? "rgba(255, 255, 255, 180)" : "#fafafa");
        QString tabBg = theme.darkMode
            ? (theme.glassEnabled ? "rgba(12, 12, 15, 195)" : "#0d0d10")
            : (theme.glassEnabled ? "rgba(238, 238, 242, 185)" : "#ececef");
        QString inputBg = theme.darkMode
            ? (theme.glassEnabled ? "rgba(32, 32, 38, 225)" : "#202026")
            : (theme.glassEnabled ? "rgba(255, 255, 255, 235)" : "#ffffff");
        QString hoverBg = theme.hoverOverlay();

        m_tabBar->setFixedHeight(theme.scaled(36));
        m_tabBar->setStyleSheet(QString("background-color: %1; border-bottom: none;").arg(tabBg));

        m_navBar->setFixedHeight(theme.scaled(42));
        m_navBar->setStyleSheet(QString("background-color: %1; border-bottom: 1px solid %2;").arg(barBg, border));

        m_bookmarksBar->setFixedHeight(theme.scaled(28));
        m_bookmarksBar->setStyleSheet(QString("background-color: %1; border-bottom: 1px solid %2;").arg(barBg, border));
        m_bookmarksBar->setVisible(m_cfg.showBookmarksBar && !m_bookmarks.isEmpty() && !m_videoFullscreen);

        m_findBar->setStyleSheet(QString("background-color: %1; border-bottom: 1px solid %2;").arg(barBg, border));
        m_findEdit->setStyleSheet(QString(
            "QLineEdit { background: %1; color: %2; border: 1px solid %3; border-radius: 6px; padding: 3px 10px; font-size: %4px; }"
            "QLineEdit:focus { border-color: %5; }")
            .arg(inputBg, theme.textPrimary(), border).arg(theme.scaledFont(11)).arg(theme.effectiveAccent()));

        QString smallBtnCss = QString(
            "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 6px; padding: 3px 10px; font-size: %4px; font-weight: 600; }"
            "QPushButton:hover { background: %5; border-color: %6; }")
            .arg(inputBg, theme.textPrimary(), border).arg(theme.scaledFont(10))
            .arg(hoverBg, theme.effectiveAccent());
        for (auto* b : {m_btnFindPrev, m_btnFindNext, m_btnFindClose, m_btnDevDock, m_btnDevClose, m_btnDlOpen, m_btnDlCancel, m_btnDlClose}) {
            b->setStyleSheet(smallBtnCss);
        }

        m_devHeader->setStyleSheet(QString("background-color: %1; border-bottom: 1px solid %2; border-left: 1px solid %2;").arg(barBg, border));
        m_devTitle->setStyleSheet(QString("color: %1; font-size: 10px; font-weight: 700; letter-spacing: 0.7px; background: transparent;").arg(theme.textSecondary()));

        m_dlBar->setStyleSheet(QString("background-color: %1; border-top: 1px solid %2;").arg(barBg, border));
        m_dlLabel->setStyleSheet(QString("color: %1; font-size: 11px; font-weight: 500; background: transparent;").arg(theme.textPrimary()));
        m_dlProg->setStyleSheet(QString(
            "QProgressBar { background: %1; border: none; border-radius: 4px; }"
            "QProgressBar::chunk { background: %2; border-radius: 4px; }")
            .arg(theme.darkMode ? "#27272a" : "#e4e4e7", theme.effectiveAccent()));

        m_loadBar->setStyleSheet(QString(
            "QProgressBar { background: transparent; border: none; }"
            "QProgressBar::chunk { background: %1; }")
            .arg(theme.effectiveAccent()));

        int btnSz = theme.scaled(28);
        for (auto* b : m_navButtons) {
            b->setFixedSize(btnSz, btnSz);
            b->setStyleSheet(QString(
                "QPushButton { background: transparent; color: %1; border: none; border-radius: 14px; "
                "padding: 0px; margin: 0px; font-size: %2px; font-weight: 600; }"
                "QPushButton:hover { background: %3; color: %4; }")
                .arg(theme.textSecondary())
                .arg(theme.scaledFont(13))
                .arg(hoverBg, theme.textPrimary()));
        }

        m_btnNewTab->setFixedSize(theme.scaled(26), theme.scaled(26));
        m_btnNewTab->setStyleSheet(QString(
            "QPushButton { background: transparent; color: %1; border: none; border-radius: 13px; "
            "padding: 0px; margin: 0px; font-weight: bold; font-size: 15px; }"
            "QPushButton:hover { background: %2; }")
            .arg(theme.textPrimary(), hoverBg));

        m_urlBar->setStyleSheet(QString(
            "QLineEdit { background: %1; color: %2; border: 1px solid %3; border-radius: 14px; "
            "padding: 4px 13px; font-size: %4px; }"
            "QLineEdit:focus { border: 1px solid %5; }")
            .arg(inputBg, theme.textPrimary(), border)
            .arg(theme.scaledFont(12))
            .arg(theme.effectiveAccent()));

        QString pillBtnCss = QString(
            "QPushButton { background: transparent; color: %1; border: 1px solid %2; border-radius: 10px; "
            "padding: 3px 9px; font-size: %3px; font-weight: 600; }"
            "QPushButton:hover { background: %4; color: %5; border-color: %6; }")
            .arg(theme.textSecondary(), border)
            .arg(theme.scaledFont(10))
            .arg(hoverBg, theme.textPrimary(), theme.effectiveAccent());
        m_btnZoomReset->setStyleSheet(pillBtnCss);
        syncAudioButton();
        syncShareIndicator();
        syncBookmarkStar();
        if (auto* v = currentView()) syncSecurityBadge(v->url());
        syncMenuButtonStyle();

        if (m_btnCloseBookmarks) {
            m_btnCloseBookmarks->setStyleSheet(QString(
                "QPushButton { background: transparent; color: %1; border: none; border-radius: 10px; "
                "padding: 0px; font-size: 13px; font-weight: 600; }"
                "QPushButton:hover { background: rgba(239,68,68,40); color: #ef4444; }")
                .arg(theme.textSecondary()));
        }

        if (m_drawerContent) {
            m_drawerContent->setFixedWidth(theme.scaled(286));
        }
        if (m_drawerOpen) {
            m_drawer->setMaximumWidth(theme.scaled(292));
        }
        m_drawer->setStyleSheet(QString(
            "QFrame#BrowserDrawer { background-color: %1; border-left: 1px solid %2; }"
            "QScrollArea { background: transparent; border: none; }"
            "QScrollBar:vertical { width: 5px; background: transparent; }"
            "QScrollBar::handle:vertical { background: %2; border-radius: 2px; min-height: 24px; }"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }")
            .arg(barBg, border));

        if (m_searchCombo) {
            m_searchCombo->setStyleSheet(QString(
                "QComboBox { background: %1; color: %2; border: 1px solid %3; border-radius: 7px; padding: 4px 9px; font-size: %4px; }"
                "QComboBox QAbstractItemView { background: %1; color: %2; selection-background-color: %5; selection-color: %6; }")
                .arg(inputBg, theme.textPrimary(), border).arg(theme.scaledFont(11))
                .arg(theme.effectiveAccent(), theme.accentButtonText()));
        }

        for (auto* l : m_drawerSections) {
            l->setStyleSheet(QString(
                "color: %1; font-weight: 700; font-size: %2px; letter-spacing: 0.7px; "
                "padding-top: 6px; background: transparent; border: none;")
                .arg(theme.effectiveAccent()).arg(theme.scaledFont(10)));
        }
        for (auto* l : m_drawerHeadings) {
            l->setStyleSheet(QString("color: %1; font-weight: 600; font-size: %2px; background: transparent; border: none;")
                .arg(theme.textPrimary()).arg(theme.scaledFont(12)));
        }
        for (auto* l : m_drawerSubs) {
            l->setStyleSheet(QString("color: %1; font-size: %2px; background: transparent; border: none;")
                .arg(theme.textSecondary()).arg(theme.scaledFont(11)));
        }
        for (auto* sw : m_drawerSwitches) {
            sw->setStyleColors(theme.effectiveAccent(), theme.darkMode);
        }
        for (auto* b : m_drawerSmallBtns) {
            b->setStyleSheet(QString(
                "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 7px; padding: 4px 10px; font-weight: 600; font-size: %4px; }"
                "QPushButton:hover { background: %5; border-color: %6; }")
                .arg(inputBg, theme.textPrimary(), border)
                .arg(theme.scaledFont(11))
                .arg(hoverBg, theme.effectiveAccent()));
        }
        if (m_btnClearData) {
            m_btnClearData->setStyleSheet(QString(
                "QPushButton { background: %1; color: #ef4444; border: 1px solid %2; "
                "border-radius: 8px; padding: 8px 10px; font-weight: 600; font-size: %3px; }"
                "QPushButton:hover { background: %4; }")
                .arg(theme.darkMode ? "rgba(127,29,29,85)" : "#fef2f2")
                .arg(theme.darkMode ? "#991b1b" : "#fecaca")
                .arg(theme.scaledFont(11))
                .arg(theme.darkMode ? "#7f1d1d" : "#fee2e2"));
        }

        for (auto* v : m_views) {
            if (m_homeViews.contains(v)) loadHomePage(v);
        }

        rebuildBookmarksBar();
        rebuildUserScriptsList();
        styleTabs();
#endif
    }

private:
    OSWindow* m_win = nullptr;
    OSTheme m_theme;
    BrowserConfig m_cfg;
    QString m_configPath;
    QString m_bookmarksPath;

#ifdef CPPOS_HAS_WEBENGINE
    QWebEngineProfile* m_profile = nullptr;
    PrivacyInterceptor* m_interceptor = nullptr;
    int m_lastBlocked = 0;

    QString m_scriptsDir;
    QSet<QString> m_disabledScripts;
    QVector<UserScriptEntry> m_userScripts;
    QVector<BookmarkEntry> m_bookmarks;
    QStringList m_closedTabUrls;

    QElapsedTimer m_uptime;
    QHash<QWebEngineView*, qint64> m_tabLastActiveMs;
    QSet<QWebEngineView*> m_homeViews;

    QFrame* m_tabBar = nullptr;
    TabScrollArea* m_tabScroll = nullptr;
    QWidget* m_tabStripHost = nullptr;
    QHBoxLayout* m_tabsStrip = nullptr;
    QPushButton* m_btnNewTab = nullptr;
    QVector<QFrame*> m_tabPills;
    QVector<TabPillButton*> m_tabTitleBtns;

    QFrame* m_navBar = nullptr;
    QPushButton* m_btnBack = nullptr;
    QPushButton* m_btnFwd = nullptr;
    QPushButton* m_btnReload = nullptr;
    QPushButton* m_btnHome = nullptr;
    QPushButton* m_btnBookmark = nullptr;
    QLabel* m_secBadge = nullptr;
    QVector<QPushButton*> m_navButtons;
    QLineEdit* m_urlBar = nullptr;
    bool m_isLoadingCurrent = false;

    QPushButton* m_btnZoomReset = nullptr;
    QPushButton* m_btnShareStop = nullptr;
    QSet<QWebEngineView*> m_sharingViews;
    QString m_sharingHost;
    QTimer* m_fallbackTimer = nullptr;
    QPointer<QWebEngineView> m_fallbackView;
    bool m_fallbackFrameInFlight = false;
    int m_captureMethod = 0;
    int m_previewTick = 0;
    QPushButton* m_btnAudio = nullptr;
    QPushButton* m_btnShield = nullptr;
    QProgressBar* m_loadBar = nullptr;
    QPropertyAnimation* m_loadAnim = nullptr;
    QTimer* m_pollTimer = nullptr;
    bool m_closing = false;

    QFrame* m_bookmarksBar = nullptr;
    QHBoxLayout* m_bookmarksLay = nullptr;
    QPushButton* m_btnCloseBookmarks = nullptr;

    QFrame* m_findBar = nullptr;
    QLineEdit* m_findEdit = nullptr;
    QPushButton* m_btnFindPrev = nullptr;
    QPushButton* m_btnFindNext = nullptr;
    QPushButton* m_btnFindClose = nullptr;

    QSplitter* m_webSplitter = nullptr;
    QStackedWidget* m_pages = nullptr;
    QVector<QWebEngineView*> m_views;
    QFrame* m_devPanel = nullptr;
    QFrame* m_devHeader = nullptr;
    QLabel* m_devTitle = nullptr;
    QPushButton* m_btnDevDock = nullptr;
    QPushButton* m_btnDevClose = nullptr;
    QVBoxLayout* m_devBodyLay = nullptr;
    QWebEngineView* m_devToolsView = nullptr;
    bool m_devToolsOpen = false;

    bool m_videoFullscreen = false;
    bool m_wasMaximizedBeforeFs = false;

    QFrame* m_dlBar = nullptr;
    QLabel* m_dlLabel = nullptr;
    QProgressBar* m_dlProg = nullptr;
    QPushButton* m_btnDlOpen = nullptr;
    QPushButton* m_btnDlCancel = nullptr;
    QPushButton* m_btnDlClose = nullptr;
    QPointer<QWebEngineDownloadRequest> m_activeDownload;
    QString m_lastDownloadPath;

    QFrame* m_drawer = nullptr;
    QWidget* m_drawerContent = nullptr;
    ToggleSwitch* m_devToggle = nullptr;
    ToggleSwitch* m_bookmarksToggle = nullptr;
    QPropertyAnimation* m_drawerAnim = nullptr;
    bool m_drawerOpen = false;
    QLabel* m_blockedStat = nullptr;
    QLabel* m_defZoomLbl = nullptr;
    QComboBox* m_searchCombo = nullptr;
    QPushButton* m_btnClearData = nullptr;
    QVBoxLayout* m_scriptsListLayout = nullptr;

    QVector<QLabel*> m_drawerSections;
    QVector<QLabel*> m_drawerHeadings;
    QVector<QLabel*> m_drawerSubs;
    QVector<ToggleSwitch*> m_drawerSwitches;
    QVector<QPushButton*> m_drawerSmallBtns;

    void loadBrowserConfig() {
        m_uptime.start();
        QFile f(m_configPath);
        if (!f.open(QIODevice::ReadOnly)) return;
        QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        m_cfg.blockTrackers       = o.value("blockTrackers").toBool(true);
        m_cfg.spoofDevice         = o.value("spoofDevice").toBool(false);
        m_cfg.spoofGpu            = o.value("spoofGpu").toBool(false);
        m_cfg.spoofTime           = o.value("spoofTime").toBool(false);
        m_cfg.spoofCanvas         = o.value("spoofCanvas").toBool(false);
        m_cfg.javascriptEnabled   = o.value("javascriptEnabled").toBool(true);
        m_cfg.localStorageEnabled = o.value("localStorageEnabled").toBool(true);
        m_cfg.autoplayAudio       = o.value("autoplayAudio").toBool(true);
        m_cfg.smoothScroll        = o.value("smoothScroll").toBool(false);
        m_cfg.webglEnabled        = o.value("webglEnabled").toBool(true);
        m_cfg.tabSleepEnabled     = o.value("tabSleepEnabled").toBool(true);
        m_cfg.liteCssBoost        = o.value("liteCssBoost").toBool(true);
        m_cfg.forceDarkWeb        = o.value("forceDarkWeb").toBool(false);
        m_cfg.showBookmarksBar    = o.value("showBookmarksBar").toBool(true);
        m_cfg.allowScreenShare    = o.value("allowScreenShare").toBool(true);
        m_cfg.defaultZoom         = qBound(0.25, o.value("defaultZoom").toDouble(1.0), 3.0);
        m_cfg.searchEngine        = o.value("searchEngine").toString("DuckDuckGo");
    }

    void saveBrowserConfig() {
        QFile f(m_configPath);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
        QJsonObject o;
        o["blockTrackers"]       = m_cfg.blockTrackers;
        o["spoofDevice"]         = m_cfg.spoofDevice;
        o["spoofGpu"]            = m_cfg.spoofGpu;
        o["spoofTime"]           = m_cfg.spoofTime;
        o["spoofCanvas"]         = m_cfg.spoofCanvas;
        o["javascriptEnabled"]   = m_cfg.javascriptEnabled;
        o["localStorageEnabled"] = m_cfg.localStorageEnabled;
        o["autoplayAudio"]       = m_cfg.autoplayAudio;
        o["smoothScroll"]        = m_cfg.smoothScroll;
        o["webglEnabled"]        = m_cfg.webglEnabled;
        o["tabSleepEnabled"]     = m_cfg.tabSleepEnabled;
        o["liteCssBoost"]        = m_cfg.liteCssBoost;
        o["forceDarkWeb"]        = m_cfg.forceDarkWeb;
        o["showBookmarksBar"]    = m_cfg.showBookmarksBar;
        o["allowScreenShare"]    = m_cfg.allowScreenShare;
        o["defaultZoom"]         = m_cfg.defaultZoom;
        o["searchEngine"]        = m_cfg.searchEngine;
        f.write(QJsonDocument(o).toJson());
    }

    void loadBookmarks() {
        m_bookmarks.clear();
        QFile f(m_bookmarksPath);
        if (f.open(QIODevice::ReadOnly)) {
            QJsonArray arr = QJsonDocument::fromJson(f.readAll()).array();
            for (const auto& v : arr) {
                QJsonObject o = v.toObject();
                QString u = o.value("url").toString();
                if (!u.isEmpty()) m_bookmarks.push_back({o.value("title").toString(u), u});
            }
        }
        if (m_bookmarks.isEmpty()) {
            m_bookmarks = {
                {"YouTube", "https://youtube.com"},
                {"Discord", "https://discord.com/app"},
                {"Reddit",  "https://reddit.com"},
                {"GitHub",  "https://github.com"}
            };
        }
    }

    void saveBookmarks() {
        QFile f(m_bookmarksPath);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
        QJsonArray arr;
        for (const auto& b : m_bookmarks) {
            QJsonObject o;
            o["title"] = b.title;
            o["url"]   = b.url;
            arr.append(o);
        }
        f.write(QJsonDocument(arr).toJson());
    }

    int findBookmarkIndex(const QString& url) const {
        for (int i = 0; i < m_bookmarks.size(); ++i) {
            if (m_bookmarks[i].url == url) return i;
        }
        return -1;
    }

    void toggleCurrentBookmark() {
        auto* v = currentView();
        if (!v || m_homeViews.contains(v)) return;
        QString u = v->url().toString();
        if (u.isEmpty() || u.startsWith("data:") || u == "about:blank") return;

        int idx = findBookmarkIndex(u);
        if (idx >= 0) {
            m_bookmarks.removeAt(idx);
        } else {
            QString t = v->title().isEmpty() ? v->url().host() : v->title().left(22);
            m_bookmarks.push_back({t, u});
        }
        saveBookmarks();
        rebuildBookmarksBar();
        syncBookmarkStar();
    }

    void syncBookmarkStar() {
        auto* v = currentView();
        bool saved = (v && !m_homeViews.contains(v) && findBookmarkIndex(v->url().toString()) >= 0);
        m_btnBookmark->setText(saved ? "★" : "☆");
        m_btnBookmark->setStyleSheet(QString(
            "QPushButton { background: transparent; color: %1; border: none; border-radius: 14px; "
            "padding: 0px; margin: 0px; font-size: %2px; font-weight: 700; }"
            "QPushButton:hover { background: %3; }")
            .arg(saved ? "#f59e0b" : m_theme.textSecondary())
            .arg(m_theme.scaledFont(13))
            .arg(m_theme.hoverOverlay()));
    }

    void rebuildBookmarksBar() {
        if (!m_bookmarksLay) return;
        while (m_bookmarksLay->count() > 2) {
            QLayoutItem* it = m_bookmarksLay->takeAt(0);
            if (it->widget()) it->widget()->deleteLater();
            delete it;
        }

        for (int i = 0; i < m_bookmarks.size(); ++i) {
            const auto& bm = m_bookmarks[i];
            auto* b = new QPushButton(bm.title.left(18), m_bookmarksBar);
            b->setToolTip(bm.url);
            b->setCursor(Qt::PointingHandCursor);
            b->setStyleSheet(QString(
                "QPushButton { background: transparent; color: %1; border: none; border-radius: 5px; "
                "padding: 2px 8px; font-size: %2px; font-weight: 500; }"
                "QPushButton:hover { background: %3; color: %4; }")
                .arg(m_theme.textSecondary())
                .arg(m_theme.scaledFont(10))
                .arg(m_theme.hoverOverlay(), m_theme.textPrimary()));
            QString targetUrl = bm.url;
            connect(b, &QPushButton::clicked, this, [this, targetUrl]() { openUrl(targetUrl); });

            b->setContextMenuPolicy(Qt::CustomContextMenu);
            connect(b, &QPushButton::customContextMenuRequested, this, [this, b, targetUrl](const QPoint& pos) {
                QMenu m(this);
                m.setStyleSheet(contextMenuStyle());
                QAction* actNew = m.addAction("Open in New Tab");
                QAction* actDel = m.addAction("Remove Bookmark");
                QAction* ch = m.exec(b->mapToGlobal(pos));
                if (ch == actNew) newTab(targetUrl, true);
                else if (ch == actDel) {
                    int idx = findBookmarkIndex(targetUrl);
                    if (idx >= 0) {
                        m_bookmarks.removeAt(idx);
                        saveBookmarks();
                        rebuildBookmarksBar();
                        syncBookmarkStar();
                    }
                }
            });
            m_bookmarksLay->insertWidget(i, b);
        }
        m_bookmarksBar->setVisible(m_cfg.showBookmarksBar && !m_bookmarks.isEmpty() && !m_videoFullscreen);
    }

    void enforceTabSleep() {
        if (!m_cfg.tabSleepEnabled) return;
        qint64 now = m_uptime.elapsed();
        auto* active = currentView();
        bool changed = false;

        for (auto* v : m_views) {
            if (!v || !v->page() || v == active || m_homeViews.contains(v)) continue;
            if (v->page()->recentlyAudible() || m_sharingViews.contains(v)) continue;
            qint64 idleMs = now - m_tabLastActiveMs.value(v, now);
            if (idleMs > 45000 && v->page()->lifecycleState() == QWebEnginePage::LifecycleState::Active) {
                v->page()->setLifecycleState(QWebEnginePage::LifecycleState::Frozen);
                updateTabTitle(v, v->title());
                changed = true;
            }
        }
        if (changed) styleTabs();
    }

    void wakeTab(QWebEngineView* view) {
        if (!view || !view->page()) return;
        m_tabLastActiveMs[view] = m_uptime.elapsed();
        if (view->page()->lifecycleState() != QWebEnginePage::LifecycleState::Active) {
            view->page()->setLifecycleState(QWebEnginePage::LifecycleState::Active);
            updateTabTitle(view, view->title());
        }
    }

    void ensureDevToolsView() {
        if (!m_devToolsView) {
            m_devToolsView = new QWebEngineView(m_devPanel);
            m_devToolsView->setPage(new QWebEnginePage(m_profile, m_devToolsView));
            m_devBodyLay->addWidget(m_devToolsView, 1);
        }
    }

    void attachDevToolsToCurrent() {
        if (!m_devToolsOpen) return;
        ensureDevToolsView();
        for (auto* v : m_views) {
            if (v && v->page()) v->page()->setDevToolsPage(nullptr);
        }
        if (auto* v = currentView(); v && v->page()) {
            v->page()->setDevToolsPage(m_devToolsView->page());
        }
    }

    void prepareForShutdown() {
        if (m_closing) return;
        m_closing = true;
        if (m_pollTimer) m_pollTimer->stop();
        if (m_loadAnim) m_loadAnim->stop();
        if (m_drawerAnim) m_drawerAnim->stop();
        if (m_profile) disconnect(m_profile, nullptr, this, nullptr);
        m_devToolsOpen = false;
        stopFallbackCapture();
        if (!m_sharingViews.isEmpty()) {
            m_sharingViews.clear();
            m_sharingHost.clear();
            if (onScreenShareChanged) onScreenShareChanged(false, "");
        }
        for (auto* v : m_views) {
            if (v && v->page()) {
                v->page()->setDevToolsPage(nullptr);
                v->page()->setAudioMuted(true);
                v->page()->triggerAction(QWebEnginePage::Stop);
            }
        }
    }

    void openDevTools() {
        if (m_closing) return;
        m_devToolsOpen = true;
        ensureDevToolsView();
        m_devPanel->show();
        attachDevToolsToCurrent();
        if (m_devToggle) m_devToggle->setChecked(true, false);
    }

    void closeDevTools() {
        if (!m_devToolsOpen) return;
        m_devToolsOpen = false;
        for (auto* v : m_views) {
            if (v && v->page()) v->page()->setDevToolsPage(nullptr);
        }
        if (!m_closing) {
            if (m_devPanel) m_devPanel->hide();
            if (m_devToggle) m_devToggle->setChecked(false, false);
        }
    }

    void toggleDevTools() {
        if (m_devToolsOpen) closeDevTools();
        else openDevTools();
    }

    void syncMenuButtonStyle() {
        if (!m_btnShield) return;
        int sz = m_theme.scaled(28);
        m_btnShield->setFixedSize(sz, sz);
        QString bg = m_drawerOpen ? m_theme.effectiveAccent() : "transparent";
        QString fg = m_drawerOpen ? m_theme.accentButtonText() : m_theme.textPrimary();
        QString hoverBg = m_drawerOpen ? m_theme.accentHoverHex() : m_theme.hoverOverlay();
        m_btnShield->setStyleSheet(QString(
            "QPushButton { background: %1; color: %2; border: none; border-radius: %3px; "
            "padding: 0px; margin: 0px; font-size: %4px; font-weight: 700; }"
            "QPushButton:hover { background: %5; }")
            .arg(bg, fg).arg(sz / 2).arg(m_theme.scaledFont(16)).arg(hoverBg));
    }

    void setVideoFullscreen(bool on) {
        if (m_videoFullscreen == on) return;
        m_videoFullscreen = on;
        m_tabBar->setVisible(!on);
        m_navBar->setVisible(!on);
        m_loadBar->setVisible(!on);
        m_bookmarksBar->setVisible(!on && m_cfg.showBookmarksBar && !m_bookmarks.isEmpty());
        if (on) {
            m_findBar->hide();
            if (m_drawerOpen) toggleDrawer();
            m_wasMaximizedBeforeFs = m_win->isMaximized;
            if (!m_win->isMaximized) m_win->toggleMaximize();
        } else {
            if (!m_wasMaximizedBeforeFs && m_win->isMaximized) m_win->toggleMaximize();
        }
    }

    void openFindBar() {
        m_findBar->show();
        m_findEdit->setFocus();
        m_findEdit->selectAll();
    }

    void closeFindBar() {
        m_findBar->hide();
        if (auto* v = currentView()) {
            v->findText("");
            v->setFocus();
        }
    }

    QWebEngineView* currentView() const {
        return qobject_cast<QWebEngineView*>(m_pages->currentWidget());
    }

    void syncSecurityBadge(const QUrl& u) {
        QString scheme = u.scheme().toLower();
        QString txt = "NEW", col = m_theme.textSecondary();
        if (scheme == "https") { txt = "HTTPS"; col = "#10b981"; }
        else if (scheme == "http") { txt = "HTTP"; col = "#f59e0b"; }
        else if (scheme == "file") { txt = "LOCAL"; col = "#38bdf8"; }
        m_secBadge->setText(txt);
        m_secBadge->setStyleSheet(QString(
            "color: %1; background: %2; border: 1px solid %3; border-radius: 7px; "
            "padding: 0 7px; font-size: 9px; font-weight: 700;")
            .arg(col, m_theme.darkMode ? "rgba(39,39,42,140)" : "rgba(244,244,245,190)", m_theme.borderHex()));
    }

    void syncUrlBar(const QUrl& u) {
        QString str = u.toString();
        bool blank = str.startsWith("data:") || str == "about:blank";
        m_urlBar->setText(blank ? "" : str);
        syncSecurityBadge(blank ? QUrl() : u);
    }

    void toggleDrawer() {
        m_drawerOpen = !m_drawerOpen;
        syncMenuButtonStyle();
        int targetW = m_drawerOpen ? m_theme.scaled(292) : 0;
        if (m_drawerContent) m_drawerContent->setFixedWidth(m_theme.scaled(286));
        if (m_drawerOpen) m_drawer->show();

        int ms = m_theme.animMs(m_drawerOpen ? 220 : 175);
        m_drawerAnim->stop();
        if (ms <= 0) {
            m_drawer->setMaximumWidth(targetW);
            if (!m_drawerOpen) m_drawer->hide();
            return;
        }
        m_drawerAnim->setEasingCurve(m_drawerOpen ? QEasingCurve::OutCubic : QEasingCurve::InCubic);
        m_drawerAnim->setDuration(ms);
        m_drawerAnim->setStartValue(m_drawer->maximumWidth());
        m_drawerAnim->setEndValue(targetW);
        m_drawerAnim->start();
    }

    void animateLoadProgress(int p) {
        m_loadAnim->stop();
        if (p >= 100 || p <= 0) {
            m_loadBar->setValue(0);
            return;
        }
        m_loadAnim->setStartValue(m_loadBar->value());
        m_loadAnim->setEndValue(p);
        m_loadAnim->start();
    }

    QString searchUrlFor(const QString& query) const {
        QString q = QUrl::toPercentEncoding(query);
        if (m_cfg.searchEngine == "Google")       return "https://www.google.com/search?q=" + q;
        if (m_cfg.searchEngine == "Brave Search") return "https://search.brave.com/search?q=" + q;
        if (m_cfg.searchEngine == "Startpage")    return "https://www.startpage.com/do/search?q=" + q;
        return "https://duckduckgo.com/?q=" + q;
    }

    QString searchActionUrl() const {
        if (m_cfg.searchEngine == "Google")       return "https://www.google.com/search";
        if (m_cfg.searchEngine == "Brave Search") return "https://search.brave.com/search";
        if (m_cfg.searchEngine == "Startpage")    return "https://www.startpage.com/do/search";
        return "https://duckduckgo.com/";
    }

    void setZoom(double z) {
        double clamped = qBound(0.25, z, 3.0);
        if (auto* v = currentView()) {
            v->setZoomFactor(clamped);
            m_btnZoomReset->setText(QString::number(qRound(clamped * 100.0)) + "%");
        }
    }

    void adjustZoom(double delta) {
        if (auto* v = currentView()) setZoom(v->zoomFactor() + delta);
    }

    void syncZoomButton() {
        if (auto* v = currentView()) {
            m_btnZoomReset->setText(QString::number(qRound(v->zoomFactor() * 100.0)) + "%");
        }
    }

    void toggleCurrentTabMute() {
        auto* v = currentView();
        if (!v || !v->page()) return;
        v->page()->setAudioMuted(!v->page()->isAudioMuted());
        syncAudioButton();
    }

    void syncAudioButton() {
        auto* v = currentView();
        bool muted = (v && v->page()) ? v->page()->isAudioMuted() : false;
        bool playing = (v && v->page()) ? v->page()->recentlyAudible() : false;

        if (muted) m_btnAudio->setText("MUTE");
        else if (playing) m_btnAudio->setText("PLAY");
        else m_btnAudio->setText("SND");

        QString bg = muted ? (m_theme.darkMode ? "rgba(127,29,29,120)" : "#fee2e2") : "transparent";
        QString fg = muted ? "#ef4444" : (playing ? "#10b981" : m_theme.textSecondary());
        m_btnAudio->setStyleSheet(QString(
            "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 10px; "
            "padding: 3px 9px; font-size: %4px; font-weight: 700; }"
            "QPushButton:hover { border-color: %5; color: %6; }")
            .arg(bg, fg, m_theme.borderHex())
            .arg(m_theme.scaledFont(10))
            .arg(m_theme.effectiveAccent(), m_theme.textPrimary()));
    }

    void addTabPill(QWebEngineView* view) {
        auto* pill = new QFrame(m_tabStripHost);
        pill->setFixedHeight(m_theme.scaled(26));
        pill->setMinimumWidth(m_theme.scaled(112));
        pill->setMaximumWidth(m_theme.scaled(196));
        auto* pl = new QHBoxLayout(pill);
        pl->setContentsMargins(10, 0, 5, 0);
        pl->setSpacing(5);
        pl->setAlignment(Qt::AlignVCenter);

        auto* btnTitle = new TabPillButton("New Tab", pill);
        btnTitle->setCursor(Qt::PointingHandCursor);
        btnTitle->setFixedHeight(m_theme.scaled(22));
        btnTitle->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        connect(btnTitle, &QPushButton::clicked, this, [this, view]() {
            int idx = m_views.indexOf(view);
            if (idx >= 0) switchTab(idx);
        });
        btnTitle->onMiddleClick = [this, view]() {
            int idx = m_views.indexOf(view);
            if (idx >= 0) closeTab(idx);
        };

        auto* btnX = new QPushButton("×", pill);
        int xSz = m_theme.scaled(17);
        btnX->setFixedSize(xSz, xSz);
        btnX->setCursor(Qt::PointingHandCursor);
        btnX->setStyleSheet(QString(
            "QPushButton { background: transparent; color: %1; border: none; border-radius: %2px; "
            "padding: 0px; margin: 0px; font-size: 13px; font-weight: 600; }"
            "QPushButton:hover { background: rgba(239,68,68,45); color: #ef4444; }")
            .arg(m_theme.textSecondary()).arg(xSz / 2));
        connect(btnX, &QPushButton::clicked, this, [this, view]() {
            int idx = m_views.indexOf(view);
            if (idx >= 0) closeTab(idx);
        });

        pl->addWidget(btnTitle, 1, Qt::AlignVCenter);
        pl->addWidget(btnX, 0, Qt::AlignVCenter);
        m_tabsStrip->insertWidget(m_tabPills.size(), pill);

        m_tabPills.push_back(pill);
        m_tabTitleBtns.push_back(btnTitle);
        updateTabTitle(view, view->title());
        styleTabs();
    }

    void updateTabTitle(QWebEngineView* view, const QString& title) {
        int i = m_views.indexOf(view);
        if (i >= 0 && i < m_tabTitleBtns.size()) {
            QString prefix;
            if (view->page()) {
                if (view->page()->lifecycleState() == QWebEnginePage::LifecycleState::Frozen) prefix = "[Z] ";
                else if (view->page()->isAudioMuted()) prefix = "[M] ";
                else if (view->page()->recentlyAudible()) prefix = "[A] ";
            }
            QString shortTitle = title.isEmpty() ? "New Tab" : title;
            if (shortTitle.length() > 18) shortTitle = shortTitle.left(17) + "...";
            m_tabTitleBtns[i]->setText(prefix + shortTitle);
        }
        if (view == currentView()) {
            m_win->setWindowTitleText("Browser — " + (title.isEmpty() ? "New Tab" : title.left(34)));
        }
    }

    void switchTab(int idx) {
        if (idx < 0 || idx >= m_views.size()) return;
        if (auto* prev = currentView()) {
            m_tabLastActiveMs[prev] = m_uptime.elapsed();
        }
        m_pages->setCurrentIndex(idx);
        auto* v = m_views[idx];
        wakeTab(v);
        syncUrlBar(v->url());
        m_win->setWindowTitleText("Browser — " + (v->title().isEmpty() ? "New Tab" : v->title().left(34)));
        m_loadBar->setValue(0);
        m_isLoadingCurrent = false;
        m_btnReload->setText("↻");
        syncZoomButton();
        syncAudioButton();
        syncBookmarkStar();
        if (m_devToolsOpen) attachDevToolsToCurrent();
        styleTabs();
    }

    void closeTab(int idx) {
        if (idx < 0 || idx >= m_views.size()) return;
        auto* v = m_views[idx];
        QString u = v->url().toString();
        if (!u.isEmpty() && !u.startsWith("data:") && u != "about:blank") {
            m_closedTabUrls.push_back(u);
            if (m_closedTabUrls.size() > 15) m_closedTabUrls.removeFirst();
        }

        if (m_views.size() <= 1) {
            loadHomePage(m_views[0]);
            return;
        }

        m_homeViews.remove(v);
        m_tabLastActiveMs.remove(v);
        m_views.removeAt(idx);
        m_pages->removeWidget(v);

        if (idx < m_tabPills.size()) {
            QFrame* pill = m_tabPills.takeAt(idx);
            m_tabTitleBtns.removeAt(idx);
            m_tabsStrip->removeWidget(pill);
            pill->deleteLater();
        }

        if (v) {
            v->disconnect(this);
            if (auto* p = v->page()) {
                p->disconnect(this);
                p->setDevToolsPage(nullptr);
                p->setAudioMuted(true);
                p->triggerAction(QWebEnginePage::Stop);
            }
            v->hide();
            v->setParent(nullptr);
            v->deleteLater();
        }

        switchTab(qMin(idx, m_views.size() - 1));
    }

    void reopenClosedTab() {
        if (m_closedTabUrls.isEmpty()) return;
        QString u = m_closedTabUrls.takeLast();
        newTab(u, true);
    }

    void styleTabs() {
        int cur = m_pages->currentIndex();
        QString hoverBg = m_theme.hoverOverlay();
        for (int i = 0; i < m_tabPills.size(); ++i) {
            bool active = (i == cur);
            bool frozen = (i < m_views.size() && m_views[i]->page() &&
                           m_views[i]->page()->lifecycleState() == QWebEnginePage::LifecycleState::Frozen);
            QString bg = active ? (m_theme.darkMode ? "#202026" : "#ffffff") : "transparent";
            QString brd = active ? m_theme.effectiveAccent() : "transparent";
            m_tabPills[i]->setStyleSheet(QString(
                "QFrame { background: %1; border: 1px solid %2; border-radius: 7px; }"
                "QFrame:hover { background: %3; }")
                .arg(bg, brd, active ? bg : hoverBg));

            QString fg = active ? m_theme.textPrimary()
                       : (frozen ? "#52525b" : m_theme.textSecondary());
            m_tabTitleBtns[i]->setStyleSheet(QString(
                "QPushButton { background: transparent; color: %1; border: none; padding: 0px; margin: 0px; text-align: left; font-size: %2px; font-weight: %3; }")
                .arg(fg).arg(m_theme.scaledFont(11)).arg(active ? "600" : "normal"));
        }
    }

    QString contextMenuStyle() const {
        return QString(
            "QMenu { background: %1; color: %2; border: 1px solid %3; border-radius: 9px; padding: 5px; }"
            "QMenu::item { padding: 6px 14px; border-radius: 5px; background: transparent; }"
            "QMenu::item:selected { background: %4; color: %5; }"
            "QMenu::item:disabled { color: #71717a; }"
            "QMenu::separator { height: 1px; background: %3; margin: 4px 6px; }")
            .arg(m_theme.darkMode ? "#18181b" : "#ffffff",
                 m_theme.textPrimary(),
                 m_theme.borderHex(),
                 m_theme.effectiveAccent(),
                 m_theme.accentButtonText());
    }

    void handleDownload(QWebEngineDownloadRequest* dl) {
        if (!dl) return;
        QString defaultDir = QDir(OSPath::activeHome(m_theme.sandboxMode)).filePath("Downloads");
        QDir().mkpath(defaultDir);
        QString suggested = dl->downloadFileName();
        if (suggested.isEmpty()) suggested = "download";

        QFileDialog dlg(nullptr, "Save Download", QDir(defaultDir).filePath(suggested));
        dlg.setAcceptMode(QFileDialog::AcceptSave);
        dlg.setOption(QFileDialog::DontUseNativeDialog, true);
        dlg.setWindowFlags(Qt::Dialog | Qt::WindowTitleHint | Qt::WindowCloseButtonHint);
        dlg.setStyleSheet(buildGlobalDialogStyle(m_theme));
        fixFileDialog(&dlg, m_theme.darkMode);
        applyTosFileDialogSandbox(dlg, m_theme);

        if (dlg.exec() != QDialog::Accepted || dlg.selectedFiles().isEmpty()) {
            dl->cancel();
            return;
        }

        QString target = dlg.selectedFiles().first();
        if (m_theme.sandboxMode && !OSPath::isInsideSandbox(target)) {
            QMessageBox::warning(this, "Sandbox Mode", "Downloads must be saved inside ~/TOS_Space.");
            dl->cancel();
            return;
        }

        QFileInfo fi(target);
        dl->setDownloadDirectory(fi.absolutePath());
        dl->setDownloadFileName(fi.fileName());
        m_activeDownload = dl;
        m_lastDownloadPath = target;

        m_dlLabel->setText("Downloading " + fi.fileName() + "...");
        m_dlProg->setValue(0);
        m_dlProg->show();
        m_btnDlOpen->hide();
        m_btnDlCancel->show();
        m_dlBar->show();

        connect(dl, &QWebEngineDownloadRequest::receivedBytesChanged, this, [this, dl, name = fi.fileName()]() {
            qint64 tot = dl->totalBytes();
            qint64 rec = dl->receivedBytes();
            if (tot > 0) {
                int pct = qBound(0, int((rec * 100) / tot), 100);
                m_dlProg->setValue(pct);
                m_dlLabel->setText(QString("Downloading %1 (%2% · %3 MB)")
                    .arg(name).arg(pct).arg(rec / (1024.0 * 1024.0), 0, 'f', 1));
            } else {
                m_dlLabel->setText(QString("Downloading %1 (%2 MB)")
                    .arg(name).arg(rec / (1024.0 * 1024.0), 0, 'f', 1));
            }
        });

        connect(dl, &QWebEngineDownloadRequest::stateChanged, this, [this, name = fi.fileName()](QWebEngineDownloadRequest::DownloadState st) {
            if (st == QWebEngineDownloadRequest::DownloadCompleted) {
                m_dlProg->setValue(100);
                m_dlLabel->setText("Downloaded: " + name);
                m_btnDlCancel->hide();
                m_btnDlOpen->show();
            } else if (st == QWebEngineDownloadRequest::DownloadCancelled) {
                m_dlLabel->setText("Download cancelled: " + name);
                m_btnDlCancel->hide();
            } else if (st == QWebEngineDownloadRequest::DownloadInterrupted) {
                m_dlLabel->setText("Download failed: " + name);
                m_btnDlCancel->hide();
            }
        });

        dl->accept();
    }

    void loadDisabledScripts() {
        m_disabledScripts.clear();
        QFile f(QDir(m_scriptsDir).filePath(".disabled"));
        if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
            QTextStream in(&f);
            while (!in.atEnd()) {
                QString line = in.readLine().trimmed();
                if (!line.isEmpty()) m_disabledScripts.insert(line);
            }
        }
    }

    void saveDisabledScripts() {
        QFile f(QDir(m_scriptsDir).filePath(".disabled"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
            QTextStream out(&f);
            for (const QString& name : m_disabledScripts) out << name << "\n";
        }
    }

    QString parseScriptName(const QString& code, const QString& fallback) const {
        static const QRegularExpression re(R"(//\s*@name\s+([^\r\n]+))");
        auto m = re.match(code);
        if (m.hasMatch()) return m.captured(1).trimmed();
        return fallback;
    }

    void scanUserScripts() {
        m_userScripts.clear();
        QDir dir(m_scriptsDir);
        QFileInfoList files = dir.entryInfoList({"*.js"}, QDir::Files, QDir::Name);
        for (const QFileInfo& fi : files) {
            UserScriptEntry entry;
            entry.fileName = fi.fileName();
            entry.filePath = fi.absoluteFilePath();
            entry.enabled = !m_disabledScripts.contains(entry.fileName);

            QFile f(entry.filePath);
            if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
                QString head = QString::fromUtf8(f.read(2048));
                entry.displayName = parseScriptName(head, fi.completeBaseName());
            } else {
                entry.displayName = fi.completeBaseName();
            }
            m_userScripts.push_back(entry);
        }
    }

    void installUserScript() {
        QFileDialog dlg(nullptr, "Add Userscript (.js)", OSPath::activeHome(m_theme.sandboxMode), "JavaScript Files (*.js)");
        dlg.setFileMode(QFileDialog::ExistingFile);
        dlg.setOption(QFileDialog::DontUseNativeDialog, true);
        dlg.setWindowFlags(Qt::Dialog | Qt::WindowTitleHint | Qt::WindowCloseButtonHint);
        dlg.setStyleSheet(buildGlobalDialogStyle(m_theme));
        fixFileDialog(&dlg, m_theme.darkMode);
        applyTosFileDialogSandbox(dlg, m_theme);

        if (dlg.exec() != QDialog::Accepted || dlg.selectedFiles().isEmpty()) return;

        QString srcPath = dlg.selectedFiles().first();
        QFileInfo fi(srcPath);
        QString dstPath = QDir(m_scriptsDir).filePath(fi.fileName());

        if (QFile::exists(dstPath)) QFile::remove(dstPath);
        if (!QFile::copy(srcPath, dstPath)) {
            QMessageBox::warning(nullptr, "Userscript Error", "Could not copy script into Userscripts folder.");
            return;
        }

        m_disabledScripts.remove(fi.fileName());
        saveDisabledScripts();
        scanUserScripts();
        rebuildUserScriptsList();
        applyBrowserConfig(true);
    }

    void injectUserScripts() {
        for (const auto& entry : m_userScripts) {
            if (!entry.enabled) continue;
            QFile f(entry.filePath);
            if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
            QString code = QString::fromUtf8(f.readAll());
            if (code.trimmed().isEmpty()) continue;

            QWebEngineScript script;
            script.setName("tos_us_" + entry.fileName);
            script.setSourceCode(code);
            if (code.contains("@run-at") && code.contains("document-start")) {
                script.setInjectionPoint(QWebEngineScript::DocumentCreation);
            } else {
                script.setInjectionPoint(QWebEngineScript::DocumentReady);
            }
            script.setWorldId(QWebEngineScript::MainWorld);
            script.setRunsOnSubFrames(false);
            m_profile->scripts()->insert(script);
        }
    }

    void rebuildUserScriptsList() {
        if (!m_scriptsListLayout) return;
        QLayoutItem* item;
        while ((item = m_scriptsListLayout->takeAt(0)) != nullptr) {
            if (item->widget()) item->widget()->deleteLater();
            delete item;
        }

        if (m_userScripts.isEmpty()) {
            auto* empty = new QLabel("No userscripts installed.", m_drawer);
            empty->setStyleSheet(QString("color: %1; font-size: 11px; background: transparent; border: none;")
                                     .arg(m_theme.textSecondary()));
            m_scriptsListLayout->addWidget(empty);
            return;
        }

        for (int i = 0; i < m_userScripts.size(); ++i) {
            const auto& us = m_userScripts[i];
            auto* rowFrame = new QFrame(m_drawer);
            rowFrame->setStyleSheet(QString(
                "QFrame { background: %1; border: 1px solid %2; border-radius: 7px; }")
                .arg(m_theme.darkMode ? "rgba(39,39,42,150)" : "rgba(244,244,245,190)",
                     m_theme.borderHex()));
            auto* rl = new QHBoxLayout(rowFrame);
            rl->setContentsMargins(9, 6, 6, 6);
            rl->setSpacing(5);

            auto* lbl = new QLabel(us.displayName, rowFrame);
            lbl->setToolTip(us.filePath);
            lbl->setStyleSheet(QString("color: %1; font-size: 11px; font-weight: 600; border: none; background: transparent;")
                                   .arg(m_theme.textPrimary()));
            rl->addWidget(lbl, 1);

            QString fileName = us.fileName;
            QString filePath = us.filePath;
            bool isOn = us.enabled;

            auto* togBtn = new QPushButton(isOn ? "On" : "Off", rowFrame);
            togBtn->setCursor(Qt::PointingHandCursor);
            togBtn->setStyleSheet(QString(
                "QPushButton { background: %1; color: #ffffff; border: none; border-radius: 5px; padding: 3px 8px; font-size: 10px; font-weight: 700; }")
                .arg(isOn ? "#10b981" : "#52525b"));
            connect(togBtn, &QPushButton::clicked, this, [this, fileName, isOn]() {
                if (isOn) m_disabledScripts.insert(fileName);
                else m_disabledScripts.remove(fileName);
                saveDisabledScripts();
                scanUserScripts();
                rebuildUserScriptsList();
                applyBrowserConfig(true);
            });
            rl->addWidget(togBtn);

            auto* delBtn = new QPushButton("×", rowFrame);
            delBtn->setCursor(Qt::PointingHandCursor);
            delBtn->setStyleSheet(
                "QPushButton { background: transparent; color: #ef4444; border: none; padding: 2px 5px; font-size: 13px; font-weight: bold; }"
                "QPushButton:hover { background: rgba(239,68,68,35); border-radius: 4px; }");
            connect(delBtn, &QPushButton::clicked, this, [this, fileName, filePath]() {
                QFile::remove(filePath);
                m_disabledScripts.remove(fileName);
                saveDisabledScripts();
                scanUserScripts();
                rebuildUserScriptsList();
                applyBrowserConfig(true);
            });
            rl->addWidget(delBtn);

            m_scriptsListLayout->addWidget(rowFrame);
        }
    }

    QFrame* buildDrawer() {
        auto* drawer = new QFrame(this);
        drawer->setObjectName("BrowserDrawer");
        auto* outer = new QVBoxLayout(drawer);
        outer->setContentsMargins(0, 0, 0, 0);
        outer->setSpacing(0);

        auto* scroll = new QScrollArea(drawer);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

        m_drawerContent = new QWidget(scroll);
        m_drawerContent->setStyleSheet("background: transparent;");
        m_drawerContent->setFixedWidth(m_theme.scaled(286));
        auto* content = m_drawerContent;
        auto* lay = new QVBoxLayout(content);
        lay->setContentsMargins(14, 14, 14, 14);
        lay->setSpacing(10);

        auto addSection = [&](const QString& title) {
            auto* s = new QLabel(title, content);
            m_drawerSections.push_back(s);
            lay->addWidget(s);
        };

        auto addToggleRow = [&](const QString& title, const QString& desc, bool initial,
                                std::function<void(bool)> onChange, bool reloadOnToggle = true) -> ToggleSwitch* {
            auto* row = new QHBoxLayout();
            row->setContentsMargins(0, 0, 0, 0);
            row->setSpacing(8);

            auto* col = new QVBoxLayout();
            col->setSpacing(1);
            auto* t = new QLabel(title, content);
            auto* d = new QLabel(desc, content);
            d->setWordWrap(true);
            m_drawerHeadings.push_back(t);
            m_drawerSubs.push_back(d);
            col->addWidget(t);
            col->addWidget(d);

            auto* sw = new ToggleSwitch(initial, content);
            sw->onToggled = [this, onChange, reloadOnToggle](bool on) {
                onChange(on);
                if (reloadOnToggle) {
                    saveBrowserConfig();
                    applyBrowserConfig(true);
                }
            };
            m_drawerSwitches.push_back(sw);

            row->addLayout(col, 1);
            row->addWidget(sw);
            lay->addLayout(row);
            return sw;
        };

        addSection("DEVELOPER");

        m_devToggle = addToggleRow("DevTools / Inspector", "Inspect elements, console, and network (F12).",
                                   false, [this](bool on) {
                                       if (on) openDevTools();
                                       else closeDevTools();
                                   }, false);

        addSection("PERFORMANCE (DISCORD / REDDIT)");

        addToggleRow("Auto-Sleep Tabs", "Freezes idle background tabs after 45s to save RAM/CPU.",
                     m_cfg.tabSleepEnabled, [this](bool on) { m_cfg.tabSleepEnabled = on; });
        addToggleRow("Lite CSS Boost", "Cuts heavy blur/animation lag on Discord & Reddit.",
                     m_cfg.liteCssBoost, [this](bool on) { m_cfg.liteCssBoost = on; });
        addToggleRow("WebGL", "Disable for lower CPU load on software rendering.",
                     m_cfg.webglEnabled, [this](bool on) { m_cfg.webglEnabled = on; });
        addToggleRow("Smooth Scroll", "Off = snappier scrolling on heavy feeds.",
                     m_cfg.smoothScroll, [this](bool on) { m_cfg.smoothScroll = on; });

        addSection("BROWSER & DISPLAY");

        auto* seRow = new QHBoxLayout();
        auto* seLbl = new QLabel("Search Engine", content);
        m_drawerHeadings.push_back(seLbl);
        m_searchCombo = new QComboBox(content);
        m_searchCombo->addItems({"DuckDuckGo", "Google", "Brave Search", "Startpage"});
        m_searchCombo->setCurrentText(m_cfg.searchEngine);
        connect(m_searchCombo, &QComboBox::currentTextChanged, this, [this](const QString& val) {
            m_cfg.searchEngine = val;
            m_urlBar->setPlaceholderText("Search with " + val + " or enter URL");
            saveBrowserConfig();
        });
        seRow->addWidget(seLbl, 1);
        seRow->addWidget(m_searchCombo);
        lay->addLayout(seRow);

        auto* dzRow = new QHBoxLayout();
        auto* dzLbl = new QLabel("Default Zoom", content);
        m_drawerHeadings.push_back(dzLbl);
        auto* dzMinus = new QPushButton("−", content);
        auto* dzPlus  = new QPushButton("+", content);
        dzMinus->setCursor(Qt::PointingHandCursor);
        dzPlus->setCursor(Qt::PointingHandCursor);
        m_drawerSmallBtns.push_back(dzMinus);
        m_drawerSmallBtns.push_back(dzPlus);
        m_defZoomLbl = new QLabel(QString::number(qRound(m_cfg.defaultZoom * 100.0)) + "%", content);
        m_drawerSubs.push_back(m_defZoomLbl);

        auto setDefZoom = [this](double z) {
            m_cfg.defaultZoom = qBound(0.25, z, 3.0);
            m_defZoomLbl->setText(QString::number(qRound(m_cfg.defaultZoom * 100.0)) + "%");
            for (auto* v : m_views) v->setZoomFactor(m_cfg.defaultZoom);
            syncZoomButton();
            saveBrowserConfig();
        };
        connect(dzMinus, &QPushButton::clicked, this, [this, setDefZoom]() { setDefZoom(m_cfg.defaultZoom - 0.10); });
        connect(dzPlus,  &QPushButton::clicked, this, [this, setDefZoom]() { setDefZoom(m_cfg.defaultZoom + 0.10); });

        dzRow->addWidget(dzLbl, 1);
        dzRow->addWidget(dzMinus);
        dzRow->addWidget(m_defZoomLbl);
        dzRow->addWidget(dzPlus);
        lay->addLayout(dzRow);

        m_bookmarksToggle = addToggleRow("Bookmarks Bar", "Show quick bookmarks under the address bar.",
                     m_cfg.showBookmarksBar, [this](bool on) {
                         m_cfg.showBookmarksBar = on;
                         saveBrowserConfig();
                         m_bookmarksBar->setVisible(on && !m_bookmarks.isEmpty() && !m_videoFullscreen);
                     }, false);
        addToggleRow("Force Dark Pages", "Inject dark theme onto bright white websites.",
                     m_cfg.forceDarkWeb, [this](bool on) { m_cfg.forceDarkWeb = on; });
        addToggleRow("Autoplay Audio", "Allow media sound immediately.",
                     m_cfg.autoplayAudio, [this](bool on) { m_cfg.autoplayAudio = on; });
        addToggleRow("Local Storage", "Required by Discord, YouTube, and web apps.",
                     m_cfg.localStorageEnabled, [this](bool on) { m_cfg.localStorageEnabled = on; });
        addToggleRow("JavaScript", "Disable on untrusted pages for max speed.",
                     m_cfg.javascriptEnabled, [this](bool on) { m_cfg.javascriptEnabled = on; });

        addSection("PRIVACY SHIELD");

        m_blockedStat = new QLabel("Blocked trackers: 0", content);
        m_drawerSubs.push_back(m_blockedStat);
        lay->addWidget(m_blockedStat);

        addToggleRow("Allow Screen Share", "Accept browser share requests (T OS window only).",
                     m_cfg.allowScreenShare, [this](bool on) {
                         m_cfg.allowScreenShare = on;
                         saveBrowserConfig();
                         for (auto* v : m_views) {
                             if (v && v->page()) applyPageSettings(v->page());
                         }
                         if (!on) stopScreenShare();
                     }, false);
        addToggleRow("Block Trackers", "Blocks ad/telemetry domains (YouTube safe).",
                     m_cfg.blockTrackers, [this](bool on) { m_cfg.blockTrackers = on; });
        addToggleRow("Spoof OS / CPU", "Reports generic Win32 / 4-core CPU.",
                     m_cfg.spoofDevice, [this](bool on) { m_cfg.spoofDevice = on; });
        addToggleRow("Spoof GPU", "Masks WebGL renderer as Intel Iris.",
                     m_cfg.spoofGpu, [this](bool on) { m_cfg.spoofGpu = on; });
        addToggleRow("Spoof Time", "Forces UTC timezone & coarse clock.",
                     m_cfg.spoofTime, [this](bool on) { m_cfg.spoofTime = on; });
        addToggleRow("Canvas Noise", "Non-destructive canvas fingerprint protection.",
                     m_cfg.spoofCanvas, [this](bool on) { m_cfg.spoofCanvas = on; });

        addSection("USERSCRIPTS (.JS)");

        auto* usBtnRow = new QHBoxLayout();
        usBtnRow->setSpacing(6);
        auto* btnAddScript = new QPushButton("Add .js", content);
        auto* btnReloadScripts = new QPushButton("Reload", content);
        btnAddScript->setCursor(Qt::PointingHandCursor);
        btnReloadScripts->setCursor(Qt::PointingHandCursor);
        m_drawerSmallBtns.push_back(btnAddScript);
        m_drawerSmallBtns.push_back(btnReloadScripts);
        connect(btnAddScript, &QPushButton::clicked, this, [this]() { installUserScript(); });
        connect(btnReloadScripts, &QPushButton::clicked, this, [this]() {
            scanUserScripts();
            rebuildUserScriptsList();
            applyBrowserConfig(true);
        });
        usBtnRow->addWidget(btnAddScript, 1);
        usBtnRow->addWidget(btnReloadScripts, 1);
        lay->addLayout(usBtnRow);

        m_scriptsListLayout = new QVBoxLayout();
        m_scriptsListLayout->setContentsMargins(0, 2, 0, 2);
        m_scriptsListLayout->setSpacing(6);
        lay->addLayout(m_scriptsListLayout);

        lay->addStretch();

        m_btnClearData = new QPushButton("Clear Cookies && Cache", content);
        m_btnClearData->setCursor(Qt::PointingHandCursor);
        connect(m_btnClearData, &QPushButton::clicked, this, [this]() {
            m_profile->cookieStore()->deleteAllCookies();
            m_profile->clearHttpCache();
            if (auto* v = currentView()) v->reload();
        });
        lay->addWidget(m_btnClearData);

        scroll->setWidget(content);
        outer->addWidget(scroll);
        return drawer;
    }

    static bool isLikelyBlackPixmap(const QPixmap& pm) {
        if (pm.isNull() || pm.width() < 4 || pm.height() < 4) return true;
        QImage tiny = pm.scaled(16, 16, Qt::IgnoreAspectRatio, Qt::FastTransformation).toImage();
        for (int y = 0; y < tiny.height(); ++y) {
            for (int x = 0; x < tiny.width(); ++x) {
                QColor c = tiny.pixelColor(x, y);
                if (c.red() > 8 || c.green() > 8 || c.blue() > 8) return false;
            }
        }
        return true;
    }

    QPixmap captureTosFrame() {
        QWidget* topWin = this->window();
        if (!topWin || !topWin->isVisible()) return {};
        QScreen* scr = topWin->screen() ? topWin->screen() : QGuiApplication::primaryScreen();

        auto tryWinId = [&]() -> QPixmap {
            return scr ? scr->grabWindow(topWin->winId()) : QPixmap();
        };
        auto tryRootCrop = [&]() -> QPixmap {
            if (!scr) return {};
            QPoint tl = topWin->mapToGlobal(QPoint(0, 0));
            return scr->grabWindow(0, tl.x(), tl.y(), topWin->width(), topWin->height());
        };
        auto tryWidgetGrab = [&]() -> QPixmap {
            return topWin->grab();
        };

        if (m_captureMethod == 0) {
            QPixmap pm = tryWinId();
            if (!pm.isNull() && !isLikelyBlackPixmap(pm)) return pm;
            m_captureMethod = 1;
        }
        if (m_captureMethod == 1) {
            QPixmap pm = tryRootCrop();
            if (!pm.isNull() && !isLikelyBlackPixmap(pm)) return pm;
            m_captureMethod = 2;
        }
        QPixmap pm = tryWidgetGrab();
        if (!pm.isNull()) return pm;
        return tryRootCrop();
    }

    bool confirmTosScreenShare(const QString& host) {
        auto ans = QMessageBox::question(
            this->window(), "Share T OS Screen",
            QString("%1 wants to share your T OS Desktop window.\nAllow access?").arg(host.isEmpty() ? "This website" : host));
        return ans == QMessageBox::Yes;
    }

    void markTabSharing(QWebEngineView* view, const QString& host) {
        if (!view) return;
        m_sharingViews.insert(view);
        m_sharingHost = host.isEmpty() ? "Browser" : host;
        syncShareIndicator();
    }

    void syncShareIndicator() {
        bool active = !m_sharingViews.isEmpty();
        if (m_btnShareStop) {
            m_btnShareStop->setVisible(active);
            if (active) {
                m_btnShareStop->setToolTip(QString("Sharing T OS with %1 — click to stop").arg(m_sharingHost));
                m_btnShareStop->setStyleSheet(QString(
                    "QPushButton { background: #dc2626; color: #ffffff; border: none; border-radius: 10px; "
                    "padding: 3px 10px; font-size: %1px; font-weight: 700; }"
                    "QPushButton:hover { background: #b91c1c; }")
                    .arg(m_theme.scaledFont(10)));
            }
        }
        if (onScreenShareChanged) {
            onScreenShareChanged(active, active ? m_sharingHost : "");
        }
    }

    void pollActiveScreenShares() {
        if (m_sharingViews.isEmpty()) return;
        const QSet<QWebEngineView*> snapshot = m_sharingViews;
        for (auto* v : snapshot) {
            if (!v || !v->page() || !m_views.contains(v)) {
                m_sharingViews.remove(v);
                if (m_fallbackView == v) stopFallbackCapture();
                syncShareIndicator();
                continue;
            }
        }
    }

#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
    void handleDesktopMediaRequest(QWebEngineView* view, QWebEnginePage* page, const QWebEngineDesktopMediaRequest& req) {
        Q_UNUSED(view);
        if (page) page->runJavaScript("window.__tosNativeUnavailable = true;");
        req.cancel();
    }
#endif

    void stopFallbackCapture() {
        if (m_fallbackTimer) {
            m_fallbackTimer->stop();
        }
        m_fallbackView = nullptr;
        m_fallbackFrameInFlight = false;
    }

    void beginFallbackStream(QWebEngineView* view, QWebEnginePage* page, const QString& host) {
        if (!view || !page || m_closing) return;
        stopFallbackCapture();
        m_fallbackView = view;
        m_fallbackFrameInFlight = false;
        m_previewTick = 0;
        markTabSharing(view, host);

        QWidget* topWin = this->window();
        int capW = 960, capH = 540;
        if (topWin && topWin->width() > 0 && topWin->height() > 0) {
            QSize scaled = topWin->size().scaled(960, 540, Qt::KeepAspectRatio);
            capW = qMax(320, scaled.width() & ~1);
            capH = qMax(180, scaled.height() & ~1);
        }

        page->runJavaScript(QString("if (window.__tosFallbackResolve) window.__tosFallbackResolve(%1, %2);")
                            .arg(capW).arg(capH));

        if (!m_fallbackTimer) {
            m_fallbackTimer = new QTimer(this);
            m_fallbackTimer->setInterval(40);
            connect(m_fallbackTimer, &QTimer::timeout, this, [this]() {
                pushFallbackFrame();
            });
        }
        m_fallbackTimer->start();
        pushFallbackFrame();
    }

    void startFallbackCapture(QWebEngineView* view, QWebEnginePage* page) {
        if (!view || !page || m_closing) return;
        if (!m_cfg.allowScreenShare) {
            page->runJavaScript("if (window.__tosFallbackReject) window.__tosFallbackReject();");
            return;
        }

        QString host = page->url().host();
        if (host.isEmpty()) host = page->url().toString();

        if (onRequestScreenShare) {
            QPointer<QWebEngineView> safeV(view);
            QPointer<QWebEnginePage> safeP(page);
            onRequestScreenShare(host, [this, safeV, safeP, host](bool allowed) {
                if (m_closing || !safeV || !safeP) return;
                if (!allowed) {
                    safeP->runJavaScript("if (window.__tosFallbackReject) window.__tosFallbackReject();");
                    return;
                }
                beginFallbackStream(safeV, safeP, host);
            });
            return;
        }

        if (!confirmTosScreenShare(host)) {
            page->runJavaScript("if (window.__tosFallbackReject) window.__tosFallbackReject();");
            return;
        }
        beginFallbackStream(view, page, host);
    }

    void pushFallbackFrame() {
        if (m_closing || m_fallbackFrameInFlight || !m_fallbackView || !m_fallbackView->page()) return;

        QPixmap pm = captureTosFrame();
        if (pm.isNull()) return;

        if (onScreenShareFrame && ((m_previewTick++ % 3) == 0)) {
            onScreenShareFrame(pm);
        }

        QImage rawImg = pm.toImage();
        if (rawImg.isNull()) return;

        m_fallbackFrameInFlight = true;
        QPointer<BrowserWidget> safeSelf(this);
        QPointer<QWebEngineView> safeView = m_fallbackView;

        std::thread([safeSelf, safeView, img = std::move(rawImg)]() mutable {
            if (img.width() > 960 || img.height() > 540) {
                img = img.scaled(960, 540, Qt::KeepAspectRatio, Qt::FastTransformation);
            }
            QByteArray jpgBytes;
            QBuffer buf(&jpgBytes);
            buf.open(QIODevice::WriteOnly);
            img.save(&buf, "JPG", 62);
            QString b64 = jpgBytes.isEmpty() ? QString() : QString::fromLatin1(jpgBytes.toBase64());

            if (!safeSelf) return;
            QMetaObject::invokeMethod(safeSelf, [safeSelf, safeView, b64 = std::move(b64)]() {
                if (!safeSelf || safeSelf->m_closing || safeSelf->m_fallbackView != safeView) return;
                if (b64.isEmpty() || !safeView || !safeView->page()) {
                    safeSelf->m_fallbackFrameInFlight = false;
                    return;
                }
                safeView->page()->runJavaScript(
                    QString("if (window.__tosPushFrame) window.__tosPushFrame('%1');").arg(b64),
                    [safeSelf, safeView](const QVariant&) {
                        if (safeSelf && safeSelf->m_fallbackView == safeView) {
                            safeSelf->m_fallbackFrameInFlight = false;
                        }
                    });
            }, Qt::QueuedConnection);
        }).detach();
    }

    void applyPageSettings(QWebEnginePage* page) {
        if (!page) return;
        auto* s = page->settings();
        s->setAttribute(QWebEngineSettings::JavascriptEnabled, m_cfg.javascriptEnabled);
        s->setAttribute(QWebEngineSettings::LocalStorageEnabled, m_cfg.localStorageEnabled);
        s->setAttribute(QWebEngineSettings::PlaybackRequiresUserGesture, !m_cfg.autoplayAudio);
        s->setAttribute(QWebEngineSettings::ScrollAnimatorEnabled, m_cfg.smoothScroll);
        s->setAttribute(QWebEngineSettings::Accelerated2dCanvasEnabled, m_cfg.webglEnabled);
        s->setAttribute(QWebEngineSettings::WebGLEnabled, m_cfg.webglEnabled);
        s->setAttribute(QWebEngineSettings::FullScreenSupportEnabled, true);
        s->setAttribute(QWebEngineSettings::HyperlinkAuditingEnabled, false);
        s->setAttribute(QWebEngineSettings::WebRTCPublicInterfacesOnly, true);
        s->setAttribute(QWebEngineSettings::DnsPrefetchEnabled, true);
        s->setAttribute(QWebEngineSettings::PluginsEnabled, false);
        s->setAttribute(QWebEngineSettings::PdfViewerEnabled, true);
        s->setAttribute(QWebEngineSettings::ScreenCaptureEnabled, m_cfg.allowScreenShare);
    }

    void applyBrowserConfig(bool reloadActive) {
        m_interceptor->enabled.store(m_cfg.blockTrackers, std::memory_order_relaxed);

        for (auto* v : m_views) {
            if (v && v->page()) {
                applyPageSettings(v->page());
                if (!m_cfg.tabSleepEnabled && v->page()->lifecycleState() != QWebEnginePage::LifecycleState::Active) {
                    v->page()->setLifecycleState(QWebEnginePage::LifecycleState::Active);
                }
            }
        }

        if (m_cfg.spoofDevice) {
            m_profile->setHttpUserAgent(
                "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
                "(KHTML, like Gecko) Chrome/128.0.0.0 Safari/537.36");
        } else {
            m_profile->setHttpUserAgent("");
        }

        m_profile->scripts()->clear();

        {
            QWebEngineScript shareBridge;
            shareBridge.setName("tos_screenshare_bridge");
            shareBridge.setSourceCode(R"(
(function(){
  if (window.__tosShareHooked) return;
  window.__tosShareHooked = true;

  // Save native console.log BEFORE any site script can overwrite or silence it
  const nativeLog = (typeof console !== 'undefined' && console.log) ? console.log.bind(console) : function(){};
  const activeTracks = new Set();
  let fbCanvas = null, fbCtx = null, fbBusy = false;
  let fbResolve = null, fbReject = null;

  const broadcastToFrames = (payload) => {
    try {
      const frames = document.querySelectorAll('iframe');
      for (let i = 0; i < frames.length; i++) {
        try {
          if (frames[i].contentWindow) frames[i].contentWindow.postMessage(payload, '*');
        } catch (e) {}
      }
    } catch (e) {}
  };

  window.__tosShareCount = () => {
    for (const t of Array.from(activeTracks)) {
      if (t.readyState === 'ended') activeTracks.delete(t);
    }
    return activeTracks.size;
  };

  const pushCanvasFrame = () => {
    for (const t of Array.from(activeTracks)) {
      if (t.readyState === 'live' && typeof t.requestFrame === 'function') {
        try { t.requestFrame(); } catch(e) {}
      }
    }
  };

  const doStop = () => {
    for (const t of Array.from(activeTracks)) {
      try { t.stop(); } catch(e) {}
      activeTracks.delete(t);
    }
    nativeLog('__TOS_SHARE_FALLBACK_STOP__');
  };

  const doResolve = (w, h) => {
    if (!fbResolve) return;
    const res = fbResolve;
    const rej = fbReject;
    fbResolve = null; fbReject = null;
    try {
      const cw = Math.max(320, (w || 960) & ~1);
      const ch = Math.max(180, (h || 540) & ~1);

      if (fbCanvas && fbCanvas.parentNode) {
        fbCanvas.parentNode.removeChild(fbCanvas);
      }
      fbCanvas = document.createElement('canvas');
      fbCanvas.width = cw;
      fbCanvas.height = ch;
      fbCanvas.style.cssText = 'position:fixed;right:0;bottom:0;width:1px;height:1px;opacity:0.01;pointer-events:none;z-index:-1;';
      const hostEl = document.body || document.documentElement;
      if (hostEl) hostEl.appendChild(fbCanvas);
      fbCtx = fbCanvas.getContext('2d', { alpha: false });
      if (fbCtx) {
        fbCtx.fillStyle = '#14161c';
        fbCtx.fillRect(0, 0, cw, ch);
      }

      const stream = fbCanvas.captureStream(25);
      for (const tr of stream.getTracks()) {
        activeTracks.add(tr);
        try {
          const origSettings = tr.getSettings ? tr.getSettings.bind(tr) : () => ({});
          Object.defineProperty(tr, 'getSettings', {
            configurable: true,
            value: () => Object.assign({}, origSettings(), {
              width: cw,
              height: ch,
              frameRate: 25,
              displaySurface: 'window'
            })
          });
        } catch (e) {}
        try {
          const origStop = tr.stop.bind(tr);
          Object.defineProperty(tr, 'stop', {
            configurable: true,
            value: function() {
              origStop();
              activeTracks.delete(tr);
              if (window.__tosShareCount() === 0) nativeLog('__TOS_SHARE_FALLBACK_STOP__');
            }
          });
        } catch (e) {}
        tr.addEventListener('ended', () => {
          activeTracks.delete(tr);
          if (window.__tosShareCount() === 0) nativeLog('__TOS_SHARE_FALLBACK_STOP__');
        }, { once: true });
      }
      pushCanvasFrame();
      res(stream);
    } catch (err) {
      if (rej) rej(err);
    }
  };

  const doReject = () => {
    if (!fbReject) return;
    const rej = fbReject;
    fbResolve = null; fbReject = null;
    rej(new DOMException('Permission denied', 'NotAllowedError'));
  };

  const doPushFrame = (b64) => {
    if (!fbCanvas || !fbCtx || fbBusy) return;
    fbBusy = true;
    try {
      const bin = atob(b64);
      const len = bin.length;
      const bytes = new Uint8Array(len);
      for (let i = 0; i < len; i++) bytes[i] = bin.charCodeAt(i);
      const blob = new Blob([bytes], { type: 'image/jpeg' });
      if (typeof createImageBitmap === 'function') {
        createImageBitmap(blob).then((bmp) => {
          if (fbCanvas && fbCtx) {
            fbCtx.drawImage(bmp, 0, 0, fbCanvas.width, fbCanvas.height);
            pushCanvasFrame();
          }
          bmp.close();
          fbBusy = false;
        }).catch(() => { fbBusy = false; });
      } else {
        const url = URL.createObjectURL(blob);
        const img = new Image();
        img.onload = () => {
          if (fbCanvas && fbCtx) {
            fbCtx.drawImage(img, 0, 0, fbCanvas.width, fbCanvas.height);
            pushCanvasFrame();
          }
          URL.revokeObjectURL(url);
          fbBusy = false;
        };
        img.onerror = () => { URL.revokeObjectURL(url); fbBusy = false; };
        img.src = url;
      }
    } catch (e) {
      fbBusy = false;
    }
  };

  window.__tosStopScreenShare = () => {
    doStop();
    broadcastToFrames({ __tosShareBridge: 'stop' });
  };
  window.__tosFallbackResolve = (w, h) => {
    doResolve(w, h);
    broadcastToFrames({ __tosShareBridge: 'resolve', w, h });
  };
  window.__tosFallbackReject = () => {
    doReject();
    broadcastToFrames({ __tosShareBridge: 'reject' });
  };
  window.__tosPushFrame = (b64) => {
    doPushFrame(b64);
    broadcastToFrames({ __tosShareBridge: 'frame', b64 });
  };

  window.addEventListener('message', (ev) => {
    const d = ev && ev.data;
    if (!d || !d.__tosShareBridge) return;
    if (d.__tosShareBridge === 'resolve') { doResolve(d.w, d.h); broadcastToFrames(d); }
    else if (d.__tosShareBridge === 'reject') { doReject(); broadcastToFrames(d); }
    else if (d.__tosShareBridge === 'frame') { doPushFrame(d.b64); broadcastToFrames(d); }
    else if (d.__tosShareBridge === 'stop') { doStop(); broadcastToFrames(d); }
  });

  const requestTosStream = () => new Promise((resolve, reject) => {
    fbResolve = resolve;
    fbReject = reject;
    nativeLog('__TOS_SHARE_FALLBACK_START__');
  });

  const installHook = () => {
    const fn = async function() { return await requestTosStream(); };
    try {
      if (typeof MediaDevices !== 'undefined' && MediaDevices.prototype) {
        Object.defineProperty(MediaDevices.prototype, 'getDisplayMedia', {
          configurable: true,
          writable: true,
          value: fn
        });
      }
    } catch (e) {}
    try {
      if (navigator.mediaDevices) {
        Object.defineProperty(navigator.mediaDevices, 'getDisplayMedia', {
          configurable: true,
          writable: true,
          value: fn
        });
      }
    } catch (e) {
      try { if (navigator.mediaDevices) navigator.mediaDevices.getDisplayMedia = fn; } catch (e2) {}
    }
  };

  installHook();
  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', installHook, { once: true });
  }
})();
)");
            shareBridge.setInjectionPoint(QWebEngineScript::DocumentCreation);
            shareBridge.setWorldId(QWebEngineScript::MainWorld);
            shareBridge.setRunsOnSubFrames(true);
            m_profile->scripts()->insert(shareBridge);
        }

        if (m_cfg.liteCssBoost) {
            QWebEngineScript perfScript;
            perfScript.setName("tos_perf_boost");
            perfScript.setSourceCode(R"(
(function(){
  const css = `
    html { scroll-behavior: auto !important; }
    * { backdrop-filter: none !important; -webkit-backdrop-filter: none !important; }
  `;
  const inject = () => {
    if (!document.head || document.getElementById('tos-perf-css')) return;
    const st = document.createElement('style');
    st.id = 'tos-perf-css';
    st.textContent = css;
    document.head.appendChild(st);
  };
  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', inject);
  else inject();
})();
)");
            perfScript.setInjectionPoint(QWebEngineScript::DocumentReady);
            perfScript.setWorldId(QWebEngineScript::ApplicationWorld);
            perfScript.setRunsOnSubFrames(false);
            m_profile->scripts()->insert(perfScript);
        }

        if (m_cfg.forceDarkWeb) {
            QWebEngineScript darkScript;
            darkScript.setName("tos_force_dark");
            darkScript.setSourceCode(R"(
(function(){
  if (location.protocol === 'data:') return;
  const st = document.createElement('style');
  st.id = 'tos-dark-css';
  st.textContent = `
    html { filter: invert(0.92) hue-rotate(180deg) !important; background: #111 !important; }
    img, video, picture, canvas, iframe, svg { filter: invert(1) hue-rotate(180deg) !important; }
  `;
  (document.head || document.documentElement).appendChild(st);
})();
)");
            darkScript.setInjectionPoint(QWebEngineScript::DocumentReady);
            darkScript.setWorldId(QWebEngineScript::ApplicationWorld);
            darkScript.setRunsOnSubFrames(false);
            m_profile->scripts()->insert(darkScript);
        }

        if (m_cfg.spoofDevice || m_cfg.spoofGpu || m_cfg.spoofTime || m_cfg.spoofCanvas) {
            QString js = "(function(){\n'use strict';\n";

            if (m_cfg.spoofDevice) {
                js += R"(
try {
  Object.defineProperty(navigator, 'platform', { get: () => 'Win32' });
  Object.defineProperty(navigator, 'hardwareConcurrency', { get: () => 4 });
  Object.defineProperty(navigator, 'deviceMemory', { get: () => 8 });
  Object.defineProperty(navigator, 'languages', { get: () => ['en-US', 'en'] });
  Object.defineProperty(navigator, 'doNotTrack', { get: () => '1' });
} catch(e) {}
)";
            }

            if (m_cfg.spoofGpu) {
                js += R"(
try {
  const spoofGL = (proto) => {
    if (!proto || !proto.getParameter) return;
    const orig = proto.getParameter;
    proto.getParameter = function(p) {
      if (p === 37445) return 'Intel Inc.';
      if (p === 37446) return 'Intel Iris OpenGL Engine';
      return orig.apply(this, arguments);
    };
  };
  if (window.WebGLRenderingContext) spoofGL(WebGLRenderingContext.prototype);
  if (window.WebGL2RenderingContext) spoofGL(WebGL2RenderingContext.prototype);
} catch(e) {}
)";
            }

            if (m_cfg.spoofTime) {
                js += R"(
try {
  Date.prototype.getTimezoneOffset = function() { return 0; };
  const origDTF = Intl.DateTimeFormat.prototype.resolvedOptions;
  Intl.DateTimeFormat.prototype.resolvedOptions = function() {
    const res = origDTF.apply(this, arguments);
    res.timeZone = 'UTC';
    return res;
  };
  if (window.performance && performance.now) {
    const origNow = performance.now.bind(performance);
    performance.now = () => Math.floor(origNow());
  }
} catch(e) {}
)";
            }

            if (m_cfg.spoofCanvas) {
                js += R"(
try {
  const origToDataURL = HTMLCanvasElement.prototype.toDataURL;
  HTMLCanvasElement.prototype.toDataURL = function() {
    if (this.width > 0 && this.height > 0 && this.width < 2048 && this.height < 2048) {
      const clone = document.createElement('canvas');
      clone.width = this.width;
      clone.height = this.height;
      const ctx = clone.getContext('2d');
      if (ctx) {
        ctx.drawImage(this, 0, 0);
        ctx.fillStyle = 'rgba(255,255,255,0.01)';
        ctx.fillRect(0, 0, 1, 1);
        return origToDataURL.apply(clone, arguments);
      }
    }
    return origToDataURL.apply(this, arguments);
  };
} catch(e) {}
)";
            }

            js += "})();";

            QWebEngineScript script;
            script.setName("tos_privacy_spoof");
            script.setSourceCode(js);
            script.setInjectionPoint(QWebEngineScript::DocumentCreation);
            script.setWorldId(QWebEngineScript::MainWorld);
            script.setRunsOnSubFrames(true);
            m_profile->scripts()->insert(script);
        }

        injectUserScripts();

        if (reloadActive) {
            if (auto* v = currentView()) {
                if (!m_homeViews.contains(v)) v->reload();
            }
        }
    }

    void loadHomePage(QWebEngineView* view) {
        if (!view) return;
        m_homeViews.insert(view);

        QString bg = m_theme.darkMode ? "#09090b" : "#ffffff";
        QString fg = m_theme.darkMode ? "#f4f4f5" : "#18181b";
        QString sub = m_theme.darkMode ? "#a1a1aa" : "#52525b";
        QString card = m_theme.darkMode ? "#141418" : "#f4f4f5";
        QString border = m_theme.darkMode ? "#26262e" : "#e4e4e7";
        QString accent = m_theme.effectiveAccent();
        QString accentFg = m_theme.accentButtonText();

        QString linksHtml;
        for (const auto& bm : m_bookmarks) {
            linksHtml += QString("<a href=\"%1\">%2</a>")
                .arg(bm.url.toHtmlEscaped(), bm.title.toHtmlEscaped());
        }
        if (linksHtml.isEmpty()) {
            linksHtml = R"(<a href="https://youtube.com">YouTube</a><a href="https://discord.com/app">Discord</a><a href="https://reddit.com">Reddit</a><a href="https://github.com">GitHub</a>)";
        }

        QString html = QString(R"(
<!doctype html>
<html>
<head><meta charset="utf-8"><title>New Tab</title>
<style>
  * { box-sizing: border-box; }
  body { margin:0; font-family: system-ui, -apple-system, sans-serif; background:%1; color:%2;
         display:flex; flex-direction:column; align-items:center; justify-content:center; height:100vh; }
  .box { text-align:center; max-width:540px; width:90%%; }
  h1 { font-size:26px; font-weight:700; letter-spacing:-0.4px; margin:0 0 6px 0; }
  .sub { font-size:12px; color:%3; margin:0 0 22px 0; }
  form { display:flex; gap:8px; }
  input { flex:1; padding:11px 16px; border-radius:12px; border:1px solid %5;
          background:%4; color:%2; font-size:14px; outline:none; }
  input:focus { border-color:%6; }
  button { padding:11px 18px; border-radius:12px; border:none; background:%6;
           color:%7; font-weight:600; cursor:pointer; }
  .links { margin-top:22px; display:flex; gap:8px; justify-content:center; flex-wrap:wrap; }
  a { color:%3; text-decoration:none; padding:8px 14px; border-radius:9px;
      background:%4; border:1px solid %5; font-size:12px; font-weight:500; }
  a:hover { color:%2; border-color:%6; }
</style></head>
<body>
  <div class="box">
    <h1>T OS Web</h1>
    <div class="sub">F12 DevTools · Ctrl+F Find · Ctrl+D Bookmark · Ctrl+Shift+T Reopen Tab</div>
    <form action="%8" method="GET">
      <input name="q" placeholder="Search with %9..." autofocus />
      <button type="submit">Search</button>
    </form>
    <div class="links">%10</div>
  </div>
</body></html>
)").arg(bg, fg, sub, card, border, accent, accentFg, searchActionUrl(), m_cfg.searchEngine, linksHtml);

        view->setHtml(html);
        if (view == currentView()) {
            m_urlBar->clear();
            syncSecurityBadge(QUrl());
            syncBookmarkStar();
        }
    }
#endif
};
