// Copyright (c) 2009-2017 The Bitcoin Core developers
// Copyright (c) 2018-2025 The Verge Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/sendcoinsentry.h>
#include <qt/forms/ui_sendcoinsentry.h>

#include <qt/addressbookpage.h>
#include <qt/addresstablemodel.h>
#include <qt/guiutil.h>
#include <qt/optionsmodel.h>
#include <qt/platformstyle.h>
#include <qt/vergeaddressvalidator.h>
#include <qt/wallettheme.h>

#include <chainparams.h>
#include <wallet/stealthpq.h>

#include <QApplication>
#include <QClipboard>
#include <QHBoxLayout>

namespace {
class SendAddressEntryValidator : public VERGEAddressEntryValidator
{
    const bool& m_enabled;

public:
    SendAddressEntryValidator(QObject* parent, const bool& enabled)
        : VERGEAddressEntryValidator(parent), m_enabled(enabled) {}

    State validate(QString& input, int& pos) const override
    {
        const QString trimmed = input.trimmed();
        const std::string text = trimmed.toStdString();
        if (!stealthpq::HasReceivingCodePrefix(text)) return VERGEAddressEntryValidator::validate(input, pos);
        if (!m_enabled || text.size() > stealthpq::MAX_CODE_LENGTH ||
            text.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_") != std::string::npos) return Invalid;
        input = trimmed;
        return Acceptable;
    }
};

class SendAddressCheckValidator : public VERGEAddressCheckValidator
{
    const bool& m_enabled;

public:
    SendAddressCheckValidator(QObject* parent, const bool& enabled)
        : VERGEAddressCheckValidator(parent), m_enabled(enabled) {}

    State validate(QString& input, int& pos) const override
    {
        const auto code = input.trimmed().toStdString();
        if (stealthpq::HasReceivingCodePrefix(code)) {
            stealthpq::Recipient recipient;
            return m_enabled && stealthpq::DecodeRecipient(Params(), code, recipient) ? Acceptable : Invalid;
        }
        return VERGEAddressCheckValidator::validate(input, pos);
    }
};

QString ResolveRecipient(const QString& input)
{
    const QString trimmed = input.trimmed();
    if (stealthpq::HasReceivingCodePrefix(trimmed.toStdString())) return trimmed;
    return GUIUtil::resolveUnsDomain(input);
}
} // namespace

SendCoinsEntry::SendCoinsEntry(const PlatformStyle *_platformStyle, QWidget *parent) :
    QStackedWidget(parent),
    ui(new Ui::SendCoinsEntry),
    model(0),
    platformStyle(_platformStyle)
{
    ui->setupUi(this);
    ui->gridLayout->setContentsMargins(18, 18, 18, 18);
    ui->gridLayout->setVerticalSpacing(14);
    ui->gridLayout->removeWidget(ui->messageLabel);
    ui->gridLayout->removeWidget(ui->messageTextLabel);
    ui->gridLayout->addWidget(ui->messageLabel, 4, 0);
    ui->gridLayout->addWidget(ui->messageTextLabel, 4, 1);
    ui->line->hide();
    ui->horizontalLayoutAmount->removeWidget(ui->checkboxSubtractFeeFromAmount);
    ui->horizontalLayoutAmount->removeWidget(ui->useAvailableBalanceButton);
    QHBoxLayout* amountOptions = new QHBoxLayout();
    amountOptions->setSpacing(12);
    amountOptions->addWidget(ui->checkboxSubtractFeeFromAmount);
    amountOptions->addStretch();
    amountOptions->addWidget(ui->useAvailableBalanceButton);
    ui->gridLayout->addLayout(amountOptions, 3, 1);
    ui->useAvailableBalanceButton->setText(tr("Use available"));
    ui->payToLayout->setSpacing(6);
    setObjectName("SendCoinsEntry");
    ui->SendCoins->setObjectName("SendCoinsEntryCard");
    ui->payTo->setObjectName("SendEntryField");
    ui->addAsLabel->setObjectName("SendEntryField");
    ui->payAmount->setObjectName("SendEntryAmount");
    ui->checkboxSubtractFeeFromAmount->setObjectName("SendEntryCheckbox");
    ui->useAvailableBalanceButton->setObjectName("SendEntryUseBalance");
    ui->addressBookButton->setObjectName("SendEntryToolButton");
    ui->pasteButton->setObjectName("SendEntryToolButton");
    ui->deleteButton->setObjectName("SendEntryDeleteButton");
    ui->deleteButton_is->setObjectName("SendEntryDeleteButton");
    ui->deleteButton_s->setObjectName("SendEntryDeleteButton");
    ui->messageTextLabel->setObjectName("SendEntryMessage");

    ui->addressBookButton->setIcon(WalletTheme::icon("wallet"));
    ui->pasteButton->setIcon(WalletTheme::icon("clipboard-paste"));
    ui->deleteButton->setIcon(WalletTheme::icon("x"));
    ui->deleteButton_is->setIcon(WalletTheme::icon("x"));
    ui->deleteButton_s->setIcon(WalletTheme::icon("x"));

    setCurrentWidget(ui->SendCoins);

    if (platformStyle->getUseExtraSpacing())
        ui->payToLayout->setSpacing(4);
    ui->horizontalLayoutAmount->setSpacing(10);
#if QT_VERSION >= 0x040700
    ui->addAsLabel->setPlaceholderText(tr("Optional label"));
#endif

    setFocusProxy(ui->payTo);
    ui->payTo->setFont(GUIUtil::fixedPitchFont());
    ui->payTo->setValidator(new SendAddressEntryValidator(ui->payTo, m_stealth_pq_enabled));
    ui->payTo->setCheckValidator(new SendAddressCheckValidator(ui->payTo, m_stealth_pq_enabled));
    updatePQAvailability({});
    // just a label for displaying verge address(es)
    ui->payTo_is->setFont(GUIUtil::fixedPitchFont());

    // Connect signals
    connect(ui->payAmount, SIGNAL(valueChanged()), this, SIGNAL(payAmountChanged()));
    connect(ui->checkboxSubtractFeeFromAmount, SIGNAL(toggled(bool)), this, SIGNAL(subtractFeeFromAmountChanged()));
    connect(ui->deleteButton, SIGNAL(clicked()), this, SLOT(deleteClicked()));
    connect(ui->deleteButton_is, SIGNAL(clicked()), this, SLOT(deleteClicked()));
    connect(ui->deleteButton_s, SIGNAL(clicked()), this, SLOT(deleteClicked()));
    connect(ui->useAvailableBalanceButton, SIGNAL(clicked()), this, SLOT(useAvailableBalanceClicked()));
    WalletTheme::polish(this);
}

SendCoinsEntry::~SendCoinsEntry()
{
    delete ui;
}

void SendCoinsEntry::on_pasteButton_clicked()
{
    // setText bypasses the entry validator used by keyboard paste.
    const QString text = QApplication::clipboard()->text().trimmed();
    if (!m_stealth_pq_enabled && stealthpq::HasReceivingCodePrefix(text.toStdString())) return;
    ui->payTo->setText(text);
}

void SendCoinsEntry::on_addressBookButton_clicked()
{
    if(!model)
        return;
    AddressBookPage dlg(platformStyle, AddressBookPage::ForSelection, AddressBookPage::SendingTab, this);
    dlg.setModel(model->getAddressTableModel());
    if(dlg.exec())
    {
        ui->payTo->setText(dlg.getReturnValue());
        ui->payAmount->setFocus();
    }
}

void SendCoinsEntry::on_payTo_textChanged(const QString &address)
{
    updateLabel(address);
}

void SendCoinsEntry::updatePQAvailability(const interfaces::WalletBalances& balances)
{
    m_stealth_pq_enabled = balances.pq_enabled && stealthpq::SupportsReceivingCodes(Params().NetworkIDString());
    if (m_stealth_pq_enabled) {
        ui->payTo->setPlaceholderText(GUIUtil::unsEnabled()
            ? tr("Address, domain, or StealthPQ receiving code") : tr("Address or StealthPQ receiving code"));
    } else {
        ui->payTo->setPlaceholderText(GUIUtil::unsEnabled() ? tr("Address or domain") : tr("Recipient address"));
    }
}

void SendCoinsEntry::setModel(WalletModel *_model)
{
    if (model) disconnect(model, &WalletModel::balanceChanged, this, &SendCoinsEntry::updatePQAvailability);
    this->model = _model;
    updatePQAvailability(model ? model->wallet().getBalances() : interfaces::WalletBalances{});
    if (model) connect(model, &WalletModel::balanceChanged, this, &SendCoinsEntry::updatePQAvailability);

    if (_model && _model->getOptionsModel())
        connect(_model->getOptionsModel(), SIGNAL(displayUnitChanged(int)), this, SLOT(updateDisplayUnit()));

    clear();
}

void SendCoinsEntry::clear()
{
    // clear UI elements for normal payment
    ui->payTo->clear();
    ui->addAsLabel->clear();
    ui->payAmount->clear();
    ui->checkboxSubtractFeeFromAmount->setCheckState(Qt::Unchecked);
    ui->messageTextLabel->clear();
    ui->messageTextLabel->hide();
    ui->messageLabel->hide();
    // clear UI elements for unauthenticated payment request
    ui->payTo_is->clear();
    ui->memoTextLabel_is->clear();
    ui->payAmount_is->clear();
    // clear UI elements for authenticated payment request
    ui->payTo_s->clear();
    ui->memoTextLabel_s->clear();
    ui->payAmount_s->clear();

    // update the display unit, to not use the default ("XVG")
    updateDisplayUnit();
}

void SendCoinsEntry::checkSubtractFeeFromAmount()
{
    ui->checkboxSubtractFeeFromAmount->setChecked(true);
}

void SendCoinsEntry::deleteClicked()
{
    Q_EMIT removeEntry(this);
}

void SendCoinsEntry::useAvailableBalanceClicked()
{
    Q_EMIT useAvailableBalance(this);
}

bool SendCoinsEntry::validate(interfaces::Node& node)
{
    if (!model)
        return false;

    // Check input validity
    bool retval = true;

    // Skip checks for payment request
    if (recipient.paymentRequest.IsInitialized())
        return retval;


    const QString payAddress = ResolveRecipient(ui->payTo->text());
    const bool receiving_code = stealthpq::SupportsReceivingCodes(Params().NetworkIDString()) &&
        stealthpq::HasReceivingCodePrefix(payAddress.toStdString());

    stealthpq::Recipient decoded;
    if (receiving_code ? (!m_stealth_pq_enabled || !model->wallet().getBalances().pq_enabled ||
                          !stealthpq::DecodeRecipient(Params(), payAddress.toStdString(), decoded))
                       : !model->validateAddress(payAddress))
    {
        ui->payTo->setValid(false);
        retval = false;
    }

    if (!ui->payAmount->validate())
    {
        retval = false;
    }

    // Sending a zero amount is invalid
    if (ui->payAmount->value(0) <= 0)
    {
        ui->payAmount->setValid(false);
        retval = false;
    }

    // Reject dust outputs:
    if (retval && !receiving_code && GUIUtil::isDust(node, ui->payTo->text(), ui->payAmount->value())) {
        ui->payAmount->setValid(false);
        retval = false;
    }

    return retval;
}

SendCoinsRecipient SendCoinsEntry::getValue()
{
    // Payment request
    if (recipient.paymentRequest.IsInitialized())
        return recipient;

    // Normal payment
    recipient.address = ResolveRecipient(ui->payTo->text());
    recipient.label = ui->addAsLabel->text();
    recipient.amount = ui->payAmount->value();
    recipient.message = ui->messageTextLabel->text();
    recipient.fSubtractFeeFromAmount = (ui->checkboxSubtractFeeFromAmount->checkState() == Qt::Checked);

    return recipient;
}

QWidget *SendCoinsEntry::setupTabChain(QWidget *prev)
{
    QWidget::setTabOrder(prev, ui->payTo);
    QWidget::setTabOrder(ui->payTo, ui->addAsLabel);
    QWidget *w = ui->payAmount->setupTabChain(ui->addAsLabel);
    QWidget::setTabOrder(w, ui->checkboxSubtractFeeFromAmount);
    QWidget::setTabOrder(ui->checkboxSubtractFeeFromAmount, ui->addressBookButton);
    QWidget::setTabOrder(ui->addressBookButton, ui->pasteButton);
    QWidget::setTabOrder(ui->pasteButton, ui->deleteButton);
    return ui->deleteButton;
}

void SendCoinsEntry::setValue(const SendCoinsRecipient &value)
{
    recipient = value;

    if (recipient.paymentRequest.IsInitialized()) // payment request
    {
        if (recipient.authenticatedMerchant.isEmpty()) // unauthenticated
        {
            ui->payTo_is->setText(recipient.address);
            ui->memoTextLabel_is->setText(recipient.message);
            ui->payAmount_is->setValue(recipient.amount);
            ui->payAmount_is->setReadOnly(true);
            setCurrentWidget(ui->SendCoins_UnauthenticatedPaymentRequest);
        }
        else // authenticated
        {
            ui->payTo_s->setText(recipient.authenticatedMerchant);
            ui->memoTextLabel_s->setText(recipient.message);
            ui->payAmount_s->setValue(recipient.amount);
            ui->payAmount_s->setReadOnly(true);
            setCurrentWidget(ui->SendCoins_AuthenticatedPaymentRequest);
        }
    }
    else // normal payment
    {
        // message
        ui->messageTextLabel->setText(recipient.message);
        ui->messageTextLabel->setVisible(!recipient.message.isEmpty());
        ui->messageLabel->setVisible(!recipient.message.isEmpty());

        ui->addAsLabel->clear();
        ui->payTo->setText(recipient.address); // this may set a label from addressbook
        if (!recipient.label.isEmpty()) // if a label had been set from the addressbook, don't overwrite with an empty label
            ui->addAsLabel->setText(recipient.label);
        ui->payAmount->setValue(recipient.amount);
    }
}

void SendCoinsEntry::setAddress(const QString &address)
{
    ui->payTo->setText(address);
    ui->payAmount->setFocus();
}

void SendCoinsEntry::setAmount(const CAmount &amount)
{
    ui->payAmount->setValue(amount);
}

bool SendCoinsEntry::isClear()
{
    return ui->payTo->text().isEmpty() && ui->payTo_is->text().isEmpty() && ui->payTo_s->text().isEmpty();
}

void SendCoinsEntry::setFocus()
{
    ui->payTo->setFocus();
}

void SendCoinsEntry::updateDisplayUnit()
{
    if(model && model->getOptionsModel())
    {
        // Update payAmount with the current unit
        ui->payAmount->setDisplayUnit(model->getOptionsModel()->getDisplayUnit());
        ui->payAmount_is->setDisplayUnit(model->getOptionsModel()->getDisplayUnit());
        ui->payAmount_s->setDisplayUnit(model->getOptionsModel()->getDisplayUnit());
    }
}

bool SendCoinsEntry::updateLabel(const QString &address)
{
    if(!model)
        return false;

    // Fill in label from address book, if address has an associated label
    QString associatedLabel = model->getAddressTableModel()->labelForAddress(address);
    if(!associatedLabel.isEmpty())
    {
        ui->addAsLabel->setText(associatedLabel);
        return true;
    }

    return false;
}
