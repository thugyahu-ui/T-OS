#pragma once

#include "Theme.hpp"
#include <QEasingCurve>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QIcon>
#include <QParallelAnimationGroup>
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

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(QColor(161, 161, 170, 140), 1.3, Qt::SolidLine, Qt::RoundCap));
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
        setObjectName("OSWindow");
        setMouseTracking(true);
        setMinimumSize(280, 200);
        resize(m_theme.scaled(spec.width), m_theme.scaled(spec.height));
        m_prevGeometry = geometry();

        m_rootLayout = new QVBoxLayout(this);
        updateFrameMargins();
        m_rootLayout->setSpacing(0);

        m_titleBar = new TitleBar(this);
        auto* tbLayout = new QHBoxLayout(m_titleBar);
        tbLayout->setContentsMargins(10, 0, 5, 0);
        tbLayout->setSpacing(8);

        auto badge = appBadgeStyle(spec.id);
        m_badgeText = spec.icon.isEmpty() ? badge.first : spec.icon;
        m_badgeColor = spec.badgeColor.isEmpty() ? badge.second : spec.badgeColor;
        m_badgeLabel = new QLabel(m_titleBar);
        m_badgeLabel->setAlignment(Qt::AlignCenter);
        m_badgeLabel->setStyleSheet("background: transparent; border: none;");
        tbLayout->addWidget(m_badgeLabel);

        m_titleLabel = new QLabel(spec.name, m_titleBar);
        tbLayout->addWidget(m_titleLabel, 1);

        auto makeBtn = [&](const QString& text, bool danger = false) {
            auto* btn = new QPushButton(text, m_titleBar);
            btn->setCursor(Qt::PointingHandCursor);
            m_ctrlButtons.push_back({btn, danger});
            return btn;
        };

        auto* btnMin = makeBtn("—");
        m_btnMax = makeBtn("□");
        auto* btnClose = makeBtn("×", true);

        tbLayout->addWidget(btnMin);
        tbLayout->addWidget(m_btnMax);
        tbLayout->addWidget(btnClose);
        m_rootLayout->addWidget(m_titleBar);

        m_content = new QWidget(this);
        m_content->setAttribute(Qt::WA_TranslucentBackground);
        m_content->setStyleSheet("background: transparent;");
        m_content->setMinimumSize(1, 1);
        m_rootLayout->addWidget(m_content, 1);

        m_grip = new ResizeGrip(this);
        m_grip->move(width() - m_grip->width() - 2, height() - m_grip->height() - 2);
        if (isEmbeddedX11()) {
            m_grip->hide();
        }

        m_titleBar->onDragStart = [this](QPoint gPos) {
            focusWindow();
            if (isMaximized) {
                double ratio = double(gPos.x() - mapToGlobal(QPoint(0, 0)).x()) / qMax(1, width());
                isMaximized = false;
                m_btnMax->setText("□");
                updateFrameMargins();
                int targetW = qMax(320, m_prevGeometry.width());
                int targetH = qMax(220, m_prevGeometry.height());
                resize(targetW, targetH);
                setActiveStyle(m_isActive);
                QPoint localParent = parentWidget() ? parentWidget()->mapFromGlobal(gPos) : gPos;
                move(qMax(0, localParent.x() - qRound(targetW * ratio)), qMax(0, localParent.y() - 16));
            }
            m_dragStartPos = gPos - pos();
        };
        m_titleBar->onDragMove = [this](QPoint gPos) {
            QPoint next = gPos - m_dragStartPos;
            QRect work = workAreaProvider ? workAreaProvider()
                       : (parentWidget() ? parentWidget()->rect() : QRect(0, 0, 1920, 1080));
            const int minVisibleX = 80;
            int minX = work.left() - width() + minVisibleX;
            int maxX = work.right() - minVisibleX;
            int maxY = qMax(work.top(), work.bottom() - (m_titleBar ? m_titleBar->height() : 36));
            next.setX(qBound(minX, next.x(), maxX));
            next.setY(qBound(work.top(), next.y(), maxY));
            if (next != pos()) {
                move(next);
                m_prevGeometry = geometry();
            }
        };
        m_titleBar->onDragEnd = [this](QPoint gPos) {
            if (!parentWidget()) return;
            QPoint local = parentWidget()->mapFromGlobal(gPos);
            QRect work = workAreaProvider ? workAreaProvider() : parentWidget()->rect();
            if (local.y() <= 6) {
                toggleMaximize();
            } else if (local.x() <= 14) {
                snapLeft();
            } else if (local.x() >= work.width() - 14) {
                snapRight();
            }
        };
        m_titleBar->onDoubleClick = [this]() { toggleMaximize(); };

        m_grip->onDragStart = [this](QPoint gPos) {
            focusWindow();
            m_resizeStartGlobal = gPos;
            m_resizeStartGeom = geometry();
        };
        m_grip->onDragMove = [this](QPoint gPos) {
            if (isMaximized) return;
            QPoint delta = gPos - m_resizeStartGlobal;
            int nw = qMax(280, m_resizeStartGeom.width() + delta.x());
            int nh = qMax(200, m_resizeStartGeom.height() + delta.y());
            resize(nw, nh);
            m_prevGeometry = geometry();
        };

        connect(btnMin, &QPushButton::clicked, this, [this]() { minimize(); });
        connect(m_btnMax, &QPushButton::clicked, this, [this]() { toggleMaximize(); });
        connect(btnClose, &QPushButton::clicked, this, [this]() { closeWindow(); });

        setActiveStyle(true);
    }

    QWidget* contentWidget() const { return m_content; }

    void setWindowTitleText(const QString& text) {
        m_titleLabel->setText(text);
    }

    void setCustomIconPath(const QString& path) {
        if (m_customIconPath == path) return;
        m_customIconPath = path;
        updateTitleBarIcon();
    }

    void applyTheme(const OSTheme& theme) {
        m_theme = theme;
        setActiveStyle(m_isActive);
        if (onThemeChanged) onThemeChanged(theme);
    }

    void snapLeft() {
        if (!parentWidget()) return;
        QRect work = workAreaProvider ? workAreaProvider() : parentWidget()->rect();
        if (!isMaximized) m_prevGeometry = geometry();
        isMaximized = false;
        m_btnMax->setText("□");
        updateFrameMargins();
        setActiveStyle(m_isActive);
        animateToGeometry(QRect(work.x(), work.y(), work.width() / 2, work.height()), 140);
    }

    void snapRight() {
        if (!parentWidget()) return;
        QRect work = workAreaProvider ? workAreaProvider() : parentWidget()->rect();
        if (!isMaximized) m_prevGeometry = geometry();
        isMaximized = false;
        m_btnMax->setText("□");
        updateFrameMargins();
        setActiveStyle(m_isActive);
        int half = work.width() / 2;
        animateToGeometry(QRect(work.x() + half, work.y(), work.width() - half, work.height()), 140);
    }

    void animateOpen() {
        QRect target = geometry();
        m_prevGeometry = target;
        if (isEmbeddedX11()) return;
        int ms = m_theme.animMs(160);
        if (ms <= 0) return;
        if (spec.id == "browser") {
            runWindowAnim(QPoint(target.x(), target.y() + 20), target.topLeft(), 1.0, 1.0, ms, QEasingCurve::OutQuint);
            return;
        }
        QRect start = target.adjusted(10, 22, -10, 6);
        runGeometryAnim(start, target, ms, QEasingCurve::OutQuint);
    }

    void focusWindow() {
        isMinimized = false;
        show();
        raise();
        if (onFocus) onFocus(this);
    }

    void setActiveStyle(bool active) {
        m_isActive = active;
        int tbH = m_theme.scaled(36);
        m_titleBar->setFixedHeight(tbH);

        updateTitleBarIcon();

        int btnW = m_theme.scaled(32);
        int btnH = m_theme.scaled(26);
        for (const auto& pair : m_ctrlButtons) {
            pair.first->setFixedSize(btnW, btnH);
            QString hoverBg = pair.second
                ? (m_theme.darkMode ? "#7f1d1d" : "#fee2e2")
                : (m_theme.darkMode ? "rgba(255, 255, 255, 22)" : "rgba(24, 24, 27, 16)");
            QString hoverFg = pair.second
                ? (m_theme.darkMode ? "#fecaca" : "#dc2626")
                : m_theme.textPrimary();
            QString baseFg = m_theme.darkMode ? "#a1a1aa" : "#52525b";
            pair.first->setStyleSheet(QString(
                "QPushButton { background: transparent; color: %1; border: none; border-radius: 6px; font-size: %2px; font-weight: 600; }"
                "QPushButton:hover { background: %3; color: %4; }")
                .arg(baseFg)
                .arg(m_theme.scaledFont(13))
                .arg(hoverBg, hoverFg));
        }

        QColor border = active
            ? QColor(m_theme.effectiveAccent())
            : (m_theme.darkMode ? QColor(255, 255, 255, 34) : QColor(24, 24, 27, 34));
        QColor solidBg = m_theme.darkMode ? QColor("#141418") : QColor("#ffffff");
        int radius = isMaximized ? 0 : qBound(0, m_theme.cornerRadius, 20);
        int innerRad = qMax(0, radius - 1);

        setGlassAppearance(m_theme.glassEnabled && !m_theme.hibernateMode,
                           m_theme.darkMode, radius, solidBg, border, true);

        QString tbBg;
        if (m_theme.darkMode) {
            tbBg = (m_theme.glassEnabled && !m_theme.hibernateMode)
                ? (active ? "rgba(30, 30, 36, 130)" : "rgba(20, 20, 24, 95)")
                : (active ? "#18181c" : "#121215");
        } else {
            tbBg = (m_theme.glassEnabled && !m_theme.hibernateMode)
                ? (active ? "rgba(255, 255, 255, 120)" : "rgba(244, 244, 245, 95)")
                : (active ? "#ffffff" : "#f4f4f5");
        }

        m_titleBar->setStyleSheet(QString(
            "background-color: %1; border-bottom: 1px solid %2; "
            "border-top-left-radius: %3px; border-top-right-radius: %3px;")
            .arg(tbBg, m_theme.borderHex()).arg(innerRad));
        m_titleLabel->setStyleSheet(QString("color: %1; font-weight: 600; font-size: %2px; background: transparent;")
            .arg(active ? m_theme.textPrimary() : m_theme.textSecondary())
            .arg(m_theme.scaledFont(12)));
    }

    void minimize() {
        if (isMinimized) return;
        if (!isMaximized) m_prevGeometry = geometry();
        isMinimized = true;
        if (onVisibilityChanged) onVisibilityChanged(this, false);
        if (onMinimize) onMinimize(this);

        int ms = isEmbeddedX11() ? 0 : m_theme.animMs(125);
        if (ms <= 0) {
            hide();
            return;
        }
        QPoint startPos = pos();
        runWindowAnim(startPos, QPoint(startPos.x(), startPos.y() + 36), 1.0, 1.0, ms, QEasingCurve::InQuad, [this, startPos]() {
            if (isMinimized) {
                hide();
                move(startPos);
            }
        });
    }

    void restore() {
        isMinimized = false;
        QRect target = m_prevGeometry;
        if (isMaximized) {
            target = workAreaProvider ? workAreaProvider()
                   : (parentWidget() ? parentWidget()->rect() : target);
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

        int ms = isEmbeddedX11() ? 0 : m_theme.animMs(155);
        if (ms <= 0) return;
        runWindowAnim(QPoint(target.x(), target.y() + 26), target.topLeft(), 1.0, 1.0, ms, QEasingCurve::OutQuint);
    }

    void toggleMaximize() {
        focusWindow();
        if (!parentWidget()) return;
        QRect targetRect;

        if (!isMaximized) {
            m_prevGeometry = geometry();
            targetRect = workAreaProvider ? workAreaProvider() : parentWidget()->rect();
            isMaximized = true;
            m_btnMax->setText("❐");
        } else {
            targetRect = m_prevGeometry;
            isMaximized = false;
            m_btnMax->setText("□");
        }
        updateFrameMargins();
        setActiveStyle(m_isActive);
        animateToGeometry(targetRect, 145);
    }

    void closeWindow() {
        if (m_closing) return;
        m_closing = true;
        if (onBeforeClose) onBeforeClose();

        int ms = isEmbeddedX11() ? 0 : m_theme.animMs(105);
        if (ms <= 0) {
            hide();
            if (onClose) onClose(this);
            return;
        }
        QPoint startPos = pos();
        runWindowAnim(startPos, QPoint(startPos.x(), startPos.y() + 24), 1.0, 1.0, ms, QEasingCurve::InQuad, [this]() {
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
        const int cornerM = 14;
        int edges = EdgeNone;
        if (p.x() <= m) edges |= EdgeLeft;
        else if (p.x() >= width() - m) edges |= EdgeRight;
        if (p.y() <= m) edges |= EdgeTop;
        else if (p.y() >= height() - m) edges |= EdgeBottom;

        if (edges != EdgeNone) {
            if (p.x() <= cornerM && (edges & (EdgeTop | EdgeBottom))) edges |= EdgeLeft;
            if (p.x() >= width() - cornerM && (edges & (EdgeTop | EdgeBottom))) edges |= EdgeRight;
            if (p.y() <= cornerM && (edges & (EdgeLeft | EdgeRight))) edges |= EdgeTop;
            if (p.y() >= height() - cornerM && (edges & (EdgeLeft | EdgeRight))) edges |= EdgeBottom;
        }
        return edges;
    }

    void updateResizeCursor(int edges) {
        if (edges == (EdgeLeft | EdgeTop) || edges == (EdgeRight | EdgeBottom)) {
            setCursor(Qt::SizeFDiagCursor);
        } else if (edges == (EdgeRight | EdgeTop) || edges == (EdgeLeft | EdgeBottom)) {
            setCursor(Qt::SizeBDiagCursor);
        } else if (edges & (EdgeLeft | EdgeRight)) {
            setCursor(Qt::SizeHorCursor);
        } else if (edges & (EdgeTop | EdgeBottom)) {
            setCursor(Qt::SizeVerCursor);
        } else {
            unsetCursor();
        }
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
            QPoint delta = e->globalPosition().toPoint() - m_resizeStartGlobal;
            QRect g = m_resizeStartGeom;
            const int minW = 280;
            const int minH = 200;

            if (m_resizeEdges & EdgeRight) {
                g.setRight(qMax(g.left() + minW - 1, g.right() + delta.x()));
            }
            if (m_resizeEdges & EdgeBottom) {
                g.setBottom(qMax(g.top() + minH - 1, g.bottom() + delta.y()));
            }
            if (m_resizeEdges & EdgeLeft) {
                int newLeft = qMin(g.right() - minW + 1, g.left() + delta.x());
                g.setLeft(newLeft);
            }
            if (m_resizeEdges & EdgeTop) {
                int newTop = qMin(g.bottom() - minH + 1, g.top() + delta.y());
                if (newTop < 0) newTop = 0;
                g.setTop(newTop);
            }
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
    OSTheme m_theme;
    bool m_isActive = true;
    QVBoxLayout* m_rootLayout = nullptr;
    TitleBar* m_titleBar = nullptr;
    QLabel* m_badgeLabel = nullptr;
    QString m_badgeText = "APP";
    QString m_badgeColor = "#3b82f6";
    QString m_customIconPath;

    void updateTitleBarIcon() {
        if (!m_badgeLabel) return;
        int icoPx = m_theme.scaled(22);
        m_badgeLabel->setFixedSize(icoPx, icoPx);
        QPixmap pm;
        if (!m_customIconPath.isEmpty()) {
            QPixmap loaded(m_customIconPath);
            if (loaded.isNull()) loaded = QIcon(m_customIconPath).pixmap(icoPx, icoPx);
            if (!loaded.isNull()) {
                pm = loaded.scaled(icoPx, icoPx, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            }
        }
        if (pm.isNull()) {
            pm = OSIcons::pixmap(
                spec.id, icoPx, m_theme.darkMode, QColor(m_theme.effectiveAccent()),
                m_badgeText, m_badgeColor);
        }
        m_badgeLabel->setPixmap(pm);
    }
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

    void updateFrameMargins() {
        if (!m_rootLayout) return;
        if (isMaximized) {
            m_rootLayout->setContentsMargins(0, 0, 0, 0);
        } else if (isEmbeddedX11()) {
            m_rootLayout->setContentsMargins(5, 1, 5, 5);
        } else {
            m_rootLayout->setContentsMargins(1, 1, 1, 1);
        }
    }

    void stopCurrentAnim() {
        if (m_anim) {
            m_anim->stop();
            m_anim->deleteLater();
            m_anim = nullptr;
        }
        if (graphicsEffect()) setGraphicsEffect(nullptr);
    }

    void animateToGeometry(const QRect& targetRect, int baseMs) {
        if (isEmbeddedX11() || spec.id == "browser") {
            setGeometry(targetRect);
            return;
        }
        int ms = m_theme.animMs(baseMs);
        if (ms <= 0) {
            setGeometry(targetRect);
            return;
        }
        runGeometryAnim(geometry(), targetRect, ms, QEasingCurve::OutQuint);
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

    void runWindowAnim(const QPoint& from, const QPoint& to, qreal fromOp, qreal toOp,
                       int ms, QEasingCurve::Type curve, std::function<void()> onDone = nullptr) {
        Q_UNUSED(fromOp);
        Q_UNUSED(toOp);
        stopCurrentAnim();
        move(from);

        auto* posAnim = new QPropertyAnimation(this, "pos", this);
        posAnim->setDuration(ms);
        posAnim->setStartValue(from);
        posAnim->setEndValue(to);
        posAnim->setEasingCurve(curve);
        connect(posAnim, &QPropertyAnimation::finished, this, [this, onDone]() {
            if (onDone) onDone();
        });

        m_anim = posAnim;
        posAnim->start(QAbstractAnimation::DeleteWhenStopped);
    }
};
