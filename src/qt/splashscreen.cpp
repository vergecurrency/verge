// Copyright (c) 2009-2017 The Bitcoin Core developers
// Copyright (c) 2018-2025 The Verge Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#if defined(HAVE_CONFIG_H)
#include <config/verge-config.h>
#endif

#include <qt/splashscreen.h>
#include <qt/wallettheme.h>

#include <qt/networkstyle.h>

#include <clientversion.h>
#include <init.h>
#include <interfaces/handler.h>
#include <interfaces/node.h>
#include <interfaces/wallet.h>
#include <util/system.h>
#include <ui_interface.h>
#include <version.h>

#include <QApplication>
#include <QCloseEvent>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLinearGradient>
#include <QPainter>
#include <QScreen>

#include <algorithm>
#include <cmath>

namespace {
constexpr int SPLASH_WIDTH = 600;
constexpr int SPLASH_HEIGHT = 380;
} // namespace

SplashScreen::SplashScreen(interfaces::Node& node, Qt::WindowFlags f, const NetworkStyle *networkStyle) :
    QWidget(0, f),
    curColor(WalletTheme::color(WalletTheme::Color::Text)),
    curAlignment(Qt::AlignCenter | Qt::AlignHCenter),
    m_backgroundPhase(0),
    m_progressPercent(-1),
    m_isFinishing(false),
    m_coreSignalsConnected(false),
    m_node(node)
{
    setObjectName("SplashScreen");
    setAttribute(Qt::WA_DeleteOnClose);
#ifndef Q_OS_MAC
    setWindowFlags(windowFlags() | Qt::FramelessWindowHint);
#endif

    const QSize logicalSize(SPLASH_WIDTH, SPLASH_HEIGHT);
    const qreal ratio = qApp->devicePixelRatio();
    pixmap = QPixmap(logicalSize * ratio);
    pixmap.setDevicePixelRatio(ratio);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    const QPixmap mark = networkStyle->getAppIcon().pixmap(64, 64);
    painter.drawPixmap(32, 92, mark);
    painter.setFont(WalletTheme::headingFont(34));
    painter.setPen(WalletTheme::color(WalletTheme::Color::Text));
    painter.drawText(QRect(114, 87, 410, 58), Qt::AlignLeft | Qt::AlignVCenter, WalletTheme::name());
    painter.setFont(WalletTheme::headingFont(12));
    painter.setPen(WalletTheme::color(WalletTheme::Color::Secondary));
    painter.drawText(QRect(116, 145, 410, 28), Qt::AlignLeft | Qt::AlignVCenter,
        tr("%1 / Core Wallet").arg(QString::fromStdString(FormatFullVersion())));
    painter.setFont(QApplication::font());
    painter.setPen(WalletTheme::color(WalletTheme::Color::Muted));
    painter.drawText(QRect(32, 24, SPLASH_WIDTH - 64, 24), Qt::AlignRight | Qt::AlignVCenter, networkStyle->getTitleAddText());
    painter.setFont(WalletTheme::fixedFont(8));
    painter.drawText(QRect(32, SPLASH_HEIGHT - 34, SPLASH_WIDTH - 64, 18),
        Qt::AlignLeft | Qt::AlignVCenter, QString::fromStdString(FormatFullVersion()));
    painter.end();

    setWindowTitle(WalletTheme::name() + " " + QString::fromStdString(FormatFullVersion()) + " " + networkStyle->getTitleAddText());
    curMessage = tr("Starting wallet...");
    resize(logicalSize);
    setFixedSize(logicalSize);
    if (QScreen* screen = QGuiApplication::primaryScreen()) {
        move(screen->availableGeometry().center() - rect().center());
    }
    subscribeToCoreSignals();
    installEventFilter(this);
    m_backgroundAnimationTimer.setInterval(45);
    connect(&m_backgroundAnimationTimer, &QTimer::timeout, this, [this]() {
        if (!m_isFinishing && isVisible()) {
            m_backgroundPhase = (m_backgroundPhase + 4) % (SPLASH_WIDTH + 120);
            update();
        }
    });
    m_backgroundAnimationTimer.start();
}

SplashScreen::~SplashScreen()
{
    beginFinish();
}

void SplashScreen::drawAnimatedBackground(QPainter& painter) const
{
    painter.fillRect(rect(), WalletTheme::color(WalletTheme::Color::Window));
    painter.fillRect(QRect(0, 0, width() * 2 / 3, 3), WalletTheme::color(WalletTheme::Color::Primary));
    painter.fillRect(QRect(width() * 2 / 3, 0, width() / 3 + 1, 3), WalletTheme::color(WalletTheme::Color::Secondary));
    painter.setPen(WalletTheme::color(WalletTheme::Color::Border));
    painter.drawRect(rect().adjusted(0, 0, -1, -1));
    painter.drawLine(32, 208, width() - 32, 208);
}

bool SplashScreen::eventFilter(QObject * obj, QEvent * ev) {
    Q_UNUSED(obj);
    if (ev->type() == QEvent::KeyPress) {
        QKeyEvent *keyEvent = static_cast<QKeyEvent *>(ev);
        if (keyEvent->key() == Qt::Key_Q) {
            m_node.startShutdown();
        }
    }
    return QObject::eventFilter(obj, ev);
}

void SplashScreen::beginFinish()
{
    if (m_isFinishing) {
        return;
    }

    m_isFinishing = true;
    m_backgroundAnimationTimer.stop();
    removeEventFilter(this);
    unsubscribeFromCoreSignals();
}

void SplashScreen::slotFinish(QWidget *mainWin)
{
    Q_UNUSED(mainWin);

    beginFinish();

    /* If the window is minimized, hide() will be ignored. */
    /* Make sure we de-minimize the splashscreen window before hiding */
    if (isMinimized())
        showNormal();
    hide();
    deleteLater();
}

static void InitMessage(SplashScreen *splash, const std::string &message)
{
    QMetaObject::invokeMethod(splash, "showMessage",
        Qt::QueuedConnection,
        Q_ARG(QString, QString::fromStdString(message)),
        Q_ARG(int, Qt::AlignCenter|Qt::AlignHCenter),
        Q_ARG(QColor, QColor(255,255,255)));
}

static void ShowProgress(SplashScreen *splash, const std::string &title, int nProgress, bool resume_possible)
{
    const std::string message = title + std::string("\n") +
            (resume_possible ? _("(press q to shutdown and continue later)") : _("press q to shutdown"));
    QMetaObject::invokeMethod(splash, "showProgressMessage",
        Qt::QueuedConnection,
        Q_ARG(QString, QString::fromStdString(message)),
        Q_ARG(int, nProgress),
        Q_ARG(int, Qt::AlignCenter|Qt::AlignHCenter),
        Q_ARG(QColor, QColor(255,255,255)));
}
#ifdef ENABLE_WALLET
void SplashScreen::ConnectWallet(std::unique_ptr<interfaces::Wallet> wallet)
{
    m_connected_wallet_handlers.emplace_back(wallet->handleShowProgress(std::bind(ShowProgress, this, std::placeholders::_1, std::placeholders::_2, false)));
    m_connected_wallets.emplace_back(std::move(wallet));
}
#endif

void SplashScreen::subscribeToCoreSignals()
{
    if (m_coreSignalsConnected) {
        return;
    }

    // Connect signals to client
    m_handler_init_message = m_node.handleInitMessage(std::bind(InitMessage, this, std::placeholders::_1));
    m_handler_show_progress = m_node.handleShowProgress(std::bind(ShowProgress, this, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3));
#ifdef ENABLE_WALLET
    m_handler_load_wallet = m_node.handleLoadWallet([this](std::unique_ptr<interfaces::Wallet> wallet) {
        QTimer::singleShot(0, this, [this, wallet = std::move(wallet)]() mutable {
            if (m_isFinishing) {
                return;
            }
            ConnectWallet(std::move(wallet));
        });
    });
#endif
    m_coreSignalsConnected = true;
}

void SplashScreen::unsubscribeFromCoreSignals()
{
    if (!m_coreSignalsConnected) {
        return;
    }

    // Disconnect signals from client
    if (m_handler_init_message) {
        m_handler_init_message->disconnect();
        m_handler_init_message.reset();
    }
    if (m_handler_show_progress) {
        m_handler_show_progress->disconnect();
        m_handler_show_progress.reset();
    }
    if (m_handler_load_wallet) {
        m_handler_load_wallet->disconnect();
        m_handler_load_wallet.reset();
    }
    for (const auto& handler : m_connected_wallet_handlers) {
        handler->disconnect();
    }
    m_connected_wallet_handlers.clear();
    m_connected_wallets.clear();
    m_coreSignalsConnected = false;
}

void SplashScreen::showMessage(const QString &message, int alignment, const QColor &color)
{
    if (m_isFinishing) {
        return;
    }

    curMessage = message;
    curAlignment = alignment;
    curColor = color == QColor(Qt::white) ? WalletTheme::color(WalletTheme::Color::Text) : color;
    m_progressPercent = -1;
    update();
}

void SplashScreen::showProgressMessage(const QString& message, int progress, int alignment, const QColor& color)
{
    if (m_isFinishing) {
        return;
    }

    curMessage = message;
    curAlignment = alignment;
    curColor = color == QColor(Qt::white) ? WalletTheme::color(WalletTheme::Color::Text) : color;
    m_progressPercent = std::max(0, std::min(100, progress));
    update();
}

void SplashScreen::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    drawAnimatedBackground(painter);
    painter.drawPixmap(0, 0, pixmap);
    painter.setFont(QApplication::font());
    painter.setPen(curColor);
    const QRect status(32, 226, width() - 64, 66);
    painter.drawText(status, (curAlignment | Qt::TextWordWrap) & ~Qt::AlignVCenter, curMessage);
    const QRect track(32, height() - 64, width() - 64, 4);
    painter.fillRect(track, WalletTheme::color(WalletTheme::Color::Border));
    if (m_progressPercent >= 0) {
        painter.fillRect(QRect(track.topLeft(), QSize(track.width() * m_progressPercent / 100, track.height())), WalletTheme::color(WalletTheme::Color::Primary));
        painter.setFont(WalletTheme::fixedFont(8));
        painter.setPen(WalletTheme::color(WalletTheme::Color::Muted));
        painter.drawText(QRect(width() - 80, height() - 34, 48, 18), Qt::AlignRight | Qt::AlignVCenter,
            QString::number(m_progressPercent) + "%");
    } else {
        painter.save();
        painter.setClipRect(track);
        painter.fillRect(QRect(track.left() + m_backgroundPhase - 120, track.top(), 120, track.height()), WalletTheme::color(WalletTheme::Color::Primary));
        painter.restore();
    }
}

void SplashScreen::closeEvent(QCloseEvent *event)
{
    m_node.startShutdown(); // allows an "emergency" shutdown during startup
    event->ignore();
}
