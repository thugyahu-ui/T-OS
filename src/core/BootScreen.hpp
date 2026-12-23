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
        if (parent) setAttribute(Qt::WA_TranslucentBackground);
        else setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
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

    void skip() { finish(); }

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
        qreal t = m_timer.isValid() ? qBound(0.0, m_timer.elapsed() / qreal(kTotalMs), 1.0) : 0.0;
        qreal alpha = (t > 0.78) ? (1.0 - easeOut((t - 0.78) / 0.22)) : 1.0;

        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setOpacity(alpha);
        p.fillRect(rect(), QColor("#000000"));

        QPointF ctr(width() / 2.0, height() / 2.0);
        qreal glowA = 32.0 * easeOut(qMin(1.0, t / 0.35));
        QRadialGradient glow(ctr + QPointF(0, -18), 210);
        glow.setColorAt(0.0, QColor(244, 244, 245, qRound(glowA)));
        glow.setColorAt(1.0, QColor(0, 0, 0, 0));
        p.fillRect(rect(), glow);

        qreal sc = (t > 0.78) ? (1.0 + 0.04 * easeOut((t - 0.78) / 0.22)) : 1.0;
        p.save();
        p.translate(ctr);
        p.scale(sc, sc);

        qreal logoT = easeOut(qBound(0.0, t / 0.30, 1.0));
        if (logoT > 0.01) {
            p.save();
            p.setOpacity(alpha * logoT);
            qreal ls = 0.84 + 0.16 * logoT;
            p.translate(0, -48);
            p.scale(ls, ls);
            p.drawPixmap(-44, -44, OSIcons::tosLogoPixmap(88, true));
            p.restore();
        }

        qreal titleT = easeOut(qBound(0.0, (t - 0.16) / 0.26, 1.0));
        if (titleT > 0.01) {
            p.save();
            p.setOpacity(alpha * titleT);
            QFont tf = font();
            tf.setPointSize(28);
            tf.setWeight(QFont::Bold);
            tf.setLetterSpacing(QFont::AbsoluteSpacing, 6.0);
            p.setFont(tf);

            qreal sx = -140.0 + 280.0 * qBound(0.0, (t - 0.28) / 0.45, 1.0);
            QLinearGradient g(sx - 60, 0, sx + 60, 0);
            g.setColorAt(0.0, QColor("#a1a1aa"));
            g.setColorAt(0.5, QColor("#ffffff"));
            g.setColorAt(1.0, QColor("#a1a1aa"));
            p.setPen(QPen(QBrush(g), 1.0));
            p.drawText(QRectF(-160, 14 + (1.0 - titleT) * 14.0, 320, 44), Qt::AlignCenter, "T OS");
            p.restore();
        }

        qreal barA = easeOut(qBound(0.0, (t - 0.26) / 0.14, 1.0));
        qreal prog = easeInOut(qBound(0.0, (t - 0.28) / 0.46, 1.0));
        if (barA > 0.01) {
            p.save();
            p.setOpacity(alpha * barA);
            const qreal bw = 180.0, by = 74.0;
            p.setPen(Qt::NoPen);
            p.setBrush(QColor("#27272a"));
            p.drawRoundedRect(QRectF(-bw / 2.0, by, bw, 3.0), 1.5, 1.5);
            p.setBrush(QColor("#f4f4f5"));
            p.drawRoundedRect(QRectF(-bw / 2.0, by, bw * prog, 3.0), 1.5, 1.5);

            QFont sf = font();
            sf.setPointSize(9);
            p.setFont(sf);
            p.setPen(QColor("#71717a"));
            const char* msg = (prog > 0.85) ? "Ready" : (prog > 0.40 ? "Loading..." : "Starting...");
            p.drawText(QRectF(-160, by + 12, 320, 22), Qt::AlignCenter, msg);
            p.restore();
        }

        p.restore();
    }

private:
    static constexpr qint64 kTotalMs = 2000;
    QTimer* m_tick = nullptr;
    QElapsedTimer m_timer;
    bool m_done = false;

    static qreal easeOut(qreal x) { return 1.0 - qPow(1.0 - x, 3); }
    static qreal easeInOut(qreal x) { return x < 0.5 ? 2.0 * x * x : 1.0 - qPow(-2.0 * x + 2.0, 2) / 2.0; }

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
        m_dateLbl = new QLabel(m_clockBox);
        m_dateLbl->setAlignment(Qt::AlignCenter);
        clkLay->addWidget(m_clockLbl);
        clkLay->addWidget(m_dateLbl);
        root->addWidget(m_clockBox);
        root->addStretch(1);

        m_card = new QFrame(this);
        m_card->setObjectName("LoginCard");
        m_card->setFixedWidth(340);
        auto* cl = new QVBoxLayout(m_card);
        cl->setContentsMargins(26, 26, 26, 22);
        cl->setSpacing(11);
        cl->setAlignment(Qt::AlignCenter);

        m_avatar = new QLabel(m_card);
        m_avatar->setFixedSize(76, 76);
        m_avatar->setAlignment(Qt::AlignCenter);

        m_nameLbl = new QLabel("T OS User", m_card);
        m_nameLbl->setTextFormat(Qt::PlainText);
        m_nameLbl->setAlignment(Qt::AlignCenter);

        m_roleLbl = new QLabel("Admin", m_card);
        m_roleLbl->setTextFormat(Qt::PlainText);
        m_roleLbl->setAlignment(Qt::AlignCenter);

        m_passEdit = new QLineEdit(m_card);
        m_passEdit->setEchoMode(QLineEdit::Password);
        m_passEdit->setPlaceholderText("Password");
        m_passEdit->setFixedHeight(38);
        connect(m_passEdit, &QLineEdit::returnPressed, this, &LoginOverlay::attemptLogin);
        connect(m_passEdit, &QLineEdit::textChanged, this, [this]() {
            if (m_errLbl && m_errLbl->isVisible() && m_lockUntilMs <= QDateTime::currentMSecsSinceEpoch()) {
                m_errLbl->hide();
            }
        });

        m_errLbl = new QLabel("", m_card);
        m_errLbl->setTextFormat(Qt::PlainText);
        m_errLbl->setAlignment(Qt::AlignCenter);
        m_errLbl->hide();

        m_welcomeLbl = new QLabel("Welcome", m_card);
        m_welcomeLbl->setTextFormat(Qt::PlainText);
        m_welcomeLbl->setAlignment(Qt::AlignCenter);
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
        m_usersLay = new QHBoxLayout(m_usersHost);
        m_usersLay->setContentsMargins(8, 6, 8, 6);
        m_usersLay->setSpacing(6);
        m_usersLay->setAlignment(Qt::AlignCenter);
        root->addWidget(m_usersHost, 0, Qt::AlignCenter);

        root->addStretch(2);

        auto* foot = new QHBoxLayout();
        m_brandLbl = new QLabel("T OS", this);
        foot->addWidget(m_brandLbl);
        foot->addStretch();

        m_btnRest = new QPushButton("Restart", this);
        m_btnShut = new QPushButton("Shut Down", this);
        for (auto* b : {m_btnRest, m_btnShut}) {
            b->setCursor(Qt::PointingHandCursor);
            b->setFocusPolicy(Qt::NoFocus);
            foot->addWidget(b);
        }
        connect(m_btnRest, &QPushButton::clicked, this, [this]() { if (onRestart) onRestart(); });
        connect(m_btnShut, &QPushButton::clicked, this, [this]() { if (onShutdown) onShutdown(); });
        root->addLayout(foot);

        m_clockTimer = new QTimer(this);
        connect(m_clockTimer, &QTimer::timeout, this, &LoginOverlay::updateClock);
    }

    void focusInput() {
        if (!isVisible()) return;
        raise();
        if (m_passEdit && m_passEdit->isVisible()) m_passEdit->setFocus(Qt::OtherFocusReason);
        else setFocus(Qt::OtherFocusReason);
    }

    void present(const AccountStore& store, const OSTheme& theme,
                 const QString& preselectUser = "", bool animateEntrance = true) {
        m_signingIn = false;
        m_failCount = 0;
        m_lockUntilMs = 0;
        m_store = store;
        m_theme = theme;
        m_selectedUser = preselectUser.isEmpty() ? m_store.activeAccount().username : preselectUser;
        if (m_store.indexOf(m_selectedUser) < 0) m_selectedUser = m_store.activeAccount().username;

        applyStyle();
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
        else if (QScreen* sc = QGuiApplication::primaryScreen()) setGeometry(sc->geometry());
        if (graphicsEffect()) setGraphicsEffect(nullptr);
        if (m_card->graphicsEffect()) m_card->setGraphicsEffect(nullptr);
        show();
        raise();
        if (!parentWidget()) activateWindow();

        int ms = (animateEntrance && parentWidget()) ? m_theme.animMs(200) : 0;
        if (ms > 0) {
            auto* eff = new QGraphicsOpacityEffect(this);
            eff->setOpacity(0.0);
            setGraphicsEffect(eff);
            auto* fade = new QPropertyAnimation(eff, "opacity", this);
            fade->setDuration(ms);
            fade->setStartValue(0.0);
            fade->setEndValue(1.0);
            fade->setEasingCurve(QEasingCurve::OutCubic);
            connect(fade, &QPropertyAnimation::finished, this, [this]() {
                if (graphicsEffect()) setGraphicsEffect(nullptr);
                focusInput();
            });
            fade->start(QAbstractAnimation::DeleteWhenStopped);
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
            p.fillRect(rect(), m_theme.darkMode ? QColor(8, 10, 16, 138) : QColor(244, 245, 248, 155));
        } else {
            QLinearGradient g(0, 0, width(), height());
            if (m_theme.darkMode) {
                g.setColorAt(0.0, QColor("#11131c"));
                g.setColorAt(1.0, QColor("#09090b"));
            } else {
                g.setColorAt(0.0, QColor("#f4f4f6"));
                g.setColorAt(1.0, QColor("#e4e4ec"));
            }
            p.fillRect(rect(), g);
        }
    }

    void hideEvent(QHideEvent* e) override {
        if (m_clockTimer) m_clockTimer->stop();
        if (m_passEdit) m_passEdit->clear();
        QWidget::hideEvent(e);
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
    int m_failCount = 0;
    qint64 m_lockUntilMs = 0;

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
    QLabel* m_brandLbl = nullptr;
    QPushButton* m_btnRest = nullptr;
    QPushButton* m_btnShut = nullptr;
    QTimer* m_clockTimer = nullptr;
    QPointer<QPropertyAnimation> m_shakeAnim;
    QPoint m_shakeOrigPos;

    void applyStyle() {
        bool dark = m_theme.darkMode;
        QString fg = m_theme.textPrimary();
        QString sub = m_theme.textSecondary();
        QString cardBg = dark ? "rgba(18, 20, 26, 224)" : "rgba(255, 255, 255, 238)";
        QString dockBg = dark ? "rgba(16, 18, 24, 195)" : "rgba(255, 255, 255, 220)";
        QString bd = m_theme.borderHex();

        m_clockLbl->setStyleSheet(QString("color: %1; font-size: 54px; font-weight: 700; letter-spacing: -1px; background: transparent;").arg(fg));
        m_dateLbl->setStyleSheet(QString("color: %1; font-size: 15px; font-weight: 500; background: transparent;").arg(sub));

        m_card->setStyleSheet(QString("QFrame#LoginCard { background: %1; border: 1px solid %2; border-radius: 16px; }").arg(cardBg, bd));
        m_usersHost->setStyleSheet(QString("QFrame#LoginUserDock { background: %1; border: 1px solid %2; border-radius: 12px; }").arg(dockBg, bd));

        m_nameLbl->setStyleSheet(QString("color: %1; font-size: 19px; font-weight: 700; background: transparent; border: none;").arg(fg));
        m_roleLbl->setStyleSheet(QString("color: %1; font-size: 11px; font-weight: 600; background: transparent; border: none;").arg(sub));
        m_errLbl->setStyleSheet(QString("color: %1; font-size: 11px; font-weight: 600; background: transparent; border: none;")
            .arg(dark ? "#f87171" : "#dc2626"));
        m_welcomeLbl->setStyleSheet(QString("color: %1; font-size: 13px; font-weight: 600; background: transparent; border: none;").arg(fg));

        m_passEdit->setStyleSheet(QString(
            "QLineEdit { background: %1; color: %2; border: 1px solid %3; border-radius: 8px; padding: 0 12px; font-size: 13px; }"
            "QLineEdit:focus { border: 1.5px solid %4; }")
            .arg(dark ? "rgba(10,11,16,220)" : "#f4f4f6", fg, bd, m_theme.effectiveAccent()));

        m_signInBtn->setStyleSheet(QString(
            "QPushButton { background: %1; color: %2; border: none; border-radius: 8px; font-size: 13px; font-weight: 700; }"
            "QPushButton:hover { background: %3; }")
            .arg(m_theme.effectiveAccent(), m_theme.accentButtonText(), m_theme.accentHoverHex()));

        m_loginBar->setStyleSheet(QString(
            "QProgressBar { background: %1; border: none; border-radius: 2px; }"
            "QProgressBar::chunk { background: %2; border-radius: 2px; }")
            .arg(dark ? "rgba(255,255,255,28)" : "rgba(24,24,27,20)", m_theme.effectiveAccent()));

        m_brandLbl->setStyleSheet(QString("color: %1; font-size: 12px; font-weight: 600; background: transparent;").arg(sub));
        m_btnRest->setStyleSheet(OSStyle::btn(m_theme, false, 6, 14, 12));
        m_btnShut->setStyleSheet(
            "QPushButton { background: #dc2626; color: #ffffff; border: none; border-radius: 7px; padding: 6px 14px; font-size: 12px; font-weight: 600; }"
            "QPushButton:hover { background: #b91c1c; }");
    }

    void updateClock() {
        QDateTime dt = m_theme.currentOSDateTime();
        m_clockLbl->setText(dt.toString(m_theme.use24HourClock ? "HH:mm" : "hh:mm AP"));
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
        QString actBg = QString("rgba(%1,%2,%3,42)").arg(accCol.red()).arg(accCol.green()).arg(accCol.blue());

        for (const OSAccount& acc : m_store.accounts) {
            bool active = (acc.username.compare(m_selectedUser, Qt::CaseInsensitive) == 0);
            auto* tile = new ClickableAccountTile(m_usersHost);
            tile->setObjectName("LoginAccTile");
            tile->setStyleSheet(QString(
                "QFrame#LoginAccTile { background: %1; border: 1.5px solid %2; border-radius: 10px; }"
                "QFrame#LoginAccTile:hover { background: %3; border-color: %4; }")
                .arg(active ? actBg : "transparent",
                     active ? m_theme.effectiveAccent() : "transparent",
                     m_theme.hoverOverlay(), m_theme.borderHex()));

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

            auto* tc = new QVBoxLayout();
            tc->setContentsMargins(0, 0, 0, 0);
            tc->setSpacing(0);
            auto* nl = new QLabel(sanitizeSingleLine(acc.displayName, 24), tile);
            nl->setTextFormat(Qt::PlainText);
            nl->setAttribute(Qt::WA_TransparentForMouseEvents);
            nl->setStyleSheet(QString("color: %1; font-size: 12px; font-weight: %2; background: transparent; border: none;")
                .arg(active ? m_theme.textPrimary() : m_theme.textSecondary(), active ? "700" : "500"));
            auto* rl = new QLabel(sanitizeSingleLine(acc.role, 16), tile);
            rl->setTextFormat(Qt::PlainText);
            rl->setAttribute(Qt::WA_TransparentForMouseEvents);
            rl->setStyleSheet(QString("color: %1; font-size: 9px; font-weight: 600; background: transparent; border: none;")
                .arg(m_theme.textSecondary()));
            tc->addWidget(nl);
            tc->addWidget(rl);

            tl->addWidget(av);
            tl->addLayout(tc);

            tile->onClicked = [this, u = acc.username]() {
                if (m_signingIn) return;
                selectUser(u);
                rebuildUserPills();
            };
            m_usersLay->addWidget(tile);
        }
    }

    void selectUser(const QString& username) {
        m_selectedUser = username;
        m_failCount = 0;
        m_lockUntilMs = 0;
        int idx = m_store.indexOf(username);
        OSAccount acc = (idx >= 0) ? m_store.accounts[idx] : m_store.activeAccount();

        QColor avCol(acc.avatarColor.isEmpty() ? "#10b981" : acc.avatarColor);
        m_avatar->setStyleSheet("background: transparent; border: none;");
        m_avatar->setPixmap(OSIcons::accountAvatarPixmap(acc.avatarPath, 76, avCol));
        m_nameLbl->setText(sanitizeSingleLine(acc.displayName, 32));
        m_roleLbl->setText(QString("@%1 | %2").arg(sanitizeSingleLine(acc.username, 24), sanitizeSingleLine(acc.role, 16)));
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
        anim->setDuration(220);
        anim->setKeyValueAt(0.0, orig);
        anim->setKeyValueAt(0.2, orig + QPoint(-10, 0));
        anim->setKeyValueAt(0.4, orig + QPoint(10, 0));
        anim->setKeyValueAt(0.6, orig + QPoint(-6, 0));
        anim->setKeyValueAt(0.8, orig + QPoint(6, 0));
        anim->setKeyValueAt(1.0, orig);
        connect(anim, &QPropertyAnimation::finished, this, [this]() {
            m_shakeAnim = nullptr;
            if (m_passEdit && m_passEdit->isVisible()) m_passEdit->setFocus(Qt::OtherFocusReason);
        });
        m_shakeAnim = anim;
        anim->start(QAbstractAnimation::DeleteWhenStopped);
    }

    void attemptLogin() {
        if (m_signingIn) return;
        qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (now < m_lockUntilMs) {
            int secs = qMax(1, int((m_lockUntilMs - now + 999) / 1000));
            m_errLbl->setText(QString("Too many attempts. Wait %1s.").arg(secs));
            m_errLbl->show();
            return;
        }

        int idx = m_store.indexOf(m_selectedUser);
        OSAccount acc = (idx >= 0) ? m_store.accounts[idx] : m_store.activeAccount();
        if (!AccountStore::verifyPassword(acc, m_passEdit->text())) {
            if (++m_failCount >= 5) {
                m_lockUntilMs = now + 3000;
                m_errLbl->setText("Too many attempts. Wait 3s.");
            } else {
                m_errLbl->setText("Incorrect password.");
            }
            m_errLbl->show();
            m_passEdit->setFocus(Qt::OtherFocusReason);
            m_passEdit->selectAll();
            shakeCard();
            return;
        }

        m_failCount = 0;
        m_signingIn = true;
        m_clockTimer->stop();
        m_errLbl->hide();
        m_passEdit->clear();
        m_passEdit->hide();
        m_signInBtn->hide();
        m_usersHost->hide();

        m_welcomeLbl->setText("Welcome, " + sanitizeSingleLine(acc.displayName, 32));
        m_welcomeLbl->show();
        m_loginBar->setValue(0);
        m_loginBar->show();

        QString user = acc.username;
        int progMs = m_theme.animMs(380);
        if (progMs <= 0) {
            m_signingIn = false;
            hide();
            if (onSignedIn) onSignedIn(user);
            return;
        }

        auto* bar = new QPropertyAnimation(m_loginBar, "value", this);
        bar->setDuration(progMs);
        bar->setStartValue(0);
        bar->setEndValue(100);
        bar->setEasingCurve(QEasingCurve::InOutCubic);

        connect(bar, &QPropertyAnimation::finished, this, [this, user]() {
            int outMs = m_theme.animMs(220);
            auto* grp = new QParallelAnimationGroup(this);

            QPoint p0 = m_card->pos();
            auto* lift = new QPropertyAnimation(m_card, "pos", grp);
            lift->setDuration(outMs);
            lift->setStartValue(p0);
            lift->setEndValue(p0 + QPoint(0, -28));
            lift->setEasingCurve(QEasingCurve::InCubic);
            grp->addAnimation(lift);

            auto* eff = new QGraphicsOpacityEffect(this);
            eff->setOpacity(1.0);
            setGraphicsEffect(eff);
            auto* fade = new QPropertyAnimation(eff, "opacity", grp);
            fade->setDuration(outMs);
            fade->setStartValue(1.0);
            fade->setEndValue(0.0);
            fade->setEasingCurve(QEasingCurve::OutCubic);
            grp->addAnimation(fade);

            connect(grp, &QParallelAnimationGroup::finished, this, [this, user]() {
                setGraphicsEffect(nullptr);
                m_signingIn = false;
                hide();
                if (onSignedIn) onSignedIn(user);
            });
            grp->start(QAbstractAnimation::DeleteWhenStopped);
        });
        bar->start(QAbstractAnimation::DeleteWhenStopped);
    }
};
