#pragma once

#include "OSWindow.hpp"
#include "TLang.hpp"
#include "os_core.h"
#include "sandbox_core.h"
#include "tos_container.h"
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontMetricsF>
#include <QFrame>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QProcessEnvironment>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QSlider>
#include <QSocketNotifier>
#include <QStackedWidget>
#include <QStringDecoder>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTimer>
#include <QVBoxLayout>
#include <QVector>
#include <QWheelEvent>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <pwd.h>
#include <pty.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

inline QColor termXtermColor(int idx) {
    static const char* kBase16[16] = {
        "#1c1c22", "#e06c75", "#57e389", "#e5c07b", "#62a0ea", "#c678dd", "#56b6c2", "#d4d4d8",
        "#636d83", "#ff7b72", "#7ee787", "#f2cc60", "#79c0ff", "#d2a8ff", "#76e3ea", "#ffffff"
    };
    if (idx < 0) return QColor();
    if (idx < 16) return QColor(kBase16[idx]);
    if (idx < 232) {
        int n = idx - 16;
        auto ch = [](int c) { return c == 0 ? 0 : 55 + c * 40; };
        return QColor(ch(n / 36), ch((n / 6) % 6), ch(n % 6));
    }
    int g = 8 + (idx - 232) * 10;
    return QColor(g, g, g);
}

struct TerminalPrefs {
    QString preset = "Fedora Dark";
    QString fontFamily = "DejaVu Sans Mono";
    int fontSize = 13;
    int bgOpacity = 88;
    QString cursorStyle = "I-Beam";
    QString promptStyle = "Fedora";
    bool wordWrap = false;
};

struct TermPalette {
    QString bgHex;
    QString headerHex;
    QString fgHex;
    QString userHex;
    QString pathHex;
    QString borderHex;
    bool isLight = false;
};

class TosPtyProcess : public QObject {
public:
    std::function<void(const QByteArray&)> onOutput;
    std::function<void(int)> onFinished;

    explicit TosPtyProcess(QObject* parent = nullptr) : QObject(parent) {
        m_reapTimer = new QTimer(this);
        m_reapTimer->setInterval(120);
        connect(m_reapTimer, &QTimer::timeout, this, &TosPtyProcess::checkChildExited);
    }

    ~TosPtyProcess() override {
        stop(true);
    }

    bool isRunning() const {
        return m_pid > 0 && m_masterFd >= 0;
    }

    pid_t pid() const { return m_pid; }

    bool start(const QString& shellBin, const QString& cmd, const QString& cwd,
               const QProcessEnvironment& env, int rows, int cols, int pxW, int pxH,
               bool sandboxMode, const QString& sbRoot, const QString& realHome, const QString& nsCwd) {
        stop(true);

        struct winsize ws{};
        ws.ws_row = static_cast<unsigned short>(qBound(4, rows, 500));
        ws.ws_col = static_cast<unsigned short>(qBound(16, cols, 500));
        ws.ws_xpixel = static_cast<unsigned short>(qMax(0, pxW));
        ws.ws_ypixel = static_cast<unsigned short>(qMax(0, pxH));

        int masterFd = -1;
        int slaveFd = -1;
        if (openpty(&masterFd, &slaveFd, nullptr, nullptr, &ws) != 0) {
            masterFd = posix_openpt(O_RDWR | O_NOCTTY);
            if (masterFd < 0) return false;
            if (grantpt(masterFd) != 0 || unlockpt(masterFd) != 0) {
                ::close(masterFd);
                return false;
            }
            const char* slaveName = ptsname(masterFd);
            if (!slaveName) {
                ::close(masterFd);
                return false;
            }
            slaveFd = ::open(slaveName, O_RDWR | O_NOCTTY);
            if (slaveFd < 0) {
                ::close(masterFd);
                return false;
            }
            ioctl(slaveFd, TIOCSWINSZ, &ws);
        }

        struct termios tio{};
        if (tcgetattr(slaveFd, &tio) == 0) {
            tio.c_iflag |= (ICRNL | IXON);
#ifdef IUTF8
            tio.c_iflag |= IUTF8;
#endif
            tio.c_oflag |= (OPOST | ONLCR);
            tio.c_lflag |= (ISIG | ICANON | ECHO | ECHOE | ECHOK | IEXTEN);
            tio.c_cc[VINTR]  = 0x03;
            tio.c_cc[VQUIT]  = 0x1c;
            tio.c_cc[VERASE] = 0x7f;
            tio.c_cc[VKILL]  = 0x15;
            tio.c_cc[VEOF]   = 0x04;
            tio.c_cc[VSUSP]  = 0x1a;
            cfsetispeed(&tio, B38400);
            cfsetospeed(&tio, B38400);
            tcsetattr(slaveFd, TCSANOW, &tio);
        }

        int fl = fcntl(masterFd, F_GETFL, 0);
        if (fl >= 0) fcntl(masterFd, F_SETFL, fl | O_NONBLOCK);
        int fdFl = fcntl(masterFd, F_GETFD, 0);
        if (fdFl >= 0) fcntl(masterFd, F_SETFD, fdFl | FD_CLOEXEC);

        QByteArray shB = shellBin.toUtf8();
        QByteArray cmdB = cmd.toUtf8();
        QByteArray cwdB = cwd.toUtf8();
        QByteArray sbB = sbRoot.toUtf8();
        QByteArray rhB = realHome.toUtf8();
        QByteArray nsCwdB = nsCwd.toUtf8();

        QStringList envList = env.toStringList();
        QVector<QByteArray> envBytes;
        envBytes.reserve(envList.size());
        for (const QString& e : envList) envBytes.push_back(e.toUtf8());
        QVector<char*> envPtrs;
        envPtrs.reserve(envBytes.size() + 1);
        for (QByteArray& b : envBytes) envPtrs.push_back(b.data());
        envPtrs.push_back(nullptr);

        pid_t child = fork();
        if (child < 0) {
            ::close(masterFd);
            ::close(slaveFd);
            return false;
        }

        if (child == 0) {
            sigset_t emptyMask;
            sigemptyset(&emptyMask);
            sigprocmask(SIG_SETMASK, &emptyMask, nullptr);
            signal(SIGINT, SIG_DFL);
            signal(SIGQUIT, SIG_DFL);
            signal(SIGTSTP, SIG_DFL);
            signal(SIGTTIN, SIG_DFL);
            signal(SIGTTOU, SIG_DFL);
            signal(SIGPIPE, SIG_DFL);
            signal(SIGCHLD, SIG_DFL);
            signal(SIGHUP, SIG_DFL);
            signal(SIGTERM, SIG_DFL);

            ::close(masterFd);
            setsid();
            ioctl(slaveFd, TIOCSCTTY, 0);

            dup2(slaveFd, STDIN_FILENO);
            dup2(slaveFd, STDOUT_FILENO);
            dup2(slaveFd, STDERR_FILENO);
            if (slaveFd > STDERR_FILENO) ::close(slaveFd);

            if (sandboxMode && tos_enter_sandbox(sbB.constData(), rhB.constData()) == 0) {
                (void)chdir(nsCwdB.constData());
            } else {
                (void)chdir(cwdB.constData());
            }

            char* argv[4];
            argv[0] = shB.data();
            argv[1] = const_cast<char*>("-c");
            argv[2] = cmdB.data();
            argv[3] = nullptr;

            execve(shB.constData(), argv, envPtrs.data());
            execvp(shB.constData(), argv);
            _exit(127);
        }

        ::close(slaveFd);
        m_masterFd = masterFd;
        m_pid = child;

        m_notifier = new QSocketNotifier(m_masterFd, QSocketNotifier::Read, this);
        connect(m_notifier, &QSocketNotifier::activated, this, &TosPtyProcess::drainMaster);
        m_reapTimer->start();
        return true;
    }

    void writeBytes(const QByteArray& data) {
        if (m_masterFd < 0 || data.isEmpty()) return;
        const char* ptr = data.constData();
        ssize_t rem = data.size();
        int retries = 0;
        while (rem > 0 && retries < 25) {
            ssize_t n = ::write(m_masterFd, ptr, static_cast<size_t>(rem));
            if (n > 0) {
                ptr += n;
                rem -= n;
            } else if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) {
                usleep(1000);
                ++retries;
            } else {
                break;
            }
        }
    }

    void resize(int rows, int cols, int pxW, int pxH) {
        if (m_masterFd < 0) return;
        struct winsize ws{};
        ws.ws_row = static_cast<unsigned short>(qBound(4, rows, 500));
        ws.ws_col = static_cast<unsigned short>(qBound(16, cols, 500));
        ws.ws_xpixel = static_cast<unsigned short>(qMax(0, pxW));
        ws.ws_ypixel = static_cast<unsigned short>(qMax(0, pxH));
        ioctl(m_masterFd, TIOCSWINSZ, &ws);
        pid_t fg = tcgetpgrp(m_masterFd);
        if (fg > 1) ::kill(-fg, SIGWINCH);
        if (m_pid > 1) ::kill(-m_pid, SIGWINCH);
    }

    void sendInterrupt() {
        if (m_masterFd >= 0) {
            char ctrlC = 0x03;
            (void)::write(m_masterFd, &ctrlC, 1);
            pid_t fg = tcgetpgrp(m_masterFd);
            if (fg > 1) ::kill(-fg, SIGINT);
        }
        if (m_pid > 1) ::kill(-m_pid, SIGINT);
    }

    void stop(bool force) {
        if (m_reapTimer) m_reapTimer->stop();
        if (m_notifier) {
            m_notifier->setEnabled(false);
            m_notifier->deleteLater();
            m_notifier = nullptr;
        }
        if (m_masterFd >= 0) {
            ::close(m_masterFd);
            m_masterFd = -1;
        }
        if (m_pid > 1) {
            ::kill(-m_pid, force ? SIGKILL : SIGHUP);
            ::kill(m_pid, force ? SIGKILL : SIGHUP);
            int st = 0;
            if (waitpid(m_pid, &st, WNOHANG) == 0) {
                usleep(15000);
                if (waitpid(m_pid, &st, WNOHANG) == 0 && force) {
                    ::kill(-m_pid, SIGKILL);
                    ::kill(m_pid, SIGKILL);
                    waitpid(m_pid, &st, WNOHANG);
                }
            }
            m_pid = -1;
        }
    }

private:
    int m_masterFd = -1;
    pid_t m_pid = -1;
    QSocketNotifier* m_notifier = nullptr;
    QTimer* m_reapTimer = nullptr;

    void drainMaster() {
        if (m_masterFd < 0) return;
        QByteArray total;
        char buf[8192];
        while (true) {
            ssize_t n = ::read(m_masterFd, buf, sizeof(buf));
            if (n > 0) {
                total.append(buf, static_cast<int>(n));
                if (total.size() >= 131072) break;
            } else {
                break;
            }
        }
        if (!total.isEmpty() && onOutput) {
            onOutput(total);
        }
        checkChildExited();
    }

    void checkChildExited() {
        if (m_pid <= 0) return;
        int status = 0;
        pid_t r = waitpid(m_pid, &status, WNOHANG);
        if (r == m_pid || (r < 0 && errno == ECHILD)) {
            if (m_masterFd >= 0) {
                char buf[4096];
                QByteArray tail;
                while (true) {
                    ssize_t n = ::read(m_masterFd, buf, sizeof(buf));
                    if (n > 0) tail.append(buf, static_cast<int>(n));
                    else break;
                }
                if (!tail.isEmpty() && onOutput) onOutput(tail);
            }
            int exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : 128;
            m_pid = -1;
            stop(false);
            if (onFinished) onFinished(exitCode);
        }
    }
};

class TerminalGridView : public QWidget {
public:
    std::function<void(const QByteArray&)> onSendInput;
    std::function<void(int, int, int, int)> onGridResized;
    std::function<void()> onExitAltScreen;
    std::function<void(const QString&)> onTitleChanged;
    std::function<void(int)> onZoomDelta;

    explicit TerminalGridView(QWidget* parent = nullptr)
        : QWidget(parent), m_utf8(QStringDecoder::Utf8) {
        setFocusPolicy(Qt::StrongFocus);
        setAttribute(Qt::WA_TranslucentBackground);
        resizeGrid(24, 80);

        m_blinkTimer = new QTimer(this);
        m_blinkTimer->setInterval(530);
        connect(m_blinkTimer, &QTimer::timeout, this, [this]() {
            if (isVisible()) {
                m_blinkOn = !m_blinkOn;
                update();
            }
        });
        m_blinkTimer->start();
    }

    int rows() const { return m_rows; }
    int cols() const { return m_cols; }

    void setVisualStyle(const TermPalette& pal, const QString& fontFamily, int fontSizePx,
                        int bgAlpha, const QString& cursorStyle, const QColor& accent) {
        m_pal = pal;
        m_fontFamily = fontFamily;
        m_fontSizePx = fontSizePx;
        m_bgAlpha = bgAlpha;
        m_cursorStyle = cursorStyle;
        m_accent = accent;
        recomputeMetrics();
        update();
    }

    void resetForSession() {
        m_utf8.resetState();
        m_escState = EscState::Normal;
        m_escBuf.clear();
        m_appCursorKeys = false;
        m_bracketedPaste = false;
        m_cursorVisible = true;
        m_blinkOn = true;
        resetAttrs();
        resizeGrid(m_rows, m_cols);
        clearScreen(2);
        m_curRow = 0;
        m_curCol = 0;
        m_pendingWrap = false;
        m_scrollTop = 0;
        m_scrollBottom = qMax(0, m_rows - 1);
        update();
    }

    void feedBytes(const QByteArray& bytes) {
        QString text = m_utf8.decode(bytes);
        if (text.isEmpty()) return;

        for (int i = 0; i < text.size(); ++i) {
            QChar ch = text[i];
            ushort u = ch.unicode();

            if (m_escState == EscState::Normal) {
                if (u == 0x1B) {
                    m_escState = EscState::Esc;
                    m_escBuf.clear();
                } else if (u == '\r') {
                    m_curCol = 0;
                    m_pendingWrap = false;
                } else if (u == '\n' || u == 0x0B || u == 0x0C) {
                    lineFeed();
                } else if (u == '\b') {
                    if (m_pendingWrap) m_pendingWrap = false;
                    else if (m_curCol > 0) --m_curCol;
                } else if (u == '\t') {
                    m_pendingWrap = false;
                    int nextTab = ((m_curCol / 8) + 1) * 8;
                    m_curCol = qMin(m_cols - 1, nextTab);
                } else if (u == 0x07) {
                    continue;
                } else if (u >= 0x20) {
                    putChar(ch);
                }
            } else if (m_escState == EscState::Esc) {
                if (ch == '[') {
                    m_escState = EscState::Csi;
                    m_escBuf.clear();
                } else if (ch == ']') {
                    m_escState = EscState::Osc;
                    m_escBuf.clear();
                } else if (ch == 'P' || ch == '_' || ch == '^') {
                    m_escState = EscState::Dcs;
                    m_escBuf.clear();
                } else if (ch == '(' || ch == ')' || ch == '*' || ch == '+' || ch == '#') {
                    m_escState = EscState::Charset;
                } else if (ch == '7') {
                    saveCursor();
                    m_escState = EscState::Normal;
                } else if (ch == '8') {
                    restoreCursor();
                    m_escState = EscState::Normal;
                } else if (ch == 'D') {
                    lineFeed();
                    m_escState = EscState::Normal;
                } else if (ch == 'M') {
                    reverseIndex();
                    m_escState = EscState::Normal;
                } else if (ch == 'E') {
                    m_curCol = 0;
                    lineFeed();
                    m_escState = EscState::Normal;
                } else if (ch == 'c') {
                    resetForSession();
                } else {
                    m_escState = EscState::Normal;
                }
            } else if (m_escState == EscState::Charset) {
                m_escState = EscState::Normal;
            } else if (m_escState == EscState::Csi) {
                if (u >= 0x40 && u <= 0x7E) {
                    handleCsi(m_escBuf, ch);
                    m_escState = EscState::Normal;
                } else {
                    if (m_escBuf.size() < 96) m_escBuf.append(ch);
                }
            } else if (m_escState == EscState::Osc) {
                if (u == 0x07) {
                    handleOsc(m_escBuf);
                    m_escState = EscState::Normal;
                } else if (u == 0x1B && i + 1 < text.size() && text[i + 1] == '\\') {
                    handleOsc(m_escBuf);
                    ++i;
                    m_escState = EscState::Normal;
                } else {
                    if (m_escBuf.size() < 256) m_escBuf.append(ch);
                }
            } else if (m_escState == EscState::Dcs) {
                if (u == 0x07) {
                    m_escState = EscState::Normal;
                } else if (u == 0x1B && i + 1 < text.size() && text[i + 1] == '\\') {
                    ++i;
                    m_escState = EscState::Normal;
                }
            }
        }
        m_blinkOn = true;
        update();
    }

    QPair<int, int> computeGridDimensions() const {
        qreal cw = qMax<qreal>(6.0, m_cellW);
        qreal ch = qMax<qreal>(12.0, m_cellH);
        int c = qBound(24, static_cast<int>((width() - 20) / cw), 400);
        int r = qBound(6, static_cast<int>((height() - 16) / ch), 200);
        return {r, c};
    }

protected:
    bool event(QEvent* e) override {
        if (e->type() == QEvent::ShortcutOverride) {
            e->accept();
            return true;
        }
        return QWidget::event(e);
    }

    void resizeEvent(QResizeEvent* e) override {
        QWidget::resizeEvent(e);
        recomputeMetrics();
    }

    void mousePressEvent(QMouseEvent* e) override {
        setFocus();
        QWidget::mousePressEvent(e);
    }

    void wheelEvent(QWheelEvent* e) override {
        if (!onSendInput) return;
        int steps = e->angleDelta().y() / 120;
        if (steps == 0) steps = (e->angleDelta().y() > 0) ? 1 : -1;
        QByteArray seq = (steps > 0)
            ? (m_appCursorKeys ? QByteArray("\x1bOA") : QByteArray("\x1b[A"))
            : (m_appCursorKeys ? QByteArray("\x1bOB") : QByteArray("\x1b[B"));
        int count = qBound(1, qAbs(steps) * 3, 9);
        for (int i = 0; i < count; ++i) onSendInput(seq);
        e->accept();
    }

    void keyPressEvent(QKeyEvent* e) override {
        if (!onSendInput) {
            QWidget::keyPressEvent(e);
            return;
        }
        m_blinkOn = true;
        update();

        int key = e->key();
        Qt::KeyboardModifiers mods = e->modifiers();
        bool ctrl = (mods & Qt::ControlModifier);
        bool alt = (mods & Qt::AltModifier);
        bool shift = (mods & Qt::ShiftModifier);

        if (ctrl && !alt && (key == Qt::Key_Plus || key == Qt::Key_Equal)) {
            if (onZoomDelta) onZoomDelta(1);
            e->accept();
            return;
        }
        if (ctrl && !alt && key == Qt::Key_Minus) {
            if (onZoomDelta) onZoomDelta(-1);
            e->accept();
            return;
        }
        if (ctrl && !alt && key == Qt::Key_0) {
            if (onZoomDelta) onZoomDelta(0);
            e->accept();
            return;
        }

        if ((ctrl && shift && key == Qt::Key_V) || (shift && key == Qt::Key_Insert)) {
            pasteClipboardToPty();
            e->accept();
            return;
        }

        if (key == Qt::Key_Return || key == Qt::Key_Enter) {
            onSendInput(alt ? QByteArray("\x1b\r") : QByteArray("\r"));
            e->accept();
            return;
        }
        if (key == Qt::Key_Backspace) {
            QByteArray b = ctrl ? QByteArray("\x08") : QByteArray("\x7f");
            onSendInput(alt ? (QByteArray("\x1b") + b) : b);
            e->accept();
            return;
        }
        if (key == Qt::Key_Tab) {
            onSendInput(QByteArray("\t"));
            e->accept();
            return;
        }
        if (key == Qt::Key_Backtab) {
            onSendInput(QByteArray("\x1b[Z"));
            e->accept();
            return;
        }
        if (key == Qt::Key_Escape) {
            onSendInput(QByteArray("\x1b"));
            e->accept();
            return;
        }

        auto sendNav = [&](char letter, int tildeNum) {
            int modCode = 1 + (shift ? 1 : 0) + (alt ? 2 : 0) + (ctrl ? 4 : 0);
            if (tildeNum > 0) {
                if (modCode > 1) {
                    onSendInput(QString("\x1b[%1;%2~").arg(tildeNum).arg(modCode).toLatin1());
                } else {
                    onSendInput(QString("\x1b[%1~").arg(tildeNum).toLatin1());
                }
            } else {
                if (modCode > 1) {
                    onSendInput(QString("\x1b[1;%1%2").arg(modCode).arg(letter).toLatin1());
                } else if (m_appCursorKeys) {
                    onSendInput(QByteArray("\x1bO") + letter);
                } else {
                    onSendInput(QByteArray("\x1b[") + letter);
                }
            }
        };

        switch (key) {
            case Qt::Key_Up:       sendNav('A', 0); e->accept(); return;
            case Qt::Key_Down:     sendNav('B', 0); e->accept(); return;
            case Qt::Key_Right:    sendNav('C', 0); e->accept(); return;
            case Qt::Key_Left:     sendNav('D', 0); e->accept(); return;
            case Qt::Key_Home:     sendNav('H', 0); e->accept(); return;
            case Qt::Key_End:      sendNav('F', 0); e->accept(); return;
            case Qt::Key_Insert:   sendNav(0, 2);   e->accept(); return;
            case Qt::Key_Delete:   sendNav(0, 3);   e->accept(); return;
            case Qt::Key_PageUp:   sendNav(0, 5);   e->accept(); return;
            case Qt::Key_PageDown: sendNav(0, 6);   e->accept(); return;
            case Qt::Key_F1:       onSendInput("\x1bOP");   e->accept(); return;
            case Qt::Key_F2:       onSendInput("\x1bOQ");   e->accept(); return;
            case Qt::Key_F3:       onSendInput("\x1bOR");   e->accept(); return;
            case Qt::Key_F4:       onSendInput("\x1bOS");   e->accept(); return;
            case Qt::Key_F5:       onSendInput("\x1b[15~"); e->accept(); return;
            case Qt::Key_F6:       onSendInput("\x1b[17~"); e->accept(); return;
            case Qt::Key_F7:       onSendInput("\x1b[18~"); e->accept(); return;
            case Qt::Key_F8:       onSendInput("\x1b[19~"); e->accept(); return;
            case Qt::Key_F9:       onSendInput("\x1b[20~"); e->accept(); return;
            case Qt::Key_F10:      onSendInput("\x1b[21~"); e->accept(); return;
            case Qt::Key_F11:      onSendInput("\x1b[23~"); e->accept(); return;
            case Qt::Key_F12:      onSendInput("\x1b[24~"); e->accept(); return;
            default: break;
        }

        if (ctrl) {
            if (key >= Qt::Key_A && key <= Qt::Key_Z) {
                char code = static_cast<char>(key - Qt::Key_A + 1);
                QByteArray seq(1, code);
                onSendInput(alt ? (QByteArray("\x1b") + seq) : seq);
                e->accept();
                return;
            }
            if (key == Qt::Key_Space || key == Qt::Key_At) {
                char z = 0x00;
                onSendInput(QByteArray(&z, 1));
                e->accept();
                return;
            }
            if (key == Qt::Key_BracketLeft) {
                onSendInput(QByteArray("\x1b"));
                e->accept();
                return;
            }
            if (key == Qt::Key_Backslash) {
                onSendInput(QByteArray("\x1c"));
                e->accept();
                return;
            }
            if (key == Qt::Key_BracketRight) {
                onSendInput(QByteArray("\x1d"));
                e->accept();
                return;
            }
            if (key == Qt::Key_AsciiCircum || key == Qt::Key_6) {
                onSendInput(QByteArray("\x1e"));
                e->accept();
                return;
            }
            if (key == Qt::Key_Underscore) {
                onSendInput(QByteArray("\x1f"));
                e->accept();
                return;
            }
        }

        QString txt = e->text();
        if (!txt.isEmpty()) {
            QByteArray utf = txt.toUtf8();
            if (alt && !utf.startsWith('\x1b')) {
                utf.prepend('\x1b');
            }
            onSendInput(utf);
            e->accept();
            return;
        }

        QWidget::keyPressEvent(e);
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::TextAntialiasing, true);

        QColor defaultBg(m_pal.bgHex);
        defaultBg.setAlpha(m_bgAlpha);
        p.fillRect(rect(), defaultBg);

        QColor defaultFg(m_pal.fgHex);
        QFont baseFont(m_fontFamily);
        baseFont.setPixelSize(m_fontSizePx);
        baseFont.setStyleHint(QFont::Monospace);

        const qreal padX = 10.0;
        const qreal padY = 8.0;

        for (int r = 0; r < m_rows; ++r) {
            qreal y = padY + r * m_cellH;
            for (int c = 0; c < m_cols; ++c) {
                const Cell& cell = m_cells[r][c];
                QColor fg = cell.fg.isValid() ? cell.fg : defaultFg;
                QColor bg = cell.bg;
                if (cell.inverse) {
                    QColor tmp = fg;
                    fg = bg.isValid() ? bg : QColor(m_pal.bgHex);
                    bg = tmp;
                }
                if (cell.dim) fg.setAlpha(165);

                QRectF cellRect(padX + c * m_cellW, y, m_cellW + 0.4, m_cellH + 0.4);
                if (bg.isValid()) {
                    p.fillRect(cellRect, bg);
                }

                if (!cell.ch.isNull() && cell.ch != QChar(' ')) {
                    QFont f = baseFont;
                    f.setBold(cell.bold);
                    f.setItalic(cell.italic);
                    f.setUnderline(cell.underline);
                    p.setFont(f);
                    p.setPen(fg);
                    p.drawText(QRectF(padX + c * m_cellW, y, m_cellW * 2.0, m_cellH),
                               Qt::AlignLeft | Qt::AlignVCenter, QString(cell.ch));
                }
            }
        }

        if (m_cursorVisible && m_blinkOn &&
            m_curRow >= 0 && m_curRow < m_rows && m_curCol >= 0 && m_curCol < m_cols) {
            qreal cx = padX + m_curCol * m_cellW;
            qreal cy = padY + m_curRow * m_cellH;
            QColor curCol = m_accent.isValid() ? m_accent : defaultFg;

            if (m_cursorStyle == "I-Beam") {
                p.fillRect(QRectF(cx, cy + 1.0, 2.0, m_cellH - 2.0), curCol);
            } else if (m_cursorStyle == "Thin") {
                p.fillRect(QRectF(cx, cy + m_cellH - 2.5, m_cellW, 2.0), curCol);
            } else {
                QColor blockBg = curCol;
                blockBg.setAlpha(200);
                p.fillRect(QRectF(cx, cy, m_cellW, m_cellH), blockBg);
                const Cell& under = m_cells[m_curRow][m_curCol];
                if (!under.ch.isNull() && under.ch != QChar(' ')) {
                    p.setFont(baseFont);
                    p.setPen(QColor(m_pal.bgHex));
                    p.drawText(QRectF(cx, cy, m_cellW * 2.0, m_cellH),
                               Qt::AlignLeft | Qt::AlignVCenter, QString(under.ch));
                }
            }
        }
    }

private:
    enum class EscState { Normal, Esc, Csi, Osc, Dcs, Charset };

    struct Cell {
        QChar ch = QChar(' ');
        QColor fg;
        QColor bg;
        bool bold = false;
        bool dim = false;
        bool italic = false;
        bool underline = false;
        bool inverse = false;
    };

    TermPalette m_pal{"#1e1e24", "#26262e", "#ebebf0", "#57e389", "#62a0ea", "rgba(255,255,255,24)", false};
    QString m_fontFamily = "DejaVu Sans Mono";
    int m_fontSizePx = 13;
    int m_bgAlpha = 235;
    QString m_cursorStyle = "Block";
    QColor m_accent = QColor("#3b82f6");
    qreal m_cellW = 8.0;
    qreal m_cellH = 17.0;

    int m_rows = 24;
    int m_cols = 80;
    QVector<QVector<Cell>> m_cells;

    int m_curRow = 0;
    int m_curCol = 0;
    bool m_pendingWrap = false;
    int m_savedRow = 0;
    int m_savedCol = 0;

    int m_scrollTop = 0;
    int m_scrollBottom = 23;

    QColor m_fg;
    QColor m_bg;
    bool m_bold = false;
    bool m_dim = false;
    bool m_italic = false;
    bool m_underline = false;
    bool m_inverse = false;

    bool m_appCursorKeys = false;
    bool m_bracketedPaste = false;
    bool m_cursorVisible = true;
    bool m_blinkOn = true;
    QTimer* m_blinkTimer = nullptr;

    QStringDecoder m_utf8;
    EscState m_escState = EscState::Normal;
    QString m_escBuf;

    void pasteClipboardToPty() {
        if (!onSendInput) return;
        QString txt = QApplication::clipboard()->text();
        if (txt.isEmpty()) return;
        txt.replace("\r\n", "\r").replace('\n', '\r');
        QByteArray payload = txt.toUtf8();
        if (m_bracketedPaste) {
            onSendInput("\x1b[200~" + payload + "\x1b[201~");
        } else {
            onSendInput(payload);
        }
    }

    void recomputeMetrics() {
        QFont f(m_fontFamily);
        f.setPixelSize(m_fontSizePx);
        f.setStyleHint(QFont::Monospace);
        QFontMetricsF fm(f);
        m_cellW = qMax<qreal>(6.0, fm.horizontalAdvance(QChar('M')));
        m_cellH = qMax<qreal>(12.0, fm.height() + 2.0);

        auto [newRows, newCols] = computeGridDimensions();
        if (newRows != m_rows || newCols != m_cols) {
            resizeGrid(newRows, newCols);
            if (onGridResized) {
                onGridResized(m_rows, m_cols, width(), height());
            }
        }
    }

    void resizeGrid(int newRows, int newCols) {
        newRows = qBound(4, newRows, 500);
        newCols = qBound(16, newCols, 500);
        QVector<QVector<Cell>> next(newRows, QVector<Cell>(newCols));
        int copyR = qMin(m_rows, newRows);
        int copyC = qMin(m_cols, newCols);
        for (int r = 0; r < copyR && r < m_cells.size(); ++r) {
            for (int c = 0; c < copyC && c < m_cells[r].size(); ++c) {
                next[r][c] = m_cells[r][c];
            }
        }
        m_cells = std::move(next);
        m_rows = newRows;
        m_cols = newCols;
        m_curRow = qBound(0, m_curRow, m_rows - 1);
        m_curCol = qBound(0, m_curCol, m_cols - 1);
        m_scrollTop = 0;
        m_scrollBottom = m_rows - 1;
        m_pendingWrap = false;
    }

    void resetAttrs() {
        m_fg = QColor();
        m_bg = QColor();
        m_bold = false;
        m_dim = false;
        m_italic = false;
        m_underline = false;
        m_inverse = false;
    }

    Cell blankCell() const {
        Cell c;
        c.ch = QChar(' ');
        c.fg = m_fg;
        c.bg = m_bg;
        return c;
    }

    void saveCursor() {
        m_savedRow = m_curRow;
        m_savedCol = m_curCol;
    }

    void restoreCursor() {
        m_curRow = qBound(0, m_savedRow, m_rows - 1);
        m_curCol = qBound(0, m_savedCol, m_cols - 1);
        m_pendingWrap = false;
    }

    void scrollRegionUp(int top, int bottom, int count = 1) {
        top = qBound(0, top, m_rows - 1);
        bottom = qBound(top, bottom, m_rows - 1);
        count = qBound(1, count, bottom - top + 1);
        for (int n = 0; n < count; ++n) {
            for (int r = top; r < bottom; ++r) {
                m_cells[r] = m_cells[r + 1];
            }
            m_cells[bottom].fill(blankCell());
        }
    }

    void scrollRegionDown(int top, int bottom, int count = 1) {
        top = qBound(0, top, m_rows - 1);
        bottom = qBound(top, bottom, m_rows - 1);
        count = qBound(1, count, bottom - top + 1);
        for (int n = 0; n < count; ++n) {
            for (int r = bottom; r > top; --r) {
                m_cells[r] = m_cells[r - 1];
            }
            m_cells[top].fill(blankCell());
        }
    }

    void lineFeed() {
        m_pendingWrap = false;
        if (m_curRow == m_scrollBottom) {
            scrollRegionUp(m_scrollTop, m_scrollBottom, 1);
        } else if (m_curRow + 1 < m_rows) {
            ++m_curRow;
        }
    }

    void reverseIndex() {
        m_pendingWrap = false;
        if (m_curRow == m_scrollTop) {
            scrollRegionDown(m_scrollTop, m_scrollBottom, 1);
        } else if (m_curRow > 0) {
            --m_curRow;
        }
    }

    void putChar(QChar ch) {
        if (m_pendingWrap) {
            m_curCol = 0;
            lineFeed();
        }
        if (m_curRow >= 0 && m_curRow < m_rows && m_curCol >= 0 && m_curCol < m_cols) {
            Cell& cell = m_cells[m_curRow][m_curCol];
            cell.ch = ch;
            cell.fg = m_fg;
            cell.bg = m_bg;
            cell.bold = m_bold;
            cell.dim = m_dim;
            cell.italic = m_italic;
            cell.underline = m_underline;
            cell.inverse = m_inverse;
        }
        if (m_curCol + 1 >= m_cols) {
            m_pendingWrap = true;
        } else {
            ++m_curCol;
        }
    }

    void clearLine(int mode) {
        if (m_curRow < 0 || m_curRow >= m_rows) return;
        int start = 0;
        int end = m_cols - 1;
        if (mode == 0) start = m_curCol;
        else if (mode == 1) end = m_curCol;
        for (int c = qMax(0, start); c <= qMin(m_cols - 1, end); ++c) {
            m_cells[m_curRow][c] = blankCell();
        }
    }

    void clearScreen(int mode) {
        if (mode == 2 || mode == 3) {
            for (int r = 0; r < m_rows; ++r) m_cells[r].fill(blankCell());
        } else if (mode == 0) {
            clearLine(0);
            for (int r = m_curRow + 1; r < m_rows; ++r) m_cells[r].fill(blankCell());
        } else if (mode == 1) {
            clearLine(1);
            for (int r = 0; r < m_curRow; ++r) m_cells[r].fill(blankCell());
        }
    }

    static QColor xtermColor(int idx) { return termXtermColor(idx); }

    void applySgr(const QVector<int>& codes) {
        if (codes.isEmpty()) {
            resetAttrs();
            return;
        }
        for (int i = 0; i < codes.size(); ++i) {
            int c = codes[i];
            if (c == 0) resetAttrs();
            else if (c == 1) m_bold = true;
            else if (c == 2) m_dim = true;
            else if (c == 3) m_italic = true;
            else if (c == 4) m_underline = true;
            else if (c == 7) m_inverse = true;
            else if (c == 22) { m_bold = false; m_dim = false; }
            else if (c == 23) m_italic = false;
            else if (c == 24) m_underline = false;
            else if (c == 27) m_inverse = false;
            else if (c >= 30 && c <= 37) m_fg = xtermColor(c - 30);
            else if (c == 39) m_fg = QColor();
            else if (c >= 40 && c <= 47) m_bg = xtermColor(c - 40);
            else if (c == 49) m_bg = QColor();
            else if (c >= 90 && c <= 97) m_fg = xtermColor(8 + (c - 90));
            else if (c >= 100 && c <= 107) m_bg = xtermColor(8 + (c - 100));
            else if ((c == 38 || c == 48) && i + 1 < codes.size()) {
                bool isFg = (c == 38);
                int mode = codes[++i];
                if (mode == 5 && i + 1 < codes.size()) {
                    QColor col = xtermColor(codes[++i]);
                    if (isFg) m_fg = col;
                    else m_bg = col;
                } else if (mode == 2 && i + 3 < codes.size()) {
                    int r = qBound(0, codes[++i], 255);
                    int g = qBound(0, codes[++i], 255);
                    int b = qBound(0, codes[++i], 255);
                    QColor col(r, g, b);
                    if (isFg) m_fg = col;
                    else m_bg = col;
                }
            }
        }
    }

    void handleOsc(const QString& osc) {
        int semi = osc.indexOf(';');
        if (semi > 0) {
            int code = osc.left(semi).toInt();
            QString arg = osc.mid(semi + 1);
            if ((code == 0 || code == 2) && onTitleChanged) {
                onTitleChanged(arg);
            } else if ((code == 10 || code == 11) && arg == "?" && onSendInput) {
                QColor c(code == 10 ? m_pal.fgHex : m_pal.bgHex);
                QString resp = QString("\x1b]%1;rgb:%2/%3/%4\x07")
                    .arg(code)
                    .arg(c.red() * 257, 4, 16, QChar('0'))
                    .arg(c.green() * 257, 4, 16, QChar('0'))
                    .arg(c.blue() * 257, 4, 16, QChar('0'));
                onSendInput(resp.toLatin1());
            }
        }
    }

    void handleCsi(const QString& rawParams, QChar finalCh) {
        if (rawParams.startsWith('>')) {
            if (finalCh == 'c' && onSendInput) onSendInput("\x1b[>0;276;0c");
            return;
        }
        if (rawParams.startsWith('=') || rawParams.startsWith('<')) {
            return;
        }
        bool isPrivate = rawParams.startsWith('?');
        QString paramStr = isPrivate ? rawParams.mid(1) : rawParams;
        // Strip intermediate bytes (e.g. space in DECSCUSR '\x1b[5 q')
        while (!paramStr.isEmpty() && !paramStr.back().isDigit() && paramStr.back() != ';') {
            if (finalCh == 'q' && paramStr.back() == ' ') return;
            paramStr.chop(1);
        }

        QVector<int> params;
        if (!paramStr.isEmpty()) {
            for (const QString& part : paramStr.split(';')) {
                params.push_back(part.isEmpty() ? 0 : part.toInt());
            }
        }
        auto p1 = [&](int defVal) {
            return (!params.isEmpty() && params[0] > 0) ? params[0] : defVal;
        };
        auto p0 = [&](int idx, int defVal) {
            return (idx < params.size()) ? params[idx] : defVal;
        };

        if (isPrivate) {
            bool enable = (finalCh == 'h');
            if (finalCh == 'h' || finalCh == 'l') {
                for (int code : params) {
                    if (code == 1) m_appCursorKeys = enable;
                    else if (code == 25) m_cursorVisible = enable;
                    else if (code == 2004) m_bracketedPaste = enable;
                    else if (code == 1049 || code == 47 || code == 1047) {
                        if (enable) {
                            clearScreen(2);
                            m_curRow = 0;
                            m_curCol = 0;
                            m_pendingWrap = false;
                        } else if (onExitAltScreen) {
                            onExitAltScreen();
                        }
                    }
                }
            }
            return;
        }

        switch (finalCh.unicode()) {
            case 'H':
            case 'f': {
                int r = (params.size() >= 1 && params[0] > 0) ? (params[0] - 1) : 0;
                int c = (params.size() >= 2 && params[1] > 0) ? (params[1] - 1) : 0;
                m_curRow = qBound(0, r, m_rows - 1);
                m_curCol = qBound(0, c, m_cols - 1);
                m_pendingWrap = false;
                break;
            }
            case 'A':
                m_curRow = qMax(0, m_curRow - p1(1));
                m_pendingWrap = false;
                break;
            case 'B':
            case 'e':
                m_curRow = qMin(m_rows - 1, m_curRow + p1(1));
                m_pendingWrap = false;
                break;
            case 'C':
            case 'a':
                m_curCol = qMin(m_cols - 1, m_curCol + p1(1));
                m_pendingWrap = false;
                break;
            case 'D':
                m_curCol = qMax(0, m_curCol - p1(1));
                m_pendingWrap = false;
                break;
            case 'E':
                m_curRow = qMin(m_rows - 1, m_curRow + p1(1));
                m_curCol = 0;
                m_pendingWrap = false;
                break;
            case 'F':
                m_curRow = qMax(0, m_curRow - p1(1));
                m_curCol = 0;
                m_pendingWrap = false;
                break;
            case 'G':
            case '`':
                m_curCol = qBound(0, p1(1) - 1, m_cols - 1);
                m_pendingWrap = false;
                break;
            case 'd':
                m_curRow = qBound(0, p1(1) - 1, m_rows - 1);
                m_pendingWrap = false;
                break;
            case 'J':
                clearScreen(p0(0, 0));
                break;
            case 'K':
                clearLine(p0(0, 0));
                break;
            case 'L':
                if (m_curRow >= m_scrollTop && m_curRow <= m_scrollBottom) {
                    scrollRegionDown(m_curRow, m_scrollBottom, p1(1));
                }
                break;
            case 'M':
                if (m_curRow >= m_scrollTop && m_curRow <= m_scrollBottom) {
                    scrollRegionUp(m_curRow, m_scrollBottom, p1(1));
                }
                break;
            case 'P': {
                int n = qBound(1, p1(1), m_cols - m_curCol);
                auto& line = m_cells[m_curRow];
                for (int c = m_curCol; c < m_cols - n; ++c) line[c] = line[c + n];
                for (int c = m_cols - n; c < m_cols; ++c) line[c] = blankCell();
                break;
            }
            case '@': {
                int n = qBound(1, p1(1), m_cols - m_curCol);
                auto& line = m_cells[m_curRow];
                for (int c = m_cols - 1; c >= m_curCol + n; --c) line[c] = line[c - n];
                for (int c = m_curCol; c < m_curCol + n; ++c) line[c] = blankCell();
                break;
            }
            case 'X': {
                int n = qBound(1, p1(1), m_cols - m_curCol);
                for (int c = m_curCol; c < m_curCol + n; ++c) m_cells[m_curRow][c] = blankCell();
                break;
            }
            case 'r': {
                int top = (params.size() >= 1 && params[0] > 0) ? (params[0] - 1) : 0;
                int bot = (params.size() >= 2 && params[1] > 0) ? (params[1] - 1) : (m_rows - 1);
                if (top < bot && bot < m_rows) {
                    m_scrollTop = top;
                    m_scrollBottom = bot;
                } else {
                    m_scrollTop = 0;
                    m_scrollBottom = m_rows - 1;
                }
                m_curRow = 0;
                m_curCol = 0;
                m_pendingWrap = false;
                break;
            }
            case 'S':
                scrollRegionUp(m_scrollTop, m_scrollBottom, p1(1));
                break;
            case 'T':
                scrollRegionDown(m_scrollTop, m_scrollBottom, p1(1));
                break;
            case 's':
                saveCursor();
                break;
            case 'u':
                restoreCursor();
                break;
            case 'm':
                applySgr(params);
                break;
            case 'n': {
                int q = p0(0, 0);
                if (q == 6 && onSendInput) {
                    onSendInput(QString("\x1b[%1;%2R").arg(m_curRow + 1).arg(m_curCol + 1).toLatin1());
                } else if (q == 5 && onSendInput) {
                    onSendInput("\x1b[0n");
                }
                break;
            }
            case 'c':
                if (onSendInput) onSendInput("\x1b[?1;2c");
                break;
            default:
                break;
        }
    }
};

class TerminalConsole : public QPlainTextEdit {
public:
    std::function<void(const QString&)> onPasteText;

    explicit TerminalConsole(QWidget* parent = nullptr) : QPlainTextEdit(parent) {}

protected:
    bool event(QEvent* e) override {
        if (e->type() == QEvent::ShortcutOverride) {
            e->accept();
            return true;
        }
        return QPlainTextEdit::event(e);
    }

    void insertFromMimeData(const QMimeData* source) override {
        if (!source || !source->hasText()) return;
        if (onPasteText) {
            onPasteText(source->text());
            return;
        }
        QPlainTextEdit::insertFromMimeData(source);
    }
};

class TerminalWidget : public QWidget {
public:
    std::function<QVBoxLayout*(const QString&, int, int)> onOpenScriptWindow;
    std::function<void(const QString&)> onLaunchApp;

    TerminalWidget(OSWindow* win, const OSTheme& theme)
        : QWidget(win->contentWidget()), m_win(win), m_theme(theme), m_utf8(QStringDecoder::Utf8) {
        setAttribute(Qt::WA_TranslucentBackground);
        m_cwd = OSPath::activeHome(theme.sandboxMode);
        m_configPath = QDir(OSPath::sandboxRoot()).filePath("terminal_config.json");
        loadPrefs();

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(0);

        m_topBar = new QFrame(this);
        m_topBar->setFixedHeight(34);
        auto* tbLay = new QHBoxLayout(m_topBar);
        tbLay->setContentsMargins(10, 4, 10, 4);
        tbLay->setSpacing(6);

        m_cwdPill = new QLabel("[user@tos ~]", m_topBar);
        tbLay->addWidget(m_cwdPill);
        tbLay->addStretch();

        m_btnClear = new QPushButton("Clear", m_topBar);
        m_btnCopy  = new QPushButton("Copy", m_topBar);
        m_btnPaste = new QPushButton("Paste", m_topBar);
        m_btnPrefs = new QPushButton("Customize", m_topBar);
        for (auto* b : {m_btnClear, m_btnCopy, m_btnPaste, m_btnPrefs}) {
            b->setCursor(Qt::PointingHandCursor);
            tbLay->addWidget(b);
        }
        root->addWidget(m_topBar);

        auto* bodyRow = new QHBoxLayout();
        bodyRow->setContentsMargins(0, 0, 0, 0);
        bodyRow->setSpacing(0);

        m_stage = new QStackedWidget(this);
        m_stage->setStyleSheet("background: transparent;");

        m_console = new TerminalConsole(m_stage);
        m_console->onPasteText = [this](const QString& raw) {
            if (m_pty->isRunning()) {
                QString normalized = raw;
                normalized.replace("\r\n", "\r").replace('\n', '\r');
                m_pty->writeBytes(normalized.toUtf8());
                return;
            }
            pasteSanitized(raw);
        };
        m_console->setUndoRedoEnabled(false);
        m_console->setMaximumBlockCount(5000);
        m_console->viewport()->setAutoFillBackground(false);
        m_console->installEventFilter(this);
        m_stage->addWidget(m_console);

        m_gridView = new TerminalGridView(m_stage);
        m_gridView->onSendInput = [this](const QByteArray& bytes) {
            if (m_pty && m_pty->isRunning()) m_pty->writeBytes(bytes);
        };
        m_gridView->onGridResized = [this](int r, int c, int pxW, int pxH) {
            if (m_pty && m_pty->isRunning()) m_pty->resize(r, c, pxW, pxH);
        };
        m_gridView->onExitAltScreen = [this]() {
            leaveAltScreen();
        };
        m_gridView->onTitleChanged = [this](const QString& title) {
            if (!title.trimmed().isEmpty() && m_win) {
                m_win->setWindowTitleText(title.trimmed());
            }
        };
        m_gridView->onZoomDelta = [this](int delta) {
            adjustFontSize(delta);
        };
        m_stage->addWidget(m_gridView);

        bodyRow->addWidget(m_stage, 1);

        m_drawer = buildCustomizationDrawer();
        m_drawer->setMinimumWidth(0);
        m_drawer->setMaximumWidth(0);
        m_drawer->hide();
        bodyRow->addWidget(m_drawer);

        m_drawerAnim = new QPropertyAnimation(m_drawer, "maximumWidth", this);
        m_drawerAnim->setEasingCurve(QEasingCurve::OutExpo);
        connect(m_drawerAnim, &QPropertyAnimation::finished, this, [this]() {
            if (m_drawerOpen) {
                int w = targetDrawerWidth();
                m_drawer->setMinimumWidth(w);
                m_drawer->setMaximumWidth(w);
            } else {
                m_drawer->setMinimumWidth(0);
                m_drawer->setMaximumWidth(0);
                m_drawer->hide();
            }
            syncPtyWindowSize();
        });

        root->addLayout(bodyRow, 1);

        m_stopBtn = new QPushButton("Stop (Ctrl+C)", this);
        m_stopBtn->setCursor(Qt::PointingHandCursor);
        m_stopBtn->setStyleSheet(
            "QPushButton { background: #dc2626; color: #ffffff; border: none; "
            "border-radius: 5px; padding: 5px 11px; font-size: 11px; font-weight: bold; }"
            "QPushButton:hover { background: #b91c1c; }");
        m_stopBtn->adjustSize();
        m_stopBtn->hide();

        connect(m_btnClear, &QPushButton::clicked, this, [this]() {
            if (!m_pty->isRunning()) {
                m_console->clear();
                resetAnsiState();
                printPrompt();
            }
        });
        connect(m_btnCopy, &QPushButton::clicked, this, [this]() {
            if (m_console->textCursor().hasSelection()) m_console->copy();
        });
        connect(m_btnPaste, &QPushButton::clicked, this, [this]() {
            QString txt = QApplication::clipboard()->text();
            if (m_pty->isRunning()) {
                txt.replace("\r\n", "\r").replace('\n', '\r');
                m_pty->writeBytes(txt.toUtf8());
            } else {
                pasteSanitized(txt);
            }
        });
        connect(m_btnPrefs, &QPushButton::clicked, this, [this]() { toggleDrawer(); });

        m_pty = new TosPtyProcess(this);
        m_pty->onOutput = [this](const QByteArray& rawBytes) {
            handlePtyOutput(rawBytes);
        };
        m_pty->onFinished = [this](int) {
            if (m_altScreenActive) leaveAltScreen();
            if (!m_ansiPending.isEmpty()) {
                appendAnsiOutput("");
                m_ansiPending.clear();
            }
            m_stopBtn->hide();
            resetAnsiState();
            updateTitle();
            if (!m_console->toPlainText().endsWith('\n')) {
                appendStyled("\n", activeFgHex());
            }
            printPrompt();
        };

        connect(m_stopBtn, &QPushButton::clicked, this, [this]() {
            if (m_pty->isRunning()) {
                m_pty->stop(true);
                if (m_altScreenActive) leaveAltScreen();
                appendStyled("\n[Process terminated]\n", "#ef4444");
                m_stopBtn->hide();
                updateTitle();
                printPrompt();
            }
        });

        m_win->onBeforeClose = [this]() {
            if (m_pty && m_pty->isRunning()) m_pty->stop(true);
        };

        applyTheme(theme);
        updateTitle();
        printPrompt();
    }

    void applyTheme(const OSTheme& theme) {
        bool sandboxChanged = (m_theme.sandboxMode != theme.sandboxMode);
        m_theme = theme;

        if (sandboxChanged) {
            if (m_theme.sandboxMode && !OSPath::isInsideSandbox(m_cwd)) {
                m_cwd = OSPath::sandboxRoot();
            }
            updateTitle();
        }
        applyTerminalAppearance();
    }

protected:
    void resizeEvent(QResizeEvent* e) override {
        QWidget::resizeEvent(e);
        if (m_drawer && m_drawerOpen && m_drawerAnim && m_drawerAnim->state() != QAbstractAnimation::Running) {
            int w = targetDrawerWidth();
            m_drawer->setMinimumWidth(w);
            m_drawer->setMaximumWidth(w);
        }
        if (m_stopBtn) {
            int rightMargin = m_drawerOpen ? (m_drawer->width() + 18) : 18;
            m_stopBtn->move(qMax(12, width() - m_stopBtn->width() - rightMargin), 44);
            m_stopBtn->raise();
        }
        syncPtyWindowSize();
    }

    bool eventFilter(QObject* obj, QEvent* event) override {
        if (obj == m_console && event->type() == QEvent::KeyPress) {
            auto* key = static_cast<QKeyEvent*>(event);
            Qt::KeyboardModifiers mods = key->modifiers();
            bool ctrl = (mods & Qt::ControlModifier);
            bool shift = (mods & Qt::ShiftModifier);
            bool alt = (mods & Qt::AltModifier);
            int k = key->key();

            if (ctrl && !alt && (k == Qt::Key_Plus || k == Qt::Key_Equal)) {
                adjustFontSize(1);
                return true;
            }
            if (ctrl && !alt && k == Qt::Key_Minus) {
                adjustFontSize(-1);
                return true;
            }
            if (ctrl && !alt && k == Qt::Key_0) {
                adjustFontSize(0);
                return true;
            }

            if ((ctrl && shift && k == Qt::Key_C) || (ctrl && k == Qt::Key_Insert)) {
                if (m_console->textCursor().hasSelection()) m_console->copy();
                return true;
            }

            if ((ctrl && shift && k == Qt::Key_A)) {
                m_console->selectAll();
                return true;
            }

            if (m_pty->isRunning()) {
                if (ctrl && k == Qt::Key_C) {
                    if (m_console->textCursor().hasSelection() && !shift) {
                        m_console->copy();
                        QTextCursor c = m_console->textCursor();
                        c.clearSelection();
                        m_console->setTextCursor(c);
                        return true;
                    }
                    m_pty->sendInterrupt();
                    return true;
                }
                if ((ctrl && k == Qt::Key_V) || (shift && k == Qt::Key_Insert)) {
                    QString txt = QApplication::clipboard()->text();
                    txt.replace("\r\n", "\r").replace('\n', '\r');
                    m_pty->writeBytes(txt.toUtf8());
                    return true;
                }
                if (k == Qt::Key_Return || k == Qt::Key_Enter) {
                    m_pty->writeBytes("\r");
                    return true;
                }
                if (k == Qt::Key_Backspace) {
                    m_pty->writeBytes(ctrl ? "\x08" : "\x7f");
                    return true;
                }
                if (k == Qt::Key_Tab) {
                    m_pty->writeBytes("\t");
                    return true;
                }
                if (k == Qt::Key_Escape) {
                    m_pty->writeBytes("\x1b");
                    return true;
                }
                if (k == Qt::Key_Up)       { m_pty->writeBytes("\x1b[A"); return true; }
                if (k == Qt::Key_Down)     { m_pty->writeBytes("\x1b[B"); return true; }
                if (k == Qt::Key_Right)    { m_pty->writeBytes("\x1b[C"); return true; }
                if (k == Qt::Key_Left)     { m_pty->writeBytes("\x1b[D"); return true; }
                if (k == Qt::Key_Home)     { m_pty->writeBytes("\x1b[H"); return true; }
                if (k == Qt::Key_End)      { m_pty->writeBytes("\x1b[F"); return true; }
                if (k == Qt::Key_Delete)   { m_pty->writeBytes("\x1b[3~"); return true; }
                if (k == Qt::Key_PageUp)   { m_pty->writeBytes("\x1b[5~"); return true; }
                if (k == Qt::Key_PageDown) { m_pty->writeBytes("\x1b[6~"); return true; }

                if (ctrl && k >= Qt::Key_A && k <= Qt::Key_Z) {
                    char code = static_cast<char>(k - Qt::Key_A + 1);
                    m_pty->writeBytes(QByteArray(1, code));
                    return true;
                }
                if (ctrl && k == Qt::Key_Backslash) {
                    m_pty->writeBytes("\x1c");
                    return true;
                }
                QString txt = key->text();
                if (!txt.isEmpty()) {
                    QByteArray utf = txt.toUtf8();
                    if (alt && !utf.startsWith('\x1b')) utf.prepend('\x1b');
                    m_pty->writeBytes(utf);
                }
                return true;
            }

            QTextCursor cursor = m_console->textCursor();

            if (m_reverseSearchMode) {
                if (k == Qt::Key_Escape || (ctrl && k == Qt::Key_G)) {
                    exitReverseSearch(false);
                    return true;
                }
                if (k == Qt::Key_Return || k == Qt::Key_Enter) {
                    QString chosen = exitReverseSearch(true);
                    cursor = m_console->textCursor();
                    cursor.movePosition(QTextCursor::End);
                    m_console->setTextCursor(cursor);
                    appendStyled("\n", activeFgHex());
                    executeCommand(chosen);
                    return true;
                }
                if (ctrl && k == Qt::Key_R) {
                    stepReverseSearch();
                    return true;
                }
                if (k == Qt::Key_Backspace) {
                    if (!m_searchQuery.isEmpty()) {
                        m_searchQuery.chop(1);
                        m_searchMatchIdx = m_history.size();
                        stepReverseSearch();
                    }
                    return true;
                }
                if (k == Qt::Key_Left || k == Qt::Key_Right || k == Qt::Key_Up || k == Qt::Key_Down ||
                    k == Qt::Key_Home || k == Qt::Key_End || (ctrl && k == Qt::Key_E) || (ctrl && k == Qt::Key_A)) {
                    exitReverseSearch(true);
                    return true;
                }
                if (!key->text().isEmpty() && !ctrl && !alt) {
                    m_searchQuery += key->text();
                    m_searchMatchIdx = m_history.size();
                    stepReverseSearch();
                    return true;
                }
                return true;
            }

            if (ctrl && k == Qt::Key_C) {
                if (cursor.hasSelection()) {
                    m_console->copy();
                    cursor.clearSelection();
                    m_console->setTextCursor(cursor);
                    return true;
                }
                m_lastTabLine.clear();
                cursor.movePosition(QTextCursor::End);
                m_console->setTextCursor(cursor);
                appendStyled("^C\n", "#ef4444");
                printPrompt();
                return true;
            }

            if (ctrl && k == Qt::Key_L) {
                QString saved = currentInputText();
                m_console->clear();
                resetAnsiState();
                printPrompt();
                if (!saved.isEmpty()) replaceCurrentInput(saved);
                return true;
            }

            if (ctrl && k == Qt::Key_D) {
                QString cur = currentInputText();
                if (cur.isEmpty()) {
                    m_win->closeWindow();
                } else if (cursor.position() >= m_promptPos && cursor.position() < m_console->document()->characterCount() - 1) {
                    cursor.deleteChar();
                    m_console->setTextCursor(cursor);
                }
                return true;
            }

            if (ctrl && k == Qt::Key_R) {
                startReverseSearch();
                return true;
            }

            if (k == Qt::Key_Tab || k == Qt::Key_Backtab) {
                handleTabCompletion();
                return true;
            }
            m_lastTabLine.clear();

            if ((ctrl && k == Qt::Key_A) || k == Qt::Key_Home) {
                auto mode = shift ? QTextCursor::KeepAnchor : QTextCursor::MoveAnchor;
                cursor.setPosition(m_promptPos, mode);
                m_console->setTextCursor(cursor);
                return true;
            }

            if ((ctrl && k == Qt::Key_E) || k == Qt::Key_End) {
                auto mode = shift ? QTextCursor::KeepAnchor : QTextCursor::MoveAnchor;
                cursor.movePosition(QTextCursor::End, mode);
                m_console->setTextCursor(cursor);
                return true;
            }

            if ((ctrl && k == Qt::Key_B) || (k == Qt::Key_Left && !ctrl && !alt)) {
                if (shift) return false;
                if (cursor.hasSelection()) {
                    int target = qMax(m_promptPos, cursor.selectionStart());
                    cursor.setPosition(target);
                    m_console->setTextCursor(cursor);
                    return true;
                }
                if (cursor.position() <= m_promptPos) return true;
                cursor.movePosition(QTextCursor::Left);
                m_console->setTextCursor(cursor);
                return true;
            }

            if ((ctrl && k == Qt::Key_F) || (k == Qt::Key_Right && !ctrl && !alt)) {
                if (shift) return false;
                if (cursor.position() < m_promptPos) {
                    cursor.movePosition(QTextCursor::End);
                    m_console->setTextCursor(cursor);
                    return true;
                }
                return false;
            }

            if ((ctrl && k == Qt::Key_Left) || (alt && k == Qt::Key_B)) {
                if (cursor.position() <= m_promptPos) return true;
                auto mode = shift ? QTextCursor::KeepAnchor : QTextCursor::MoveAnchor;
                cursor.movePosition(QTextCursor::WordLeft, mode);
                if (cursor.position() < m_promptPos) {
                    cursor.setPosition(m_promptPos, mode);
                }
                m_console->setTextCursor(cursor);
                return true;
            }

            if ((ctrl && k == Qt::Key_Right) || (alt && k == Qt::Key_F)) {
                auto mode = shift ? QTextCursor::KeepAnchor : QTextCursor::MoveAnchor;
                if (cursor.position() < m_promptPos) {
                    cursor.setPosition(m_promptPos, mode);
                }
                cursor.movePosition(QTextCursor::WordRight, mode);
                m_console->setTextCursor(cursor);
                return true;
            }

            if (ctrl && k == Qt::Key_U) {
                int pos = qMax(m_promptPos, cursor.position());
                if (pos > m_promptPos) {
                    QTextCursor del(m_console->document());
                    del.setPosition(m_promptPos);
                    del.setPosition(pos, QTextCursor::KeepAnchor);
                    m_killBuffer = del.selectedText().replace(QChar::ParagraphSeparator, '\n');
                    del.removeSelectedText();
                    m_console->setTextCursor(del);
                }
                return true;
            }

            if (ctrl && k == Qt::Key_K) {
                int pos = qMax(m_promptPos, cursor.position());
                QTextCursor del(m_console->document());
                del.setPosition(pos);
                del.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
                QString killed = del.selectedText().replace(QChar::ParagraphSeparator, '\n');
                if (!killed.isEmpty()) {
                    m_killBuffer = killed;
                    del.removeSelectedText();
                    m_console->setTextCursor(del);
                }
                return true;
            }

            if ((ctrl && k == Qt::Key_W) || (ctrl && k == Qt::Key_Backspace) || (alt && k == Qt::Key_Backspace)) {
                int pos = qMax(m_promptPos, cursor.position());
                if (pos > m_promptPos) {
                    QString line = currentInputText();
                    int rel = qBound(0, pos - m_promptPos, line.size());
                    int start = rel;
                    while (start > 0 && line[start - 1].isSpace()) --start;
                    while (start > 0 && !line[start - 1].isSpace()) --start;
                    m_killBuffer = line.mid(start, rel - start);
                    QTextCursor del(m_console->document());
                    del.setPosition(m_promptPos + start);
                    del.setPosition(m_promptPos + rel, QTextCursor::KeepAnchor);
                    del.removeSelectedText();
                    m_console->setTextCursor(del);
                }
                return true;
            }

            if ((ctrl && k == Qt::Key_Delete) || (alt && k == Qt::Key_D)) {
                int pos = qMax(m_promptPos, cursor.position());
                QString line = currentInputText();
                int rel = qBound(0, pos - m_promptPos, line.size());
                int end = rel;
                while (end < line.size() && line[end].isSpace()) ++end;
                while (end < line.size() && !line[end].isSpace()) ++end;
                if (end > rel) {
                    m_killBuffer = line.mid(rel, end - rel);
                    QTextCursor del(m_console->document());
                    del.setPosition(m_promptPos + rel);
                    del.setPosition(m_promptPos + end, QTextCursor::KeepAnchor);
                    del.removeSelectedText();
                    m_console->setTextCursor(del);
                }
                return true;
            }

            if (ctrl && k == Qt::Key_Y) {
                if (!m_killBuffer.isEmpty()) {
                    pasteSanitized(m_killBuffer);
                }
                return true;
            }

            if (ctrl && k == Qt::Key_T) {
                QString line = currentInputText();
                int rel = qBound(0, cursor.position() - m_promptPos, line.size());
                if (line.size() >= 2 && rel >= 1) {
                    int idx = (rel == line.size()) ? (rel - 1) : rel;
                    QChar tmp = line[idx - 1];
                    line[idx - 1] = line[idx];
                    line[idx] = tmp;
                    replaceCurrentInput(line);
                    QTextCursor nc = m_console->textCursor();
                    nc.setPosition(m_promptPos + qMin(line.size(), idx + 1));
                    m_console->setTextCursor(nc);
                }
                return true;
            }

            if (k == Qt::Key_Return || k == Qt::Key_Enter) {
                QString cmd = currentInputText().trimmed();
                m_historyDraft.clear();
                cursor.movePosition(QTextCursor::End);
                m_console->setTextCursor(cursor);
                appendStyled("\n", activeFgHex());
                executeCommand(cmd);
                return true;
            }

            if (k == Qt::Key_Backspace) {
                if (cursor.hasSelection()) {
                    if (cursor.selectionStart() < m_promptPos) {
                        cursor.movePosition(QTextCursor::End);
                        m_console->setTextCursor(cursor);
                        return true;
                    }
                } else if (cursor.position() <= m_promptPos) {
                    return true;
                }
                return false;
            }

            if (k == Qt::Key_Delete) {
                if (cursor.position() < m_promptPos ||
                    (cursor.hasSelection() && cursor.selectionStart() < m_promptPos)) {
                    return true;
                }
                return false;
            }

            if (k == Qt::Key_Up || (ctrl && k == Qt::Key_P)) {
                if (!m_history.isEmpty() && m_histIdx > 0) {
                    if (m_histIdx == m_history.size()) {
                        m_historyDraft = currentInputText();
                    }
                    replaceCurrentInput(m_history[--m_histIdx]);
                }
                return true;
            }
            if (k == Qt::Key_Down || (ctrl && k == Qt::Key_N)) {
                if (m_histIdx + 1 < m_history.size()) {
                    replaceCurrentInput(m_history[++m_histIdx]);
                } else if (m_histIdx + 1 == m_history.size()) {
                    m_histIdx = m_history.size();
                    replaceCurrentInput(m_historyDraft);
                }
                return true;
            }

            if ((ctrl && k == Qt::Key_V) || (shift && k == Qt::Key_Insert)) {
                pasteSanitized(QApplication::clipboard()->text());
                return true;
            }

            if (!key->text().isEmpty() && !ctrl && !alt) {
                if (cursor.position() < m_promptPos ||
                    (cursor.hasSelection() && cursor.selectionStart() < m_promptPos)) {
                    cursor.movePosition(QTextCursor::End);
                    m_console->setTextCursor(cursor);
                }
                applyInputStyle();
            }
        }
        return QWidget::eventFilter(obj, event);
    }

private:
    OSWindow* m_win = nullptr;
    OSTheme m_theme;
    TerminalPrefs m_prefs;
    QString m_configPath;

    QFrame* m_topBar = nullptr;
    QLabel* m_cwdPill = nullptr;
    QPushButton* m_btnClear = nullptr;
    QPushButton* m_btnCopy = nullptr;
    QPushButton* m_btnPaste = nullptr;
    QPushButton* m_btnPrefs = nullptr;

    QStackedWidget* m_stage = nullptr;
    TerminalConsole* m_console = nullptr;
    TerminalGridView* m_gridView = nullptr;
    QPushButton* m_stopBtn = nullptr;
    TosPtyProcess* m_pty = nullptr;
    bool m_altScreenActive = false;

    QFrame* m_drawer = nullptr;
    QWidget* m_drawerContent = nullptr;
    QPropertyAnimation* m_drawerAnim = nullptr;
    bool m_drawerOpen = false;
    QComboBox* m_presetCombo = nullptr;
    QComboBox* m_fontCombo = nullptr;
    QComboBox* m_cursorCombo = nullptr;
    QComboBox* m_promptCombo = nullptr;
    QSlider* m_fontSlider = nullptr;
    QLabel* m_fontValLbl = nullptr;
    QSlider* m_opSlider = nullptr;
    QLabel* m_opValLbl = nullptr;
    ToggleSwitch* m_wrapSwitch = nullptr;
    QVector<QLabel*> m_drawerLabels;
    QPushButton* m_btnResetPrefs = nullptr;

    QString m_cwd;
    QString m_prevCwd;
    QHash<QString, QString> m_sessionEnv;
    QVector<QString> m_history;
    QString m_historyDraft;
    int m_histIdx = 0;
    int m_promptPos = 0;
    QString m_killBuffer;
    QString m_lastTabLine;

    bool m_reverseSearchMode = false;
    QString m_searchQuery;
    int m_searchMatchIdx = 0;
    QString m_searchSavedInput;

    QStringDecoder m_utf8;
    QString m_ansiPending;
    QColor m_ansiFg;
    QColor m_ansiBg;
    bool m_ansiBold = false;
    bool m_ansiDim = false;
    bool m_ansiItalic = false;
    bool m_ansiUnderline = false;

    static QString resolveShellBinary() {
        QString prefix = qEnvironmentVariable("PREFIX");
        if (!prefix.isEmpty()) {
            for (const QString& cand : {QDir(prefix).filePath("bin/bash"), QDir(prefix).filePath("bin/sh")}) {
                if (QFileInfo(cand).isExecutable()) return cand;
            }
        }
        if (QFileInfo("/bin/bash").isExecutable()) return "/bin/bash";
        if (QFileInfo("/bin/sh").isExecutable()) return "/bin/sh";
        if (QFileInfo("/system/bin/sh").isExecutable()) return "/system/bin/sh";
        return "sh";
    }

    static bool isFullScreenTuiCommand(const QString& cmd) {
        QString trimmed = cmd.trimmed();
        if (trimmed.isEmpty()) return false;
        QStringList parts = trimmed.split(' ', Qt::SkipEmptyParts);
        int idx = 0;
        while (idx < parts.size() && parts[idx].contains('=') && !parts[idx].startsWith('=')) {
            ++idx;
        }
        if (idx < parts.size() && parts[idx] == "sudo") ++idx;
        if (idx >= parts.size()) return false;

        QString prog = QFileInfo(parts[idx]).fileName().toLower();
        static const QSet<QString> kTuiApps = {
            "nano", "vim", "vi", "nvim", "view", "vimdiff", "emacs", "micro", "joe", "pico",
            "less", "more", "man", "info", "top", "htop", "btop", "atop", "iotop",
            "mc", "ranger", "nnn", "lf", "tmux", "screen", "nmtui", "alsamixer",
            "gdb", "cgdb", "cfdisk", "fdisk", "mutt", "neomutt", "lynx", "w3m", "links"
        };
        return kTuiApps.contains(prog);
    }

    QString translateCommandVirtualPaths(const QString& cmd) const {
        if (!m_theme.sandboxMode) return cmd;
        QString realHome = OSPath::activeHome(false);
        QString sbRoot = OSPath::sandboxRoot();
        QString targetRoot = (tos_container_userns_supported() != 0) ? realHome : sbRoot;

        static const QStringList kVirtualRoots = {
            "/etc", "/bin", "/tmp", "/Desktop", "/Documents",
            "/Downloads", "/Apps", "/BrowserData", "/config.json", "/terminal_config.json"
        };

        auto mapToken = [&](const QString& tok) -> QString {
            QString quote;
            QString inner = tok;
            if (inner.size() >= 2 && ((inner.startsWith('"') && inner.endsWith('"')) ||
                                      (inner.startsWith('\'') && inner.endsWith('\'')))) {
                quote = inner.left(1);
                inner = inner.mid(1, inner.size() - 2);
            }
            if (inner == "/tos_space" || inner == "/tos_space/") {
                return quote + targetRoot + quote;
            }
            if (inner.startsWith("/tos_space/")) {
                return quote + targetRoot + inner.mid(10) + quote;
            }
            if (inner == "/") {
                return quote + targetRoot + quote;
            }
            if (inner.startsWith("/") && !inner.startsWith(sbRoot) && !inner.startsWith(targetRoot)) {
                bool isVirtual = false;
                for (const QString& vr : kVirtualRoots) {
                    if (inner == vr || inner.startsWith(vr + "/")) {
                        isVirtual = true;
                        break;
                    }
                }
                if (!isVirtual && QFileInfo::exists(sbRoot + inner)) {
                    isVirtual = true;
                }
                if (isVirtual) {
                    return quote + targetRoot + inner + quote;
                }
            }
            return tok;
        };

        QString out;
        out.reserve(cmd.size() + 32);
        int i = 0;
        const int n = cmd.size();
        while (i < n) {
            if (cmd[i].isSpace()) {
                out.append(cmd[i++]);
                continue;
            }
            int start = i;
            QChar inQuote;
            while (i < n) {
                QChar c = cmd[i];
                if (inQuote.isNull()) {
                    if (c.isSpace()) break;
                    if (c == '"' || c == '\'') inQuote = c;
                } else if (c == inQuote) {
                    inQuote = QChar();
                }
                ++i;
            }
            out.append(mapToken(cmd.mid(start, i - start)));
        }
        return out;
    }

    void enterAltScreen() {
        if (m_altScreenActive) return;
        m_altScreenActive = true;
        m_stage->setCurrentWidget(m_gridView);
        m_gridView->resetForSession();
        m_gridView->setFocus();
        syncPtyWindowSize();
        QTimer::singleShot(50, this, [this]() {
            if (m_altScreenActive) syncPtyWindowSize();
        });
    }

    void leaveAltScreen() {
        if (!m_altScreenActive) return;
        m_altScreenActive = false;
        m_stage->setCurrentWidget(m_console);
        m_console->setFocus();
    }

    void syncPtyWindowSize() {
        if (!m_pty || !m_pty->isRunning()) return;
        if (m_altScreenActive && m_gridView) {
            auto [r, c] = m_gridView->computeGridDimensions();
            m_pty->resize(r, c, m_gridView->width(), m_gridView->height());
        } else if (m_console) {
            QFontMetricsF fm(m_console->font());
            qreal cw = qMax<qreal>(6.0, fm.horizontalAdvance(QChar('M')));
            qreal ch = qMax<qreal>(12.0, fm.height());
            int c = qBound(24, static_cast<int>((m_console->viewport()->width() - 28) / cw), 400);
            int r = qBound(6, static_cast<int>((m_console->viewport()->height() - 24) / ch), 200);
            m_pty->resize(r, c, m_console->viewport()->width(), m_console->viewport()->height());
        }
    }

    void handlePtyOutput(const QByteArray& rawBytes) {
        if (m_altScreenActive) {
            if (rawBytes.contains("\x1b[?1049l") || rawBytes.contains("\x1b[?47l") || rawBytes.contains("\x1b[?1047l")) {
                int idx = rawBytes.indexOf("\x1b[?1049l");
                int seqLen = 8;
                if (idx < 0) { idx = rawBytes.indexOf("\x1b[?1047l"); seqLen = 8; }
                if (idx < 0) { idx = rawBytes.indexOf("\x1b[?47l"); seqLen = 6; }
                if (idx > 0) m_gridView->feedBytes(rawBytes.left(idx));
                leaveAltScreen();
                QByteArray rest = rawBytes.mid(idx + seqLen);
                if (!rest.isEmpty()) {
                    QString decoded = m_utf8.decode(rest);
                    appendAnsiOutput(sanitizeShellOutput(decoded));
                }
                return;
            }
            m_gridView->feedBytes(rawBytes);
            return;
        }

        int altIdx = -1;
        int altLen = 0;
        for (const char* seq : {"\x1b[?1049h", "\x1b[?1047h", "\x1b[?47h"}) {
            int p = rawBytes.indexOf(seq);
            if (p >= 0 && (altIdx < 0 || p < altIdx)) {
                altIdx = p;
                altLen = static_cast<int>(std::strlen(seq));
            }
        }
        if (altIdx >= 0) {
            if (altIdx > 0) {
                QString before = m_utf8.decode(rawBytes.left(altIdx));
                appendAnsiOutput(sanitizeShellOutput(before));
            }
            enterAltScreen();
            QByteArray after = rawBytes.mid(altIdx + altLen);
            if (!after.isEmpty()) m_gridView->feedBytes(after);
            return;
        }

        QString decoded = m_utf8.decode(rawBytes);
        appendAnsiOutput(sanitizeShellOutput(decoded));
    }

    void adjustFontSize(int delta) {
        int next = (delta == 0) ? 13 : qBound(10, m_prefs.fontSize + delta, 22);
        if (next == m_prefs.fontSize) return;
        m_prefs.fontSize = next;
        if (m_fontSlider) {
            m_fontSlider->blockSignals(true);
            m_fontSlider->setValue(next);
            m_fontSlider->blockSignals(false);
        }
        if (m_fontValLbl) m_fontValLbl->setText(QString::number(next) + "px");
        savePrefs();
        applyTerminalAppearance();
        syncPtyWindowSize();
    }

    QString currentInputText() const {
        QTextCursor cmdCursor(m_console->document());
        cmdCursor.setPosition(qMin(m_promptPos, m_console->document()->characterCount() - 1));
        cmdCursor.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
        return cmdCursor.selectedText().replace(QChar::ParagraphSeparator, '\n');
    }

    void startReverseSearch() {
        m_reverseSearchMode = true;
        m_searchQuery.clear();
        m_searchMatchIdx = m_history.size();
        m_searchSavedInput = currentInputText();
        renderReverseSearch("");
    }

    void stepReverseSearch() {
        if (m_history.isEmpty()) {
            renderReverseSearch("");
            return;
        }
        if (m_searchQuery.isEmpty()) {
            renderReverseSearch(m_searchSavedInput);
            return;
        }
        for (int i = m_searchMatchIdx - 1; i >= 0; --i) {
            if (m_history[i].contains(m_searchQuery, Qt::CaseInsensitive)) {
                m_searchMatchIdx = i;
                renderReverseSearch(m_history[i]);
                return;
            }
        }
        renderReverseSearch(QString());
    }

    void renderReverseSearch(const QString& match) {
        QString preview = match.isNull()
            ? QString("(failing reverse-i-search)`%1': ").arg(m_searchQuery)
            : QString("(reverse-i-search)`%1': %2").arg(m_searchQuery, match);
        replaceCurrentInput(preview);
    }

    QString exitReverseSearch(bool acceptMatch) {
        m_reverseSearchMode = false;
        QString result = m_searchSavedInput;
        if (acceptMatch && m_searchMatchIdx >= 0 && m_searchMatchIdx < m_history.size()) {
            result = m_history[m_searchMatchIdx];
        }
        replaceCurrentInput(result);
        return result;
    }

    void handleTabCompletion() {
        QString line = currentInputText();
        QTextCursor cursor = m_console->textCursor();
        int relCursor = qBound(0, cursor.position() - m_promptPos, line.size());
        QString prefixLine = line.left(relCursor);

        int tokStart = prefixLine.length();
        while (tokStart > 0 && !prefixLine[tokStart - 1].isSpace()) {
            --tokStart;
        }
        QString token = prefixLine.mid(tokStart);
        bool isFirstWord = prefixLine.left(tokStart).trimmed().isEmpty();

        QStringList matches;
        QString replacePrefix;

        if (isFirstWord && !token.contains('/') && !token.startsWith('~') && !token.startsWith('.')) {
            static const QStringList kBuiltins = {
                "cd", "clear", "cls", "exit", "help", "hostname", "neofetch",
                "pwd", "run", "sethost", "setname", "setuser", "tlang", "whoami"
            };
            for (const QString& b : kBuiltins) {
                if (b.startsWith(token)) matches.push_back(b);
            }
            for (const QString& dirPath : qEnvironmentVariable("PATH").split(':', Qt::SkipEmptyParts)) {
                QDir d(dirPath);
                if (!d.exists()) continue;
                for (const QFileInfo& fi : d.entryInfoList(QStringList{token + "*"}, QDir::Files | QDir::Executable)) {
                    if (!matches.contains(fi.fileName())) matches.push_back(fi.fileName());
                }
            }
            matches.sort(Qt::CaseInsensitive);
        } else {
            QString unquoted = token;
            if (unquoted.startsWith('"') || unquoted.startsWith('\'')) unquoted.remove(0, 1);

            QString dirPart;
            QString basePart = unquoted;
            int lastSlash = unquoted.lastIndexOf('/');
            if (lastSlash >= 0) {
                dirPart = unquoted.left(lastSlash + 1);
                basePart = unquoted.mid(lastSlash + 1);
            }
            replacePrefix = dirPart;

            QString resolvedDir = dirPart.isEmpty()
                ? m_cwd
                : OSPath::fromVirtual(OSPath::fromTosSpacePath(dirPart), m_theme.sandboxMode);
            if (!QDir::isAbsolutePath(resolvedDir)) {
                resolvedDir = QDir::cleanPath(QDir(m_cwd).filePath(resolvedDir));
            }

            if (!m_theme.sandboxMode || OSPath::isInsideSandbox(resolvedDir)) {
                QDir dir(resolvedDir);
                if (dir.exists()) {
                    QDir::Filters flt = QDir::AllEntries | QDir::NoDotAndDotDot;
                    if (basePart.startsWith('.')) flt |= QDir::Hidden;
                    for (const QFileInfo& fi : dir.entryInfoList(flt, QDir::DirsFirst | QDir::Name | QDir::IgnoreCase)) {
                        if (fi.fileName().startsWith(basePart)) {
                            QString cand = fi.fileName() + (fi.isDir() ? "/" : "");
                            matches.push_back(cand);
                        }
                    }
                }
            }
        }

        if (matches.isEmpty()) return;

        if (matches.size() == 1) {
            QString completed = replacePrefix + matches.first();
            if (!completed.endsWith('/')) completed += ' ';
            QString updated = line.left(tokStart) + completed + line.mid(relCursor);
            replaceCurrentInput(updated);
            QTextCursor nc = m_console->textCursor();
            nc.setPosition(m_promptPos + tokStart + completed.length());
            m_console->setTextCursor(nc);
            m_lastTabLine.clear();
            return;
        }

        QString common = matches.first();
        for (int i = 1; i < matches.size(); ++i) {
            int j = 0;
            int maxJ = qMin(common.length(), matches[i].length());
            while (j < maxJ && common[j] == matches[i][j]) ++j;
            common.truncate(j);
        }

        QString completed = replacePrefix + common;
        if (completed.length() > token.length()) {
            QString updated = line.left(tokStart) + completed + line.mid(relCursor);
            replaceCurrentInput(updated);
            QTextCursor nc = m_console->textCursor();
            nc.setPosition(m_promptPos + tokStart + completed.length());
            m_console->setTextCursor(nc);
            m_lastTabLine = updated;
            return;
        }

        if (m_lastTabLine == line) {
            cursor.movePosition(QTextCursor::End);
            m_console->setTextCursor(cursor);
            appendStyled("\n" + matches.join("  ") + "\n", currentPalette().userHex);
            printPrompt();
            replaceCurrentInput(line);
            QTextCursor nc = m_console->textCursor();
            nc.setPosition(m_promptPos + relCursor);
            m_console->setTextCursor(nc);
            m_lastTabLine.clear();
        } else {
            m_lastTabLine = line;
        }
    }

    TermPalette currentPalette() const {
        if (m_prefs.preset == "T OS Midnight") {
            return {"#101218", "#161922", "#e4e4e7", "#38bdf8", "#60a5fa", "rgba(255,255,255,22)", false};
        }
        if (m_prefs.preset == "Dracula") {
            return {"#282a36", "#21222c", "#f8f8f2", "#50fa7b", "#bd93f9", "rgba(255,255,255,24)", false};
        }
        if (m_prefs.preset == "Nord") {
            return {"#2e3440", "#272c36", "#eceff4", "#a3be8c", "#88c0d0", "rgba(255,255,255,24)", false};
        }
        if (m_prefs.preset == "Catppuccin") {
            return {"#1e1e2e", "#181825", "#cdd6f4", "#a6e3a1", "#89b4fa", "rgba(255,255,255,22)", false};
        }
        if (m_prefs.preset == "Solarized Dark") {
            return {"#002b36", "#073642", "#93a1a1", "#859900", "#268bd2", "rgba(255,255,255,22)", false};
        }
        if (m_prefs.preset == "Light Paper") {
            return {"#fafafa", "#efefef", "#18181b", "#059669", "#2563eb", "rgba(24,24,27,24)", true};
        }
        return {"#1e1e24", "#26262e", "#ebebf0", "#57e389", "#62a0ea", "rgba(255,255,255,24)", false};
    }

    QString activeFgHex() const { return currentPalette().fgHex; }
    QString activePromptAccentHex() const { return currentPalette().pathHex; }

    void loadPrefs() {
        QFile f(m_configPath);
        if (!f.open(QIODevice::ReadOnly)) return;
        QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        m_prefs.preset      = o.value("preset").toString("Fedora Dark");
        m_prefs.fontFamily  = o.value("fontFamily").toString("DejaVu Sans Mono");
        m_prefs.fontSize    = qBound(10, o.value("fontSize").toInt(13), 22);
        m_prefs.bgOpacity   = qBound(35, o.value("bgOpacity").toInt(88), 100);
        m_prefs.cursorStyle = o.value("cursorStyle").toString("I-Beam");
        m_prefs.promptStyle = o.value("promptStyle").toString("Fedora");
        m_prefs.wordWrap    = o.value("wordWrap").toBool(false);
    }

    void savePrefs() const {
        QFile f(m_configPath);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
        QJsonObject o;
        o["preset"]      = m_prefs.preset;
        o["fontFamily"]  = m_prefs.fontFamily;
        o["fontSize"]    = m_prefs.fontSize;
        o["bgOpacity"]   = m_prefs.bgOpacity;
        o["cursorStyle"] = m_prefs.cursorStyle;
        o["promptStyle"] = m_prefs.promptStyle;
        o["wordWrap"]    = m_prefs.wordWrap;
        f.write(QJsonDocument(o).toJson());
    }

    int targetDrawerWidth() const {
        int desired = m_theme.scaled(252);
        int maxAllowed = width() > 360 ? qMax(200, (width() * 45) / 100) : desired;
        return qBound(190, desired, maxAllowed);
    }

    QFrame* buildCustomizationDrawer() {
        auto* drawer = new QFrame(this);
        drawer->setObjectName("TermDrawer");
        drawer->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
        auto* outer = new QVBoxLayout(drawer);
        outer->setContentsMargins(0, 0, 0, 0);
        outer->setSpacing(0);

        auto* scroll = new QScrollArea(drawer);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->viewport()->setAutoFillBackground(false);

        m_drawerContent = new QWidget(scroll);
        auto* content = m_drawerContent;
        content->setStyleSheet("background: transparent;");
        content->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        auto* lay = new QVBoxLayout(content);
        lay->setContentsMargins(14, 12, 14, 14);
        lay->setSpacing(9);

        auto addLbl = [&](const QString& text, bool section = false) {
            auto* l = new QLabel(text, content);
            l->setProperty("isSection", section);
            l->setWordWrap(false);
            m_drawerLabels.push_back(l);
            lay->addWidget(l);
            return l;
        };

        addLbl("TERMINAL APPEARANCE", true);

        addLbl("Color Theme");
        m_presetCombo = new QComboBox(content);
        m_presetCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        m_presetCombo->setMinimumHeight(28);
        m_presetCombo->addItems({"Fedora Dark", "T OS Midnight", "Dracula", "Nord", "Catppuccin", "Solarized Dark", "Light Paper"});
        m_presetCombo->setCurrentText(m_prefs.preset);
        connect(m_presetCombo, &QComboBox::currentTextChanged, this, [this](const QString& val) {
            m_prefs.preset = val;
            savePrefs();
            applyTerminalAppearance();
        });
        lay->addWidget(m_presetCombo);

        addLbl("Font Family");
        m_fontCombo = new QComboBox(content);
        m_fontCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        m_fontCombo->setMinimumHeight(28);
        m_fontCombo->addItems({"DejaVu Sans Mono", "Monospace", "JetBrains Mono", "Fira Code", "Ubuntu Mono"});
        m_fontCombo->setCurrentText(m_prefs.fontFamily);
        connect(m_fontCombo, &QComboBox::currentTextChanged, this, [this](const QString& val) {
            m_prefs.fontFamily = val;
            savePrefs();
            applyTerminalAppearance();
        });
        lay->addWidget(m_fontCombo);

        auto* fsRow = new QHBoxLayout();
        fsRow->setContentsMargins(0, 2, 0, 0);
        auto* fsLbl = new QLabel("Font Size", content);
        m_drawerLabels.push_back(fsLbl);
        m_fontValLbl = new QLabel(QString::number(m_prefs.fontSize) + "px", content);
        m_fontValLbl->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_drawerLabels.push_back(m_fontValLbl);
        fsRow->addWidget(fsLbl, 1);
        fsRow->addWidget(m_fontValLbl);
        lay->addLayout(fsRow);

        m_fontSlider = new QSlider(Qt::Horizontal, content);
        m_fontSlider->setFixedHeight(20);
        m_fontSlider->setRange(10, 22);
        m_fontSlider->setValue(m_prefs.fontSize);
        connect(m_fontSlider, &QSlider::valueChanged, this, [this](int v) {
            m_prefs.fontSize = v;
            m_fontValLbl->setText(QString::number(v) + "px");
            savePrefs();
            applyTerminalAppearance();
            syncPtyWindowSize();
        });
        lay->addWidget(m_fontSlider);

        auto* opRow = new QHBoxLayout();
        opRow->setContentsMargins(0, 2, 0, 0);
        auto* opLbl = new QLabel("Opacity", content);
        m_drawerLabels.push_back(opLbl);
        m_opValLbl = new QLabel(QString::number(m_prefs.bgOpacity) + "%", content);
        m_opValLbl->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_drawerLabels.push_back(m_opValLbl);
        opRow->addWidget(opLbl, 1);
        opRow->addWidget(m_opValLbl);
        lay->addLayout(opRow);

        m_opSlider = new QSlider(Qt::Horizontal, content);
        m_opSlider->setFixedHeight(20);
        m_opSlider->setRange(35, 100);
        m_opSlider->setValue(m_prefs.bgOpacity);
        connect(m_opSlider, &QSlider::valueChanged, this, [this](int v) {
            m_prefs.bgOpacity = v;
            m_opValLbl->setText(QString::number(v) + "%");
            savePrefs();
            applyTerminalAppearance();
        });
        lay->addWidget(m_opSlider);

        addLbl("BEHAVIOR", true);

        addLbl("Cursor Style");
        m_cursorCombo = new QComboBox(content);
        m_cursorCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        m_cursorCombo->setMinimumHeight(28);
        m_cursorCombo->addItems({"I-Beam", "Block", "Thin"});
        m_cursorCombo->setCurrentText(m_prefs.cursorStyle);
        connect(m_cursorCombo, &QComboBox::currentTextChanged, this, [this](const QString& val) {
            m_prefs.cursorStyle = val;
            savePrefs();
            applyTerminalAppearance();
        });
        lay->addWidget(m_cursorCombo);

        addLbl("Prompt Style");
        m_promptCombo = new QComboBox(content);
        m_promptCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        m_promptCombo->setMinimumHeight(28);
        m_promptCombo->addItems({"Fedora", "Minimal", "Modern"});
        m_promptCombo->setCurrentText(m_prefs.promptStyle);
        connect(m_promptCombo, &QComboBox::currentTextChanged, this, [this](const QString& val) {
            m_prefs.promptStyle = val;
            savePrefs();
            updateTitle();
        });
        lay->addWidget(m_promptCombo);

        auto* wrapRow = new QHBoxLayout();
        wrapRow->setContentsMargins(0, 4, 0, 2);
        auto* wrapLbl = new QLabel("Line Wrap", content);
        m_drawerLabels.push_back(wrapLbl);
        m_wrapSwitch = new ToggleSwitch(m_prefs.wordWrap, content);
        m_wrapSwitch->onToggled = [this](bool on) {
            m_prefs.wordWrap = on;
            savePrefs();
            applyTerminalAppearance();
        };
        wrapRow->addWidget(wrapLbl, 1);
        wrapRow->addWidget(m_wrapSwitch);
        lay->addLayout(wrapRow);

        lay->addStretch();

        m_btnResetPrefs = new QPushButton("Reset Defaults", content);
        m_btnResetPrefs->setCursor(Qt::PointingHandCursor);
        m_btnResetPrefs->setMinimumHeight(30);
        connect(m_btnResetPrefs, &QPushButton::clicked, this, [this]() {
            m_prefs = TerminalPrefs{};
            for (QObject* obj : std::initializer_list<QObject*>{m_presetCombo, m_fontCombo, m_fontSlider, m_opSlider, m_cursorCombo, m_promptCombo}) {
                if (obj) obj->blockSignals(true);
            }
            m_presetCombo->setCurrentText(m_prefs.preset);
            m_fontCombo->setCurrentText(m_prefs.fontFamily);
            m_fontSlider->setValue(m_prefs.fontSize);
            m_fontValLbl->setText(QString::number(m_prefs.fontSize) + "px");
            m_opSlider->setValue(m_prefs.bgOpacity);
            m_opValLbl->setText(QString::number(m_prefs.bgOpacity) + "%");
            m_cursorCombo->setCurrentText(m_prefs.cursorStyle);
            m_promptCombo->setCurrentText(m_prefs.promptStyle);
            for (QObject* obj : std::initializer_list<QObject*>{m_presetCombo, m_fontCombo, m_fontSlider, m_opSlider, m_cursorCombo, m_promptCombo}) {
                if (obj) obj->blockSignals(false);
            }
            m_wrapSwitch->setChecked(m_prefs.wordWrap, true);
            savePrefs();
            updateTitle();
            applyTerminalAppearance();
        });
        lay->addWidget(m_btnResetPrefs);

        scroll->setWidget(content);
        outer->addWidget(scroll);
        return drawer;
    }

    void toggleDrawer() {
        m_drawerOpen = !m_drawerOpen;
        int targetW = m_drawerOpen ? targetDrawerWidth() : 0;
        if (m_drawerOpen) {
            m_drawer->show();
        }
        int ms = m_theme.animMs(170);
        m_drawerAnim->stop();
        if (ms <= 0) {
            m_drawer->setMinimumWidth(targetW);
            m_drawer->setMaximumWidth(targetW);
            if (!m_drawerOpen) m_drawer->hide();
            applyTerminalAppearance();
            syncPtyWindowSize();
            return;
        }
        m_drawer->setMinimumWidth(0);
        m_drawerAnim->setDuration(ms);
        m_drawerAnim->setStartValue(m_drawer->width());
        m_drawerAnim->setEndValue(targetW);
        m_drawerAnim->start();
        applyTerminalAppearance();
    }

    void applyTerminalAppearance() {
        TermPalette pal = currentPalette();
        QColor bgCol(pal.bgHex);
        int alpha = (m_theme.glassEnabled && !m_theme.hibernateMode)
            ? qBound(85, qRound((m_prefs.bgOpacity / 100.0) * 255.0), 255)
            : 255;
        QString bgCss = QString("rgba(%1,%2,%3,%4)")
            .arg(bgCol.red()).arg(bgCol.green()).arg(bgCol.blue()).arg(alpha);

        QColor hdrCol(pal.headerHex);
        QString hdrCss = QString("rgba(%1,%2,%3,%4)")
            .arg(hdrCol.red()).arg(hdrCol.green()).arg(hdrCol.blue()).arg(qMin(255, alpha + 20));

        if (m_topBar) {
            m_topBar->setStyleSheet(QString("background-color: %1; border-bottom: 1px solid %2;")
                .arg(hdrCss, pal.borderHex));
        }
        if (m_cwdPill) {
            m_cwdPill->setStyleSheet(QString(
                "color: %1; background: %2; border: 1px solid %3; border-radius: 6px; "
                "padding: 2px 8px; font-family: '%4', monospace; font-size: 11px; font-weight: 600;")
                .arg(pal.pathHex, pal.isLight ? "rgba(0,0,0,10)" : "rgba(255,255,255,10)",
                     pal.borderHex, m_prefs.fontFamily));
        }

        QString topBtnCss = QString(
            "QPushButton { background: transparent; color: %1; border: 1px solid transparent; "
            "border-radius: 6px; padding: 3px 9px; font-size: 11px; font-weight: 500; }"
            "QPushButton:hover { background: %2; border-color: %3; color: %4; }")
            .arg(pal.isLight ? "#52525b" : "#a1a1aa",
                 pal.isLight ? "rgba(0,0,0,12)" : "rgba(255,255,255,14)",
                 pal.borderHex, pal.fgHex);
        for (auto* b : {m_btnClear, m_btnCopy, m_btnPaste}) {
            if (b) b->setStyleSheet(topBtnCss);
        }
        if (m_btnPrefs) {
            m_btnPrefs->setStyleSheet(m_drawerOpen
                ? QString("QPushButton { background: %1; color: %2; border: none; border-radius: 6px; padding: 3px 10px; font-size: 11px; font-weight: 600; }")
                    .arg(m_theme.effectiveAccent(), m_theme.accentButtonText())
                : topBtnCss);
        }

        int scaledPx = m_theme.scaledFont(m_prefs.fontSize);
        if (m_gridView) {
            m_gridView->setVisualStyle(pal, m_prefs.fontFamily, scaledPx, alpha,
                                       m_prefs.cursorStyle, QColor(m_theme.effectiveAccent()));
        }

        m_console->setLineWrapMode(m_prefs.wordWrap ? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap);
        int cw = (m_prefs.cursorStyle == "Block") ? 8 : (m_prefs.cursorStyle == "Thin" ? 1 : 2);
        m_console->setCursorWidth(cw);

        m_console->setStyleSheet(QString(
            "QPlainTextEdit { background-color: %1; color: %2; border: none; "
            "font-family: '%3', 'DejaVu Sans Mono', monospace; font-size: %4px; padding: 12px 14px; "
            "selection-background-color: %5; selection-color: %6; }"
            "QScrollBar:vertical { width: 6px; background: transparent; }"
            "QScrollBar::handle:vertical { background: %7; border-radius: 3px; min-height: 24px; }"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }"
            "QScrollBar:horizontal { height: 6px; background: transparent; }"
            "QScrollBar::handle:horizontal { background: %7; border-radius: 3px; min-width: 24px; }"
            "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0px; }")
            .arg(bgCss, pal.fgHex, m_prefs.fontFamily)
            .arg(scaledPx)
            .arg(m_theme.effectiveAccent(), m_theme.accentButtonText(), pal.borderHex));

        if (m_drawer) {
            if (m_drawerOpen && m_drawerAnim && m_drawerAnim->state() != QAbstractAnimation::Running) {
                int w = targetDrawerWidth();
                m_drawer->setMinimumWidth(w);
                m_drawer->setMaximumWidth(w);
            }
            m_drawer->setStyleSheet(QString(
                "QFrame#TermDrawer { background-color: %1; border-left: 1px solid %2; }"
                "QScrollArea { background: transparent; border: none; }"
                "QScrollArea > QWidget > QWidget { background: transparent; }"
                "QScrollBar:vertical { width: 5px; background: transparent; margin: 4px 1px; }"
                "QScrollBar::handle:vertical { background: %2; border-radius: 2px; min-height: 24px; }"
                "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }"
                "QComboBox { background: %3; color: %4; border: 1px solid %2; border-radius: 6px; padding: 4px 8px; font-size: 11px; }"
                "QComboBox::drop-down { border: none; width: 20px; }"
                "QComboBox QAbstractItemView { background: %3; color: %4; border: 1px solid %2; selection-background-color: %5; selection-color: %6; }"
                "QSlider::groove:horizontal { height: 5px; background: %2; border-radius: 2px; }"
                "QSlider::sub-page:horizontal { background: %5; border-radius: 2px; }"
                "QSlider::handle:horizontal { width: 13px; height: 13px; margin: -4px 0; border-radius: 6px; background: %5; }")
                .arg(hdrCss, pal.borderHex, pal.bgHex, pal.fgHex, m_theme.effectiveAccent(), m_theme.accentButtonText()));

            for (auto* l : m_drawerLabels) {
                bool isSec = l->property("isSection").toBool();
                l->setStyleSheet(isSec
                    ? QString("color: %1; font-size: 10px; font-weight: 700; letter-spacing: 0.6px; padding-top: 4px; background: transparent;").arg(m_theme.effectiveAccent())
                    : QString("color: %1; font-size: 11px; font-weight: 500; background: transparent;").arg(pal.fgHex));
            }
            if (m_wrapSwitch) m_wrapSwitch->setStyleColors(m_theme.effectiveAccent(), !pal.isLight);
            if (m_btnResetPrefs) {
                m_btnResetPrefs->setStyleSheet(QString(
                    "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 6px; padding: 6px 10px; font-size: 11px; font-weight: 600; }"
                    "QPushButton:hover { border-color: %4; }")
                    .arg(pal.bgHex, pal.fgHex, pal.borderHex, m_theme.effectiveAccent()));
            }
        }
        applyInputStyle();
    }

    QString sanitizeShellOutput(QString out) const {
        if (!m_theme.sandboxMode) return out;
        QString sb = OSPath::sandboxRoot();
        QString rh = OSPath::realHome();
        QString sh = resolveShellBinary();
        out.replace(sh + ":", "sh:");
        out.replace("/bin/sh:", "sh:");
        out.replace("/system/bin/sh:", "sh:");
        if (!sb.isEmpty()) {
            out.replace(sb + "/", "/");
            out.replace(sb, "/");
        }
        if (!rh.isEmpty() && rh != sb) {
            out.replace(rh + "/", "/");
            out.replace(rh, "/");
        }
        QString prefix = qEnvironmentVariable("PREFIX");
        if (!prefix.isEmpty()) {
            out.replace(prefix + "/bin/", "/usr/bin/");
            out.replace(prefix, "/usr");
        }
        return out;
    }

    QString shortPromptDir() const {
        if (m_theme.sandboxMode) {
            return OSPath::toTosSpacePath(m_cwd);
        }
        QString home = OSPath::realHome();
        QString clean = QDir::cleanPath(m_cwd);
        if (clean == home) return "~";
        if (clean.startsWith(home + "/")) return "~" + clean.mid(home.length());
        return clean;
    }

    QString osEtcDir() const {
        QString dir = QDir(OSPath::sandboxRoot()).filePath(".os_etc");
        QDir().mkpath(dir);
        return dir;
    }

    QString readIdentityFile(const QString& fileName) const {
        QFile f(QDir(osEtcDir()).filePath(fileName));
        if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
            return QString::fromUtf8(f.readAll()).trimmed();
        }
        return {};
    }

    bool writeIdentityFile(const QString& fileName, const QString& value) const {
        QFile f(QDir(osEtcDir()).filePath(fileName));
        if (!f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) return false;
        f.write((value.trimmed() + "\n").toUtf8());
        f.close();
        return true;
    }

    QString activeUserName() const {
        if (m_theme.sandboxMode) {
            QString custom = readIdentityFile("username");
            if (!custom.isEmpty()) return custom;
            QString tosU = qEnvironmentVariable("TOS_USER").trimmed();
            if (!tosU.isEmpty()) return tosU;
        }
        if (struct passwd* pw = getpwuid(getuid())) {
            QString realU = QString::fromUtf8(pw->pw_name).trimmed();
            if (!realU.isEmpty() && !realU.startsWith("u0_a")) return realU;
        }
        QString u = qEnvironmentVariable("USER", "user").trimmed();
        if (u.isEmpty() || u.startsWith("u0_a")) return "user";
        return u;
    }

    QString activeHostName() const {
        if (m_theme.sandboxMode) {
            QString custom = readIdentityFile("hostname");
            if (!custom.isEmpty()) return custom;
            QString tosH = qEnvironmentVariable("TOS_HOST").trimmed();
            if (!tosH.isEmpty()) return tosH;
        }
        char buf[256] = {0};
        if (gethostname(buf, sizeof(buf) - 1) == 0 && buf[0] != '\0') {
            return QString::fromUtf8(buf).trimmed();
        }
        return "tos";
    }

    void updateTitle() {
        QString dirStr = shortPromptDir();
        QString modeTag = m_theme.sandboxMode ? " [Sandbox]" : "";
        QString u = activeUserName();
        QString h = activeHostName();
        m_win->setWindowTitleText(QString("%1@%2: %3%4").arg(u, h, dirStr, modeTag));
        if (m_cwdPill) {
            m_cwdPill->setText(QString("[%1@%2 %3]").arg(u, h, dirStr));
        }
    }

    void applyInputStyle() {
        QTextCharFormat fmt;
        fmt.setForeground(QColor(activeFgHex()));
        fmt.setFontWeight(QFont::Normal);
        m_console->setCurrentCharFormat(fmt);
    }

    void resetAnsiState() {
        m_ansiFg = QColor();
        m_ansiBg = QColor();
        m_ansiBold = false;
        m_ansiDim = false;
        m_ansiItalic = false;
        m_ansiUnderline = false;
    }

    static QColor xterm256Color(int idx) { return termXtermColor(idx); }

    void applyAnsiSgr(const QString& paramsStr) {
        if (paramsStr.isEmpty()) {
            resetAnsiState();
            return;
        }
        QStringList parts = paramsStr.split(';');
        QVector<int> codes;
        codes.reserve(parts.size());
        for (const QString& p : parts) {
            codes.push_back(p.isEmpty() ? 0 : p.toInt());
        }

        for (int i = 0; i < codes.size(); ++i) {
            int c = codes[i];
            if (c == 0) {
                resetAnsiState();
            } else if (c == 1) {
                m_ansiBold = true;
            } else if (c == 2) {
                m_ansiDim = true;
            } else if (c == 3) {
                m_ansiItalic = true;
            } else if (c == 4) {
                m_ansiUnderline = true;
            } else if (c == 22) {
                m_ansiBold = false;
                m_ansiDim = false;
            } else if (c == 23) {
                m_ansiItalic = false;
            } else if (c == 24) {
                m_ansiUnderline = false;
            } else if (c >= 30 && c <= 37) {
                m_ansiFg = xterm256Color(c - 30);
            } else if (c == 39) {
                m_ansiFg = QColor();
            } else if (c >= 40 && c <= 47) {
                m_ansiBg = xterm256Color(c - 40);
            } else if (c == 49) {
                m_ansiBg = QColor();
            } else if (c >= 90 && c <= 97) {
                m_ansiFg = xterm256Color(8 + (c - 90));
            } else if (c >= 100 && c <= 107) {
                m_ansiBg = xterm256Color(8 + (c - 100));
            } else if ((c == 38 || c == 48) && i + 1 < codes.size()) {
                bool isFg = (c == 38);
                int mode = codes[++i];
                if (mode == 5 && i + 1 < codes.size()) {
                    QColor col = xterm256Color(codes[++i]);
                    if (isFg) m_ansiFg = col;
                    else m_ansiBg = col;
                } else if (mode == 2 && i + 3 < codes.size()) {
                    int r = qBound(0, codes[++i], 255);
                    int g = qBound(0, codes[++i], 255);
                    int b = qBound(0, codes[++i], 255);
                    QColor col(r, g, b);
                    if (isFg) m_ansiFg = col;
                    else m_ansiBg = col;
                }
            }
        }
    }

    QTextCharFormat currentAnsiFormat() const {
        QTextCharFormat fmt;
        QColor fg = m_ansiFg.isValid() ? m_ansiFg : QColor(activeFgHex());
        if (m_ansiDim) fg.setAlpha(175);
        fmt.setForeground(fg);
        if (m_ansiBg.isValid()) fmt.setBackground(m_ansiBg);
        fmt.setFontWeight(m_ansiBold ? QFont::Bold : QFont::Normal);
        fmt.setFontItalic(m_ansiItalic);
        fmt.setFontUnderline(m_ansiUnderline);
        return fmt;
    }

    void appendAnsiOutput(const QString& incoming) {
        QString data = m_ansiPending + incoming;
        m_ansiPending.clear();
        if (data.isEmpty()) return;

        data.replace("\r\n", "\n");

        QTextCursor cursor = m_console->textCursor();
        cursor.movePosition(QTextCursor::End);

        QString plainChunk;
        auto flushChunk = [&]() {
            if (plainChunk.isEmpty()) return;
            cursor.setCharFormat(currentAnsiFormat());
            cursor.insertText(plainChunk);
            plainChunk.clear();
        };

        const int len = data.size();
        for (int i = 0; i < len; ++i) {
            QChar ch = data[i];
            if (ch == QChar(0x1B)) {
                if (i + 1 >= len) {
                    m_ansiPending = data.mid(i);
                    break;
                }
                QChar next = data[i + 1];
                if (next == '[') {
                    int j = i + 2;
                    while (j < len && (data[j].unicode() < 0x40 || data[j].unicode() > 0x7E)) {
                        ++j;
                    }
                    if (j >= len) {
                        m_ansiPending = data.mid(i);
                        break;
                    }
                    flushChunk();
                    QChar finalCh = data[j];
                    QString params = data.mid(i + 2, j - (i + 2));
                    if (finalCh == 'm') {
                        applyAnsiSgr(params);
                    } else if (finalCh == 'J' && (params == "2" || params == "3")) {
                        m_console->clear();
                        cursor = m_console->textCursor();
                        cursor.movePosition(QTextCursor::End);
                    } else if (finalCh == 'K') {
                        cursor.movePosition(QTextCursor::EndOfLine, QTextCursor::KeepAnchor);
                        cursor.removeSelectedText();
                    }
                    i = j;
                } else if (next == ']') {
                    int j = i + 2;
                    while (j < len && data[j] != QChar(0x07)) {
                        if (data[j] == QChar(0x1B) && j + 1 < len && data[j + 1] == '\\') {
                            ++j;
                            break;
                        }
                        ++j;
                    }
                    if (j >= len) {
                        m_ansiPending = data.mid(i);
                        break;
                    }
                    flushChunk();
                    i = j;
                } else {
                    flushChunk();
                    ++i;
                }
            } else if (ch == '\r') {
                flushChunk();
                cursor.movePosition(QTextCursor::StartOfLine, QTextCursor::KeepAnchor);
                cursor.removeSelectedText();
            } else if (ch == '\b') {
                flushChunk();
                if (!cursor.atBlockStart()) {
                    cursor.deletePreviousChar();
                }
            } else if (ch == QChar(0x07)) {
                continue;
            } else {
                plainChunk.append(ch);
            }
        }
        flushChunk();

        m_console->setTextCursor(cursor);
        m_console->ensureCursorVisible();
    }

    void pasteSanitized(QString text) {
        if (text.isEmpty()) return;
        QTextCursor cursor = m_console->textCursor();
        if (cursor.position() < m_promptPos ||
            (cursor.hasSelection() && cursor.selectionStart() < m_promptPos)) {
            cursor.movePosition(QTextCursor::End);
            m_console->setTextCursor(cursor);
        }
        text.replace("\r\n", "\n").replace('\r', '\n');
        text.replace("\\\n", " ");
        text.replace('\n', ' ');
        applyInputStyle();
        m_console->insertPlainText(text);
        m_console->ensureCursorVisible();
    }

    void appendStyled(const QString& text, const QString& colorHex, bool bold = false) {
        QTextCursor cursor = m_console->textCursor();
        cursor.movePosition(QTextCursor::End);
        QTextCharFormat fmt;
        fmt.setForeground(QColor(colorHex));
        fmt.setFontWeight(bold ? QFont::Bold : QFont::Normal);
        cursor.setCharFormat(fmt);
        cursor.insertText(text);
        m_console->setTextCursor(cursor);
        m_console->ensureCursorVisible();
    }

    void printPrompt() {
        TermPalette pal = currentPalette();
        QString dirStr = shortPromptDir();
        QString user = activeUserName();
        QString host = activeHostName();

        if (m_prefs.promptStyle == "Minimal") {
            appendStyled(dirStr + " $ ", pal.pathHex, true);
        } else if (m_prefs.promptStyle == "Modern") {
            appendStyled(user + "@" + host + " ", pal.userHex, true);
            appendStyled(dirStr + " ", pal.pathHex, true);
            appendStyled("❯ ", pal.fgHex, true);
        } else {
            appendStyled("[", pal.fgHex, false);
            appendStyled(user + "@" + host, pal.userHex, true);
            appendStyled(" ", pal.fgHex, false);
            appendStyled(dirStr, pal.pathHex, true);
            appendStyled("]$ ", pal.fgHex, true);
        }

        QTextCursor cursor = m_console->textCursor();
        cursor.movePosition(QTextCursor::End);
        m_console->setTextCursor(cursor);
        m_promptPos = cursor.position();
        applyInputStyle();
        m_console->setFocus();
    }

    void replaceCurrentInput(const QString& text) {
        QTextCursor cursor(m_console->document());
        cursor.setPosition(m_promptPos);
        cursor.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
        QTextCharFormat fmt;
        fmt.setForeground(QColor(activeFgHex()));
        fmt.setFontWeight(QFont::Normal);
        cursor.setCharFormat(fmt);
        cursor.insertText(text);
        m_console->setTextCursor(cursor);
        m_console->ensureCursorVisible();
    }

    void executeCommand(const QString& cmd) {
        if (cmd.isEmpty()) {
            printPrompt();
            return;
        }

        if (m_history.isEmpty() || m_history.last() != cmd) {
            m_history.push_back(cmd);
        }
        m_histIdx = m_history.size();

        QString lower = cmd.toLower();
        if (lower == "clear" || lower == "cls") {
            m_console->clear();
            resetAnsiState();
            printPrompt();
            return;
        }
        if (lower == "exit") {
            m_win->closeWindow();
            return;
        }
        if (lower == "pwd") {
            appendStyled((m_theme.sandboxMode ? OSPath::toTosSpacePath(m_cwd) : m_cwd) + "\n", activeFgHex());
            printPrompt();
            return;
        }
        if (lower == "help") {
            appendStyled(
                "Built-in commands & shortcuts:\n"
                "  nano / vim / vi / less / htop / cat   Full PTY support (interactive & TUI)\n"
                "  neofetch               System info\n"
                "  setname <user>@<host>  Rename terminal & neofetch user@host\n"
                "  run <file>             Run a T OS Lang (.tos) script\n"
                "  cd / pwd / clear / exit\n"
                "Shortcuts: Tab (complete), Ctrl+R (search), Ctrl+A/E, Ctrl+U/K/W/Y,\n"
                "           Ctrl+Left/Right, Ctrl+L, Ctrl+D, Ctrl+C, Ctrl+Shift+C/V, Ctrl++/-\n\n",
                currentPalette().userHex);
            printPrompt();
            return;
        }
        if (m_theme.sandboxMode && lower == "whoami") {
            appendStyled(activeUserName() + "\n", activeFgHex());
            printPrompt();
            return;
        }
        if (m_theme.sandboxMode && lower == "hostname") {
            appendStyled(activeHostName() + "\n", activeFgHex());
            printPrompt();
            return;
        }
        if (lower.startsWith("setuser ")) {
            QString val = cmd.mid(8).trimmed().remove('"').remove('\'');
            if (val.isEmpty() || val.contains(' ') || val.contains('@') || val.contains('/')) {
                appendStyled("Usage: setuser <name> (no spaces, '@' or '/')\n", "#ef4444");
            } else {
                writeIdentityFile("username", val);
                qputenv("TOS_USER", val.toUtf8());
                updateTitle();
                appendStyled("Username updated to '" + val + "'\n", currentPalette().userHex);
            }
            printPrompt();
            return;
        }
        if (lower.startsWith("sethost ")) {
            QString val = cmd.mid(8).trimmed().remove('"').remove('\'');
            if (val.isEmpty() || val.contains(' ') || val.contains('@') || val.contains('/')) {
                appendStyled("Usage: sethost <name> (no spaces, '@' or '/')\n", "#ef4444");
            } else {
                writeIdentityFile("hostname", val);
                qputenv("TOS_HOST", val.toUtf8());
                updateTitle();
                appendStyled("Hostname updated to '" + val + "'\n", currentPalette().userHex);
            }
            printPrompt();
            return;
        }
        bool hasChainOps = cmd.contains("&&") || cmd.contains("||") || cmd.contains(';') || cmd.contains('|');
        if (!hasChainOps && lower.startsWith("export ")) {
            QString assign = cmd.mid(7).trimmed();
            int eq = assign.indexOf('=');
            if (eq > 0) {
                QString k = assign.left(eq).trimmed();
                QString v = assign.mid(eq + 1).trimmed();
                if ((v.startsWith('"') && v.endsWith('"')) || (v.startsWith('\'') && v.endsWith('\''))) {
                    v = v.mid(1, v.length() - 2);
                }
                m_sessionEnv.insert(k, v);
                printPrompt();
                return;
            }
        }
        if (!hasChainOps && lower.startsWith("unset ")) {
            QString k = cmd.mid(6).trimmed();
            if (!k.isEmpty() && !k.contains(' ')) {
                m_sessionEnv.remove(k);
                printPrompt();
                return;
            }
        }
        if (lower.startsWith("setname ")) {
            QString raw = cmd.mid(8).trimmed().remove('"').remove('\'');
            QStringList parts = raw.split('@');
            if (parts.size() != 2 || parts[0].trimmed().isEmpty() || parts[1].trimmed().isEmpty() ||
                raw.contains(' ') || raw.contains('/')) {
                appendStyled("Usage: setname <user>@<host>  (e.g. setname user@tos)\n", "#ef4444");
            } else {
                QString u = parts[0].trimmed();
                QString h = parts[1].trimmed();
                writeIdentityFile("username", u);
                writeIdentityFile("hostname", h);
                qputenv("TOS_USER", u.toUtf8());
                qputenv("TOS_HOST", h.toUtf8());
                updateTitle();
                appendStyled("Identity updated to " + u + "@" + h + "\n", currentPalette().userHex);
            }
            printPrompt();
            return;
        }
        if (lower.startsWith("run ") || lower.startsWith("tlang ")) {
            QString rawFile = cmd.section(' ', 1).trimmed();
            if ((rawFile.startsWith('"') && rawFile.endsWith('"')) ||
                (rawFile.startsWith('\'') && rawFile.endsWith('\''))) {
                rawFile = rawFile.mid(1, rawFile.length() - 2);
            }
            QString resolved = OSPath::fromVirtual(OSPath::fromTosSpacePath(rawFile), m_theme.sandboxMode);
            QString fullPath = QDir::isAbsolutePath(resolved)
                ? QDir::cleanPath(resolved)
                : QDir::cleanPath(QDir(m_cwd).filePath(resolved));

            if (m_theme.sandboxMode && !OSPath::isInsideSandbox(fullPath)) {
                appendStyled("Sandbox Mode: Cannot run scripts outside T OS root (/)\n", "#ef4444");
                printPrompt();
                return;
            }

            TLang::Hooks hooks;
            hooks.onPrint = [this](const QString& line) {
                appendStyled(line + "\n", activeFgHex());
            };
            hooks.onOpenWindow = onOpenScriptWindow;
            hooks.onLaunchApp = onLaunchApp;
            hooks.onSetVolume = [](int v) { tos_set_volume(v); };
            hooks.onSetBrightness = [](int v) { tos_set_brightness(v); };

            auto vm = std::make_shared<TLang>(hooks, OSPath::sandboxRoot());
            vm->runFile(fullPath);
            printPrompt();
            return;
        }
        if (!hasChainOps && (lower == "cd" || lower.startsWith("cd "))) {
            QString rawTarget = cmd.mid(2).trimmed();
            if ((rawTarget.startsWith('"') && rawTarget.endsWith('"')) ||
                (rawTarget.startsWith('\'') && rawTarget.endsWith('\''))) {
                rawTarget = rawTarget.mid(1, rawTarget.length() - 2);
            }

            QString target;
            if (rawTarget == "-") {
                if (m_prevCwd.isEmpty()) {
                    appendStyled("cd: OLDPWD not set\n", "#ef4444");
                    printPrompt();
                    return;
                }
                target = m_prevCwd;
            } else {
                target = m_theme.sandboxMode
                    ? OSPath::fromVirtual(OSPath::fromTosSpacePath(rawTarget), true)
                    : OSPath::fromVirtual(rawTarget, false);
            }

            if (target.isEmpty()) {
                m_prevCwd = m_cwd;
                m_cwd = OSPath::activeHome(m_theme.sandboxMode);
                updateTitle();
            } else {
                QDir dir(m_cwd);
                if (dir.cd(target)) {
                    QString nextPath = QDir::cleanPath(dir.absolutePath());
                    if (m_theme.sandboxMode && !OSPath::isInsideSandbox(nextPath)) {
                        appendStyled("Sandbox Mode: Access restricted to T OS root (/)\n", "#ef4444");
                    } else {
                        m_prevCwd = m_cwd;
                        m_cwd = nextPath;
                        updateTitle();
                        if (rawTarget == "-") {
                            appendStyled(m_cwd + "\n", activeFgHex());
                        }
                    }
                } else {
                    appendStyled("Directory not found: " + rawTarget + "\n", "#ef4444");
                }
            }
            printPrompt();
            return;
        }

        if (m_theme.sandboxMode && !OSPath::isInsideSandbox(m_cwd)) {
            m_cwd = OSPath::sandboxRoot();
            updateTitle();
        }

        QString realHome = OSPath::activeHome(false);
        QString sbRoot   = OSPath::sandboxRoot();
        QString runHome  = m_theme.sandboxMode ? sbRoot : realHome;
        QString nsCwd    = m_cwd;
        if (m_theme.sandboxMode && nsCwd.startsWith(sbRoot)) {
            nsCwd.replace(0, sbRoot.length(), realHome);
        }

        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        QString disp = env.value("DISPLAY").trimmed();
        if (disp.isEmpty()) disp = qEnvironmentVariable("DISPLAY", ":0");
        if (disp.isEmpty()) disp = ":0";
        env.insert("DISPLAY", disp);
        env.insert("QT_QPA_PLATFORM", "xcb");
        env.insert("GDK_BACKEND", "x11");
        env.insert("HOME", runHome);
        env.insert("PWD", m_cwd);
        env.insert("TERM", "xterm-256color");
        env.insert("COLORTERM", "truecolor");
        env.insert("TOS_TERMINAL", "1");
        env.insert("TOS_USER", activeUserName());
        env.insert("TOS_HOST", activeHostName());
        for (auto it = m_sessionEnv.constBegin(); it != m_sessionEnv.constEnd(); ++it) {
            env.insert(it.key(), it.value());
        }
        if (m_theme.sandboxMode) {
            QString sbTmp = QDir(sbRoot).filePath("tmp");
            QString sbBin = QDir(sbRoot).filePath("bin");
            QDir().mkpath(sbTmp);
            QDir().mkpath(sbBin);
            env.insert("TMPDIR", sbTmp);
            env.insert("TEMP", sbTmp);
            env.insert("TMP", sbTmp);
            QString curPath = env.value("PATH");
            if (!curPath.split(':', Qt::SkipEmptyParts).contains(sbBin)) {
                env.insert("PATH", sbBin + (curPath.isEmpty() ? "" : (":" + curPath)));
            }
        }

        resetAnsiState();
        m_ansiPending.clear();
        m_utf8.resetState();

        bool startTui = isFullScreenTuiCommand(cmd);
        auto [rows, cols] = m_gridView->computeGridDimensions();
        if (!startTui) {
            QFontMetricsF fm(m_console->font());
            qreal cw = qMax<qreal>(6.0, fm.horizontalAdvance(QChar('M')));
            qreal ch = qMax<qreal>(12.0, fm.height());
            cols = qBound(24, static_cast<int>((m_console->viewport()->width() - 28) / cw), 400);
            rows = qBound(6, static_cast<int>((m_console->viewport()->height() - 24) / ch), 200);
        }

        QString translatedCmd = translateCommandVirtualPaths(cmd);

        if (!m_pty->start(resolveShellBinary(), translatedCmd, m_cwd, env,
                          rows, cols, width(), height(),
                          m_theme.sandboxMode, sbRoot, realHome, nsCwd)) {
            appendStyled("Failed to allocate PTY for command.\n", "#ef4444");
            printPrompt();
            return;
        }

        if (startTui) {
            enterAltScreen();
        } else {
            int rightMargin = m_drawerOpen ? (m_drawer->width() + 18) : 18;
            m_stopBtn->move(qMax(12, width() - m_stopBtn->width() - rightMargin), 44);
            m_stopBtn->show();
            m_stopBtn->raise();
            m_console->setFocus();
        }
    }
};
