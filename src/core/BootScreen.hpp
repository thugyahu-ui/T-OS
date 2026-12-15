#pragma once

#include "Theme.hpp"
#include <QEasingCurve>
#include <QElapsedTimer>
#include <QFrame>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QParallelAnimationGroup>
#include <QPointer>
#include <QProgressBar>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QRadialGradient>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <QtMath>
#include <functional>

class BootScreen : public QWidget {
public:
    std::function<void()> onFinished;

    explicit BootScreen(QWidget* parent = nullptr) : QWidget(parent) {
        setAttribute(Qt::WA_TranslucentBackground);
        setFocusPolicy(Qt::StrongFocus);

        m_tick = new QTimer(this);
        m_tick->setInterval(16);
        connect(m_tick, &QTimer::timeout, this, [this]() {
            if (m_timer.elapsed() >= kTotalMs) {
                finish();
                return;
            }
            update();
        });
    }

    void start() {
        show();
        raise();
        setFocus();
        m_timer.start();
        m_tick->start();
    }

    void skip() {
        finish();
    }

protected:
    void keyPressEvent(QKeyEvent* e) override {
        if (e->key() == Qt::Key_Escape || e->key() == Qt::Key_Space || e->key() == Qt::Key_Return) {
            finish();
            e->accept();
            return;
        }
        QWidget::keyPressEvent(e);
    }

    void mousePressEvent(QMouseEvent* e) override {
        finish();
        e->accept();
    }

    void paintEvent(QPaintEvent*) override {
        const qreal t = m_timer.isValid() ? qBound(0.0, m_timer.elapsed() / qreal(kTotalMs), 1.0) : 0.0;

        qreal masterAlpha = 1.0;
        if (t > 0.78) {
            qreal fadeT = (t - 0.78) / 0.22;
            masterAlpha = 1.0 - easeOutCubic(fadeT);
        }

        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setOpacity(masterAlpha);

        p.fillRect(rect(), QColor("#000000"));

        const QPointF center(width() / 2.0, height() / 2.0);

        qreal glowAlpha = 34.0 * easeOutCubic(qMin(1.0, t / 0.35));
        QRadialGradient glow(center + QPointF(0, -18), 220);
        glow.setColorAt(0.0, QColor(244, 244, 245, qRound(glowAlpha)));
        glow.setColorAt(1.0, QColor(0, 0, 0, 0));
        p.fillRect(rect(), glow);

        qreal exitScale = (t > 0.78) ? (1.0 + 0.04 * easeOutCubic((t - 0.78) / 0.22)) : 1.0;
        p.save();
        p.translate(center);
        p.scale(exitScale, exitScale);

        qreal emblemT = easeOutCubic(qBound(0.0, t / 0.30, 1.0));
        if (emblemT > 0.01) {
            p.save();
            p.setOpacity(masterAlpha * emblemT);
            qreal s = 0.82 + 0.18 * emblemT;
            p.translate(0, -48);
            p.scale(s, s);
            QPixmap logo = OSIcons::tosLogoPixmap(88, true);
            p.drawPixmap(-44, -44, logo);
            p.restore();
        }

        qreal titleT = easeOutCubic(qBound(0.0, (t - 0.18) / 0.27, 1.0));
        if (titleT > 0.01) {
            p.save();
            p.setOpacity(masterAlpha * titleT);
            qreal yOffset = (1.0 - titleT) * 14.0;

            QFont titleFont = font();
            titleFont.setPointSize(28);
            titleFont.setWeight(QFont::Bold);
            titleFont.setLetterSpacing(QFont::AbsoluteSpacing, 6.0);
            p.setFont(titleFont);

            qreal sheenX = -140.0 + 280.0 * qBound(0.0, (t - 0.30) / 0.45, 1.0);
            QLinearGradient textGrad(sheenX - 60, 0, sheenX + 60, 0);
            textGrad.setColorAt(0.0, QColor("#a1a1aa"));
            textGrad.setColorAt(0.5, QColor("#ffffff"));
            textGrad.setColorAt(1.0, QColor("#a1a1aa"));

            p.setPen(QPen(QBrush(textGrad), 1.0));
            p.drawText(QRectF(-160, 14 + yOffset, 320, 44), Qt::AlignCenter, "T OS");
            p.restore();
        }

        qreal barVis = easeOutCubic(qBound(0.0, (t - 0.28) / 0.14, 1.0));
        qreal loadProg = easeInOutQuad(qBound(0.0, (t - 0.30) / 0.45, 1.0));
        if (barVis > 0.01) {
            p.save();
            p.setOpacity(masterAlpha * barVis);

            const qreal barW = 180.0;
            const qreal barY = 74.0;

            p.setPen(Qt::NoPen);
            p.setBrush(QColor("#27272a"));
            p.drawRoundedRect(QRectF(-barW / 2.0, barY, barW, 3.0), 1.5, 1.5);

            p.setBrush(QColor("#f4f4f5"));
            p.drawRoundedRect(QRectF(-barW / 2.0, barY, barW * loadProg, 3.0), 1.5, 1.5);

            QString status = "Starting T OS...";
            if (loadProg > 0.40) status = "Loading desktop environment...";
            if (loadProg > 0.85) status = "Ready";

            QFont subFont = font();
            subFont.setPointSize(9);
            p.setFont(subFont);
            p.setPen(QColor("#71717a"));
            p.drawText(QRectF(-160, barY + 12, 320, 22), Qt::AlignCenter, status);
            p.restore();
        }

        p.restore();
    }

private:
    static constexpr qint64 kTotalMs = 2600;
    QTimer* m_tick = nullptr;
    QElapsedTimer m_timer;
    bool m_done = false;

    static qreal easeOutCubic(qreal x) {
        return 1.0 - qPow(1.0 - x, 3);
    }

    static qreal easeInOutQuad(qreal x) {
        return x < 0.5 ? 2.0 * x * x : 1.0 - qPow(-2.0 * x + 2.0, 2) / 2.0;
    }

    void finish() {
        if (m_done) return;
        m_done = true;
        if (m_tick) m_tick->stop();
        hide();
        if (onFinished) onFinished();
        deleteLater();
    }
};

class ClickableAccountTile : public QFrame {
public:
    std::function<void()> onClicked;

    explicit ClickableAccountTile(QWidget* parent = nullptr) : QFrame(parent) {
        setCursor(Qt::PointingHandCursor);
    }

protected:
    void mouseReleaseEvent(QMouseEvent* e) override {
        if (e->button() == Qt::LeftButton && rect().contains(e->position().toPoint())) {
            if (onClicked) onClicked();
            e->accept();
            return;
        }
        QFrame::mouseReleaseEvent(e);
    }
};

class LoginOverlay : public QWidget {
public:
    std::function<const QPixmap*()> backdropProvider;
    std::function<void(const QString&)> onSignedIn;
    std::function<void()> onRestart;
    std::function<void()> onShutdown;

    explicit LoginOverlay(QWidget* parent = nullptr) : QWidget(parent) {
        setFocusPolicy(Qt::StrongFocus);
        hide();

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(32, 36, 32, 28);
        root->setSpacing(12);

        m_clockBox = new QWidget(this);
        m_clockBox->setStyleSheet("background: transparent;");
        auto* clkLay = new QVBoxLayout(m_clockBox);
        clkLay->setContentsMargins(0, 0, 0, 0);
        clkLay->setSpacing(4);

        m_clockLbl = new QLabel(m_clockBox);
        m_clockLbl->setAlignment(Qt::AlignCenter);
        m_clockLbl->setStyleSheet("color: #ffffff; font-size: 56px; font-weight: 700; letter-spacing: -1px; background: transparent;");
        m_dateLbl = new QLabel(m_clockBox);
        m_dateLbl->setAlignment(Qt::AlignCenter);
        m_dateLbl->setStyleSheet("color: rgba(244,244,245,205); font-size: 16px; font-weight: 500; background: transparent;");
        clkLay->addWidget(m_clockLbl);
        clkLay->addWidget(m_dateLbl);
        root->addWidget(m_clockBox);
        root->addStretch(1);

        m_card = new QFrame(this);
        m_card->setFixedWidth(346);
        m_card->setStyleSheet(
            "QFrame { background: rgba(18, 20, 26, 210); border: 1px solid rgba(255,255,255,34); border-radius: 18px; }");
        auto* cl = new QVBoxLayout(m_card);
        cl->setContentsMargins(28, 28, 28, 24);
        cl->setSpacing(12);
        cl->setAlignment(Qt::AlignCenter);

        m_avatar = new QLabel("U", m_card);
        m_avatar->setFixedSize(76, 76);
        m_avatar->setAlignment(Qt::AlignCenter);

        m_nameLbl = new QLabel("T OS User", m_card);
        m_nameLbl->setAlignment(Qt::AlignCenter);
        m_nameLbl->setStyleSheet("color: #ffffff; font-size: 19px; font-weight: 700; background: transparent; border: none;");

        m_roleLbl = new QLabel("Admin", m_card);
        m_roleLbl->setAlignment(Qt::AlignCenter);
        m_roleLbl->setStyleSheet("color: #a1a1aa; font-size: 11px; font-weight: 600; background: transparent; border: none;");

        m_passEdit = new QLineEdit(m_card);
        m_passEdit->setEchoMode(QLineEdit::Password);
        m_passEdit->setPlaceholderText("Enter password...");
        m_passEdit->setFixedHeight(38);
        connect(m_passEdit, &QLineEdit::returnPressed, this, &LoginOverlay::attemptLogin);
        connect(m_passEdit, &QLineEdit::textChanged, this, [this]() {
            if (m_errLbl && m_errLbl->isVisible()) m_errLbl->hide();
        });

        m_errLbl = new QLabel("", m_card);
        m_errLbl->setAlignment(Qt::AlignCenter);
        m_errLbl->setStyleSheet("color: #f87171; font-size: 11px; font-weight: 600; background: transparent; border: none;");
        m_errLbl->hide();

        m_welcomeLbl = new QLabel("Welcome", m_card);
        m_welcomeLbl->setAlignment(Qt::AlignCenter);
        m_welcomeLbl->setStyleSheet("color: #e4e4e7; font-size: 13px; font-weight: 600; background: transparent; border: none;");
        m_welcomeLbl->hide();

        m_loginBar = new QProgressBar(m_card);
        m_loginBar->setRange(0, 100);
        m_loginBar->setValue(0);
        m_loginBar->setTextVisible(false);
        m_loginBar->setFixedHeight(4);
        m_loginBar->hide();

        m_signInBtn = new QPushButton("Sign In", m_card);
        m_signInBtn->setCursor(Qt::PointingHandCursor);
        m_signInBtn->setFocusPolicy(Qt::NoFocus);
        m_signInBtn->setFixedHeight(38);
        connect(m_signInBtn, &QPushButton::clicked, this, &LoginOverlay::attemptLogin);

        cl->addWidget(m_avatar, 0, Qt::AlignCenter);
        cl->addWidget(m_nameLbl);
        cl->addWidget(m_roleLbl);
        cl->addSpacing(4);
        cl->addWidget(m_passEdit);
        cl->addWidget(m_errLbl);
        cl->addWidget(m_welcomeLbl);
        cl->addWidget(m_loginBar);
        cl->addWidget(m_signInBtn);

        root->addWidget(m_card, 0, Qt::AlignCenter);

        m_usersHost = new QFrame(this);
        m_usersHost->setObjectName("LoginUserDock");
        m_usersHost->setStyleSheet(
            "QFrame#LoginUserDock { background: rgba(16, 18, 24, 175); border: 1px solid rgba(255,255,255,24); border-radius: 14px; }");
        m_usersLay = new QHBoxLayout(m_usersHost);
        m_usersLay->setContentsMargins(8, 6, 8, 6);
        m_usersLay->setSpacing(6);
        m_usersLay->setAlignment(Qt::AlignCenter);
        root->addWidget(m_usersHost, 0, Qt::AlignCenter);

        root->addStretch(2);

        auto* foot = new QHBoxLayout();
        auto* brandLbl = new QLabel("T OS Desktop", this);
        brandLbl->setStyleSheet("color: rgba(255,255,255,150); font-size: 12px; font-weight: 600; background: transparent;");
        foot->addWidget(brandLbl);
        foot->addStretch();

        QString pwrCss =
            "QPushButton { background: rgba(255,255,255,18); color: #f4f4f5; border: 1px solid rgba(255,255,255,28); "
            "border-radius: 8px; padding: 6px 14px; font-size: 12px; font-weight: 600; }"
            "QPushButton:hover { background: rgba(255,255,255,34); }";
        auto* btnRest = new QPushButton("Restart", this);
        btnRest->setCursor(Qt::PointingHandCursor);
        btnRest->setFocusPolicy(Qt::NoFocus);
        btnRest->setStyleSheet(pwrCss);
        connect(btnRest, &QPushButton::clicked, this, [this]() { if (onRestart) onRestart(); });

        auto* btnShut = new QPushButton("Shut Down", this);
        btnShut->setCursor(Qt::PointingHandCursor);
        btnShut->setFocusPolicy(Qt::NoFocus);
        btnShut->setStyleSheet(
            "QPushButton { background: rgba(220,38,38,150); color: #ffffff; border: 1px solid rgba(248,113,113,90); "
            "border-radius: 8px; padding: 6px 14px; font-size: 12px; font-weight: 600; }"
            "QPushButton:hover { background: #dc2626; }");
        connect(btnShut, &QPushButton::clicked, this, [this]() { if (onShutdown) onShutdown(); });

        foot->addWidget(btnRest);
        foot->addWidget(btnShut);
        root->addLayout(foot);

        m_clockTimer = new QTimer(this);
        connect(m_clockTimer, &QTimer::timeout, this, &LoginOverlay::updateClock);
    }

    void focusInput() {
        if (!isVisible()) return;
        raise();
        if (m_passEdit && m_passEdit->isVisible()) {
            m_passEdit->setFocus(Qt::OtherFocusReason);
        } else {
            setFocus(Qt::OtherFocusReason);
        }
    }

    void present(const AccountStore& store, const OSTheme& theme,
                 const QString& preselectUser = "", bool animateEntrance = true) {
        m_signingIn = false;
        m_store = store;
        m_theme = theme;
        m_selectedUser = preselectUser.isEmpty() ? m_store.activeAccount().username : preselectUser;
        if (m_store.indexOf(m_selectedUser) < 0) m_selectedUser = m_store.activeAccount().username;

        m_passEdit->setStyleSheet(QString(
            "QLineEdit { background: rgba(10,11,16,210); color: #ffffff; border: 1px solid rgba(255,255,255,36); "
            "border-radius: 9px; padding: 0 12px; font-size: 13px; }"
            "QLineEdit:focus { border: 1.5px solid %1; }")
            .arg(m_theme.effectiveAccent()));

        m_signInBtn->setStyleSheet(QString(
            "QPushButton { background: %1; color: %2; border: none; border-radius: 9px; font-size: 13px; font-weight: 700; }"
            "QPushButton:hover { background: %3; }")
            .arg(m_theme.effectiveAccent(), m_theme.accentButtonText(), m_theme.accentHoverHex()));

        m_loginBar->setStyleSheet(QString(
            "QProgressBar { background: rgba(255,255,255,28); border: none; border-radius: 2px; }"
            "QProgressBar::chunk { background: %1; border-radius: 2px; }")
            .arg(m_theme.effectiveAccent()));

        m_welcomeLbl->hide();
        m_loginBar->hide();
        m_loginBar->setValue(0);
        m_signInBtn->show();
        m_signInBtn->setEnabled(true);

        rebuildUserPills();
        selectUser(m_selectedUser);
        updateClock();
        m_clockTimer->start(1000);

        if (parentWidget()) setGeometry(parentWidget()->rect());
        if (graphicsEffect()) setGraphicsEffect(nullptr);
        if (m_card->graphicsEffect()) m_card->setGraphicsEffect(nullptr);
        show();
        raise();

        int ms = animateEntrance ? m_theme.animMs(260) : 0;
        if (ms > 0) {
            QTimer::singleShot(0, this, [this, ms]() {
                if (!isVisible() || m_signingIn) return;
                QPoint cardEnd = m_card->pos();
                QPoint cardStart = cardEnd + QPoint(0, 24);
                m_card->move(cardStart);

                auto* group = new QParallelAnimationGroup(this);

                auto* posAnim = new QPropertyAnimation(m_card, "pos", group);
                posAnim->setDuration(ms);
                posAnim->setStartValue(cardStart);
                posAnim->setEndValue(cardEnd);
                posAnim->setEasingCurve(QEasingCurve::OutExpo);
                group->addAnimation(posAnim);

                auto* eff = new QGraphicsOpacityEffect(m_card);
                eff->setOpacity(0.0);
                m_card->setGraphicsEffect(eff);
                auto* opAnim = new QPropertyAnimation(eff, "opacity", group);
                opAnim->setDuration(ms);
                opAnim->setStartValue(0.0);
                opAnim->setEndValue(1.0);
                opAnim->setEasingCurve(QEasingCurve::OutCubic);
                group->addAnimation(opAnim);

                connect(group, &QParallelAnimationGroup::finished, this, [this]() {
                    if (m_card && m_card->graphicsEffect()) m_card->setGraphicsEffect(nullptr);
                    focusInput();
                });
                group->start(QAbstractAnimation::DeleteWhenStopped);
            });
        } else {
            focusInput();
        }
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        const QPixmap* bg = backdropProvider ? backdropProvider() : nullptr;
        if (bg && !bg->isNull()) {
            p.drawPixmap(rect(), *bg);
            p.fillRect(rect(), QColor(8, 10, 16, 130));
        } else {
            QLinearGradient g(0, 0, width(), height());
            g.setColorAt(0.0, QColor("#11131c"));
            g.setColorAt(1.0, QColor("#09090b"));
            p.fillRect(rect(), g);
        }
    }

    void keyPressEvent(QKeyEvent* e) override {
        if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) {
            attemptLogin();
            return;
        }
        QWidget::keyPressEvent(e);
    }

private:
    AccountStore m_store;
    OSTheme m_theme;
    QString m_selectedUser;
    bool m_signingIn = false;

    QWidget* m_clockBox = nullptr;
    QLabel* m_clockLbl = nullptr;
    QLabel* m_dateLbl = nullptr;
    QFrame* m_card = nullptr;
    QLabel* m_avatar = nullptr;
    QLabel* m_nameLbl = nullptr;
    QLabel* m_roleLbl = nullptr;
    QLineEdit* m_passEdit = nullptr;
    QLabel* m_errLbl = nullptr;
    QLabel* m_welcomeLbl = nullptr;
    QProgressBar* m_loginBar = nullptr;
    QPushButton* m_signInBtn = nullptr;
    QFrame* m_usersHost = nullptr;
    QHBoxLayout* m_usersLay = nullptr;
    QTimer* m_clockTimer = nullptr;
    QPointer<QPropertyAnimation> m_shakeAnim;
    QPoint m_shakeOrigPos;

    void updateClock() {
        QDateTime dt = m_theme.currentOSDateTime();
        QString tFmt = m_theme.use24HourClock ? "HH:mm" : "hh:mm AP";
        m_clockLbl->setText(dt.toString(tFmt));
        m_dateLbl->setText(dt.toString("dddd, dd MMMM yyyy"));
    }

    void rebuildUserPills() {
        QLayoutItem* it;
        while ((it = m_usersLay->takeAt(0)) != nullptr) {
            if (it->widget()) it->widget()->deleteLater();
            delete it;
        }
        m_usersHost->setVisible(m_store.accounts.size() > 1);
        if (m_store.accounts.size() <= 1) return;

        QColor accCol(m_theme.effectiveAccent());
        QString activeBg = QString("rgba(%1,%2,%3,48)").arg(accCol.red()).arg(accCol.green()).arg(accCol.blue());

        for (const OSAccount& acc : m_store.accounts) {
            bool active = (acc.username.compare(m_selectedUser, Qt::CaseInsensitive) == 0);
            auto* tile = new ClickableAccountTile(m_usersHost);
            tile->setObjectName("LoginAccTile");
            tile->setStyleSheet(QString(
                "QFrame#LoginAccTile { background: %1; border: 1.5px solid %2; border-radius: 10px; }"
                "QFrame#LoginAccTile:hover { background: rgba(255,255,255,26); border-color: rgba(255,255,255,70); }")
                .arg(active ? activeBg : "transparent",
                     active ? m_theme.effectiveAccent() : "transparent"));

            auto* tl = new QHBoxLayout(tile);
            tl->setContentsMargins(8, 5, 11, 5);
            tl->setSpacing(8);

            QColor avCol(acc.avatarColor.isEmpty() ? "#3b82f6" : acc.avatarColor);
            auto* av = new QLabel(tile);
            av->setFixedSize(26, 26);
            av->setAlignment(Qt::AlignCenter);
            av->setAttribute(Qt::WA_TransparentForMouseEvents);
            av->setStyleSheet("background: transparent; border: none;");
            av->setPixmap(OSIcons::accountAvatarPixmap(acc.avatarPath, 26, avCol));

            auto* textCol = new QVBoxLayout();
            textCol->setContentsMargins(0, 0, 0, 0);
            textCol->setSpacing(0);
            auto* nl = new QLabel(acc.displayName, tile);
            nl->setAttribute(Qt::WA_TransparentForMouseEvents);
            nl->setStyleSheet(QString("color: %1; font-size: 12px; font-weight: %2; background: transparent; border: none;")
                .arg(active ? "#ffffff" : "#d4d4d8", active ? "700" : "500"));
            auto* rl = new QLabel(acc.role, tile);
            rl->setAttribute(Qt::WA_TransparentForMouseEvents);
            rl->setStyleSheet("color: #a1a1aa; font-size: 9px; font-weight: 600; background: transparent; border: none;");
            textCol->addWidget(nl);
            textCol->addWidget(rl);

            tl->addWidget(av);
            tl->addLayout(textCol);

            QString u = acc.username;
            tile->onClicked = [this, u]() {
                if (m_signingIn) return;
                selectUser(u);
                rebuildUserPills();
            };
            m_usersLay->addWidget(tile);
        }
    }

    void selectUser(const QString& username) {
        m_selectedUser = username;
        int idx = m_store.indexOf(username);
        OSAccount acc = (idx >= 0) ? m_store.accounts[idx] : m_store.activeAccount();

        QColor avCol(acc.avatarColor.isEmpty() ? "#10b981" : acc.avatarColor);
        m_avatar->setText("");
        m_avatar->setStyleSheet("background: transparent; border: none;");
        m_avatar->setPixmap(OSIcons::accountAvatarPixmap(acc.avatarPath, 76, avCol));

        m_nameLbl->setText(acc.displayName);
        m_roleLbl->setText(QString("@%1  ·  %2").arg(acc.username, acc.role));
        m_errLbl->hide();
        m_passEdit->clear();
        m_passEdit->setVisible(acc.hasPassword());
        if (acc.hasPassword()) m_passEdit->setFocus(Qt::OtherFocusReason);
    }

    void shakeCard() {
        if (m_shakeAnim) {
            m_shakeAnim->stop();
            m_shakeAnim->deleteLater();
            m_card->move(m_shakeOrigPos);
        } else {
            m_shakeOrigPos = m_card->pos();
        }
        QPoint orig = m_shakeOrigPos;
        auto* anim = new QPropertyAnimation(m_card, "pos", this);
        anim->setDuration(240);
        anim->setKeyValueAt(0.0, orig);
        anim->setKeyValueAt(0.2, orig + QPoint(-10, 0));
        anim->setKeyValueAt(0.4, orig + QPoint(10, 0));
        anim->setKeyValueAt(0.6, orig + QPoint(-6, 0));
        anim->setKeyValueAt(0.8, orig + QPoint(6, 0));
        anim->setKeyValueAt(1.0, orig);
        connect(anim, &QPropertyAnimation::finished, this, [this]() {
            m_shakeAnim = nullptr;
            if (m_passEdit && m_passEdit->isVisible()) {
                m_passEdit->setFocus(Qt::OtherFocusReason);
            }
        });
        m_shakeAnim = anim;
        anim->start(QAbstractAnimation::DeleteWhenStopped);
    }

    void attemptLogin() {
        if (m_signingIn) return;
        int idx = m_store.indexOf(m_selectedUser);
        OSAccount acc = (idx >= 0) ? m_store.accounts[idx] : m_store.activeAccount();
        if (!AccountStore::verifyPassword(acc, m_passEdit->text())) {
            m_errLbl->setText("Incorrect password. Try again.");
            m_errLbl->show();
            m_passEdit->setFocus(Qt::OtherFocusReason);
            m_passEdit->selectAll();
            shakeCard();
            return;
        }

        m_signingIn = true;
        m_clockTimer->stop();
        m_errLbl->hide();
        m_passEdit->clear();
        m_passEdit->hide();
        m_signInBtn->hide();
        m_usersHost->hide();

        m_welcomeLbl->setText("Welcome, " + acc.displayName);
        m_welcomeLbl->show();
        m_loginBar->setValue(0);
        m_loginBar->show();

        QString signedUser = acc.username;
        int progMs = m_theme.animMs(460);
        if (progMs <= 0) {
            m_signingIn = false;
            hide();
            if (onSignedIn) onSignedIn(signedUser);
            return;
        }

        auto* barAnim = new QPropertyAnimation(m_loginBar, "value", this);
        barAnim->setDuration(progMs);
        barAnim->setStartValue(0);
        barAnim->setEndValue(100);
        barAnim->setEasingCurve(QEasingCurve::InOutCubic);

        connect(barAnim, &QPropertyAnimation::finished, this, [this, signedUser]() {
            int outMs = m_theme.animMs(280);
            auto* group = new QParallelAnimationGroup(this);

            QPoint cardStart = m_card->pos();
            auto* lift = new QPropertyAnimation(m_card, "pos", group);
            lift->setDuration(outMs);
            lift->setStartValue(cardStart);
            lift->setEndValue(cardStart + QPoint(0, -34));
            lift->setEasingCurve(QEasingCurve::InCubic);
            group->addAnimation(lift);

            auto* eff = new QGraphicsOpacityEffect(this);
            eff->setOpacity(1.0);
            setGraphicsEffect(eff);
            auto* fade = new QPropertyAnimation(eff, "opacity", group);
            fade->setDuration(outMs);
            fade->setStartValue(1.0);
            fade->setEndValue(0.0);
            fade->setEasingCurve(QEasingCurve::OutCubic);
            group->addAnimation(fade);

            connect(group, &QParallelAnimationGroup::finished, this, [this, signedUser]() {
                setGraphicsEffect(nullptr);
                m_signingIn = false;
                hide();
                if (onSignedIn) onSignedIn(signedUser);
            });
            group->start(QAbstractAnimation::DeleteWhenStopped);
        });
        barAnim->start(QAbstractAnimation::DeleteWhenStopped);
    }
};
