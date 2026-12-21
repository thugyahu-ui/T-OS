#pragma once

#include "BootScreen.hpp"
#include "Browser.hpp"
#include "DesktopOverlays.hpp"
#include "Installer.hpp"
#include "OSWindow.hpp"
#if __has_include("screen_recorder/ScreenRecorder.hpp")
#include "screen_recorder/ScreenRecorder.hpp"
#elif __has_include("../apps/screen_recorder/ScreenRecorder.hpp")
#include "../apps/screen_recorder/ScreenRecorder.hpp"
#else
#include "ScreenRecorder.hpp"
#endif
#include "Settings.hpp"
#include "Theme.hpp"
#include "X11AppContainer.hpp"
#include "os_core.h"
#include "plugin_core.h"
#include "tos_container.h"
#include "tos_ipc.h"
#include "tos_uapi.h"
#include <QAbstractAnimation>
#include <QEasingCurve>
#include <QElapsedTimer>
#include <QFileSystemWatcher>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHash>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QPixmap>
#include <QPoint>
#include <QPointer>
#include <QProcess>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QRect>
#include <QRegion>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSet>
#include <QShowEvent>
#include <QSize>
#include <QSlider>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVBoxLayout>
#include <QVector>
#include <functional>

class DesktopShell : public QMainWindow {
public:
    DesktopShell();
    ~DesktopShell() override;

protected:
    void keyPressEvent(QKeyEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;
    void showEvent(QShowEvent* e) override;

private:
    OSTheme m_theme;
    QVector<AppSpec> m_apps;
    QVector<TAppManifest> m_tapps;
    QVector<LinuxAppManifest> m_linuxApps;
    QVector<LinuxAppManifest> m_termuxApps;
    QVector<OSWindow*> m_windows;
    QHash<OSWindow*, QPushButton*> m_taskbarBtns;
    QHash<OSWindow*, QString> m_taskbarStyleKey;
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
    QHash<X11AppContainer*, QRegion> m_x11LastClip;
    QHash<X11AppContainer*, bool> m_x11LastVisible;
    QSet<Window> m_knownX11Windows;
    QTimer* m_x11CatcherTimer = nullptr;
    QTimer* m_x11MaskTimer = nullptr;
    bool m_x11NeedRestack = false;
    int m_pendingX11Launches = 0;
    bool m_capturePending = false;
    QFileSystemWatcher* m_desktopWatcher = nullptr;
    QString m_watchedDesktopDir;
    QPointer<BootScreen> m_bootScreen;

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
    QLabel* m_sharePromptHint = nullptr;
    QLabel* m_sharePromptImg = nullptr;
    QPushButton* m_sharePromptDeny = nullptr;
    QPushButton* m_sharePromptAllow = nullptr;
    QTimer* m_sharePromptTimer = nullptr;
    QPointer<QAbstractAnimation> m_sharePromptAnim;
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
    QLabel* m_batteryLabel = nullptr;
    QTimer* m_batteryTimer = nullptr;
    QString m_lastBatteryKey;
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
    QString m_iconThemeName;
    QString m_defaultIconThemeName;
    QString m_gtkThemeName;
    QString m_lastGtkSyncKey;

    QPixmap m_wallpaperRaw;
    QPixmap m_renderedBackdrop;
    QPixmap m_blurredBackdrop;
    QSize m_lastBackdropSize;
    QString m_lastBaseKey;
    int m_lastBlurRadius = -1;
    QString m_lastAppStyleKey;
    QString m_lastChromeKey;
    QString m_defaultFontFamily;
    QString m_lastFontKey;
    QString m_lastCursorKey;
    QString m_lastIconLayoutKey;
    int m_savedWinW = 0;
    int m_savedWinH = 0;
    bool m_savedFullscreen = false;

    QTimer* m_blurDebounce = nullptr;
    QTimer* m_saveDebounce = nullptr;
    int m_cascade = 0;

    QString configFilePath() const;
    void updateStartMenuGeometry();
    int currentTaskbarH() const;
    QRect desktopWorkArea() const;
    void positionTaskbar();
    PerfSnapshot capturePerfSnapshot() const;
    void updatePerfHud();

    void slideWidget(QWidget* w, const QPoint& from, const QPoint& to, int ms,
                     QEasingCurve::Type curve, QPointer<QAbstractAnimation>& slot,
                     std::function<void()> onDone = nullptr);
    void placeWindow(OSWindow* win, int baseX, int baseY, int minW, int minH);
    void wireWindow(OSWindow* win, X11AppContainer* embed = nullptr,
                    std::function<void()> onLaunchSettled = nullptr);

    void showCaptureToast(const QPixmap& thumb, const QString& title, const QString& filePath);
    QPixmap grabTosPreviewPixmap();
    void positionShareOverlays();
    void dismissSharePrompt(bool accepted);
    void showShareRequestBanner(const QString& host, std::function<void(bool)> onDecision);
    void setScreenShareOverlayActive(bool active, const QString& host);
    void takeDesktopScreenshot();
    void startRegionScreenshot();
    void updateRecordButtonStyle();
    void toggleScreenRecording();
    static QString detectFfmpegEncoder(const QString& ffmpegBin);
    static bool ffmpegSupportsX11Grab(const QString& ffmpegBin);
    void pushRecordingFrame();
    void startScreenRecording();
    void stopScreenRecording(bool notify);

    static bool isStandaloneOS();
    void shutdownTOS();
    void restartTOS();
    void suspendOrHibernate();
    void triggerHibernate();

    void initUapiChannel();
    void pollUapiMessages();
    QString pluginsDir() const;
    void setupTosFetchBranding();
    void loadInstalledApps();
    QVector<AppSpec> pluginAppSpecs() const;
    QVector<AppSpec> allStartMenuApps() const;
    QString findAssetPath(const QString& relativePath) const;
    QString resolveDefaultLogo() const;
    QString resolveDefaultWallpaper() const;
    QString resolveAppIconPath(const QString& appId) const;
    void initIconThemeSearchPaths();
    QStringList availableIconThemes() const;
    QStringList availableGtkThemes() const;
    QString findDirectThemeIconFile(const QString& themeName, const QString& iconName) const;
    QString resolveFreedesktopIconFile(const QString& iconKey) const;
    void applyIconPack(const QString& themeName, bool rebuild = true);
    void syncGtkThemeEnvironment(bool force = false);
    void seedDefaultThemePacks() const;
    QStringList availableThemePackFiles() const;
    bool applyThemePackFile(const QString& jsonPath);
    bool saveCurrentThemePackFile(const QString& name, const QString& outPath) const;
    void openAppearancePacksDialog();

    void rebuildKickoffCategories();
    void rebuildKickoffGrid(const QString& filter = "");
    void buildPlacesGrid();
    void updateLauncherFooterTabs();

    QString queryActiveNetwork() const;
    void refreshControlCenter();
    static QStringList splitNmcliEscaped(const QString& line);
    void openWifiManager();
    void toggleControlPopup();

    void refreshAccountBadge();
    void showLoginScreen(const QString& preselectUser = "");
    void switchAccountTo(const QString& username);
    void closeUserSwitchMenu();
    void openAccountSwitcherMenu();

    QString activeDesktopDir() const;
    int gridMargin() const;
    int gridCellW() const;
    int gridCellH() const;
    int gridMaxCols() const;
    int gridMaxRows() const;
    QPoint gridToPixel(const QPoint& cell) const;
    QPoint pixelToGrid(const QPoint& px) const;
    QString iconKeyAtCell(const QPoint& cell, const QString& ignoreKey = "") const;
    QPoint findFreeCell(const QString& ignoreKey = "") const;
    QString desktopMenuStyle() const;
    void restackDesktopLayer();
    void syncDesktopWatcher();
    void handleIconDropped(DesktopAppIcon* icon, const QPoint& droppedPx);
    void layoutDesktopIcons();
    void autoArrangeDesktopIcons();
    void clearDesktopSelection();
    void selectAllDesktopIcons();
    void toggleDesktopIconSelection(const QString& key);
    void updateDesktopSelectionRect(const QRect& selRect, bool additive);
    QStringList selectedDesktopFilePaths() const;
    void copySelectedDesktopFiles(bool cut);
    void deleteSelectedDesktopFiles();
    void rebuildDesktopIcons();
    void openDesktopPath(const QString& target);
    void createDesktopFile(const QString& defaultExt, const QString& defaultName, const QString& templateText = "");
    void createDesktopFolder();
    void pasteToDesktop();
    void showDesktopFileMenu(const QString& fullPath, const QString& key, const QPoint& globalPos);

    static QPixmap blurPixmap(const QPixmap& src, int radius);
    QString currentBaseKey() const;
    void rebuildBlurredBackdrop();
    void rebuildBackdrops(bool deferBlur = false);
    void applyCustomCursor(bool enabled);
    void buildUI();
    void applyThemeAll(bool save = true);

    bool hasAppSpec(const QString& id) const;
    AppSpec findAppSpec(const QString& id) const;
    OSWindow* spawnScriptWindow(const QString& title, int w, int h, QVBoxLayout*& outLayout,
                                const QString& badge = "TL", const QString& badgeCol = "#10b981");
    void showTextWindow(const QString& title, const QString& text,
                        const QString& badge = "OUT", const QString& badgeCol = "#0ea5e9");
    void runScriptFile(const QString& filePath, const QString& badge = "TL", const QString& badgeCol = "#10b981");
    void launchTApp(const TAppManifest& m);

    static int ignoreX11FocusError(Display*, XErrorEvent*);
    void reclaimX11Focus(QWidget* targetWin = nullptr);
    QSet<Window> alreadyEmbeddedX11Windows() const;
    bool isPidSharedByOtherEmbed(OSWindow* selfWin, pid_t pid) const;
    void scheduleEmbeddedX11Masks(bool restack = false);
    void updateEmbeddedX11Masks(bool restack = true);
    void startX11WindowCatcher();
    void pollExternalX11Windows();
    void adoptExternalX11Window(Window xid);
    OSWindow* createEmbeddedX11Window(const AppSpec& spec, const AppOverrideConfig* ov = nullptr,
                                      std::function<void()> onLaunchSettled = nullptr);
    void openFileWithCustomCommand(const QString& filePath);
    static QString resolveShellBinary();
    QString appLogPathFor(const QString& appId) const;
    std::function<void()> beginPendingX11Launch();
    void launchCustomCommandApp(const AppSpec& spec, const AppOverrideConfig& ov, const QString& fileArg = "");
    void runAutostartApps();
    void openLaunchLogWindow(const QString& title, const QString& logPath);
    static qint64 computePathBytes(const QString& path);
    static QString formatBytesShort(qint64 bytes);
    void openAppSettingsDialog(const AppSpec& app);
    void scanTermuxApps();
    void launchTermuxApp(const LinuxAppManifest& m, const QString& fileArg = "");
    void launchLinuxApp(const LinuxAppManifest& m, const QString& fileArg = "");
    void launchApp(const AppSpec& spec, const QString& initialFile = "");

    void refreshTaskbarStyles();
    void toggleStartMenu();
    void closeStartMenu(bool immediate = false);
    void chooseWallpaper();
    void scheduleSaveConfig();
    void loadConfig();
    void saveConfigNow();
    void updateClock();
    void updateBattery();
};
