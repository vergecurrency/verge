// Copyright (c) 2026 The Verge Core developers
// Copyright (c) 2026 Justin Valo (https://github.com/justinvforvendetta)
// Distributed under the MIT software license, see the accompanying file COPYING.

#include <qt/stealthpqreceiver.h>

#include <interfaces/wallet.h>
#include <qt/optionsmodel.h>
#include <qt/vergeunits.h>
#include <qt/walletmodel.h>
#include <wallet/stealthpq.h>

#include <primitives/transaction.h>
#include <QAbstractItemView>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>

namespace stealthpq {

void ShowReceiver(QWidget* parent, WalletModel& model)
{
    if (!model.wallet().getBalances().pq_enabled) return;
    QDialog dialog(parent);
    QObject::connect(&model, &WalletModel::balanceChanged, &dialog, [&](const interfaces::WalletBalances& balances) {
        if (!balances.pq_enabled) dialog.reject();
    });
    dialog.setWindowTitle(QObject::tr("StealthPQ receiving codes"));
    auto* layout = new QVBoxLayout(&dialog);
    auto* instructions = new QLabel(QObject::tr("Registration costs a one-time network fee. After confirmation, share only the code. "
        "Back up this wallet after each registration. A seed phrase alone cannot restore these payments."), &dialog);
    instructions->setWordWrap(true);
    layout->addWidget(instructions);
    auto* scan_warning = new QLabel(&dialog);
    scan_warning->setObjectName("StealthPQScanWarning");
    scan_warning->setWordWrap(true);
    layout->addWidget(scan_warning);
    auto* profiles = new QComboBox(&dialog);
    layout->addWidget(profiles);
    auto* code = new QPlainTextEdit(&dialog);
    code->setObjectName(QStringLiteral("StealthPQReceivingCode"));
    code->setReadOnly(true);
    layout->addWidget(code);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    auto* create = buttons->addButton(QObject::tr("Register new code"), QDialogButtonBox::ActionRole);
    create->setObjectName(QStringLiteral("StealthPQRegister"));
    auto* copy = buttons->addButton(QObject::tr("Copy receiving code"), QDialogButtonBox::ActionRole);
    copy->setObjectName(QStringLiteral("StealthPQCopy"));
    layout->addWidget(buttons);

    const auto display = [&] {
        const auto text = profiles->currentData(Qt::UserRole + 1).toString();
        const bool locked = profiles->currentData(Qt::UserRole + 2).toBool();
        if (code->toPlainText() != text) code->setPlainText(text);
        copy->setText(locked ? QObject::tr("Unlock to view code") : QObject::tr("Copy receiving code"));
        copy->setEnabled(locked || !text.isEmpty());
        code->setPlaceholderText(locked ? QObject::tr("Unlock the wallet to view this receiving code.") :
            profiles->count() ? QObject::tr("A confirmed registration is required.") :
            QObject::tr("This wallet has no registered codes."));
    };
    const auto refresh = [&](const QString& selected) {
        const auto scan = model.wallet().getStealthPQScanStatus();
        const bool needs_unlock = scan == stealthpq::ScanStatus::UNLOCK_REQUIRED;
        scan_warning->setText(needs_unlock ? QObject::tr("Unlock the wallet to scan for incoming StealthPQ payments.") :
            QObject::tr("StealthPQ scan incomplete. Some payments may be missing. Check wallet storage and block availability, then unlock again or rescan."));
        scan_warning->setVisible(needs_unlock || scan == stealthpq::ScanStatus::INCOMPLETE);
        const QSignalBlocker blocker(profiles);
        profiles->clear();
        for (const auto& entry : model.wallet().listStealthPQCodes()) {
            const QString id = QString::fromStdString(entry.txid.GetHex());
            QString status = QObject::tr("Ready");
            if (entry.abandoned) status = QObject::tr("Abandoned");
            else if (entry.confirmations < 0) status = QObject::tr("Conflicted");
            else if (entry.confirmations == 0) status = entry.broadcast ? QObject::tr("Waiting for confirmation") : QObject::tr("Waiting to broadcast");
            else if (entry.locked) status = QObject::tr("Unlock wallet to view");
            profiles->addItem(status + " - " + id.left(16), id);
            profiles->setItemData(profiles->count() - 1, QString::fromStdString(entry.code), Qt::UserRole + 1);
            profiles->setItemData(profiles->count() - 1, entry.locked && entry.confirmations > 0, Qt::UserRole + 2);
        }
        const int index = profiles->findData(selected);
        if (index >= 0) profiles->setCurrentIndex(index);
        display();
    };
    QObject::connect(profiles, &QComboBox::currentTextChanged, &dialog, display);
    QObject::connect(copy, &QPushButton::clicked, &dialog, [&] {
        const auto selected = profiles->currentData().toString();
        if (profiles->currentData(Qt::UserRole + 2).toBool()) {
            auto unlock = model.requestUnlock();
            if (unlock.isValid()) refresh(selected);
            return;
        }
        refresh(selected);
        if (!code->toPlainText().isEmpty()) QApplication::clipboard()->setText(code->toPlainText());
    });
    QObject::connect(create, &QPushButton::clicked, &dialog, [&] {
        auto unlock = model.requestUnlock();
        if (!unlock.isValid()) return;
        CAmount fee = 0;
        std::string error;
        auto pending = model.wallet().prepareStealthPQProfile(fee, error);
        if (!pending) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), QString::fromStdString(error));
            return;
        }
        const auto question = QObject::tr("Pay %1 to publish an encrypted StealthPQ profile? "
            "The registration transaction and its funding inputs will be public.")
            .arg(VERGEUnits::formatWithUnit(model.getOptionsModel()->getDisplayUnit(), fee));
        if (QMessageBox::question(&dialog, dialog.windowTitle(), question, QMessageBox::Yes | QMessageBox::Cancel,
                                 QMessageBox::Cancel) != QMessageBox::Yes) return;
        const auto id = QString::fromStdString(pending->get().GetHash().GetHex());
        if (!pending->commit({}, {}, {}, error)) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), QString::fromStdString(error));
            return;
        }
        refresh(id);
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, &dialog, [&] {
        if (!profiles->view()->isVisible()) refresh(profiles->currentData().toString());
    });
    refresh({});
    timer.start(3000);
    dialog.resize(560, 260);
    dialog.exec();
}

} // namespace stealthpq
