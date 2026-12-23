#pragma once

#include <QApplication>
#include <QBitmap>
#include <QBoxLayout>
#include <QClipboard>
#include <QColor>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFrame>
#include <QGridLayout>
#include <QGuiApplication>
#include <QIcon>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QLinearGradient>
#include <QMainWindow>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPixmap>
#include <QPixmapCache>
#include <QPointer>
#include <QFontMetrics>
#include <QPolygonF>
#include <QPushButton>
#include <QResizeEvent>
#include <QScreen>
#include <QStandardPaths>
#include <QString>
#include <QSysInfo>
#include <QTimeZone>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVariantAnimation>
#include <QWidget>
#include <QtMath>
#include <functional>

struct OSTheme {
    bool darkMode = true;
    bool glassEnabled = false;
    double desktopScale = 1.0;
    int iconSize = 96;
    QString accentHex = "#3b82f6";
    int cornerRadius = 12;
    int fontSize = 13;
    QString fontFamily = "";
    QString customFontPath = "";
    bool showDesktopIcons = true;
    bool customCursor = true;
    QString cursorStyle = "arrow";
    int cursorSize = 24;
    QString cursorColorMode = "auto";
    bool sandboxMode = false;
    QString backdropPreset = "studio";
    QString wallpaperPath;

    int targetHz = 120;
    double animSpeed = 1.0;
    int glassBlur = 28;
    bool showPerfHud = false;

    int taskbarOpacity = 58;
    int taskbarHeight = 46;

    QString timeZoneId = "Local";
    bool use24HourClock = false;
    bool showSeconds = false;
    QString dateFormat = "dd MMM yyyy";
    int dateOffsetDays = 0;
    int timeOffsetMinutes = 0;

    bool hibernateMode = false;

    int scaled(int px) const {
        return qMax(1, qRound(px * desktopScale));
    }

    int scaledFont(int pt) const {
        return qMax(8, qRound(pt * desktopScale));
    }

    int animMs(int baseMs) const {
        if (animSpeed <= 0.01) return 0;
        double f = (targetHz == 0 || targetHz >= 120) ? 0.78
                 : (targetHz >= 90 ? 0.88 : 1.0);
        return qMax(30, qRound(baseMs * animSpeed * f));
    }

    int frameIntervalMs() const {
        if (targetHz <= 0) return 4;
        return qMax(4, qRound(1000.0 / targetHz));
    }

    QDateTime currentOSDateTime() const {
        QDateTime now = QDateTime::currentDateTime();
        if (!timeZoneId.isEmpty() && timeZoneId != "Local") {
            QTimeZone tz(timeZoneId.toUtf8());
            if (tz.isValid()) now = now.toTimeZone(tz);
        }
        if (dateOffsetDays != 0) now = now.addDays(dateOffsetDays);
        if (timeOffsetMinutes != 0) now = now.addSecs(qint64(timeOffsetMinutes) * 60);
        return now;
    }

    QString formattedClock() const {
        QDateTime dt = currentOSDateTime();
        QString tf = use24HourClock
            ? (showSeconds ? "HH:mm:ss" : "HH:mm")
            : (showSeconds ? "hh:mm:ss AP" : "hh:mm AP");
        QString df = dateFormat.isEmpty() ? "dd MMM yyyy" : dateFormat;
        return dt.toString(tf) + "\n" + dt.toString(df);
    }

    QString effectiveAccent() const {
        QColor c(accentHex);
        if (!c.isValid()) return "#3b82f6";
        if (darkMode && c.lightness() < 36) return "#f4f4f5";
        if (!darkMode && c.lightness() > 215) return "#18181b";
        return c.name();
    }

    QString accentButtonText() const {
        QColor c(effectiveAccent());
        return c.lightness() > 160 ? "#18181b" : "#ffffff";
    }

    QString accentHoverHex() const {
        QColor c(effectiveAccent());
        if (c.lightness() > 200) return "#e4e4e7";
        if (c.lightness() < 60) return "#3f3f46";
        return c.darker(115).name();
    }

    QString textPrimary() const {
        return darkMode ? "#f4f4f5" : "#18181b";
    }

    QString textSecondary() const {
        return darkMode ? "#a1a1aa" : "#52525b";
    }

    QString surfaceCard() const {
        if (darkMode) return glassEnabled ? "rgba(28, 28, 34, 192)" : "#18181d";
        return glassEnabled ? "rgba(255, 255, 255, 205)" : "#f4f4f6";
    }

    QString surfaceElevated() const {
        if (darkMode) return glassEnabled ? "rgba(38, 38, 46, 220)" : "#23232a";
        return glassEnabled ? "rgba(255, 255, 255, 236)" : "#ffffff";
    }

    QString borderHex() const {
        if (darkMode) return glassEnabled ? "rgba(255, 255, 255, 28)" : "#2e2e38";
        return glassEnabled ? "rgba(24, 24, 27, 26)" : "#d4d4dc";
    }

    QString hoverOverlay() const {
        return darkMode ? "rgba(255, 255, 255, 16)" : "rgba(24, 24, 27, 10)";
    }

    QColor taskbarTintColor() const {
        int a = qBound(0, qRound((taskbarOpacity / 100.0) * 255.0), 255);
        return darkMode ? QColor(16, 17, 22, a) : QColor(246, 246, 250, a);
    }
};

namespace OSStyle {

inline QString btn(const OSTheme& t, bool primary = false, int pv = 6, int ph = 13, int fpx = 11) {
    if (primary) {
        return QString(
            "QPushButton { background: %1; color: %2; border: none; border-radius: 7px; "
            "padding: %3px %4px; font-size: %5px; font-weight: 600; }"
            "QPushButton:hover { background: %6; }"
            "QPushButton:pressed { background: %1; }"
            "QPushButton:disabled { opacity: 0.45; }")
            .arg(t.effectiveAccent(), t.accentButtonText())
            .arg(pv).arg(ph).arg(fpx)
            .arg(t.accentHoverHex());
    }
    return QString(
        "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 7px; "
        "padding: %4px %5px; font-size: %6px; font-weight: 500; }"
        "QPushButton:hover { border-color: %7; background: %8; }"
        "QPushButton:pressed { background: %1; }"
        "QPushButton:disabled { opacity: 0.45; }")
        .arg(t.surfaceElevated(), t.textPrimary(), t.borderHex())
        .arg(pv).arg(ph).arg(fpx)
        .arg(t.effectiveAccent(), t.hoverOverlay());
}

inline QString flatBtn(const OSTheme& t, int pv = 5, int ph = 10, int fpx = 11) {
    return QString(
        "QPushButton { background: transparent; color: %1; border: none; border-radius: 7px; "
        "padding: %2px %3px; font-size: %4px; font-weight: 500; }"
        "QPushButton:hover { background: %5; color: %6; }"
        "QPushButton:pressed { background: transparent; }")
        .arg(t.textSecondary()).arg(pv).arg(ph).arg(fpx)
        .arg(t.hoverOverlay(), t.textPrimary());
}

inline QString input(const OSTheme& t, int fpx = 11) {
    return QString(
        "QLineEdit, QSpinBox { background: %1; color: %2; border: 1px solid %3; "
        "border-radius: 7px; padding: 5px 10px; font-size: %4px; }"
        "QLineEdit:focus, QSpinBox:focus { border: 1.5px solid %5; }")
        .arg(t.surfaceElevated(), t.textPrimary(), t.borderHex())
        .arg(fpx).arg(t.effectiveAccent());
}

inline QString combo(const OSTheme& t, int fpx = 11) {
    return QString(
        "QComboBox, QLineEdit, QSpinBox { background: %1; color: %2; border: 1px solid %3; "
        "border-radius: 7px; padding: 5px 10px; font-size: %4px; }"
        "QComboBox:hover { border-color: %6; }"
        "QLineEdit:focus, QSpinBox:focus, QComboBox:focus { border: 1.5px solid %6; }"
        "QComboBox::drop-down { border: none; width: 20px; }"
        "QComboBox QAbstractItemView { background: %5; color: %2; border: 1px solid %3; "
        "border-radius: 6px; selection-background-color: %6; selection-color: %7; }")
        .arg(t.surfaceElevated(), t.textPrimary(), t.borderHex())
        .arg(fpx)
        .arg(t.darkMode ? "#18181d" : "#ffffff", t.effectiveAccent(), t.accentButtonText());
}

inline QString slider(const OSTheme& t) {
    return QString(
        "QSlider::groove:horizontal { height: 5px; background: %1; border-radius: 2px; }"
        "QSlider::sub-page:horizontal { background: %2; border-radius: 2px; }"
        "QSlider::handle:horizontal { width: 14px; height: 14px; margin: -5px 0; "
        "border-radius: 7px; background: %3; border: 2px solid %2; }"
        "QSlider::handle:horizontal:hover { width: 16px; height: 16px; margin: -6px 0; border-radius: 8px; }")
        .arg(t.darkMode ? "#32333e" : "#d4d4dc",
             t.effectiveAccent(),
             t.darkMode ? "#f4f4f5" : "#ffffff");
}

inline QString scroll(const OSTheme& t) {
    return QString(
        "QScrollArea { background: transparent; border: none; }"
        "QScrollBar:vertical { width: 6px; background: transparent; margin: 2px 1px; }"
        "QScrollBar::handle:vertical { background: %1; border-radius: 3px; min-height: 26px; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }"
        "QScrollBar:horizontal { height: 6px; background: transparent; margin: 1px 2px; }"
        "QScrollBar::handle:horizontal { background: %1; border-radius: 3px; min-width: 26px; }"
        "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0px; }")
        .arg(t.borderHex());
}

inline QString menu(const OSTheme& t) {
    return QString(
        "QMenu { background: %1; color: %2; border: 1px solid %3; border-radius: 9px; padding: 4px; }"
        "QMenu::item { padding: 6px 14px; border-radius: 6px; }"
        "QMenu::item:selected { background: %4; color: %5; }"
        "QMenu::item:disabled { color: %6; }"
        "QMenu::separator { height: 1px; background: %3; margin: 4px 6px; }")
        .arg(t.darkMode ? "#18181d" : "#ffffff", t.textPrimary(), t.borderHex(),
             t.effectiveAccent(), t.accentButtonText(), t.textSecondary());
}

inline QString card(const OSTheme& t, const QString& borderOverride = "") {
    return QString("QFrame { background: %1; border: 1px solid %2; border-radius: 9px; }")
        .arg(t.surfaceElevated(), borderOverride.isEmpty() ? t.borderHex() : borderOverride);
}

}

inline QString sanitizeSingleLine(QString s, int maxLen = 64) {
    s.replace("\r\n", " ");
    s.replace('\r', ' ');
    s.replace('\n', ' ');
    s.replace(QChar::ObjectReplacementCharacter, ' ');
    QString out;
    out.reserve(qMin(s.size(), maxLen + 4));
    for (QChar ch : s) {
        if (ch.unicode() < 0x20) continue;
        out += ch;
        if (out.size() >= maxLen) break;
    }
    out = out.trimmed();
    if (s.trimmed().size() > maxLen && out.size() > 3) {
        out = out.left(maxLen - 3).trimmed() + "...";
    }
    return out;
}

inline QString clampDialogText(QString text, int maxChars = 360, int maxLines = 8, int maxRun = 48) {
    text.replace("\r\n", "\n");
    text.replace('\r', '\n');
    text.replace(QChar::ObjectReplacementCharacter, ' ');

    QString out;
    out.reserve(qMin(text.size(), maxChars + 8));
    int lines = 1;
    int run = 0;

    for (int i = 0; i < text.size(); ++i) {
        QChar ch = text[i];
        if (ch == '\n') {
            if (++lines > maxLines) {
                out += "...";
                return out;
            }
            out += ch;
            run = 0;
            continue;
        }
        if (ch.unicode() < 0x20 && ch != '\t') continue;

        out += ch;
        if (ch.isSpace()) {
            run = 0;
        } else if (++run >= maxRun && i + 1 < text.size() && !text[i + 1].isSpace()) {
            out += QChar(0x200B);
            run = 0;
        }

        if (out.size() >= maxChars && i + 1 < text.size()) {
            out += "...";
            return out;
        }
    }
    return out;
}

inline QString loadCustomFontFile(const QString& filePath) {
    if (filePath.isEmpty() || !QFileInfo::exists(filePath)) return {};
    int id = QFontDatabase::addApplicationFont(filePath);
    if (id < 0) return {};
    QStringList fams = QFontDatabase::applicationFontFamilies(id);
    return fams.isEmpty() ? QString() : fams.first();
}

inline QPair<QString, QString> appBadgeStyle(const QString& appId) {
    if (appId == "file_manager") return {"FM", "#f59e0b"};
    if (appId == "terminal")     return {">_", "#52525b"};
    if (appId == "code_editor")  return {"</>", "#6366f1"};
    if (appId == "browser")      return {"WEB", "#2563eb"};
    if (appId == "media_viewer") return {"AV", "#9333ea"};
    if (appId == "cleaner")      return {"CL", "#10b981"};
    if (appId == "task_manager") return {"TM", "#059669"};
    if (appId == "settings")     return {"CFG", "#0284c7"};
    if (appId == "installer")    return {"PKG", "#0ea5e9"};
    if (appId == "screen_recorder") return {"REC", "#ef4444"};
    if (appId.startsWith("tapp:"))   return {"APP", "#10b981"};
    if (appId.startsWith("plugin:")) return {"SO", "#8b5cf6"};
    return {"APP", "#71717a"};
}

namespace OSIcons {

inline QString normalizeKind(const QString& appId) {
    if (appId.startsWith("tapp:") || appId == "script") return "tapp";
    if (appId.startsWith("plugin:")) return "plugin";
    return appId;
}

inline void draw(QPainter& p, const QString& rawKind, bool darkMode, const QColor& accent,
                 bool hovered = false, const QString& badge = "", const QString& customColor = "") {
    QString kind = normalizeKind(rawKind);
    QString bdg = badge.toUpper();

    if (kind == "file_manager" || kind == "file_folder") {
        QPainterPath fp;
        fp.moveTo(-26, -16);
        fp.quadTo(-26, -22, -20, -22);
        fp.lineTo(-6, -22);
        fp.lineTo(0, -15);
        fp.lineTo(20, -15);
        fp.quadTo(26, -15, 26, -9);
        fp.lineTo(26, 17);
        fp.quadTo(26, 23, 20, 23);
        fp.lineTo(-20, 23);
        fp.quadTo(-26, 23, -26, 17);
        fp.closeSubpath();

        QLinearGradient g(0, -22, 0, 23);
        g.setColorAt(0.0, QColor(darkMode ? "#473725" : "#ffffff"));
        g.setColorAt(1.0, QColor(darkMode ? "#783f0f" : "#fef3c7"));
        p.setBrush(g);
        p.setPen(QPen(hovered ? accent : QColor("#fbbf24"), 1.8));
        p.drawPath(fp);
        p.setPen(QPen(QColor(251, 191, 36, 175), 1.4));
        p.drawLine(QPointF(-23, -4), QPointF(23, -4));
    } else if (kind == "terminal") {
        QPainterPath hex;
        hex.moveTo(-16, -23); hex.lineTo(16, -23); hex.lineTo(26, -13);
        hex.lineTo(26, 13); hex.lineTo(16, 23); hex.lineTo(-16, 23);
        hex.lineTo(-26, 13); hex.lineTo(-26, -13); hex.closeSubpath();

        QLinearGradient g(-26, -23, 26, 23);
        g.setColorAt(0.0, QColor(darkMode ? "#323542" : "#ffffff"));
        g.setColorAt(1.0, QColor(darkMode ? "#1d1f28" : "#f4f4f5"));
        p.setBrush(g);
        p.setPen(QPen(hovered ? accent : QColor(darkMode ? "#94a3b8" : "#3f3f46"), 1.8));
        p.drawPath(hex);

        p.setPen(QPen(QColor(darkMode ? "#38bdf8" : accent.name()), 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawLine(QPointF(-11, -6), QPointF(-3, 0));
        p.drawLine(QPointF(-11, 6), QPointF(-3, 0));
        p.setPen(QPen(QColor(darkMode ? "#e2e8f0" : accent.name()), 2.4, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(2, 6), QPointF(12, 6));
    } else if (kind == "code_editor") {
        QPainterPath card;
        card.addRoundedRect(QRectF(-25, -22, 50, 44), 10, 10);
        QLinearGradient g(-25, -22, 25, 22);
        g.setColorAt(0.0, QColor(darkMode ? "#312e59" : "#ffffff"));
        g.setColorAt(1.0, QColor(darkMode ? "#4338ca" : "#e0e7ff"));
        p.setBrush(g);
        p.setPen(QPen(hovered ? accent : QColor("#818cf8"), 1.8));
        p.drawPath(card);

        p.setPen(QPen(QColor(darkMode ? "#c7d2fe" : "#4f46e5"), 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawLine(QPointF(-14, 0), QPointF(-7, -7));
        p.drawLine(QPointF(-14, 0), QPointF(-7, 7));
        p.drawLine(QPointF(14, 0), QPointF(7, -7));
        p.drawLine(QPointF(14, 0), QPointF(7, 7));
        p.drawLine(QPointF(3, -9), QPointF(-3, 9));
    } else if (kind == "media_viewer") {
        QPainterPath prism;
        prism.moveTo(0, -25);
        prism.quadTo(6, -25, 22, -7); prism.quadTo(26, 0, 22, 7);
        prism.quadTo(6, 25, 0, 25); prism.quadTo(-6, 25, -22, 7);
        prism.quadTo(-26, 0, -22, -7); prism.quadTo(-6, -25, 0, -25);
        prism.closeSubpath();

        QLinearGradient g(-22, -22, 22, 22);
        g.setColorAt(0.0, QColor(darkMode ? "#402659" : "#ffffff"));
        g.setColorAt(1.0, QColor(darkMode ? "#6b21a8" : "#f3e8ff"));
        p.setBrush(g);
        p.setPen(QPen(hovered ? accent : QColor("#c084fc"), 1.8));
        p.drawPath(prism);

        QPolygonF tri;
        tri << QPointF(-5, -8) << QPointF(9, 0) << QPointF(-5, 8);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(darkMode ? "#f3e8ff" : "#9333ea"));
        p.drawPolygon(tri);
    } else if (kind == "cleaner") {
        QPainterPath drop;
        drop.moveTo(0, -25);
        drop.cubicTo(16, -10, 24, 2, 20, 14);
        drop.cubicTo(16, 24, -16, 24, -20, 14);
        drop.cubicTo(-24, 2, -16, -10, 0, -25);
        drop.closeSubpath();

        QLinearGradient g(0, -25, 0, 24);
        g.setColorAt(0.0, QColor(darkMode ? "#223c36" : "#ffffff"));
        g.setColorAt(1.0, QColor(darkMode ? "#047857" : "#d1fae5"));
        p.setBrush(g);
        p.setPen(QPen(hovered ? accent : QColor("#34d399"), 1.8));
        p.drawPath(drop);

        QPainterPath star;
        star.moveTo(0, -7); star.quadTo(2, 3, 11, 5);
        star.quadTo(2, 7, 0, 16); star.quadTo(-2, 7, -11, 5);
        star.quadTo(-2, 3, 0, -7); star.closeSubpath();
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(darkMode ? "#a7f3d0" : "#10b981"));
        p.drawPath(star);
    } else if (kind == "task_manager") {
        QPainterPath card;
        card.addRoundedRect(QRectF(-25, -21, 50, 42), 10, 10);
        QLinearGradient g(-25, -21, 25, 21);
        g.setColorAt(0.0, QColor(darkMode ? "#263834" : "#ffffff"));
        g.setColorAt(1.0, QColor(darkMode ? "#0d5c46" : "#d1fae5"));
        p.setBrush(g);
        p.setPen(QPen(hovered ? accent : QColor("#34d399"), 1.8));
        p.drawPath(card);

        QPainterPath pulse;
        pulse.moveTo(-17, 2); pulse.lineTo(-9, 2); pulse.lineTo(-4, -10);
        pulse.lineTo(3, 10); pulse.lineTo(8, -2); pulse.lineTo(17, -2);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(darkMode ? "#6ee7b7" : "#059669"), 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(pulse);
    } else if (kind == "settings") {
        QPainterPath gear;
        const int teeth = 8;
        const int steps = teeth * 8;
        for (int i = 0; i <= steps; ++i) {
            qreal a = (2.0 * M_PI * i) / steps;
            qreal r = 21.5 + 3.5 * qBound(-1.0, qCos(teeth * a) * 1.4, 1.0);
            QPointF pt(r * qCos(a), r * qSin(a));
            if (i == 0) gear.moveTo(pt); else gear.lineTo(pt);
        }
        gear.closeSubpath();

        QLinearGradient g(0, -25, 0, 25);
        g.setColorAt(0.0, QColor(darkMode ? "#2c3d52" : "#ffffff"));
        g.setColorAt(1.0, QColor(darkMode ? "#0369a1" : "#e0f2fe"));
        p.setBrush(g);
        p.setPen(QPen(hovered ? accent : QColor("#38bdf8"), 1.8));
        p.drawPath(gear);

        p.setBrush(QColor(darkMode ? "#1e293b" : "#ffffff"));
        p.setPen(QPen(QColor("#7dd3fc"), 1.6));
        p.drawEllipse(QPointF(0, 0), 8.5, 8.5);
        p.setBrush(QColor(darkMode ? "#38bdf8" : accent.name()));
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(0, 0), 3.2, 3.2);
    } else if (kind == "installer") {
        QPainterPath card;
        card.addRoundedRect(QRectF(-24, -22, 48, 44), 10, 10);
        QLinearGradient g(-24, -22, 24, 22);
        g.setColorAt(0.0, QColor(darkMode ? "#2b3548" : "#ffffff"));
        g.setColorAt(1.0, QColor(darkMode ? "#0e4f73" : "#e0f2fe"));
        p.setBrush(g);
        p.setPen(QPen(hovered ? accent : QColor("#38bdf8"), 1.8));
        p.drawPath(card);

        p.setPen(QPen(QColor(darkMode ? "#7dd3fc" : "#0284c7"), 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawLine(QPointF(0, -11), QPointF(0, 5));
        p.drawLine(QPointF(-7, -1), QPointF(0, 6));
        p.drawLine(QPointF(7, -1), QPointF(0, 6));
        p.drawLine(QPointF(-11, 11), QPointF(11, 11));
    } else if (kind == "screen_recorder") {
        QPainterPath card;
        card.addRoundedRect(QRectF(-24, -20, 48, 40), 10, 10);
        QLinearGradient g(-24, -20, 24, 20);
        g.setColorAt(0.0, QColor(darkMode ? "#3b2328" : "#ffffff"));
        g.setColorAt(1.0, QColor(darkMode ? "#7f1d1d" : "#fee2e2"));
        p.setBrush(g);
        p.setPen(QPen(hovered ? accent : QColor("#ef4444"), 1.8));
        p.drawPath(card);

        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(darkMode ? "#fca5a5" : "#dc2626"), 1.8));
        p.drawEllipse(QPointF(0, 0), 11, 11);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#ef4444"));
        p.drawEllipse(QPointF(0, 0), 6.2, 6.2);
    } else if (kind == "tapp" || kind == "plugin") {
        QColor baseCol = customColor.isEmpty() ? QColor("#10b981") : QColor(customColor);
        if (!baseCol.isValid()) baseCol = QColor("#10b981");

        QPainterPath card;
        card.addRoundedRect(QRectF(-24, -22, 48, 44), 11, 11);
        QLinearGradient g(-24, -22, 24, 22);
        g.setColorAt(0.0, QColor(darkMode ? "#30323e" : "#ffffff"));
        g.setColorAt(1.0, baseCol.darker(darkMode ? 145 : 105));
        p.setBrush(g);
        p.setPen(QPen(hovered ? accent : baseCol.lighter(darkMode ? 120 : 100), 1.8));
        p.drawPath(card);

        QFont bf = p.font();
        bf.setPointSize(10);
        bf.setBold(true);
        p.setFont(bf);
        p.setPen(QColor("#ffffff"));
        p.drawText(QRectF(-22, -12, 44, 24), Qt::AlignCenter, bdg.isEmpty() ? "APP" : bdg.left(4));

        p.setPen(Qt::NoPen);
        p.setBrush(baseCol.lighter(125));
        p.drawEllipse(QPointF(16, -14), 3.5, 3.5);
    } else if (kind == "file_doc") {
        QPainterPath page;
        page.moveTo(-18, -23); page.lineTo(8, -23); page.lineTo(20, -11);
        page.lineTo(20, 21); page.quadTo(20, 24, 17, 24);
        page.lineTo(-17, 24); page.quadTo(-20, 24, -20, 21);
        page.lineTo(-20, -20); page.quadTo(-20, -23, -17, -23);
        page.closeSubpath();

        QColor badgeCol("#64748b");
        if (bdg == "PY") badgeCol = QColor("#10b981");
        else if (bdg == "TAPP") badgeCol = QColor("#0ea5e9");
        else if (bdg == "TOS") badgeCol = QColor("#22c55e");
        else if (bdg == "CPP" || bdg == "C" || bdg == "HPP" || bdg == "H") badgeCol = QColor("#3b82f6");
        else if (bdg == "JS" || bdg == "TS" || bdg == "JSON" || bdg == "HTML") badgeCol = QColor("#f59e0b");
        else if (bdg == "PNG" || bdg == "JPG" || bdg == "MP4" || bdg == "MKV") badgeCol = QColor("#ec4899");

        QLinearGradient g(0, -23, 0, 24);
        g.setColorAt(0.0, QColor(darkMode ? "#353744" : "#ffffff"));
        g.setColorAt(1.0, QColor(darkMode ? "#22242e" : "#f4f4f5"));
        p.setBrush(g);
        p.setPen(QPen(hovered ? accent : badgeCol.lighter(darkMode ? 115 : 100), 1.6));
        p.drawPath(page);

        QPainterPath fold;
        fold.moveTo(8, -23); fold.lineTo(8, -11); fold.lineTo(20, -11);
        p.setBrush(darkMode ? QColor("#4b4e5f") : QColor("#e4e4e7"));
        p.setPen(QPen(badgeCol.lighter(darkMode ? 115 : 100), 1.1));
        p.drawPath(fold);

        p.setPen(QPen(darkMode ? QColor("#64748b") : QColor("#d4d4d8"), 1.6, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(-12, -10), QPointF(2, -10));
        p.drawLine(QPointF(-12, -3), QPointF(10, -3));

        QRectF pill(-16, 4, 32, 14);
        p.setPen(Qt::NoPen);
        p.setBrush(badgeCol);
        p.drawRoundedRect(pill, 4, 4);

        QFont bf = p.font();
        bf.setPointSize(7);
        bf.setBold(true);
        p.setFont(bf);
        p.setPen(QColor("#ffffff"));
        p.drawText(pill, Qt::AlignCenter, bdg.isEmpty() ? "FILE" : bdg.left(4));
    } else {
        QLinearGradient g(-20, -20, 20, 20);
        g.setColorAt(0.0, QColor(darkMode ? "#2a3b63" : "#ffffff"));
        g.setColorAt(1.0, QColor(darkMode ? "#1d4ed8" : "#dbeafe"));
        p.setBrush(g);
        p.setPen(QPen(hovered ? accent : QColor("#60a5fa"), 1.8));
        p.drawEllipse(QPointF(0, 0), 24, 24);

        QPolygonF north, south;
        north << QPointF(10, -10) << QPointF(3, 3) << QPointF(-3, -3);
        south << QPointF(-10, 10) << QPointF(3, 3) << QPointF(-3, -3);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#f87171"));
        p.drawPolygon(north);
        p.setBrush(QColor(darkMode ? "#93c5fd" : "#2563eb"));
        p.drawPolygon(south);
    }
}

inline void drawTosLogo(QPainter& p, qreal sizePx, bool drawBorder = true) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);

    qreal cx = sizePx * 0.5;
    qreal cy = sizePx * 0.5;
    qreal rad = sizePx * 0.485;

    QPainterPath clip;
    clip.addEllipse(QPointF(cx, cy), rad, rad);

    p.save();
    p.setClipPath(clip);
    p.fillRect(QRectF(0, 0, sizePx, sizePx), QColor("#67858f"));

    static const QPointF kFullStars[] = {
        {0.421, 0.067}, {0.575, 0.067}, {0.637, 0.079}, {0.522, 0.097},
        {0.279, 0.102}, {0.397, 0.125}, {0.639, 0.137}, {0.715, 0.145},
        {0.753, 0.155}, {0.287, 0.171}, {0.487, 0.191}, {0.202, 0.195},
        {0.630, 0.199}, {0.822, 0.206}, {0.402, 0.208}, {0.100, 0.235},
        {0.218, 0.230}, {0.528, 0.240}, {0.875, 0.265}, {0.148, 0.295},
        {0.395, 0.280}, {0.840, 0.335}, {0.918, 0.305}, {0.092, 0.375},
        {0.185, 0.365}, {0.905, 0.425}, {0.825, 0.455}, {0.055, 0.555},
        {0.875, 0.545}, {0.125, 0.615}, {0.790, 0.590}, {0.930, 0.610},
        {0.178, 0.695}, {0.835, 0.680}, {0.095, 0.720}, {0.215, 0.775},
        {0.875, 0.755}, {0.165, 0.825}, {0.815, 0.815}
    };
    static const QPointF kSmallStars[] = {
        {0.421, 0.095}, {0.595, 0.095}, {0.265, 0.155}, {0.745, 0.165},
        {0.485, 0.205}, {0.175, 0.265}, {0.855, 0.295}, {0.125, 0.365},
        {0.885, 0.455}, {0.845, 0.605}, {0.145, 0.635}, {0.855, 0.745},
        {0.175, 0.765}
    };

    p.setPen(Qt::NoPen);
    if (sizePx >= 48.0) {
        p.setBrush(QColor(224, 236, 240, 230));
        qreal dr = qMax(0.85, sizePx * 0.0085);
        for (const QPointF& st : kFullStars) p.drawEllipse(QPointF(st.x() * sizePx, st.y() * sizePx), dr, dr);
    } else {
        p.setBrush(QColor(240, 248, 252, 245));
        qreal dr = qMax(0.68, sizePx * 0.022);
        for (const QPointF& st : kSmallStars) p.drawEllipse(QPointF(st.x() * sizePx, st.y() * sizePx), dr, dr);
    }

    auto pt = [&](qreal x, qreal y) { return QPointF(x * sizePx, y * sizePx); };
    QPainterPath wolf;
    wolf.moveTo(pt(0.220, 1.020));
    wolf.cubicTo(pt(0.265, 0.900), pt(0.292, 0.790), pt(0.289, 0.702));
    wolf.cubicTo(pt(0.205, 0.625), pt(0.115, 0.545), pt(0.078, 0.488));
    wolf.cubicTo(pt(0.068, 0.466), pt(0.075, 0.448), pt(0.100, 0.444));
    wolf.cubicTo(pt(0.165, 0.436), pt(0.255, 0.444), pt(0.328, 0.452));
    wolf.cubicTo(pt(0.305, 0.405), pt(0.275, 0.355), pt(0.278, 0.326));
    wolf.cubicTo(pt(0.282, 0.312), pt(0.298, 0.314), pt(0.322, 0.328));
    wolf.cubicTo(pt(0.375, 0.358), pt(0.415, 0.384), pt(0.458, 0.394));
    wolf.cubicTo(pt(0.540, 0.372), pt(0.635, 0.325), pt(0.688, 0.274));
    wolf.cubicTo(pt(0.705, 0.250), pt(0.718, 0.233), pt(0.736, 0.236));
    wolf.cubicTo(pt(0.762, 0.244), pt(0.790, 0.312), pt(0.782, 0.362));
    wolf.cubicTo(pt(0.772, 0.415), pt(0.738, 0.445), pt(0.731, 0.485));
    wolf.cubicTo(pt(0.720, 0.575), pt(0.755, 0.750), pt(0.825, 1.020));
    wolf.closeSubpath();

    p.setBrush(QColor("#f8f6f9"));
    p.drawPath(wolf);

    QPolygonF eye;
    eye << pt(0.558, 0.410) << pt(0.529, 0.449) << pt(0.469, 0.475) << pt(0.498, 0.430);
    p.setBrush(QColor("#0f1115"));
    p.drawPolygon(eye);
    p.restore();

    if (drawBorder) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(255, 255, 255, 55), qMax(1.0, sizePx * 0.014)));
        p.drawEllipse(QPointF(cx, cy), rad, rad);
    }
    p.restore();
}

inline QPixmap tosLogoPixmap(int sizePx, bool drawBorder = true) {
    int px = qBound(16, sizePx, 512);
    QString key = QString("tos_wolf_logo|%1|%2").arg(px).arg(drawBorder ? 1 : 0);
    QPixmap cached;
    if (QPixmapCache::find(key, &cached)) return cached;

    QPixmap pm(px, px);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    drawTosLogo(p, static_cast<qreal>(px), drawBorder);
    p.end();
    QPixmapCache::insert(key, pm);
    return pm;
}

inline QPixmap accountAvatarPixmap(const QString& avatarPath, int sizePx, const QColor& borderColor = QColor()) {
    int px = qBound(18, sizePx, 256);
    QFileInfo fi(avatarPath);
    bool hasImg = !avatarPath.isEmpty() && fi.exists() && fi.isFile();
    QString key = QString("tos_av|%1|%2|%3|%4")
        .arg(hasImg ? fi.absoluteFilePath() : "default_wolf")
        .arg(hasImg ? fi.lastModified().toMSecsSinceEpoch() : 0)
        .arg(px)
        .arg(borderColor.isValid() ? borderColor.name() : "none");

    QPixmap cached;
    if (QPixmapCache::find(key, &cached)) return cached;

    QPixmap pm(px, px);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);

    qreal pad = borderColor.isValid() ? 1.5 : 0.5;
    QRectF rc(pad, pad, px - pad * 2.0, px - pad * 2.0);
    QPainterPath clip;
    clip.addEllipse(rc);

    if (hasImg) {
        QPixmap raw(avatarPath);
        if (!raw.isNull()) {
            QPixmap sc = raw.scaled(px, px, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
            p.save();
            p.setClipPath(clip);
            p.drawPixmap(0, 0, sc, (sc.width() - px) / 2, (sc.height() - px) / 2, px, px);
            p.restore();
        } else {
            drawTosLogo(p, static_cast<qreal>(px), !borderColor.isValid());
        }
    } else {
        drawTosLogo(p, static_cast<qreal>(px), !borderColor.isValid());
    }

    if (borderColor.isValid()) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(borderColor, qMax(1.4, px * 0.045)));
        p.drawEllipse(rc);
    }
    p.end();
    QPixmapCache::insert(key, pm);
    return pm;
}

inline QPixmap pixmap(const QString& appId, int sizePx, bool darkMode, const QColor& accent,
                      const QString& badge = "", const QString& customColor = "") {
    int px = qBound(14, sizePx, 128);
    QString key = QString("tos_ico|%1|%2|%3|%4|%5|%6")
        .arg(appId).arg(px).arg(darkMode ? 1 : 0).arg(accent.name(), badge, customColor);
    QPixmap cached;
    if (QPixmapCache::find(key, &cached)) return cached;

    QPixmap pm(px, px);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.translate(px / 2.0, px / 2.0);
    qreal s = px / 58.0;
    p.scale(s, s);
    draw(p, appId, darkMode, accent, false, badge, customColor);
    p.end();
    QPixmapCache::insert(key, pm);
    return pm;
}

inline QPair<QPixmap, QPoint> cursorPixmap(const OSTheme& theme, int overrideSize = 0) {
    int sz = qBound(16, overrideSize > 0 ? overrideSize : theme.cursorSize, 48);
    QPixmap pm(sz, sz);
    pm.fill(Qt::transparent);

    QColor fillCol, strokeCol;
    if (theme.cursorColorMode == "white") {
        fillCol = QColor("#ffffff");
        strokeCol = QColor("#18181b");
    } else if (theme.cursorColorMode == "black") {
        fillCol = QColor("#18181b");
        strokeCol = QColor("#f4f4f5");
    } else if (theme.cursorColorMode == "accent") {
        fillCol = QColor(theme.effectiveAccent());
        strokeCol = fillCol.lightness() > 160 ? QColor("#18181b") : QColor("#ffffff");
    } else {
        fillCol = theme.darkMode ? QColor("#18181b") : QColor("#ffffff");
        strokeCol = theme.darkMode ? QColor("#f4f4f5") : QColor("#18181b");
    }

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    qreal s = sz / 24.0;
    p.scale(s, s);

    QPoint hot(qRound(1.5 * s), qRound(1.5 * s));
    if (theme.cursorStyle == "modern") {
        QPolygonF poly;
        poly << QPointF(2.0, 1.5) << QPointF(2.0, 19.0) << QPointF(7.2, 14.2) << QPointF(15.5, 13.5);
        p.setPen(QPen(strokeCol, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(fillCol);
        p.drawPolygon(poly);
        hot = QPoint(qRound(2 * s), qRound(1.5 * s));
    } else if (theme.cursorStyle == "minimal") {
        p.setPen(QPen(strokeCol, 1.8));
        p.setBrush(fillCol);
        p.drawEllipse(QPointF(12.0, 12.0), 6.2, 6.2);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(theme.effectiveAccent()));
        p.drawEllipse(QPointF(12.0, 12.0), 2.2, 2.2);
        hot = QPoint(sz / 2, sz / 2);
    } else if (theme.cursorStyle == "crosshair") {
        p.setPen(QPen(strokeCol, 2.8, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(12.0, 3.0), QPointF(12.0, 8.2));
        p.drawLine(QPointF(12.0, 15.8), QPointF(12.0, 21.0));
        p.drawLine(QPointF(3.0, 12.0), QPointF(8.2, 12.0));
        p.drawLine(QPointF(15.8, 12.0), QPointF(21.0, 12.0));
        p.setPen(QPen(fillCol, 1.4, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(12.0, 3.0), QPointF(12.0, 8.2));
        p.drawLine(QPointF(12.0, 15.8), QPointF(12.0, 21.0));
        p.drawLine(QPointF(3.0, 12.0), QPointF(8.2, 12.0));
        p.drawLine(QPointF(15.8, 12.0), QPointF(21.0, 12.0));
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(theme.effectiveAccent()));
        p.drawEllipse(QPointF(12.0, 12.0), 2.0, 2.0);
        hot = QPoint(sz / 2, sz / 2);
    } else {
        QPolygonF arrow;
        arrow << QPointF(1.5, 1.5) << QPointF(1.5, 18.2) << QPointF(5.4, 14.3)
              << QPointF(8.4, 21.2) << QPointF(11.2, 20.0) << QPointF(8.2, 13.2) << QPointF(14.5, 13.2);
        p.setPen(QPen(strokeCol, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(fillCol);
        p.drawPolygon(arrow);
    }
    return {pm, hot};
}

}

class GlassFrame : public QFrame {
public:
    std::function<QPixmap(const QRect&)> backdropProvider;
    std::function<const QPixmap*()> sharedBackdropProvider;

    explicit GlassFrame(QWidget* parent = nullptr) : QFrame(parent) {
        setAutoFillBackground(false);
    }

    void setSolidBar(const QColor& bg, const QColor& topLine) {
        m_glass = false;
        m_radius = 0;
        m_drawBorder = false;
        m_solidBar = true;
        m_solidBg = bg;
        m_topLine = topLine;

        const bool standaloneWin = isWindow() && (qEnvironmentVariableIntValue("TOS_STANDALONE") == 1);
        const bool opaque = standaloneWin || (m_solidBg.alpha() >= 255);
        if (testAttribute(Qt::WA_TranslucentBackground)) setAttribute(Qt::WA_TranslucentBackground, false);
        if (testAttribute(Qt::WA_OpaquePaintEvent) != opaque) setAttribute(Qt::WA_OpaquePaintEvent, opaque);
        if (autoFillBackground()) setAutoFillBackground(false);
        updateWindowShapeMask();
        update();
    }

    void setGlassAppearance(bool glass, bool dark, int radius,
                            const QColor& solidBg, const QColor& borderCol,
                            bool drawBorder = true, int customTintAlpha = -1) {
        m_glass = glass;
        m_dark = dark;
        m_radius = qMax(0, radius);
        m_solidBg = solidBg;
        m_borderCol = borderCol;
        m_drawBorder = drawBorder;
        m_customTintAlpha = customTintAlpha;
        m_solidBar = false;

        const bool standaloneWin = isWindow() && (qEnvironmentVariableIntValue("TOS_STANDALONE") == 1);
        const bool opaque = standaloneWin || (!m_glass && m_radius == 0 && m_solidBg.alpha() == 255);
        if (testAttribute(Qt::WA_TranslucentBackground)) setAttribute(Qt::WA_TranslucentBackground, false);
        if (testAttribute(Qt::WA_OpaquePaintEvent) != opaque) setAttribute(Qt::WA_OpaquePaintEvent, opaque);
        if (autoFillBackground()) setAutoFillBackground(false);
        updateWindowShapeMask();
        update();
    }

protected:
    void resizeEvent(QResizeEvent* e) override {
        QFrame::resizeEvent(e);
        updateWindowShapeMask();
    }

    void mousePressEvent(QMouseEvent* e) override { e->accept(); }
    void mouseMoveEvent(QMouseEvent* e) override { e->accept(); }
    void mouseReleaseEvent(QMouseEvent* e) override { e->accept(); }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        if (m_solidBar) {
            if (m_solidBg.alpha() < 255) {
                const QPixmap* bg = sharedBackdropProvider ? sharedBackdropProvider() : nullptr;
                if (bg && !bg->isNull()) {
                    QRect src = geometry().intersected(bg->rect());
                    if (!src.isEmpty()) {
                        QRect dst(src.x() - geometry().x(), src.y() - geometry().y(), src.width(), src.height());
                        p.drawPixmap(dst, *bg, src);
                    }
                }
            }
            if (m_solidBg.alpha() > 0) p.fillRect(rect(), m_solidBg);
            if (m_topLine.alpha() > 0) p.fillRect(0, 0, width(), 1, m_topLine);
            return;
        }

        bool rounded = (m_radius > 0);
        if (rounded) p.setRenderHint(QPainter::Antialiasing, true);

        QRectF r = m_drawBorder ? QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5) : QRectF(rect());
        if (rounded) {
            QPainterPath path;
            path.addRoundedRect(r, m_radius, m_radius);
            p.setClipPath(path);
        }

        if (m_glass) {
            const QPixmap* bg = sharedBackdropProvider ? sharedBackdropProvider() : nullptr;
            if (bg && !bg->isNull()) {
                QRect src = geometry().intersected(bg->rect());
                if (!src.isEmpty()) {
                    QRect dst(src.x() - geometry().x(), src.y() - geometry().y(), src.width(), src.height());
                    p.drawPixmap(dst, *bg, src);
                }
            } else if (backdropProvider) {
                QPixmap snap = backdropProvider(geometry());
                if (!snap.isNull()) p.drawPixmap(rect(), snap);
            }
            int a = (m_customTintAlpha >= 0) ? m_customTintAlpha : (m_dark ? 172 : 162);
            QColor tint = m_dark ? QColor(16, 17, 22, a) : QColor(255, 255, 255, a);
            p.fillRect(rect(), tint);
        } else {
            p.fillRect(rect(), m_solidBg);
        }

        if (rounded) p.setClipping(false);

        if (m_drawBorder) {
            if (rounded) {
                QRectF inner = r.adjusted(1.0, 1.0, -1.0, -1.0);
                QColor rim = m_dark ? QColor(255, 255, 255, m_glass ? 28 : 14) : QColor(255, 255, 255, m_glass ? 190 : 120);
                p.setPen(QPen(rim, 1.0));
                p.drawRoundedRect(inner, qMax(0, m_radius - 1), qMax(0, m_radius - 1));
            }
            p.setPen(QPen(m_borderCol, 1.0));
            if (rounded) p.drawRoundedRect(r, m_radius, m_radius);
            else p.drawRect(r);
        }
    }

private:
    bool m_glass = false;
    bool m_dark = true;
    int m_radius = 0;
    bool m_drawBorder = false;
    bool m_solidBar = false;
    int m_customTintAlpha = -1;
    QColor m_solidBg = QColor("#16171c");
    QColor m_borderCol = QColor("#2e2e38");
    QColor m_topLine;
    QSize m_lastMaskSize;
    int m_lastMaskRadius = -1;

    void updateWindowShapeMask() {
        if (!isWindow()) return;
        const int r = qMax(0, m_radius);
        const QSize sz = size();
        if (sz.width() <= 0 || sz.height() <= 0) return;
        if (sz == m_lastMaskSize && r == m_lastMaskRadius) return;
        m_lastMaskSize = sz;
        m_lastMaskRadius = r;

        if (r <= 0) {
            clearMask();
            return;
        }
        QBitmap bmp(sz);
        bmp.fill(Qt::color0);
        QPainter mp(&bmp);
        mp.setPen(Qt::NoPen);
        mp.setBrush(Qt::color1);
        mp.drawRoundedRect(QRect(0, 0, sz.width(), sz.height()), r, r);
        mp.end();
        setMask(bmp);
    }
};

class ToggleSwitch : public QWidget {
public:
    std::function<void(bool)> onToggled;

    explicit ToggleSwitch(bool checked = false, QWidget* parent = nullptr)
        : QWidget(parent), m_checked(checked), m_pos(checked ? 1.0 : 0.0) {
        setFixedSize(44, 24);
        setCursor(Qt::PointingHandCursor);

        m_anim = new QVariantAnimation(this);
        m_anim->setDuration(145);
        m_anim->setEasingCurve(QEasingCurve::OutQuint);
        connect(m_anim, &QVariantAnimation::valueChanged, this, [this](const QVariant& val) {
            m_pos = val.toReal();
            update();
        });
    }

    bool isChecked() const { return m_checked; }

    void setStyleColors(const QString& accentHex, bool darkMode) {
        m_accent = QColor(accentHex);
        m_dark = darkMode;
        update();
    }

    void setChecked(bool checked, bool animate = true) {
        if (m_checked == checked) return;
        m_checked = checked;
        if (animate) {
            m_anim->stop();
            m_anim->setStartValue(m_pos);
            m_anim->setEndValue(m_checked ? 1.0 : 0.0);
            m_anim->start();
        } else {
            m_pos = m_checked ? 1.0 : 0.0;
            update();
        }
    }

protected:
    void enterEvent(QEnterEvent* e) override { m_hovered = true; update(); QWidget::enterEvent(e); }
    void leaveEvent(QEvent* e) override { m_hovered = false; m_pressed = false; update(); QWidget::leaveEvent(e); }

    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() == Qt::LeftButton) {
            m_pressed = true;
            update();
            e->accept();
        }
    }

    void mouseReleaseEvent(QMouseEvent* e) override {
        if (m_pressed && e->button() == Qt::LeftButton) {
            m_pressed = false;
            if (rect().contains(e->position().toPoint())) {
                setChecked(!m_checked, true);
                if (onToggled) onToggled(m_checked);
            } else {
                update();
            }
            e->accept();
        }
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);

        QRectF track(1.0, 1.0, 42.0, 22.0);
        QColor offBg = m_dark ? QColor(m_hovered ? "#444654" : "#363844")
                              : QColor(m_hovered ? "#c4c6d0" : "#d4d5de");
        QColor onBg = m_hovered ? m_accent.lighter(108) : m_accent;
        QColor col(
            qRound(offBg.red() + (onBg.red() - offBg.red()) * m_pos),
            qRound(offBg.green() + (onBg.green() - offBg.green()) * m_pos),
            qRound(offBg.blue() + (onBg.blue() - offBg.blue()) * m_pos)
        );

        p.setPen(QPen(m_dark ? QColor(255, 255, 255, 20) : QColor(0, 0, 0, 18), 0.8));
        p.setBrush(col);
        p.drawRoundedRect(track, 11.0, 11.0);

        qreal kw = m_pressed ? 18.0 : 16.0;
        qreal kx = 4.0 + m_pos * (36.0 - kw);
        QRectF knob(kx, 4.0, kw, 16.0);
        QColor knobCol = (m_checked && m_accent.lightness() > 200) ? QColor("#18181b") : QColor("#ffffff");
        p.setBrush(knobCol);
        p.setPen(QPen(QColor(0, 0, 0, 38), 0.7));
        p.drawRoundedRect(knob, 8.0, 8.0);
    }

private:
    bool m_checked = false;
    bool m_dark = true;
    bool m_hovered = false;
    bool m_pressed = false;
    qreal m_pos = 0.0;
    QColor m_accent = QColor("#3b82f6");
    QVariantAnimation* m_anim = nullptr;
};

class DesktopAppIcon : public QWidget {
public:
    std::function<void()> onClicked;
    std::function<void(bool)> onSelectToggle;
    std::function<void(const QPoint&)> onDropped;
    std::function<void(const QPoint&)> onContextMenu;

    DesktopAppIcon(QString itemKey, QString label, QWidget* parent = nullptr,
                   QString iconKind = "", QString badgeText = "", QString customColor = "")
        : QWidget(parent),
          m_key(std::move(itemKey)),
          m_label(std::move(label)),
          m_iconKind(iconKind.isEmpty() ? m_key : std::move(iconKind)),
          m_badge(std::move(badgeText).toUpper()),
          m_customColor(std::move(customColor)) {
        setFixedSize(96, 92);
        setCursor(Qt::PointingHandCursor);
        setAutoFillBackground(false);

        m_marqueeTimer = new QTimer(this);
        m_marqueeTimer->setInterval(25);
        connect(m_marqueeTimer, &QTimer::timeout, this, [this]() {
            if (!m_isHovered) { m_marqueeTimer->stop(); return; }
            ++m_marqueeOffset;
            update();
        });
    }

    QString key() const { return m_key; }
    QString label() const { return m_label; }
    bool isFileItem() const { return m_key.startsWith("file:"); }
    bool isSelected() const { return m_selected; }

    void setSelected(bool selected) {
        if (m_selected == selected) return;
        m_selected = selected;
        update();
    }

    void setDraggable(bool draggable) { m_draggable = draggable; }

    void setCustomIconPath(const QString& iconPath) {
        m_customIconPath = iconPath;
        m_customIconPixmap = QPixmap();
        if (!iconPath.isEmpty() && QFileInfo::exists(iconPath)) {
            QPixmap pm(iconPath);
            if (pm.isNull()) pm = QIcon(iconPath).pixmap(128, 128);
            if (!pm.isNull()) {
                m_customIconPixmap = pm.scaled(128, 128, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            }
        }
        update();
    }

    void updateAppearance(int sizePx, const QString& accentHex, bool darkMode) {
        m_sizePx = sizePx;
        m_accent = QColor(accentHex);
        m_dark = darkMode;
        setFixedSize(sizePx, qRound(sizePx * 0.96));
        update();
    }

protected:
    void enterEvent(QEnterEvent*) override {
        m_isHovered = true;
        m_marqueeOffset = 0;
        if (m_marqueeTimer) m_marqueeTimer->start();
        update();
    }

    void leaveEvent(QEvent*) override {
        m_isHovered = false;
        if (m_marqueeTimer) m_marqueeTimer->stop();
        m_marqueeOffset = 0;
        update();
    }

    void hideEvent(QHideEvent* e) override {
        m_isHovered = false;
        if (m_marqueeTimer) m_marqueeTimer->stop();
        QWidget::hideEvent(e);
    }

    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() == Qt::LeftButton) {
            m_pressed = true;
            m_dragging = false;
            m_pressGlobal = e->globalPosition().toPoint();
            m_startPos = pos();
            update();
            e->accept();
        }
    }

    void mouseMoveEvent(QMouseEvent* e) override {
        if (m_pressed && m_draggable && (e->buttons() & Qt::LeftButton)) {
            QPoint d = e->globalPosition().toPoint() - m_pressGlobal;
            if (!m_dragging && d.manhattanLength() >= 6) {
                m_dragging = true;
                setCursor(Qt::ClosedHandCursor);
                raise();
            }
            if (m_dragging) {
                QPoint next = m_startPos + d;
                if (QWidget* p = parentWidget()) {
                    next.setX(qBound(8, next.x(), qMax(8, p->width() - width() - 8)));
                    next.setY(qBound(8, next.y(), qMax(8, p->height() - height() - 8)));
                }
                move(next);
            }
            e->accept();
        }
    }

    void mouseReleaseEvent(QMouseEvent* e) override {
        if (m_pressed && e->button() == Qt::LeftButton) {
            bool wasDrag = m_dragging;
            m_pressed = false;
            m_dragging = false;
            setCursor(Qt::PointingHandCursor);
            update();

            if (wasDrag) {
                if (onDropped) onDropped(pos());
            } else if (rect().contains(e->position().toPoint())) {
                if ((e->modifiers() & Qt::ControlModifier) && onSelectToggle) {
                    onSelectToggle(true);
                } else if (onClicked) {
                    onClicked();
                }
            }
            e->accept();
        }
    }

    void contextMenuEvent(QContextMenuEvent* e) override {
        if (onContextMenu) {
            onContextMenu(e->globalPos());
            e->accept();
        }
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);

        qreal s = m_sizePx / 98.0;
        qreal lift = (m_dragging ? -4.0 : (m_pressed ? 1.0 : (m_isHovered ? -2.0 : 0.0))) * s;

        if (m_selected || m_isHovered || m_dragging) {
            QPainterPath bg;
            bg.addRoundedRect(QRectF(rect()).adjusted(2, 2, -2, -2), 10.0 * s, 10.0 * s);
            QColor fill;
            QColor border;
            if (m_selected) {
                fill = QColor(m_accent.red(), m_accent.green(), m_accent.blue(), m_dark ? 62 : 42);
                border = QColor(m_accent.red(), m_accent.green(), m_accent.blue(), 205);
            } else {
                fill = m_dark ? QColor(255, 255, 255, m_dragging ? 26 : 16)
                              : QColor(24, 24, 27, m_dragging ? 22 : 12);
                border = QColor(m_accent.red(), m_accent.green(), m_accent.blue(), 110);
            }
            p.fillPath(bg, fill);
            p.setPen(QPen(border, m_selected ? 1.3 : 1.0));
            p.drawPath(bg);
        }

        p.save();
        p.translate(width() / 2.0, (34.0 * s) + lift);
        p.scale(s, s);
        if (!m_customIconPixmap.isNull()) {
            p.setRenderHint(QPainter::SmoothPixmapTransform, true);
            QSizeF sz = m_customIconPixmap.size();
            sz.scale(QSizeF(48.0, 48.0), Qt::KeepAspectRatio);
            QRectF dr(-sz.width() / 2.0, -sz.height() / 2.0, sz.width(), sz.height());
            p.drawPixmap(dr.toRect(), m_customIconPixmap);
        } else {
            QString bdg = m_badge.isEmpty() ? m_label.left(3).toUpper() : m_badge;
            OSIcons::draw(p, m_iconKind, m_dark, m_accent, m_isHovered, bdg, m_customColor);
        }
        p.restore();

        QFont f = font();
        f.setPointSize(qMax(8, qRound(9 * s)));
        f.setWeight((m_isHovered || m_dragging) ? QFont::DemiBold : QFont::Medium);
        p.setFont(f);

        qreal labelTop = 66.0 * s;
        QRectF inner(4.0, labelTop, width() - 8.0, height() - labelTop);
        int textW = p.fontMetrics().horizontalAdvance(m_label);
        int availW = qRound(inner.width());

        if (m_isHovered && textW <= availW && m_marqueeTimer && m_marqueeTimer->isActive()) {
            m_marqueeTimer->stop();
        }

        auto drawTxt = [&](const QColor& col, qreal dx, qreal dy) {
            p.setPen(col);
            QRectF r = inner.translated(dx, dy);
            if (m_isHovered && textW > availW) {
                int maxShift = textW - availW + 8;
                int pause = 18;
                int cycle = pause + maxShift + pause;
                int pos = m_marqueeOffset % qMax(1, cycle);
                int shift = (pos > pause) ? qMin(pos - pause, maxShift) : 0;
                p.save();
                p.setClipRect(r);
                p.drawText(QRectF(r.left() - shift, r.top(), textW + 16, r.height()),
                           Qt::AlignVCenter | Qt::AlignLeft, m_label);
                p.restore();
            } else {
                p.drawText(r, Qt::AlignCenter, p.fontMetrics().elidedText(m_label, Qt::ElideRight, availW));
            }
        };

        if (m_dark) {
            drawTxt(QColor(0, 0, 0, 200), 0.0, 1.4);
            drawTxt(QColor(0, 0, 0, 125), 0.7, 0.7);
            drawTxt(QColor("#ffffff"), 0.0, 0.0);
        } else {
            drawTxt(QColor(255, 255, 255, 205), 0.0, 1.0);
            drawTxt(QColor(255, 255, 255, 155), 0.0, -0.8);
            drawTxt(QColor("#18181b"), 0.0, 0.0);
        }
    }

private:
    QString m_key;
    QString m_label;
    QString m_iconKind;
    QString m_badge;
    QString m_customColor;
    QString m_customIconPath;
    QPixmap m_customIconPixmap;
    int m_sizePx = 96;
    bool m_dark = true;
    bool m_draggable = true;
    QColor m_accent = QColor("#3b82f6");
    bool m_selected = false;
    bool m_isHovered = false;
    bool m_pressed = false;
    bool m_dragging = false;
    QPoint m_pressGlobal;
    QPoint m_startPos;
    QTimer* m_marqueeTimer = nullptr;
    int m_marqueeOffset = 0;
};

namespace OSPath {

inline QString realHome() {
    return QDir::cleanPath(QStandardPaths::writableLocation(QStandardPaths::HomeLocation));
}

inline void ensureVirtualRootLayout(const QString& root) {
    QDir dir(root);
    for (const QString& sub : QStringList{".", "Desktop", "Documents", "Downloads", "Apps", "bin", "etc", "tmp", ".os_etc"}) {
        dir.mkpath(sub);
    }

    auto linkMissing = [&](const QString& rel, const QString& targetRel) {
        QString lp = dir.filePath(rel);
        if (QFileInfo::exists(lp) || QFileInfo(lp).isSymLink()) return;
        QString realTgt = QDir::cleanPath(QDir(QFileInfo(lp).absolutePath()).filePath(targetRel));
        if (QFileInfo::exists(realTgt)) QFile::link(targetRel, lp);
    };

    linkMissing("etc/os-release", "../.os_etc/os-release");
    linkMissing("etc/hostname", "../.os_etc/hostname");
    linkMissing("etc/username", "../.os_etc/username");
    linkMissing("etc/config.json", "../config.json");
    linkMissing("etc/terminal_config.json", "../terminal_config.json");
}

inline QString sandboxRoot() {
    QString root = QDir(realHome()).filePath("TOS_Space");
    static bool init = false;
    if (!init || !QDir(root).exists()) {
        ensureVirtualRootLayout(root);
        init = true;
    }
    return QDir::cleanPath(QFileInfo(root).absoluteFilePath());
}

inline QString activeHome(bool sandboxMode) {
    return sandboxMode ? sandboxRoot() : realHome();
}

inline bool& globalSandboxMode() {
    static bool enabled = false;
    return enabled;
}

inline bool isInsideSandbox(const QString& path) {
    QString root = sandboxRoot();
    QString target = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    return target == root || target.startsWith(root + "/");
}

inline QString toVirtual(const QString& realPath, bool sandboxMode = false) {
    QString clean = QDir::cleanPath(realPath);
    if (!sandboxMode) return clean;
    QString home = activeHome(true);
    if (clean == home) return "/";
    if (clean.startsWith(home + "/")) return clean.mid(home.length());
    return clean;
}

inline QString fromVirtual(const QString& inputPath, bool sandboxMode = false) {
    QString p = inputPath.trimmed();
    QString home = activeHome(sandboxMode);
    if (p == "~") return home;
    if (p.startsWith("~/")) return home + p.mid(1);
    if (sandboxMode) {
        if (p == "/tos_space" || p == "/tos_space/") return home;
        if (p.startsWith("/tos_space/")) return home + p.mid(10);
        if (p == "/") return home;
        if (p.startsWith("/") && p != home && !p.startsWith(home + "/")) {
            return QDir::cleanPath(home + p);
        }
    }
    return p;
}

inline QString toTosSpacePath(const QString& realPath) {
    if (realPath.trimmed().isEmpty()) return realPath;
    QString clean = QDir::cleanPath(QFileInfo(realPath).absoluteFilePath());
    QString sb = sandboxRoot();
    if (clean == sb) return "/";
    if (clean.startsWith(sb + "/")) return clean.mid(sb.length());
    return realPath;
}

inline QString fromTosSpacePath(const QString& path) {
    QString p = path.trimmed();
    QString sb = sandboxRoot();
    if (p.isEmpty() || p == sb || p.startsWith(sb + "/")) return p;
    if (p == "/tos_space" || p == "/tos_space/") return sb;
    if (p.startsWith("/tos_space/")) return sb + p.mid(10);
    if (p == "/home/tos_space" || p == "/home/tos_space/") return sb;
    if (p.startsWith("/home/tos_space/")) return sb + p.mid(15);
    if (globalSandboxMode() && p.startsWith("/")) {
        QString cand = QDir::cleanPath(sb + p);
        if (QFileInfo::exists(cand) || !QFileInfo::exists(p)) return cand;
    }
    return p;
}

inline QString cleanKernelString() {
    QString kt = QSysInfo::kernelType();
    if (!kt.isEmpty()) kt[0] = kt[0].toUpper();
    else kt = "Linux";
    QString kv = QSysInfo::kernelVersion().section('-', 0, 0).section('+', 0, 0).trimmed();
    return kv.isEmpty() ? kt : (kt + " " + kv);
}

}

struct OSAccount {
    QString username;
    QString displayName;
    QString passwordHash;
    QString role = "Admin";
    QString avatarColor = "#10b981";
    QString avatarPath;

    bool hasPassword() const { return !passwordHash.isEmpty(); }

    QString initials() const {
        QString src = displayName.trimmed().isEmpty() ? username.trimmed() : displayName.trimmed();
        if (src.isEmpty()) return "U";
        QStringList parts = src.split(' ', Qt::SkipEmptyParts);
        if (parts.size() >= 2) return (parts[0].left(1) + parts[1].left(1)).toUpper();
        return src.left(2).toUpper();
    }
};

struct AccountStore {
    QVector<OSAccount> accounts;
    QString activeUsername;
    bool requireLoginOnBoot = true;

    static QString filePath() {
        return QDir(OSPath::sandboxRoot()).filePath("accounts.json");
    }

    static QString hashPassword(const QString& username, const QString& rawPassword) {
        if (rawPassword.isEmpty()) return {};
        QByteArray data = ("tos_auth_v1:" + username.toLower() + ":" + rawPassword).toUtf8();
        return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
    }

    static bool verifyPassword(const OSAccount& acc, const QString& rawPassword) {
        if (!acc.hasPassword()) return true;
        QByteArray a = acc.passwordHash.toUtf8();
        QByteArray b = hashPassword(acc.username, rawPassword).toUtf8();
        if (a.size() != b.size()) return false;
        unsigned char diff = 0;
        for (int i = 0; i < a.size(); ++i) diff |= static_cast<unsigned char>(a[i] ^ b[i]);
        return diff == 0;
    }

    int indexOf(const QString& username) const {
        for (int i = 0; i < accounts.size(); ++i) {
            if (accounts[i].username.compare(username, Qt::CaseInsensitive) == 0) return i;
        }
        return -1;
    }

    OSAccount activeAccount() const {
        int idx = indexOf(activeUsername);
        if (idx >= 0) return accounts[idx];
        if (!accounts.isEmpty()) return accounts.first();
        return OSAccount{"user", "T OS User", "", "Admin", "#10b981"};
    }

    void ensureDefault() {
        if (accounts.isEmpty()) {
            QString u = qEnvironmentVariable("USER", "user").trimmed();
            if (u.isEmpty()) u = "user";
            OSAccount def;
            def.username = u;
            def.displayName = u.left(1).toUpper() + u.mid(1);
            def.role = "Admin";
            def.avatarColor = "#10b981";
            accounts.push_back(def);
            activeUsername = def.username;
        } else if (indexOf(activeUsername) < 0) {
            activeUsername = accounts.first().username;
        }
    }

    void load() {
        accounts.clear();
        QFile f(filePath());
        if (f.open(QIODevice::ReadOnly)) {
            QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
            requireLoginOnBoot = root.value("requireLoginOnBoot").toBool(true);
            activeUsername = root.value("activeUsername").toString();
            for (const auto& v : root.value("accounts").toArray()) {
                QJsonObject o = v.toObject();
                QString u = o.value("username").toString().trimmed();
                if (u.isEmpty()) continue;
                OSAccount a;
                a.username = u;
                a.displayName = o.value("displayName").toString(u);
                a.passwordHash = o.value("passwordHash").toString();
                a.role = o.value("role").toString("Standard");
                a.avatarColor = o.value("avatarColor").toString("#3b82f6");
                a.avatarPath = o.value("avatarPath").toString();
                accounts.push_back(a);
            }
        }
        ensureDefault();
        if (!QFileInfo::exists(filePath())) save();
    }

    void save() const {
        QFile f(filePath());
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
        QJsonObject root;
        root["requireLoginOnBoot"] = requireLoginOnBoot;
        root["activeUsername"] = activeUsername;
        QJsonArray arr;
        for (const auto& a : accounts) {
            QJsonObject o;
            o["username"] = a.username;
            o["displayName"] = a.displayName;
            o["passwordHash"] = a.passwordHash;
            o["role"] = a.role;
            o["avatarColor"] = a.avatarColor;
            o["avatarPath"] = a.avatarPath;
            arr.append(o);
        }
        root["accounts"] = arr;
        f.write(QJsonDocument(root).toJson());
    }
};

namespace OSClipboard {

inline void copyPaths(const QStringList& paths, bool cut = false) {
    QList<QUrl> urls;
    for (const QString& p : paths) {
        QFileInfo fi(p);
        if (fi.exists()) urls.append(QUrl::fromLocalFile(fi.absoluteFilePath()));
    }
    if (urls.isEmpty()) return;
    auto* mime = new QMimeData();
    mime->setUrls(urls);
    mime->setData("application/x-tos-cut", cut ? QByteArray("1") : QByteArray("0"));
    QApplication::clipboard()->setMimeData(mime);
}

inline void copyPath(const QString& path, bool cut = false) {
    copyPaths({path}, cut);
}

inline bool hasFiles() {
    const QMimeData* mime = QApplication::clipboard()->mimeData();
    if (!mime || !mime->hasUrls()) return false;
    for (const QUrl& u : mime->urls()) {
        if (u.isLocalFile() && QFileInfo::exists(u.toLocalFile())) return true;
    }
    return false;
}

inline bool isCut() {
    const QMimeData* mime = QApplication::clipboard()->mimeData();
    return mime && mime->data("application/x-tos-cut") == "1";
}

inline QString uniqueDestPath(const QString& destDir, const QString& fileName) {
    QDir dir(destDir);
    QString cand = dir.filePath(fileName);
    if (!QFileInfo::exists(cand)) return cand;

    QFileInfo fi(fileName);
    QString base = fi.completeBaseName();
    QString ext = fi.suffix();
    if (base.isEmpty()) { base = fileName; ext.clear(); }

    for (int n = 1; n < 1000; ++n) {
        QString suf = (n == 1) ? " (copy)" : QString(" (copy %1)").arg(n);
        QString name = ext.isEmpty() ? (base + suf) : (base + suf + "." + ext);
        cand = dir.filePath(name);
        if (!QFileInfo::exists(cand)) return cand;
    }
    return dir.filePath(fileName + "_copy");
}

inline bool copyRecursively(const QString& src, const QString& dst) {
    QFileInfo si(src);
    if (!si.isDir()) return QFile::copy(src, dst);
    QDir dd(dst);
    if (!dd.exists() && !QDir().mkpath(dst)) return false;
    QDir sd(src);
    for (const QFileInfo& e : sd.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden)) {
        if (!copyRecursively(e.absoluteFilePath(), dd.filePath(e.fileName()))) return false;
    }
    return true;
}

inline int pasteInto(const QString& destDir, bool sandboxMode, QString* errOut = nullptr) {
    QString dstRoot = QDir::cleanPath(QFileInfo(destDir).absoluteFilePath());
    if (sandboxMode && !OSPath::isInsideSandbox(dstRoot)) {
        if (errOut) *errOut = "Cannot paste outside sandbox.";
        return 0;
    }
    const QMimeData* mime = QApplication::clipboard()->mimeData();
    if (!mime || !mime->hasUrls()) return 0;

    bool cut = (mime->data("application/x-tos-cut") == "1");
    int count = 0;

    for (const QUrl& u : mime->urls()) {
        if (!u.isLocalFile()) continue;
        QString src = QDir::cleanPath(u.toLocalFile());
        QFileInfo si(src);
        if (!si.exists()) continue;

        if (si.isDir() && (dstRoot == src || dstRoot.startsWith(src + "/"))) {
            if (errOut) *errOut = "Cannot paste a folder into itself.";
            continue;
        }

        QString dst = uniqueDestPath(dstRoot, si.fileName());
        if (cut) {
            if (QFile::rename(src, dst)) {
                ++count;
            } else if (copyRecursively(src, dst)) {
                if (si.isDir()) QDir(src).removeRecursively();
                else QFile::remove(src);
                ++count;
            } else if (errOut) {
                *errOut = "Failed to move '" + sanitizeSingleLine(si.fileName(), 48) + "'.";
            }
        } else if (copyRecursively(src, dst)) {
            ++count;
        } else if (errOut) {
            *errOut = "Failed to copy '" + sanitizeSingleLine(si.fileName(), 48) + "'.";
        }
    }

    if (cut && count > 0) QApplication::clipboard()->clear();
    return count;
}

}

inline QIcon makeDialogNavIcon(const QString& kind, const QColor& fg) {
    QPixmap pm(16, 16);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(QPen(fg, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));

    if (kind == "back") {
        p.drawLine(QPointF(12.5, 8.0), QPointF(3.5, 8.0));
        p.drawLine(QPointF(7.5, 4.0), QPointF(3.5, 8.0));
        p.drawLine(QPointF(7.5, 12.0), QPointF(3.5, 8.0));
    } else if (kind == "forward") {
        p.drawLine(QPointF(3.5, 8.0), QPointF(12.5, 8.0));
        p.drawLine(QPointF(8.5, 4.0), QPointF(12.5, 8.0));
        p.drawLine(QPointF(8.5, 12.0), QPointF(12.5, 8.0));
    } else if (kind == "up") {
        p.drawLine(QPointF(8.0, 12.5), QPointF(8.0, 3.5));
        p.drawLine(QPointF(4.0, 7.5), QPointF(8.0, 3.5));
        p.drawLine(QPointF(12.0, 7.5), QPointF(8.0, 3.5));
    } else if (kind == "newfolder") {
        QPainterPath fp;
        fp.moveTo(2.0, 4.0);
        fp.lineTo(6.5, 4.0);
        fp.lineTo(8.0, 5.8);
        fp.lineTo(14.0, 5.8);
        fp.lineTo(14.0, 12.5);
        fp.lineTo(2.0, 12.5);
        fp.closeSubpath();
        p.drawPath(fp);
        p.drawLine(QPointF(8.0, 7.5), QPointF(8.0, 10.8));
        p.drawLine(QPointF(6.3, 9.2), QPointF(9.7, 9.2));
    } else if (kind == "list") {
        p.drawLine(QPointF(3.0, 4.5), QPointF(13.0, 4.5));
        p.drawLine(QPointF(3.0, 8.0), QPointF(13.0, 8.0));
        p.drawLine(QPointF(3.0, 11.5), QPointF(13.0, 11.5));
    } else if (kind == "detail") {
        p.drawRect(QRectF(2.5, 3.5, 11.0, 9.0));
        p.drawLine(QPointF(2.5, 6.5), QPointF(13.5, 6.5));
        p.drawLine(QPointF(7.5, 6.5), QPointF(7.5, 12.5));
    }
    return QIcon(pm);
}

inline QLayout* findLayoutContainingWidget(QLayout* root, QWidget* target) {
    if (!root || !target) return nullptr;
    for (int i = 0; i < root->count(); ++i) {
        QLayoutItem* it = root->itemAt(i);
        if (!it) continue;
        if (it->widget() == target) return root;
        if (QLayout* ch = it->layout()) {
            if (QLayout* hit = findLayoutContainingWidget(ch, target)) return hit;
        }
    }
    return nullptr;
}

inline void applyFileDialogSandbox(QFileDialog* dlg, bool sandboxMode) {
    if (!dlg || !sandboxMode) return;
    QString sb = OSPath::sandboxRoot();

    QList<QUrl> urls;
    urls << QUrl::fromLocalFile(sb);
    for (const QString& sub : QStringList{"Desktop", "Documents", "Downloads", "Apps"}) {
        QString p = QDir(sb).filePath(sub);
        QDir().mkpath(p);
        urls << QUrl::fromLocalFile(p);
    }
    dlg->setSidebarUrls(urls);

    auto toLabel = [sb](const QString& realPath) -> QString {
        QString clean = QDir::cleanPath(QFileInfo(realPath).absoluteFilePath());
        if (clean == sb) return "/tos_space";
        if (clean.startsWith(sb + "/")) return "/tos_space" + clean.mid(sb.length());
        return "/tos_space";
    };

    QComboBox* combo = dlg->findChild<QComboBox*>("tosLookInCombo");
    if (!combo) {
        if (auto* orig = dlg->findChild<QComboBox*>("lookInCombo")) {
            QLayout* lay = findLayoutContainingWidget(dlg->layout(), orig);
            if (auto* box = qobject_cast<QBoxLayout*>(lay)) {
                int idx = box->indexOf(orig);
                if (idx >= 0) {
                    orig->hide();
                    combo = new QComboBox(dlg);
                    combo->setObjectName("tosLookInCombo");
                    combo->setSizePolicy(orig->sizePolicy());
                    box->insertWidget(idx, combo, 1);
                }
            } else if (auto* grid = qobject_cast<QGridLayout*>(lay)) {
                int idx = grid->indexOf(orig);
                if (idx >= 0) {
                    int r = 0, c = 0, rs = 1, cs = 1;
                    grid->getItemPosition(idx, &r, &c, &rs, &cs);
                    orig->hide();
                    combo = new QComboBox(dlg);
                    combo->setObjectName("tosLookInCombo");
                    combo->setSizePolicy(orig->sizePolicy());
                    grid->addWidget(combo, r, c, rs, cs);
                }
            }
            if (combo) {
                QObject::connect(combo, QOverload<int>::of(&QComboBox::activated), dlg,
                                 [dlg, combo, sb](int i) {
                    QString tgt = combo->itemData(i).toString();
                    dlg->setDirectory((!tgt.isEmpty() && OSPath::isInsideSandbox(tgt)) ? tgt : sb);
                });
            }
        }
    }

    auto syncUi = [dlg, sb, combo, toLabel](const QString& dirPath) {
        QString clean = QDir::cleanPath(QFileInfo(dirPath).absoluteFilePath());
        if (!OSPath::isInsideSandbox(clean)) clean = sb;
        if (auto* up = dlg->findChild<QToolButton*>("toParentButton")) {
            up->setEnabled(clean != sb && clean.startsWith(sb + "/"));
        }
        if (!combo) return;

        combo->blockSignals(true);
        combo->clear();
        QStringList paths;
        paths << sb;
        if (clean != sb && clean.startsWith(sb + "/")) {
            QString acc = sb;
            for (const QString& part : clean.mid(sb.length() + 1).split('/', Qt::SkipEmptyParts)) {
                acc = QDir(acc).filePath(part);
                if (!paths.contains(acc)) paths << acc;
            }
        }
        for (const QString& sub : QStringList{"Desktop", "Documents", "Downloads", "Apps"}) {
            QString p = QDir::cleanPath(QDir(sb).filePath(sub));
            if (!paths.contains(p)) paths << p;
        }
        int active = 0;
        for (int i = 0; i < paths.size(); ++i) {
            combo->addItem(toLabel(paths[i]), paths[i]);
            if (paths[i] == clean) active = i;
        }
        combo->setCurrentIndex(active);
        combo->blockSignals(false);
    };

    QString cur = QDir::cleanPath(dlg->directory().absolutePath());
    if (!OSPath::isInsideSandbox(cur)) {
        dlg->setDirectory(sb);
        cur = sb;
    }
    syncUi(cur);

    if (!dlg->property("tos_sandbox_bound").toBool()) {
        dlg->setProperty("tos_sandbox_bound", true);
        QObject::connect(dlg, &QFileDialog::directoryEntered, dlg, [dlg, sb, syncUi](const QString& dir) {
            if (!OSPath::isInsideSandbox(dir)) {
                dlg->setDirectory(sb);
                syncUi(sb);
            } else {
                syncUi(dir);
            }
        });
    }
}

inline void fixFileDialog(QFileDialog* dlg, bool darkMode) {
    if (!dlg) return;
    dlg->setAutoFillBackground(true);
    QColor fg = darkMode ? QColor("#f4f4f5") : QColor("#18181b");
    QString bg = darkMode ? "#2d2d36" : "#f0f0f3";
    QString bd = darkMode ? "#3f3f46" : "#d4d4d8";
    QString hv = darkMode ? "#3b3b46" : "#e4e4e7";
    QString css = QString(
        "QToolButton { background-color: %1; border: 1px solid %2; border-radius: 5px; padding: 3px; }"
        "QToolButton:hover { background-color: %3; }").arg(bg, bd, hv);

    const QList<QPair<QString, QString>> btns = {
        {"backButton", "back"}, {"forwardButton", "forward"},
        {"toParentButton", "up"}, {"newFolderButton", "newfolder"},
        {"listModeButton", "list"}, {"detailModeButton", "detail"}
    };
    for (const auto& pair : btns) {
        if (auto* tb = dlg->findChild<QToolButton*>(pair.first)) {
            tb->setIcon(makeDialogNavIcon(pair.second, fg));
            tb->setIconSize(QSize(15, 15));
            tb->setFixedSize(28, 26);
            tb->setStyleSheet(css);
        }
    }
}

inline QRect resolveDialogScreenBounds(QDialog* dlg) {
    QScreen* scr = (dlg && dlg->screen()) ? dlg->screen() : QGuiApplication::primaryScreen();
    return scr ? scr->availableGeometry() : QRect(0, 0, 1280, 720);
}

inline QWidget* findMainDesktopWindow(QDialog* exclude = nullptr) {
    for (QWidget* top : QApplication::topLevelWidgets()) {
        if (!top || top == exclude || !top->isVisible()) continue;
        if (qobject_cast<QMainWindow*>(top)) return top;
    }
    return nullptr;
}

inline void fitMessageBoxGeometry(QMessageBox* mb, int capW, int capH) {
    if (!mb) return;
    int textW = qBound(240, capW - 120, 440);
    auto fitLabel = [&](QLabel* lbl, int maxH) {
        if (!lbl || lbl->text().isEmpty()) return;
        lbl->setTextFormat(Qt::PlainText);
        lbl->setWordWrap(true);
        lbl->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::MinimumExpanding);
        QFontMetrics fm(lbl->font());
        QRect br = fm.boundingRect(QRect(0, 0, textW, 8000), Qt::TextWordWrap | Qt::AlignLeft, lbl->text());
        int wantW = qBound(200, br.width() + 18, textW);
        int wantH = qBound(fm.height() + 8, br.height() + 14, maxH);
        lbl->setMinimumWidth(wantW);
        lbl->setMaximumWidth(textW);
        lbl->setMinimumHeight(wantH);
        lbl->setMaximumHeight(maxH);
        lbl->updateGeometry();
    };
    if (auto* lbl = mb->findChild<QLabel*>("qt_msgbox_label")) {
        lbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
        fitLabel(lbl, qMax(80, capH - 110));
    }
    if (auto* info = mb->findChild<QLabel*>("qt_msgbox_informativelabel")) {
        fitLabel(info, qMax(60, capH - 140));
    }
    mb->setMinimumSize(0, 0);
    mb->setMaximumSize(capW, capH);
    if (QLayout* lay = mb->layout()) {
        lay->setSizeConstraint(QLayout::SetDefaultConstraint);
        lay->invalidate();
        lay->activate();
    }
    QSize sh = mb->sizeHint();
    mb->resize(qBound(320, sh.width() + 16, capW), qBound(132, sh.height() + 14, capH));
}

inline void hardenPopupDialog(QDialog* dlg) {
    if (!dlg || dlg->property("tos_hardened").toBool()) return;
    dlg->setProperty("tos_hardened", true);

    QRect scr = resolveDialogScreenBounds(dlg);
    int capW = qBound(320, qMin(560, scr.width() - 48), scr.width());
    int capH = qBound(160, qMin(420, scr.height() - 64), scr.height());

    if (!dlg->windowTitle().isEmpty()) {
        dlg->setWindowTitle(sanitizeSingleLine(dlg->windowTitle(), 64));
    }

    if (auto* mb = qobject_cast<QMessageBox*>(dlg)) {
        mb->setTextFormat(Qt::PlainText);
        mb->setText(clampDialogText(mb->text(), 480, 12, 56));
        if (!mb->informativeText().isEmpty()) {
            mb->setInformativeText(clampDialogText(mb->informativeText(), 280, 6, 56));
        }
        if (mb->standardButtons() & QMessageBox::No) {
            if (!mb->defaultButton()) mb->setDefaultButton(QMessageBox::No);
            mb->setEscapeButton(QMessageBox::No);
        } else if (mb->standardButtons() & QMessageBox::Cancel) {
            if (!mb->defaultButton()) mb->setDefaultButton(QMessageBox::Cancel);
            mb->setEscapeButton(QMessageBox::Cancel);
        }
        for (auto* btn : mb->findChildren<QPushButton*>()) {
            btn->setCursor(Qt::PointingHandCursor);
        }
        fitMessageBoxGeometry(mb, capW, capH);
    } else if (auto* id = qobject_cast<QInputDialog*>(dlg)) {
        for (auto* lbl : id->findChildren<QLabel*>()) {
            lbl->setTextFormat(Qt::PlainText);
            lbl->setWordWrap(true);
            lbl->setText(clampDialogText(lbl->text(), 260, 6, 52));
            lbl->setMaximumWidth(qMax(200, capW - 48));
            lbl->setMaximumHeight(160);
        }
        id->setMinimumSize(0, 0);
        id->setMaximumSize(capW, capH);
        if (QLayout* lay = id->layout()) {
            lay->invalidate();
            lay->activate();
        }
        id->adjustSize();
    }
}

inline void centerAndClampDialog(QDialog* dlg) {
    if (!dlg) return;
    QRect scr = resolveDialogScreenBounds(dlg);
    QRect ref = scr;

    QWidget* anchor = nullptr;
    if (dlg->parentWidget()) {
        QWidget* pw = dlg->parentWidget()->window();
        if (pw && pw != dlg && pw->isVisible()) anchor = pw;
    }
    if (!anchor) anchor = findMainDesktopWindow(dlg);
    if (anchor) ref = anchor->frameGeometry();

    int maxW = qMax(240, scr.width() - 32);
    int maxH = qMax(140, scr.height() - 32);
    if (dlg->width() > maxW || dlg->height() > maxH) {
        dlg->resize(qMin(dlg->width(), maxW), qMin(dlg->height(), maxH));
    }

    int w = qMax(1, dlg->width());
    int h = qMax(1, dlg->height());
    int x = ref.x() + (ref.width() - w) / 2;
    int y = ref.y() + (ref.height() - h) / 2;

    int minX = scr.left() + 12;
    int maxX = qMax(minX, scr.right() - w - 12);
    int minY = scr.top() + 12;
    int maxY = qMax(minY, scr.bottom() - h - 12);

    dlg->move(qBound(minX, x, maxX), qBound(minY, y, maxY));
    dlg->raise();
    dlg->activateWindow();
}

class DialogDragFilter : public QObject {
public:
    explicit DialogDragFilter(QObject* parent = nullptr) : QObject(parent) {}

protected:
    bool eventFilter(QObject* obj, QEvent* ev) override {
        if (ev->type() == QEvent::Show) {
            if (auto* fd = qobject_cast<QFileDialog*>(obj)) {
                bool dark = qApp->palette().color(QPalette::Window).lightness() < 128;
                fixFileDialog(fd, dark);
                applyFileDialogSandbox(fd, OSPath::globalSandboxMode());
            }
            if (auto* dlg = qobject_cast<QDialog*>(obj)) {
                hardenPopupDialog(dlg);
                centerAndClampDialog(dlg);
                QPointer<QDialog> safeDlg(dlg);
                QTimer::singleShot(0, dlg, [safeDlg]() {
                    if (safeDlg && safeDlg->isVisible()) {
                        if (auto* mb = qobject_cast<QMessageBox*>(safeDlg.data())) {
                            QRect scr = resolveDialogScreenBounds(mb);
                            int capW = qBound(320, qMin(560, scr.width() - 48), scr.width());
                            int capH = qBound(160, qMin(420, scr.height() - 64), scr.height());
                            fitMessageBoxGeometry(mb, capW, capH);
                        }
                        centerAndClampDialog(safeDlg);
                    }
                });
            }
            return false;
        }
        if (ev->type() == QEvent::Hide) {
            if (auto* dlg = qobject_cast<QDialog*>(obj)) {
                if (m_activeDlg == dlg) m_activeDlg = nullptr;
                if (QWidget* mw = findMainDesktopWindow(dlg)) mw->activateWindow();
            }
            return false;
        }

        auto* w = qobject_cast<QWidget*>(obj);
        if (!w) return false;
        QDialog* dlg = qobject_cast<QDialog*>(w->window());
        if (!dlg) return false;

        bool canDrag = (w == dlg) ||
                       (qobject_cast<QLabel*>(w) != nullptr) ||
                       (qobject_cast<QFrame*>(w) != nullptr && !w->inherits("QAbstractScrollArea"));

        if (ev->type() == QEvent::MouseButtonPress) {
            auto* me = static_cast<QMouseEvent*>(ev);
            if (me->button() == Qt::LeftButton && canDrag) {
                m_activeDlg = dlg;
                m_dragOffset = me->globalPosition().toPoint() - dlg->frameGeometry().topLeft();
            }
        } else if (ev->type() == QEvent::MouseMove) {
            auto* me = static_cast<QMouseEvent*>(ev);
            if (m_activeDlg == dlg && (me->buttons() & Qt::LeftButton)) {
                QRect scr = resolveDialogScreenBounds(dlg);
                QPoint next = me->globalPosition().toPoint() - m_dragOffset;
                int minX = scr.left() + 8;
                int maxX = qMax(minX, scr.right() - dlg->width() - 8);
                int minY = scr.top() + 8;
                int maxY = qMax(minY, scr.bottom() - dlg->height() - 8);
                dlg->move(qBound(minX, next.x(), maxX), qBound(minY, next.y(), maxY));
                return true;
            }
        } else if (ev->type() == QEvent::MouseButtonRelease) {
            if (m_activeDlg == dlg) m_activeDlg = nullptr;
        }
        return false;
    }

private:
    QDialog* m_activeDlg = nullptr;
    QPoint m_dragOffset;
};

inline QString buildGlobalDialogStyle(const OSTheme& t) {
    OSPath::globalSandboxMode() = t.sandboxMode;
    QString bg      = t.darkMode ? "#18181d" : "#ffffff";
    QString surface = t.darkMode ? "#23232a" : "#f4f4f6";
    QString alt     = t.darkMode ? "#1e1e24" : "#fafafa";
    QString fg      = t.textPrimary();
    QString bd      = t.darkMode ? "#3f3f46" : "#d4d4dc";
    QString toolBg  = t.darkMode ? "#2d2d36" : "#efeff2";
    QString acc     = t.effectiveAccent();
    QString accFg   = t.accentButtonText();

    QString fontCss;
    if (!t.fontFamily.trimmed().isEmpty()) {
        QString fam = t.fontFamily;
        fam.replace("'", "");
        fontCss = QString("QWidget { font-family: '%1'; }").arg(fam);
    }

    return fontCss + QString(
        "QDialog, QFileDialog, QInputDialog, QMessageBox { background-color: %1; color: %4; border: 1px solid %5; }"
        "QFileDialog QWidget, QDialog QWidget { color: %4; }"
        "QDialog QLabel, QFileDialog QLabel, QInputDialog QLabel, QMessageBox QLabel { color: %4; background: transparent; }"
        "QFileDialog QTreeView, QFileDialog QListView, QFileDialog QTableView, "
        "QDialog QTreeView, QDialog QListView, QDialog QTableView { "
        "background-color: %2; alternate-background-color: %3; color: %4; border: 1px solid %5; "
        "selection-background-color: %7; selection-color: %8; }"
        "QFileDialog QHeaderView::section, QDialog QHeaderView::section { "
        "background-color: %1; color: %4; border: none; border-bottom: 1px solid %5; padding: 4px 6px; }"
        "QFileDialog QLineEdit, QFileDialog QComboBox, QInputDialog QLineEdit, QDialog QLineEdit, QDialog QComboBox { "
        "background-color: %2; color: %4; border: 1px solid %5; border-radius: 5px; padding: 4px 8px; }"
        "QComboBox QAbstractItemView { background-color: %2; color: %4; selection-background-color: %7; selection-color: %8; border: 1px solid %5; }"
        "QDialog QPushButton, QFileDialog QPushButton, QInputDialog QPushButton, QMessageBox QPushButton { "
        "background-color: %2; color: %4; border: 1px solid %5; border-radius: 6px; padding: 5px 14px; min-width: 64px; }"
        "QDialog QPushButton:hover, QFileDialog QPushButton:hover, QInputDialog QPushButton:hover, QMessageBox QPushButton:hover { "
        "background-color: %7; color: %8; border-color: %7; }"
        "QDialog QPushButton:focus, QMessageBox QPushButton:focus, QDialog QPushButton:default, QMessageBox QPushButton:default { "
        "border: 1.5px solid %7; }"
        "QFileDialog QToolButton, QDialog QToolButton { "
        "background-color: %6; color: %4; border: 1px solid %5; border-radius: 5px; padding: 3px; }"
        "QFileDialog QToolButton:hover, QDialog QToolButton:hover { background-color: %7; color: %8; border-color: %7; }"
        "QDialog QWidget#qt_msgbox_buttonbox, QDialogButtonBox { background: transparent; }")
        .arg(bg, surface, alt, fg, bd, toolBg, acc, accFg);
}

inline QString pickOpenFile(const OSTheme& theme, const QString& title,
                            const QString& startDir, const QString& filter) {
    OSPath::globalSandboxMode() = theme.sandboxMode;
    QString dir = startDir;
    if (theme.sandboxMode && (dir.isEmpty() || !OSPath::isInsideSandbox(dir))) {
        dir = OSPath::sandboxRoot();
    }

    QFileDialog dlg(QApplication::activeWindow(), title, dir, filter);
    dlg.setFileMode(QFileDialog::ExistingFile);
    dlg.setOption(QFileDialog::DontUseNativeDialog, true);
    dlg.setWindowFlags(Qt::Dialog | Qt::WindowTitleHint | Qt::WindowCloseButtonHint);
    dlg.setStyleSheet(buildGlobalDialogStyle(theme));
    fixFileDialog(&dlg, theme.darkMode);
    applyFileDialogSandbox(&dlg, theme.sandboxMode);

    if (dlg.exec() == QDialog::Accepted && !dlg.selectedFiles().isEmpty()) {
        return dlg.selectedFiles().first();
    }
    return {};
}
