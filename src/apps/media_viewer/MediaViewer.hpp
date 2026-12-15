#pragma once

#include "OSWindow.hpp"
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QHBoxLayout>
#include <QImageReader>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QMovie>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QShortcut>
#include <QSizePolicy>
#include <QSlider>
#include <QStackedWidget>
#include <QStyle>
#include <QTimer>
#include <QTransform>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <atomic>
#include <functional>

#ifdef CPPOS_HAS_MULTIMEDIA
#include <QAudioOutput>
#include <QGraphicsVideoItem>
#include <QMediaPlayer>
#include <QVideoFrame>
#include <QVideoSink>
#endif

// slider that jumps right to where you click instead of stepping weirdly
class ClickJumpSlider : public QSlider {
public:
    std::function<void(int)> onUserCommit;
    std::function<void(int)> onUserScrub;

    explicit ClickJumpSlider(Qt::Orientation o, QWidget* parent = nullptr) : QSlider(o, parent) {
        setCursor(Qt::PointingHandCursor);
    }

    bool isUserDragging() const { return m_dragging; }

protected:
    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() == Qt::LeftButton && maximum() > minimum()) {
            m_dragging = true;
            int val = valueFromX(e->position().x());
            setValue(val);
            if (onUserScrub) onUserScrub(val);
            e->accept();
            return;
        }
        QSlider::mousePressEvent(e);
    }

    void mouseMoveEvent(QMouseEvent* e) override {
        if (m_dragging && (e->buttons() & Qt::LeftButton) && maximum() > minimum()) {
            int val = valueFromX(e->position().x());
            setValue(val);
            if (onUserScrub) onUserScrub(val);
            e->accept();
            return;
        }
        QSlider::mouseMoveEvent(e);
    }

    void mouseReleaseEvent(QMouseEvent* e) override {
        if (m_dragging && e->button() == Qt::LeftButton) {
            m_dragging = false;
            int val = valueFromX(e->position().x());
            setValue(val);
            if (onUserCommit) onUserCommit(val);
            e->accept();
            return;
        }
        QSlider::mouseReleaseEvent(e);
    }

private:
    bool m_dragging = false;

    int valueFromX(qreal x) const {
        qreal w = qMax<qreal>(1.0, width() - 12.0);
        qreal ratio = qBound(0.0, (x - 6.0) / w, 1.0);
        return minimum() + qRound(ratio * double(maximum() - minimum()));
    }
};

class MediaViewerWidget : public QWidget {
public:
    MediaViewerWidget(OSWindow* win, const OSTheme& theme, const QString& initialFile = "")
        : QWidget(win->contentWidget()), m_win(win), m_theme(theme) {
        setAttribute(Qt::WA_TranslucentBackground);
        m_uiTimer.start();
        m_scrubTimer.start();

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(0);

        m_toolbar = new QFrame(this);
        m_toolbar->setFixedHeight(42);
        auto* tb = new QHBoxLayout(m_toolbar);
        tb->setContentsMargins(10, 6, 10, 6);
        tb->setSpacing(6);

        m_btnOpen = new QPushButton("Open Media", m_toolbar);
        m_btnOpen->setCursor(Qt::PointingHandCursor);

        m_btnPrev = new QPushButton("← Prev", m_toolbar);
        m_btnPrev->setCursor(Qt::PointingHandCursor);
        m_btnPrev->setEnabled(false);
        m_btnNext = new QPushButton("Next →", m_toolbar);
        m_btnNext->setCursor(Qt::PointingHandCursor);
        m_btnNext->setEnabled(false);

        m_infoLabel = new QLabel("No media loaded", m_toolbar);

        tb->addWidget(m_btnOpen);
        tb->addWidget(m_btnPrev);
        tb->addWidget(m_btnNext);
        tb->addStretch();
        tb->addWidget(m_infoLabel);
        root->addWidget(m_toolbar);

        m_stack = new QStackedWidget(this);
        m_stack->setContentsMargins(0, 0, 0, 0);
        m_stack->setStyleSheet("background: transparent;");

        auto* emptyPage = new QWidget(this);
        emptyPage->setStyleSheet("background: transparent;");
        auto* emptyLay = new QVBoxLayout(emptyPage);
        emptyLay->setAlignment(Qt::AlignCenter);
        emptyLay->setSpacing(10);

        m_emptyBadge = new QLabel("AV", emptyPage);
        m_emptyBadge->setFixedSize(64, 64);
        m_emptyBadge->setAlignment(Qt::AlignCenter);
        m_emptyTitle = new QLabel("Media Studio", emptyPage);
        m_emptyTitle->setAlignment(Qt::AlignCenter);
        m_emptySub = new QLabel(
            "Open images (PNG, JPG, WebP, GIF) or videos (MP4, MKV, WebM, AVI).\n"
            "Double-click any media file in File Manager or Desktop to launch.",
            emptyPage);
        m_emptySub->setAlignment(Qt::AlignCenter);

        emptyLay->addWidget(m_emptyBadge, 0, Qt::AlignCenter);
        emptyLay->addWidget(m_emptyTitle);
        emptyLay->addWidget(m_emptySub);
        m_stack->addWidget(emptyPage);

        auto* imgPage = new QWidget(this);
        imgPage->setStyleSheet("background: transparent;");
        auto* imgLay = new QVBoxLayout(imgPage);
        imgLay->setContentsMargins(0, 0, 0, 0);
        imgLay->setSpacing(0);

        m_scroll = new QScrollArea(imgPage);
        m_scroll->setAlignment(Qt::AlignCenter);
        m_scroll->setWidgetResizable(false);
        m_scroll->viewport()->setAutoFillBackground(false);
        m_scroll->setStyleSheet("QScrollArea { background: transparent; border: none; }");

        m_imageLabel = new QLabel(m_scroll);
        m_imageLabel->setAlignment(Qt::AlignCenter);
        m_imageLabel->setStyleSheet("background: transparent;");
        m_scroll->setWidget(m_imageLabel);
        imgLay->addWidget(m_scroll, 1);

        m_imgBar = new QFrame(imgPage);
        m_imgBar->setFixedHeight(42);
        auto* ib = new QHBoxLayout(m_imgBar);
        ib->setContentsMargins(12, 5, 12, 5);
        ib->setSpacing(6);

        auto* btnZoomOut = makeBarBtn("−", m_imgBar);
        m_zoomLabel = new QLabel("Fit", m_imgBar);
        m_zoomLabel->setFixedWidth(52);
        m_zoomLabel->setAlignment(Qt::AlignCenter);
        auto* btnZoomIn = makeBarBtn("+", m_imgBar);
        auto* btnFit = makeBarBtn("Fit", m_imgBar);
        auto* btnActual = makeBarBtn("100%", m_imgBar);
        auto* btnRotL = makeBarBtn("↺ -90°", m_imgBar);
        auto* btnRotR = makeBarBtn("↻ +90°", m_imgBar);

        ib->addStretch();
        ib->addWidget(btnZoomOut);
        ib->addWidget(m_zoomLabel);
        ib->addWidget(btnZoomIn);
        ib->addWidget(btnFit);
        ib->addWidget(btnActual);
        ib->addWidget(btnRotL);
        ib->addWidget(btnRotR);
        ib->addStretch();
        imgLay->addWidget(m_imgBar);
        m_stack->addWidget(imgPage);

        auto* vidPage = new QWidget(this);
        vidPage->setStyleSheet("background: #09090b;");
        auto* vidLay = new QVBoxLayout(vidPage);
        vidLay->setContentsMargins(0, 0, 0, 0);
        vidLay->setSpacing(0);

#ifdef CPPOS_HAS_MULTIMEDIA
        m_videoScene = new QGraphicsScene(this);
        m_videoScene->setBackgroundBrush(QColor("#09090b"));

        m_videoItem = new QGraphicsVideoItem();
        m_videoItem->setAspectRatioMode(Qt::KeepAspectRatio);
        m_videoScene->addItem(m_videoItem);

        m_videoView = new QGraphicsView(m_videoScene, vidPage);
        m_videoView->setFrameShape(QFrame::NoFrame);
        m_videoView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_videoView->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_videoView->setAlignment(Qt::AlignCenter);
        m_videoView->setBackgroundBrush(QColor("#09090b"));
        m_videoView->setRenderHint(QPainter::SmoothPixmapTransform, true);
        m_videoView->setViewportUpdateMode(QGraphicsView::SmartViewportUpdate);
        m_videoView->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        m_videoView->setStyleSheet("background: #09090b; border: none;");
        vidLay->addWidget(m_videoView, 1);

        m_vidErrorLabel = new QLabel(vidPage);
        m_vidErrorLabel->setAlignment(Qt::AlignCenter);
        m_vidErrorLabel->setWordWrap(true);
        m_vidErrorLabel->setStyleSheet("color: #f87171; font-size: 13px; padding: 10px; background: #09090b;");
        m_vidErrorLabel->hide();
        vidLay->addWidget(m_vidErrorLabel);

        m_player = new QMediaPlayer(this);
        m_audioOut = new QAudioOutput(this);
        m_audioOut->setVolume(0.8f);
        m_player->setAudioOutput(m_audioOut);
        m_player->setVideoOutput(m_videoItem);

        connect(m_videoItem, &QGraphicsVideoItem::nativeSizeChanged, this, [this](const QSizeF& sz) {
            if (sz.isValid() && sz.width() > 0 && sz.height() > 0) {
                m_nativeVideoSize = sz.toSize();
                updateResButtonText();
                updateVideoLayout();
            }
        });

        if (QVideoSink* sink = m_videoItem->videoSink()) {
            connect(sink, &QVideoSink::videoFrameChanged, this, [this](const QVideoFrame& frame) {
                if (!frame.isValid()) return;
                m_frameCounter.fetch_add(1, std::memory_order_relaxed);
                QSize sz = frame.size();
                if (sz.isValid() && sz != m_nativeVideoSize) {
                    m_nativeVideoSize = sz;
                    updateResButtonText();
                    updateVideoLayout();
                }
            });
        }

        m_fpsTimer = new QTimer(this);
        m_fpsTimer->setInterval(500);
        connect(m_fpsTimer, &QTimer::timeout, this, [this]() {
            int frames = m_frameCounter.exchange(0, std::memory_order_relaxed);
            m_currentFps = frames * 2;
            if (m_btnFps) {
                m_btnFps->setText(m_showFps ? QString("%1 FPS").arg(m_currentFps) : "FPS: Off");
            }
        });

        m_vidBar = new QFrame(vidPage);
        m_vidBar->setFixedHeight(48);
        auto* vb = new QHBoxLayout(m_vidBar);
        vb->setContentsMargins(10, 6, 10, 6);
        vb->setSpacing(6);

        m_btnPlayPause = makeBarBtn("Pause", m_vidBar);
        m_btnPlayPause->setMinimumWidth(60);
        auto* btnStop = makeBarBtn("Stop", m_vidBar);

        m_seekSlider = new ClickJumpSlider(Qt::Horizontal, m_vidBar);
        m_seekSlider->setRange(0, 0);

        m_timeLabel = new QLabel("00:00 / 00:00", m_vidBar);
        m_timeLabel->setFixedWidth(96);
        m_timeLabel->setAlignment(Qt::AlignCenter);

        m_btnFps = makeBarBtn("0 FPS", m_vidBar);
        m_btnFps->setToolTip("Toggle live FPS counter");
        m_btnFps->setMinimumWidth(64);
        connect(m_btnFps, &QPushButton::clicked, this, [this]() {
            m_showFps = !m_showFps;
            m_btnFps->setText(m_showFps ? QString("%1 FPS").arg(m_currentFps) : "FPS: Off");
        });

        m_btnRes = makeBarBtn("RES: Auto", m_vidBar);
        m_btnRes->setToolTip("Change video display resolution & scaling");
        connect(m_btnRes, &QPushButton::clicked, this, [this]() { showResolutionMenu(); });

        m_btnMute = makeBarBtn("VOL 80%", m_vidBar);
        m_btnMute->setToolTip("Mute / Unmute (M)");
        m_btnMute->setMinimumWidth(68);
        m_volSlider = new ClickJumpSlider(Qt::Horizontal, m_vidBar);
        m_volSlider->setRange(0, 100);
        m_volSlider->setValue(80);
        m_volSlider->setFixedWidth(78);

        vb->addWidget(m_btnPlayPause);
        vb->addWidget(btnStop);
        vb->addWidget(m_seekSlider, 1);
        vb->addWidget(m_timeLabel);
        vb->addWidget(m_btnFps);
        vb->addWidget(m_btnRes);
        vb->addWidget(m_btnMute);
        vb->addWidget(m_volSlider);
        vidLay->addWidget(m_vidBar);

        connect(m_btnPlayPause, &QPushButton::clicked, this, [this]() { togglePlayPause(); });
        connect(btnStop, &QPushButton::clicked, this, [this]() {
            m_player->stop();
            m_seekSlider->setValue(0);
            updateTimeLabel(0, m_player->duration());
        });
        connect(m_player, &QMediaPlayer::playbackStateChanged, this, [this](QMediaPlayer::PlaybackState st) {
            m_btnPlayPause->setText(st == QMediaPlayer::PlayingState ? "Pause" : "Play");
            if (st == QMediaPlayer::PlayingState) {
                if (!m_fpsTimer->isActive()) m_fpsTimer->start();
            } else {
                m_fpsTimer->stop();
            }
        });
        connect(m_player, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus st) {
            if (st == QMediaPlayer::EndOfMedia) {
                m_btnPlayPause->setText("Play");
                qint64 dur = qMax<qint64>(0, m_player->duration());
                m_seekSlider->setValue(static_cast<int>(dur));
                updateTimeLabel(dur, dur);
            }
        });
        connect(m_player, &QMediaPlayer::errorOccurred, this, [this](QMediaPlayer::Error, const QString& err) {
            m_vidErrorLabel->setText("Video playback error:\n" + err);
            m_vidErrorLabel->show();
        });
        connect(m_player, &QMediaPlayer::durationChanged, this, [this](qint64 dur) {
            qint64 safeDur = qMax<qint64>(0, dur);
            m_seekSlider->setRange(0, static_cast<int>(qMin<qint64>(safeDur, INT_MAX)));
            updateTimeLabel(m_player->position(), safeDur);
        });
        connect(m_player, &QMediaPlayer::positionChanged, this, [this](qint64 pos) {
            if (m_seekSlider->isUserDragging()) return;
            if (m_uiTimer.elapsed() >= 180) {
                m_uiTimer.restart();
                qint64 safePos = qMax<qint64>(0, pos);
                m_seekSlider->blockSignals(true);
                m_seekSlider->setValue(static_cast<int>(qMin<qint64>(safePos, INT_MAX)));
                m_seekSlider->blockSignals(false);
                updateTimeLabel(safePos, qMax<qint64>(0, m_player->duration()));
            }
        });

        m_seekSlider->onUserScrub = [this](int val) {
            updateTimeLabel(val, qMax<qint64>(0, m_player->duration()));
            if (m_scrubTimer.elapsed() >= 120) {
                m_scrubTimer.restart();
                m_player->setPosition(val);
            }
        };
        m_seekSlider->onUserCommit = [this](int val) {
            m_player->setPosition(val);
            updateTimeLabel(val, qMax<qint64>(0, m_player->duration()));
        };

        connect(m_btnMute, &QPushButton::clicked, this, [this]() { toggleMute(); });
        auto applyVol = [this](int v) {
            m_audioOut->setVolume(qBound(0, v, 100) / 100.0f);
            if (v > 0 && m_audioOut->isMuted()) m_audioOut->setMuted(false);
            syncVolumeButton();
        };
        m_volSlider->onUserScrub = applyVol;
        m_volSlider->onUserCommit = applyVol;
        connect(m_volSlider, &QSlider::valueChanged, this, applyVol);
#else
        auto* fallbackLay = new QVBoxLayout(vidPage);
        fallbackLay->setAlignment(Qt::AlignCenter);
        m_fallbackLabel = new QLabel(
            "Video playback requires Qt6 Multimedia.\n"
            "Install qt6-multimedia-dev and rebuild T OS.",
            vidPage);
        m_fallbackLabel->setAlignment(Qt::AlignCenter);
        fallbackLay->addWidget(m_fallbackLabel);
#endif
        m_stack->addWidget(vidPage);
        root->addWidget(m_stack, 1);

        connect(m_btnOpen, &QPushButton::clicked, this, &MediaViewerWidget::pickFile);
        connect(m_btnPrev, &QPushButton::clicked, this, [this]() { stepSibling(-1); });
        connect(m_btnNext, &QPushButton::clicked, this, [this]() { stepSibling(1); });

        connect(btnZoomIn, &QPushButton::clicked, this, [this]() {
            m_fitToWindow = false;
            m_zoom = qMin(4.0, m_zoom * 1.25);
            renderImage();
        });
        connect(btnZoomOut, &QPushButton::clicked, this, [this]() {
            m_fitToWindow = false;
            m_zoom = qMax(0.1, m_zoom / 1.25);
            renderImage();
        });
        connect(btnFit, &QPushButton::clicked, this, [this]() {
            m_fitToWindow = true;
            renderImage();
        });
        connect(btnActual, &QPushButton::clicked, this, [this]() {
            m_fitToWindow = false;
            m_zoom = 1.0;
            renderImage();
        });
        connect(btnRotL, &QPushButton::clicked, this, [this]() {
            m_rotation = (m_rotation + 270) % 360;
            renderImage();
        });
        connect(btnRotR, &QPushButton::clicked, this, [this]() {
            m_rotation = (m_rotation + 90) % 360;
            renderImage();
        });

        auto addKey = [&](const QKeySequence& seq, auto fn) {
            auto* sc = new QShortcut(seq, this);
            sc->setContext(Qt::WidgetWithChildrenShortcut);
            connect(sc, &QShortcut::activated, this, fn);
        };
        addKey(QKeySequence(Qt::Key_Space), [this]() {
            if (m_stack->currentIndex() == 2) togglePlayPause();
        });
        addKey(QKeySequence(Qt::Key_Left), [this]() {
            if (m_stack->currentIndex() == 2) seekRelative(-5000);
            else if (m_stack->currentIndex() == 1) stepSibling(-1);
        });
        addKey(QKeySequence(Qt::Key_Right), [this]() {
            if (m_stack->currentIndex() == 2) seekRelative(5000);
            else if (m_stack->currentIndex() == 1) stepSibling(1);
        });
        addKey(QKeySequence("M"), [this]() {
            if (m_stack->currentIndex() == 2) toggleMute();
        });

        m_win->onBeforeClose = [this]() {
            stopAllMedia();
        };

        applyTheme(theme);
        if (!initialFile.isEmpty() && QFileInfo::exists(initialFile)) {
            openFile(initialFile);
        }
    }

    ~MediaViewerWidget() override {
        stopAllMedia();
    }

    static bool isVideoExtension(const QString& ext) {
        static const QStringList vids = {"mp4", "mkv", "webm", "avi", "mov", "m4v", "flv", "wmv", "mp3", "wav", "ogg", "flac"};
        return vids.contains(ext.toLower());
    }

    static bool isImageExtension(const QString& ext) {
        static const QStringList imgs = {"png", "jpg", "jpeg", "webp", "bmp", "gif", "ico", "svg"};
        return imgs.contains(ext.toLower());
    }

    void openFile(const QString& filePath) {
        QFileInfo info(filePath);
        if (!info.exists()) return;
        if (m_theme.sandboxMode && !OSPath::isInsideSandbox(info.absoluteFilePath())) {
            QMessageBox::warning(nullptr, "Sandbox Mode",
                "Access outside /tos_space is restricted while Sandbox Mode is enabled.");
            return;
        }

        stopAllMedia();
        m_currentFile = info.absoluteFilePath();
        scanSiblingMedia(info.absoluteDir());
        m_btnPrev->setEnabled(m_siblings.size() > 1);
        m_btnNext->setEnabled(m_siblings.size() > 1);
        m_win->setWindowTitleText("Media Studio — " + info.fileName());

        QString ext = info.suffix().toLower();
        if (isVideoExtension(ext)) {
            m_stack->setCurrentIndex(2);
            m_infoLabel->setText(info.fileName() + "  •  " + ext.toUpper());
#ifdef CPPOS_HAS_MULTIMEDIA
            m_vidErrorLabel->hide();
            m_nativeVideoSize = QSize();
            m_frameCounter.store(0, std::memory_order_relaxed);
            m_currentFps = 0;
            m_seekSlider->setRange(0, 0);
            m_seekSlider->setValue(0);
            updateTimeLabel(0, 0);
            updateResButtonText();
            QTimer::singleShot(0, this, [this]() { updateVideoLayout(); });
            m_player->setSource(QUrl::fromLocalFile(m_currentFile));
            m_player->play();
#endif
        } else {
            m_stack->setCurrentIndex(1);
            m_rotation = 0;
            m_fitToWindow = true;
            m_zoom = 1.0;

            if (ext == "gif") {
                m_rawImage = QImage();
                m_movie = new QMovie(m_currentFile, QByteArray(), this);
                if (!m_movie->isValid()) {
                    delete m_movie;
                    m_movie = nullptr;
                    m_imageLabel->setText("Failed to decode animated GIF.");
                    m_infoLabel->setText(info.fileName() + "  •  Error");
                    return;
                }
                m_movie->jumpToFrame(0);
                QSize origSz = m_movie->currentImage().size();
                QSize avail = m_scroll->viewport()->size() - QSize(24, 24);
                if (origSz.isValid() && avail.width() > 60 && avail.height() > 60 &&
                    (origSz.width() > avail.width() || origSz.height() > avail.height())) {
                    m_movie->setScaledSize(origSz.scaled(avail, Qt::KeepAspectRatio));
                }
                m_imageLabel->setMovie(m_movie);
                m_movie->start();
                m_imageLabel->adjustSize();
                m_zoomLabel->setText("GIF");
                m_infoLabel->setText(info.fileName() + "  •  Animated GIF");
            } else {
                QImageReader reader(m_currentFile);
                reader.setAutoTransform(true);
                m_rawImage = reader.read();
                if (m_rawImage.isNull()) {
                    m_imageLabel->setPixmap(QPixmap());
                    m_imageLabel->setText("Cannot decode image:\n" + reader.errorString());
                    m_imageLabel->adjustSize();
                    m_infoLabel->setText(info.fileName() + "  •  Error");
                    return;
                }
                m_infoLabel->setText(QString("%1  •  %2×%3")
                    .arg(info.fileName())
                    .arg(m_rawImage.width())
                    .arg(m_rawImage.height()));
                renderImage();
            }
        }
    }

    void applyTheme(const OSTheme& theme) {
        m_theme = theme;
        QString border = theme.borderHex();
        QString barBg = theme.darkMode
            ? (theme.glassEnabled ? "rgba(22, 22, 26, 130)" : "#18181b")
            : (theme.glassEnabled ? "rgba(255, 255, 255, 130)" : "#fafafa");

        m_toolbar->setStyleSheet(QString("background-color: %1; border-bottom: 1px solid %2;").arg(barBg, border));
        m_imgBar->setStyleSheet(QString("background-color: %1; border-top: 1px solid %2;").arg(barBg, border));

        m_btnOpen->setStyleSheet(QString(
            "QPushButton { background: %1; color: %2; border: none; border-radius: 7px; "
            "padding: 5px 12px; font-weight: 600; font-size: %3px; }"
            "QPushButton:hover { background: %4; }")
            .arg(theme.effectiveAccent(), theme.accentButtonText())
            .arg(theme.scaledFont(11))
            .arg(theme.accentHoverHex()));

        QString secStyle = QString(
            "QPushButton { background: %1; color: %2; border: 1px solid %3; "
            "border-radius: 7px; padding: 4px 10px; font-size: %4px; font-weight: 500; }"
            "QPushButton:hover { background: %5; border-color: %6; }"
            "QPushButton:disabled { color: #71717a; }")
            .arg(theme.darkMode ? "#27272a" : "#ffffff")
            .arg(theme.textPrimary())
            .arg(border)
            .arg(theme.scaledFont(11))
            .arg(theme.darkMode ? "#3f3f46" : "#f4f4f5")
            .arg(theme.effectiveAccent());

        m_btnPrev->setStyleSheet(secStyle);
        m_btnNext->setStyleSheet(secStyle);
        for (QPushButton* b : m_barButtons) b->setStyleSheet(secStyle);

        m_infoLabel->setStyleSheet(QString("color: %1; font-size: %2px; background: transparent;")
            .arg(theme.textSecondary()).arg(theme.scaledFont(11)));
        m_zoomLabel->setStyleSheet(QString("color: %1; font-weight: 600; font-size: %2px; background: transparent;")
            .arg(theme.textPrimary()).arg(theme.scaledFont(11)));

        m_emptyBadge->setStyleSheet(QString(
            "background: %1; color: %2; border-radius: 16px; font-size: 20px; font-weight: 700;")
            .arg(theme.effectiveAccent(), theme.accentButtonText()));
        m_emptyTitle->setStyleSheet(QString("color: %1; font-weight: 700; font-size: %2px; background: transparent;")
            .arg(theme.textPrimary()).arg(theme.scaledFont(16)));
        m_emptySub->setStyleSheet(QString("color: %1; font-size: %2px; background: transparent;")
            .arg(theme.textSecondary()).arg(theme.scaledFont(12)));

#ifdef CPPOS_HAS_MULTIMEDIA
        m_vidBar->setStyleSheet(QString(
            "QFrame { background-color: %1; border-top: 1px solid %2; }"
            "QSlider::groove:horizontal { height: 6px; background: %3; border-radius: 3px; }"
            "QSlider::sub-page:horizontal { background: %4; border-radius: 3px; }"
            "QSlider::handle:horizontal { width: 14px; height: 14px; margin: -4px 0; "
            "border-radius: 7px; background: %4; border: 2px solid %5; }")
            .arg(barBg, border,
                 theme.darkMode ? "#3f3f46" : "#d4d4d8",
                 theme.effectiveAccent(),
                 theme.darkMode ? "#18181b" : "#ffffff"));

        m_timeLabel->setStyleSheet(QString("color: %1; font-size: %2px; background: transparent;")
            .arg(theme.textPrimary()).arg(theme.scaledFont(11)));

        if (m_btnFps) {
            m_btnFps->setStyleSheet(QString(
                "QPushButton { background: %1; color: #10b981; border: 1px solid %2; "
                "border-radius: 7px; padding: 4px 8px; font-size: %3px; font-weight: 700; }"
                "QPushButton:hover { border-color: #10b981; }")
                .arg(theme.darkMode ? "#18181b" : "#f4f4f5", border)
                .arg(theme.scaledFont(10)));
        }
#else
        m_fallbackLabel->setStyleSheet(QString("color: %1; font-size: %2px; background: transparent;")
            .arg(theme.textSecondary()).arg(theme.scaledFont(13)));
#endif
    }

protected:
    void resizeEvent(QResizeEvent* e) override {
        QWidget::resizeEvent(e);
        if (m_stack->currentIndex() == 1 && !m_rawImage.isNull() && m_fitToWindow) {
            renderImage();
        }
#ifdef CPPOS_HAS_MULTIMEDIA
        if (m_stack->currentIndex() == 2) {
            updateVideoLayout();
        }
#endif
    }

    void wheelEvent(QWheelEvent* e) override {
        if (m_stack->currentIndex() == 1 && !m_rawImage.isNull()) {
            m_fitToWindow = false;
            if (e->angleDelta().y() > 0) m_zoom = qMin(4.0, m_zoom * 1.15);
            else m_zoom = qMax(0.1, m_zoom / 1.15);
            renderImage();
            e->accept();
            return;
        }
        QWidget::wheelEvent(e);
    }

private:
    OSWindow* m_win = nullptr;
    OSTheme m_theme;
    QElapsedTimer m_uiTimer;
    QElapsedTimer m_scrubTimer;
    QFrame* m_toolbar = nullptr;
    QPushButton* m_btnOpen = nullptr;
    QPushButton* m_btnPrev = nullptr;
    QPushButton* m_btnNext = nullptr;
    QLabel* m_infoLabel = nullptr;

    QStackedWidget* m_stack = nullptr;
    QLabel* m_emptyBadge = nullptr;
    QLabel* m_emptyTitle = nullptr;
    QLabel* m_emptySub = nullptr;

    QScrollArea* m_scroll = nullptr;
    QLabel* m_imageLabel = nullptr;
    QFrame* m_imgBar = nullptr;
    QLabel* m_zoomLabel = nullptr;
    QVector<QPushButton*> m_barButtons;

    QString m_currentFile;
    QStringList m_siblings;
    QImage m_rawImage;
    QMovie* m_movie = nullptr;
    bool m_fitToWindow = true;
    double m_zoom = 1.0;
    int m_rotation = 0;

#ifdef CPPOS_HAS_MULTIMEDIA
    QGraphicsScene* m_videoScene = nullptr;
    QGraphicsView* m_videoView = nullptr;
    QGraphicsVideoItem* m_videoItem = nullptr;
    QLabel* m_vidErrorLabel = nullptr;
    QMediaPlayer* m_player = nullptr;
    QAudioOutput* m_audioOut = nullptr;
    QFrame* m_vidBar = nullptr;
    QPushButton* m_btnPlayPause = nullptr;
    QPushButton* m_btnFps = nullptr;
    QPushButton* m_btnRes = nullptr;
    QPushButton* m_btnMute = nullptr;
    ClickJumpSlider* m_seekSlider = nullptr;
    ClickJumpSlider* m_volSlider = nullptr;
    QLabel* m_timeLabel = nullptr;

    QTimer* m_fpsTimer = nullptr;
    std::atomic<int> m_frameCounter{0};
    int m_currentFps = 0;
    bool m_showFps = true;
    QSize m_nativeVideoSize;
    QString m_resMode = "Auto";

    void togglePlayPause() {
        if (!m_player) return;
        if (m_player->playbackState() == QMediaPlayer::PlayingState) m_player->pause();
        else m_player->play();
    }

    void toggleMute() {
        if (!m_audioOut) return;
        m_audioOut->setMuted(!m_audioOut->isMuted());
        syncVolumeButton();
    }

    void seekRelative(qint64 deltaMs) {
        if (!m_player) return;
        qint64 dur = qMax<qint64>(0, m_player->duration());
        qint64 next = qBound<qint64>(0, m_player->position() + deltaMs, dur);
        m_player->setPosition(next);
        m_seekSlider->setValue(static_cast<int>(qMin<qint64>(next, INT_MAX)));
        updateTimeLabel(next, dur);
    }

    static QString formatMs(qint64 ms) {
        qint64 secs = qMax<qint64>(0, ms) / 1000;
        qint64 m = secs / 60;
        qint64 s = secs % 60;
        return QString("%1:%2").arg(m, 2, 10, QChar('0')).arg(s, 2, 10, QChar('0'));
    }

    void updateTimeLabel(qint64 pos, qint64 dur) {
        m_timeLabel->setText(formatMs(pos) + " / " + formatMs(dur));
    }

    void syncVolumeButton() {
        if (!m_audioOut || !m_btnMute) return;
        if (m_audioOut->isMuted() || m_volSlider->value() == 0) {
            m_btnMute->setText("MUTED");
        } else {
            m_btnMute->setText(QString("VOL %1%").arg(m_volSlider->value()));
        }
    }

    void updateResButtonText() {
        if (!m_btnRes) return;
        if (m_resMode == "Auto" && m_nativeVideoSize.isValid()) {
            m_btnRes->setText(QString("%1p").arg(m_nativeVideoSize.height()));
            m_btnRes->setToolTip(QString("Source: %1×%2 (Auto Fit)").arg(m_nativeVideoSize.width()).arg(m_nativeVideoSize.height()));
        } else {
            m_btnRes->setText("RES: " + m_resMode);
        }
    }

    void updateVideoLayout() {
        if (!m_videoView || !m_videoItem || !m_videoScene) return;
        QSize vp = m_videoView->viewport()->size();
        if (vp.width() < 20 || vp.height() < 20) return;

        QSizeF target(vp.width(), vp.height());
        Qt::AspectRatioMode mode = Qt::KeepAspectRatio;

        if (m_resMode == "Fill") {
            mode = Qt::KeepAspectRatioByExpanding;
        } else if (m_resMode == "Stretch") {
            mode = Qt::IgnoreAspectRatio;
        } else if (m_resMode == "1080p") {
            target = QSizeF(qMin(vp.width(), 1920), qMin(vp.height(), 1080));
        } else if (m_resMode == "720p") {
            target = QSizeF(qMin(vp.width(), 1280), qMin(vp.height(), 720));
        } else if (m_resMode == "480p") {
            target = QSizeF(qMin(vp.width(), 854), qMin(vp.height(), 480));
        } else if (m_resMode == "Original" && m_nativeVideoSize.isValid()) {
            target = QSizeF(qMin(vp.width(), m_nativeVideoSize.width()),
                            qMin(vp.height(), m_nativeVideoSize.height()));
        }

        m_videoItem->setAspectRatioMode(mode);
        m_videoItem->setSize(target);
        m_videoItem->setPos((vp.width() - target.width()) / 2.0,
                            (vp.height() - target.height()) / 2.0);
        m_videoScene->setSceneRect(0, 0, vp.width(), vp.height());
    }

    void showResolutionMenu() {
        QMenu menu(this);
        menu.setStyleSheet(QString(
            "QMenu { background: %1; color: %2; border: 1px solid %3; border-radius: 8px; padding: 4px; }"
            "QMenu::item { padding: 6px 14px; border-radius: 5px; }"
            "QMenu::item:selected { background: %4; color: %5; }")
            .arg(m_theme.darkMode ? "#18181b" : "#ffffff",
                 m_theme.textPrimary(),
                 m_theme.borderHex(),
                 m_theme.effectiveAccent(),
                 m_theme.accentButtonText()));

        if (m_nativeVideoSize.isValid()) {
            QAction* hdr = menu.addAction(QString("Source: %1×%2").arg(m_nativeVideoSize.width()).arg(m_nativeVideoSize.height()));
            hdr->setEnabled(false);
            menu.addSeparator();
        }

        const QStringList modes = {"Auto", "1080p", "720p", "480p", "Original", "Fill", "Stretch"};
        for (const QString& mode : modes) {
            QString label = (mode == m_resMode) ? ("• " + mode) : ("  " + mode);
            connect(menu.addAction(label), &QAction::triggered, this, [this, mode]() {
                m_resMode = mode;
                updateResButtonText();
                updateVideoLayout();
            });
        }
        menu.exec(m_btnRes->mapToGlobal(QPoint(0, -menu.sizeHint().height())));
    }
#else
    QLabel* m_fallbackLabel = nullptr;
    void togglePlayPause() {}
    void toggleMute() {}
    void seekRelative(qint64) {}
#endif

    QPushButton* makeBarBtn(const QString& txt, QWidget* parent) {
        auto* b = new QPushButton(txt, parent);
        b->setCursor(Qt::PointingHandCursor);
        m_barButtons.push_back(b);
        return b;
    }

    void stopAllMedia() {
        if (m_movie) {
            m_movie->stop();
            m_imageLabel->setMovie(nullptr);
            delete m_movie;
            m_movie = nullptr;
        }
#ifdef CPPOS_HAS_MULTIMEDIA
        if (m_fpsTimer) m_fpsTimer->stop();
        if (m_player) {
            m_player->stop();
            m_player->setSource(QUrl());
        }
#endif
    }

    void pickFile() {
        QString startDir = m_currentFile.isEmpty()
            ? OSPath::activeHome(m_theme.sandboxMode)
            : QFileInfo(m_currentFile).absolutePath();
        QString filter = "Media Files (*.png *.jpg *.jpeg *.webp *.bmp *.gif *.mp4 *.mkv *.webm *.avi *.mov);;Images (*.png *.jpg *.jpeg *.webp *.bmp *.gif);;Videos (*.mp4 *.mkv *.webm *.avi *.mov);;All Files (*)";
        QString file = pickOpenFile(m_theme, "Open Media", startDir, filter);
        if (!file.isEmpty()) openFile(file);
    }

    void scanSiblingMedia(const QDir& dir) {
        m_siblings.clear();
        QFileInfoList list = dir.entryInfoList(QDir::Files, QDir::Name | QDir::IgnoreCase);
        for (const QFileInfo& fi : list) {
            QString ext = fi.suffix().toLower();
            if (isImageExtension(ext) || isVideoExtension(ext)) {
                m_siblings.push_back(fi.absoluteFilePath());
            }
        }
    }

    void stepSibling(int delta) {
        if (m_siblings.size() <= 1) return;
        int idx = m_siblings.indexOf(m_currentFile);
        if (idx < 0) idx = 0;
        else idx = (idx + delta + m_siblings.size()) % m_siblings.size();
        openFile(m_siblings[idx]);
    }

    void renderImage() {
        if (m_rawImage.isNull()) return;

        QImage img = m_rawImage;
        if (m_rotation != 0) {
            QTransform tr;
            tr.rotate(m_rotation);
            img = img.transformed(tr, Qt::SmoothTransformation);
        }

        QSize avail = m_scroll->viewport()->size() - QSize(24, 24);
        if (avail.width() < 40 || avail.height() < 40) avail = QSize(640, 420);

        QSize targetSize;
        if (m_fitToWindow) {
            targetSize = img.size().scaled(avail, Qt::KeepAspectRatio);
            if (targetSize.width() > img.width() && targetSize.height() > img.height()) {
                targetSize = img.size();
            }
            m_zoom = img.width() > 0 ? (double(targetSize.width()) / img.width()) : 1.0;
            m_zoomLabel->setText("Fit");
        } else {
            targetSize = QSize(qMax(1, qRound(img.width() * m_zoom)),
                               qMax(1, qRound(img.height() * m_zoom)));
            m_zoomLabel->setText(QString::number(qRound(m_zoom * 100)) + "%");
        }

        QPixmap pm = QPixmap::fromImage(img).scaled(targetSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        m_imageLabel->setPixmap(pm);
        m_imageLabel->resize(pm.size());
    }
};
