#pragma once

#include "OSWindow.hpp"
#include "os_core.h"
#include <QFile>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSet>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QVector>
#include <algorithm>
#include <functional>
#include <unistd.h>

class TaskManagerWidget : public QWidget {
public:
    std::function<QSet<int>()> getTrackedPids;

    TaskManagerWidget(OSWindow* win, const OSTheme& theme)
        : QWidget(win->contentWidget()), m_win(win), m_theme(theme) {
        setAttribute(Qt::WA_TranslucentBackground);

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(12, 10, 12, 10);
        root->setSpacing(10);

        auto* statsRow = new QHBoxLayout();
        statsRow->setSpacing(10);

        auto makeStatBox = [&](const QString& title, QLabel*& valLbl, QProgressBar*& bar) {
            auto* box = new QFrame(this);
            m_cards.push_back(box);
            auto* lay = new QVBoxLayout(box);
            lay->setContentsMargins(10, 8, 10, 8);
            lay->setSpacing(4);

            auto* top = new QHBoxLayout();
            auto* tLbl = new QLabel(title, box);
            tLbl->setStyleSheet("font-size: 11px; font-weight: bold; color: #a1a1aa; background: transparent;");
            valLbl = new QLabel("0%", box);
            valLbl->setStyleSheet("font-size: 11px; font-weight: bold; background: transparent;");
            top->addWidget(tLbl);
            top->addStretch();
            top->addWidget(valLbl);

            bar = new QProgressBar(box);
            bar->setRange(0, 100);
            bar->setTextVisible(false);
            bar->setFixedHeight(6);
            m_bars.push_back(bar);

            lay->addLayout(top);
            lay->addWidget(bar);
            statsRow->addWidget(box, 1);
        };

        makeStatBox("CPU", m_cpuVal, m_cpuBar);
        makeStatBox("RAM", m_ramVal, m_ramBar);
        makeStatBox("DISK", m_diskVal, m_diskBar);
        root->addLayout(statsRow);

        auto* ctrlRow = new QHBoxLayout();
        ctrlRow->setSpacing(8);

        m_search = new QLineEdit(this);
        m_search->setPlaceholderText("Filter T OS tasks by name or PID...");
        m_countLbl = new QLabel("0 tasks", this);
        m_endBtn = new QPushButton("End Task", this);
        m_killBtn = new QPushButton("Force Kill", this);
        m_endBtn->setCursor(Qt::PointingHandCursor);
        m_killBtn->setCursor(Qt::PointingHandCursor);

        ctrlRow->addWidget(m_search, 1);
        ctrlRow->addWidget(m_countLbl);
        ctrlRow->addWidget(m_endBtn);
        ctrlRow->addWidget(m_killBtn);
        root->addLayout(ctrlRow);

        m_table = new QTableWidget(0, 3, this);
        m_table->setHorizontalHeaderLabels({"PID", "T OS Process", "Memory (MB)"});
        m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        m_table->verticalHeader()->setVisible(false);
        m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_table->setSelectionMode(QAbstractItemView::SingleSelection);
        m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_table->setShowGrid(false);
        root->addWidget(m_table, 1);

        connect(m_search, &QLineEdit::textChanged, this, [this]() { refreshProcesses(); });
        connect(m_endBtn, &QPushButton::clicked, this, [this]() { killSelected(false); });
        connect(m_killBtn, &QPushButton::clicked, this, [this]() { killSelected(true); });
        connect(m_table, &QTableWidget::itemSelectionChanged, this, [this]() { updateKillButtons(); });

        m_timer = new QTimer(this);
        connect(m_timer, &QTimer::timeout, this, [this]() { refreshAll(); });
        m_timer->start(1500);

        m_win->onBeforeClose = [this]() {
            if (m_timer) m_timer->stop();
        };

        applyTheme(theme);
        refreshAll();
    }

    void applyTheme(const OSTheme& theme) {
        m_theme = theme;
        QString cardBg = theme.darkMode ? "rgba(30, 30, 36, 160)" : "rgba(244, 244, 245, 200)";
        QString border = theme.borderHex();
        QString text = theme.textPrimary();

        for (auto* c : m_cards) {
            c->setStyleSheet(QString("QFrame { background: %1; border: 1px solid %2; border-radius: 6px; color: %3; }")
                                 .arg(cardBg, border, text));
        }
        for (auto* b : m_bars) {
            b->setStyleSheet(QString(
                "QProgressBar { background: rgba(113,113,122,60); border: none; border-radius: 3px; }"
                "QProgressBar::chunk { background: %1; border-radius: 3px; }")
                .arg(theme.effectiveAccent()));
        }

        m_search->setStyleSheet(QString(
            "QLineEdit { background: %1; color: %2; border: 1px solid %3; border-radius: 5px; padding: 5px 8px; }")
            .arg(cardBg, text, border));
        m_countLbl->setStyleSheet(QString("color: %1; font-size: 11px; font-weight: 600; background: transparent;")
            .arg(theme.textSecondary()));

        m_endBtn->setStyleSheet(QString(
            "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 5px; padding: 5px 12px; }"
            "QPushButton:hover { background: %4; color: %5; }"
            "QPushButton:disabled { opacity: 0.4; }")
            .arg(cardBg, text, border, theme.effectiveAccent(), theme.accentButtonText()));

        m_killBtn->setStyleSheet(
            "QPushButton { background: #dc2626; color: #ffffff; border: none; border-radius: 5px; padding: 5px 12px; font-weight: bold; }"
            "QPushButton:hover { background: #b91c1c; }"
            "QPushButton:disabled { background: #52525b; }");

        m_table->setStyleSheet(QString(
            "QTableWidget { background: %1; color: %2; border: 1px solid %3; border-radius: 6px; "
            "selection-background-color: %4; selection-color: %5; }"
            "QHeaderView::section { background: %1; color: #a1a1aa; border: none; padding: 5px 8px; font-weight: bold; }")
            .arg(cardBg, text, border, theme.effectiveAccent(), theme.accentButtonText()));
    }

private:
    OSWindow* m_win = nullptr;
    OSTheme m_theme;
    QVector<QFrame*> m_cards;
    QVector<QProgressBar*> m_bars;
    QLabel* m_cpuVal = nullptr;
    QLabel* m_ramVal = nullptr;
    QLabel* m_diskVal = nullptr;
    QLabel* m_countLbl = nullptr;
    QProgressBar* m_cpuBar = nullptr;
    QProgressBar* m_ramBar = nullptr;
    QProgressBar* m_diskBar = nullptr;
    QLineEdit* m_search = nullptr;
    QPushButton* m_endBtn = nullptr;
    QPushButton* m_killBtn = nullptr;
    QTableWidget* m_table = nullptr;
    QTimer* m_timer = nullptr;

    static int readParentPid(int pid) {
        QFile f(QString("/proc/%1/stat").arg(pid));
        if (!f.open(QIODevice::ReadOnly)) return 0;
        QByteArray data = f.readAll();
        int rp = data.lastIndexOf(')');
        if (rp < 0 || rp + 2 >= data.size()) return 0;
        QList<QByteArray> parts = data.mid(rp + 2).split(' ');
        if (parts.size() >= 2) return parts[1].toInt();
        return 0;
    }

    static bool hasTosEnvMarker(int pid) {
        QFile f(QString("/proc/%1/environ").arg(pid));
        if (!f.open(QIODevice::ReadOnly)) return false;
        QByteArray env = f.read(16384);
        return env.contains("TOS_APP_ID=") ||
               env.contains("TOS_SANDBOX_MODE=") ||
               env.contains("TOS_TERMINAL=1");
    }

    // keep only T OS shell, its children, embedded X11 apps, and sandboxed child trees
    bool isTosOwnedProcess(int pid, int selfPid, const QSet<int>& tracked) const {
        if (pid == selfPid || tracked.contains(pid)) return true;

        int cur = pid;
        for (int depth = 0; depth < 16 && cur > 1; ++depth) {
            int ppid = readParentPid(cur);
            if (ppid <= 1) break;
            if (ppid == selfPid || tracked.contains(ppid)) return true;
            cur = ppid;
        }
        return hasTosEnvMarker(pid);
    }

    void updateKillButtons() {
        int row = m_table->currentRow();
        bool canKill = false;
        if (row >= 0 && m_table->item(row, 0)) {
            int pid = m_table->item(row, 0)->text().toInt();
            canKill = (pid > 1 && pid != static_cast<int>(getpid()));
        }
        m_endBtn->setEnabled(canKill);
        m_killBtn->setEnabled(canKill);
    }

    void refreshAll() {
        TosSysStats st;
        QByteArray path = OSPath::activeHome(m_theme.sandboxMode).toUtf8();
        tos_get_sys_stats(&st, path.constData());

        m_cpuBar->setValue((int)st.cpu_percent);
        m_cpuVal->setText(QString::number(st.cpu_percent, 'f', 1) + "%");

        int ramPct = (st.ram_total_mb > 0) ? (int)((st.ram_used_mb * 100L) / st.ram_total_mb) : 0;
        m_ramBar->setValue(ramPct);
        m_ramVal->setText(QString("%1 / %2 MB").arg(st.ram_used_mb).arg(st.ram_total_mb));

        int diskPct = (st.disk_total_gb > 0.0) ? (int)((st.disk_used_gb * 100.0) / st.disk_total_gb) : 0;
        m_diskBar->setValue(diskPct);
        m_diskVal->setText(QString("%1 / %2 GB")
                               .arg(st.disk_used_gb, 0, 'f', 1)
                               .arg(st.disk_total_gb, 0, 'f', 1));

        refreshProcesses();
    }

    void refreshProcesses() {
        int selectedPid = -1;
        if (m_table->currentRow() >= 0 && m_table->item(m_table->currentRow(), 0)) {
            selectedPid = m_table->item(m_table->currentRow(), 0)->text().toInt();
        }

        const int selfPid = static_cast<int>(getpid());
        QSet<int> tracked = getTrackedPids ? getTrackedPids() : QSet<int>{};

        TosProcInfo procs[512];
        int count = tos_list_processes(procs, 512);

        QVector<TosProcInfo> tosProcs;
        tosProcs.reserve(32);
        for (int i = 0; i < count; ++i) {
            if (isTosOwnedProcess(procs[i].pid, selfPid, tracked)) {
                tosProcs.push_back(procs[i]);
            }
        }

        std::sort(tosProcs.begin(), tosProcs.end(), [selfPid](const TosProcInfo& a, const TosProcInfo& b) {
            if (a.pid == selfPid) return true;
            if (b.pid == selfPid) return false;
            return a.rss_mb > b.rss_mb;
        });

        QString filter = m_search->text().trimmed().toLower();
        m_table->setRowCount(0);

        int restoreRow = -1;
        for (const auto& proc : tosProcs) {
            QString name = (proc.pid == selfPid)
                ? "T OS Shell (cppos)"
                : QString::fromUtf8(proc.name);
            QString pidStr = QString::number(proc.pid);
            if (!filter.isEmpty() && !name.toLower().contains(filter) && !pidStr.contains(filter)) {
                continue;
            }
            int row = m_table->rowCount();
            m_table->insertRow(row);
            m_table->setItem(row, 0, new QTableWidgetItem(pidStr));
            m_table->setItem(row, 1, new QTableWidgetItem(name));
            m_table->setItem(row, 2, new QTableWidgetItem(QString::number(proc.rss_mb) + " MB"));
            if (proc.pid == selectedPid) restoreRow = row;
        }
        m_countLbl->setText(QString("%1 task%2").arg(m_table->rowCount()).arg(m_table->rowCount() == 1 ? "" : "s"));
        if (restoreRow >= 0) m_table->selectRow(restoreRow);
        updateKillButtons();
    }

    void killSelected(bool force) {
        int row = m_table->currentRow();
        if (row < 0 || !m_table->item(row, 0)) return;
        int pid = m_table->item(row, 0)->text().toInt();
        if (pid <= 1 || pid == static_cast<int>(getpid())) return;
        if (tos_kill_process(pid, force ? 1 : 0) == 0) {
            refreshProcesses();
        }
    }
};
