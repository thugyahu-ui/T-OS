#include "Desktop.hpp"
#include <QApplication>
#include <QClipboard>
#include <QColor>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QMessageBox>
#include <QProcess>
#include <QScreen>
#include <QTimer>
#include <QStandardPaths>

void DesktopShell::showCaptureToast(const QPixmap& thumb, const QString& title, const QString& filePath) {
    if (!m_shotToast || !m_desktop) return;
    m_lastCapturePath = filePath;
    if (!thumb.isNull()) {
        m_shotThumb->setPixmap(thumb.scaled(84, 52, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation));
        m_shotThumb->show();
    } else {
        m_shotThumb->hide();
    }
    m_shotTitle->setText(title);
    m_shotSub->setText(QFileInfo(filePath).fileName());
    m_shotToast->adjustSize();

    int targetX = m_desktop->width() - m_shotToast->width() - 14;
    int targetY = m_desktop->height() - currentTaskbarH() - m_shotToast->height() - 12;
    m_shotToast->move(targetX, targetY + 18);
    m_shotToast->show();
    m_shotToast->raise();
    updateEmbeddedX11Masks(false);

    auto* anim = new QPropertyAnimation(m_shotToast, "pos", this);
    anim->setDuration(180);
    anim->setStartValue(QPoint(targetX, targetY + 18));
    anim->setEndValue(QPoint(targetX, targetY));
    anim->setEasingCurve(QEasingCurve::OutQuint);
    connect(anim, &QPropertyAnimation::valueChanged, this, [this]() {
        scheduleEmbeddedX11Masks(false);
    });
    connect(anim, &QPropertyAnimation::finished, this, [this]() {
        updateEmbeddedX11Masks(false);
    });
    anim->start(QAbstractAnimation::DeleteWhenStopped);

    if (m_shotToastTimer) m_shotToastTimer->start(3200);
}

QPixmap DesktopShell::grabTosPreviewPixmap() {
    auto isBlack = [](const QPixmap& p) {
        if (p.isNull() || p.width() < 4 || p.height() < 4) return true;
        QImage tiny = p.scaled(12, 12, Qt::IgnoreAspectRatio, Qt::FastTransformation).toImage();
        for (int y = 0; y < tiny.height(); ++y) {
            for (int x = 0; x < tiny.width(); ++x) {
                QColor c = tiny.pixelColor(x, y);
                if (c.red() > 8 || c.green() > 8 || c.blue() > 8) return false;
            }
        }
        return true;
    };
    if (QScreen* scr = screen() ? screen() : QGuiApplication::primaryScreen()) {
        QPixmap pm = scr->grabWindow(winId());
        if (!isBlack(pm)) return pm;
        QPoint tl = mapToGlobal(QPoint(0, 0));
        QPixmap crop = scr->grabWindow(0, tl.x(), tl.y(), width(), height());
        if (!isBlack(crop)) return crop;
    }
    return grab();
}

void DesktopShell::positionShareOverlays() {
    if (!m_desktop) return;
    if (m_shareNotif && m_shareNotif->isVisible()) {
        int nx = m_desktop->width() - m_shareNotif->width() - 14;
        int ny = m_desktop->height() - currentTaskbarH() - m_shareNotif->height() - 12;
        m_shareNotif->move(qMax(10, nx), qMax(10, ny));
        m_shareNotif->raise();
    }
    if (m_shareBar && m_shareBar->isVisible()) {
        int bx = qBound(8, m_shareBar->x(), qMax(8, m_desktop->width() - m_shareBar->width() - 8));
        int by = qBound(8, m_shareBar->y(), qMax(8, m_desktop->height() - currentTaskbarH() - m_shareBar->height() - 8));
        m_shareBar->move(bx, by);
        m_shareBar->raise();
    }
    if (m_sharePrompt && m_sharePrompt->isVisible()) {
        m_sharePrompt->move((m_desktop->width() - m_sharePrompt->width()) / 2, m_sharePrompt->y());
        m_sharePrompt->raise();
    }
}

void DesktopShell::dismissSharePrompt(bool accepted) {
    if (m_sharePromptTimer) m_sharePromptTimer->stop();
    auto cb = std::move(m_pendingShareDecision);
    m_pendingShareDecision = nullptr;

    if (m_sharePrompt && m_sharePrompt->isVisible()) {
        if (m_sharePromptAnim) { m_sharePromptAnim->stop(); m_sharePromptAnim->deleteLater(); }
        int targetX = (m_desktop->width() - m_sharePrompt->width()) / 2;
        int ms = m_theme.animMs(135);
        if (ms <= 0) {
            m_sharePrompt->hide();
            updateEmbeddedX11Masks(false);
        } else {
            auto* anim = new QPropertyAnimation(m_sharePrompt, "pos", this);
            anim->setDuration(ms);
            anim->setStartValue(m_sharePrompt->pos());
            anim->setEndValue(QPoint(targetX, -m_sharePrompt->height() - 10));
            anim->setEasingCurve(QEasingCurve::InCubic);
            connect(anim, &QPropertyAnimation::valueChanged, this, [this]() {
                scheduleEmbeddedX11Masks(false);
            });
            connect(anim, &QPropertyAnimation::finished, this, [this]() {
                if (m_sharePrompt) m_sharePrompt->hide();
                updateEmbeddedX11Masks(false);
            });
            m_sharePromptAnim = anim;
            anim->start(QAbstractAnimation::DeleteWhenStopped);
        }
    }
    if (cb) cb(accepted);
}

void DesktopShell::showShareRequestBanner(const QString& host, std::function<void(bool)> onDecision) {
    if (!m_sharePrompt || !m_desktop) {
        if (onDecision) onDecision(false);
        return;
    }
    if (m_pendingShareDecision) {
        auto prev = std::move(m_pendingShareDecision);
        m_pendingShareDecision = nullptr;
        prev(false);
    }
    m_pendingShareDecision = std::move(onDecision);
    m_sharePromptTitle->setText(QString("%1 wants to share your T OS screen").arg(host.isEmpty() ? "This site" : host));

    auto refreshThumb = [this]() {
        if (!m_sharePromptImg) return;
        QPixmap snap = grabTosPreviewPixmap();
        if (!snap.isNull()) {
            m_sharePromptImg->setPixmap(snap.scaled(m_sharePromptImg->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        }
    };
    refreshThumb();
    if (!m_sharePromptTimer) {
        m_sharePromptTimer = new QTimer(this);
        m_sharePromptTimer->setInterval(180);
        connect(m_sharePromptTimer, &QTimer::timeout, this, [this]() {
            if (!m_sharePrompt || !m_sharePrompt->isVisible()) { m_sharePromptTimer->stop(); return; }
            QPixmap snap = grabTosPreviewPixmap();
            if (!snap.isNull() && m_sharePromptImg) {
                m_sharePromptImg->setPixmap(snap.scaled(m_sharePromptImg->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
            }
        });
    }
    m_sharePromptTimer->start();

    m_sharePrompt->adjustSize();
    int targetX = (m_desktop->width() - m_sharePrompt->width()) / 2;
    int targetY = 14;
    int ms = m_theme.animMs(190);

    if (m_sharePromptAnim) { m_sharePromptAnim->stop(); m_sharePromptAnim->deleteLater(); }
    m_sharePrompt->move(targetX, -m_sharePrompt->height() - 10);
    m_sharePrompt->show();
    m_sharePrompt->raise();
    updateEmbeddedX11Masks(false);

    if (ms <= 0) {
        m_sharePrompt->move(targetX, targetY);
        updateEmbeddedX11Masks(false);
        return;
    }
    auto* anim = new QPropertyAnimation(m_sharePrompt, "pos", this);
    anim->setDuration(ms);
    anim->setStartValue(QPoint(targetX, -m_sharePrompt->height() - 10));
    anim->setEndValue(QPoint(targetX, targetY));
    anim->setEasingCurve(QEasingCurve::OutQuint);
    connect(anim, &QPropertyAnimation::valueChanged, this, [this]() {
        scheduleEmbeddedX11Masks(false);
    });
    connect(anim, &QPropertyAnimation::finished, this, [this]() {
        updateEmbeddedX11Masks(false);
    });
    m_sharePromptAnim = anim;
    anim->start(QAbstractAnimation::DeleteWhenStopped);
}

void DesktopShell::setScreenShareOverlayActive(bool active, const QString& host) {
    m_shareActive = active;
    if (!active) {
        m_shareBarHidden = false;
        m_shareNotifUserHidden = false;
        if (m_shareBtn) m_shareBtn->hide();
        if (m_shareBar) m_shareBar->hide();
        if (m_shareNotif) m_shareNotif->hide();
        updateEmbeddedX11Masks(false);
        return;
    }

    if (m_shareBtn) {
        m_shareBtn->setText("LIVE · Share");
        m_shareBtn->setToolTip(QString("Sharing T OS with %1 — click to show/hide floating bar").arg(host));
        m_shareBtn->show();
    }
    if (m_shareBar) {
        m_shareBarLbl->setText("Sharing T OS · " + host.left(18));
        m_shareBar->adjustSize();
        if (!m_shareBar->isVisible() && !m_shareBarHidden) {
            int bx = (m_desktop->width() - m_shareBar->width()) / 2;
            m_shareBar->move(qMax(10, bx), 12);
            m_shareBar->show();
            m_shareBar->raise();
        }
    }
    if (m_shareNotif) {
        m_shareNotifTitle->setText("Sharing · " + host.left(16));
        if (!m_shareNotifUserHidden) {
            m_shareNotif->show();
            positionShareOverlays();
        }
    }
    updateEmbeddedX11Masks(false);
}

void DesktopShell::takeDesktopScreenshot() {
    if (m_capturePending) return;
    m_capturePending = true;

    closeStartMenu(true);
    if (m_controlPopupOpen) {
        m_controlPopupOpen = false;
        if (m_ctrlAnim) { m_ctrlAnim->stop(); m_ctrlAnim->deleteLater(); m_ctrlAnim = nullptr; }
        m_controlPopup->hide();
    }
    if (m_shotToast && m_shotToast->isVisible()) m_shotToast->hide();
    updateEmbeddedX11Masks(false);

    QTimer::singleShot(180, this, [this]() {
        m_capturePending = false;
        QPixmap shot = grabTosPreviewPixmap();
        if (shot.isNull()) return;
        QString fileName = "screenshot_" + QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss") + ".png";
        QString dest = QDir(activeDesktopDir()).filePath(fileName);

        if (m_shotFlash && m_desktop) {
            m_shotFlash->trigger(m_desktop->rect(), shot, m_desktop->rect());
        }
        QApplication::clipboard()->setPixmap(shot);
        if (shot.save(dest, "PNG")) {
            rebuildDesktopIcons();
            QTimer::singleShot(250, this, [this, shot, dest]() {
                showCaptureToast(shot, "Screenshot Saved & Copied", dest);
            });
        }
    });
}

void DesktopShell::startRegionScreenshot() {
    if (m_capturePending || !m_snipOverlay || m_snipOverlay->isVisible()) return;
    m_capturePending = true;

    closeStartMenu(true);
    if (m_controlPopupOpen) {
        m_controlPopupOpen = false;
        if (m_ctrlAnim) { m_ctrlAnim->stop(); m_ctrlAnim->deleteLater(); m_ctrlAnim = nullptr; }
        m_controlPopup->hide();
    }
    if (m_shotToast && m_shotToast->isVisible()) m_shotToast->hide();
    updateEmbeddedX11Masks(false);

    QTimer::singleShot(180, this, [this]() {
        m_capturePending = false;
        QPixmap frozen = grabTosPreviewPixmap();
        if (frozen.isNull()) return;
        m_snipOverlay->begin(frozen, rect(), QColor(m_theme.effectiveAccent()));
    });
}

void DesktopShell::updateRecordButtonStyle() {
    if (!m_recBtn) return;
    if (m_recording) {
        qint64 secs = m_recClock.elapsed() / 1000;
        QString mmss = QString("%1:%2").arg(secs / 60, 2, 10, QChar('0')).arg(secs % 60, 2, 10, QChar('0'));
        m_recBtn->setText("STOP " + mmss);
        m_recBtn->setStyleSheet(QString(
            "QPushButton { background: #dc2626; color: #ffffff; border: none; border-radius: 7px; "
            "padding: %1px %2px; font-size: %3px; font-weight: 700; }"
            "QPushButton:hover { background: #b91c1c; }")
            .arg(m_theme.scaled(5)).arg(m_theme.scaled(10)).arg(m_theme.scaledFont(11)));
        m_recBtn->show();
    } else {
        m_recBtn->hide();
    }
    if (m_shareBtn) {
        m_shareBtn->setStyleSheet(QString(
            "QPushButton { background: #059669; color: #ffffff; border: none; border-radius: 7px; "
            "padding: %1px %2px; font-size: %3px; font-weight: 700; }"
            "QPushButton:hover { background: #dc2626; }")
            .arg(m_theme.scaled(5)).arg(m_theme.scaled(10)).arg(m_theme.scaledFont(11)));
    }
}

void DesktopShell::toggleScreenRecording() {
    if (m_recording) stopScreenRecording(true);
    else startScreenRecording();
}

QString DesktopShell::detectFfmpegEncoder(const QString& ffmpegBin) {
    QProcess p;
    p.start(ffmpegBin, {"-hide_banner", "-encoders"});
    if (p.waitForFinished(1500)) {
        QString out = QString::fromUtf8(p.readAllStandardOutput());
        if (out.contains("libx264")) return "libx264";
        if (out.contains("libopenh264")) return "libopenh264";
    }
    return "mpeg4";
}

bool DesktopShell::ffmpegSupportsX11Grab(const QString& ffmpegBin) {
    QProcess p;
    p.start(ffmpegBin, {"-hide_banner", "-devices"});
    if (p.waitForFinished(1500)) {
        QString out = QString::fromUtf8(p.readAllStandardOutput());
        return out.contains("x11grab");
    }
    return false;
}

void DesktopShell::pushRecordingFrame() {
    if (!m_recording || !m_recPipeMode || !m_recProc || m_recProc->state() != QProcess::Running) return;
    if (m_recProc->bytesToWrite() > 8 * 1024 * 1024) return;
    QPixmap pm = grabTosPreviewPixmap();
    if (pm.isNull()) return;
    QImage img = pm.toImage().convertToFormat(QImage::Format_ARGB32);
    if (img.size() != m_recFrameSize) {
        img = img.scaled(m_recFrameSize, Qt::IgnoreAspectRatio, Qt::FastTransformation);
    }
    m_recProc->write(reinterpret_cast<const char*>(img.constBits()), img.sizeInBytes());
}

void DesktopShell::startScreenRecording() {
    closeStartMenu();
    if (m_recording) return;

    QString ffmpegBin = QStandardPaths::findExecutable("ffmpeg");
    if (ffmpegBin.isEmpty()) {
        QMessageBox::warning(this, "Screen Recorder",
            "FFmpeg is required for screen recording.\nInstall it with: pkg install ffmpeg (Termux) or sudo apt install ffmpeg (Linux)");
        return;
    }

    int fps = qBound(15, m_recSettings.fps, 60);
    QString fileName = "recording_" + QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss") + ".mp4";
    m_recOutputPath = QDir(activeDesktopDir()).filePath(fileName);
    m_recErrLog.clear();

    QString encoder = detectFfmpegEncoder(ffmpegBin);
    bool isTermux = qEnvironmentVariableIsSet("TERMUX_VERSION");
    bool useX11Grab = (!isTermux && m_recSettings.fullDisplay && ffmpegSupportsX11Grab(ffmpegBin));

    QStringList args;
    m_recPipeMode = !useX11Grab;

    if (useX11Grab) {
        QScreen* scr = screen() ? screen() : QGuiApplication::primaryScreen();
        QRect screenRect = scr ? scr->geometry() : QRect(0, 0, 1920, 1080);
        int x = qMax(0, screenRect.x());
        int y = qMax(0, screenRect.y());
        int w = qMax(64, (screenRect.width() & ~1));
        int h = qMax(64, (screenRect.height() & ~1));
        if (x + w > screenRect.x() + screenRect.width()) w = qMax(64, ((screenRect.x() + screenRect.width() - x) & ~1));
        if (y + h > screenRect.y() + screenRect.height()) h = qMax(64, ((screenRect.y() + screenRect.height() - y) & ~1));

        QString displayEnv = qEnvironmentVariable("DISPLAY", ":0");
        QString inputStr = QString("%1+%2,%3").arg(displayEnv).arg(x).arg(y);
        QString vf = (m_recSettings.scaleHeight > 0 && h > m_recSettings.scaleHeight)
            ? QString("scale=-2:%1:flags=fast_bilinear,format=yuv420p").arg(m_recSettings.scaleHeight)
            : "format=yuv420p";

        args = {
            "-nostats", "-loglevel", "error", "-y",
            "-f", "x11grab",
            "-draw_mouse", m_recSettings.drawMouse ? "1" : "0",
            "-framerate", QString::number(fps),
            "-video_size", QString("%1x%2").arg(w).arg(h),
            "-i", inputStr,
            "-vf", vf
        };
    } else {
        int w = qMax(64, width() & ~1);
        int h = qMax(64, height() & ~1);
        if (m_recSettings.scaleHeight > 0 && h > m_recSettings.scaleHeight) {
            QSize sc = QSize(w, h).scaled(w, m_recSettings.scaleHeight, Qt::KeepAspectRatio);
            w = qMax(64, sc.width() & ~1);
            h = qMax(64, sc.height() & ~1);
        }
        m_recFrameSize = QSize(w, h);

        args = {
            "-nostats", "-loglevel", "error", "-y",
            "-f", "rawvideo",
            "-pix_fmt", "bgra",
            "-s", QString("%1x%2").arg(w).arg(h),
            "-r", QString::number(fps),
            "-i", "pipe:0",
            "-vf", "format=yuv420p"
        };
    }

    if (encoder == "libx264") {
        args << "-c:v" << "libx264" << "-preset" << "ultrafast" << "-crf" << "24" << "-pix_fmt" << "yuv420p";
    } else if (encoder == "libopenh264") {
        args << "-c:v" << "libopenh264" << "-b:v" << "3M" << "-pix_fmt" << "yuv420p";
    } else {
        args << "-c:v" << "mpeg4" << "-q:v" << "5" << "-pix_fmt" << "yuv420p";
    }
    args << "-movflags" << "+faststart" << m_recOutputPath;

    m_recProc = new QProcess(this);
    m_recProc->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_recProc, &QProcess::readyReadStandardOutput, this, [this]() {
        if (!m_recProc) return;
        m_recErrLog += QString::fromUtf8(m_recProc->readAllStandardOutput());
        if (m_recErrLog.size() > 1024) m_recErrLog = m_recErrLog.right(1024);
    });

    m_recProc->start(ffmpegBin, args);
    if (!m_recProc->waitForStarted(2500)) {
        m_recProc->deleteLater();
        m_recProc = nullptr;
        QMessageBox::critical(this, "Screen Recorder", "Failed to start FFmpeg.");
        return;
    }

    m_recording = true;
    m_recClock.restart();
    updateRecordButtonStyle();

    if (m_recPipeMode) {
        if (!m_recFrameTimer) {
            m_recFrameTimer = new QTimer(this);
            connect(m_recFrameTimer, &QTimer::timeout, this, &DesktopShell::pushRecordingFrame);
        }
        m_recFrameTimer->start(qMax(16, 1000 / fps));
        pushRecordingFrame();
    }

    if (!m_recUiTimer) {
        m_recUiTimer = new QTimer(this);
        connect(m_recUiTimer, &QTimer::timeout, this, [this]() {
            if (!m_recording) { m_recUiTimer->stop(); return; }
            if (!m_recProc || m_recProc->state() == QProcess::NotRunning) {
                QString err = m_recErrLog.trimmed();
                stopScreenRecording(false);
                if (!err.isEmpty()) {
                    QMessageBox::warning(this, "Screen Recorder Stopped",
                        "FFmpeg stopped unexpectedly:\n" + err);
                }
                return;
            }
            updateRecordButtonStyle();
        });
    }
    m_recUiTimer->start(500);
}

void DesktopShell::stopScreenRecording(bool notify) {
    if (!m_recording) return;
    m_recording = false;
    if (m_recFrameTimer) m_recFrameTimer->stop();
    if (m_recUiTimer) m_recUiTimer->stop();

    if (m_recProc) {
        if (m_recProc->state() != QProcess::NotRunning) {
            if (!m_recPipeMode) {
                m_recProc->write("q\n");
            }
            m_recProc->closeWriteChannel();
            if (!m_recProc->waitForFinished(5000)) {
                m_recProc->terminate();
                if (!m_recProc->waitForFinished(2000)) m_recProc->kill();
            }
        }
        m_recProc->deleteLater();
        m_recProc = nullptr;
    }
    m_recPipeMode = false;
    updateRecordButtonStyle();

    if (notify && QFileInfo::exists(m_recOutputPath)) {
        rebuildDesktopIcons();
        showCaptureToast(grabTosPreviewPixmap(), "Recording Saved", m_recOutputPath);
    }
}
