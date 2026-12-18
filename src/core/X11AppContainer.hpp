#pragma once

#include <QWidget>
#include <QVBoxLayout>
#include <QLabel>
#include <QProcess>
#include <QTimer>
#include <QSocketNotifier>
#include <QCloseEvent>
#include <QResizeEvent>
#include <QHideEvent>
#include <QShowEvent>
#include <QProcessEnvironment>
#include <QRegion>
#include <QSet>
#include <QSize>
#include <QVector>
#include <QtMath>

#include <fstream>
#include <functional>
#include <string>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <X11/Xlib.h>
#include <X11/Xatom.h>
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

    explicit X11AppContainer(QWidget *parent = nullptr)
        : QWidget(parent),
          m_layout(new QVBoxLayout(this)),
          m_status(new QLabel("Launching app...", this)),
          m_proc(new QProcess(this)),
          m_pollTimer(new QTimer(this))
    {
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
        m_status->setStyleSheet("color: #a1a1aa; background: #141418; font-size: 12px;");
        m_layout->addWidget(m_status);

        connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                this, [this](int, QProcess::ExitStatus) {
            if (m_embedded) {
                m_pollTimer->stop();
                if (onProcessExited) onProcessExited();
                else this->close();
            }
        });

        connect(m_pollTimer, &QTimer::timeout, this, &X11AppContainer::tryEmbedWindow);
        ensureX11EventMonitor();
        activeContainers().insert(this);
    }

    ~X11AppContainer() override {
        activeContainers().remove(this);
    }

    Window embeddedWindowId() const { return m_embeddedXid; }
    Window hostWindowId() const { return static_cast<Window>(const_cast<X11AppContainer*>(this)->winId()); }
    pid_t attachedPid() const { return m_attachedPid > 0 ? m_attachedPid : m_targetPid; }
    bool isEmbedded() const { return m_embedded; }

    static Display *sharedDisplay() {
        static Display *s_dpy = nullptr;
        if (!s_dpy) {
            s_dpy = XOpenDisplay(nullptr);
        }
        return s_dpy;
    }

    static std::function<void()> &onRootMapNotify() {
        static std::function<void()> cb;
        return cb;
    }

    static Window &wmCheckWindow() {
        static Window win = 0;
        return win;
    }

    static bool &isStandaloneWm() {
        static bool active = false;
        return active;
    }

    static bool &wmRedirectErrorFlag() {
        static bool failed = false;
        return failed;
    }

    static int wmRedirectErrorHandler(Display *, XErrorEvent *ev) {
        if (ev && ev->error_code == BadAccess) {
            wmRedirectErrorFlag() = true;
        }
        return 0;
    }

    static void publishEwmhSupport(Display *dpy) {
        Window root = DefaultRootWindow(dpy);
        Window check = XCreateSimpleWindow(dpy, root, -10, -10, 1, 1, 0, 0, 0);
        wmCheckWindow() = check;

        Atom netSupport = XInternAtom(dpy, "_NET_SUPPORTING_WM_CHECK", False);
        Atom netWmName  = XInternAtom(dpy, "_NET_WM_NAME", False);
        Atom utf8Str    = XInternAtom(dpy, "UTF8_STRING", False);
        Atom netSup     = XInternAtom(dpy, "_NET_SUPPORTED", False);

        XChangeProperty(dpy, root, netSupport, XA_WINDOW, 32, PropModeReplace,
                        reinterpret_cast<unsigned char *>(&check), 1);
        XChangeProperty(dpy, check, netSupport, XA_WINDOW, 32, PropModeReplace,
                        reinterpret_cast<unsigned char *>(&check), 1);

        const char *wmTitle = "T OS";
        XChangeProperty(dpy, check, netWmName, utf8Str, 8, PropModeReplace,
                        reinterpret_cast<const unsigned char *>(wmTitle), 4);

        Atom supported[] = {
            netSupport,
            netWmName,
            XInternAtom(dpy, "_NET_ACTIVE_WINDOW", False),
            XInternAtom(dpy, "_NET_WM_WINDOW_TYPE", False),
            XInternAtom(dpy, "_NET_WM_STATE", False),
            XInternAtom(dpy, "_NET_WM_STATE_FULLSCREEN", False),
            XInternAtom(dpy, "_NET_CLOSE_WINDOW", False)
        };
        XChangeProperty(dpy, root, netSup, XA_ATOM, 32, PropModeReplace,
                        reinterpret_cast<unsigned char *>(supported),
                        static_cast<int>(sizeof(supported) / sizeof(supported[0])));
    }

    static void ensureX11EventMonitor() {
        static QSocketNotifier *s_notifier = nullptr;
        if (s_notifier) return;
        Display *dpy = sharedDisplay();
        if (!dpy) return;

        Window root = DefaultRootWindow(dpy);
        bool wantWm = (qEnvironmentVariableIntValue("TOS_STANDALONE") == 1);
        bool claimedWm = false;

        if (wantWm) {
            wmRedirectErrorFlag() = false;
            auto prev = XSetErrorHandler(&wmRedirectErrorHandler);
            XSelectInput(dpy, root, SubstructureNotifyMask | SubstructureRedirectMask);
            XSync(dpy, False);
            XSetErrorHandler(prev);

            if (!wmRedirectErrorFlag()) {
                claimedWm = true;
                isStandaloneWm() = true;
                ScopedXErrorIgnore guard;
                publishEwmhSupport(dpy);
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
            Display *d = sharedDisplay();
            if (!d) return;
            ScopedXErrorIgnore guard;
            const bool wm = isStandaloneWm();
            const pid_t selfPid = getpid();
            Atom pidAtom = XInternAtom(d, "_NET_WM_PID", True);
            Atom activeAtom = XInternAtom(d, "_NET_ACTIVE_WINDOW", False);
            bool sawMap = false;

            while (XPending(d) > 0) {
                XEvent ev;
                XNextEvent(d, &ev);

                if (wm && ev.type == MapRequest) {
                    Window w = ev.xmaprequest.window;
                    XMapWindow(d, w);
                    pid_t ownerPid = getWindowPid(d, w, pidAtom);
                    if (ownerPid == selfPid) {
                        XRaiseWindow(d, w);
                        XSync(d, False);
                        XWindowAttributes attr{};
                        if (XGetWindowAttributes(d, w, &attr) && attr.map_state == IsViewable) {
                            XSetInputFocus(d, w, RevertToParent, CurrentTime);
                            XChangeProperty(d, DefaultRootWindow(d), activeAtom, XA_WINDOW, 32,
                                            PropModeReplace, reinterpret_cast<unsigned char *>(&w), 1);
                        }
                    } else {
                        sawMap = true;
                    }
                } else if (wm && ev.type == ConfigureRequest) {
                    const XConfigureRequestEvent &cre = ev.xconfigurerequest;
                    X11AppContainer *ownerContainer = nullptr;
                    for (X11AppContainer *c : activeContainers()) {
                        if (c && c->m_embedded && c->m_embeddedXid == cre.window) {
                            ownerContainer = c;
                            break;
                        }
                    }
                    if (ownerContainer) {
                        ownerContainer->syncHostAndChildGeometry(true);
                    } else {
                        XWindowChanges wc{};
                        wc.x = cre.x;
                        wc.y = cre.y;
                        wc.width = cre.width;
                        wc.height = cre.height;
                        wc.border_width = cre.border_width;
                        wc.sibling = cre.above;
                        wc.stack_mode = cre.detail;
                        XConfigureWindow(d, cre.window, cre.value_mask, &wc);
                    }
                } else if (ev.type == MapNotify) {
                    if (ev.xmap.window != wmCheckWindow()) {
                        sawMap = true;
                    }
                }
            }

            if (sawMap) {
                const QSet<X11AppContainer*> list = activeContainers();
                for (X11AppContainer *c : list) {
                    if (c && !c->m_embedded && c->m_pollTimer && c->m_pollTimer->isActive()) {
                        c->tryEmbedWindow();
                    }
                }
                if (onRootMapNotify()) onRootMapNotify()();
            }
        });
    }

    static QSet<Window> snapshotTopLevelWindows() {
        QSet<Window> result;
        ScopedXErrorIgnore guard;
        Display *dpy = sharedDisplay();
        if (!dpy) return result;

        Window rootReturn = 0, parentReturn = 0;
        Window *children = nullptr;
        unsigned int nChildren = 0;

        if (XQueryTree(dpy, DefaultRootWindow(dpy), &rootReturn, &parentReturn, &children, &nChildren) && children) {
            for (unsigned int i = 0; i < nChildren; ++i) {
                result.insert(children[i]);
            }
            XFree(children);
        }
        return result;
    }

    static void pruneDeadWindows(QSet<Window> &known) {
        if (known.isEmpty()) return;
        ScopedXErrorIgnore guard;
        Display *dpy = sharedDisplay();
        if (!dpy) return;

        for (auto it = known.begin(); it != known.end(); ) {
            XWindowAttributes attrs;
            if (*it == 0 || !XGetWindowAttributes(dpy, *it, &attrs)) {
                it = known.erase(it);
            } else {
                ++it;
            }
        }
    }

    static bool isRejectedWindowType(Display *dpy, Window w) {
        Atom wmTypeAtom = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE", True);
        if (wmTypeAtom == 0) return false;

        Atom menuAtom         = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_MENU", True);
        Atom popupMenuAtom    = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_POPUP_MENU", True);
        Atom dropdownMenuAtom = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DROPDOWN_MENU", True);
        Atom tooltipAtom      = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_TOOLTIP", True);
        Atom comboAtom        = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_COMBO", True);
        Atom notifAtom        = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_NOTIFICATION", True);
        Atom splashAtom       = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_SPLASH", True);
        Atom dockAtom         = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DOCK", True);
        Atom desktopAtom      = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DESKTOP", True);

        Atom actualType = 0;
        int actualFormat = 0;
        unsigned long nItems = 0, bytesAfter = 0;
        unsigned char *prop = nullptr;
        bool rejected = false;
        if (XGetWindowProperty(dpy, w, wmTypeAtom, 0, 8, False, XA_ATOM,
                               &actualType, &actualFormat, &nItems, &bytesAfter, &prop) == Success && prop) {
            Atom *atoms = reinterpret_cast<Atom *>(prop);
            for (unsigned long k = 0; k < nItems; ++k) {
                Atom a = atoms[k];
                if (a == menuAtom || a == popupMenuAtom || a == dropdownMenuAtom ||
                    a == tooltipAtom || a == comboAtom || a == notifAtom ||
                    a == splashAtom || a == dockAtom || a == desktopAtom) {
                    rejected = true;
                    break;
                }
            }
            XFree(prop);
        }
        return rejected;
    }

    static QSize getWindowSize(Window w) {
        if (w == 0) return {};
        ScopedXErrorIgnore guard;
        Display *dpy = sharedDisplay();
        if (!dpy) return {};
        XWindowAttributes attrs;
        if (XGetWindowAttributes(dpy, w, &attrs)) {
            return QSize(attrs.width, attrs.height);
        }
        return {};
    }

    static QString getWindowTitle(Window w) {
        if (w == 0) return {};
        ScopedXErrorIgnore guard;
        Display *dpy = sharedDisplay();
        if (!dpy) return {};

        QString title;
        Atom netWmName = XInternAtom(dpy, "_NET_WM_NAME", True);
        Atom utf8Str   = XInternAtom(dpy, "UTF8_STRING", True);
        Atom actualType = 0;
        int actualFormat = 0;
        unsigned long nItems = 0, bytesAfter = 0;
        unsigned char *prop = nullptr;

        if (netWmName != 0 &&
            XGetWindowProperty(dpy, w, netWmName, 0, 256, False,
                               utf8Str ? utf8Str : AnyPropertyType,
                               &actualType, &actualFormat, &nItems, &bytesAfter, &prop) == Success && prop) {
            title = QString::fromUtf8(reinterpret_cast<const char*>(prop), static_cast<int>(nItems));
            XFree(prop);
        }

        if (title.isEmpty()) {
            char *legacyName = nullptr;
            if (XFetchName(dpy, w, &legacyName) && legacyName) {
                title = QString::fromUtf8(legacyName);
                XFree(legacyName);
            }
        }
        return title.trimmed();
    }

    static QVector<Window> findNewExternalWindows(Window ignoreWin,
                                                  const QSet<Window> &knownWindows,
                                                  const QSet<pid_t> &embeddedPids = {}) {
        Q_UNUSED(embeddedPids);
        QVector<Window> found;
        ScopedXErrorIgnore guard;
        Display *dpy = sharedDisplay();
        if (!dpy) return found;

        Atom wmTypeAtom       = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE", True);
        Atom normalAtom       = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_NORMAL", True);
        Atom dialogAtom       = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DIALOG", True);
        Atom menuAtom         = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_MENU", True);
        Atom popupMenuAtom    = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_POPUP_MENU", True);
        Atom dropdownMenuAtom = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DROPDOWN_MENU", True);
        Atom tooltipAtom      = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_TOOLTIP", True);
        Atom comboAtom        = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_COMBO", True);
        Atom notifAtom        = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_NOTIFICATION", True);
        Atom splashAtom       = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_SPLASH", True);
        Atom dockAtom         = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DOCK", True);
        Atom desktopAtom      = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DESKTOP", True);

        Atom pidAtom = XInternAtom(dpy, "_NET_WM_PID", True);
        const pid_t selfPid = getpid();

        Window root = DefaultRootWindow(dpy);
        Window rootReturn = 0, parentReturn = 0;
        Window *children = nullptr;
        unsigned int nChildren = 0;

        if (XQueryTree(dpy, root, &rootReturn, &parentReturn, &children, &nChildren) && children) {
            for (unsigned int i = 0; i < nChildren; ++i) {
                Window w = children[i];
                if (w == ignoreWin || w == wmCheckWindow() || knownWindows.contains(w)) continue;
                pid_t ownerPid = getWindowPid(dpy, w, pidAtom);
                if (ownerPid == selfPid) continue;

                XWindowAttributes attrs;
                if (!XGetWindowAttributes(dpy, w, &attrs)) continue;
                if (attrs.map_state != IsViewable || attrs.override_redirect) continue;
                if (attrs.width < 220 || attrs.height < 160) continue;

                bool isDialog = false;
                bool isRejectedType = false;
                if (wmTypeAtom != 0) {
                    Atom actualType = 0;
                    int actualFormat = 0;
                    unsigned long nItems = 0, bytesAfter = 0;
                    unsigned char *prop = nullptr;
                    if (XGetWindowProperty(dpy, w, wmTypeAtom, 0, 8, False, XA_ATOM,
                                           &actualType, &actualFormat, &nItems, &bytesAfter, &prop) == Success && prop) {
                        Atom *atoms = reinterpret_cast<Atom *>(prop);
                        bool sawAllowed = false;
                        for (unsigned long k = 0; k < nItems; ++k) {
                            Atom a = atoms[k];
                            if (a == normalAtom) {
                                sawAllowed = true;
                            } else if (a == dialogAtom) {
                                sawAllowed = true;
                                isDialog = true;
                            } else if (a == menuAtom || a == popupMenuAtom || a == dropdownMenuAtom ||
                                       a == tooltipAtom || a == comboAtom || a == notifAtom ||
                                       a == splashAtom || a == dockAtom || a == desktopAtom) {
                                isRejectedType = true;
                            }
                        }
                        XFree(prop);
                        if (isRejectedType || (nItems > 0 && !sawAllowed)) continue;
                    }
                }

                Window transientFor = 0;
                bool hasTransient = (XGetTransientForHint(dpy, w, &transientFor) && transientFor != 0);
                if ((hasTransient || isDialog) && (attrs.width < 380 || attrs.height < 280)) {
                    continue;
                }

                found.push_back(w);
            }
            XFree(children);
        }

        return found;
    }

    void launch(const QString &program, const QStringList &args = {}) {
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

    void attachToPid(pid_t pid, const QSet<Window> &preLaunchWindows = {}, const QSet<Window> &excludeWindows = {}) {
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
        Display *dpy = sharedDisplay();
        if (dpy) {
            Atom pidAtom = XInternAtom(dpy, "_NET_WM_PID", True);
            m_attachedPid = getWindowPid(dpy, xid, pidAtom);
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
        Display *dpy = sharedDisplay();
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
        Display *dpy = sharedDisplay();
        if (!dpy) return;
        XRaiseWindow(dpy, host);
        XFlush(dpy);
    }

    void focusNativeWindow() {
        if (!m_embedded || m_embeddedXid == 0 || !m_hostVisible || m_lastClipEmpty) return;
        ScopedXErrorIgnore guard;
        Display *dpy = sharedDisplay();
        if (!dpy) return;
        XSetInputFocus(dpy, m_embeddedXid, RevertToParent, CurrentTime);
        XFlush(dpy);
    }

    void setVisibleClipRegion(const QRegion &region) {
        const bool nowEmpty = region.isEmpty();
        if (!m_hostVisible || nowEmpty) {
            if (!m_lastClipEmpty) {
                m_lastClipEmpty = true;
                setMask(QRegion(0, 0, 0, 0));
                m_hasMask = true;
                m_lastClipRegion = QRegion();
            }
            return;
        }

        const bool wasEmpty = m_lastClipEmpty;
        m_lastClipEmpty = false;

        const QRegion fullRegion(rect());
        const bool isUnoccluded = (region == fullRegion);

        if (isUnoccluded) {
            if (m_hasMask || wasEmpty) {
                clearMask();
                m_hasMask = false;
                m_lastClipRegion = fullRegion;
                forceChildRedraw();
            }
        } else if (!m_hasMask || wasEmpty || region != m_lastClipRegion) {
            setMask(region);
            m_hasMask = true;
            m_lastClipRegion = region;
        }
    }

    void syncPosition() {
        syncHostAndChildGeometry(false);
    }

    void syncGeometry() {
        syncHostAndChildGeometry(false);
    }

    void syncHostAndChildGeometry(bool force) {
        Window hostXid = hostWindowId();
        if (hostXid == 0) return;

        QWidget *natParent = nativeParentWidget();
        if (!natParent) natParent = window();
        QPoint rel = (natParent && natParent != this) ? mapTo(natParent, QPoint(0, 0)) : pos();

        qreal dpr = devicePixelRatioF();
        int physX = qRound(rel.x() * dpr);
        int physY = qRound(rel.y() * dpr);
        int physW = qMax(1, qRound(width() * dpr));
        int physH = qMax(1, qRound(height() * dpr));

        QRect hostRect(physX, physY, physW, physH);
        QSize physSz(physW, physH);

        const bool hostChanged = force || (hostRect != m_lastSyncedHostRect);
        const bool sizeChanged = force || (physSz != m_lastSyncedSize);
        if (!hostChanged && !sizeChanged) return;

        m_lastSyncedHostRect = hostRect;
        m_lastSyncedSize = physSz;

        ScopedXErrorIgnore guard;
        Display *dpy = sharedDisplay();
        if (!dpy) return;

        if (hostChanged) {
            XMoveResizeWindow(dpy, hostXid, physX, physY,
                              static_cast<unsigned int>(physW),
                              static_cast<unsigned int>(physH));
        }

        if (m_embedded && m_embeddedXid != 0) {
            if (sizeChanged) {
                XMoveResizeWindow(dpy, m_embeddedXid, 0, 0,
                                  static_cast<unsigned int>(physW),
                                  static_cast<unsigned int>(physH));
            }
            if (hostChanged || sizeChanged) {
                QPoint glob = mapToGlobal(QPoint(0, 0));
                XConfigureEvent ce{};
                ce.type = ConfigureNotify;
                ce.display = dpy;
                ce.event = m_embeddedXid;
                ce.window = m_embeddedXid;
                ce.x = qRound(glob.x() * dpr);
                ce.y = qRound(glob.y() * dpr);
                ce.width = physW;
                ce.height = physH;
                ce.border_width = 0;
                ce.above = 0;
                ce.override_redirect = False;
                XSendEvent(dpy, m_embeddedXid, False, StructureNotifyMask, reinterpret_cast<XEvent *>(&ce));
            }
        }

        XFlush(dpy);
    }

    void stopAttached(bool killProcess = true) {
        m_pollTimer->stop();
        if (m_watchTimer) m_watchTimer->stop();

        if (m_embedded && m_embeddedXid != 0) {
            ScopedXErrorIgnore guard;
            Display *dpy = sharedDisplay();
            if (dpy) {
                Atom wmProtocols = XInternAtom(dpy, "WM_PROTOCOLS", True);
                Atom wmDelete    = XInternAtom(dpy, "WM_DELETE_WINDOW", True);
                bool sentDelete = false;
                if (wmProtocols != 0 && wmDelete != 0) {
                    Atom *protos = nullptr;
                    int count = 0;
                    if (XGetWMProtocols(dpy, m_embeddedXid, &protos, &count) && protos) {
                        for (int i = 0; i < count; ++i) {
                            if (protos[i] == wmDelete) {
                                XEvent ev{};
                                ev.xclient.type = ClientMessage;
                                ev.xclient.window = m_embeddedXid;
                                ev.xclient.message_type = wmProtocols;
                                ev.xclient.format = 32;
                                ev.xclient.data.l[0] = static_cast<long>(wmDelete);
                                ev.xclient.data.l[1] = CurrentTime;
                                XSendEvent(dpy, m_embeddedXid, False, NoEventMask, &ev);
                                sentDelete = true;
                                break;
                            }
                        }
                        XFree(protos);
                    }
                }
                if (!sentDelete && !killProcess) {
                    XDestroyWindow(dpy, m_embeddedXid);
                }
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
                if (doomed > 1 && kill(doomed, 0) == 0) {
                    kill(doomed, SIGKILL);
                    waitpid(doomed, nullptr, WNOHANG);
                }
            });
        }
        m_attachedPid = 0;

        if (killProcess && m_proc && m_proc->state() != QProcess::NotRunning) {
            m_proc->terminate();
            if (!m_proc->waitForFinished(1500)) {
                m_proc->kill();
            }
        }
    }

protected:
    void resizeEvent(QResizeEvent *event) override {
        QWidget::resizeEvent(event);
        syncGeometry();
    }

    void showEvent(QShowEvent *event) override {
        QWidget::showEvent(event);
        if (m_embedded && m_hostVisible && !m_lastClipEmpty) {
            syncGeometry();
        }
    }

    void closeEvent(QCloseEvent *event) override {
        stopAttached(true);
        QWidget::closeEvent(event);
    }

private slots:
    void tryEmbedWindow() {
        if (m_embedded) {
            m_pollTimer->stop();
            return;
        }
        if (m_processExitedEarly && ++m_earlyExitTicks > 75) {
            m_pollTimer->stop();
            if (onEarlyExitNoWindow) {
                onEarlyExitNoWindow();
                return;
            }
            m_status->setText("App exited before opening a window.\nRight-click icon → More Settings → View Launch Log.");
            return;
        }
        if (++m_pollAttempts > 1250) {
            m_pollTimer->stop();
            m_status->setText("Timed out waiting for app window.\nRight-click icon → More Settings → View Launch Log.");
            return;
        }

        Window selfWin = this->window() ? static_cast<Window>(this->window()->winId()) : 0;
        Window xid = findWindowForPidTree(m_targetPid, selfWin, m_initialWindows);
        if (xid == 0) return;

        m_pollTimer->stop();
        embedWindowId(xid);
    }

private:
    struct ScopedXErrorIgnore {
        using Handler = int (*)(Display *, XErrorEvent *);
        Handler prev = nullptr;
        static int ignoreHandler(Display *, XErrorEvent *) { return 0; }
        ScopedXErrorIgnore()  { prev = XSetErrorHandler(&ignoreHandler); }
        ~ScopedXErrorIgnore() { XSetErrorHandler(prev); }
    };

    static QSet<X11AppContainer*> &activeContainers() {
        static QSet<X11AppContainer*> set;
        return set;
    }

    void forceChildRedraw() {
        if (!m_embedded || m_embeddedXid == 0) return;
        ScopedXErrorIgnore guard;
        if (Display *dpy = sharedDisplay()) {
            XClearArea(dpy, m_embeddedXid, 0, 0, 0, 0, True);
            XFlush(dpy);
        }
    }

    static bool isWindowOrDescendant(Display *dpy, Window candidate, Window ancestor) {
        if (candidate == 0 || ancestor == 0) return false;
        if (candidate == ancestor) return true;
        Window cur = candidate;
        for (int depth = 0; depth < 12; ++depth) {
            Window rootRet = 0, parentRet = 0;
            Window *kids = nullptr;
            unsigned int nKids = 0;
            if (!XQueryTree(dpy, cur, &rootRet, &parentRet, &kids, &nKids)) break;
            if (kids) XFree(kids);
            if (parentRet == ancestor) return true;
            if (parentRet == 0 || parentRet == rootRet) break;
            cur = parentRet;
        }
        return false;
    }

    void embedWindowId(Window xid) {
        if (xid == 0 || m_embedded) return;
        Display *dpy = sharedDisplay();
        if (!dpy) return;

        Window hostXid = hostWindowId();
        if (hostXid == 0) return;

        m_embedded = true;
        m_embeddedXid = xid;
        m_lastSyncedSize = QSize();

        {
            ScopedXErrorIgnore guard;

            Atom pidAtom = XInternAtom(dpy, "_NET_WM_PID", True);
            pid_t realPid = getWindowPid(dpy, xid, pidAtom);
            if (realPid > 1) {
                m_attachedPid = realPid;
                m_targetPid = realPid;
            }

            Atom wmState = XInternAtom(dpy, "_NET_WM_STATE", True);
            Atom modalAtom = XInternAtom(dpy, "_NET_WM_STATE_MODAL", True);
            if (wmState != 0 && modalAtom != 0) {
                Atom actualType = 0;
                int actualFormat = 0;
                unsigned long nItems = 0, bytesAfter = 0;
                unsigned char *prop = nullptr;
                if (XGetWindowProperty(dpy, xid, wmState, 0, 16, False, XA_ATOM,
                                       &actualType, &actualFormat, &nItems, &bytesAfter, &prop) == Success && prop) {
                    QVector<Atom> kept;
                    Atom *atoms = reinterpret_cast<Atom *>(prop);
                    bool hadModal = false;
                    for (unsigned long k = 0; k < nItems; ++k) {
                        if (atoms[k] == modalAtom) hadModal = true;
                        else kept.push_back(atoms[k]);
                    }
                    XFree(prop);
                    if (hadModal) {
                        if (kept.isEmpty()) XDeleteProperty(dpy, xid, wmState);
                        else XChangeProperty(dpy, xid, wmState, XA_ATOM, 32, PropModeReplace,
                                             reinterpret_cast<unsigned char *>(kept.data()), kept.size());
                    }
                }
            }

            XSizeHints *hints = XAllocSizeHints();
            if (hints) {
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
    }

    void startWatchTimer() {
        if (!m_watchTimer) {
            m_watchTimer = new QTimer(this);
            connect(m_watchTimer, &QTimer::timeout, this, [this]() {
                if (m_embedded && m_embeddedXid != 0) {
                    ScopedXErrorIgnore guard;
                    Display *dpy = sharedDisplay();
                    if (dpy) {
                        XWindowAttributes attrs;
                        bool exists = (XGetWindowAttributes(dpy, m_embeddedXid, &attrs) != 0);
                        bool unmappedByApp = (exists && m_hostVisible && !m_lastClipEmpty &&
                                              attrs.map_state == IsUnmapped);
                        if (!exists || unmappedByApp) {
                            if (!exists) {
                                m_embeddedXid = 0;
                                m_watchTimer->stop();
                                if (onProcessExited) onProcessExited();
                                else this->close();
                                return;
                            }
                            if (++m_unmappedTicks >= 3) {
                                m_embeddedXid = 0;
                                m_watchTimer->stop();
                                if (onProcessExited) onProcessExited();
                                else this->close();
                                return;
                            }
                        } else {
                            m_unmappedTicks = 0;
                            if (attrs.x != 0 || attrs.y != 0) {
                                qreal dpr = devicePixelRatioF();
                                int physW = qMax(1, qRound(width() * dpr));
                                int physH = qMax(1, qRound(height() * dpr));
                                XMoveResizeWindow(dpy, m_embeddedXid, 0, 0,
                                                  static_cast<unsigned int>(physW),
                                                  static_cast<unsigned int>(physH));
                                XFlush(dpy);
                            }
                        }

                        Window focused = 0;
                        int revertTo = 0;
                        XGetInputFocus(dpy, &focused, &revertTo);
                        bool hasNativeFocus = (focused != 0 && focused != PointerRoot &&
                                               isWindowOrDescendant(dpy, focused, m_embeddedXid));

                        if (hasNativeFocus && !m_hadNativeFocus && onNativeFocus) {
                            onNativeFocus();
                        }
                        m_hadNativeFocus = hasNativeFocus;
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
                            else this->close();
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
        auto rparen = line.rfind(')');
        if (rparen == std::string::npos) return 0;

        char state = 0;
        pid_t ppid = 0;
        if (sscanf(line.c_str() + rparen + 2, "%c %d", &state, &ppid) == 2) {
            return ppid;
        }
        return 0;
    }

    static bool isPidOrDescendant(pid_t candidate, pid_t rootPid) {
        if (rootPid <= 1 || candidate <= 1) return false;
        pid_t cur = candidate;
        for (int depth = 0; depth < 16 && cur > 1; ++depth) {
            if (cur == rootPid) return true;
            cur = getParentPid(cur);
        }
        return false;
    }

    static pid_t getWindowPid(Display *dpy, Window w, Atom pidAtom) {
        if (pidAtom == 0) return 0;
        Atom actualType = 0;
        int actualFormat = 0;
        unsigned long nItems = 0, bytesAfter = 0;
        unsigned char *prop = nullptr;
        pid_t pid = 0;

        if (XGetWindowProperty(dpy, w, pidAtom, 0, 1, False, XA_CARDINAL,
                               &actualType, &actualFormat, &nItems, &bytesAfter, &prop) == Success && prop) {
            if (nItems > 0) {
                pid = static_cast<pid_t>(*reinterpret_cast<unsigned long *>(prop));
            }
            XFree(prop);
        }
        return pid;
    }

    static Window searchTreeForPid(Display *dpy, Window current, pid_t rootPid, Atom pidAtom,
                                   Window ignoreWin, const QSet<Window> &initialWindows) {
        if (current == ignoreWin) return 0;

        if (!initialWindows.contains(current)) {
            XWindowAttributes attrs;
            if (XGetWindowAttributes(dpy, current, &attrs) &&
                attrs.map_state == IsViewable && !attrs.override_redirect &&
                attrs.width >= 100 && attrs.height >= 80 &&
                !isRejectedWindowType(dpy, current)) {
                pid_t winPid = getWindowPid(dpy, current, pidAtom);
                if (winPid > 0 && isPidOrDescendant(winPid, rootPid)) {
                    return current;
                }
            }
        }

        Window rootReturn = 0, parentReturn = 0;
        Window *children = nullptr;
        unsigned int nChildren = 0;
        Window found = 0;

        if (XQueryTree(dpy, current, &rootReturn, &parentReturn, &children, &nChildren) && children) {
            for (int i = static_cast<int>(nChildren) - 1; i >= 0; --i) {
                found = searchTreeForPid(dpy, children[i], rootPid, pidAtom, ignoreWin, initialWindows);
                if (found != 0) break;
            }
            XFree(children);
        }
        return found;
    }

    static Window findWindowForPidTree(pid_t rootPid, Window ignoreWin, const QSet<Window> &initialWindows) {
        ScopedXErrorIgnore guard;
        Display *dpy = sharedDisplay();
        if (!dpy) return 0;

        Atom pidAtom = XInternAtom(dpy, "_NET_WM_PID", True);
        Window root = DefaultRootWindow(dpy);

        Window found = searchTreeForPid(dpy, root, rootPid, pidAtom, ignoreWin, initialWindows);

        if (found == 0) {
            Window rootReturn = 0, parentReturn = 0;
            Window *children = nullptr;
            unsigned int nChildren = 0;

            if (XQueryTree(dpy, root, &rootReturn, &parentReturn, &children, &nChildren) && children) {
                for (int i = static_cast<int>(nChildren) - 1; i >= 0; --i) {
                    Window w = children[i];
                    if (w == ignoreWin || w == wmCheckWindow() || initialWindows.contains(w)) continue;
                    if (getWindowPid(dpy, w, pidAtom) == getpid()) continue;

                    XWindowAttributes attrs;
                    if (XGetWindowAttributes(dpy, w, &attrs) &&
                        attrs.map_state == IsViewable && !attrs.override_redirect &&
                        attrs.width >= 120 && attrs.height >= 90 &&
                        !isRejectedWindowType(dpy, w)) {
                        found = w;
                        break;
                    }
                }
                XFree(children);
            }
        }

        return found;
    }

    QVBoxLayout *m_layout = nullptr;
    QLabel *m_status = nullptr;
    QProcess *m_proc = nullptr;
    QTimer *m_pollTimer = nullptr;
    QTimer *m_watchTimer = nullptr;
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
};
