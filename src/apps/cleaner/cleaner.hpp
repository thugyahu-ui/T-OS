#pragma once

#include "OSWindow.hpp"
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QPixmapCache>
#include <QProgressBar>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <QVector>
#include <functional>

class CleanerWidget : public QWidget {
public:
    struct Hooks {
        std::function<qint64()> getDesktopMemoryCacheBytes;
        std::function<qint64()> clearDesktopMemoryCache;
    };

    CleanerWidget(OSWindow* win, const OSTheme& theme, Hooks hooks)
        : QWidget(win->contentWidget()), m_win(win), m_theme(theme), m_hooks(std::move(hooks)) {
        setAttribute(Qt::WA_TranslucentBackground);

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(20, 18, 20, 18);
        root->setSpacing(14);

        m_heroCard = new QFrame(this);
        m_heroCard->setObjectName("CleanerCard");
        m_cards.push_back(m_heroCard);
        auto* heroLay = new QVBoxLayout(m_heroCard);
        heroLay->setContentsMargins(18, 16, 18, 16);
        heroLay->setSpacing(6);

        auto* heroTop = new QHBoxLayout();
        auto* leftCol = new QVBoxLayout();
        leftCol->setSpacing(2);

        m_heroLabel = new QLabel("TOTAL RECLAIMABLE CACHE", m_heroCard);
        m_totalSizeLabel = new QLabel("Scanning...", m_heroCard);
        m_statusLabel = new QLabel("Analyzing T OS memory and virtual / caches...", m_heroCard);

        leftCol->addWidget(m_heroLabel);
        leftCol->addWidget(m_totalSizeLabel);
        leftCol->addWidget(m_statusLabel);

        m_btnRescan = new QPushButton("Rescan", m_heroCard);
        m_btnRescan->setCursor(Qt::PointingHandCursor);

        m_btnClean = new QPushButton("Clean Cache", m_heroCard);
        m_btnClean->setCursor(Qt::PointingHandCursor);

        auto* btnCol = new QVBoxLayout();
        btnCol->setSpacing(6);
        btnCol->addWidget(m_btnClean);
        btnCol->addWidget(m_btnRescan);

        heroTop->addLayout(leftCol, 1);
        heroTop->addLayout(btnCol);
        heroLay->addLayout(heroTop);

        m_progress = new QProgressBar(m_heroCard);
        m_progress->setRange(0, 100);
        m_progress->setValue(0);
        m_progress->setTextVisible(false);
        m_progress->setFixedHeight(6);
        heroLay->addWidget(m_progress);

        root->addWidget(m_heroCard);

        auto* listCard = new QFrame(this);
        listCard->setObjectName("CleanerCard");
        m_cards.push_back(listCard);
        auto* listLay = new QVBoxLayout(listCard);
        listLay->setContentsMargins(16, 14, 16, 14);
        listLay->setSpacing(12);

        m_catHeader = new QLabel("Cache Breakdown", listCard);
        listLay->addWidget(m_catHeader);

        QString sb = OSPath::sandboxRoot();

        m_categories = {
            {
                "desktop_ram",
                "T OS Render & Pixmap Cache",
                "In-memory icon cache and blurred backdrop buffers",
                {},
                CatKind::Memory,
                true
            },
            {
                "browser_cache",
                "Browser Cache",
                "/BrowserData/Cache & GPUCache",
                {
                    QDir(sb).filePath("BrowserData/Cache"),
                    QDir(sb).filePath("BrowserData/GPUCache"),
                    QDir(sb).filePath("BrowserData/Code Cache"),
                    QDir(sb).filePath("BrowserData/ShaderCache")
                },
                CatKind::DirList,
                true
            },
            {
                "tos_tmp",
                "Temporary & Runtime Files",
                "/tmp & /.runtime",
                {
                    QDir(sb).filePath("tmp"),
                    QDir(sb).filePath(".runtime")
                },
                CatKind::DirList,
                true
            },
            {
                "appdata_cache",
                "Sandboxed App Caches & Logs",
                "/.appdata/*/.cache, .tmp & launch logs",
                {QDir(sb).filePath(".appdata")},
                CatKind::AppDataCache,
                true
            }
        };

        for (int i = 0; i < m_categories.size(); ++i) {
            auto& cat = m_categories[i];
            auto* row = new QHBoxLayout();
            row->setSpacing(10);

            auto* textCol = new QVBoxLayout();
            textCol->setSpacing(2);
            auto* nameLbl = new QLabel(cat.title, listCard);
            auto* descLbl = new QLabel(cat.description, listCard);
            descLbl->setWordWrap(true);
            m_rowHeadings.push_back(nameLbl);
            m_rowSubs.push_back(descLbl);
            textCol->addWidget(nameLbl);
            textCol->addWidget(descLbl);

            auto* sizeLbl = new QLabel("0 B", listCard);
            sizeLbl->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            sizeLbl->setMinimumWidth(82);
            m_sizeLabels.push_back(sizeLbl);

            auto* sw = new ToggleSwitch(cat.enabled, listCard);
            sw->onToggled = [this, i](bool on) {
                m_categories[i].enabled = on;
                updateTotalsUI();
            };
            m_switches.push_back(sw);

            row->addLayout(textCol, 1);
            row->addWidget(sizeLbl);
            row->addWidget(sw);
            listLay->addLayout(row);
        }

        root->addWidget(listCard);
        root->addStretch();

        connect(m_btnRescan, &QPushButton::clicked, this, &CleanerWidget::scanCaches);
        connect(m_btnClean, &QPushButton::clicked, this, &CleanerWidget::cleanSelectedCaches);

        applyTheme(theme);
        QTimer::singleShot(100, this, &CleanerWidget::scanCaches);
    }

    void applyTheme(const OSTheme& theme) {
        m_theme = theme;

        for (QFrame* card : m_cards) {
            card->setStyleSheet(QString(
                "QFrame#CleanerCard { background-color: %1; border: 1px solid %2; border-radius: 10px; }")
                .arg(theme.surfaceCard(), theme.borderHex()));
        }

        m_heroLabel->setStyleSheet(QString("color: %1; font-size: %2px; font-weight: bold; letter-spacing: 0.6px; background: transparent; border: none;")
            .arg(theme.textSecondary()).arg(theme.scaledFont(10)));
        m_totalSizeLabel->setStyleSheet(QString("color: %1; font-size: %2px; font-weight: bold; background: transparent; border: none;")
            .arg(theme.textPrimary()).arg(theme.scaledFont(26)));
        m_statusLabel->setStyleSheet(QString("color: %1; font-size: %2px; background: transparent; border: none;")
            .arg(theme.textSecondary()).arg(theme.scaledFont(12)));

        m_catHeader->setStyleSheet(QString("color: %1; font-size: %2px; font-weight: bold; background: transparent; border: none;")
            .arg(theme.textPrimary()).arg(theme.scaledFont(13)));

        for (auto* l : m_rowHeadings) {
            l->setStyleSheet(QString("color: %1; font-size: %2px; font-weight: bold; background: transparent; border: none;")
                .arg(theme.textPrimary()).arg(theme.scaledFont(12)));
        }
        for (auto* l : m_rowSubs) {
            l->setStyleSheet(QString("color: %1; font-size: %2px; background: transparent; border: none;")
                .arg(theme.textSecondary()).arg(theme.scaledFont(11)));
        }
        for (auto* l : m_sizeLabels) {
            l->setStyleSheet(QString("color: %1; font-size: %2px; font-weight: bold; background: transparent; border: none;")
                .arg(theme.effectiveAccent()).arg(theme.scaledFont(12)));
        }

        m_btnClean->setStyleSheet(QString(
            "QPushButton { background: %1; color: %2; border: none; border-radius: 7px; "
            "padding: 8px 16px; font-weight: bold; font-size: %3px; }"
            "QPushButton:hover { background: %4; }")
            .arg(theme.effectiveAccent(), theme.accentButtonText())
            .arg(theme.scaledFont(12))
            .arg(theme.accentHoverHex()));

        m_btnRescan->setStyleSheet(QString(
            "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 7px; "
            "padding: 6px 14px; font-size: %4px; }"
            "QPushButton:hover { background: %5; }")
            .arg(theme.darkMode ? "#27272a" : "#ffffff")
            .arg(theme.textPrimary())
            .arg(theme.borderHex())
            .arg(theme.scaledFont(12))
            .arg(theme.darkMode ? "#3f3f46" : "#f4f4f5"));

        m_progress->setStyleSheet(QString(
            "QProgressBar { background: %1; border: none; border-radius: 3px; }"
            "QProgressBar::chunk { background: %2; border-radius: 3px; }")
            .arg(theme.darkMode ? "#27272a" : "#e4e4e7")
            .arg(theme.effectiveAccent()));

        for (auto* sw : m_switches) {
            sw->setStyleColors(theme.effectiveAccent(), theme.darkMode);
        }
    }

private:
    enum class CatKind { Memory, DirList, AppDataCache };

    struct CacheCategory {
        QString id;
        QString title;
        QString description;
        QStringList paths;
        CatKind kind = CatKind::DirList;
        bool enabled = true;
        qint64 bytes = 0;
        int fileCount = 0;
    };

    OSWindow* m_win = nullptr;
    OSTheme m_theme;
    Hooks m_hooks;

    QFrame* m_heroCard = nullptr;
    QLabel* m_heroLabel = nullptr;
    QLabel* m_totalSizeLabel = nullptr;
    QLabel* m_statusLabel = nullptr;
    QLabel* m_catHeader = nullptr;
    QPushButton* m_btnClean = nullptr;
    QPushButton* m_btnRescan = nullptr;
    QProgressBar* m_progress = nullptr;

    QVector<QFrame*> m_cards;
    QVector<QLabel*> m_rowHeadings;
    QVector<QLabel*> m_rowSubs;
    QVector<QLabel*> m_sizeLabels;
    QVector<ToggleSwitch*> m_switches;
    QVector<CacheCategory> m_categories;

    static QString formatBytes(qint64 bytes) {
        const char* units[] = {"B", "KB", "MB", "GB"};
        double val = static_cast<double>(qMax<qint64>(0, bytes));
        int idx = 0;
        while (val >= 1024.0 && idx < 3) {
            val /= 1024.0;
            idx++;
        }
        return idx == 0 ? QString::number(qMax<qint64>(0, bytes)) + " B"
                        : QString::number(val, 'f', 1) + " " + units[idx];
    }

    static QPair<qint64, int> measureDir(const QString& path) {
        qint64 total = 0;
        int count = 0;
        QFileInfo rootInfo(path);
        if (!rootInfo.exists() || !rootInfo.isDir()) return {0, 0};

        QDirIterator it(path, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot,
                        QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            QFileInfo fi = it.fileInfo();
            if (!fi.isSymLink()) {
                total += fi.size();
                count++;
            }
        }
        return {total, count};
    }

    static QPair<qint64, int> clearDirContents(const QString& path) {
        qint64 freed = 0;
        int removed = 0;
        QDir dir(path);
        if (!dir.exists()) return {0, 0};

        QFileInfoList entries = dir.entryInfoList(
            QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
        for (const QFileInfo& info : entries) {
            if (info.isDir() && !info.isSymLink()) {
                auto [subBytes, subFiles] = measureDir(info.absoluteFilePath());
                if (QDir(info.absoluteFilePath()).removeRecursively()) {
                    freed += subBytes;
                    removed += qMax(1, subFiles);
                } else {
                    auto [fb, fc] = clearDirContents(info.absoluteFilePath());
                    freed += fb;
                    removed += fc;
                    dir.rmdir(info.fileName());
                }
            } else {
                qint64 sz = info.isSymLink() ? 0 : info.size();
                if (QFile::remove(info.absoluteFilePath())) {
                    freed += sz;
                    removed++;
                }
            }
        }
        return {freed, removed};
    }

    static QPair<qint64, int> scanAppDataCaches(const QString& appDataRoot, bool doClean) {
        qint64 totalBytes = 0;
        int totalFiles = 0;
        QDir root(appDataRoot);
        if (!root.exists()) return {0, 0};

        for (const QFileInfo& appEntry : root.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            QDir ad(appEntry.absoluteFilePath());
            for (const QString& sub : QStringList{".cache", ".tmp"}) {
                QString p = ad.filePath(sub);
                if (!QFileInfo::exists(p)) continue;
                auto [b, c] = doClean ? clearDirContents(p) : measureDir(p);
                totalBytes += b;
                totalFiles += c;
            }
            QString logPath = ad.filePath("last_launch.log");
            QFileInfo lfi(logPath);
            if (lfi.exists() && lfi.isFile()) {
                qint64 sz = lfi.size();
                if (doClean) {
                    if (QFile::remove(logPath)) {
                        totalBytes += sz;
                        totalFiles += 1;
                    }
                } else {
                    totalBytes += sz;
                    totalFiles += 1;
                }
            }
        }
        return {totalBytes, totalFiles};
    }

    void scanCaches() {
        m_progress->setValue(25);
        for (int i = 0; i < m_categories.size(); ++i) {
            auto& cat = m_categories[i];
            cat.bytes = 0;
            cat.fileCount = 0;

            if (cat.kind == CatKind::Memory) {
                if (m_hooks.getDesktopMemoryCacheBytes) {
                    cat.bytes = m_hooks.getDesktopMemoryCacheBytes();
                }
                cat.fileCount = cat.bytes > 0 ? 1 : 0;
            } else if (cat.kind == CatKind::AppDataCache) {
                for (const QString& p : cat.paths) {
                    auto [b, c] = scanAppDataCaches(p, false);
                    cat.bytes += b;
                    cat.fileCount += c;
                }
            } else {
                for (const QString& p : cat.paths) {
                    auto [b, c] = measureDir(p);
                    cat.bytes += b;
                    cat.fileCount += c;
                }
            }
            m_sizeLabels[i]->setText(formatBytes(cat.bytes));
        }
        m_progress->setValue(100);
        updateTotalsUI();
    }

    void updateTotalsUI() {
        qint64 selectedBytes = 0;
        int selectedFiles = 0;
        for (const auto& cat : m_categories) {
            if (cat.enabled) {
                selectedBytes += cat.bytes;
                selectedFiles += cat.fileCount;
            }
        }

        m_totalSizeLabel->setText(formatBytes(selectedBytes));
        if (selectedBytes == 0) {
            m_statusLabel->setText("T OS is clean — no selected cache to remove.");
        } else {
            m_statusLabel->setText(QString("Ready to free %1 across %2 cached item(s).")
                .arg(formatBytes(selectedBytes))
                .arg(selectedFiles));
        }
    }

    void cleanSelectedCaches() {
        qint64 totalFreed = 0;
        int totalRemoved = 0;
        m_progress->setValue(10);

        for (int i = 0; i < m_categories.size(); ++i) {
            auto& cat = m_categories[i];
            if (!cat.enabled) continue;

            if (cat.kind == CatKind::Memory) {
                QPixmapCache::clear();
                if (m_hooks.clearDesktopMemoryCache) {
                    totalFreed += m_hooks.clearDesktopMemoryCache();
                }
                if (cat.bytes > 0) totalRemoved++;
            } else if (cat.kind == CatKind::AppDataCache) {
                for (const QString& p : cat.paths) {
                    auto [b, c] = scanAppDataCaches(p, true);
                    totalFreed += b;
                    totalRemoved += c;
                }
            } else {
                for (const QString& p : cat.paths) {
                    auto [b, c] = clearDirContents(p);
                    totalFreed += b;
                    totalRemoved += c;
                }
            }
            m_progress->setValue(10 + ((i + 1) * 80) / m_categories.size());
        }

        scanCaches();
        m_statusLabel->setText(QString("Cleaned %1 (%2 item(s) cleared).")
            .arg(formatBytes(totalFreed))
            .arg(totalRemoved));
    }
};

