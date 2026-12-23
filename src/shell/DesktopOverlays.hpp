#pragma once

#include "X11AppContainer.hpp"
#include <QColor>
#include <QContextMenuEvent>
#include <QElapsedTimer>
#include <QEvent>
#include <QFont>
#include <QFrame>
#include <QGuiApplication>
#include <QScreen>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPen>
#include <QPixmap>
#include <QPoint>
#include <QPointer>
#include <QRect>
#include <QResizeEvent>
#include <QString>
#include <QTimer>
#include <QVariant>
#include <QVariantAnimation>
#include <QVector>
#include <QWidget>
#include <functional>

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
        m_pacingTimer->setInterval(16);
        connect(m_pacingTimer, &QTimer::timeout, this, &DesktopCanvas::sampleFrameTick);
    }

    void setPacingEnabled(bool enabled) {
        if (!m_pacingTimer) return;
        if (enabled && !m_pacingTimer->isActive()) {
            m_lastTickNs = m_clock.nsecsElapsed();
            m_frameStamps.clear();
            m_frameStamps.push_back(m_lastTickNs);
            m_pacingTimer->start();
        } else if (!enabled && m_pacingTimer->isActive()) {
            m_pacingTimer->stop();
        }
    }

    void setTargetIntervalMs(int ms) {
        if (m_pacingTimer) m_pacingTimer->setInterval(qBound(4, ms, 250));
    }

    double measuredFps() const {
        if (m_fps > 0.5) return m_fps;
        if (m_pacingTimer && m_pacingTimer->isActive() && m_frameMs > 0.5) return 1000.0 / m_frameMs;
        return m_fps;
    }
    double measuredFrameMs() const { return m_frameMs; }

    void sampleFrameTick() {
        qint64 now = m_clock.nsecsElapsed();
        qint64 dt = now - m_lastTickNs;
        m_lastTickNs = now;

        if (dt > 0) m_frameMs = m_frameMs * 0.75 + (dt / 1e6) * 0.25;

        m_frameStamps.push_back(now);
        while (!m_frameStamps.isEmpty() && (now - m_frameStamps.first()) > 500000000LL) {
            m_frameStamps.removeFirst();
        }
        if (m_frameStamps.size() >= 2) {
            double span = double(m_frameStamps.last() - m_frameStamps.first()) / 1e9;
            if (span > 0.05) m_fps = double(m_frameStamps.size() - 1) / span;
        }
    }

protected:
    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() == Qt::LeftButton) {
            bool ctrl = (e->modifiers() & Qt::ControlModifier);
            m_selecting = true;
            m_origin = e->position().toPoint();
            if (onLeftClick) onLeftClick(ctrl);
            e->accept();
            return;
        }
        QWidget::mousePressEvent(e);
    }

    void mouseMoveEvent(QMouseEvent* e) override {
        if (m_selecting && (e->buttons() & Qt::LeftButton)) {
            QRect r = QRect(m_origin, e->position().toPoint()).normalized();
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
    QPoint m_origin;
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
        p.fillRect(rect(), QColor(m_accent.red(), m_accent.green(), m_accent.blue(), 42));
        p.setPen(QPen(QColor(m_accent.red(), m_accent.green(), m_accent.blue(), 210), 1.3));
        p.drawRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5));
    }

private:
    QColor m_accent = QColor("#3b82f6");
};

class RegionSnipOverlay : public QWidget {
public:
    std::function<void(const QPixmap&, const QPixmap&, const QRect&)> onCaptured;
    std::function<void()> onCancelled;
    std::function<void(bool)> onVisibilityChanged;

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
        m_sel = QRect();
        setGeometry(bounds);
        show();
        if (onVisibilityChanged) onVisibilityChanged(true);
        raise();
        setFocus();
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        if (!m_frozen.isNull()) p.drawPixmap(rect(), m_frozen);
        p.fillRect(rect(), QColor(0, 0, 0, 125));

        if (m_dragging && m_sel.width() > 2 && m_sel.height() > 2) {
            if (!m_frozen.isNull()) {
                qreal dpr = m_frozen.devicePixelRatio();
                QRectF src(m_sel.x() * dpr, m_sel.y() * dpr, m_sel.width() * dpr, m_sel.height() * dpr);
                p.drawPixmap(QRectF(m_sel), m_frozen, src);
            }
            p.setPen(QPen(m_accent, 1.8));
            p.setBrush(Qt::NoBrush);
            p.drawRect(QRectF(m_sel).adjusted(0.5, 0.5, -0.5, -0.5));

            QString dims = QString("%1 x %2").arg(m_sel.width()).arg(m_sel.height());
            QFont f = font();
            f.setPointSize(9);
            f.setBold(true);
            p.setFont(f);
            QRect tb = p.fontMetrics().boundingRect(dims).adjusted(-8, -4, 8, 4);
            int by = m_sel.top() - tb.height() - 6;
            if (by < 8) by = m_sel.bottom() + 6;
            QRect badge(m_sel.left(), by, tb.width(), tb.height());
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(18, 18, 22, 225));
            p.drawRoundedRect(badge, 5, 5);
            p.setPen(QColor("#ffffff"));
            p.drawText(badge, Qt::AlignCenter, dims);
        }

        QString hint = "Drag to capture  |  Esc to cancel";
        QFont hf = font();
        hf.setPointSize(10);
        hf.setWeight(QFont::DemiBold);
        p.setFont(hf);
        QRect hb = p.fontMetrics().boundingRect(hint).adjusted(-14, -6, 14, 6);
        QRect pill((width() - hb.width()) / 2, 18, hb.width(), hb.height());
        p.setPen(QPen(QColor(255, 255, 255, 40), 1.0));
        p.setBrush(QColor(16, 16, 20, 220));
        p.drawRoundedRect(pill, 7, 7);
        p.setPen(QColor("#f4f4f5"));
        p.drawText(pill, Qt::AlignCenter, hint);
    }

    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() == Qt::RightButton) { cancel(); return; }
        if (e->button() == Qt::LeftButton) {
            m_dragging = true;
            m_origin = e->position().toPoint();
            m_sel = QRect(m_origin, QSize(0, 0));
            update();
        }
    }

    void mouseMoveEvent(QMouseEvent* e) override {
        if (m_dragging) {
            m_sel = QRect(m_origin, e->position().toPoint()).normalized().intersected(rect());
            update();
        }
    }

    void mouseReleaseEvent(QMouseEvent* e) override {
        if (m_dragging && e->button() == Qt::LeftButton) {
            m_dragging = false;
            QRect rc = m_sel.normalized().intersected(rect());
            QPixmap full = m_frozen;
            bool ok = (rc.width() >= 8 && rc.height() >= 8 && !full.isNull());
            if (ok) {
                qreal dpr = full.devicePixelRatio();
                QRect dev(qRound(rc.x() * dpr), qRound(rc.y() * dpr),
                          qRound(rc.width() * dpr), qRound(rc.height() * dpr));
                dev = dev.intersected(QRect(QPoint(0, 0), full.size()));
                QPixmap crop = full.copy(dev);
                crop.setDevicePixelRatio(dpr);
                if (onCaptured) onCaptured(crop, full, rc);
            }
            m_frozen = QPixmap();
            hide();
            if (onVisibilityChanged) onVisibilityChanged(false);
            if (!ok && onCancelled) onCancelled();
        }
    }

    void keyPressEvent(QKeyEvent* e) override {
        if (e->key() == Qt::Key_Escape) { cancel(); return; }
        QWidget::keyPressEvent(e);
    }

private:
    QPixmap m_frozen;
    QColor m_accent = QColor("#3b82f6");
    bool m_dragging = false;
    QPoint m_origin;
    QRect m_sel;

    void cancel() {
        m_dragging = false;
        m_frozen = QPixmap();
        hide();
        if (onVisibilityChanged) onVisibilityChanged(false);
        if (onCancelled) onCancelled();
    }
};

class ScreenshotFlashOverlay : public QWidget {
public:
    std::function<void(bool)> onVisibilityChanged;

    explicit ScreenshotFlashOverlay(QWidget* parent = nullptr) : QWidget(parent) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        if (parent) setAttribute(Qt::WA_TranslucentBackground);
        else setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowTransparentForInput);
        hide();
    }

    void trigger(const QRect& fullBounds, const QPixmap& fullFrozen = QPixmap(), const QRect& flashArea = QRect()) {
        m_frozen = fullFrozen;
        setGeometry(fullBounds);
        m_area = flashArea.isValid() ? flashArea.intersected(rect()) : rect();
        m_alpha = 225;
        show();
        if (onVisibilityChanged) onVisibilityChanged(true);
        raise();

        if (m_anim) { m_anim->stop(); m_anim->deleteLater(); }
        m_anim = new QVariantAnimation(this);
        m_anim->setDuration(220);
        m_anim->setStartValue(225);
        m_anim->setEndValue(0);
        m_anim->setEasingCurve(QEasingCurve::OutQuad);
        connect(m_anim, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
            m_alpha = v.toInt();
            update();
        });
        connect(m_anim, &QVariantAnimation::finished, this, [this]() {
            m_frozen = QPixmap();
            m_area = QRect();
            hide();
            if (onVisibilityChanged) onVisibilityChanged(false);
        });
        m_anim->start(QAbstractAnimation::DeleteWhenStopped);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        if (m_alpha <= 0) return;
        QPainter p(this);
        if (!m_frozen.isNull()) p.drawPixmap(rect(), m_frozen);
        p.fillRect(m_area.isValid() ? m_area : rect(), QColor(255, 255, 255, m_alpha));
    }

private:
    int m_alpha = 0;
    QPixmap m_frozen;
    QRect m_area;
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
            m_off = e->globalPosition().toPoint() - pos();
            setCursor(Qt::ClosedHandCursor);
            raise();
            e->accept();
            return;
        }
        QFrame::mousePressEvent(e);
    }

    void mouseMoveEvent(QMouseEvent* e) override {
        if (m_dragging && (e->buttons() & Qt::LeftButton)) {
            QPoint next = e->globalPosition().toPoint() - m_off;
            if (QWidget* p = parentWidget()) {
                next.setX(qBound(8, next.x(), qMax(8, p->width() - width() - 8)));
                next.setY(qBound(8, next.y(), qMax(8, p->height() - height() - 8)));
            } else if (QScreen* sc = QGuiApplication::primaryScreen()) {
                QRect sr = sc->geometry();
                next.setX(qBound(sr.left() + 8, next.x(), qMax(sr.left() + 8, sr.right() - width() - 8)));
                next.setY(qBound(sr.top() + 8, next.y(), qMax(sr.top() + 8, sr.bottom() - height() - 8)));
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
    QPoint m_off;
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
    std::function<void(QWidget*)> onWidgetClicked;
    std::function<bool(QKeyEvent*)> onGlobalKey;

    explicit X11FocusReclaimFilter(QObject* parent = nullptr) : QObject(parent) {}

protected:
    bool eventFilter(QObject* obj, QEvent* ev) override {
        if (ev->type() == QEvent::KeyPress && onGlobalKey) {
            if (onGlobalKey(static_cast<QKeyEvent*>(ev))) return true;
        }
        if (ev->type() != QEvent::MouseButtonPress && ev->type() != QEvent::FocusIn) return false;
        auto* w = qobject_cast<QWidget*>(obj);
        if (!w) return false;
        for (QWidget* cur = w; cur; cur = cur->parentWidget()) {
            if (dynamic_cast<X11AppContainer*>(cur)) return false;
        }
        if (ev->type() == QEvent::MouseButtonPress && onWidgetClicked) {
            onWidgetClicked(w);
        }
        if (onReclaim) onReclaim(w->window());
        return false;
    }
};
