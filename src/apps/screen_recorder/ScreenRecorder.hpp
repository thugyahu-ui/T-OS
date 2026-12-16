#pragma once

#include "OSWindow.hpp"
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QTimer>
#include <QVBoxLayout>
#include <QVector>
#include <functional>

struct RecorderSettings {
    int fps = 24;
    bool fullDisplay = false;
    bool drawMouse = true;
    int scaleHeight = 720;
};

class ScreenRecorderWidget : public QWidget {
public:
    struct Hooks {
        std::function<OSTheme()> getTheme;
        std::function<bool()> isRecording;
        std::function<qint64()> elapsedMs;
        std::function<QString()> getOutputDir;
        std::function<RecorderSettings()> getSettings;
        std::function<void(const RecorderSettings&)> setSettings;
        std::function<void()> onStartRecording;
        std::function<void()> onStopRecording;
        std::function<void(const QString&)> onOpenRecording;
    };

    ScreenRecorderWidget(OSWindow* win, Hooks hooks)
        : QWidget(win->contentWidget()), m_hooks(std::move(hooks)) {
        setAttribute(Qt::WA_TranslucentBackground);

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(18, 16, 18, 16);
        root->setSpacing(12);

        m_statusCard = new QFrame(this);
        m_statusCard->setObjectName("RecCard");
        auto* scLay = new QHBoxLayout(m_statusCard);
        scLay->setContentsMargins(16, 14, 16, 14);
        scLay->setSpacing(12);

        m_dot = new QLabel(m_statusCard);
        m_dot->setFixedSize(12, 12);

        auto* infoCol = new QVBoxLayout();
        infoCol->setSpacing(2);
        m_statusLbl = new QLabel("Ready to Record", m_statusCard);
        m_timerLbl = new QLabel("00:00  ·  Saves to /tos_space/Desktop", m_statusCard);
        infoCol->addWidget(m_statusLbl);
        infoCol->addWidget(m_timerLbl);

        m_actionBtn = new QPushButton("Start Recording", m_statusCard);
        m_actionBtn->setCursor(Qt::PointingHandCursor);
        connect(m_actionBtn, &QPushButton::clicked, this, [this]() {
            if (m_hooks.isRecording && m_hooks.isRecording()) {
                if (m_hooks.onStopRecording) m_hooks.onStopRecording();
            } else {
                if (m_hooks.onStartRecording) m_hooks.onStartRecording();
            }
            refreshState();
            refreshRecordingsList();
        });

        scLay->addWidget(m_dot);
        scLay->addLayout(infoCol, 1);
        scLay->addWidget(m_actionBtn);
        root->addWidget(m_statusCard);

        m_optsCard = new QFrame(this);
        m_optsCard->setObjectName("RecCard");
        auto* optLay = new QVBoxLayout(m_optsCard);
        optLay->setContentsMargins(16, 12, 16, 12);
        optLay->setSpacing(10);

        RecorderSettings cur = m_hooks.getSettings ? m_hooks.getSettings() : RecorderSettings{};

        auto* fpsRow = new QHBoxLayout();
        m_fpsLbl = new QLabel("Frame Rate", m_optsCard);
        m_fpsCombo = new QComboBox(m_optsCard);
        m_fpsCombo->addItems({"15 FPS", "24 FPS", "30 FPS", "60 FPS"});
        m_fpsCombo->setCurrentText(QString("%1 FPS").arg(cur.fps));
        connect(m_fpsCombo, &QComboBox::currentTextChanged, this, [this](const QString& txt) {
            if (!m_hooks.getSettings || !m_hooks.setSettings) return;
            RecorderSettings s = m_hooks.getSettings();
            s.fps = qBound(15, txt.section(' ', 0, 0).toInt(), 60);
            m_hooks.setSettings(s);
        });
        fpsRow->addWidget(m_fpsLbl, 1);
        fpsRow->addWidget(m_fpsCombo);
        optLay->addLayout(fpsRow);

        auto* areaRow = new QHBoxLayout();
        m_areaLbl = new QLabel("Capture Region", m_optsCard);
        m_areaCombo = new QComboBox(m_optsCard);
        m_areaCombo->addItems({"T OS Window", "Full Monitor"});
        m_areaCombo->setCurrentIndex(cur.fullDisplay ? 1 : 0);
        connect(m_areaCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
            if (!m_hooks.getSettings || !m_hooks.setSettings) return;
            RecorderSettings s = m_hooks.getSettings();
            s.fullDisplay = (idx == 1);
            m_hooks.setSettings(s);
        });
        areaRow->addWidget(m_areaLbl, 1);
        areaRow->addWidget(m_areaCombo);
        optLay->addLayout(areaRow);

        auto* scaleRow = new QHBoxLayout();
        m_scaleLbl = new QLabel("Output Resolution", m_optsCard);
        m_scaleCombo = new QComboBox(m_optsCard);
        m_scaleCombo->addItems({"Native", "720p (Smooth FPS)"});
        m_scaleCombo->setCurrentIndex(cur.scaleHeight == 720 ? 1 : 0);
        connect(m_scaleCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
            if (!m_hooks.getSettings || !m_hooks.setSettings) return;
            RecorderSettings s = m_hooks.getSettings();
            s.scaleHeight = (idx == 1) ? 720 : 0;
            m_hooks.setSettings(s);
        });
        scaleRow->addWidget(m_scaleLbl, 1);
        scaleRow->addWidget(m_scaleCombo);
        optLay->addLayout(scaleRow);

        auto* mouseRow = new QHBoxLayout();
        m_mouseLbl = new QLabel("Capture Mouse Cursor", m_optsCard);
        m_mouseToggle = new ToggleSwitch(cur.drawMouse, m_optsCard);
        m_mouseToggle->onToggled = [this](bool on) {
            if (!m_hooks.getSettings || !m_hooks.setSettings) return;
            RecorderSettings s = m_hooks.getSettings();
            s.drawMouse = on;
            m_hooks.setSettings(s);
        };
        mouseRow->addWidget(m_mouseLbl, 1);
        mouseRow->addWidget(m_mouseToggle);
        optLay->addLayout(mouseRow);

        root->addWidget(m_optsCard);

        auto* recHdr = new QHBoxLayout();
        m_recentTitle = new QLabel("RECENT RECORDINGS (/tos_space/Desktop)", this);
        m_refreshBtn = new QPushButton("Refresh", this);
        m_refreshBtn->setCursor(Qt::PointingHandCursor);
        connect(m_refreshBtn, &QPushButton::clicked, this, &ScreenRecorderWidget::refreshRecordingsList);
        recHdr->addWidget(m_recentTitle);
        recHdr->addStretch();
        recHdr->addWidget(m_refreshBtn);
        root->addLayout(recHdr);

        m_scroll = new QScrollArea(this);
        m_scroll->setWidgetResizable(true);
        m_scroll->setFrameShape(QFrame::NoFrame);
        m_scroll->viewport()->setAutoFillBackground(false);
        m_listContainer = new QWidget(m_scroll);
        m_listContainer->setStyleSheet("background: transparent;");
        m_listLayout = new QVBoxLayout(m_listContainer);
        m_listLayout->setContentsMargins(0, 0, 2, 0);
        m_listLayout->setSpacing(6);
        m_scroll->setWidget(m_listContainer);
        root->addWidget(m_scroll, 1);

        m_pollTimer = new QTimer(this);
        connect(m_pollTimer, &QTimer::timeout, this, &ScreenRecorderWidget::refreshState);
        m_pollTimer->start(400);

        applyTheme(m_hooks.getTheme());
        refreshState();
        refreshRecordingsList();
    }

    void applyTheme(const OSTheme& theme) {
        QString cardStyle = QString("QFrame#RecCard { background: %1; border: 1px solid %2; border-radius: 9px; }")
            .arg(theme.surfaceCard(), theme.borderHex());
        m_statusCard->setStyleSheet(cardStyle);
        m_optsCard->setStyleSheet(cardStyle);

        QString priTxt = QString("color: %1; font-size: %2px; font-weight: 600; background: transparent;")
            .arg(theme.textPrimary()).arg(theme.scaledFont(12));
        QString subTxt = QString("color: %1; font-size: %2px; background: transparent;")
            .arg(theme.textSecondary()).arg(theme.scaledFont(11));

        m_statusLbl->setStyleSheet(QString("color: %1; font-size: %2px; font-weight: 700; background: transparent;")
            .arg(theme.textPrimary()).arg(theme.scaledFont(13)));
        m_timerLbl->setStyleSheet(subTxt);
        m_fpsLbl->setStyleSheet(priTxt);
        m_areaLbl->setStyleSheet(priTxt);
        m_scaleLbl->setStyleSheet(priTxt);
        m_mouseLbl->setStyleSheet(priTxt);
        m_recentTitle->setStyleSheet(QString("color: %1; font-size: 10px; font-weight: 700; letter-spacing: 0.6px; background: transparent;")
            .arg(theme.textSecondary()));

        QString comboCss = QString(
            "QComboBox { background: %1; color: %2; border: 1px solid %3; border-radius: 6px; padding: 4px 10px; font-size: %4px; }"
            "QComboBox QAbstractItemView { background: %5; color: %2; selection-background-color: %6; selection-color: %7; }")
            .arg(theme.surfaceElevated(), theme.textPrimary(), theme.borderHex())
            .arg(theme.scaledFont(11))
            .arg(theme.darkMode ? "#18181b" : "#ffffff", theme.effectiveAccent(), theme.accentButtonText());
        m_fpsCombo->setStyleSheet(comboCss);
        m_areaCombo->setStyleSheet(comboCss);
        m_scaleCombo->setStyleSheet(comboCss);
        m_mouseToggle->setStyleColors(theme.effectiveAccent(), theme.darkMode);

        m_refreshBtn->setStyleSheet(QString(
            "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 6px; padding: 3px 10px; font-size: 11px; }"
            "QPushButton:hover { border-color: %4; }")
            .arg(theme.surfaceElevated(), theme.textPrimary(), theme.borderHex(), theme.effectiveAccent()));

        m_scroll->setStyleSheet(QString(
            "QScrollArea { background: transparent; border: none; }"
            "QScrollBar:vertical { width: 5px; background: transparent; }"
            "QScrollBar::handle:vertical { background: %1; border-radius: 2px; min-height: 24px; }"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }")
            .arg(theme.borderHex()));

        refreshState();
        refreshRecordingsList();
    }

private:
    Hooks m_hooks;
    QFrame* m_statusCard = nullptr;
    QFrame* m_optsCard = nullptr;
    QLabel* m_dot = nullptr;
    QLabel* m_statusLbl = nullptr;
    QLabel* m_timerLbl = nullptr;
    QPushButton* m_actionBtn = nullptr;

    QLabel* m_fpsLbl = nullptr;
    QComboBox* m_fpsCombo = nullptr;
    QLabel* m_areaLbl = nullptr;
    QComboBox* m_areaCombo = nullptr;
    QLabel* m_scaleLbl = nullptr;
    QComboBox* m_scaleCombo = nullptr;
    QLabel* m_mouseLbl = nullptr;
    ToggleSwitch* m_mouseToggle = nullptr;

    QLabel* m_recentTitle = nullptr;
    QPushButton* m_refreshBtn = nullptr;
    QScrollArea* m_scroll = nullptr;
    QWidget* m_listContainer = nullptr;
    QVBoxLayout* m_listLayout = nullptr;
    QTimer* m_pollTimer = nullptr;
    bool m_lastRecState = false;

    void refreshState() {
        bool rec = m_hooks.isRecording ? m_hooks.isRecording() : false;
        OSTheme t = m_hooks.getTheme();

        if (rec) {
            qint64 secs = (m_hooks.elapsedMs ? m_hooks.elapsedMs() : 0) / 1000;
            QString mmss = QString("%1:%2").arg(secs / 60, 2, 10, QChar('0')).arg(secs % 60, 2, 10, QChar('0'));
            m_dot->setStyleSheet("background: #ef4444; border-radius: 6px;");
            m_statusLbl->setText("Recording Active");
            m_timerLbl->setText(mmss + "  ·  Capturing frames");
            m_actionBtn->setText("Stop Recording");
            m_actionBtn->setStyleSheet(
                "QPushButton { background: #dc2626; color: #ffffff; border: none; border-radius: 7px; padding: 7px 14px; font-weight: 700; font-size: 12px; }"
                "QPushButton:hover { background: #b91c1c; }");
            m_fpsCombo->setEnabled(false);
            m_areaCombo->setEnabled(false);
            m_scaleCombo->setEnabled(false);
        } else {
            m_dot->setStyleSheet("background: #52525b; border-radius: 6px;");
            m_statusLbl->setText("Ready to Record");
            m_timerLbl->setText("Shortcut: Ctrl+Shift+R  ·  Saves to /tos_space/Desktop");
            m_actionBtn->setText("Start Recording");
            m_actionBtn->setStyleSheet(QString(
                "QPushButton { background: %1; color: %2; border: none; border-radius: 7px; padding: 7px 14px; font-weight: 700; font-size: 12px; }"
                "QPushButton:hover { background: %3; }")
                .arg(t.effectiveAccent(), t.accentButtonText(), t.accentHoverHex()));
            m_fpsCombo->setEnabled(true);
            m_areaCombo->setEnabled(true);
            m_scaleCombo->setEnabled(true);
        }

        if (m_lastRecState && !rec) {
            refreshRecordingsList();
        }
        m_lastRecState = rec;
    }

    void refreshRecordingsList() {
        if (!m_listLayout) return;
        QLayoutItem* item;
        while ((item = m_listLayout->takeAt(0)) != nullptr) {
            if (item->widget()) item->widget()->deleteLater();
            delete item;
        }

        OSTheme t = m_hooks.getTheme();
        QString outDir = m_hooks.getOutputDir ? m_hooks.getOutputDir() : OSPath::sandboxRoot();
        QDir dir(outDir);
        QFileInfoList files = dir.entryInfoList({"*.mp4", "*.mkv"}, QDir::Files, QDir::Time);

        if (files.isEmpty()) {
            auto* empty = new QLabel("No recordings yet. Click Start Recording or press Ctrl+Shift+R.", m_listContainer);
            empty->setAlignment(Qt::AlignCenter);
            empty->setStyleSheet(QString("color: %1; padding: 24px; font-size: 11px; background: transparent;").arg(t.textSecondary()));
            m_listLayout->addWidget(empty);
            m_listLayout->addStretch();
            return;
        }

        for (const QFileInfo& fi : files) {
            auto* row = new QFrame(m_listContainer);
            row->setStyleSheet(QString("QFrame { background: %1; border: 1px solid %2; border-radius: 7px; }")
                .arg(t.surfaceCard(), t.borderHex()));
            auto* rl = new QHBoxLayout(row);
            rl->setContentsMargins(12, 8, 10, 8);
            rl->setSpacing(8);

            double mb = fi.size() / (1024.0 * 1024.0);
            auto* nameLbl = new QLabel(fi.fileName(), row);
            nameLbl->setStyleSheet(QString("color: %1; font-size: 12px; font-weight: 600; background: transparent; border: none;").arg(t.textPrimary()));
            auto* szLbl = new QLabel(QString("%1 MB").arg(mb, 0, 'f', 1), row);
            szLbl->setStyleSheet(QString("color: %1; font-size: 11px; background: transparent; border: none;").arg(t.textSecondary()));

            QString fullPath = fi.absoluteFilePath();
            QString fname = fi.fileName();
            auto* openBtn = new QPushButton("Play", row);
            openBtn->setCursor(Qt::PointingHandCursor);
            openBtn->setStyleSheet(QString(
                "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 5px; padding: 4px 10px; font-size: 11px; }"
                "QPushButton:hover { border-color: %4; }")
                .arg(t.surfaceElevated(), t.textPrimary(), t.borderHex(), t.effectiveAccent()));
            connect(openBtn, &QPushButton::clicked, this, [this, fullPath]() {
                if (m_hooks.onOpenRecording) m_hooks.onOpenRecording(fullPath);
            });

            auto* delBtn = new QPushButton("Delete", row);
            delBtn->setCursor(Qt::PointingHandCursor);
            delBtn->setStyleSheet("QPushButton { background: rgba(127,29,29,110); color: #fca5a5; border: 1px solid #991b1b; border-radius: 5px; padding: 4px 8px; font-size: 11px; }"
                                  "QPushButton:hover { background: #7f1d1d; }");
            connect(delBtn, &QPushButton::clicked, this, [this, fullPath, fname]() {
                if (QMessageBox::question(nullptr, "Delete Recording", "Delete '" + fname + "'?") == QMessageBox::Yes) {
                    QFile::remove(fullPath);
                    refreshRecordingsList();
                }
            });

            rl->addWidget(nameLbl, 1);
            rl->addWidget(szLbl);
            rl->addWidget(openBtn);
            rl->addWidget(delBtn);
            m_listLayout->addWidget(row);
        }
        m_listLayout->addStretch();
    }
};
