// Copyright (c) 2026 The Verge Core developers
// Distributed under the MIT software license, see the accompanying file COPYING.

#include <qt/test/uidisplaytests.h>
#include <chainparams.h>
#include <pos/pqcrypto.h>
#include <smsg/pqcrypto.h>
#include <util/system.h>

#include <QApplication>
#include <QDir>
#include <QFontDatabase>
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
    const int font = QFontDatabase::addApplicationFont(":/fonts/montserrat");
    if (font < 0 || QFontDatabase::applicationFontFamilies(font).isEmpty()) return 1;
    app.setFont(QFont(QFontDatabase::applicationFontFamilies(font).front(), 11));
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
