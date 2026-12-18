#pragma once

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QColor>
#include <QContextMenuEvent>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPixmapCache>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QMainWindow>
#include <QPointer>
#include <QScreen>
#include <QDialog>
#include <QFrame>
#include <QBoxLayout>
#include <QGridLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QToolButton>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPalette>
#include <QPainterPath>
#include <QPixmap>
#include <QPolygonF>
#include <QStandardPaths>
#include <QString>
#include <QSysInfo>
#include <QTimeZone>
#include <QTimer>
#include <QUrl>
#include <QVariantAnimation>
#include <QWidget>
#include <QtMath>
#include <functional>

struct OSTheme {
    bool darkMode = true;
    bool glassEnabled = true;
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
        double hzFactor = (targetHz == 0 || targetHz >= 120) ? 0.78
                        : (targetHz >= 90 ? 0.88 : 1.0);
        return qMax(30, qRound(baseMs * animSpeed * hzFactor));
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
        QString timeFmt = use24HourClock
            ? (showSeconds ? "HH:mm:ss" : "HH:mm")
            : (showSeconds ? "hh:mm:ss AP" : "hh:mm AP");
        QString dFmt = dateFormat.isEmpty() ? "dd MMM yyyy" : dateFormat;
        return dt.toString(timeFmt) + "\n" + dt.toString(dFmt);
    }

    QString effectiveAccent() const {
        if (darkMode && accentHex.toLower() == "#18181b") {
            return "#f4f4f5";
        }
        return accentHex;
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
        if (darkMode) {
            return glassEnabled ? "rgba(28, 28, 33, 185)" : "#18181c";
        }
        return glassEnabled ? "rgba(255, 255, 255, 195)" : "#f8fafc";
    }

    QString surfaceElevated() const {
        if (darkMode) {
            return glassEnabled ? "rgba(38, 38, 45, 215)" : "#232329";
        }
        return glassEnabled ? "rgba(255, 255, 255, 230)" : "#ffffff";
    }

    QString borderHex() const {
        if (darkMode) {
            return glassEnabled ? "rgba(255, 255, 255, 26)" : "#2a2a32";
        }
        return glassEnabled ? "rgba(24, 24, 27, 24)" : "#e4e4e7";
    }

    QString hoverOverlay() const {
        return darkMode ? "rgba(255, 255, 255, 16)" : "rgba(24, 24, 27, 10)";
    }

    QColor taskbarTintColor() const {
        int alpha = qBound(30, qRound((taskbarOpacity / 100.0) * 255.0), 255);
        return darkMode ? QColor(14, 14, 18, alpha) : QColor(250, 250, 252, alpha);
    }
};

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
    if (appId.startsWith("tapp:")) return "tapp";
    if (appId.startsWith("plugin:")) return "plugin";
    if (appId == "script") return "tapp";
    return appId;
}

inline void draw(QPainter& p, const QString& rawKind, bool darkMode, const QColor& accent,
                 bool hovered = false, const QString& badge = "", const QString& customColor = "") {
    QString kind = normalizeKind(rawKind);
    QString bdg = badge.toUpper();

    if (kind == "file_manager" || kind == "file_folder") {
        QPainterPath folder;
        folder.moveTo(-26, -16);
        folder.quadTo(-26, -22, -20, -22);
        folder.lineTo(-6, -22);
        folder.lineTo(0, -15);
        folder.lineTo(20, -15);
        folder.quadTo(26, -15, 26, -9);
        folder.lineTo(26, 17);
        folder.quadTo(26, 23, 20, 23);
        folder.lineTo(-20, 23);
        folder.quadTo(-26, 23, -26, 17);
        folder.closeSubpath();

        QLinearGradient grad(0, -22, 0, 23);
        grad.setColorAt(0.0, QColor(darkMode ? "#473725" : "#ffffff"));
        grad.setColorAt(1.0, QColor(darkMode ? "#783f0f" : "#fef3c7"));
        p.setBrush(grad);
        p.setPen(QPen(hovered ? accent : QColor("#fbbf24"), 1.8));
        p.drawPath(folder);

        p.setPen(QPen(QColor(251, 191, 36, 175), 1.4));
        p.drawLine(QPointF(-23, -4), QPointF(23, -4));
    } else if (kind == "terminal") {
        QPainterPath hex;
        hex.moveTo(-16, -23); hex.lineTo(16, -23); hex.lineTo(26, -13);
        hex.lineTo(26, 13); hex.lineTo(16, 23); hex.lineTo(-16, 23);
        hex.lineTo(-26, 13); hex.lineTo(-26, -13); hex.closeSubpath();

        QLinearGradient grad(-26, -23, 26, 23);
        grad.setColorAt(0.0, QColor(darkMode ? "#323542" : "#ffffff"));
        grad.setColorAt(1.0, QColor(darkMode ? "#1d1f28" : "#f4f4f5"));
        p.setBrush(grad);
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
        QLinearGradient grad(-25, -22, 25, 22);
        grad.setColorAt(0.0, QColor(darkMode ? "#312e59" : "#ffffff"));
        grad.setColorAt(1.0, QColor(darkMode ? "#4338ca" : "#e0e7ff"));
        p.setBrush(grad);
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

        QLinearGradient grad(-22, -22, 22, 22);
        grad.setColorAt(0.0, QColor(darkMode ? "#402659" : "#ffffff"));
        grad.setColorAt(1.0, QColor(darkMode ? "#6b21a8" : "#f3e8ff"));
        p.setBrush(grad);
        p.setPen(QPen(hovered ? accent : QColor("#c084fc"), 1.8));
        p.drawPath(prism);

        QPolygonF playTri;
        playTri << QPointF(-5, -8) << QPointF(9, 0) << QPointF(-5, 8);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(darkMode ? "#f3e8ff" : "#9333ea"));
        p.drawPolygon(playTri);
    } else if (kind == "cleaner") {
        QPainterPath drop;
        drop.moveTo(0, -25);
        drop.cubicTo(16, -10, 24, 2, 20, 14);
        drop.cubicTo(16, 24, -16, 24, -20, 14);
        drop.cubicTo(-24, 2, -16, -10, 0, -25);
        drop.closeSubpath();

        QLinearGradient grad(0, -25, 0, 24);
        grad.setColorAt(0.0, QColor(darkMode ? "#223c36" : "#ffffff"));
        grad.setColorAt(1.0, QColor(darkMode ? "#047857" : "#d1fae5"));
        p.setBrush(grad);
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
        QLinearGradient grad(-25, -21, 25, 21);
        grad.setColorAt(0.0, QColor(darkMode ? "#263834" : "#ffffff"));
        grad.setColorAt(1.0, QColor(darkMode ? "#0d5c46" : "#d1fae5"));
        p.setBrush(grad);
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
            qreal angle = (2.0 * M_PI * i) / steps;
            qreal wave = qCos(teeth * angle);
            qreal r = 21.5 + 3.5 * qBound(-1.0, wave * 1.4, 1.0);
            QPointF pt(r * qCos(angle), r * qSin(angle));
            if (i == 0) gear.moveTo(pt);
            else gear.lineTo(pt);
        }
        gear.closeSubpath();

        QLinearGradient grad(0, -25, 0, 25);
        grad.setColorAt(0.0, QColor(darkMode ? "#2c3d52" : "#ffffff"));
        grad.setColorAt(1.0, QColor(darkMode ? "#0369a1" : "#e0f2fe"));
        p.setBrush(grad);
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
        QLinearGradient grad(-24, -22, 24, 22);
        grad.setColorAt(0.0, QColor(darkMode ? "#2b3548" : "#ffffff"));
        grad.setColorAt(1.0, QColor(darkMode ? "#0e4f73" : "#e0f2fe"));
        p.setBrush(grad);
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
        QLinearGradient grad(-24, -20, 24, 20);
        grad.setColorAt(0.0, QColor(darkMode ? "#3b2328" : "#ffffff"));
        grad.setColorAt(1.0, QColor(darkMode ? "#7f1d1d" : "#fee2e2"));
        p.setBrush(grad);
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
        QLinearGradient grad(-24, -22, 24, 22);
        grad.setColorAt(0.0, QColor(darkMode ? "#30323e" : "#ffffff"));
        grad.setColorAt(1.0, baseCol.darker(darkMode ? 145 : 105));
        p.setBrush(grad);
        p.setPen(QPen(hovered ? accent : baseCol.lighter(darkMode ? 120 : 100), 1.8));
        p.drawPath(card);

        QString code = bdg.isEmpty() ? "APP" : bdg.left(4);
        QFont bf = p.font();
        bf.setPointSize(10);
        bf.setBold(true);
        p.setFont(bf);
        p.setPen(QColor("#ffffff"));
        p.drawText(QRectF(-22, -12, 44, 24), Qt::AlignCenter, code);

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

        QLinearGradient grad(0, -23, 0, 24);
        grad.setColorAt(0.0, QColor(darkMode ? "#353744" : "#ffffff"));
        grad.setColorAt(1.0, QColor(darkMode ? "#22242e" : "#f4f4f5"));
        p.setBrush(grad);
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

        QString extTxt = bdg.isEmpty() ? "FILE" : bdg.left(4);
        QRectF pillRect(-16, 4, 32, 14);
        p.setPen(Qt::NoPen);
        p.setBrush(badgeCol);
        p.drawRoundedRect(pillRect, 4, 4);

        QFont bf = p.font();
        bf.setPointSize(7);
        bf.setBold(true);
        p.setFont(bf);
        p.setPen(QColor("#ffffff"));
        p.drawText(pillRect, Qt::AlignCenter, extTxt);
    } else {
        QLinearGradient grad(-20, -20, 20, 20);
        grad.setColorAt(0.0, QColor(darkMode ? "#2a3b63" : "#ffffff"));
        grad.setColorAt(1.0, QColor(darkMode ? "#1d4ed8" : "#dbeafe"));
        p.setBrush(grad);
        p.setPen(QPen(hovered ? accent : QColor("#60a5fa"), 1.8));
        p.drawEllipse(QPointF(0, 0), 24, 24);

        QPolygonF north;
        north << QPointF(10, -10) << QPointF(3, 3) << QPointF(-3, -3);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#f87171"));
        p.drawPolygon(north);

        QPolygonF south;
        south << QPointF(-10, 10) << QPointF(3, 3) << QPointF(-3, -3);
        p.setBrush(QColor(darkMode ? "#93c5fd" : "#2563eb"));
        p.drawPolygon(south);
    }
}

inline void drawTosLogo(QPainter& p, qreal sizePx, bool drawBorder = true) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);

    const qreal cx = sizePx * 0.5;
    const qreal cy = sizePx * 0.5;
    const qreal rad = sizePx * 0.485;

    QPainterPath clipPath;
    clipPath.addEllipse(QPointF(cx, cy), rad, rad);

    p.save();
    p.setClipPath(clipPath);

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
        const qreal dotR = qMax(0.85, sizePx * 0.0085);
        for (const QPointF& st : kFullStars) {
            p.drawEllipse(QPointF(st.x() * sizePx, st.y() * sizePx), dotR, dotR);
        }
    } else {
        p.setBrush(QColor(240, 248, 252, 245));
        const qreal dotR = qMax(0.68, sizePx * 0.022);
        for (const QPointF& st : kSmallStars) {
            p.drawEllipse(QPointF(st.x() * sizePx, st.y() * sizePx), dotR, dotR);
        }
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
    QString bHex = borderColor.isValid() ? borderColor.name() : "none";
    QString key = QString("tos_av|%1|%2|%3|%4")
        .arg(hasImg ? fi.absoluteFilePath() : "default_wolf")
        .arg(hasImg ? fi.lastModified().toMSecsSinceEpoch() : 0)
        .arg(px)
        .arg(bHex);

    QPixmap cached;
    if (QPixmapCache::find(key, &cached)) return cached;

    QPixmap pm(px, px);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);

    qreal pad = borderColor.isValid() ? 1.5 : 0.5;
    QRectF circleRect(pad, pad, px - pad * 2.0, px - pad * 2.0);
    QPainterPath clip;
    clip.addEllipse(circleRect);

    if (hasImg) {
        QPixmap raw(avatarPath);
        if (!raw.isNull()) {
            QPixmap scaled = raw.scaled(px, px, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
            int sx = (scaled.width() - px) / 2;
            int sy = (scaled.height() - px) / 2;
            p.save();
            p.setClipPath(clip);
            p.drawPixmap(0, 0, scaled, sx, sy, px, px);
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
        p.drawEllipse(circleRect);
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
    qreal scale = px / 58.0;
    p.scale(scale, scale);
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

    QPoint hotspot(qRound(1 * s), qRound(1 * s));

    if (theme.cursorStyle == "modern") {
        QPolygonF poly;
        poly << QPointF(2.0, 1.5) << QPointF(2.0, 19.0) << QPointF(7.2, 14.2) << QPointF(15.5, 13.5);
        p.setPen(QPen(strokeCol, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(fillCol);
        p.drawPolygon(poly);
        hotspot = QPoint(qRound(2 * s), qRound(1.5 * s));
    } else if (theme.cursorStyle == "minimal") {
        p.setPen(QPen(strokeCol, 1.8));
        p.setBrush(fillCol);
        p.drawEllipse(QPointF(12.0, 12.0), 6.2, 6.2);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(theme.effectiveAccent()));
        p.drawEllipse(QPointF(12.0, 12.0), 2.2, 2.2);
        hotspot = QPoint(sz / 2, sz / 2);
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
        hotspot = QPoint(sz / 2, sz / 2);
    } else {
        QPolygonF arrow;
        arrow << QPointF(1.5, 1.5) << QPointF(1.5, 18.2) << QPointF(5.4, 14.3)
              << QPointF(8.4, 21.2) << QPointF(11.2, 20.0) << QPointF(8.2, 13.2) << QPointF(14.5, 13.2);
        p.setPen(QPen(strokeCol, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(fillCol);
        p.drawPolygon(arrow);
        hotspot = QPoint(qRound(1.5 * s), qRound(1.5 * s));
    }

    return {pm, hotspot};
}

}

class GlassFrame : public QFrame {
public:
    std::function<QPixmap(const QRect&)> backdropProvider;
    std::function<const QPixmap*()> sharedBackdropProvider;

    explicit GlassFrame(QWidget* parent = nullptr) : QFrame(parent) {
        setAttribute(Qt::WA_TranslucentBackground);
    }

    void setGlassAppearance(bool glass, bool dark, int radius,
                            const QColor& solidBg, const QColor& borderCol,
                            bool drawBorder = true, int customTintAlpha = -1) {
        m_glass = glass;
        m_dark = dark;
        m_radius = radius;
        m_solidBg = solidBg;
        m_borderCol = borderCol;
        m_drawBorder = drawBorder;
        m_customTintAlpha = customTintAlpha;
        update();
    }

protected:
    void mousePressEvent(QMouseEvent* e) override {
        e->accept();
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        e->accept();
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        e->accept();
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        const bool rounded = (m_radius > 0);
        if (rounded) p.setRenderHint(QPainter::Antialiasing, true);

        QRectF r = m_drawBorder ? QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5) : QRectF(rect());
        QPainterPath path;
        if (rounded) {
            path.addRoundedRect(r, m_radius, m_radius);
            p.setClipPath(path);
        }

        if (m_glass) {
            const QPixmap* sharedBg = sharedBackdropProvider ? sharedBackdropProvider() : nullptr;
            if (sharedBg && !sharedBg->isNull()) {
                QRect src = geometry().intersected(sharedBg->rect());
                if (!src.isEmpty()) {
                    QRect dst(src.x() - geometry().x(), src.y() - geometry().y(), src.width(), src.height());
                    p.drawPixmap(dst, *sharedBg, src);
                }
            } else if (backdropProvider) {
                QPixmap bg = backdropProvider(geometry());
                if (!bg.isNull()) p.drawPixmap(rect(), bg);
            }
            int alpha = (m_customTintAlpha >= 0) ? m_customTintAlpha : (m_dark ? 162 : 145);
            QColor tint = m_dark ? QColor(16, 16, 20, alpha) : QColor(255, 255, 255, alpha);
            p.fillRect(rect(), tint);
        } else {
            p.fillRect(rect(), m_solidBg);
        }

        if (rounded) p.setClipping(false);

        if (m_drawBorder) {
            if (m_glass && rounded) {
                QRectF inner = r.adjusted(1.0, 1.0, -1.0, -1.0);
                QColor rim = m_dark ? QColor(255, 255, 255, 26) : QColor(255, 255, 255, 185);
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
    int m_radius = 12;
    bool m_drawBorder = true;
    int m_customTintAlpha = -1;
    QColor m_solidBg = QColor("#16161a");
    QColor m_borderCol = QColor("#2a2a32");
};

class ToggleSwitch : public QWidget {
public:
    std::function<void(bool)> onToggled;

    explicit ToggleSwitch(bool checked = false, QWidget* parent = nullptr)
        : QWidget(parent), m_checked(checked), m_pos(checked ? 1.0 : 0.0) {
        setFixedSize(46, 24);
        setCursor(Qt::PointingHandCursor);

        m_anim = new QVariantAnimation(this);
        m_anim->setDuration(110);
        m_anim->setEasingCurve(QEasingCurve::OutCubic);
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
    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() == Qt::LeftButton) {
            setChecked(!m_checked, true);
            if (onToggled) onToggled(m_checked);
            e->accept();
        }
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);

        QRectF track(1.0, 1.0, 44.0, 22.0);
        QColor offBg = m_dark ? QColor("#3a3a44") : QColor("#d4d4d8");
        QColor trackCol(
            qRound(offBg.red() + (m_accent.red() - offBg.red()) * m_pos),
            qRound(offBg.green() + (m_accent.green() - offBg.green()) * m_pos),
            qRound(offBg.blue() + (m_accent.blue() - offBg.blue()) * m_pos)
        );

        p.setPen(Qt::NoPen);
        p.setBrush(trackCol);
        p.drawRoundedRect(track, 11.0, 11.0);

        qreal knobX = 4.0 + m_pos * 22.0;
        QRectF knob(knobX, 4.0, 16.0, 16.0);
        QColor knobCol = (m_checked && m_accent.lightness() > 200) ? QColor("#18181b") : QColor("#ffffff");
        p.setBrush(knobCol);
        p.setPen(QPen(QColor(0, 0, 0, 32), 0.7));
        p.drawEllipse(knob);
    }

private:
    bool m_checked = false;
    bool m_dark = true;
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
        setAttribute(Qt::WA_TranslucentBackground);

        m_marqueeTimer = new QTimer(this);
        m_marqueeTimer->setInterval(25);
        connect(m_marqueeTimer, &QTimer::timeout, this, [this]() {
            if (!m_isHovered) { m_marqueeTimer->stop(); return; }
            m_marqueeOffset += 1;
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
            if (pm.isNull()) {
                pm = QIcon(iconPath).pixmap(128, 128);
            }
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
            QPoint delta = e->globalPosition().toPoint() - m_pressGlobal;
            if (!m_dragging && delta.manhattanLength() >= 6) {
                m_dragging = true;
                setCursor(Qt::ClosedHandCursor);
                raise();
            }
            if (m_dragging) {
                QPoint next = m_startPos + delta;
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
            bool wasDragging = m_dragging;
            m_pressed = false;
            m_dragging = false;
            setCursor(Qt::PointingHandCursor);
            update();

            if (wasDragging) {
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
            QRectF target(-24.0, -24.0, 48.0, 48.0);
            QSizeF sz = m_customIconPixmap.size();
            sz.scale(target.size(), Qt::KeepAspectRatio);
            QRectF drawRect(-sz.width() / 2.0, -sz.height() / 2.0, sz.width(), sz.height());
            p.drawPixmap(drawRect.toRect(), m_customIconPixmap);
        } else if (m_iconKind == "file_manager" || m_iconKind == "file_folder") {
            drawFolderSilhouette(p);
        } else if (m_iconKind == "terminal") {
            drawTerminalHexSilhouette(p);
        } else if (m_iconKind == "code_editor") {
            drawCodeEditorSilhouette(p);
        } else if (m_iconKind == "media_viewer") {
            drawMediaPrismSilhouette(p);
        } else if (m_iconKind == "cleaner") {
            drawCleanerSparkleSilhouette(p);
        } else if (m_iconKind == "task_manager") {
            drawTaskManagerSilhouette(p);
        } else if (m_iconKind == "settings") {
            drawGearRosetteSilhouette(p);
        } else if (m_iconKind == "installer") {
            drawInstallerBoxSilhouette(p);
        } else if (m_iconKind == "screen_recorder") {
            drawScreenRecorderSilhouette(p);
        } else if (m_iconKind == "tapp" || m_iconKind == "plugin") {
            drawCustomAppSilhouette(p);
        } else if (m_iconKind == "file_doc") {
            drawDocumentSilhouette(p);
        } else {
            drawCompassOrbSilhouette(p);
        }
        p.restore();

        QFont f = font();
        f.setPointSize(qMax(8, qRound(9 * s)));
        f.setWeight((m_isHovered || m_dragging) ? QFont::DemiBold : QFont::Medium);
        p.setFont(f);

        qreal labelTop = 66.0 * s;
        QRectF innerText(4.0, labelTop, width() - 8.0, height() - labelTop);
        int textW = p.fontMetrics().horizontalAdvance(m_label);
        int availW = qRound(innerText.width());

        if (m_isHovered && textW <= availW && m_marqueeTimer && m_marqueeTimer->isActive()) {
            m_marqueeTimer->stop();
        }

        auto drawLabelText = [&](const QColor& col, qreal dy) {
            p.setPen(col);
            QRectF r = innerText.translated(0, dy);
            if (m_isHovered && textW > availW) {
                int maxShift = textW - availW + 8;
                int pauseFrames = 18;
                int cycle = pauseFrames + maxShift + pauseFrames;
                int posInCycle = m_marqueeOffset % qMax(1, cycle);
                int shift = 0;
                if (posInCycle > pauseFrames) {
                    shift = qMin(posInCycle - pauseFrames, maxShift);
                }
                p.save();
                p.setClipRect(r);
                p.drawText(QRectF(r.left() - shift, r.top(), textW + 16, r.height()),
                           Qt::AlignVCenter | Qt::AlignLeft, m_label);
                p.restore();
            } else {
                QString shown = p.fontMetrics().elidedText(m_label, Qt::ElideRight, availW);
                p.drawText(r, Qt::AlignCenter, shown);
            }
        };

        if (m_dark) {
            drawLabelText(QColor(0, 0, 0, 195), 1.5);
            drawLabelText(QColor(0, 0, 0, 120), 0.7);
            drawLabelText(QColor("#ffffff"), 0.0);
        } else {
            drawLabelText(QColor(255, 255, 255, 160), 1.0);
            drawLabelText(QColor("#18181b"), 0.0);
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

    void drawScreenRecorderSilhouette(QPainter& p) {
        QPainterPath card;
        card.addRoundedRect(QRectF(-24, -20, 48, 40), 10, 10);
        QLinearGradient grad(-24, -20, 24, 20);
        grad.setColorAt(0.0, QColor(m_dark ? "#3b2328" : "#ffffff"));
        grad.setColorAt(1.0, QColor(m_dark ? "#7f1d1d" : "#fee2e2"));
        p.setBrush(grad);
        p.setPen(QPen(m_isHovered ? m_accent : QColor("#ef4444"), 1.8));
        p.drawPath(card);

        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(m_dark ? "#fca5a5" : "#dc2626"), 1.8));
        p.drawEllipse(QPointF(0, 0), 11, 11);

        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#ef4444"));
        p.drawEllipse(QPointF(0, 0), 6.2, 6.2);
    }

    void drawInstallerBoxSilhouette(QPainter& p) {
        QPainterPath card;
        card.addRoundedRect(QRectF(-24, -22, 48, 44), 10, 10);
        QLinearGradient grad(-24, -22, 24, 22);
        grad.setColorAt(0.0, QColor(m_dark ? "#2b3548" : "#ffffff"));
        grad.setColorAt(1.0, QColor(m_dark ? "#0e4f73" : "#e0f2fe"));
        p.setBrush(grad);
        p.setPen(QPen(m_isHovered ? m_accent : QColor("#38bdf8"), 1.8));
        p.drawPath(card);

        p.setPen(QPen(QColor(m_dark ? "#7dd3fc" : "#0284c7"), 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawLine(QPointF(0, -11), QPointF(0, 5));
        p.drawLine(QPointF(-7, -1), QPointF(0, 6));
        p.drawLine(QPointF(7, -1), QPointF(0, 6));
        p.drawLine(QPointF(-11, 11), QPointF(11, 11));
    }

    void drawCustomAppSilhouette(QPainter& p) {
        QColor baseCol = m_customColor.isEmpty() ? QColor("#10b981") : QColor(m_customColor);
        if (!baseCol.isValid()) baseCol = QColor("#10b981");

        QPainterPath card;
        card.addRoundedRect(QRectF(-24, -22, 48, 44), 11, 11);
        QLinearGradient grad(-24, -22, 24, 22);
        grad.setColorAt(0.0, QColor(m_dark ? "#30323e" : "#ffffff"));
        grad.setColorAt(1.0, baseCol.darker(m_dark ? 145 : 105));
        p.setBrush(grad);
        p.setPen(QPen(m_isHovered ? m_accent : baseCol.lighter(m_dark ? 120 : 100), 1.8));
        p.drawPath(card);

        QString code = m_badge.isEmpty() ? m_label.left(3).toUpper() : m_badge.left(4);
        QFont bf = font();
        bf.setPointSize(10);
        bf.setBold(true);
        p.setFont(bf);
        p.setPen(QColor("#ffffff"));
        p.drawText(QRectF(-22, -12, 44, 24), Qt::AlignCenter, code);

        p.setPen(Qt::NoPen);
        p.setBrush(baseCol.lighter(125));
        p.drawEllipse(QPointF(16, -14), 3.5, 3.5);
    }

    void drawTaskManagerSilhouette(QPainter& p) {
        QPainterPath card;
        card.addRoundedRect(QRectF(-25, -21, 50, 42), 10, 10);
        QLinearGradient grad(-25, -21, 25, 21);
        grad.setColorAt(0.0, QColor(m_dark ? "#263834" : "#ffffff"));
        grad.setColorAt(1.0, QColor(m_dark ? "#0d5c46" : "#d1fae5"));
        p.setBrush(grad);
        p.setPen(QPen(m_isHovered ? m_accent : QColor("#34d399"), 1.8));
        p.drawPath(card);

        QPainterPath pulse;
        pulse.moveTo(-17, 2); pulse.lineTo(-9, 2); pulse.lineTo(-4, -10);
        pulse.lineTo(3, 10); pulse.lineTo(8, -2); pulse.lineTo(17, -2);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(m_dark ? "#6ee7b7" : "#059669"), 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(pulse);
    }

    void drawFolderSilhouette(QPainter& p) {
        QPainterPath folder;
        folder.moveTo(-26, -16);
        folder.quadTo(-26, -22, -20, -22);
        folder.lineTo(-6, -22);
        folder.lineTo(0, -15);
        folder.lineTo(20, -15);
        folder.quadTo(26, -15, 26, -9);
        folder.lineTo(26, 17);
        folder.quadTo(26, 23, 20, 23);
        folder.lineTo(-20, 23);
        folder.quadTo(-26, 23, -26, 17);
        folder.closeSubpath();

        QLinearGradient grad(0, -22, 0, 23);
        grad.setColorAt(0.0, QColor(m_dark ? "#473725" : "#ffffff"));
        grad.setColorAt(1.0, QColor(m_dark ? "#783f0f" : "#fef3c7"));
        p.setBrush(grad);
        p.setPen(QPen(m_isHovered ? m_accent : QColor("#fbbf24"), 1.8));
        p.drawPath(folder);

        p.setPen(QPen(QColor(251, 191, 36, 175), 1.4));
        p.drawLine(QPointF(-23, -4), QPointF(23, -4));
    }

    void drawTerminalHexSilhouette(QPainter& p) {
        QPainterPath hex;
        hex.moveTo(-16, -23); hex.lineTo(16, -23); hex.lineTo(26, -13);
        hex.lineTo(26, 13); hex.lineTo(16, 23); hex.lineTo(-16, 23);
        hex.lineTo(-26, 13); hex.lineTo(-26, -13); hex.closeSubpath();

        QLinearGradient grad(-26, -23, 26, 23);
        grad.setColorAt(0.0, QColor(m_dark ? "#323542" : "#ffffff"));
        grad.setColorAt(1.0, QColor(m_dark ? "#1d1f28" : "#f4f4f5"));
        p.setBrush(grad);
        p.setPen(QPen(m_isHovered ? m_accent : QColor(m_dark ? "#94a3b8" : "#3f3f46"), 1.8));
        p.drawPath(hex);

        p.setPen(QPen(QColor(m_dark ? "#38bdf8" : m_accent.name()), 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawLine(QPointF(-11, -6), QPointF(-3, 0));
        p.drawLine(QPointF(-11, 6), QPointF(-3, 0));
        p.setPen(QPen(QColor(m_dark ? "#e2e8f0" : m_accent.name()), 2.4, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(2, 6), QPointF(12, 6));
    }

    void drawCodeEditorSilhouette(QPainter& p) {
        QPainterPath card;
        card.addRoundedRect(QRectF(-25, -22, 50, 44), 10, 10);
        QLinearGradient grad(-25, -22, 25, 22);
        grad.setColorAt(0.0, QColor(m_dark ? "#312e59" : "#ffffff"));
        grad.setColorAt(1.0, QColor(m_dark ? "#4338ca" : "#e0e7ff"));
        p.setBrush(grad);
        p.setPen(QPen(m_isHovered ? m_accent : QColor("#818cf8"), 1.8));
        p.drawPath(card);

        p.setPen(QPen(QColor(m_dark ? "#c7d2fe" : "#4f46e5"), 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawLine(QPointF(-14, 0), QPointF(-7, -7));
        p.drawLine(QPointF(-14, 0), QPointF(-7, 7));
        p.drawLine(QPointF(14, 0), QPointF(7, -7));
        p.drawLine(QPointF(14, 0), QPointF(7, 7));
        p.drawLine(QPointF(3, -9), QPointF(-3, 9));
    }

    void drawDocumentSilhouette(QPainter& p) {
        QPainterPath page;
        page.moveTo(-18, -23); page.lineTo(8, -23); page.lineTo(20, -11);
        page.lineTo(20, 21); page.quadTo(20, 24, 17, 24);
        page.lineTo(-17, 24); page.quadTo(-20, 24, -20, 21);
        page.lineTo(-20, -20); page.quadTo(-20, -23, -17, -23);
        page.closeSubpath();

        QColor badgeCol("#64748b");
        if (m_badge == "PY") badgeCol = QColor("#10b981");
        else if (m_badge == "TAPP") badgeCol = QColor("#0ea5e9");
        else if (m_badge == "TOS") badgeCol = QColor("#22c55e");
        else if (m_badge == "CPP" || m_badge == "C" || m_badge == "HPP" || m_badge == "H") badgeCol = QColor("#3b82f6");
        else if (m_badge == "JS" || m_badge == "TS" || m_badge == "JSON" || m_badge == "HTML") badgeCol = QColor("#f59e0b");
        else if (m_badge == "PNG" || m_badge == "JPG" || m_badge == "MP4" || m_badge == "MKV") badgeCol = QColor("#ec4899");

        QLinearGradient grad(0, -23, 0, 24);
        grad.setColorAt(0.0, QColor(m_dark ? "#353744" : "#ffffff"));
        grad.setColorAt(1.0, QColor(m_dark ? "#22242e" : "#f4f4f5"));
        p.setBrush(grad);
        p.setPen(QPen(m_isHovered ? m_accent : badgeCol.lighter(m_dark ? 115 : 100), 1.6));
        p.drawPath(page);

        QPainterPath fold;
        fold.moveTo(8, -23); fold.lineTo(8, -11); fold.lineTo(20, -11);
        p.setBrush(m_dark ? QColor("#4b4e5f") : QColor("#e4e4e7"));
        p.setPen(QPen(badgeCol.lighter(m_dark ? 115 : 100), 1.1));
        p.drawPath(fold);

        p.setPen(QPen(m_dark ? QColor("#64748b") : QColor("#d4d4d8"), 1.6, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(-12, -10), QPointF(2, -10));
        p.drawLine(QPointF(-12, -3), QPointF(10, -3));

        QString extTxt = m_badge.isEmpty() ? "FILE" : m_badge.left(4);
        QRectF pillRect(-16, 4, 32, 14);
        p.setPen(Qt::NoPen);
        p.setBrush(badgeCol);
        p.drawRoundedRect(pillRect, 4, 4);

        QFont bf = font();
        bf.setPointSize(7);
        bf.setBold(true);
        p.setFont(bf);
        p.setPen(QColor("#ffffff"));
        p.drawText(pillRect, Qt::AlignCenter, extTxt);
    }

    void drawMediaPrismSilhouette(QPainter& p) {
        QPainterPath prism;
        prism.moveTo(0, -25);
        prism.quadTo(6, -25, 22, -7); prism.quadTo(26, 0, 22, 7);
        prism.quadTo(6, 25, 0, 25); prism.quadTo(-6, 25, -22, 7);
        prism.quadTo(-26, 0, -22, -7); prism.quadTo(-6, -25, 0, -25);
        prism.closeSubpath();

        QLinearGradient grad(-22, -22, 22, 22);
        grad.setColorAt(0.0, QColor(m_dark ? "#402659" : "#ffffff"));
        grad.setColorAt(1.0, QColor(m_dark ? "#6b21a8" : "#f3e8ff"));
        p.setBrush(grad);
        p.setPen(QPen(m_isHovered ? m_accent : QColor("#c084fc"), 1.8));
        p.drawPath(prism);

        QPolygonF playTri;
        playTri << QPointF(-5, -8) << QPointF(9, 0) << QPointF(-5, 8);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(m_dark ? "#f3e8ff" : "#9333ea"));
        p.drawPolygon(playTri);
    }

    void drawCleanerSparkleSilhouette(QPainter& p) {
        QPainterPath drop;
        drop.moveTo(0, -25);
        drop.cubicTo(16, -10, 24, 2, 20, 14);
        drop.cubicTo(16, 24, -16, 24, -20, 14);
        drop.cubicTo(-24, 2, -16, -10, 0, -25);
        drop.closeSubpath();

        QLinearGradient grad(0, -25, 0, 24);
        grad.setColorAt(0.0, QColor(m_dark ? "#223c36" : "#ffffff"));
        grad.setColorAt(1.0, QColor(m_dark ? "#047857" : "#d1fae5"));
        p.setBrush(grad);
        p.setPen(QPen(m_isHovered ? m_accent : QColor("#34d399"), 1.8));
        p.drawPath(drop);

        QPainterPath star;
        star.moveTo(0, -7); star.quadTo(2, 3, 11, 5);
        star.quadTo(2, 7, 0, 16); star.quadTo(-2, 7, -11, 5);
        star.quadTo(-2, 3, 0, -7); star.closeSubpath();
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(m_dark ? "#a7f3d0" : "#10b981"));
        p.drawPath(star);
    }

    void drawGearRosetteSilhouette(QPainter& p) {
        QPainterPath gear;
        const int teeth = 8;
        const int steps = teeth * 8;
        for (int i = 0; i <= steps; ++i) {
            qreal angle = (2.0 * M_PI * i) / steps;
            qreal wave = qCos(teeth * angle);
            qreal r = 21.5 + 3.5 * qBound(-1.0, wave * 1.4, 1.0);
            QPointF pt(r * qCos(angle), r * qSin(angle));
            if (i == 0) gear.moveTo(pt);
            else gear.lineTo(pt);
        }
        gear.closeSubpath();

        QLinearGradient grad(0, -25, 0, 25);
        grad.setColorAt(0.0, QColor(m_dark ? "#2c3d52" : "#ffffff"));
        grad.setColorAt(1.0, QColor(m_dark ? "#0369a1" : "#e0f2fe"));
        p.setBrush(grad);
        p.setPen(QPen(m_isHovered ? m_accent : QColor("#38bdf8"), 1.8));
        p.drawPath(gear);

        p.setBrush(QColor(m_dark ? "#1e293b" : "#ffffff"));
        p.setPen(QPen(QColor("#7dd3fc"), 1.6));
        p.drawEllipse(QPointF(0, 0), 8.5, 8.5);
        p.setBrush(QColor(m_dark ? "#38bdf8" : m_accent.name()));
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(0, 0), 3.2, 3.2);
    }

    void drawCompassOrbSilhouette(QPainter& p) {
        QLinearGradient grad(-20, -20, 20, 20);
        grad.setColorAt(0.0, QColor(m_dark ? "#2a3b63" : "#ffffff"));
        grad.setColorAt(1.0, QColor(m_dark ? "#1d4ed8" : "#dbeafe"));
        p.setBrush(grad);
        p.setPen(QPen(m_isHovered ? m_accent : QColor("#60a5fa"), 1.8));
        p.drawEllipse(QPointF(0, 0), 24, 24);

        QPolygonF north;
        north << QPointF(10, -10) << QPointF(3, 3) << QPointF(-3, -3);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#f87171"));
        p.drawPolygon(north);

        QPolygonF south;
        south << QPointF(-10, 10) << QPointF(3, 3) << QPointF(-3, -3);
        p.setBrush(QColor(m_dark ? "#93c5fd" : "#2563eb"));
        p.drawPolygon(south);
    }
};

namespace OSPath {

inline QString realHome() {
    return QDir::cleanPath(QStandardPaths::writableLocation(QStandardPaths::HomeLocation));
}

inline void ensureVirtualRootLayout(const QString& root) {
    QDir dir(root);
    dir.mkpath(".");
    dir.mkpath("Desktop");
    dir.mkpath("Documents");
    dir.mkpath("Downloads");
    dir.mkpath("Apps");
    dir.mkpath("bin");
    dir.mkpath("etc");
    dir.mkpath("tmp");
    dir.mkpath(".os_etc");

    auto linkIfMissing = [&](const QString& linkRel, const QString& targetRel) {
        QString linkPath = dir.filePath(linkRel);
        if (QFileInfo::exists(linkPath) || QFileInfo(linkPath).isSymLink()) return;
        QString realTarget = QDir::cleanPath(QDir(QFileInfo(linkPath).absolutePath()).filePath(targetRel));
        if (QFileInfo::exists(realTarget)) {
            QFile::link(targetRel, linkPath);
        }
    };

    linkIfMissing("etc/os-release", "../.os_etc/os-release");
    linkIfMissing("etc/hostname", "../.os_etc/hostname");
    linkIfMissing("etc/username", "../.os_etc/username");
    linkIfMissing("etc/config.json", "../config.json");
    linkIfMissing("etc/terminal_config.json", "../terminal_config.json");
}

inline QString sandboxRoot() {
    QString root = QDir(realHome()).filePath("TOS_Space");
    static bool initialized = false;
    if (!initialized || !QDir(root).exists()) {
        ensureVirtualRootLayout(root);
        initialized = true;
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
    if (p.isEmpty()) return p;
    if (p == sb || p.startsWith(sb + "/")) return p;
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
    QString kType = QSysInfo::kernelType();
    if (!kType.isEmpty()) kType[0] = kType[0].toUpper();
    else kType = "Linux";
    QString kVer = QSysInfo::kernelVersion().section('-', 0, 0).section('+', 0, 0).trimmed();
    return kVer.isEmpty() ? kType : (kType + " " + kVer);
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
        if (parts.size() >= 2) {
            return (parts[0].left(1) + parts[1].left(1)).toUpper();
        }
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
        return acc.passwordHash == hashPassword(acc.username, rawPassword);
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
            QString envUser = qEnvironmentVariable("USER", "user").trimmed();
            if (envUser.isEmpty()) envUser = "user";
            OSAccount def;
            def.username = envUser;
            def.displayName = envUser.left(1).toUpper() + envUser.mid(1);
            def.passwordHash = "";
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
                a.username     = u;
                a.displayName  = o.value("displayName").toString(u);
                a.passwordHash = o.value("passwordHash").toString();
                a.role         = o.value("role").toString("Standard");
                a.avatarColor  = o.value("avatarColor").toString("#3b82f6");
                a.avatarPath   = o.value("avatarPath").toString();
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
            o["username"]     = a.username;
            o["displayName"]  = a.displayName;
            o["passwordHash"] = a.passwordHash;
            o["role"]         = a.role;
            o["avatarColor"]  = a.avatarColor;
            o["avatarPath"]   = a.avatarPath;
            arr.append(o);
        }
        root["accounts"] = arr;
        f.write(QJsonDocument(root).toJson());
    }
};

namespace OSClipboard {

inline void copyPaths(const QStringList& paths, bool cut = false) {
    QList<QUrl> urls;
    for (const QString& path : paths) {
        QFileInfo info(path);
        if (info.exists()) {
            urls.append(QUrl::fromLocalFile(info.absoluteFilePath()));
        }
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
    QString candidate = dir.filePath(fileName);
    if (!QFileInfo::exists(candidate)) return candidate;

    QFileInfo fi(fileName);
    QString base = fi.completeBaseName();
    QString ext = fi.suffix();
    if (base.isEmpty()) { base = fileName; ext.clear(); }

    for (int n = 1; n < 1000; ++n) {
        QString suffix = (n == 1) ? " (copy)" : QString(" (copy %1)").arg(n);
        QString nextName = ext.isEmpty() ? (base + suffix) : (base + suffix + "." + ext);
        candidate = dir.filePath(nextName);
        if (!QFileInfo::exists(candidate)) return candidate;
    }
    return dir.filePath(fileName + "_copy");
}

inline bool copyRecursively(const QString& srcPath, const QString& dstPath) {
    QFileInfo srcInfo(srcPath);
    if (srcInfo.isDir()) {
        QDir dstDir(dstPath);
        if (!dstDir.exists() && !QDir().mkpath(dstPath)) return false;
        QDir srcDir(srcPath);
        QFileInfoList entries = srcDir.entryInfoList(
            QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden);
        for (const QFileInfo& entry : entries) {
            if (!copyRecursively(entry.absoluteFilePath(), dstDir.filePath(entry.fileName()))) {
                return false;
            }
        }
        return true;
    }
    return QFile::copy(srcPath, dstPath);
}

inline int pasteInto(const QString& destDir, bool sandboxMode, QString* errorOut = nullptr) {
    QString cleanDest = QDir::cleanPath(QFileInfo(destDir).absoluteFilePath());
    if (sandboxMode && !OSPath::isInsideSandbox(cleanDest)) {
        if (errorOut) *errorOut = "Cannot paste outside ~/TOS_Space while Sandbox Mode is enabled.";
        return 0;
    }

    const QMimeData* mime = QApplication::clipboard()->mimeData();
    if (!mime || !mime->hasUrls()) return 0;

    bool cut = (mime->data("application/x-tos-cut") == "1");
    int pasted = 0;

    for (const QUrl& u : mime->urls()) {
        if (!u.isLocalFile()) continue;
        QString src = QDir::cleanPath(u.toLocalFile());
        QFileInfo srcInfo(src);
        if (!srcInfo.exists()) continue;

        if (srcInfo.isDir() && (cleanDest == src || cleanDest.startsWith(src + "/"))) {
            if (errorOut) *errorOut = "Cannot paste a folder inside itself.";
            continue;
        }

        QString dst = uniqueDestPath(cleanDest, srcInfo.fileName());
        if (cut) {
            if (QFile::rename(src, dst)) {
                ++pasted;
            } else if (copyRecursively(src, dst)) {
                if (srcInfo.isDir()) QDir(src).removeRecursively();
                else QFile::remove(src);
                ++pasted;
            } else if (errorOut) {
                *errorOut = "Failed to move '" + srcInfo.fileName() + "'.";
            }
        } else {
            if (copyRecursively(src, dst)) {
                ++pasted;
            } else if (errorOut) {
                *errorOut = "Failed to copy '" + srcInfo.fileName() + "'.";
            }
        }
    }

    if (cut && pasted > 0) {
        QApplication::clipboard()->clear();
    }
    return pasted;
}

}

inline QIcon makeDialogNavIcon(const QString& kind, const QColor& fg) {
    QPixmap pm(16, 16);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    QPen pen(fg, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);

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
        QLayoutItem* item = root->itemAt(i);
        if (!item) continue;
        if (item->widget() == target) return root;
        if (QLayout* child = item->layout()) {
            if (QLayout* found = findLayoutContainingWidget(child, target)) return found;
        }
    }
    return nullptr;
}

inline void applyFileDialogSandbox(QFileDialog* dlg, bool sandboxMode) {
    if (!dlg || !sandboxMode) return;
    QString sbRoot = OSPath::sandboxRoot();

    QList<QUrl> sbUrls;
    sbUrls << QUrl::fromLocalFile(sbRoot);
    for (const QString& sub : QStringList{"Desktop", "Documents", "Downloads", "Apps"}) {
        QString p = QDir(sbRoot).filePath(sub);
        QDir().mkpath(p);
        sbUrls << QUrl::fromLocalFile(p);
    }
    dlg->setSidebarUrls(sbUrls);

    auto toTosLookInLabel = [sbRoot](const QString& realPath) -> QString {
        QString clean = QDir::cleanPath(QFileInfo(realPath).absoluteFilePath());
        if (clean == sbRoot) return "/tos_space";
        if (clean.startsWith(sbRoot + "/")) return "/tos_space" + clean.mid(sbRoot.length());
        return "/tos_space";
    };

    QComboBox* tosLookIn = dlg->findChild<QComboBox*>("tosLookInCombo");
    if (!tosLookIn) {
        if (auto* origLookIn = dlg->findChild<QComboBox*>("lookInCombo")) {
            QLayout* parentLay = findLayoutContainingWidget(dlg->layout(), origLookIn);
            if (auto* box = qobject_cast<QBoxLayout*>(parentLay)) {
                int idx = box->indexOf(origLookIn);
                if (idx >= 0) {
                    origLookIn->hide();
                    tosLookIn = new QComboBox(dlg);
                    tosLookIn->setObjectName("tosLookInCombo");
                    tosLookIn->setSizePolicy(origLookIn->sizePolicy());
                    box->insertWidget(idx, tosLookIn, 1);
                }
            } else if (auto* grid = qobject_cast<QGridLayout*>(parentLay)) {
                int idx = grid->indexOf(origLookIn);
                if (idx >= 0) {
                    int row = 0, col = 0, rSpan = 1, cSpan = 1;
                    grid->getItemPosition(idx, &row, &col, &rSpan, &cSpan);
                    origLookIn->hide();
                    tosLookIn = new QComboBox(dlg);
                    tosLookIn->setObjectName("tosLookInCombo");
                    tosLookIn->setSizePolicy(origLookIn->sizePolicy());
                    grid->addWidget(tosLookIn, row, col, rSpan, cSpan);
                }
            }
            if (tosLookIn) {
                QObject::connect(tosLookIn, QOverload<int>::of(&QComboBox::activated), dlg,
                                 [dlg, tosLookIn, sbRoot](int i) {
                    QString target = tosLookIn->itemData(i).toString();
                    if (!target.isEmpty() && OSPath::isInsideSandbox(target)) {
                        dlg->setDirectory(target);
                    } else {
                        dlg->setDirectory(sbRoot);
                    }
                });
            }
        }
    }

    auto syncSandboxUi = [dlg, sbRoot, tosLookIn, toTosLookInLabel](const QString& dirPath) {
        QString clean = QDir::cleanPath(QFileInfo(dirPath).absoluteFilePath());
        if (!OSPath::isInsideSandbox(clean)) clean = sbRoot;

        if (auto* upBtn = dlg->findChild<QToolButton*>("toParentButton")) {
            upBtn->setEnabled(clean != sbRoot && clean.startsWith(sbRoot + "/"));
        }

        if (tosLookIn) {
            tosLookIn->blockSignals(true);
            tosLookIn->clear();

            QStringList paths;
            paths << sbRoot;
            if (clean != sbRoot && clean.startsWith(sbRoot + "/")) {
                QString rel = clean.mid(sbRoot.length() + 1);
                QString acc = sbRoot;
                for (const QString& part : rel.split('/', Qt::SkipEmptyParts)) {
                    acc = QDir(acc).filePath(part);
                    if (!paths.contains(acc)) paths << acc;
                }
            }
            for (const QString& sub : QStringList{"Desktop", "Documents", "Downloads", "Apps"}) {
                QString p = QDir::cleanPath(QDir(sbRoot).filePath(sub));
                if (!paths.contains(p)) paths << p;
            }

            int activeIdx = 0;
            for (int i = 0; i < paths.size(); ++i) {
                tosLookIn->addItem(toTosLookInLabel(paths[i]), paths[i]);
                if (paths[i] == clean) activeIdx = i;
            }
            tosLookIn->setCurrentIndex(activeIdx);
            tosLookIn->blockSignals(false);
        }
    };

    QString curDir = QDir::cleanPath(dlg->directory().absolutePath());
    if (!OSPath::isInsideSandbox(curDir)) {
        dlg->setDirectory(sbRoot);
        curDir = sbRoot;
    }
    syncSandboxUi(curDir);

    if (!dlg->property("tos_sandbox_bound").toBool()) {
        dlg->setProperty("tos_sandbox_bound", true);
        QObject::connect(dlg, &QFileDialog::directoryEntered, dlg, [dlg, sbRoot, syncSandboxUi](const QString& dir) {
            if (!OSPath::isInsideSandbox(dir)) {
                dlg->setDirectory(sbRoot);
                syncSandboxUi(sbRoot);
            } else {
                syncSandboxUi(dir);
            }
        });
    }
}

inline void fixFileDialog(QFileDialog* dlg, bool darkMode) {
    if (!dlg) return;
    dlg->setAutoFillBackground(true);
    QColor fg = darkMode ? QColor("#f4f4f5") : QColor("#18181b");
    QString bg = darkMode ? "#2d2d36" : "#f0f0f3";
    QString border = darkMode ? "#3f3f46" : "#d4d4d8";
    QString hoverBg = darkMode ? "#3b3b46" : "#e4e4e7";
    QString btnCss = QString(
        "QToolButton { background-color: %1; border: 1px solid %2; border-radius: 5px; padding: 3px; }"
        "QToolButton:hover { background-color: %3; }")
        .arg(bg, border, hoverBg);

    const QList<QPair<QString, QString>> btnIcons = {
        {"backButton",      "back"},
        {"forwardButton",   "forward"},
        {"toParentButton",  "up"},
        {"newFolderButton", "newfolder"},
        {"listModeButton",  "list"},
        {"detailModeButton","detail"}
    };

    for (const auto& pair : btnIcons) {
        if (auto* tb = dlg->findChild<QToolButton*>(pair.first)) {
            tb->setIcon(makeDialogNavIcon(pair.second, fg));
            tb->setIconSize(QSize(15, 15));
            tb->setFixedSize(28, 26);
            tb->setStyleSheet(btnCss);
        }
    }
}

inline QRect resolveDialogScreenBounds(QDialog* dlg) {
    QScreen* scr = (dlg && dlg->screen()) ? dlg->screen() : QGuiApplication::primaryScreen();
    if (scr) return scr->availableGeometry();
    return QRect(0, 0, 1280, 720);
}

inline QWidget* findMainDesktopWindow(QDialog* exclude = nullptr) {
    for (QWidget* top : QApplication::topLevelWidgets()) {
        if (!top || top == exclude || !top->isVisible()) continue;
        if (qobject_cast<QMainWindow*>(top)) return top;
    }
    return nullptr;
}

inline void centerAndClampDialog(QDialog* dlg) {
    if (!dlg) return;
    QRect scr = resolveDialogScreenBounds(dlg);
    QRect ref = scr;

    QWidget* anchor = nullptr;
    if (dlg->parentWidget()) {
        QWidget* pWin = dlg->parentWidget()->window();
        if (pWin && pWin != dlg && pWin->isVisible()) anchor = pWin;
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
                bool darkMode = qApp->palette().color(QPalette::Window).lightness() < 128;
                fixFileDialog(fd, darkMode);
                applyFileDialogSandbox(fd, OSPath::globalSandboxMode());
            }
            if (auto* shownDlg = qobject_cast<QDialog*>(obj)) {
                centerAndClampDialog(shownDlg);
                QPointer<QDialog> safeDlg(shownDlg);
                QTimer::singleShot(0, shownDlg, [safeDlg]() {
                    if (safeDlg && safeDlg->isVisible()) {
                        centerAndClampDialog(safeDlg);
                    }
                });
            }
        } else if (ev->type() == QEvent::Hide) {
            if (auto* hiddenDlg = qobject_cast<QDialog*>(obj)) {
                if (m_activeDlg == hiddenDlg) m_activeDlg = nullptr;
                if (QWidget* mainWin = findMainDesktopWindow(hiddenDlg)) {
                    mainWin->activateWindow();
                }
            }
        }

        auto* w = qobject_cast<QWidget*>(obj);
        if (!w) return false;

        QDialog* dlg = qobject_cast<QDialog*>(w->window());
        if (!dlg) return false;

        bool isDraggableArea = (w == dlg) ||
                               (qobject_cast<QLabel*>(w) != nullptr) ||
                               (qobject_cast<QFrame*>(w) != nullptr && !w->inherits("QAbstractScrollArea"));

        if (ev->type() == QEvent::MouseButtonPress) {
            auto* me = static_cast<QMouseEvent*>(ev);
            if (me->button() == Qt::LeftButton && isDraggableArea) {
                m_activeDlg = dlg;
                m_dragOffset = me->globalPosition().toPoint() - dlg->frameGeometry().topLeft();
                return false;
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
            if (m_activeDlg == dlg) {
                m_activeDlg = nullptr;
            }
        }
        return false;
    }

private:
    QDialog* m_activeDlg = nullptr;
    QPoint m_dragOffset;
};

inline QString buildGlobalDialogStyle(const OSTheme& theme) {
    OSPath::globalSandboxMode() = theme.sandboxMode;
    QString bg      = theme.darkMode ? "#18181c" : "#ffffff";
    QString surface = theme.darkMode ? "#24242b" : "#f4f4f5";
    QString alt     = theme.darkMode ? "#1f1f26" : "#fafafa";
    QString fg      = theme.darkMode ? "#f4f4f5" : "#18181b";
    QString border  = theme.darkMode ? "#3f3f46" : "#d4d4d8";
    QString toolBg  = theme.darkMode ? "#2d2d36" : "#f0f0f3";
    QString accent  = theme.effectiveAccent();
    QString accFg   = theme.accentButtonText();

    QString fontCss;
    if (!theme.fontFamily.trimmed().isEmpty()) {
        QString fam = theme.fontFamily;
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
        "QFileDialog QToolButton, QDialog QToolButton { "
        "background-color: %6; color: %4; border: 1px solid %5; border-radius: 5px; padding: 3px; }"
        "QFileDialog QToolButton:hover, QDialog QToolButton:hover { background-color: %7; color: %8; border-color: %7; }"
        "QDialog QWidget#qt_msgbox_buttonbox, QDialogButtonBox { background: transparent; }")
        .arg(bg, surface, alt, fg, border, toolBg, accent, accFg);
}

inline QString pickOpenFile(const OSTheme& theme, const QString& title,
                            const QString& startDir, const QString& filter) {
    OSPath::globalSandboxMode() = theme.sandboxMode;
    QString effectiveStart = startDir;
    if (theme.sandboxMode && (effectiveStart.isEmpty() || !OSPath::isInsideSandbox(effectiveStart))) {
        effectiveStart = OSPath::sandboxRoot();
    }

    QFileDialog dlg(QApplication::activeWindow(), title, effectiveStart, filter);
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
