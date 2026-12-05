// Copyright (c) 2009-2017 The Bitcoin Core developers
// Copyright (c) 2018-2018 The SHӀELD Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef VERGE_QT_GUICONSTANTS_H
#define VERGE_QT_GUICONSTANTS_H

#include <qt/wallettheme.h>

/* Milliseconds between model updates */
static const int MODEL_UPDATE_DELAY = 250;

/* AskPassphraseDialog -- Maximum passphrase length */
static const int MAX_PASSPHRASE_SIZE = 1024;

/* VERGEGUI -- Size of icons in status bar */
static const int STATUSBAR_ICONSIZE = 18;

/* Main navigation toolbar icon size */
static const int TOOLBAR_ICONSIZE = 20;

/* General dialog and form button icon size */
static const int FORM_BUTTON_ICONSIZE = 20;

/* Transaction/message list decoration sizes */
static const int OVERVIEW_DECORATION_SIZE = 24;
static const int MESSAGE_DECORATION_SIZE = 32;

static const bool DEFAULT_SPLASHSCREEN = true;

/* Transaction list -- unconfirmed transaction */
#define COLOR_UNCONFIRMED WalletTheme::color(WalletTheme::Color::Warning)
/* Transaction list -- negative amount */
#define COLOR_NEGATIVE WalletTheme::color(WalletTheme::Color::Negative)
/* Transaction list -- bare address (without label) */
#define COLOR_BAREADDRESS WalletTheme::color(WalletTheme::Color::Muted)
/* Transaction list -- TX status decoration - open until date */
#define COLOR_TX_STATUS_OPENUNTILDATE WalletTheme::color(WalletTheme::Color::Primary)
/* Transaction list -- TX status decoration - offline */
#define COLOR_TX_STATUS_OFFLINE WalletTheme::color(WalletTheme::Color::Muted)
/* Transaction list -- TX status decoration - danger, tx needs attention */
#define COLOR_TX_STATUS_DANGER WalletTheme::color(WalletTheme::Color::Negative)
/* Transaction list -- TX status decoration - default color */
#define COLOR_BLACK QColor(0, 0, 0)

/* Tooltips longer than this (in characters) are converted into rich text,
   so that they can be word-wrapped.
 */
static const int TOOLTIP_WRAP_THRESHOLD = 80;

/* Maximum allowed URI length */
static const int MAX_URI_LENGTH = 255;

/* QRCodeDialog -- size of exported QR Code image */
#define QR_IMAGE_SIZE 300

/* Number of segments in the sync spinner animation */
#define SPINNER_FRAMES 36

#define QAPP_ORG_NAME "VERGE"
#define QAPP_ORG_DOMAIN "vergecurrency.com"
#define QAPP_APP_NAME_DEFAULT "verge-qt"
#define QAPP_APP_NAME_TESTNET "verge-qt-testnet"

#define UNS_API_KEY "Bearer ri7h_ailrqgaxtfqaqsenkknxnv8zjwmokc6majxsdsxc4eg"
#define UNS_API "https://api.unstoppabledomains.com/resolve/domains/"
#define UNS_XVG_RECORD "crypto.XVG.address"

#endif // VERGE_QT_GUICONSTANTS_H
