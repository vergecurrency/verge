// Copyright (c) 2026 The Verge Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/sendmessagesentry.h>
#include <qt/forms/ui_sendmessagesentry.h>

#include <qt/addressbookpage.h>
#include <qt/addresstablemodel.h>
#include <qt/messagemodel.h>
#include <qt/walletmodel.h>
#include <qt/wallettheme.h>
#include <base58.h>
#include <smsg/smessage.h>

#include <QApplication>
#include <QClipboard>
#include <QLabel>
#include <QPlainTextEdit>

namespace {
static constexpr int MAX_SHARED_CHATKEY_LEN = smsg::PQ_CHATKEY_MAX_SIZE + 128;
} // namespace

SendMessagesEntry::SendMessagesEntry(QWidget* parent) :
    QFrame(parent),
    ui(new Ui::SendMessagesEntry),
    model(nullptr),
    messageCountLabel(nullptr),
    paidMessageEnabled(true)
{
    ui->setupUi(this);
    ui->gridLayout->setContentsMargins(16, 16, 16, 16);
    ui->sendToLayout->setSpacing(6);
    ui->addressBookButton->setIcon(WalletTheme::icon("messages-square"));
    ui->pasteButton->setIcon(WalletTheme::icon("clipboard-paste"));
    ui->deleteButton->setIcon(WalletTheme::icon("x"));

#ifdef Q_OS_MAC
    ui->addressBookButton->setIcon(QIcon());
    ui->pasteButton->setIcon(QIcon());
    ui->deleteButton->setIcon(QIcon());
#endif

    connect(ui->deleteButton, SIGNAL(clicked()), this, SLOT(deleteClicked()));
    ui->sendTo->setMaxLength(MAX_SHARED_CHATKEY_LEN);
    ui->sendTo->setPlaceholderText(tr("QXchat1 recipient chatkey"));
    ui->sendTo->setToolTip(tr("Recipient's complete post-quantum chatkey"));
    ui->messageText->setPlaceholderText(tr("Type an encrypted message"));
    ui->addressBookButton->setFixedSize(38, 38);
    ui->pasteButton->setFixedSize(38, 38);
    ui->deleteButton->setFixedSize(38, 38);

    messageCountLabel = new QLabel(this);
    messageCountLabel->setProperty("muted", true);
    ui->gridLayout->addWidget(messageCountLabel, 7, 2, 1, 1, Qt::AlignRight);

    connect(ui->messageText, SIGNAL(textChanged()), this, SLOT(updateMessageCountdown()));
    updateMessageCountdown();
    WalletTheme::polish(this);
}

SendMessagesEntry::~SendMessagesEntry()
{
    delete ui;
}

void SendMessagesEntry::setModel(MessageModel* modelIn)
{
    model = modelIn;
    clear();
}

void SendMessagesEntry::clear()
{
    ui->sendTo->clear();
    ui->addAsLabel->clear();
    recipientError.clear();
    ui->messageText->clear();
    ui->messageText->setErrorText(tr("The message cannot be empty."));
    updateMessageCountdown();
}

bool SendMessagesEntry::validate()
{
    if (!model) {
        recipientError = tr("Wallet is not available.");
        return false;
    }

    QString address, publicKey;
    recipientError.clear();
    bool valid = resolveRecipient(address, publicKey, recipientError);
    ui->sendTo->setValid(valid);

    if (ui->messageText->toPlainText().trimmed().isEmpty()) {
        ui->messageText->setValid(false);
        if (recipientError.isEmpty()) recipientError = tr("The message cannot be empty.");
        valid = false;
    }

    return valid;
}

QString SendMessagesEntry::validationError() const
{
    return recipientError;
}

SendMessagesRecipient SendMessagesEntry::getValue()
{
    SendMessagesRecipient recipient;
    QString error;
    resolveRecipient(recipient.address, recipient.pubkey, error);
    recipient.label = ui->addAsLabel->text().trimmed();
    recipient.message = ui->messageText->toPlainText().trimmed();
    return recipient;
}

bool SendMessagesEntry::isClear()
{
    return ui->sendTo->text().trimmed().isEmpty()
        && ui->messageText->toPlainText().trimmed().isEmpty();
}

void SendMessagesEntry::setValue(const SendMessagesRecipient& value)
{
    ui->sendTo->setText(value.pubkey.isEmpty() ? value.address :
        value.address + QLatin1Char('-') + value.pubkey);
    on_sendTo_editingFinished();
    ui->addAsLabel->setText(value.label);
    static_cast<QPlainTextEdit*>(ui->messageText)->setPlainText(value.message);
    updateMessageCountdown();
}

void SendMessagesEntry::loadRow(int row)
{
    if (!model) {
        return;
    }

    const QModelIndex typeIndex = model->index(row, MessageModel::Type, QModelIndex());
    const bool received = model->data(typeIndex, Qt::DisplayRole).toString() == MessageModel::Received;
    const QModelIndex addressIndex = model->index(row, received ? MessageModel::FromAddress : MessageModel::ToAddress, QModelIndex());
    const QString sendTo = model->data(addressIndex, received ? MessageModel::FromAddressRole : MessageModel::ToAddressRole).toString();
    const QString label = model->data(model->index(row, MessageModel::Label, QModelIndex()), Qt::DisplayRole).toString();

    ui->sendTo->setText(sendTo);
    resolveKnownPublicKey(sendTo, true);
    if (!label.isEmpty() && label != tr("(no label)")) {
        ui->addAsLabel->setText(label);
    }
}

void SendMessagesEntry::setRemoveEnabled(bool enabled)
{
    ui->deleteButton->setEnabled(enabled);
}

void SendMessagesEntry::setPaidMessageEnabled(bool enabled)
{
    paidMessageEnabled = enabled;
    updateMessageCountdown();
}

QWidget* SendMessagesEntry::setupTabChain(QWidget* prev)
{
    QWidget::setTabOrder(prev, ui->sendTo);
    QWidget::setTabOrder(ui->sendTo, ui->addAsLabel);
    QWidget::setTabOrder(ui->addAsLabel, ui->messageText);
    QWidget::setTabOrder(ui->messageText, ui->addressBookButton);
    QWidget::setTabOrder(ui->addressBookButton, ui->pasteButton);
    QWidget::setTabOrder(ui->pasteButton, ui->deleteButton);
    return ui->deleteButton;
}

void SendMessagesEntry::setFocus()
{
    ui->sendTo->setFocus();
}

void SendMessagesEntry::deleteClicked()
{
    Q_EMIT removeEntry(this);
}

void SendMessagesEntry::on_pasteButton_clicked()
{
    ui->sendTo->setText(QApplication::clipboard()->text().trimmed());
    ui->sendTo->setCursorPosition(0);
}

void SendMessagesEntry::on_addressBookButton_clicked()
{
    if (!model) {
        return;
    }

    AddressBookPage dlg(model->getWalletModel()->getPlatformStyle(), AddressBookPage::ForSelection, AddressBookPage::SendingTab, this);
    dlg.setModel(model->getWalletModel()->getAddressTableModel());
    if (dlg.exec()) {
        ui->sendTo->setText(dlg.getReturnValue());
        on_sendTo_editingFinished();
        ui->messageText->setFocus();
    }
}

void SendMessagesEntry::on_sendTo_textChanged(const QString& address)
{
    Q_UNUSED(address);
    recipientError.clear();
    QString resolved, pubkey, error;
    if (resolveRecipient(resolved, pubkey, error)) updateLabel(resolved);
}

void SendMessagesEntry::on_sendTo_editingFinished()
{
    QString address, pubkey, error;
    if (resolveRecipient(address, pubkey, error)) {
        ui->sendTo->setText(pubkey);
        ui->sendTo->setCursorPosition(0);
    }
}

bool SendMessagesEntry::resolveRecipient(QString& addressOut, QString& pubkeyOut, QString& error) const
{
    addressOut.clear();
    pubkeyOut.clear();
    const QString value = ui->sendTo->text().trimmed();
    error = tr("Enter a complete QXchat1 chatkey, or select a contact with a saved PQ chatkey.");
    if (value.isEmpty() || value.size() > MAX_SHARED_CHATKEY_LEN) {
        return false;
    }

    const int dashIndex = value.indexOf(QLatin1Char('-'));
    QString address;
    QString pubkey = value;
    if (dashIndex >= 0) {
        address = value.left(dashIndex).trimmed();
        pubkey = value.mid(dashIndex + 1).trimmed();
        if (address.isEmpty() || pubkey.isEmpty()) return false;
    } else if (!smsg::HasPQChatKeyPrefix(value.toStdString())) {
        CBitcoinAddress parsed(value.toStdString());
        CKeyID id;
        if (!parsed.IsValid() || !parsed.GetKeyID(id)) return false;
        address = value;
        if (!model || !model->getAddressOrPubkey(address, pubkey)) {
            error = tr("This contact has no saved PQ chatkey. Ask the recipient for their complete QXchat1 chatkey.");
            return false;
        }
    }

    smsg::PQMessagingPublicKey key;
    if (!smsg::DecodePQChatKey(pubkey.toStdString(), key)) {
        error = tr("A valid QXchat1 chatkey is required. Legacy chatkeys cannot be used for new messages.");
        return false;
    }
    if (key.network != Params().GetConsensus().nPoSNetworkId) {
        error = tr("This chatkey belongs to a different network.");
        return false;
    }
    const QString derived = QString::fromStdString(CBitcoinAddress(key.classical.GetID()).ToString());
    if (!address.isEmpty() && address != derived) {
        error = tr("The recipient address does not match the chatkey.");
        return false;
    }
    addressOut = derived;
    pubkeyOut = QString::fromStdString(smsg::EncodePQChatKey(key));
    error.clear();
    return true;
}

bool SendMessagesEntry::updateLabel(const QString& address)
{
    if (!model) {
        return false;
    }

    const QString associatedLabel = model->getWalletModel()->getAddressTableModel()->labelForAddress(address);
    if (!associatedLabel.isEmpty()) {
        ui->addAsLabel->setText(associatedLabel);
        return true;
    }

    return false;
}

bool SendMessagesEntry::resolveKnownPublicKey(const QString& address, bool updateField)
{
    if (!model || address.isEmpty()) {
        return false;
    }

    QString resolvedAddress = address;
    QString resolvedPubKey;
    if (!model->getAddressOrPubkey(resolvedAddress, resolvedPubKey) || resolvedPubKey.isEmpty()) {
        return false;
    }

    if (updateField && ui->sendTo->text().trimmed() != resolvedPubKey) {
        ui->sendTo->setText(resolvedPubKey);
    }

    return true;
}

void SendMessagesEntry::enforceMessageLimit()
{
    QString text = ui->messageText->toPlainText();
    QByteArray utf8 = text.toUtf8();
    const int maxBytes = paidMessageEnabled
        ? static_cast<int>(smsg::SMSG_MAX_MSG_BYTES_PAID)
        : static_cast<int>(smsg::SMSG_MAX_MSG_BYTES);
    if (utf8.size() <= maxBytes) {
        return;
    }

    utf8.truncate(maxBytes);
    const QString truncated = QString::fromUtf8(utf8);
    if (truncated == text) {
        return;
    }

    ui->messageText->blockSignals(true);
    ui->messageText->setPlainText(truncated);
    QTextCursor cursor = ui->messageText->textCursor();
    cursor.movePosition(QTextCursor::End);
    ui->messageText->setTextCursor(cursor);
    ui->messageText->blockSignals(false);
}

void SendMessagesEntry::updateMessageCountdown()
{
    enforceMessageLimit();
    if (!messageCountLabel) {
        return;
    }

    const int maxBytes = paidMessageEnabled
        ? static_cast<int>(smsg::SMSG_MAX_MSG_BYTES_PAID)
        : static_cast<int>(smsg::SMSG_MAX_MSG_BYTES);
    const int remaining = maxBytes - ui->messageText->toPlainText().toUtf8().size();
    messageCountLabel->setText(tr("Characters left: %1").arg(remaining));
}
