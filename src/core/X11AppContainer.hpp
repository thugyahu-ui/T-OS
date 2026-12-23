#pragma once

#include <QApplication>
#include <QCloseEvent>
#include <QGuiApplication>
#include <QHideEvent>
#include <QLabel>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegion>
#include <QResizeEvent>
#include <QSet>
#include <QShowEvent>
#include <QSize>
#include <QSocketNotifier>
#include <QTimer>
#include <QVBoxLayout>
#include <QVector>
#include <QWidget>
#include <QtMath>

#include <fstream>
#include <functional>
#include <signal.h>
#include <string>
#include <sys/wait.h>
#include <unistd.h>

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#undef Bool
#undef None
#undef Status
#undef CursorShape
#undef Expose
#undef KeyPress
#undef KeyRelease
#undef FocusIn
#undef FocusOut
#undef FontChange
#undef Unsorted

class X11AppContainer : public QWidget {
    Q_OBJECT
public:
    std::function<void()> onProcessExited;
    std::function<void()> onEmbedded;
    std::function<void()> onNativeFocus;
    std::function<void()> onEarlyExitNoWindow;

    explicit X11AppContainer(QWidget* parent = nullptr)
        : QWidget(parent),
          m_layout(new QVBoxLayout(this)),
          m_status(new QLabel("Launching...", this)),
          m_proc(new QProcess(this)),
          m_pollTimer(new QTimer(this)) {
        setAttribute(Qt::WA_DontCreateNativeAncestors, true);
        setAttribute(Qt::WA_NativeWindow, true);
        setAttribute(Qt::WA_NoSystemBackground, false);
        setMinimumSize(1, 1);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
        setFocusPolicy(Qt::StrongFocus);

        m_layout->setContentsMargins(0, 0, 0, 0);
        m_layout->setSpacing(0);
        m_status->setAlignment(Qt::AlignCenter);
        m_status->setWordWrap(true);
        m_status->setStyleSheet("font-size: 12px; padding: 12px;");
        m_layout->addWidget(m_status);

        connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                this, [this](int, QProcess::ExitStatus) {
            if (m_embedded) {
                m_pollTimer->stop();
                if (onProcessExited) onProcessExited();
                else close();
            }
        });

        connect(m_pollTimer, &QTimer::timeout, this, &X11AppContainer::tryEmbedWindow);
        ensureX11EventMonitor();
        activeContainers().insert(this);
    }

    ~X11AppContainer() override {
        activeContainers().remove(this);
        if (m_pollTimer) m_pollTimer->stop();
        if (m_watchTimer) m_watchTimer->stop();
    }

    Window embeddedWindowId() const { return m_embeddedXid; }
    Window hostWindowId() const { return static_cast<Window>(const_cast<X11AppContainer*>(this)->winId()); }
    pid_t attachedPid() const { return m_attachedPid > 0 ? m_attachedPid : m_targetPid; }
    bool isEmbedded() const { return m_embedded; }

    static Display* sharedDisplay() {
        static Display* s_dpy = nullptr;
        if (!s_dpy) s_dpy = XOpenDisplay(nullptr);
        return s_dpy;
    }

    // Dedicated Display* for root SubstructureRedirect/MapRequest so synchronous
    // XQueryTree/XGetInputFocus calls on sharedDisplay() never drain events away
    // from QSocketNotifier and deadlock modal dialogs (QFileDialog / QMessageBox).
    static Display* wmDisplay() {
        static Display* s_wmDpy = nullptr;
        if (!s_wmDpy) s_wmDpy = XOpenDisplay(nullptr);
        return s_wmDpy;
    }

    static std::function<void()>& onRootMapNotify() {
        static std::function<void()> cb;
        return cb;
    }

    static std::function<void(Window)>& onHostButtonPress() {
        static std::function<void(Window)> cb;
        return cb;
    }

    static Window& wmCheckWindow() {
        static Window win = 0;
        return win;
    }

    static bool& isStandaloneWm() {
        static bool active = false;
        return active;
    }

    static Window& desktopWindowId() {
        static Window win = 0;
        return win;
    }

    static Window& dockWindowId() {
        static Window win = 0;
        return win;
    }

    static Window& fullscreenAppWindowId() {
        static Window win = 0;
        return win;
    }

    static QSet<Window>& appFrameWindows() {
        static QSet<Window> s;
        return s;
    }

    static QSet<Window>& popupLayerWindows() {
        static QSet<Window> s;
        return s;
    }

    static QSet<Window>& topOverlayWindows() {
        static QSet<Window> s;
        return s;
    }

    static void setEwmhWindowType(Window w, const char* typeAtomName) {
        if (w == 0 || !typeAtomName) return;
        Display* d = sharedDisplay();
        if (!d) return;
        ScopedXErrorIgnore guard;
        Atom wmType = XInternAtom(d, "_NET_WM_WINDOW_TYPE", False);
        Atom val = XInternAtom(d, typeAtomName, False);
        if (wmType != 0 && val != 0) {
            XChangeProperty(d, w, wmType, XA_ATOM, 32, PropModeReplace,
                            reinterpret_cast<unsigned char*>(&val), 1);
            XFlush(d);
        }
    }

    static void restackStandaloneLayers(Window raiseAppFrame = 0) {
        Display* d = wmDisplay();
        if (!d || !isStandaloneWm()) return;
        ScopedXErrorIgnore guard;

        auto isViewable = [&](Window w) -> bool {
            if (w == 0) return false;
            XWindowAttributes attr{};
            return XGetWindowAttributes(d, w, &attr) && attr.map_state == IsViewable;
        };

        if (desktopWindowId() != 0) {
            XLowerWindow(d, desktopWindowId());
        }
        if (raiseAppFrame != 0 && raiseAppFrame != desktopWindowId()) {
            XRaiseWindow(d, raiseAppFrame);
        }
        if (dockWindowId() != 0 && fullscreenAppWindowId() == 0 && isViewable(dockWindowId())) {
            XRaiseWindow(d, dockWindowId());
        }
        if (fullscreenAppWindowId() != 0 && isViewable(fullscreenAppWindowId())) {
            XRaiseWindow(d, fullscreenAppWindowId());
        }
        for (Window pw : popupLayerWindows()) {
            if (isViewable(pw)) XRaiseWindow(d, pw);
        }
        for (Window ow : topOverlayWindows()) {
            if (isViewable(ow)) XRaiseWindow(d, ow);
        }
        // Keep Qt modal dialogs (QMessageBox, QFileDialog, QInputDialog) and active
        // QMenu/QComboBox popups strictly above all app frames and the taskbar.
        if (QWidget* modal = QApplication::activeModalWidget()) {
            if (QWidget* mw = modal->window(); mw && mw->isVisible()) {
                Window mwid = static_cast<Window>(mw->winId());
                if (mwid != 0 && isViewable(mwid)) XRaiseWindow(d, mwid);
            }
        }
        if (QWidget* popup = QApplication::activePopupWidget()) {
            if (QWidget* pw = popup->window(); pw && pw->isVisible()) {
                Window pwid = static_cast<Window>(pw->winId());
                if (pwid != 0 && isViewable(pwid)) XRaiseWindow(d, pwid);
            }
        }
        XFlush(d);
    }

    void setClickToFocusArmed(bool armed) {
        if (!isStandaloneWm()) return;
        Window host = hostWindowId();
        if (host == 0) return;
        Display* d = wmDisplay();
        if (!d) return;
        ScopedXErrorIgnore guard;
        if (armed && !m_clickGrabArmed) {
            XGrabButton(d, Button1, AnyModifier, host, False, ButtonPressMask,
                        GrabModeSync, GrabModeAsync, 0, 0);
            XGrabButton(d, Button3, AnyModifier, host, False, ButtonPressMask,
                        GrabModeSync, GrabModeAsync, 0, 0);
            XFlush(d);
            m_clickGrabArmed = true;
        } else if (!armed && m_clickGrabArmed) {
            XUngrabButton(d, Button1, AnyModifier, host);
            XUngrabButton(d, Button3, AnyModifier, host);
            XFlush(d);
            m_clickGrabArmed = false;
        }
    }

    static void drainWmEvents() {
        Display* d = wmDisplay();
        if (!d) return;
        ScopedXErrorIgnore guard;
        const XAtoms& a = wmAtoms(d);
        const bool wm = isStandaloneWm();
        const pid_t selfPid = getpid();
        bool sawMap = false;
        QVector<Window> clickedHosts;

        while (XPending(d) > 0) {
            XEvent ev;
            XNextEvent(d, &ev);

            if (ev.type == ButtonPress) {
                XAllowEvents(d, ReplayPointer, CurrentTime);
                XFlush(d);
                if (ev.xbutton.window != 0) clickedHosts.push_back(ev.xbutton.window);
            } else if (wm && ev.type == MapRequest) {
                Window w = ev.xmaprequest.window;
                if (w == desktopWindowId()) {
                    XMapWindow(d, w);
                    XLowerWindow(d, w);
                } else if (appFrameWindows().contains(w)) {
                    XMapWindow(d, w);
                    restackStandaloneLayers(w);
                } else if (w == dockWindowId() || popupLayerWindows().contains(w) || topOverlayWindows().contains(w)) {
                    XMapRaised(d, w);
                    restackStandaloneLayers();
                } else if (getWindowPid(d, w, a.wmPid) == selfPid) {
                    XMapRaised(d, w);
                    XSync(d, False);
                    XWindowAttributes attr{};
                    if (XGetWindowAttributes(d, w, &attr) && attr.map_state == IsViewable && !attr.override_redirect) {
                        XSetInputFocus(d, w, RevertToParent, CurrentTime);
                        XChangeProperty(d, DefaultRootWindow(d), a.activeWindow, XA_WINDOW, 32,
                                        PropModeReplace, reinterpret_cast<unsigned char*>(&w), 1);
                    }
                } else {
                    XMapRaised(d, w);
                    XFlush(d);
                    sawMap = true;
                }
            } else if (wm && ev.type == ConfigureRequest) {
                const XConfigureRequestEvent& cre = ev.xconfigurerequest;
                X11AppContainer* owner = nullptr;
                for (X11AppContainer* c : activeContainers()) {
                    if (c && c->m_embedded && c->m_embeddedXid == cre.window) {
                        owner = c;
                        break;
                    }
                }
                if (owner) {
                    owner->syncHostAndChildGeometry(true);
                } else {
                    unsigned int mask = cre.value_mask;
                    if (cre.window == desktopWindowId()) {
                        mask &= ~(CWStackMode | CWSibling);
                    }
                    XWindowChanges wc{};
                    wc.x = cre.x;
                    wc.y = cre.y;
                    wc.width = cre.width;
                    wc.height = cre.height;
                    wc.border_width = cre.border_width;
                    wc.sibling = cre.above;
                    wc.stack_mode = cre.detail;
                    if (mask != 0) XConfigureWindow(d, cre.window, mask, &wc);
                    if ((cre.value_mask & CWStackMode) && appFrameWindows().contains(cre.window)) {
                        restackStandaloneLayers(cre.window);
                    } else if ((cre.value_mask & CWStackMode) &&
                               (cre.window == dockWindowId() ||
                                popupLayerWindows().contains(cre.window) ||
                                topOverlayWindows().contains(cre.window))) {
                        restackStandaloneLayers();
                    }
                }
            } else if (ev.type == MapNotify && ev.xmap.window != wmCheckWindow()) {
                sawMap = true;
            }
        }
        XFlush(d);

        for (Window hw : clickedHosts) {
            if (onHostButtonPress()) onHostButtonPress()(hw);
        }

        if (sawMap) {
            const QSet<X11AppContainer*> list = activeContainers();
            for (X11AppContainer* c : list) {
                if (c && !c->m_embedded && c->m_pollTimer && c->m_pollTimer->isActive()) {
                    c->tryEmbedWindow();
                }
            }
            if (onRootMapNotify()) onRootMapNotify()();
        }
    }

    static void ensureX11EventMonitor() {
        static QSocketNotifier* s_notifier = nullptr;
        static QTimer* s_drainTimer = nullptr;
        if (s_notifier) return;
        Display* dpy = wmDisplay();
        if (!dpy) return;

        const XAtoms& at = wmAtoms(dpy);
        Window root = DefaultRootWindow(dpy);
        bool claimedWm = false;

        if (qEnvironmentVariableIntValue("TOS_STANDALONE") == 1) {
            wmRedirectErrorFlag() = false;
            auto prev = XSetErrorHandler(&wmRedirectErrorHandler);
            XSelectInput(dpy, root, SubstructureNotifyMask | SubstructureRedirectMask);
            XSync(dpy, False);
            XSetErrorHandler(prev);

            if (!wmRedirectErrorFlag()) {
                claimedWm = true;
                isStandaloneWm() = true;
                ScopedXErrorIgnore guard;
                publishEwmhSupport(dpy, at);
                XFlush(dpy);
            }
        }

        if (!claimedWm) {
            ScopedXErrorIgnore guard;
            XSelectInput(dpy, root, SubstructureNotifyMask);
            XFlush(dpy);
        }

        s_notifier = new QSocketNotifier(ConnectionNumber(dpy), QSocketNotifier::Read);
        QObject::connect(s_notifier, &QSocketNotifier::activated, []() {
            drainWmEvents();
        });

        // Safety drain for events queued into Xlib's buffer during round-trips
        s_drainTimer = new QTimer();
        s_drainTimer->setInterval(30);
        QObject::connect(s_drainTimer, &QTimer::timeout, []() {
            if (Display* d = wmDisplay()) {
                if (XEventsQueued(d, QueuedAlready) > 0) drainWmEvents();
            }
        });
        s_drainTimer->start();
    }

    static QSet<Window> snapshotTopLevelWindows() {
        QSet<Window> res;
        ScopedXErrorIgnore guard;
        Display* dpy = sharedDisplay();
        if (!dpy) return res;

        Window rr = 0, pr = 0;
        Window* kids = nullptr;
        unsigned int n = 0;
        if (XQueryTree(dpy, DefaultRootWindow(dpy), &rr, &pr, &kids, &n) && kids) {
            for (unsigned int i = 0; i < n; ++i) res.insert(kids[i]);
            XFree(kids);
        }
        return res;
    }

    static void pruneDeadWindows(QSet<Window>& known) {
        if (known.isEmpty()) return;
        ScopedXErrorIgnore guard;
        Display* dpy = sharedDisplay();
        if (!dpy) return;

        for (auto it = known.begin(); it != known.end(); ) {
            XWindowAttributes attr;
            if (*it == 0 || !XGetWindowAttributes(dpy, *it, &attr)) it = known.erase(it);
            else ++it;
        }
    }

    static bool isRejectedWindowType(Display* dpy, Window w) {
        const XAtoms& a = atoms(dpy);
        if (a.wmType == 0) return false;

        Atom actual = 0;
        int fmt = 0;
        unsigned long n = 0, after = 0;
        unsigned char* prop = nullptr;
        bool rejected = false;

        if (XGetWindowProperty(dpy, w, a.wmType, 0, 8, False, XA_ATOM,
                               &actual, &fmt, &n, &after, &prop) == Success && prop) {
            Atom* list = reinterpret_cast<Atom*>(prop);
            for (unsigned long k = 0; k < n; ++k) {
                if (isRejectedAtom(a, list[k])) { rejected = true; break; }
            }
            XFree(prop);
        }
        return rejected;
    }

    static QSize getWindowSize(Window w) {
        if (w == 0) return {};
        ScopedXErrorIgnore guard;
        Display* dpy = sharedDisplay();
        if (!dpy) return {};
        XWindowAttributes attr;
        return XGetWindowAttributes(dpy, w, &attr) ? QSize(attr.width, attr.height) : QSize();
    }

    static QString getWindowTitle(Window w) {
        if (w == 0) return {};
        ScopedXErrorIgnore guard;
        Display* dpy = sharedDisplay();
        if (!dpy) return {};

        const XAtoms& a = atoms(dpy);
        QString title;
        Atom actual = 0;
        int fmt = 0;
        unsigned long n = 0, after = 0;
        unsigned char* prop = nullptr;

        if (a.wmName != 0 &&
            XGetWindowProperty(dpy, w, a.wmName, 0, 256, False,
                               a.utf8 ? a.utf8 : AnyPropertyType,
                               &actual, &fmt, &n, &after, &prop) == Success && prop) {
            title = QString::fromUtf8(reinterpret_cast<const char*>(prop), static_cast<int>(n));
            XFree(prop);
        }
        if (title.isEmpty()) {
            char* legacy = nullptr;
            if (XFetchName(dpy, w, &legacy) && legacy) {
                title = QString::fromUtf8(legacy);
                XFree(legacy);
            }
        }
        return title.trimmed();
    }

    static QVector<Window> findNewExternalWindows(Window ignoreWin,
                                                  const QSet<Window>& knownWindows,
                                                  const QSet<pid_t>& embeddedPids = {}) {
        Q_UNUSED(embeddedPids);
        QVector<Window> found;
        ScopedXErrorIgnore guard;
        Display* dpy = sharedDisplay();
        if (!dpy) return found;

        const XAtoms& a = atoms(dpy);
        const pid_t selfPid = getpid();
        Window rr = 0, pr = 0;
        Window* kids = nullptr;
        unsigned int n = 0;

        if (!XQueryTree(dpy, DefaultRootWindow(dpy), &rr, &pr, &kids, &n) || !kids) return found;

        for (unsigned int i = 0; i < n; ++i) {
            Window w = kids[i];
            if (w == ignoreWin || w == wmCheckWindow() || w == desktopWindowId() || w == dockWindowId() ||
                appFrameWindows().contains(w) || popupLayerWindows().contains(w) ||
                topOverlayWindows().contains(w) || knownWindows.contains(w)) continue;
            if (getWindowPid(dpy, w, a.wmPid) == selfPid) continue;

            XWindowAttributes attr;
            if (!XGetWindowAttributes(dpy, w, &attr)) continue;
            if (attr.map_state != IsViewable || attr.override_redirect) continue;
            if (attr.width < 60 || attr.height < 40) continue;

            bool rejected = false;
            if (a.wmType != 0) {
                Atom actual = 0;
                int fmt = 0;
                unsigned long cnt = 0, after = 0;
                unsigned char* prop = nullptr;
                if (XGetWindowProperty(dpy, w, a.wmType, 0, 8, False, XA_ATOM,
                                       &actual, &fmt, &cnt, &after, &prop) == Success && prop) {
                    Atom* list = reinterpret_cast<Atom*>(prop);
                    bool allowed = false;
                    for (unsigned long k = 0; k < cnt; ++k) {
                        if (list[k] == a.typeNormal || list[k] == a.typeDialog) allowed = true;
                        else if (isRejectedAtom(a, list[k])) rejected = true;
                    }
                    XFree(prop);
                    if (rejected || (cnt > 0 && !allowed)) continue;
                }
            }

            Window trans = 0;
            if (XGetTransientForHint(dpy, w, &trans) && trans != 0) continue;

            found.push_back(w);
        }
        XFree(kids);
        return found;
    }

    void launch(const QString& program, const QStringList& args = {}) {
        m_embedded = false;
        m_embeddedXid = 0;
        m_attachedPid = 0;
        m_targetPid = 0;
        m_processExitedEarly = false;
        m_earlyExitTicks = 0;
        m_initialWindows = snapshotTopLevelWindows();

        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("QT_QPA_PLATFORM", "xcb");
        env.insert("GDK_BACKEND", "x11");
        m_proc->setProcessEnvironment(env);

        m_proc->start(program, args);
        m_targetPid = static_cast<pid_t>(m_proc->processId());
        m_pollAttempts = 0;
        m_pollTimer->start(20);
    }

    void attachToPid(pid_t pid, const QSet<Window>& preLaunchWindows = {}, const QSet<Window>& excludeWindows = {}) {
        m_embedded = false;
        m_embeddedXid = 0;
        m_attachedPid = pid;
        m_targetPid = pid;
        m_processExitedEarly = false;
        m_earlyExitTicks = 0;
        m_initialWindows = preLaunchWindows.isEmpty() ? snapshotTopLevelWindows() : preLaunchWindows;
        m_initialWindows.unite(excludeWindows);
        m_pollAttempts = 0;
        m_pollTimer->start(20);
        startWatchTimer();
    }

    void attachToWindow(Window xid) {
        if (xid == 0) return;
        m_pollTimer->stop();
        ScopedXErrorIgnore guard;
        if (Display* dpy = sharedDisplay()) {
            m_attachedPid = getWindowPid(dpy, xid, atoms(dpy).wmPid);
            m_targetPid = m_attachedPid;
        }
        embedWindowId(xid);
        startWatchTimer();
    }

    void setEmbeddedVisible(bool visible) {
        if (m_hostVisible == visible) return;
        m_hostVisible = visible;
        if (!m_embedded || m_embeddedXid == 0) return;

        ScopedXErrorIgnore guard;
        Display* dpy = sharedDisplay();
        if (!dpy) return;
        if (visible && !m_lastClipEmpty) {
            XMapWindow(dpy, m_embeddedXid);
            syncGeometry();
        } else {
            XUnmapWindow(dpy, m_embeddedXid);
        }
        XFlush(dpy);
    }

    void raiseNativeWindow() {
        if (!m_embedded) return;
        Window host = hostWindowId();
        if (host == 0) return;
        ScopedXErrorIgnore guard;
        if (Display* dpy = sharedDisplay()) {
            XRaiseWindow(dpy, host);
            XFlush(dpy);
        }
    }

    void focusNativeWindow() {
        if (!m_embedded || m_embeddedXid == 0 || !m_hostVisible || m_lastClipEmpty) return;
        ScopedXErrorIgnore guard;
        if (Display* dpy = sharedDisplay()) {
            XSetInputFocus(dpy, m_embeddedXid, RevertToParent, CurrentTime);
            XFlush(dpy);
        }
    }

    void setVisibleClipRegion(const QRegion& region) {
        bool nowEmpty = region.isEmpty();
        if (!m_hostVisible || nowEmpty) {
            if (!m_lastClipEmpty) {
                m_lastClipEmpty = true;
                setMask(QRegion(0, 0, 0, 0));
                m_hasMask = true;
                m_lastClipRegion = QRegion();
            }
            return;
        }

        bool wasEmpty = m_lastClipEmpty;
        m_lastClipEmpty = false;
        QRegion full(rect());

        if (region == full) {
            if (m_hasMask || wasEmpty) {
                clearMask();
                m_hasMask = false;
                m_lastClipRegion = full;
                forceChildRedraw();
            }
        } else if (!m_hasMask || wasEmpty || region != m_lastClipRegion) {
            setMask(region);
            m_hasMask = true;
            m_lastClipRegion = region;
        }
    }

    void syncPosition() { syncHostAndChildGeometry(false); }
    void syncGeometry() { syncHostAndChildGeometry(false); }

    void syncHostAndChildGeometry(bool force) {
        Window hostXid = hostWindowId();
        if (hostXid == 0) return;

        QWidget* np = nativeParentWidget();
        if (!np) np = window();
        QPoint rel = (np && np != this) ? mapTo(np, QPoint(0, 0)) : pos();

        qreal dpr = devicePixelRatioF();
        int px = qRound(rel.x() * dpr);
        int py = qRound(rel.y() * dpr);
        int pw = qMax(1, qRound(width() * dpr));
        int ph = qMax(1, qRound(height() * dpr));

        QPoint glob = mapToGlobal(QPoint(0, 0));
        QRect hostRc(px, py, pw, ph);
        QSize physSz(pw, ph);
        QPoint physGlob(qRound(glob.x() * dpr), qRound(glob.y() * dpr));
        bool hostChg = force || (hostRc != m_lastSyncedHostRect);
        bool szChg = force || (physSz != m_lastSyncedSize);
        bool globChg = force || (physGlob != m_lastSyncedGlobalPos);
        if (!hostChg && !szChg && !globChg) return;

        m_lastSyncedHostRect = hostRc;
        m_lastSyncedSize = physSz;
        m_lastSyncedGlobalPos = physGlob;

        ScopedXErrorIgnore guard;
        Display* dpy = sharedDisplay();
        if (!dpy) return;

        const bool standaloneFrame = isStandaloneWm() && window() && window()->parentWidget() == nullptr;
        if (hostChg && !standaloneFrame) {
            XMoveResizeWindow(dpy, hostXid, px, py, static_cast<unsigned int>(pw), static_cast<unsigned int>(ph));
        }
        if (m_embedded && m_embeddedXid != 0) {
            if (szChg) {
                XMoveResizeWindow(dpy, m_embeddedXid, 0, 0, static_cast<unsigned int>(pw), static_cast<unsigned int>(ph));
            }
            if (hostChg || szChg || globChg) {
                XConfigureEvent ce{};
                ce.type = ConfigureNotify;
                ce.display = dpy;
                ce.event = m_embeddedXid;
                ce.window = m_embeddedXid;
                ce.x = physGlob.x();
                ce.y = physGlob.y();
                ce.width = pw;
                ce.height = ph;
                ce.override_redirect = False;
                XSendEvent(dpy, m_embeddedXid, False, StructureNotifyMask, reinterpret_cast<XEvent*>(&ce));
            }
        }
        XFlush(dpy);
    }

    void stopAttached(bool killProcess = true) {
        setClickToFocusArmed(false);
        m_pollTimer->stop();
        if (m_watchTimer) m_watchTimer->stop();

        if (m_embedded && m_embeddedXid != 0) {
            ScopedXErrorIgnore guard;
            if (Display* dpy = sharedDisplay()) {
                const XAtoms& a = atoms(dpy);
                bool sentDelete = false;
                if (a.wmProtocols != 0 && a.wmDelete != 0) {
                    Atom* protos = nullptr;
                    int cnt = 0;
                    if (XGetWMProtocols(dpy, m_embeddedXid, &protos, &cnt) && protos) {
                        for (int i = 0; i < cnt; ++i) {
                            if (protos[i] == a.wmDelete) {
                                XEvent ev{};
                                ev.xclient.type = ClientMessage;
                                ev.xclient.window = m_embeddedXid;
                                ev.xclient.message_type = a.wmProtocols;
                                ev.xclient.format = 32;
                                ev.xclient.data.l[0] = static_cast<long>(a.wmDelete);
                                ev.xclient.data.l[1] = CurrentTime;
                                XSendEvent(dpy, m_embeddedXid, False, NoEventMask, &ev);
                                sentDelete = true;
                                break;
                            }
                        }
                        XFree(protos);
                    }
                }
                if (!sentDelete && !killProcess) XDestroyWindow(dpy, m_embeddedXid);
                XFlush(dpy);
            }
            m_embeddedXid = 0;
        }
        m_embedded = false;

        if (killProcess && m_attachedPid > 1 && m_attachedPid != getpid()) {
            pid_t doomed = m_attachedPid;
            kill(doomed, SIGTERM);
            waitpid(doomed, nullptr, WNOHANG);
            QTimer::singleShot(1200, [doomed]() {
                if (doomed > 1 && doomed != getpid() && kill(doomed, 0) == 0) {
                    kill(doomed, SIGKILL);
                    waitpid(doomed, nullptr, WNOHANG);
                }
            });
        }
        m_attachedPid = 0;

        if (killProcess && m_proc && m_proc->state() != QProcess::NotRunning) {
            m_proc->terminate();
            if (!m_proc->waitForFinished(1500)) m_proc->kill();
        }
    }

protected:
    void resizeEvent(QResizeEvent* e) override {
        QWidget::resizeEvent(e);
        syncGeometry();
    }

    void showEvent(QShowEvent* e) override {
        QWidget::showEvent(e);
        if (m_embedded && m_hostVisible && !m_lastClipEmpty) syncGeometry();
    }

    void closeEvent(QCloseEvent* e) override {
        stopAttached(true);
        QWidget::closeEvent(e);
    }

private slots:
    void tryEmbedWindow() {
        if (m_embedded) { m_pollTimer->stop(); return; }
        if (m_processExitedEarly && ++m_earlyExitTicks > 75) {
            m_pollTimer->stop();
            if (onEarlyExitNoWindow) { onEarlyExitNoWindow(); return; }
            m_status->setText("App exited before opening a window.");
            return;
        }
        if (++m_pollAttempts > 1250) {
            m_pollTimer->stop();
            m_status->setText("Timed out waiting for window.");
            return;
        }

        Window self = window() ? static_cast<Window>(window()->winId()) : 0;
        Window xid = findWindowForPidTree(m_targetPid, self, m_initialWindows);
        if (xid == 0) return;

        m_pollTimer->stop();
        embedWindowId(xid);
    }

private:
    struct XAtoms {
        Atom wmPid = 0, wmName = 0, utf8 = 0, wmType = 0, wmState = 0, wmStateModal = 0;
        Atom wmProtocols = 0, wmDelete = 0;
        Atom supportingWm = 0, supported = 0, activeWindow = 0, fullscreen = 0, closeWindow = 0;
        Atom typeNormal = 0, typeDialog = 0, typeMenu = 0, typePopup = 0, typeDropdown = 0;
        Atom typeTooltip = 0, typeCombo = 0, typeNotif = 0, typeSplash = 0, typeDock = 0, typeDesktop = 0;
    };

    static const XAtoms& atoms(Display* dpy) {
        static XAtoms a;
        static Display* initedFor = nullptr;
        if (dpy && initedFor != dpy) {
            initedFor = dpy;
            a.wmPid        = XInternAtom(dpy, "_NET_WM_PID", False);
            a.wmName       = XInternAtom(dpy, "_NET_WM_NAME", False);
            a.utf8         = XInternAtom(dpy, "UTF8_STRING", False);
            a.wmType       = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE", False);
            a.wmState      = XInternAtom(dpy, "_NET_WM_STATE", False);
            a.wmStateModal = XInternAtom(dpy, "_NET_WM_STATE_MODAL", False);
            a.wmProtocols  = XInternAtom(dpy, "WM_PROTOCOLS", False);
            a.wmDelete     = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
            a.supportingWm = XInternAtom(dpy, "_NET_SUPPORTING_WM_CHECK", False);
            a.supported    = XInternAtom(dpy, "_NET_SUPPORTED", False);
            a.activeWindow = XInternAtom(dpy, "_NET_ACTIVE_WINDOW", False);
            a.fullscreen   = XInternAtom(dpy, "_NET_WM_STATE_FULLSCREEN", False);
            a.closeWindow  = XInternAtom(dpy, "_NET_CLOSE_WINDOW", False);
            a.typeNormal   = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_NORMAL", False);
            a.typeDialog   = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DIALOG", False);
            a.typeMenu     = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_MENU", False);
            a.typePopup    = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_POPUP_MENU", False);
            a.typeDropdown = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DROPDOWN_MENU", False);
            a.typeTooltip  = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_TOOLTIP", False);
            a.typeCombo    = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_COMBO", False);
            a.typeNotif    = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_NOTIFICATION", False);
            a.typeSplash   = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_SPLASH", False);
            a.typeDock     = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DOCK", False);
            a.typeDesktop  = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DESKTOP", False);
        }
        return a;
    }

    static const XAtoms& wmAtoms(Display* dpy) {
        static XAtoms a;
        static Display* initedFor = nullptr;
        if (dpy && initedFor != dpy) {
            initedFor = dpy;
            a.wmPid        = XInternAtom(dpy, "_NET_WM_PID", False);
            a.wmName       = XInternAtom(dpy, "_NET_WM_NAME", False);
            a.utf8         = XInternAtom(dpy, "UTF8_STRING", False);
            a.wmType       = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE", False);
            a.wmState      = XInternAtom(dpy, "_NET_WM_STATE", False);
            a.wmStateModal = XInternAtom(dpy, "_NET_WM_STATE_MODAL", False);
            a.wmProtocols  = XInternAtom(dpy, "WM_PROTOCOLS", False);
            a.wmDelete     = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
            a.supportingWm = XInternAtom(dpy, "_NET_SUPPORTING_WM_CHECK", False);
            a.supported    = XInternAtom(dpy, "_NET_SUPPORTED", False);
            a.activeWindow = XInternAtom(dpy, "_NET_ACTIVE_WINDOW", False);
            a.fullscreen   = XInternAtom(dpy, "_NET_WM_STATE_FULLSCREEN", False);
            a.closeWindow  = XInternAtom(dpy, "_NET_CLOSE_WINDOW", False);
            a.typeNormal   = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_NORMAL", False);
            a.typeDialog   = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DIALOG", False);
            a.typeMenu     = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_MENU", False);
            a.typePopup    = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_POPUP_MENU", False);
            a.typeDropdown = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DROPDOWN_MENU", False);
            a.typeTooltip  = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_TOOLTIP", False);
            a.typeCombo    = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_COMBO", False);
            a.typeNotif    = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_NOTIFICATION", False);
            a.typeSplash   = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_SPLASH", False);
            a.typeDock     = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DOCK", False);
            a.typeDesktop  = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DESKTOP", False);
        }
        return a;
    }

    static bool isRejectedAtom(const XAtoms& a, Atom x) {
        return x == a.typeMenu || x == a.typePopup || x == a.typeDropdown ||
               x == a.typeTooltip || x == a.typeCombo || x == a.typeNotif ||
               x == a.typeSplash || x == a.typeDock || x == a.typeDesktop;
    }

    static bool& wmRedirectErrorFlag() {
        static bool failed = false;
        return failed;
    }

    static int wmRedirectErrorHandler(Display*, XErrorEvent* ev) {
        if (ev && ev->error_code == BadAccess) wmRedirectErrorFlag() = true;
        return 0;
    }

    static void publishEwmhSupport(Display* dpy, const XAtoms& a) {
        Window root = DefaultRootWindow(dpy);
        Window check = XCreateSimpleWindow(dpy, root, -10, -10, 1, 1, 0, 0, 0);
        wmCheckWindow() = check;

        XChangeProperty(dpy, root, a.supportingWm, XA_WINDOW, 32, PropModeReplace, reinterpret_cast<unsigned char*>(&check), 1);
        XChangeProperty(dpy, check, a.supportingWm, XA_WINDOW, 32, PropModeReplace, reinterpret_cast<unsigned char*>(&check), 1);

        const char* title = "T OS";
        XChangeProperty(dpy, check, a.wmName, a.utf8, 8, PropModeReplace, reinterpret_cast<const unsigned char*>(title), 4);

        Atom sup[] = { a.supportingWm, a.wmName, a.activeWindow, a.wmType, a.wmState, a.fullscreen, a.closeWindow };
        XChangeProperty(dpy, root, a.supported, XA_ATOM, 32, PropModeReplace,
                        reinterpret_cast<unsigned char*>(sup), static_cast<int>(sizeof(sup) / sizeof(sup[0])));
    }

    struct ScopedXErrorIgnore {
        using Handler = int (*)(Display*, XErrorEvent*);
        Handler prev = nullptr;
        static int ignoreHandler(Display*, XErrorEvent*) { return 0; }
        ScopedXErrorIgnore()  { prev = XSetErrorHandler(&ignoreHandler); }
        ~ScopedXErrorIgnore() { XSetErrorHandler(prev); }
    };

    static QSet<X11AppContainer*>& activeContainers() {
        static QSet<X11AppContainer*> set;
        return set;
    }

    void forceChildRedraw() {
        if (!m_embedded || m_embeddedXid == 0) return;
        ScopedXErrorIgnore guard;
        if (Display* dpy = sharedDisplay()) {
            XClearArea(dpy, m_embeddedXid, 0, 0, 0, 0, True);
            XFlush(dpy);
        }
    }

    static bool isWindowOrDescendant(Display* dpy, Window cand, Window anc) {
        if (cand == 0 || anc == 0) return false;
        if (cand == anc) return true;
        Window cur = cand;
        for (int depth = 0; depth < 12; ++depth) {
            Window rr = 0, pr = 0;
            Window* kids = nullptr;
            unsigned int n = 0;
            if (!XQueryTree(dpy, cur, &rr, &pr, &kids, &n)) break;
            if (kids) XFree(kids);
            if (pr == anc) return true;
            if (pr == 0 || pr == rr) break;
            cur = pr;
        }
        return false;
    }

    void embedWindowId(Window xid) {
        if (xid == 0 || m_embedded) return;
        Display* dpy = sharedDisplay();
        Window hostXid = hostWindowId();
        if (!dpy || hostXid == 0) return;
        QGuiApplication::sync();

        m_embedded = true;
        m_embeddedXid = xid;
        m_lastSyncedSize = QSize();

        {
            ScopedXErrorIgnore guard;
            const XAtoms& a = atoms(dpy);

            pid_t pid = getWindowPid(dpy, xid, a.wmPid);
            if (pid > 1) { m_attachedPid = pid; m_targetPid = pid; }

            if (a.wmState != 0 && a.wmStateModal != 0) {
                Atom actual = 0;
                int fmt = 0;
                unsigned long cnt = 0, after = 0;
                unsigned char* prop = nullptr;
                if (XGetWindowProperty(dpy, xid, a.wmState, 0, 16, False, XA_ATOM,
                                       &actual, &fmt, &cnt, &after, &prop) == Success && prop) {
                    QVector<Atom> kept;
                    Atom* list = reinterpret_cast<Atom*>(prop);
                    bool hadModal = false;
                    for (unsigned long k = 0; k < cnt; ++k) {
                        if (list[k] == a.wmStateModal) hadModal = true;
                        else kept.push_back(list[k]);
                    }
                    XFree(prop);
                    if (hadModal) {
                        if (kept.isEmpty()) XDeleteProperty(dpy, xid, a.wmState);
                        else XChangeProperty(dpy, xid, a.wmState, XA_ATOM, 32, PropModeReplace,
                                             reinterpret_cast<unsigned char*>(kept.data()), kept.size());
                    }
                }
            }

            if (XSizeHints* hints = XAllocSizeHints()) {
                hints->flags = PMinSize | PMaxSize;
                hints->min_width = 120;
                hints->min_height = 80;
                hints->max_width = 16384;
                hints->max_height = 16384;
                XSetWMNormalHints(dpy, xid, hints);
                XFree(hints);
            }

            XSetWindowBorderWidth(dpy, xid, 0);
            XUnmapWindow(dpy, xid);
            XReparentWindow(dpy, xid, hostXid, 0, 0);

            m_lastSyncedHostRect = QRect();
            m_lastSyncedSize = QSize();
            syncHostAndChildGeometry(true);

            if (m_hostVisible && !m_lastClipEmpty) {
                XMapWindow(dpy, xid);
                XRaiseWindow(dpy, hostXid);
                XSetInputFocus(dpy, xid, RevertToParent, CurrentTime);
            }
            XSync(dpy, False);
        }

        m_status->hide();
        if (onEmbedded) onEmbedded();
        QTimer::singleShot(0, this, [this]() {
            if (m_embedded && m_embeddedXid != 0) syncHostAndChildGeometry(true);
        });
    }

    void startWatchTimer() {
        if (!m_watchTimer) {
            m_watchTimer = new QTimer(this);
            connect(m_watchTimer, &QTimer::timeout, this, [this]() {
                if (m_embedded && m_embeddedXid != 0) {
                    ScopedXErrorIgnore guard;
                    if (Display* dpy = sharedDisplay()) {
                        XWindowAttributes attr;
                        bool exists = (XGetWindowAttributes(dpy, m_embeddedXid, &attr) != 0);
                        bool unmapped = (exists && isVisible() && m_hostVisible && !m_lastClipEmpty && attr.map_state == IsUnmapped);

                        if (!exists || (unmapped && ++m_unmappedTicks >= 3)) {
                            m_embeddedXid = 0;
                            m_watchTimer->stop();
                            if (onProcessExited) onProcessExited();
                            else close();
                            return;
                        }
                        if (!unmapped) {
                            m_unmappedTicks = 0;
                            if (attr.x != 0 || attr.y != 0) {
                                qreal dpr = devicePixelRatioF();
                                XMoveResizeWindow(dpy, m_embeddedXid, 0, 0,
                                                  static_cast<unsigned int>(qMax(1, qRound(width() * dpr))),
                                                  static_cast<unsigned int>(qMax(1, qRound(height() * dpr))));
                                XFlush(dpy);
                            }
                        }

                        Window focused = 0;
                        int rev = 0;
                        XGetInputFocus(dpy, &focused, &rev);
                        bool hasFocus = (focused != 0 && focused != PointerRoot &&
                                         isWindowOrDescendant(dpy, focused, m_embeddedXid));
                        if (hasFocus && !m_hadNativeFocus && onNativeFocus) onNativeFocus();
                        m_hadNativeFocus = hasFocus;
                    }
                }

                if (m_attachedPid > 0) {
                    waitpid(m_attachedPid, nullptr, WNOHANG);
                    if (kill(m_attachedPid, 0) != 0) {
                        m_attachedPid = 0;
                        if (m_embedded) {
                            m_watchTimer->stop();
                            m_pollTimer->stop();
                            if (onProcessExited) onProcessExited();
                            else close();
                        } else {
                            m_processExitedEarly = true;
                        }
                    }
                }
            });
        }
        m_watchTimer->start(250);
    }

    static pid_t getParentPid(pid_t pid) {
        std::ifstream f("/proc/" + std::to_string(pid) + "/stat");
        if (!f.is_open()) return 0;
        std::string line;
        std::getline(f, line);
        auto rp = line.rfind(')');
        if (rp == std::string::npos) return 0;
        char st = 0;
        pid_t ppid = 0;
        return (sscanf(line.c_str() + rp + 2, "%c %d", &st, &ppid) == 2) ? ppid : 0;
    }

    static bool isPidOrDescendant(pid_t cand, pid_t rootPid) {
        if (rootPid <= 1 || cand <= 1) return false;
        pid_t cur = cand;
        for (int depth = 0; depth < 16 && cur > 1; ++depth) {
            if (cur == rootPid) return true;
            cur = getParentPid(cur);
        }
        return false;
    }

    static pid_t getWindowPid(Display* dpy, Window w, Atom pidAtom) {
        if (pidAtom == 0) return 0;
        Atom actual = 0;
        int fmt = 0;
        unsigned long n = 0, after = 0;
        unsigned char* prop = nullptr;
        pid_t pid = 0;
        if (XGetWindowProperty(dpy, w, pidAtom, 0, 1, False, XA_CARDINAL,
                               &actual, &fmt, &n, &after, &prop) == Success && prop) {
            if (n > 0) pid = static_cast<pid_t>(*reinterpret_cast<unsigned long*>(prop));
            XFree(prop);
        }
        return pid;
    }

    static Window searchTreeForPid(Display* dpy, Window cur, pid_t rootPid, Atom pidAtom,
                                   Window ignoreWin, const QSet<Window>& initial) {
        if (cur == ignoreWin) return 0;

        if (!initial.contains(cur)) {
            XWindowAttributes attr;
            if (XGetWindowAttributes(dpy, cur, &attr) &&
                attr.map_state == IsViewable && !attr.override_redirect &&
                attr.width >= 100 && attr.height >= 80 &&
                !isRejectedWindowType(dpy, cur)) {
                pid_t wp = getWindowPid(dpy, cur, pidAtom);
                if (wp > 0 && isPidOrDescendant(wp, rootPid)) return cur;
            }
        }

        Window rr = 0, pr = 0;
        Window* kids = nullptr;
        unsigned int n = 0;
        Window found = 0;
        if (XQueryTree(dpy, cur, &rr, &pr, &kids, &n) && kids) {
            for (int i = static_cast<int>(n) - 1; i >= 0; --i) {
                found = searchTreeForPid(dpy, kids[i], rootPid, pidAtom, ignoreWin, initial);
                if (found != 0) break;
            }
            XFree(kids);
        }
        return found;
    }

    static Window findWindowForPidTree(pid_t rootPid, Window ignoreWin, const QSet<Window>& initial) {
        ScopedXErrorIgnore guard;
        Display* dpy = sharedDisplay();
        if (!dpy) return 0;

        Atom pidAtom = atoms(dpy).wmPid;
        Window root = DefaultRootWindow(dpy);
        Window found = searchTreeForPid(dpy, root, rootPid, pidAtom, ignoreWin, initial);
        if (found != 0) return found;

        Window rr = 0, pr = 0;
        Window* kids = nullptr;
        unsigned int n = 0;
        if (XQueryTree(dpy, root, &rr, &pr, &kids, &n) && kids) {
            pid_t selfPid = getpid();
            for (int i = static_cast<int>(n) - 1; i >= 0; --i) {
                Window w = kids[i];
                if (w == ignoreWin || w == wmCheckWindow() || w == desktopWindowId() || w == dockWindowId() ||
                    appFrameWindows().contains(w) || popupLayerWindows().contains(w) ||
                    topOverlayWindows().contains(w) || initial.contains(w)) continue;
                if (getWindowPid(dpy, w, pidAtom) == selfPid) continue;
                XWindowAttributes attr;
                if (XGetWindowAttributes(dpy, w, &attr) &&
                    attr.map_state == IsViewable && !attr.override_redirect &&
                    attr.width >= 120 && attr.height >= 90 &&
                    !isRejectedWindowType(dpy, w)) {
                    found = w;
                    break;
                }
            }
            XFree(kids);
        }
        return found;
    }

    QVBoxLayout* m_layout = nullptr;
    QLabel* m_status = nullptr;
    QProcess* m_proc = nullptr;
    QTimer* m_pollTimer = nullptr;
    QTimer* m_watchTimer = nullptr;
    QSet<Window> m_initialWindows;
    Window m_embeddedXid = 0;
    pid_t m_attachedPid = 0;
    pid_t m_targetPid = 0;
    int m_pollAttempts = 0;
    int m_unmappedTicks = 0;
    bool m_embedded = false;
    bool m_hadNativeFocus = false;
    bool m_processExitedEarly = false;
    int m_earlyExitTicks = 0;
    bool m_hostVisible = true;
    bool m_lastClipEmpty = false;
    bool m_hasMask = false;
    QRegion m_lastClipRegion;
    QSize m_lastSyncedSize;
    QRect m_lastSyncedHostRect;
    QPoint m_lastSyncedGlobalPos;
    bool m_clickGrabArmed = false;
};
