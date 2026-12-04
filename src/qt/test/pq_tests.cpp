// Copyright (c) 2026 The Verge Core developers
// Distributed under the MIT software license, see the accompanying file COPYING.

#include <qt/test/uidisplaytests.h>
#include <qt/wallettheme.h>
#include <chainparams.h>
#include <pos/pqcrypto.h>
#include <smsg/pqcrypto.h>
#include <util/system.h>

#include <QApplication>
#include <QDir>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

int main(int argc, char* argv[])
{
    if (!pos::experimental::MLDSA44Available() || !smsg::PQMessagingAvailable()) return 1;
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    QTemporaryDir temporary;
    if (!temporary.isValid()) return 1;
    app.setOrganizationName("VergeIsolatedTests");
    app.setApplicationName("PQWalletTests");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
    Q_INIT_RESOURCE(verge);
    WalletTheme::apply(app);
    SetupEnvironment();
    SetupNetworking();
    const QString data = temporary.path() + "/data";
    if (!QDir().mkpath(data)) return 1;
    gArgs.ForceSetArg("-datadir", data.toStdString());
    ClearDatadirCache();
    SelectParams(CBaseChainParams::REGTEST);
    UIDisplayTests tests;
    return QTest::qExec(&tests, argc, argv);
}
