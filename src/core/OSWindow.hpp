#pragma once

#include "Theme.hpp"
#include <QEasingCurve>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMouseEvent>
#include <QMoveEvent>
#include <QPointer>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QResizeEvent>
#include <QVBoxLayout>
#include <functional>

struct AppSpec {
    QString id;
    QString name;
    QString icon;
    int width;
    int height;
    QString category = "Utilities";
    QString badgeColor = "";
};

class ResizeGrip : public QLabel {
public:
    std::function<void(QPoint)> onDragStart;
    std::function<void(QPoint)> onDragMove;

    explicit ResizeGrip(QWidget* parent = nullptr) : QLabel("", parent) {
        setCursor(Qt::SizeFDiagCursor);
        setStyleSheet("background: transparent;");
        setFixedSize(16, 16);
    }

    void setDarkMode(bool dark) {
        if (m_dark == dark) return;
        m_dark = dark;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QColor col = m_dark ? QColor(161, 161, 170, 130) : QColor(82, 82, 91, 135);
        p.setPen(QPen(col, 1.3, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(6, 13, 13, 6);
        p.drawLine(10, 13, 13, 10);
    }

    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() == Qt::LeftButton && onDragStart) {
            onDragStart(e->globalPosition().toPoint());
            e->accept();
        }
    }

    void mouseMoveEvent(QMouseEvent* e) override {
        if ((e->buttons() & Qt::LeftButton) && onDragMove) {
            onDragMove(e->globalPosition().toPoint());
            e->accept();
        }
    }

private:
    bool m_dark = true;
};

class TitleBar : public QFrame {
public:
    std::function<void(QPoint)> onDragStart;
    std::function<void(QPoint)> onDragMove;
    std::function<void(QPoint)> onDragEnd;
    std::function<void()> onDoubleClick;

    explicit TitleBar(QWidget* parent = nullptr) : QFrame(parent) {
        setFixedHeight(36);
    }

protected:
    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() == Qt::LeftButton && onDragStart) {
            m_dragging = true;
            onDragStart(e->globalPosition().toPoint());
            e->accept();
        }
    }

    void mouseMoveEvent(QMouseEvent* e) override {
        if (m_dragging && (e->buttons() & Qt::LeftButton) && onDragMove) {
            onDragMove(e->globalPosition().toPoint());
            e->accept();
        }
    }

    void mouseReleaseEvent(QMouseEvent* e) override {
        if (m_dragging && e->button() == Qt::LeftButton) {
            m_dragging = false;
            if (onDragEnd) onDragEnd(e->globalPosition().toPoint());
            e->accept();
        }
    }

    void mouseDoubleClickEvent(QMouseEvent* e) override {
        if (e->button() == Qt::LeftButton && onDoubleClick) {
            onDoubleClick();
            e->accept();
        }
    }

private:
    bool m_dragging = false;
};

class OSWindow : public GlassFrame {
public:
    AppSpec spec;
    bool isMaximized = false;
    bool isMinimized = false;

    std::function<void(OSWindow*)> onFocus;
    std::function<void(OSWindow*)> onMinimize;
    std::function<void(OSWindow*)> onClose;
    std::function<void()> onBeforeClose;
    std::function<void(const OSTheme&)> onThemeChanged;
    std::function<void(OSWindow*)> onGeometryChanged;
    std::function<void(OSWindow*, bool)> onVisibilityChanged;
    std::function<QRect()> workAreaProvider;

    bool isEmbeddedX11() const {
        return spec.id.startsWith("linux:") || spec.id.startsWith("termux:") || spec.id.startsWith("x11:");
    }

    OSWindow(const AppSpec& appSpec, const OSTheme& theme, QWidget* parent)
        : GlassFrame(parent), spec(appSpec), m_theme(theme) {
        if (!parent) {
            setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
        }
        setObjectName("OSWindow");
        setMouseTracking(true);
        setMinimumSize(280, 200);
        resize(m_theme.scaled(spec.width), m_theme.scaled(spec.height));
        m_prevGeometry = geometry();

        m_rootLayout = new QVBoxLayout(this);
        updateFrameMargins();
        m_rootLayout->setSpacing(0);

        m_titleBar = new TitleBar(this);
        auto* tbLay = new QHBoxLayout(m_titleBar);
        tbLay->setContentsMargins(10, 0, 6, 0);
        tbLay->setSpacing(6);

        auto badge = appBadgeStyle(spec.id);
        m_badgeText = spec.icon.isEmpty() ? badge.first : spec.icon;
        m_badgeColor = spec.badgeColor.isEmpty() ? badge.second : spec.badgeColor;
        m_badgeLabel = new QLabel(m_titleBar);
        m_badgeLabel->setAlignment(Qt::AlignCenter);
        m_badgeLabel->setStyleSheet("background: transparent; border: none;");
        tbLay->addWidget(m_badgeLabel);

        m_titleLabel = new QLabel(sanitizeSingleLine(spec.name, 80), m_titleBar);
        m_titleLabel->setTextFormat(Qt::PlainText);
        tbLay->addWidget(m_titleLabel, 1);

        auto makeBtn = [&](const QString& text, bool danger = false) {
            auto* b = new QPushButton(text, m_titleBar);
            b->setCursor(Qt::PointingHandCursor);
            b->setFocusPolicy(Qt::NoFocus);
            m_ctrlButtons.push_back({b, danger});
            return b;
        };

        auto* btnMin = makeBtn("—");
        m_btnMax = makeBtn("□");
        auto* btnClose = makeBtn("×", true);

        tbLay->addWidget(btnMin);
        tbLay->addWidget(m_btnMax);
        tbLay->addWidget(btnClose);
        m_rootLayout->addWidget(m_titleBar);

        m_content = new QWidget(this);
        m_content->setStyleSheet("background: transparent;");
        m_content->setMinimumSize(1, 1);
        m_rootLayout->addWidget(m_content, 1);

        m_grip = new ResizeGrip(this);
        m_grip->move(width() - m_grip->width() - 2, height() - m_grip->height() - 2);
        if (isEmbeddedX11()) m_grip->hide();

        m_titleBar->onDragStart = [this](QPoint gPos) {
            focusWindow();
            if (isMaximized) {
                double ratio = double(gPos.x() - mapToGlobal(QPoint(0, 0)).x()) / qMax(1, width());
                isMaximized = false;
                m_btnMax->setText("□");
                updateFrameMargins();
                int tw = qMax(320, m_prevGeometry.width());
                int th = qMax(220, m_prevGeometry.height());
                resize(tw, th);
                setActiveStyle(m_isActive);
                QPoint lp = parentWidget() ? parentWidget()->mapFromGlobal(gPos) : gPos;
                move(qMax(0, lp.x() - qRound(tw * ratio)), qMax(0, lp.y() - 16));
            }
            m_dragStartPos = gPos - pos();
        };
        m_titleBar->onDragMove = [this](QPoint gPos) {
            QPoint next = gPos - m_dragStartPos;
            QRect work = workArea();
            int minX = work.left() - width() + 80;
            int maxX = work.right() - 80;
            int maxY = qMax(work.top(), work.bottom() - (m_titleBar ? m_titleBar->height() : 36));
            next.setX(qBound(minX, next.x(), maxX));
            next.setY(qBound(work.top(), next.y(), maxY));
            if (next != pos()) {
                move(next);
                m_prevGeometry = geometry();
            }
        };
        m_titleBar->onDragEnd = [this](QPoint gPos) {
            if (!parentWidget() && !workAreaProvider) return;
            QPoint lp = parentWidget() ? parentWidget()->mapFromGlobal(gPos) : gPos;
            QRect work = workArea();
            if (lp.y() <= work.top() + 6) toggleMaximize();
            else if (lp.x() <= work.left() + 14) snapLeft();
            else if (lp.x() >= work.right() - 14) snapRight();
        };
        m_titleBar->onDoubleClick = [this]() { toggleMaximize(); };

        m_grip->onDragStart = [this](QPoint gPos) {
            focusWindow();
            m_resizeStartGlobal = gPos;
            m_resizeStartGeom = geometry();
        };
        m_grip->onDragMove = [this](QPoint gPos) {
            if (isMaximized) return;
            QPoint d = gPos - m_resizeStartGlobal;
            QRect work = workArea();
            int maxW = qMax(minimumWidth(), work.right() - m_resizeStartGeom.left() + 1);
            int maxH = qMax(minimumHeight(), work.bottom() - m_resizeStartGeom.top() + 1);
            resize(qBound(minimumWidth(), m_resizeStartGeom.width() + d.x(), maxW),
                   qBound(minimumHeight(), m_resizeStartGeom.height() + d.y(), maxH));
            m_prevGeometry = geometry();
        };

        connect(btnMin, &QPushButton::clicked, this, [this]() { minimize(); });
        connect(m_btnMax, &QPushButton::clicked, this, [this]() { toggleMaximize(); });
        connect(btnClose, &QPushButton::clicked, this, [this]() { closeWindow(); });

        setActiveStyle(true);
    }

    QWidget* contentWidget() const { return m_content; }

    void setWindowTitleText(const QString& text) {
        m_titleLabel->setText(sanitizeSingleLine(text, 80));
    }

    void setCustomIconPath(const QString& path) {
        if (m_customIconPath == path) return;
        m_customIconPath = path;
        m_styleValid = false;
        updateTitleBarIcon();
    }

    void applyTheme(const OSTheme& theme) {
        m_theme = theme;
        m_styleValid = false;
        setActiveStyle(m_isActive);
        if (onThemeChanged) onThemeChanged(theme);
    }

    void snapLeft() {
        if (!parentWidget() && !workAreaProvider) return;
        QRect work = workArea();
        if (!isMaximized) m_prevGeometry = geometry();
        isMaximized = false;
        m_btnMax->setText("□");
        updateFrameMargins();
        setActiveStyle(m_isActive);
        animateToGeometry(QRect(work.x(), work.y(), work.width() / 2, work.height()), 155);
    }

    void snapRight() {
        if (!parentWidget() && !workAreaProvider) return;
        QRect work = workArea();
        if (!isMaximized) m_prevGeometry = geometry();
        isMaximized = false;
        m_btnMax->setText("□");
        updateFrameMargins();
        setActiveStyle(m_isActive);
        int half = work.width() / 2;
        animateToGeometry(QRect(work.x() + half, work.y(), work.width() - half, work.height()), 155);
    }

    void animateOpen() {
        QRect target = geometry();
        m_prevGeometry = target;
        if (!parentWidget() || isEmbeddedX11()) return;
        int ms = m_theme.animMs(170);
        if (ms <= 0) return;

        // Avoid geometry-resizing Chromium on open so WebEngine doesn't thrash layout
        if (spec.id == "browser") {
            runPosAnim(QPoint(target.x(), target.y() + 16), target.topLeft(), ms, QEasingCurve::OutExpo);
            return;
        }
        int dx = qBound(6, target.width() / 42, 16);
        int dy = qBound(6, target.height() / 42, 14);
        QRect start = target.adjusted(dx, dy + 12, -dx, 12 - dy);
        runGeometryAnim(start, target, ms, QEasingCurve::OutExpo);
    }

    void focusWindow() {
        isMinimized = false;
        show();
        raise();
        if (!parentWidget()) activateWindow();
        if (onFocus) onFocus(this);
    }

    void setActiveStyle(bool active) {
        m_isActive = active;
        bool useGlass = m_theme.glassEnabled && !m_theme.hibernateMode;
        int rad = isMaximized ? 0 : qBound(0, m_theme.cornerRadius, 20);

        StyleState next{
            active, m_theme.darkMode, useGlass, rad,
            qRound(m_theme.desktopScale * 100.0),
            m_theme.effectiveAccent(), m_customIconPath
        };
        if (m_styleValid && next == m_styleState) return;
        m_styleState = next;
        m_styleValid = true;

        m_titleBar->setFixedHeight(m_theme.scaled(36));
        updateTitleBarIcon();
        if (m_grip) m_grip->setDarkMode(m_theme.darkMode);

        int bw = m_theme.scaled(30);
        int bh = m_theme.scaled(24);
        QString baseFg = active ? m_theme.textSecondary() : (m_theme.darkMode ? "#71717a" : "#9ca3af");
        for (const auto& pair : m_ctrlButtons) {
            pair.first->setFixedSize(bw, bh);
            QString hvBg = pair.second
                ? (m_theme.darkMode ? "#dc2626" : "#ef4444")
                : m_theme.hoverOverlay();
            QString hvFg = pair.second ? "#ffffff" : m_theme.textPrimary();
            pair.first->setStyleSheet(QString(
                "QPushButton { background: transparent; color: %1; border: none; border-radius: 6px; "
                "font-size: %2px; font-weight: 600; }"
                "QPushButton:hover { background: %3; color: %4; }")
                .arg(baseFg).arg(m_theme.scaledFont(13)).arg(hvBg, hvFg));
        }

        QColor border = active
            ? (m_theme.darkMode ? QColor(255, 255, 255, 44) : QColor(24, 24, 27, 48))
            : (m_theme.darkMode ? QColor(255, 255, 255, 18) : QColor(24, 24, 27, 22));
        QColor solidBg = m_theme.darkMode ? QColor("#14151a") : QColor("#ffffff");
        int innerRad = qMax(0, rad - 1);

        setGlassAppearance(useGlass, m_theme.darkMode, rad, solidBg, border, true);

        QString tbBg;
        if (m_theme.darkMode) {
            tbBg = useGlass
                ? (active ? "rgba(28, 30, 38, 152)" : "rgba(18, 20, 26, 108)")
                : (active ? "#1b1c23" : "#14151b");
        } else {
            tbBg = useGlass
                ? (active ? "rgba(255, 255, 255, 148)" : "rgba(244, 245, 248, 115)")
                : (active ? "#ffffff" : "#f1f2f6");
        }

        m_titleBar->setStyleSheet(QString(
            "background-color: %1; border-bottom: 1px solid %2; "
            "border-top-left-radius: %3px; border-top-right-radius: %3px;")
            .arg(tbBg, m_theme.borderHex()).arg(innerRad));
        m_titleLabel->setStyleSheet(QString("color: %1; font-weight: %2; font-size: %3px; background: transparent;")
            .arg(active ? m_theme.textPrimary() : m_theme.textSecondary())
            .arg(active ? 600 : 500)
            .arg(m_theme.scaledFont(12)));
    }

    void minimize() {
        if (isMinimized) return;
        if (!isMaximized) m_prevGeometry = geometry();
        isMinimized = true;
        if (onVisibilityChanged) onVisibilityChanged(this, false);
        if (onMinimize) onMinimize(this);

        int ms = (!parentWidget() || isEmbeddedX11()) ? 0 : m_theme.animMs(130);
        if (ms <= 0) { hide(); return; }
        QPoint p0 = pos();
        runPosAnim(p0, QPoint(p0.x(), p0.y() + 28), ms, QEasingCurve::InCubic, [this, p0]() {
            if (isMinimized) { hide(); move(p0); }
        });
    }

    void restore() {
        isMinimized = false;
        QRect target = m_prevGeometry;
        if (isMaximized) {
            target = workArea();
        } else if (target.width() < 200 || target.height() < 150) {
            target = QRect(160, 40, m_theme.scaled(spec.width), m_theme.scaled(spec.height));
            m_prevGeometry = target;
        }

        updateFrameMargins();
        setGeometry(target);
        show();
        raise();
        if (onVisibilityChanged) onVisibilityChanged(this, true);
        if (onFocus) onFocus(this);

        int ms = (!parentWidget() || isEmbeddedX11()) ? 0 : m_theme.animMs(160);
        if (ms > 0) runPosAnim(QPoint(target.x(), target.y() + 22), target.topLeft(), ms, QEasingCurve::OutExpo);
    }

    void toggleMaximize() {
        focusWindow();
        if (!parentWidget() && !workAreaProvider) return;
        QRect target;
        if (!isMaximized) {
            m_prevGeometry = geometry();
            target = workArea();
            isMaximized = true;
            m_btnMax->setText("❐");
        } else {
            target = m_prevGeometry;
            isMaximized = false;
            m_btnMax->setText("□");
        }
        updateFrameMargins();
        setActiveStyle(m_isActive);
        animateToGeometry(target, 155);
    }

    void closeWindow() {
        if (m_closing) return;
        m_closing = true;
        if (onBeforeClose) onBeforeClose();

        int ms = (!parentWidget() || isEmbeddedX11()) ? 0 : m_theme.animMs(105);
        if (ms <= 0) {
            hide();
            if (onClose) onClose(this);
            return;
        }
        QPoint p0 = pos();
        runPosAnim(p0, QPoint(p0.x(), p0.y() + 18), ms, QEasingCurve::InCubic, [this]() {
            hide();
            if (onClose) onClose(this);
        });
    }

protected:
    enum ResizeEdge {
        EdgeNone   = 0,
        EdgeLeft   = 1 << 0,
        EdgeRight  = 1 << 1,
        EdgeTop    = 1 << 2,
        EdgeBottom = 1 << 3
    };

    int hitTestResizeEdges(const QPoint& p) const {
        if (isMaximized) return EdgeNone;
        const int m = isEmbeddedX11() ? 7 : 6;
        const int cm = 14;
        int e = EdgeNone;
        if (p.x() <= m) e |= EdgeLeft;
        else if (p.x() >= width() - m) e |= EdgeRight;
        if (p.y() <= m) e |= EdgeTop;
        else if (p.y() >= height() - m) e |= EdgeBottom;

        if (e != EdgeNone) {
            if (p.x() <= cm && (e & (EdgeTop | EdgeBottom))) e |= EdgeLeft;
            if (p.x() >= width() - cm && (e & (EdgeTop | EdgeBottom))) e |= EdgeRight;
            if (p.y() <= cm && (e & (EdgeLeft | EdgeRight))) e |= EdgeTop;
            if (p.y() >= height() - cm && (e & (EdgeLeft | EdgeRight))) e |= EdgeBottom;
        }
        return e;
    }

    void updateResizeCursor(int e) {
        if (e == (EdgeLeft | EdgeTop) || e == (EdgeRight | EdgeBottom)) setCursor(Qt::SizeFDiagCursor);
        else if (e == (EdgeRight | EdgeTop) || e == (EdgeLeft | EdgeBottom)) setCursor(Qt::SizeBDiagCursor);
        else if (e & (EdgeLeft | EdgeRight)) setCursor(Qt::SizeHorCursor);
        else if (e & (EdgeTop | EdgeBottom)) setCursor(Qt::SizeVerCursor);
        else unsetCursor();
    }

    void mousePressEvent(QMouseEvent* e) override {
        focusWindow();
        if (e->button() == Qt::LeftButton && !isMaximized) {
            int edges = hitTestResizeEdges(e->position().toPoint());
            if (edges != EdgeNone) {
                m_resizeEdges = edges;
                m_resizeStartGlobal = e->globalPosition().toPoint();
                m_resizeStartGeom = geometry();
                e->accept();
                return;
            }
        }
        GlassFrame::mousePressEvent(e);
    }

    void mouseMoveEvent(QMouseEvent* e) override {
        if (m_resizeEdges != EdgeNone && (e->buttons() & Qt::LeftButton)) {
            QPoint d = e->globalPosition().toPoint() - m_resizeStartGlobal;
            QRect g = m_resizeStartGeom;
            QRect work = workArea();
            int mw = minimumWidth();
            int mh = minimumHeight();

            if (m_resizeEdges & EdgeRight) g.setRight(qBound(g.left() + mw - 1, g.right() + d.x(), work.right()));
            if (m_resizeEdges & EdgeBottom) g.setBottom(qBound(g.top() + mh - 1, g.bottom() + d.y(), work.bottom()));
            if (m_resizeEdges & EdgeLeft) g.setLeft(qBound(work.left(), g.left() + d.x(), g.right() - mw + 1));
            if (m_resizeEdges & EdgeTop) g.setTop(qBound(work.top(), g.top() + d.y(), g.bottom() - mh + 1));

            if (g != geometry()) {
                setGeometry(g);
                m_prevGeometry = g;
            }
            e->accept();
            return;
        }
        updateResizeCursor(hitTestResizeEdges(e->position().toPoint()));
        GlassFrame::mouseMoveEvent(e);
    }

    void mouseReleaseEvent(QMouseEvent* e) override {
        if (m_resizeEdges != EdgeNone && e->button() == Qt::LeftButton) {
            m_resizeEdges = EdgeNone;
            updateResizeCursor(hitTestResizeEdges(e->position().toPoint()));
            e->accept();
            return;
        }
        GlassFrame::mouseReleaseEvent(e);
    }

    void leaveEvent(QEvent* e) override {
        if (m_resizeEdges == EdgeNone) unsetCursor();
        GlassFrame::leaveEvent(e);
    }

    void moveEvent(QMoveEvent* e) override {
        GlassFrame::moveEvent(e);
        if (m_theme.glassEnabled && !m_theme.hibernateMode) {
            if (isEmbeddedX11() && m_titleBar) m_titleBar->update();
            else update();
        }
        if (onGeometryChanged) onGeometryChanged(this);
    }

    void resizeEvent(QResizeEvent* e) override {
        GlassFrame::resizeEvent(e);
        if (m_grip && !isEmbeddedX11()) {
            m_grip->move(width() - m_grip->width() - 2, height() - m_grip->height() - 2);
            m_grip->raise();
        }
        if (m_theme.glassEnabled && !m_theme.hibernateMode) update();
        if (onGeometryChanged) onGeometryChanged(this);
    }

private:
    struct StyleState {
        bool active = true;
        bool dark = true;
        bool glass = true;
        int radius = 12;
        int scalePct = 100;
        QString accent;
        QString iconPath;
        bool operator==(const StyleState& o) const {
            return active == o.active && dark == o.dark && glass == o.glass &&
                   radius == o.radius && scalePct == o.scalePct &&
                   accent == o.accent && iconPath == o.iconPath;
        }
    };

    OSTheme m_theme;
    bool m_isActive = true;
    bool m_styleValid = false;
    StyleState m_styleState;
    QVBoxLayout* m_rootLayout = nullptr;
    TitleBar* m_titleBar = nullptr;
    QLabel* m_badgeLabel = nullptr;
    QString m_badgeText = "APP";
    QString m_badgeColor = "#3b82f6";
    QString m_customIconPath;
    QLabel* m_titleLabel = nullptr;
    QPushButton* m_btnMax = nullptr;
    QVector<QPair<QPushButton*, bool>> m_ctrlButtons;
    QWidget* m_content = nullptr;
    ResizeGrip* m_grip = nullptr;
    QPointer<QAbstractAnimation> m_anim;

    QPoint m_dragStartPos;
    QPoint m_resizeStartGlobal;
    QRect m_resizeStartGeom;
    int m_resizeEdges = EdgeNone;
    QRect m_prevGeometry;
    bool m_closing = false;

    QRect workArea() const {
        if (workAreaProvider) return workAreaProvider();
        return parentWidget() ? parentWidget()->rect() : QRect(0, 0, 1920, 1080);
    }

    void updateTitleBarIcon() {
        if (!m_badgeLabel) return;
        int px = m_theme.scaled(20);
        m_badgeLabel->setFixedSize(px, px);
        QPixmap pm;
        if (!m_customIconPath.isEmpty()) {
            QPixmap loaded(m_customIconPath);
            if (loaded.isNull()) loaded = QIcon(m_customIconPath).pixmap(px, px);
            if (!loaded.isNull()) pm = loaded.scaled(px, px, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
        if (pm.isNull()) {
            pm = OSIcons::pixmap(spec.id, px, m_theme.darkMode, QColor(m_theme.effectiveAccent()), m_badgeText, m_badgeColor);
        }
        m_badgeLabel->setPixmap(pm);
    }

    void updateFrameMargins() {
        if (!m_rootLayout) return;
        if (isMaximized) m_rootLayout->setContentsMargins(0, 0, 0, 0);
        else if (isEmbeddedX11()) m_rootLayout->setContentsMargins(5, 1, 5, 5);
        else m_rootLayout->setContentsMargins(1, 1, 1, 1);
    }

    void stopCurrentAnim() {
        if (m_anim) {
            m_anim->stop();
            m_anim->deleteLater();
            m_anim = nullptr;
        }
    }

    void animateToGeometry(const QRect& target, int baseMs) {
        if (!parentWidget() || isEmbeddedX11() || spec.id == "browser") { setGeometry(target); return; }
        int ms = m_theme.animMs(baseMs);
        if (ms <= 0) { setGeometry(target); return; }
        runGeometryAnim(geometry(), target, ms, QEasingCurve::OutExpo);
    }

    void runGeometryAnim(const QRect& from, const QRect& to, int ms,
                         QEasingCurve::Type curve, std::function<void()> onDone = nullptr) {
        stopCurrentAnim();
        setGeometry(from);
        auto* anim = new QPropertyAnimation(this, "geometry", this);
        anim->setDuration(ms);
        anim->setStartValue(from);
        anim->setEndValue(to);
        anim->setEasingCurve(curve);
        connect(anim, &QPropertyAnimation::finished, this, [this, to, onDone]() {
            setGeometry(to);
            if (onDone) onDone();
        });
        m_anim = anim;
        anim->start(QAbstractAnimation::DeleteWhenStopped);
    }

    void runPosAnim(const QPoint& from, const QPoint& to, int ms,
                    QEasingCurve::Type curve, std::function<void()> onDone = nullptr) {
        stopCurrentAnim();
        move(from);
        auto* anim = new QPropertyAnimation(this, "pos", this);
        anim->setDuration(ms);
        anim->setStartValue(from);
        anim->setEndValue(to);
        anim->setEasingCurve(curve);
        connect(anim, &QPropertyAnimation::finished, this, [onDone]() {
            if (onDone) onDone();
        });
        m_anim = anim;
        anim->start(QAbstractAnimation::DeleteWhenStopped);
    }
};
