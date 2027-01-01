// Copyright (c) 2026 Verge
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef VERGE_QT_TEST_UIDISPLAYTESTS_H
#define VERGE_QT_TEST_UIDISPLAYTESTS_H

#include <QObject>

class UIDisplayTests : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void saveFileDefaultDirectory();
    void mnemonicHistoryFilter();
    void confirmationBadges();
    void badgeRendering();
    void numericBondSorting();
    void pqOverviewBalances();
    void spendableBalanceUpdates();
    void coinControlInputs_data();
    void coinControlInputs();
    void pqReceiveFlow();
    void stealthPQCodeRequiresBackup();
    void stealthPQSendFlow();
    void pqMigrationAddresses();
    void pqChatkeyEntry();
    void pqChatkeyCreation_data();
    void pqChatkeyCreation();
    void chatkeyQRTransport();
    void walletShellLayout();
    void trafficGraphColors();
    void themeSelection();
    void popupFrames();
    void unbondStakingPolicy_data();
    void unbondStakingPolicy();
};

#endif // VERGE_QT_TEST_UIDISPLAYTESTS_H
