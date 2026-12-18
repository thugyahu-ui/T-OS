#pragma once

#include "OSWindow.hpp"
#include "tos_container.h"
#include <QEvent>
#include <QColorDialog>
#include <QComboBox>
#include <QFile>
#include <QFontDatabase>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTimeZone>
#include <QTimer>
#include <QVBoxLayout>
#include <QVector>
#include <functional>
#include <sys/utsname.h>
#include <unistd.h>

struct PerfSnapshot {
    double fps = 0.0;
    double frameMs = 0.0;
    int winW = 0;
    int winH = 0;
    int screenW = 0;
    int screenH = 0;
    int screenHz = 60;
    int openWindows = 0;
};

class SettingsWidget : public QWidget {
public:
    struct Hooks {
        std::function<OSTheme()> getTheme;
        std::function<void(const OSTheme&)> onThemeChanged;
        std::function<void()> onPickWallpaper;
        std::function<void()> onToggleFullscreen;
        std::function<void(int, int)> onSetResolution;
        std::function<void()> onTriggerHibernate;
        std::function<void()> onResetDefaults;
        std::function<PerfSnapshot()> getPerfSnapshot;
        std::function<AccountStore()> getAccounts;
        std::function<void(const AccountStore&)> onAccountsChanged;
        std::function<void(const QString&)> onSwitchAccount;
        std::function<void()> onLockScreen;
    };

    SettingsWidget(OSWindow* win, Hooks hooks)
        : QWidget(win->contentWidget()), m_hooks(std::move(hooks)) {
        setAttribute(Qt::WA_TranslucentBackground);
        auto* root = new QHBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(0);

        m_sidebar = new QFrame(this);
        auto* sb = new QVBoxLayout(m_sidebar);
        sb->setContentsMargins(10, 14, 10, 14);
        sb->setSpacing(2);

        m_railHeader = new QLabel("System Settings", m_sidebar);
        sb->addWidget(m_railHeader);
        sb->addSpacing(6);

        m_stack = new QStackedWidget(this);
        m_stack->setStyleSheet("QStackedWidget { background: transparent; }");

        auto addTab = [&](const QString& label, QWidget* page) {
            page->setStyleSheet("background: transparent;");
            auto* scroll = new QScrollArea(m_stack);
            scroll->setWidgetResizable(true);
            scroll->setFrameShape(QFrame::NoFrame);
            scroll->viewport()->setAutoFillBackground(false);
            scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            scroll->setWidget(page);
            m_scrollAreas.push_back(scroll);

            int idx = m_stack->addWidget(scroll);
            auto* btn = new QPushButton(label, m_sidebar);
            btn->setCursor(Qt::PointingHandCursor);
            m_tabButtons.push_back(btn);
            connect(btn, &QPushButton::clicked, this, [this, idx]() { switchTab(idx); });
            sb->addWidget(btn);
        };

        addTab("Performance", buildPerformancePage());
        addTab("Display",     buildDisplayPage());
        addTab("Appearance",  buildAppearancePage());
        addTab("Cursor",      buildCursorPage());
        addTab("Accounts",    buildAccountsPage());
        addTab("Date && Time", buildDateTimePage());
        addTab("System",      buildSystemPage());
        addTab("About",       buildAboutPage());
        addTab("Developer",   buildDeveloperPage());
        m_devTabBtn = m_tabButtons.last();
        m_devTabBtn->hide();
        sb->addStretch();

        root->addWidget(m_sidebar);
        root->addWidget(m_stack, 1);

        m_sliderTimer = new QTimer(this);
        m_sliderTimer->setSingleShot(true);
        m_sliderTimer->setInterval(55);
        connect(m_sliderTimer, &QTimer::timeout, this, [this]() {
            if (!m_hasPendingTheme) return;
            m_hasPendingTheme = false;
            m_hooks.onThemeChanged(m_pendingTheme);
        });

        m_liveTimer = new QTimer(this);
        connect(m_liveTimer, &QTimer::timeout, this, &SettingsWidget::updateLiveTelemetry);
        m_liveTimer->start(750);

        applyTheme(m_hooks.getTheme());
        QTimer::singleShot(0, this, &SettingsWidget::updateLiveTelemetry);
    }

    void openTabByName(const QString& name) {
        for (int i = 0; i < m_tabButtons.size(); ++i) {
            if (m_tabButtons[i]->text().compare(name, Qt::CaseInsensitive) == 0) {
                switchTab(i);
                return;
            }
        }
    }

    void applyTheme(const OSTheme& theme) {
        m_sidebar->setFixedWidth(theme.scaled(186));
        QString sideBg = theme.darkMode
            ? (theme.glassEnabled ? "rgba(18, 18, 22, 145)" : "#121216")
            : (theme.glassEnabled ? "rgba(244, 244, 246, 150)" : "#f4f4f5");
        int sbRad = qMax(0, qBound(0, theme.cornerRadius, 20) - 1);
        m_sidebar->setStyleSheet(QString(
            "background-color: %1; border-right: 1px solid %2; border-bottom-left-radius: %3px;")
            .arg(sideBg, theme.borderHex()).arg(sbRad));

        m_railHeader->setStyleSheet(QString(
            "color: %1; font-size: %2px; font-weight: 700; padding: 2px 8px; background: transparent;")
            .arg(theme.textPrimary()).arg(theme.scaledFont(13)));

        QString scrollStyle = QString(
            "QScrollArea { background: transparent; border: none; }"
            "QScrollBar:vertical { width: 5px; background: transparent; }"
            "QScrollBar::handle:vertical { background: %1; border-radius: 2px; min-height: 28px; }"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }")
            .arg(theme.borderHex());
        for (auto* sc : m_scrollAreas) sc->setStyleSheet(scrollStyle);

        for (QFrame* grp : m_groups) {
            grp->setStyleSheet(QString(
                "QFrame#SettingsGroup { background-color: %1; border: 1px solid %2; border-radius: 9px; }")
                .arg(theme.surfaceCard(), theme.borderHex()));
        }

        for (QFrame* div : m_dividers) {
            div->setStyleSheet(QString("background-color: %1; border: none;").arg(theme.borderHex()));
        }

        for (QFrame* tile : m_statTiles) {
            tile->setStyleSheet(QString(
                "QFrame#StatTile { background-color: %1; border: 1px solid %2; border-radius: 9px; }")
                .arg(theme.surfaceCard(), theme.borderHex()));
        }

        for (QLabel* l : m_pageTitles) {
            l->setStyleSheet(QString("color: %1; font-size: %2px; font-weight: 700; background: transparent;")
                .arg(theme.textPrimary()).arg(theme.scaledFont(16)));
        }
        for (QLabel* l : m_sectionTitles) {
            l->setStyleSheet(QString("color: %1; font-size: %2px; font-weight: 600; letter-spacing: 0.4px; background: transparent; padding-top: 4px;")
                .arg(theme.textSecondary()).arg(theme.scaledFont(10)));
        }
        for (QLabel* l : m_rowTitles) {
            l->setStyleSheet(QString("color: %1; font-size: %2px; font-weight: 500; background: transparent;")
                .arg(theme.textPrimary()).arg(theme.scaledFont(12)));
        }
        for (QLabel* l : m_rowSubs) {
            l->setStyleSheet(QString("color: %1; font-size: %2px; background: transparent;")
                .arg(theme.textSecondary()).arg(theme.scaledFont(11)));
        }
        for (QLabel* l : m_statValues) {
            l->setStyleSheet(QString("color: %1; font-size: %2px; font-weight: 700; font-family: monospace; background: transparent;")
                .arg(theme.textPrimary()).arg(theme.scaledFont(18)));
        }

        QString priStyle = QString(
            "QPushButton { background: %1; color: %2; border: none; border-radius: 6px; "
            "padding: 6px 13px; font-weight: 600; font-size: %3px; }"
            "QPushButton:hover { background: %4; }")
            .arg(theme.effectiveAccent(), theme.accentButtonText())
            .arg(theme.scaledFont(11))
            .arg(theme.accentHoverHex());
        for (QPushButton* b : m_primaryBtns) b->setStyleSheet(priStyle);

        QString secStyle = QString(
            "QPushButton { background: %1; color: %2; border: 1px solid %3; "
            "border-radius: 6px; padding: 5px 11px; font-size: %4px; font-weight: 500; }"
            "QPushButton:hover { background: %5; border-color: %6; }")
            .arg(theme.surfaceElevated(), theme.textPrimary(), theme.borderHex())
            .arg(theme.scaledFont(11))
            .arg(theme.hoverOverlay(), theme.effectiveAccent());
        for (QPushButton* b : m_secondaryBtns) b->setStyleSheet(secStyle);

        for (const auto& pair : m_accentBtns) {
            bool selected = (pair.second.compare(theme.accentHex, Qt::CaseInsensitive) == 0);
            QString fg = (theme.darkMode && pair.second.toLower() == "#18181b") ? "#f4f4f5" : pair.second;
            pair.first->setStyleSheet(QString(
                "QPushButton { background: %1; color: %2; border: %3px solid %4; "
                "border-radius: 6px; padding: 5px 10px; font-weight: 600; font-size: %5px; }"
                "QPushButton:hover { border-color: %6; }")
                .arg(theme.surfaceElevated(), fg)
                .arg(selected ? 2 : 1)
                .arg(selected ? fg : theme.borderHex())
                .arg(theme.scaledFont(11))
                .arg(fg));
        }

        QString sliderStyle = QString(
            "QSlider::groove:horizontal { height: 5px; background: %1; border-radius: 2px; }"
            "QSlider::sub-page:horizontal { background: %2; border-radius: 2px; }"
            "QSlider::handle:horizontal { width: 14px; height: 14px; margin: -5px 0; "
            "border-radius: 7px; background: %2; border: 2px solid %3; }")
            .arg(theme.darkMode ? "#3a3a44" : "#d4d4d8",
                 theme.effectiveAccent(),
                 theme.darkMode ? "#16161a" : "#ffffff");
        for (QSlider* s : m_sliders) s->setStyleSheet(sliderStyle);

        QString comboStyle = QString(
            "QComboBox, QSpinBox, QLineEdit { background: %1; color: %2; border: 1px solid %3; border-radius: 6px; padding: 5px 9px; font-size: %4px; }"
            "QLineEdit:focus { border-color: %6; }"
            "QComboBox QAbstractItemView { background: %5; color: %2; selection-background-color: %6; selection-color: %7; border: 1px solid %3; }")
            .arg(theme.surfaceElevated(), theme.textPrimary(), theme.borderHex())
            .arg(theme.scaledFont(11))
            .arg(theme.darkMode ? "#18181b" : "#ffffff", theme.effectiveAccent(), theme.accentButtonText());
        for (QWidget* w : m_inputWidgets) w->setStyleSheet(comboStyle);

        for (ToggleSwitch* sw : m_switches) {
            sw->setStyleColors(theme.effectiveAccent(), theme.darkMode);
        }

        refreshSegmentedButtons(theme);
        refreshAccountsUI();
        updateTabStyles(m_stack->currentIndex(), theme);
    }

protected:
    bool eventFilter(QObject* obj, QEvent* ev) override {
        if (ev->type() == QEvent::MouseButtonPress && !m_devUnlocked &&
            m_aboutTitleLbl && obj == m_aboutTitleLbl) {
            if (++m_aboutTapCount >= 7) {
                m_devUnlocked = true;
                if (m_devTabBtn) m_devTabBtn->show();
            }
        }
        return QWidget::eventFilter(obj, ev);
    }

private:
    Hooks m_hooks;
    QPushButton* m_devTabBtn = nullptr;
    QLabel* m_aboutTitleLbl = nullptr;
    int m_aboutTapCount = 0;
    bool m_devUnlocked = false;
    QFrame* m_sidebar = nullptr;
    QLabel* m_railHeader = nullptr;
    QStackedWidget* m_stack = nullptr;
    QTimer* m_liveTimer = nullptr;
    QTimer* m_sliderTimer = nullptr;
    OSTheme m_pendingTheme;
    bool m_hasPendingTheme = false;

    QVector<QScrollArea*> m_scrollAreas;
    QVector<QPushButton*> m_tabButtons;
    QVector<QFrame*> m_groups;
    QVector<QFrame*> m_dividers;
    QVector<QFrame*> m_statTiles;
    QVector<QLabel*> m_pageTitles;
    QVector<QLabel*> m_sectionTitles;
    QVector<QLabel*> m_rowTitles;
    QVector<QLabel*> m_rowSubs;
    QVector<QLabel*> m_statValues;
    QVector<QPushButton*> m_primaryBtns;
    QVector<QPushButton*> m_secondaryBtns;
    QVector<QPair<QPushButton*, QString>> m_accentBtns;
    QVector<QPair<QPushButton*, int>> m_hzBtns;
    QVector<QPair<QPushButton*, double>> m_speedBtns;
    QVector<QPair<QPushButton*, QString>> m_curStyleBtns;
    QVector<QPair<QPushButton*, QString>> m_curColorBtns;
    QVector<QSlider*> m_sliders;
    QVector<QWidget*> m_inputWidgets;
    QVector<ToggleSwitch*> m_switches;

    QLabel* m_fpsVal = nullptr;
    QLabel* m_fpsSub = nullptr;
    QLabel* m_resVal = nullptr;
    QLabel* m_resSub = nullptr;
    QLabel* m_cpuVal = nullptr;
    QLabel* m_cpuSub = nullptr;
    QLabel* m_ramVal = nullptr;
    QLabel* m_ramSub = nullptr;

    QLabel* m_wpLabel = nullptr;
    QLabel* m_fontLabel = nullptr;
    QLabel* m_iconSizeLabel = nullptr;
    QLabel* m_scaleValLabel = nullptr;
    QLabel* m_tbOpacityLbl = nullptr;
    QLabel* m_tbHeightLbl = nullptr;
    QLabel* m_radiusLbl = nullptr;
    QLabel* m_blurLbl = nullptr;
    QLabel* m_clockPreview = nullptr;

    QLabel* m_cursorPreviewBox = nullptr;
    QLabel* m_cursorSizeLbl = nullptr;

    QLabel* m_accAvatarLbl = nullptr;
    QLabel* m_accNameLbl = nullptr;
    QLabel* m_accMetaLbl = nullptr;
    QVBoxLayout* m_accListLayout = nullptr;

    QComboBox* m_fontFamCombo = nullptr;
    bool m_fontsPopulated = false;
    QComboBox* m_tzCombo = nullptr;
    bool m_tzPopulated = false;
    QVBoxLayout* m_devGroupLay = nullptr;
    bool m_devPopulated = false;

    quint64 m_prevIdle = 0;
    quint64 m_prevTotal = 0;

    double sampleCpuPercent() {
        QFile f("/proc/stat");
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return 0.0;
        QString line = QString::fromUtf8(f.readLine());
        QStringList p = line.split(' ', Qt::SkipEmptyParts);
        if (p.size() < 5) return 0.0;
        quint64 user = p[1].toULongLong();
        quint64 nice = p[2].toULongLong();
        quint64 sys  = p[3].toULongLong();
        quint64 idle = p[4].toULongLong();
        quint64 iow  = p.size() > 5 ? p[5].toULongLong() : 0;
        quint64 irq  = p.size() > 6 ? p[6].toULongLong() : 0;
        quint64 sirq = p.size() > 7 ? p[7].toULongLong() : 0;
        quint64 total = user + nice + sys + idle + iow + irq + sirq;
        quint64 idleAll = idle + iow;
        double pct = 0.0;
        if (m_prevTotal > 0 && total > m_prevTotal) {
            quint64 dTotal = total - m_prevTotal;
            quint64 dIdle = idleAll - m_prevIdle;
            pct = 100.0 * double(dTotal - dIdle) / double(dTotal);
        }
        m_prevIdle = idleAll;
        m_prevTotal = total;
        return qBound(0.0, pct, 100.0);
    }

    QPair<double, QString> sampleMemory() {
        double procMb = 0.0;
        QFile sf("/proc/self/status");
        if (sf.open(QIODevice::ReadOnly | QIODevice::Text)) {
            for (const QByteArray& line : sf.readAll().split('\n')) {
                if (line.startsWith("VmRSS:")) {
                    QStringList p = QString::fromUtf8(line).split(' ', Qt::SkipEmptyParts);
                    if (p.size() >= 2) procMb = p[1].toDouble() / 1024.0;
                    break;
                }
            }
        }
        double totalMb = 0.0, availMb = 0.0;
        QFile mf("/proc/meminfo");
        if (mf.open(QIODevice::ReadOnly | QIODevice::Text)) {
            for (const QByteArray& line : mf.readAll().split('\n')) {
                if (line.startsWith("MemTotal:")) {
                    QStringList p = QString::fromUtf8(line).split(' ', Qt::SkipEmptyParts);
                    if (p.size() >= 2) totalMb = p[1].toDouble() / 1024.0;
                } else if (line.startsWith("MemAvailable:")) {
                    QStringList p = QString::fromUtf8(line).split(' ', Qt::SkipEmptyParts);
                    if (p.size() >= 2) availMb = p[1].toDouble() / 1024.0;
                }
            }
        }
        double usedGb = (totalMb - availMb) / 1024.0;
        double totalGb = totalMb / 1024.0;
        return {procMb, QString("System: %1 / %2 GB").arg(usedGb, 0, 'f', 1).arg(totalGb, 0, 'f', 1)};
    }

    void updateLiveTelemetry() {
        if (!isVisible()) return;
        OSTheme t = m_hooks.getTheme();

        if (m_clockPreview) {
            m_clockPreview->setText(t.formattedClock().replace('\n', "  ·  "));
        }

        if (m_fpsVal && m_hooks.getPerfSnapshot) {
            PerfSnapshot s = m_hooks.getPerfSnapshot();
            m_fpsVal->setText(QString("%1 FPS").arg(qRound(s.fps)));
            m_fpsSub->setText(QString("%1 ms  ·  Target %2")
                .arg(s.frameMs, 0, 'f', 1)
                .arg(t.targetHz > 0 ? QString("%1 Hz").arg(t.targetHz) : "Max"));

            m_resVal->setText(QString("%1 × %2").arg(s.winW).arg(s.winH));
            m_resSub->setText(QString("Display: %1×%2 @ %3 Hz")
                .arg(s.screenW).arg(s.screenH).arg(s.screenHz));

            double cpu = sampleCpuPercent();
            m_cpuVal->setText(QString("%1%").arg(cpu, 0, 'f', 1));
            m_cpuSub->setText(QString("%1 active window%2").arg(s.openWindows).arg(s.openWindows == 1 ? "" : "s"));

            auto [procMb, sysStr] = sampleMemory();
            m_ramVal->setText(QString("%1 MB").arg(procMb, 0, 'f', 0));
            m_ramSub->setText(sysStr);
        }
    }

    void refreshSegmentedButtons(const OSTheme& theme) {
        auto stylePill = [&](QPushButton* b, bool active) {
            b->setStyleSheet(QString(
                "QPushButton { background: %1; color: %2; border: 1px solid %3; "
                "border-radius: 6px; padding: 5px 11px; font-size: %4px; font-weight: %5; }"
                "QPushButton:hover { border-color: %6; }")
                .arg(active ? theme.effectiveAccent() : theme.surfaceElevated(),
                     active ? theme.accentButtonText() : theme.textPrimary(),
                     active ? theme.effectiveAccent() : theme.borderHex())
                .arg(theme.scaledFont(11))
                .arg(active ? "600" : "500")
                .arg(theme.effectiveAccent()));
        };
        for (const auto& pair : m_hzBtns) stylePill(pair.first, theme.targetHz == pair.second);
        for (const auto& pair : m_speedBtns) stylePill(pair.first, qAbs(theme.animSpeed - pair.second) < 0.05);
        for (const auto& pair : m_curStyleBtns) stylePill(pair.first, theme.cursorStyle == pair.second);
        for (const auto& pair : m_curColorBtns) stylePill(pair.first, theme.cursorColorMode == pair.second);
        refreshCursorPreview(theme);
    }

    void updateTabStyles(int activeIdx, const OSTheme& theme) {
        for (int i = 0; i < m_tabButtons.size(); ++i) {
            bool active = (i == activeIdx);
            QString activeBg = theme.darkMode
                ? "rgba(255, 255, 255, 16)"
                : "rgba(24, 24, 27, 12)";
            m_tabButtons[i]->setStyleSheet(QString(
                "QPushButton { background: %1; color: %2; text-align: left; "
                "border: none; border-radius: 7px; padding: 8px 10px; font-size: %3px; font-weight: %4; }"
                "QPushButton:hover { background: %5; color: %6; }")
                .arg(active ? activeBg : "transparent")
                .arg(active ? theme.textPrimary() : theme.textSecondary())
                .arg(theme.scaledFont(12))
                .arg(active ? "600" : "500")
                .arg(theme.hoverOverlay(), theme.textPrimary()));
        }
    }

    void ensureFontsPopulated() {
        if (m_fontsPopulated || !m_fontFamCombo) return;
        m_fontsPopulated = true;
        QString curFam = m_hooks.getTheme().fontFamily;
        m_fontFamCombo->blockSignals(true);
        QStringList allFams = QFontDatabase::families();
        QStringList featured = {"Inter", "Roboto", "Ubuntu", "Noto Sans", "DejaVu Sans", "Liberation Sans", "JetBrains Mono", "Fira Code", "DejaVu Sans Mono"};
        for (const QString& ff : featured) {
            if (allFams.contains(ff) && m_fontFamCombo->findData(ff) < 0) m_fontFamCombo->addItem(ff, ff);
        }
        for (const QString& ff : allFams) {
            if (!featured.contains(ff) && m_fontFamCombo->findData(ff) < 0) m_fontFamCombo->addItem(ff, ff);
        }
        if (curFam.isEmpty()) {
            m_fontFamCombo->setCurrentIndex(0);
        } else {
            int fi = m_fontFamCombo->findData(curFam);
            if (fi >= 0) m_fontFamCombo->setCurrentIndex(fi);
        }
        m_fontFamCombo->blockSignals(false);
    }

    void ensureTimeZonesPopulated() {
        if (m_tzPopulated || !m_tzCombo) return;
        m_tzPopulated = true;
        QString curTz = m_hooks.getTheme().timeZoneId;
        m_tzCombo->blockSignals(true);
        QStringList popular = {"UTC", "Asia/Kolkata", "Asia/Dubai", "Asia/Singapore", "Asia/Tokyo",
                               "Europe/London", "Europe/Berlin", "America/New_York", "America/Los_Angeles"};
        for (const QByteArray& id : QTimeZone::availableTimeZoneIds()) {
            QString s = QString::fromUtf8(id);
            if (!popular.contains(s) && m_tzCombo->findText(s) < 0) m_tzCombo->addItem(s);
        }
        m_tzCombo->setCurrentText(curTz.isEmpty() ? "Local" : curTz);
        m_tzCombo->blockSignals(false);
    }

    void ensureDeveloperPopulated() {
        if (m_devPopulated || !m_devGroupLay) return;
        m_devPopulated = true;
        TosHostInfo hi{};
        tos_probe_host(&hi);

        QString tierStr = (hi.sandbox_tier == 1) ? "Tier 1 (namespace + pivot_root)"
                        : (hi.sandbox_tier == 2) ? "Tier 2 (env + seccomp)"
                        : "Tier 3 (env-only)";

        QList<QPair<QString, QString>> rows = {
            {"CPU Architecture", hi.arch},
            {"Display Backend",  QGuiApplication::platformName()},
            {"Host C Library",   hi.is_bionic ? "Android Bionic (Termux)" : "glibc"},
            {"Dynamic Linker",   hi.glibc_loader[0] ? QString::fromUtf8(hi.glibc_loader) : "None detected"},
            {"Sandbox Tier",     tierStr},
            {"Termux proot",     hi.has_proot ? (hi.proot_rootfs[0] ? QString::fromUtf8(hi.proot_rootfs) : "Available (no rootfs)") : "Not active"}
        };

        bool first = true;
        for (const auto& [k, v] : rows) {
            auto* row = addGroupRow(m_devGroupLay, k, "", !first);
            first = false;
            auto* vl = new QLabel(v, m_devGroupLay->parentWidget());
            m_rowSubs.push_back(vl);
            row->addWidget(vl);
        }
        applyTheme(m_hooks.getTheme());
    }

    void switchTab(int idx) {
        if (idx == m_stack->currentIndex()) return;
        m_stack->setCurrentIndex(idx);
        updateTabStyles(idx, m_hooks.getTheme());
        if (idx == 0) updateLiveTelemetry();
        else if (idx == 1) ensureFontsPopulated();
        else if (idx == 5) ensureTimeZonesPopulated();
        else if (idx == 8) ensureDeveloperPopulated();
    }

    void addPageHeader(QVBoxLayout* lay, const QString& title, const QString& subtitle) {
        auto* h = new QLabel(title, this);
        m_pageTitles.push_back(h);
        lay->addWidget(h);
        if (!subtitle.isEmpty()) {
            auto* s = new QLabel(subtitle, this);
            m_rowSubs.push_back(s);
            lay->addWidget(s);
        }
        lay->addSpacing(4);
    }

    QVBoxLayout* beginGroup(QVBoxLayout* parentLay, const QString& sectionLabel = "") {
        if (!sectionLabel.isEmpty()) {
            auto* sec = new QLabel(sectionLabel.toUpper(), this);
            m_sectionTitles.push_back(sec);
            parentLay->addWidget(sec);
        }
        auto* box = new QFrame(this);
        box->setObjectName("SettingsGroup");
        m_groups.push_back(box);
        auto* bl = new QVBoxLayout(box);
        bl->setContentsMargins(0, 0, 0, 0);
        bl->setSpacing(0);
        parentLay->addWidget(box);
        return bl;
    }

    void addGroupDivider(QVBoxLayout* groupLay) {
        auto* d = new QFrame(this);
        d->setFixedHeight(1);
        m_dividers.push_back(d);
        groupLay->addWidget(d);
    }

    QHBoxLayout* addGroupRow(QVBoxLayout* groupLay, const QString& title, const QString& subtitle = "", bool addDividerBefore = true) {
        if (addDividerBefore && groupLay->count() > 0) addGroupDivider(groupLay);
        auto* rowW = new QWidget(this);
        rowW->setStyleSheet("background: transparent;");
        auto* rl = new QHBoxLayout(rowW);
        rl->setContentsMargins(16, 12, 16, 12);
        rl->setSpacing(12);

        auto* textCol = new QVBoxLayout();
        textCol->setSpacing(2);
        auto* tl = new QLabel(title, rowW);
        m_rowTitles.push_back(tl);
        textCol->addWidget(tl);
        if (!subtitle.isEmpty()) {
            auto* sl = new QLabel(subtitle, rowW);
            sl->setWordWrap(true);
            m_rowSubs.push_back(sl);
            textCol->addWidget(sl);
        }
        rl->addLayout(textCol, 1);
        groupLay->addWidget(rowW);
        return rl;
    }

    QPushButton* makeSecondaryBtn(const QString& text, QWidget* parent) {
        auto* b = new QPushButton(text, parent);
        b->setCursor(Qt::PointingHandCursor);
        m_secondaryBtns.push_back(b);
        return b;
    }

    QFrame* makeStatTile(const QString& title, QLabel*& valOut, QLabel*& subOut) {
        auto* f = new QFrame(this);
        f->setObjectName("StatTile");
        m_statTiles.push_back(f);
        auto* fl = new QVBoxLayout(f);
        fl->setContentsMargins(14, 12, 14, 12);
        fl->setSpacing(4);

        auto* t = new QLabel(title.toUpper(), f);
        m_sectionTitles.push_back(t);
        valOut = new QLabel("--", f);
        m_statValues.push_back(valOut);
        subOut = new QLabel("Measuring...", f);
        m_rowSubs.push_back(subOut);

        fl->addWidget(t);
        fl->addWidget(valOut);
        fl->addWidget(subOut);
        return f;
    }

    QWidget* buildPerformancePage() {
        OSTheme current = m_hooks.getTheme();
        auto* page = new QWidget(this);
        auto* lay = new QVBoxLayout(page);
        lay->setContentsMargins(24, 20, 24, 20);
        lay->setSpacing(12);

        addPageHeader(lay, "Performance & Telemetry", "Live frame pacing, display resolution, and system resource monitor.");

        auto* grid = new QGridLayout();
        grid->setSpacing(10);
        grid->addWidget(makeStatTile("Frame Rate", m_fpsVal, m_fpsSub), 0, 0);
        grid->addWidget(makeStatTile("Resolution", m_resVal, m_resSub), 0, 1);
        grid->addWidget(makeStatTile("CPU Load",   m_cpuVal, m_cpuSub), 1, 0);
        grid->addWidget(makeStatTile("T OS Memory", m_ramVal, m_ramSub), 1, 1);
        lay->addLayout(grid);

        auto* g1 = beginGroup(lay, "Motion & Rendering");

        auto* hzRow = addGroupRow(g1, "Target Refresh Rate", "Pacing target for UI animations and compositor updates.", false);
        for (const auto& [lbl, hz] : QList<QPair<QString, int>>{{"60 Hz", 60}, {"90 Hz", 90}, {"120 Hz", 120}, {"Max", 0}}) {
            auto* b = new QPushButton(lbl, page);
            b->setCursor(Qt::PointingHandCursor);
            m_hzBtns.push_back({b, hz});
            connect(b, &QPushButton::clicked, this, [this, hz]() {
                OSTheme t = m_hooks.getTheme();
                t.targetHz = hz;
                m_hooks.onThemeChanged(t);
            });
            hzRow->addWidget(b);
        }

        auto* spRow = addGroupRow(g1, "Animation Speed", "Controls open, close, and launcher slide duration.");
        for (const auto& [lbl, spd] : QList<QPair<QString, double>>{{"Off", 0.0}, {"Fast", 0.65}, {"Smooth", 1.0}, {"Relaxed", 1.35}}) {
            auto* b = new QPushButton(lbl, page);
            b->setCursor(Qt::PointingHandCursor);
            m_speedBtns.push_back({b, spd});
            connect(b, &QPushButton::clicked, this, [this, spd]() {
                OSTheme t = m_hooks.getTheme();
                t.animSpeed = spd;
                m_hooks.onThemeChanged(t);
            });
            spRow->addWidget(b);
        }

        auto* hudRow = addGroupRow(g1, "Desktop Performance HUD", "Show a compact FPS, resolution, and RAM pill in the top-right corner.");
        auto* hudToggle = new ToggleSwitch(current.showPerfHud, page);
        m_switches.push_back(hudToggle);
        hudToggle->onToggled = [this](bool on) {
            OSTheme t = m_hooks.getTheme();
            t.showPerfHud = on;
            m_hooks.onThemeChanged(t);
        };
        hudRow->addWidget(hudToggle);

        auto* glassRow = addGroupRow(g1, "Translucent Glass Compositing", "Disable for maximum raw throughput on older integrated GPUs.");
        auto* glassToggle = new ToggleSwitch(current.glassEnabled, page);
        m_switches.push_back(glassToggle);
        glassToggle->onToggled = [this](bool on) {
            OSTheme t = m_hooks.getTheme();
            t.glassEnabled = on;
            m_hooks.onThemeChanged(t);
        };
        glassRow->addWidget(glassToggle);

        auto* hibRow = addGroupRow(g1, "Memory Saver (Hibernate)", "Closes background windows and purges cached pixmaps.");
        auto* hibBtn = makeSecondaryBtn("Hibernate Now", page);
        connect(hibBtn, &QPushButton::clicked, this, [this]() {
            if (m_hooks.onTriggerHibernate) m_hooks.onTriggerHibernate();
        });
        hibRow->addWidget(hibBtn);

        lay->addStretch();
        return page;
    }

    QWidget* buildDisplayPage() {
        OSTheme current = m_hooks.getTheme();
        auto* page = new QWidget(this);
        auto* lay = new QVBoxLayout(page);
        lay->setContentsMargins(24, 20, 24, 20);
        lay->setSpacing(12);

        addPageHeader(lay, "Display & Scaling", "Adjust shell resolution, DPI scale, and typography.");

        auto* g1 = beginGroup(lay, "Window & Resolution");

        auto* resRow = addGroupRow(g1, "Resolution Presets", "Choose a standard window resolution or toggle native fullscreen.", false);
        auto* resCombo = new QComboBox(page);
        resCombo->setFixedWidth(185);
        const QList<QPair<QString, QSize>> presets = {
            {"800 × 600 (SVGA)",       {800, 600}},
            {"1024 × 600 (Compact)",   {1024, 600}},
            {"1024 × 768 (4:3)",       {1024, 768}},
            {"1280 × 720 (HD 720p)",   {1280, 720}},
            {"1280 × 800 (WXGA)",      {1280, 800}},
            {"1366 × 768 (Laptop HD)", {1366, 768}},
            {"1440 × 900 (WXGA+)",     {1440, 900}},
            {"1480 × 820 (T OS Default)", {1480, 820}},
            {"1600 × 900 (HD+)",       {1600, 900}},
            {"1680 × 1050 (WSXGA+)",   {1680, 1050}},
            {"1920 × 1080 (Full HD)",  {1920, 1080}},
            {"2560 × 1440 (QHD)",      {2560, 1440}},
            {"Fit Available Screen",   {0, 0}}
        };
        PerfSnapshot snap = m_hooks.getPerfSnapshot ? m_hooks.getPerfSnapshot() : PerfSnapshot{};
        int curW = snap.winW > 0 ? snap.winW : 1480;
        int curH = snap.winH > 0 ? snap.winH : 820;
        int matchedIdx = 7;
        for (int i = 0; i < presets.size(); ++i) {
            resCombo->addItem(presets[i].first, presets[i].second);
            if (presets[i].second == QSize(curW, curH)) matchedIdx = i;
        }
        resCombo->setCurrentIndex(matchedIdx);
        m_inputWidgets.push_back(resCombo);

        auto* applyResBtn = makeSecondaryBtn("Apply", page);
        connect(applyResBtn, &QPushButton::clicked, this, [this, resCombo]() {
            QSize sz = resCombo->currentData().toSize();
            if (sz.width() <= 0 || sz.height() <= 0) {
                QRect avail = QGuiApplication::primaryScreen()
                    ? QGuiApplication::primaryScreen()->availableGeometry()
                    : QRect(0, 0, 1280, 720);
                m_hooks.onSetResolution(avail.width(), avail.height());
            } else {
                m_hooks.onSetResolution(sz.width(), sz.height());
            }
        });

        auto* fsBtn = new QPushButton("Fullscreen (F11)", page);
        fsBtn->setCursor(Qt::PointingHandCursor);
        m_primaryBtns.push_back(fsBtn);
        connect(fsBtn, &QPushButton::clicked, this, [this]() { m_hooks.onToggleFullscreen(); });

        resRow->addWidget(resCombo);
        resRow->addWidget(applyResBtn);
        resRow->addWidget(fsBtn);

        auto* custRow = addGroupRow(g1, "Custom Resolution", "Enter any exact width and height for the T OS window.");
        auto* wSpin = new QSpinBox(page);
        wSpin->setRange(640, 3840);
        wSpin->setSingleStep(20);
        wSpin->setPrefix("W: ");
        wSpin->setValue(curW);
        auto* hSpin = new QSpinBox(page);
        hSpin->setRange(480, 2160);
        hSpin->setSingleStep(20);
        hSpin->setPrefix("H: ");
        hSpin->setValue(curH);
        m_inputWidgets.push_back(wSpin);
        m_inputWidgets.push_back(hSpin);
        auto* applyCustBtn = makeSecondaryBtn("Set Custom", page);
        connect(applyCustBtn, &QPushButton::clicked, this, [this, wSpin, hSpin]() {
            m_hooks.onSetResolution(wSpin->value(), hSpin->value());
        });
        custRow->addWidget(wSpin);
        custRow->addWidget(hSpin);
        custRow->addWidget(applyCustBtn);

        auto* scRow = addGroupRow(g1, "Interface Scale", "Scales taskbar, window headers, and launcher proportions.");
        auto* scSlider = new QSlider(Qt::Horizontal, page);
        scSlider->setFixedWidth(160);
        scSlider->setRange(75, 135);
        scSlider->setSingleStep(5);
        scSlider->setValue(qRound(current.desktopScale * 100));
        m_sliders.push_back(scSlider);
        m_scaleValLabel = new QLabel(QString::number(qRound(current.desktopScale * 100)) + "%", page);
        m_scaleValLabel->setFixedWidth(42);
        m_scaleValLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_rowTitles.push_back(m_scaleValLabel);
        connect(scSlider, &QSlider::valueChanged, this, [this](int pct) {
            m_scaleValLabel->setText(QString::number(pct) + "%");
            m_pendingTheme = m_hasPendingTheme ? m_pendingTheme : m_hooks.getTheme();
            m_pendingTheme.desktopScale = pct / 100.0;
            m_hasPendingTheme = true;
            if (!m_sliderTimer->isActive()) m_sliderTimer->start();
        });
        connect(scSlider, &QSlider::sliderReleased, this, [this]() {
            if (m_hasPendingTheme) {
                m_sliderTimer->stop();
                m_hasPendingTheme = false;
                m_hooks.onThemeChanged(m_pendingTheme);
            }
        });
        scRow->addWidget(scSlider);
        scRow->addWidget(m_scaleValLabel);

        auto* g2 = beginGroup(lay, "Icons & Typography");

        auto* iconRow = addGroupRow(g2, "Desktop Icon Size", "Adjusts icon grid cell dimensions.", false);
        m_iconSizeLabel = new QLabel(QString::number(current.iconSize) + "px", page);
        m_rowSubs.push_back(m_iconSizeLabel);
        auto* btnDec = makeSecondaryBtn("−", page);
        auto* btnInc = makeSecondaryBtn("+", page);
        connect(btnDec, &QPushButton::clicked, this, [this]() {
            OSTheme t = m_hooks.getTheme();
            t.iconSize = qMax(74, t.iconSize - 8);
            m_iconSizeLabel->setText(QString::number(t.iconSize) + "px");
            m_hooks.onThemeChanged(t);
        });
        connect(btnInc, &QPushButton::clicked, this, [this]() {
            OSTheme t = m_hooks.getTheme();
            t.iconSize = qMin(138, t.iconSize + 8);
            m_iconSizeLabel->setText(QString::number(t.iconSize) + "px");
            m_hooks.onThemeChanged(t);
        });
        iconRow->addWidget(m_iconSizeLabel);
        iconRow->addWidget(btnDec);
        iconRow->addWidget(btnInc);

        auto* visRow = addGroupRow(g2, "Show Desktop Icons", "Toggle visibility of app shortcuts and desktop files.");
        auto* visToggle = new ToggleSwitch(current.showDesktopIcons, page);
        m_switches.push_back(visToggle);
        visToggle->onToggled = [this](bool show) {
            OSTheme t = m_hooks.getTheme();
            t.showDesktopIcons = show;
            m_hooks.onThemeChanged(t);
        };
        visRow->addWidget(visToggle);

        auto* fontRow = addGroupRow(g2, "System Font Size", "Base text size across apps and menus.");
        m_fontLabel = new QLabel(QString::number(current.fontSize) + "px", page);
        m_rowSubs.push_back(m_fontLabel);
        auto* fDec = makeSecondaryBtn("A-", page);
        auto* fInc = makeSecondaryBtn("A+", page);
        connect(fDec, &QPushButton::clicked, this, [this]() {
            OSTheme t = m_hooks.getTheme();
            t.fontSize = qMax(11, t.fontSize - 1);
            m_fontLabel->setText(QString::number(t.fontSize) + "px");
            m_hooks.onThemeChanged(t);
        });
        connect(fInc, &QPushButton::clicked, this, [this]() {
            OSTheme t = m_hooks.getTheme();
            t.fontSize = qMin(16, t.fontSize + 1);
            m_fontLabel->setText(QString::number(t.fontSize) + "px");
            m_hooks.onThemeChanged(t);
        });
        fontRow->addWidget(m_fontLabel);
        fontRow->addWidget(fDec);
        fontRow->addWidget(fInc);

        auto* famRow = addGroupRow(g2, "System Font Family", "Pick any installed font or load a custom .ttf / .otf file.");
        auto* famCombo = new QComboBox(page);
        m_fontFamCombo = famCombo;
        famCombo->setFixedWidth(185);
        famCombo->setEditable(true);
        famCombo->addItem("System Default", "");
        if (!current.fontFamily.isEmpty()) {
            famCombo->addItem(current.fontFamily, current.fontFamily);
            famCombo->setCurrentIndex(1);
        } else {
            famCombo->setCurrentIndex(0);
        }
        m_inputWidgets.push_back(famCombo);

        connect(famCombo, QOverload<int>::of(&QComboBox::activated), this, [this, famCombo](int idx) {
            if (idx < 0) return;
            OSTheme t = m_hooks.getTheme();
            QString fam = famCombo->itemData(idx).toString();
            if (fam.isEmpty() && famCombo->itemText(idx) != "System Default") {
                fam = famCombo->itemText(idx).trimmed();
            }
            t.fontFamily = fam;
            if (fam.isEmpty()) t.customFontPath.clear();
            m_hooks.onThemeChanged(t);
        });

        auto* loadFontBtn = makeSecondaryBtn("Load .ttf/.otf...", page);
        connect(loadFontBtn, &QPushButton::clicked, this, [this, famCombo]() {
            OSTheme curT = m_hooks.getTheme();
            QString fontFile = pickOpenFile(curT, "Load Custom Font", OSPath::activeHome(curT.sandboxMode),
                                            "Font Files (*.ttf *.otf *.ttc)");
            if (fontFile.isEmpty()) return;

            QString fontsDir = QDir(OSPath::sandboxRoot()).filePath(".fonts");
            QDir().mkpath(fontsDir);
            QString dstPath = QDir(fontsDir).filePath(QFileInfo(fontFile).fileName());
            if (QFileInfo(fontFile).absoluteFilePath() != QFileInfo(dstPath).absoluteFilePath()) {
                if (QFile::exists(dstPath)) QFile::remove(dstPath);
                QFile::copy(fontFile, dstPath);
            }

            QString loadedFamily = loadCustomFontFile(dstPath);
            if (loadedFamily.isEmpty()) {
                QMessageBox::warning(this->window(), "Font Load Failed",
                    "Could not load this font file. Make sure it is a valid .ttf or .otf font.");
                return;
            }

            int idx = famCombo->findData(loadedFamily);
            if (idx < 0) {
                famCombo->addItem(loadedFamily, loadedFamily);
                idx = famCombo->count() - 1;
            }
            famCombo->blockSignals(true);
            famCombo->setCurrentIndex(idx);
            famCombo->blockSignals(false);

            OSTheme t = m_hooks.getTheme();
            t.fontFamily = loadedFamily;
            t.customFontPath = dstPath;
            m_hooks.onThemeChanged(t);
        });

        auto* resetFontBtn = makeSecondaryBtn("Reset", page);
        connect(resetFontBtn, &QPushButton::clicked, this, [this, famCombo]() {
            famCombo->blockSignals(true);
            famCombo->setCurrentIndex(0);
            famCombo->blockSignals(false);
            OSTheme t = m_hooks.getTheme();
            t.fontFamily.clear();
            t.customFontPath.clear();
            m_hooks.onThemeChanged(t);
        });

        famRow->addWidget(famCombo);
        famRow->addWidget(loadFontBtn);
        famRow->addWidget(resetFontBtn);

        lay->addStretch();
        return page;
    }

    QWidget* buildAppearancePage() {
        OSTheme current = m_hooks.getTheme();
        auto* page = new QWidget(this);
        auto* lay = new QVBoxLayout(page);
        lay->setContentsMargins(24, 20, 24, 20);
        lay->setSpacing(12);

        addPageHeader(lay, "Appearance", "Theme polarity, wallpaper, accent color, and panel geometry.");

        auto* g1 = beginGroup(lay, "Theme & Backdrop");

        auto* darkRow = addGroupRow(g1, "Dark Mode", "Switch windows, launcher, and panels between dark and light.", false);
        auto* darkToggle = new ToggleSwitch(current.darkMode, page);
        m_switches.push_back(darkToggle);
        darkToggle->onToggled = [this](bool on) {
            OSTheme t = m_hooks.getTheme();
            t.darkMode = on;
            m_hooks.onThemeChanged(t);
        };
        darkRow->addWidget(darkToggle);

        auto* wpRow = addGroupRow(g1, "Wallpaper", "Active: " + current.backdropPreset.toUpper());
        m_wpLabel = new QLabel("", page);
        m_wpLabel->hide();
        auto* pickBtn = new QPushButton("Choose Image...", page);
        pickBtn->setCursor(Qt::PointingHandCursor);
        m_primaryBtns.push_back(pickBtn);
        connect(pickBtn, &QPushButton::clicked, this, [this]() { m_hooks.onPickWallpaper(); });
        wpRow->addWidget(pickBtn);
        for (const auto& [label, id] : QList<QPair<QString, QString>>{{"Studio", "studio"}, {"Pure", "white"}, {"Paper", "paper"}, {"Mist", "mist"}}) {
            auto* b = makeSecondaryBtn(label, page);
            connect(b, &QPushButton::clicked, this, [this, id]() {
                OSTheme t = m_hooks.getTheme();
                t.backdropPreset = id;
                t.wallpaperPath.clear();
                m_hooks.onThemeChanged(t);
            });
            wpRow->addWidget(b);
        }

        auto* accRow = addGroupRow(g1, "Accent Color", "Applied to active selections, toggles, and focus outlines.");
        for (const auto& [label, hex] : QList<QPair<QString, QString>>{
                {"Cobalt", "#3b82f6"}, {"Emerald", "#10b981"}, {"Violet", "#8b5cf6"}, {"Rose", "#f43f5e"}, {"Amber", "#f59e0b"}}) {
            auto* b = new QPushButton(label, page);
            b->setCursor(Qt::PointingHandCursor);
            m_accentBtns.push_back({b, hex});
            connect(b, &QPushButton::clicked, this, [this, hex]() {
                OSTheme t = m_hooks.getTheme();
                t.accentHex = hex;
                m_hooks.onThemeChanged(t);
            });
            accRow->addWidget(b);
        }
        auto* customAcc = makeSecondaryBtn("Custom...", page);
        connect(customAcc, &QPushButton::clicked, this, [this]() {
            OSTheme curT = m_hooks.getTheme();
            QColorDialog dlg(QColor(curT.accentHex), this->window());
            dlg.setWindowTitle("Pick Accent Color");
            dlg.setOption(QColorDialog::DontUseNativeDialog, true);
            dlg.setStyleSheet(buildGlobalDialogStyle(curT));
            if (dlg.exec() == QDialog::Accepted && dlg.selectedColor().isValid()) {
                OSTheme t = m_hooks.getTheme();
                t.accentHex = dlg.selectedColor().name();
                m_hooks.onThemeChanged(t);
            }
        });
        accRow->addWidget(customAcc);

        auto* g2 = beginGroup(lay, "Panel & Surfaces");

        auto addSliderSetting = [&](QVBoxLayout* grp, const QString& title, const QString& sub,
                                    int minV, int maxV, int initV, const QString& unit,
                                    QLabel*& valLbl, std::function<void(OSTheme&, int)> setter, bool divBefore = true) {
            auto* row = addGroupRow(grp, title, sub, divBefore);
            auto* sl = new QSlider(Qt::Horizontal, page);
            sl->setFixedWidth(160);
            sl->setRange(minV, maxV);
            sl->setValue(initV);
            m_sliders.push_back(sl);
            valLbl = new QLabel(QString::number(initV) + unit, page);
            valLbl->setFixedWidth(42);
            valLbl->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_rowTitles.push_back(valLbl);
            connect(sl, &QSlider::valueChanged, this, [this, valLbl, unit, setter](int val) {
                valLbl->setText(QString::number(val) + unit);
                m_pendingTheme = m_hasPendingTheme ? m_pendingTheme : m_hooks.getTheme();
                setter(m_pendingTheme, val);
                m_hasPendingTheme = true;
                if (!m_sliderTimer->isActive()) m_sliderTimer->start();
            });
            connect(sl, &QSlider::sliderReleased, this, [this]() {
                if (m_hasPendingTheme) {
                    m_sliderTimer->stop();
                    m_hasPendingTheme = false;
                    m_hooks.onThemeChanged(m_pendingTheme);
                }
            });
            row->addWidget(sl);
            row->addWidget(valLbl);
        };

        addSliderSetting(g2, "Glass Blur Radius", "Blur strength behind translucent panels.", 8, 60, current.glassBlur, "px",
                         m_blurLbl, [](OSTheme& t, int v) { t.glassBlur = v; }, false);
        addSliderSetting(g2, "Taskbar Opacity", "Translucency of the bottom taskbar.", 15, 100, current.taskbarOpacity, "%",
                         m_tbOpacityLbl, [](OSTheme& t, int v) { t.taskbarOpacity = v; });
        addSliderSetting(g2, "Taskbar Height", "Height of the bottom panel.", 38, 60, current.taskbarHeight, "px",
                         m_tbHeightLbl, [](OSTheme& t, int v) { t.taskbarHeight = v; });
        addSliderSetting(g2, "Corner Radius", "Roundness of windows and popups.", 0, 20, qBound(0, current.cornerRadius, 20), "px",
                         m_radiusLbl, [](OSTheme& t, int v) { t.cornerRadius = v; });

        lay->addStretch();
        return page;
    }

    void refreshCursorPreview(const OSTheme& theme) {
        if (!m_cursorPreviewBox) return;
        m_cursorPreviewBox->setStyleSheet(QString(
            "background: %1; border: 1px solid %2; border-radius: 10px;")
            .arg(theme.darkMode ? "#0f1016" : "#eef0f4", theme.borderHex()));
        if (!theme.customCursor) {
            m_cursorPreviewBox->setPixmap(QPixmap());
            m_cursorPreviewBox->setText("System Default");
            return;
        }
        m_cursorPreviewBox->setText("");
        auto [pm, hot] = OSIcons::cursorPixmap(theme, qBound(20, theme.cursorSize, 44));
        Q_UNUSED(hot);
        m_cursorPreviewBox->setPixmap(pm);
    }

    QWidget* buildCursorPage() {
        OSTheme current = m_hooks.getTheme();
        auto* page = new QWidget(this);
        auto* lay = new QVBoxLayout(page);
        lay->setContentsMargins(24, 20, 24, 20);
        lay->setSpacing(12);

        addPageHeader(lay, "Mouse & Pointer", "Customize pointer style, size, and color across T OS.");

        auto* g1 = beginGroup(lay, "Pointer Preview");
        auto* prevRow = addGroupRow(g1, "Custom T OS Pointer", "Enable custom vector pointer rendering instead of the host OS cursor.", false);

        m_cursorPreviewBox = new QLabel(page);
        m_cursorPreviewBox->setFixedSize(64, 52);
        m_cursorPreviewBox->setAlignment(Qt::AlignCenter);

        auto* curToggle = new ToggleSwitch(current.customCursor, page);
        m_switches.push_back(curToggle);
        curToggle->onToggled = [this](bool on) {
            OSTheme t = m_hooks.getTheme();
            t.customCursor = on;
            m_hooks.onThemeChanged(t);
        };
        prevRow->addWidget(m_cursorPreviewBox);
        prevRow->addWidget(curToggle);

        auto* g2 = beginGroup(lay, "Appearance & Size");

        auto* styleRow = addGroupRow(g2, "Pointer Style", "Choose your preferred pointer silhouette.", false);
        for (const auto& [lbl, id] : QList<QPair<QString, QString>>{
                {"Classic", "arrow"}, {"Modern", "modern"}, {"Dot", "minimal"}, {"Crosshair", "crosshair"}}) {
            auto* b = new QPushButton(lbl, page);
            b->setCursor(Qt::PointingHandCursor);
            m_curStyleBtns.push_back({b, id});
            connect(b, &QPushButton::clicked, this, [this, id]() {
                OSTheme t = m_hooks.getTheme();
                t.customCursor = true;
                t.cursorStyle = id;
                m_hooks.onThemeChanged(t);
            });
            styleRow->addWidget(b);
        }

        auto* colRow = addGroupRow(g2, "Pointer Color", "Match your active theme, high-contrast, or accent color.");
        for (const auto& [lbl, id] : QList<QPair<QString, QString>>{
                {"Auto", "auto"}, {"White", "white"}, {"Black", "black"}, {"Accent", "accent"}}) {
            auto* b = new QPushButton(lbl, page);
            b->setCursor(Qt::PointingHandCursor);
            m_curColorBtns.push_back({b, id});
            connect(b, &QPushButton::clicked, this, [this, id]() {
                OSTheme t = m_hooks.getTheme();
                t.customCursor = true;
                t.cursorColorMode = id;
                m_hooks.onThemeChanged(t);
            });
            colRow->addWidget(b);
        }

        auto* sizeRow = addGroupRow(g2, "Pointer Size", "Scale pointer size from compact (18px) to large (40px).");
        auto* sizeSl = new QSlider(Qt::Horizontal, page);
        sizeSl->setFixedWidth(160);
        sizeSl->setRange(18, 40);
        sizeSl->setValue(qBound(18, current.cursorSize, 40));
        m_sliders.push_back(sizeSl);
        m_cursorSizeLbl = new QLabel(QString::number(qBound(18, current.cursorSize, 40)) + "px", page);
        m_cursorSizeLbl->setFixedWidth(42);
        m_cursorSizeLbl->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_rowTitles.push_back(m_cursorSizeLbl);

        connect(sizeSl, &QSlider::valueChanged, this, [this](int px) {
            m_cursorSizeLbl->setText(QString::number(px) + "px");
            m_pendingTheme = m_hasPendingTheme ? m_pendingTheme : m_hooks.getTheme();
            m_pendingTheme.cursorSize = px;
            m_hasPendingTheme = true;
            if (!m_sliderTimer->isActive()) m_sliderTimer->start();
        });
        connect(sizeSl, &QSlider::sliderReleased, this, [this]() {
            if (m_hasPendingTheme) {
                m_sliderTimer->stop();
                m_hasPendingTheme = false;
                m_hooks.onThemeChanged(m_pendingTheme);
            }
        });
        sizeRow->addWidget(sizeSl);
        sizeRow->addWidget(m_cursorSizeLbl);

        lay->addStretch();
        return page;
    }

    void refreshAccountsUI() {
        if (!m_hooks.getAccounts || !m_accAvatarLbl || !m_accListLayout) return;
        OSTheme theme = m_hooks.getTheme();
        AccountStore store = m_hooks.getAccounts();
        OSAccount cur = store.activeAccount();

        QColor avCol(cur.avatarColor.isEmpty() ? "#10b981" : cur.avatarColor);
        m_accAvatarLbl->setText("");
        m_accAvatarLbl->setStyleSheet("background: transparent; border: none;");
        m_accAvatarLbl->setPixmap(OSIcons::accountAvatarPixmap(cur.avatarPath, 44, avCol));

        m_accNameLbl->setText(cur.displayName);
        m_accMetaLbl->setText(QString("@%1  ·  %2  ·  %3")
            .arg(cur.username, cur.role, cur.hasPassword() ? "Password Protected" : "No Password"));

        QLayoutItem* item;
        while ((item = m_accListLayout->takeAt(0)) != nullptr) {
            if (item->widget()) item->widget()->deleteLater();
            delete item;
        }

        for (int i = 0; i < store.accounts.size(); ++i) {
            const OSAccount& acc = store.accounts[i];
            bool isActive = (acc.username.compare(cur.username, Qt::CaseInsensitive) == 0);

            if (i > 0) {
                auto* d = new QFrame(m_accListLayout->parentWidget());
                d->setFixedHeight(1);
                d->setStyleSheet(QString("background-color: %1; border: none;").arg(theme.borderHex()));
                m_accListLayout->addWidget(d);
            }

            auto* rowW = new QWidget(m_accListLayout->parentWidget());
            rowW->setStyleSheet("background: transparent;");
            auto* rl = new QHBoxLayout(rowW);
            rl->setContentsMargins(16, 10, 16, 10);
            rl->setSpacing(10);

            QColor c(acc.avatarColor.isEmpty() ? "#3b82f6" : acc.avatarColor);
            auto* av = new QLabel(rowW);
            av->setFixedSize(32, 32);
            av->setAlignment(Qt::AlignCenter);
            av->setStyleSheet("background: transparent; border: none;");
            av->setPixmap(OSIcons::accountAvatarPixmap(acc.avatarPath, 32, c));

            auto* infoCol = new QVBoxLayout();
            infoCol->setSpacing(1);
            auto* nl = new QLabel(acc.displayName + (isActive ? "  (Signed In)" : ""), rowW);
            nl->setStyleSheet(QString("color: %1; font-size: %2px; font-weight: 600; background: transparent;")
                .arg(theme.textPrimary()).arg(theme.scaledFont(12)));
            auto* sl = new QLabel(QString("@%1  ·  %2  ·  %3")
                .arg(acc.username, acc.role, acc.hasPassword() ? "Password" : "No password"), rowW);
            sl->setStyleSheet(QString("color: %1; font-size: %2px; background: transparent;")
                .arg(theme.textSecondary()).arg(theme.scaledFont(10)));
            infoCol->addWidget(nl);
            infoCol->addWidget(sl);

            rl->addWidget(av);
            rl->addLayout(infoCol, 1);

            QString secCss = QString(
                "QPushButton { background: %1; color: %2; border: 1px solid %3; "
                "border-radius: 6px; padding: 4px 10px; font-size: %4px; font-weight: 500; }"
                "QPushButton:hover { background: %5; border-color: %6; }")
                .arg(theme.surfaceElevated(), theme.textPrimary(), theme.borderHex())
                .arg(theme.scaledFont(11))
                .arg(theme.hoverOverlay(), theme.effectiveAccent());

            if (!isActive) {
                auto* swBtn = new QPushButton("Switch", rowW);
                swBtn->setCursor(Qt::PointingHandCursor);
                swBtn->setStyleSheet(secCss);
                QString targetUser = acc.username;
                connect(swBtn, &QPushButton::clicked, this, [this, targetUser]() {
                    if (m_hooks.onSwitchAccount) m_hooks.onSwitchAccount(targetUser);
                });
                rl->addWidget(swBtn);

                if (store.accounts.size() > 1) {
                    auto* delBtn = new QPushButton("Remove", rowW);
                    delBtn->setCursor(Qt::PointingHandCursor);
                    delBtn->setStyleSheet(
                        "QPushButton { background: rgba(127,29,29,90); color: #fca5a5; border: 1px solid #991b1b; "
                        "border-radius: 6px; padding: 4px 10px; font-size: 11px; font-weight: 600; }"
                        "QPushButton:hover { background: #7f1d1d; }");
                    connect(delBtn, &QPushButton::clicked, this, [this, targetUser]() {
                        if (!m_hooks.getAccounts || !m_hooks.onAccountsChanged) return;
                        if (QMessageBox::question(this->window(), "Remove Account",
                            "Remove user account '@" + targetUser + "'?") != QMessageBox::Yes) return;
                        AccountStore st = m_hooks.getAccounts();
                        int idx = st.indexOf(targetUser);
                        if (idx >= 0 && st.accounts.size() > 1) {
                            st.accounts.removeAt(idx);
                            m_hooks.onAccountsChanged(st);
                            refreshAccountsUI();
                        }
                    });
                    rl->addWidget(delBtn);
                }
            }

            m_accListLayout->addWidget(rowW);
        }
    }

    QWidget* buildAccountsPage() {
        auto* page = new QWidget(this);
        auto* lay = new QVBoxLayout(page);
        lay->setContentsMargins(24, 20, 24, 20);
        lay->setSpacing(12);

        addPageHeader(lay, "User Accounts", "Manage local T OS accounts, passwords, and boot login.");

        AccountStore initStore = m_hooks.getAccounts ? m_hooks.getAccounts() : AccountStore{};

        auto* gCur = beginGroup(lay, "Current Session");
        auto* curW = new QWidget(page);
        curW->setStyleSheet("background: transparent;");
        auto* curLay = new QHBoxLayout(curW);
        curLay->setContentsMargins(16, 14, 16, 14);
        curLay->setSpacing(12);

        m_accAvatarLbl = new QLabel("U", curW);
        m_accAvatarLbl->setFixedSize(44, 44);
        m_accAvatarLbl->setAlignment(Qt::AlignCenter);

        auto* curText = new QVBoxLayout();
        curText->setSpacing(2);
        m_accNameLbl = new QLabel("T OS User", curW);
        m_rowTitles.push_back(m_accNameLbl);
        m_accMetaLbl = new QLabel("", curW);
        m_rowSubs.push_back(m_accMetaLbl);
        curText->addWidget(m_accNameLbl);
        curText->addWidget(m_accMetaLbl);

        auto* lockBtn = new QPushButton("Lock Screen", curW);
        lockBtn->setCursor(Qt::PointingHandCursor);
        m_primaryBtns.push_back(lockBtn);
        connect(lockBtn, &QPushButton::clicked, this, [this]() {
            if (m_hooks.onLockScreen) m_hooks.onLockScreen();
        });

        curLay->addWidget(m_accAvatarLbl);
        curLay->addLayout(curText, 1);
        curLay->addWidget(lockBtn);
        gCur->addWidget(curW);

        auto* avRow = addGroupRow(gCur, "Account Avatar", "Defaults to the T OS wolf logo, or choose any image from your files.");
        auto* btnPickAv  = makeSecondaryBtn("Change Image...", page);
        auto* btnResetAv = makeSecondaryBtn("Default Logo", page);
        connect(btnPickAv, &QPushButton::clicked, this, [this]() {
            if (!m_hooks.getAccounts || !m_hooks.onAccountsChanged) return;
            OSTheme t = m_hooks.getTheme();
            QString imgPath = pickOpenFile(t, "Choose Account Avatar", OSPath::activeHome(t.sandboxMode),
                                           "Images (*.png *.jpg *.jpeg *.webp *.bmp)");
            if (imgPath.isEmpty()) return;
            QPixmap testImg(imgPath);
            if (testImg.isNull()) {
                QMessageBox::warning(this->window(), "Invalid Image", "Could not load the selected image file.");
                return;
            }
            AccountStore st = m_hooks.getAccounts();
            int idx = st.indexOf(st.activeUsername);
            if (idx < 0) return;

            QString avDir = QDir(OSPath::sandboxRoot()).filePath(".avatars");
            QDir().mkpath(avDir);
            QString savedPath = QDir(avDir).filePath(st.accounts[idx].username + ".png");
            testImg.scaled(256, 256, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation).save(savedPath, "PNG");

            st.accounts[idx].avatarPath = savedPath;
            m_hooks.onAccountsChanged(st);
            refreshAccountsUI();
        });
        connect(btnResetAv, &QPushButton::clicked, this, [this]() {
            if (!m_hooks.getAccounts || !m_hooks.onAccountsChanged) return;
            AccountStore st = m_hooks.getAccounts();
            int idx = st.indexOf(st.activeUsername);
            if (idx < 0) return;
            st.accounts[idx].avatarPath.clear();
            m_hooks.onAccountsChanged(st);
            refreshAccountsUI();
        });
        avRow->addWidget(btnPickAv);
        avRow->addWidget(btnResetAv);

        auto* editRow = addGroupRow(gCur, "Account Profile", "Update your display name, sign-in password, or avatar ring color.");
        auto* btnName = makeSecondaryBtn("Rename", page);
        auto* btnPass = makeSecondaryBtn("Set Password", page);
        auto* btnCol  = makeSecondaryBtn("Avatar Color", page);

        connect(btnName, &QPushButton::clicked, this, [this]() {
            if (!m_hooks.getAccounts || !m_hooks.onAccountsChanged) return;
            AccountStore st = m_hooks.getAccounts();
            int idx = st.indexOf(st.activeUsername);
            if (idx < 0) return;
            bool ok = false;
            QString next = QInputDialog::getText(this->window(), "Display Name", "New display name:",
                QLineEdit::Normal, st.accounts[idx].displayName, &ok).trimmed();
            if (ok && !next.isEmpty()) {
                st.accounts[idx].displayName = next;
                m_hooks.onAccountsChanged(st);
                refreshAccountsUI();
            }
        });

        connect(btnPass, &QPushButton::clicked, this, [this]() {
            if (!m_hooks.getAccounts || !m_hooks.onAccountsChanged) return;
            AccountStore st = m_hooks.getAccounts();
            int idx = st.indexOf(st.activeUsername);
            if (idx < 0) return;
            bool ok = false;
            QString pw = QInputDialog::getText(this->window(), "Set Password",
                "Enter new password (leave blank to remove password):",
                QLineEdit::Password, "", &ok);
            if (!ok) return;
            st.accounts[idx].passwordHash = pw.isEmpty()
                ? ""
                : AccountStore::hashPassword(st.accounts[idx].username, pw);
            m_hooks.onAccountsChanged(st);
            refreshAccountsUI();
        });

        connect(btnCol, &QPushButton::clicked, this, [this]() {
            if (!m_hooks.getAccounts || !m_hooks.onAccountsChanged) return;
            AccountStore st = m_hooks.getAccounts();
            int idx = st.indexOf(st.activeUsername);
            if (idx < 0) return;
            OSTheme curT = m_hooks.getTheme();
            QColorDialog dlg(QColor(st.accounts[idx].avatarColor), this->window());
            dlg.setWindowTitle("Choose Avatar Ring Color");
            dlg.setOption(QColorDialog::DontUseNativeDialog, true);
            dlg.setStyleSheet(buildGlobalDialogStyle(curT));
            if (dlg.exec() == QDialog::Accepted && dlg.selectedColor().isValid()) {
                st.accounts[idx].avatarColor = dlg.selectedColor().name();
                m_hooks.onAccountsChanged(st);
                refreshAccountsUI();
            }
        });

        editRow->addWidget(btnName);
        editRow->addWidget(btnPass);
        editRow->addWidget(btnCol);

        auto* bootLoginRow = addGroupRow(gCur, "Login Screen on Boot", "Show the T OS sign-in screen after boot completes.");
        auto* bootLoginToggle = new ToggleSwitch(initStore.requireLoginOnBoot, page);
        m_switches.push_back(bootLoginToggle);
        bootLoginToggle->onToggled = [this](bool on) {
            if (!m_hooks.getAccounts || !m_hooks.onAccountsChanged) return;
            AccountStore st = m_hooks.getAccounts();
            st.requireLoginOnBoot = on;
            m_hooks.onAccountsChanged(st);
        };
        bootLoginRow->addWidget(bootLoginToggle);

        m_accListLayout = beginGroup(lay, "All Accounts");

        auto* gAdd = beginGroup(lay, "Add New User");
        auto* addW = new QWidget(page);
        addW->setStyleSheet("background: transparent;");
        auto* addGrid = new QGridLayout(addW);
        addGrid->setContentsMargins(16, 12, 16, 14);
        addGrid->setSpacing(8);

        auto* uEdit = new QLineEdit(addW);
        uEdit->setPlaceholderText("Username (e.g. user)");
        auto* dEdit = new QLineEdit(addW);
        dEdit->setPlaceholderText("Display Name (e.g. user)");
        auto* pEdit = new QLineEdit(addW);
        pEdit->setPlaceholderText("Password (optional)");
        pEdit->setEchoMode(QLineEdit::Password);
        auto* rCombo = new QComboBox(addW);
        rCombo->addItems({"Standard", "Admin"});

        m_inputWidgets.push_back(uEdit);
        m_inputWidgets.push_back(dEdit);
        m_inputWidgets.push_back(pEdit);
        m_inputWidgets.push_back(rCombo);

        auto* btnAddUser = new QPushButton("+ Add User", addW);
        btnAddUser->setCursor(Qt::PointingHandCursor);
        m_primaryBtns.push_back(btnAddUser);

        connect(btnAddUser, &QPushButton::clicked, this, [this, uEdit, dEdit, pEdit, rCombo]() {
            if (!m_hooks.getAccounts || !m_hooks.onAccountsChanged) return;
            QString uname = uEdit->text().trimmed().toLower();
            uname.remove(' ');
            if (uname.isEmpty()) {
                QMessageBox::warning(this->window(), "Add User", "Please enter a valid username.");
                return;
            }
            AccountStore st = m_hooks.getAccounts();
            if (st.indexOf(uname) >= 0) {
                QMessageBox::warning(this->window(), "Add User", "Username '@" + uname + "' already exists.");
                return;
            }
            static const QStringList palette = {"#3b82f6", "#10b981", "#8b5cf6", "#f43f5e", "#f59e0b", "#06b6d4"};
            OSAccount a;
            a.username = uname;
            a.displayName = dEdit->text().trimmed().isEmpty() ? uname : dEdit->text().trimmed();
            a.role = rCombo->currentText();
            a.avatarColor = palette[st.accounts.size() % palette.size()];
            if (!pEdit->text().isEmpty()) {
                a.passwordHash = AccountStore::hashPassword(a.username, pEdit->text());
            }
            st.accounts.push_back(a);
            m_hooks.onAccountsChanged(st);
            uEdit->clear();
            dEdit->clear();
            pEdit->clear();
            refreshAccountsUI();
        });

        addGrid->addWidget(uEdit, 0, 0);
        addGrid->addWidget(dEdit, 0, 1);
        addGrid->addWidget(pEdit, 1, 0);
        addGrid->addWidget(rCombo, 1, 1);
        addGrid->addWidget(btnAddUser, 2, 0, 1, 2, Qt::AlignRight);
        gAdd->addWidget(addW);

        lay->addStretch();
        return page;
    }

    QWidget* buildDateTimePage() {
        OSTheme current = m_hooks.getTheme();
        auto* page = new QWidget(this);
        auto* lay = new QVBoxLayout(page);
        lay->setContentsMargins(24, 20, 24, 20);
        lay->setSpacing(12);

        addPageHeader(lay, "Date & Time", "Configure taskbar clock format, timezone, and manual offset.");

        auto* g1 = beginGroup(lay, "Clock");

        auto* prevRow = addGroupRow(g1, "Current T OS Time", "Live taskbar readout.", false);
        m_clockPreview = new QLabel(current.formattedClock().replace('\n', "  ·  "), page);
        m_rowTitles.push_back(m_clockPreview);
        prevRow->addWidget(m_clockPreview);

        auto* tzRow = addGroupRow(g1, "Timezone", "Select local system time or any IANA zone.");
        auto* tzCombo = new QComboBox(page);
        m_tzCombo = tzCombo;
        tzCombo->setFixedWidth(210);
        tzCombo->setEditable(true);
        tzCombo->addItem("Local");
        QStringList popular = {"UTC", "Asia/Kolkata", "Asia/Dubai", "Asia/Singapore", "Asia/Tokyo",
                               "Europe/London", "Europe/Berlin", "America/New_York", "America/Los_Angeles"};
        for (const QString& z : popular) tzCombo->addItem(z);
        tzCombo->setCurrentText(current.timeZoneId.isEmpty() ? "Local" : current.timeZoneId);
        m_inputWidgets.push_back(tzCombo);
        connect(tzCombo, &QComboBox::currentTextChanged, this, [this](const QString& tz) {
            OSTheme t = m_hooks.getTheme();
            t.timeZoneId = tz.trimmed();
            m_hooks.onThemeChanged(t);
        });
        tzRow->addWidget(tzCombo);

        auto* dfRow = addGroupRow(g1, "Date Format", "Format displayed under the taskbar clock.");
        auto* dfCombo = new QComboBox(page);
        dfCombo->setFixedWidth(180);
        dfCombo->addItems({"dd MMM yyyy", "yyyy-MM-dd", "MM/dd/yyyy", "ddd, dd MMM", "dd/MM/yyyy"});
        dfCombo->setCurrentText(current.dateFormat);
        m_inputWidgets.push_back(dfCombo);
        connect(dfCombo, &QComboBox::currentTextChanged, this, [this](const QString& fmt) {
            OSTheme t = m_hooks.getTheme();
            t.dateFormat = fmt;
            m_hooks.onThemeChanged(t);
        });
        dfRow->addWidget(dfCombo);

        auto* hrRow = addGroupRow(g1, "24-Hour Clock", "Use 00:00–23:59 instead of AM/PM.");
        auto* hrToggle = new ToggleSwitch(current.use24HourClock, page);
        m_switches.push_back(hrToggle);
        hrToggle->onToggled = [this](bool on) {
            OSTheme t = m_hooks.getTheme();
            t.use24HourClock = on;
            m_hooks.onThemeChanged(t);
        };
        hrRow->addWidget(hrToggle);

        auto* secRow = addGroupRow(g1, "Show Seconds", "Display seconds on the taskbar clock.");
        auto* secToggle = new ToggleSwitch(current.showSeconds, page);
        m_switches.push_back(secToggle);
        secToggle->onToggled = [this](bool on) {
            OSTheme t = m_hooks.getTheme();
            t.showSeconds = on;
            m_hooks.onThemeChanged(t);
        };
        secRow->addWidget(secToggle);

        auto* g2 = beginGroup(lay, "Manual Offset");
        auto* offRow = addGroupRow(g2, "Shift Days / Minutes", "Adjusts T OS clock without modifying the Linux host clock.", false);
        auto* daySpin = new QSpinBox(page);
        daySpin->setRange(-3650, 3650);
        daySpin->setPrefix("D: ");
        daySpin->setValue(current.dateOffsetDays);
        auto* minSpin = new QSpinBox(page);
        minSpin->setRange(-1440, 1440);
        minSpin->setPrefix("M: ");
        minSpin->setValue(current.timeOffsetMinutes);
        m_inputWidgets.push_back(daySpin);
        m_inputWidgets.push_back(minSpin);
        auto* resetNow = makeSecondaryBtn("Reset", page);
        connect(daySpin, qOverload<int>(&QSpinBox::valueChanged), this, [this](int v) {
            OSTheme t = m_hooks.getTheme();
            t.dateOffsetDays = v;
            m_hooks.onThemeChanged(t);
        });
        connect(minSpin, qOverload<int>(&QSpinBox::valueChanged), this, [this](int v) {
            OSTheme t = m_hooks.getTheme();
            t.timeOffsetMinutes = v;
            m_hooks.onThemeChanged(t);
        });
        connect(resetNow, &QPushButton::clicked, this, [daySpin, minSpin]() {
            daySpin->setValue(0);
            minSpin->setValue(0);
        });
        offRow->addWidget(daySpin);
        offRow->addWidget(minSpin);
        offRow->addWidget(resetNow);

        lay->addStretch();
        return page;
    }

    QWidget* buildSystemPage() {
        OSTheme current = m_hooks.getTheme();
        auto* page = new QWidget(this);
        auto* lay = new QVBoxLayout(page);
        lay->setContentsMargins(24, 20, 24, 20);
        lay->setSpacing(12);

        addPageHeader(lay, "System & Privacy", "Sandbox isolation, pointer theme, and factory reset.");

        auto* g1 = beginGroup(lay, "Environment");

        auto* sbRow = addGroupRow(g1, "Sandbox Mode (TOS_Space)", "Off by default for full Linux filesystem and host terminal. Enable to lock apps inside ~/TOS_Space/.", false);
        auto* sbToggle = new ToggleSwitch(current.sandboxMode, page);
        m_switches.push_back(sbToggle);
        sbToggle->onToggled = [this](bool on) {
            OSTheme t = m_hooks.getTheme();
            t.sandboxMode = on;
            m_hooks.onThemeChanged(t);
        };
        sbRow->addWidget(sbToggle);

        auto* g2 = beginGroup(lay, "Reset");
        auto* rstRow = addGroupRow(g2, "Restore Defaults", "Resets appearance, layout, and desktop icon positions.", false);
        auto* resetBtn = makeSecondaryBtn("Reset All Settings", page);
        connect(resetBtn, &QPushButton::clicked, this, [this]() { m_hooks.onResetDefaults(); });
        rstRow->addWidget(resetBtn);

        lay->addStretch();
        return page;
    }

    QWidget* buildAboutPage() {
        auto* page = new QWidget(this);
        auto* lay = new QVBoxLayout(page);
        lay->setContentsMargins(24, 20, 24, 20);
        lay->setSpacing(12);

        auto* heroRow = new QHBoxLayout();
        heroRow->setSpacing(14);
        auto* logoLbl = new QLabel(page);
        logoLbl->setFixedSize(72, 72);
        logoLbl->setAlignment(Qt::AlignCenter);
        logoLbl->setStyleSheet("background: transparent;");
        logoLbl->setPixmap(OSIcons::tosLogoPixmap(72, true));
        heroRow->addWidget(logoLbl);

        auto* heroText = new QVBoxLayout();
        heroText->setSpacing(2);
        heroText->setAlignment(Qt::AlignVCenter);
        auto* h = new QLabel("About T OS", page);
        m_pageTitles.push_back(h);
        m_aboutTitleLbl = h;
        m_aboutTitleLbl->setCursor(Qt::PointingHandCursor);
        m_aboutTitleLbl->installEventFilter(this);
        auto* s = new QLabel("Desktop environment runtime and host kernel details.", page);
        m_rowSubs.push_back(s);
        heroText->addWidget(h);
        heroText->addWidget(s);
        heroRow->addLayout(heroText, 1);
        lay->addLayout(heroRow);
        lay->addSpacing(4);

        auto* g1 = beginGroup(lay, "System");

        QString hostStr = qEnvironmentVariable("TOS_HOST").trimmed();
        if (hostStr.isEmpty()) {
            QFile hf(QDir(OSPath::sandboxRoot()).filePath(".os_etc/hostname"));
            if (hf.open(QIODevice::ReadOnly | QIODevice::Text)) {
                hostStr = QString::fromUtf8(hf.readAll()).trimmed();
            }
        }
        if (hostStr.isEmpty()) hostStr = "tos";

        struct utsname uts {};
        uname(&uts);

        QList<QPair<QString, QString>> info = {
            {"OS Shell",     "T OS Desktop (Native C++17 / Qt6)"},
            {"Hostname",     hostStr},
            {"Kernel",       OSPath::cleanKernelString()},
            {"Architecture", uts.machine},
            {"Qt Runtime",   qVersion()},
            {"App Packages", "Verified .tapp (SHA-256) & Native .so"},
            {"Compiler",     __VERSION__}
        };

        bool first = true;
        for (const auto& [k, v] : info) {
            auto* row = addGroupRow(g1, k, "", !first);
            first = false;
            auto* vl = new QLabel(v, page);
            m_rowSubs.push_back(vl);
            row->addWidget(vl);
        }

        lay->addStretch();
        return page;
    }

    QWidget* buildDeveloperPage() {
        auto* page = new QWidget(this);
        auto* lay = new QVBoxLayout(page);
        lay->setContentsMargins(24, 20, 24, 20);
        lay->setSpacing(12);

        addPageHeader(lay, "Developer Options", "Hidden background runtime diagnostics.");
        m_devGroupLay = beginGroup(lay, "Host & Container Probe");

        lay->addStretch();
        return page;
    }
};
