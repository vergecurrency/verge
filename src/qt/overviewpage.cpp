// Copyright (c) 2009-2017 The Bitcoin Core developers
// Copyright (c) 2018-2025 The Verge Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/overviewpage.h>
#include <qt/forms/ui_overviewpage.h>

#include <qt/vergeunits.h>
#include <qt/clientmodel.h>
#include <qt/guiconstants.h>
#include <qt/guiutil.h>
#include <qt/optionsmodel.h>
#include <qt/platformstyle.h>
#include <qt/recentrequeststablemodel.h>
#include <qt/sendcoinsdialog.h>
#include <qt/transactionfilterproxy.h>
#include <qt/transactionstatusdelegate.h>
#include <qt/transactiontablemodel.h>
#include <qt/walletmodel.h>
#include <qt/wallettheme.h>
#include <wallet/wallet.h>

#include <QAbstractItemDelegate>
#include <QDateTime>
#include <QFrame>
#include <QFontMetrics>
#include <QResizeEvent>
#include <QLabel>
#include <QPainter>
#include <QMessageBox>
#include <QScopedValueRollback>

#define NUM_ITEMS 5

Q_DECLARE_METATYPE(interfaces::WalletBalances)

class TxViewDelegate : public QAbstractItemDelegate
{
    Q_OBJECT
public:
    explicit TxViewDelegate(QObject* parent = nullptr) :
        QAbstractItemDelegate(parent), unit(VERGEUnits::XVG) {}

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        painter->save();
        const QRect row = option.rect.adjusted(0, 0, -1, -1);
        if (option.state & (QStyle::State_Selected | QStyle::State_MouseOver)) {
            painter->fillRect(row, WalletTheme::color(WalletTheme::Color::Selection));
        }
        painter->setPen(WalletTheme::color(WalletTheme::Color::Border));
        painter->drawLine(row.bottomLeft(), row.bottomRight());

        const qint64 amount = index.data(TransactionTableModel::AmountRole).toLongLong();
        const bool confirmed = index.data(TransactionTableModel::ConfirmedRole).toBool();
        const QColor direction = WalletTheme::color(amount < 0 ? WalletTheme::Color::Negative : WalletTheme::Color::Positive);
        const QIcon directionIcon = WalletTheme::icon(amount < 0 ? "arrow-up-right" : "arrow-down-left");
        const QRect decoration(row.left() + 8, row.top() + 15, 22, 22);
        directionIcon.paint(painter, decoration);

        QFont amountFont = WalletTheme::fixedFont();
        const QFontMetrics amountMetrics(amountFont);
        const QString amountText = VERGEUnits::formatWithUnit(unit, amount, true, VERGEUnits::separatorAlways);
        const int amountWidth = qMin(row.width() * 3 / 5, amountMetrics.horizontalAdvance(amountText) + 10);
        const int left = row.left() + 42;
        const QRect amountRect(row.right() - amountWidth - 4, row.top() + 12, amountWidth, 24);
        const QRect typeRect(left, row.top() + 12, qMax(0, amountRect.left() - left - 8), 24);
        QFont titleFont = option.font;
        titleFont.setWeight(QFont::DemiBold);
        painter->setFont(titleFont);
        painter->setPen(direction);
        const QString type = index.sibling(index.row(), TransactionTableModel::Type).data().toString();
        painter->drawText(typeRect, Qt::AlignLeft | Qt::AlignVCenter,
            QFontMetrics(titleFont).elidedText(type, Qt::ElideRight, typeRect.width()));

        painter->setFont(amountFont);
        painter->setPen(WalletTheme::color(confirmed ? WalletTheme::Color::Text : WalletTheme::Color::Warning));
        painter->drawText(amountRect, Qt::AlignRight | Qt::AlignVCenter,
            amountMetrics.elidedText(amountText, Qt::ElideMiddle, amountRect.width()));
        const QRect addressRect(left, row.top() + 37, qMax(0, row.right() - left - 8), 20);
        painter->setFont(option.font);
        painter->setPen(WalletTheme::color(WalletTheme::Color::Muted));
        painter->drawText(addressRect, Qt::AlignLeft | Qt::AlignVCenter,
            QFontMetrics(option.font).elidedText(index.data().toString(), Qt::ElideMiddle, addressRect.width()));

        QFont small = option.font;
        small.setPointSizeF(qMax(8.0, small.pointSizeF() - 1));
        painter->setFont(small);
        painter->setPen(WalletTheme::color(WalletTheme::Color::Muted));
        const QSize badge = TransactionStatusDelegate::badgeSize(index, small);
        const QRect badgeRect(row.right() - badge.width() - 4, row.top() + 61, badge.width(), badge.height());
        const QRect dateRect(left, row.top() + 61, qMax(0, badgeRect.left() - left - 8), badge.height());
        const QString date = GUIUtil::dateTimeStr(index.data(TransactionTableModel::DateRole).toDateTime());
        painter->drawText(dateRect, Qt::AlignLeft | Qt::AlignVCenter,
            QFontMetrics(small).elidedText(date, Qt::ElideRight, dateRect.width()));
        TransactionStatusDelegate::paintBadge(painter, badgeRect, index, small);
        if (index.data(TransactionTableModel::WatchonlyRole).toBool()) {
            const QIcon watch = qvariant_cast<QIcon>(index.data(TransactionTableModel::WatchonlyDecorationRole));
            watch.paint(painter, QRect(decoration.left(), row.top() + 57, 16, 16));
        }
        painter->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex&) const override
    {
        return QSize(320, qMax(86, QFontMetrics(option.font).height() * 4 + 20));
    }

    int unit;
};
#include <qt/overviewpage.moc>

OverviewPage::OverviewPage(const PlatformStyle *platformStyle, QWidget *parent) :
    QWidget(parent),
    ui(new Ui::OverviewPage),
    clientModel(0),
    walletModel(0),
    txdelegate(new TxViewDelegate(this))
{
    ui->setupUi(this);
    ui->balanceSummary->setObjectName("OverviewBalanceSummary");
    ui->horizontalLayout->setAlignment(Qt::AlignTop);
    ui->horizontalLayout->setStretch(0, 2);
    ui->horizontalLayout->setStretch(1, 3);
    ui->verticalLayout_4->addStretch();
    ui->summaryLayout->setProperty("wide", true);
    ui->summaryLayout->setHorizontalSpacing(28);
    ui->quickSend->setIcon(WalletTheme::icon("arrow-up-right", true));
    ui->quickReceive->setIcon(WalletTheme::icon("arrow-down-left"));
    connect(ui->quickSend, &QPushButton::clicked, this, &OverviewPage::sendRequested);
    connect(ui->quickReceive, &QPushButton::clicked, this, &OverviewPage::receiveRequested);
    connect(ui->viewAllTransactions, &QPushButton::clicked, this, &OverviewPage::historyRequested);
    setObjectName("OverviewPage");
    ui->frame->setObjectName("OverviewBalanceCard");
    ui->frame_2->setObjectName("OverviewTransactionsCard");
    ui->labelAlerts->setObjectName("OverviewAlertBanner");
    ui->label_5->setObjectName("OverviewSectionTitle");
    ui->label_4->setObjectName("OverviewSectionTitle");
    ui->labelBalance->setObjectName("OverviewPrimaryBalance");
    ui->labelTotal->setObjectName("OverviewPrimaryBalance");
    ui->labelUnconfirmed->setObjectName("OverviewSecondaryBalance");
    ui->labelImmature->setObjectName("OverviewSecondaryBalance");
    ui->labelBonded->setObjectName("OverviewSecondaryBalance");
    ui->labelUnbonding->setObjectName("OverviewSecondaryBalance");
    ui->labelUnavailable->setObjectName("OverviewSecondaryBalance");
    ui->labelBalance->setProperty("balanceCategory", "spendable");
    ui->labelBonded->setProperty("balanceCategory", "bonded");
    ui->labelUnbonding->setProperty("balanceCategory", "unbonding");
    ui->labelUnavailable->setProperty("balanceCategory", "unavailable");
    ui->labelLegacy->setObjectName("OverviewSecondaryBalance");
    ui->labelPQ->setObjectName("OverviewSecondaryBalance");
    ui->migrateLegacyButton->setIcon(WalletTheme::icon("shield-check"));
    ui->labelPQ->setProperty("accent", true);
    ui->labelBalanceText->setToolTip(tr("Coins available to send under the wallet's current coin-selection rules, before transaction fees."));
    ui->labelBondedText->setToolTip(tr("Bond principal, including pending, maturing and eligible bonds."));
    ui->labelUnbondingText->setToolTip(tr("Withdrawal principal awaiting confirmation or its withdrawal unlock height."));
    ui->labelUnavailableText->setToolTip(tr("Other owned coins currently excluded from spending, including coins locked through coin control."));
    ui->labelLegacyText->setToolTip(tr("Owned legacy coins, including pending, immature, bonded and unbonding coins. Excludes watch-only coins."));
    ui->labelPQText->setToolTip(tr("Owned post-quantum coins, including pending, immature, bonded and unbonding coins. Excludes watch-only coins."));
    connect(ui->migrateLegacyButton, &QPushButton::clicked, this, &OverviewPage::migrateLegacyBalance);
    ui->labelWatchAvailable->setObjectName("OverviewSecondaryBalance");
    ui->labelWatchPending->setObjectName("OverviewSecondaryBalance");
    ui->labelWatchImmature->setObjectName("OverviewSecondaryBalance");
    ui->labelWatchTotal->setObjectName("OverviewSecondaryBalance");

    const QList<QLabel*> mutedLabels = {
        ui->labelBalanceText,
        ui->labelPendingText,
        ui->labelImmatureText,
        ui->labelBondedText,
        ui->labelUnbondingText,
        ui->labelUnavailableText,
        ui->labelTotalText,
        ui->labelLegacyText,
        ui->labelPQText,
        ui->labelSpendable,
        ui->labelWatchonly
    };
    for (QLabel* label : mutedLabels) {
        label->setObjectName("OverviewMutedLabel");
    }

    const QList<QFrame*> separators = {ui->line, ui->lineWatchBalance};
    for (QFrame* separator : separators) {
        separator->setObjectName("OverviewDivider");
    }

    m_balances.balance = -1;

    // use a SingleColorIcon for the "out of sync warning" icon
    QIcon icon = platformStyle->SingleColorIcon(":/icons/warning");
    icon.addPixmap(icon.pixmap(QSize(64,64), QIcon::Normal), QIcon::Disabled); // also set the disabled icon because we are using a disabled QPushButton to work around missing HiDPI support of QLabel (https://bugreports.qt.io/browse/QTBUG-42503)
    ui->labelTransactionsStatus->setIcon(icon);
    ui->labelWalletStatus->setIcon(icon);

    // Recent transactions
    ui->listTransactions->setItemDelegate(txdelegate);
    ui->listTransactions->setIconSize(QSize(OVERVIEW_DECORATION_SIZE, OVERVIEW_DECORATION_SIZE));
    ui->listTransactions->setSpacing(0);
    ui->listTransactions->setMouseTracking(true);
    QStyleOptionViewItem transactionOption;
    transactionOption.font = ui->listTransactions->font();
    ui->listTransactions->setMinimumHeight(
        NUM_ITEMS * txdelegate->sizeHint(transactionOption, QModelIndex()).height() +
        (NUM_ITEMS - 1) * ui->listTransactions->spacing() +
        2 * ui->listTransactions->frameWidth());
    ui->listTransactions->setAttribute(Qt::WA_MacShowFocusRect, false);
    updateWatchOnlyLabels(false);

    connect(ui->listTransactions, SIGNAL(clicked(QModelIndex)), this, SLOT(handleTransactionClicked(QModelIndex)));

    // start with displaying the "out of sync" warnings
    showOutOfSyncWarning(true);
    connect(ui->labelWalletStatus, SIGNAL(clicked()), this, SLOT(handleOutOfSyncWarningClicks()));
    connect(ui->labelTransactionsStatus, SIGNAL(clicked()), this, SLOT(handleOutOfSyncWarningClicks()));
    WalletTheme::polish(this);
}

void OverviewPage::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    const bool wide = width() >= 1000;
    ui->horizontalLayout->setDirection(wide ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
    ui->horizontalLayout->setStretch(0, wide ? 2 : 0);
    ui->horizontalLayout->setStretch(1, wide ? 3 : 0);
    const bool wideSummary = width() >= 900;
    if (ui->summaryLayout->property("wide").toBool() != wideSummary) {
        ui->summaryLayout->setProperty("wide", wideSummary);
        for (QLabel* label : {ui->labelBalanceText, ui->labelBalance, ui->labelTotalText, ui->labelTotal}) {
            ui->summaryLayout->removeWidget(label);
        }
        ui->summaryLayout->addWidget(ui->labelBalanceText, 0, 0);
        ui->summaryLayout->addWidget(ui->labelBalance, 1, 0);
        ui->summaryLayout->addWidget(ui->labelTotalText, wideSummary ? 0 : 2, wideSummary ? 1 : 0);
        ui->summaryLayout->addWidget(ui->labelTotal, wideSummary ? 1 : 3, wideSummary ? 1 : 0);
    }
}

void OverviewPage::handleTransactionClicked(const QModelIndex &index)
{
    if(filter)
        Q_EMIT transactionClicked(filter->mapToSource(index));
}

void OverviewPage::handleOutOfSyncWarningClicks()
{
    Q_EMIT outOfSyncWarningClicked();
}

OverviewPage::~OverviewPage()
{
    delete ui;
}

void OverviewPage::setBalance(const interfaces::WalletBalances& balances)
{
    int unit = walletModel->getOptionsModel()->getDisplayUnit();
    m_balances = balances;
    ui->labelBalance->setText(VERGEUnits::formatWithUnit(unit, balances.spendable_balance, false, VERGEUnits::separatorAlways));
    ui->labelUnconfirmed->setText(VERGEUnits::formatWithUnit(unit, balances.unconfirmed_balance, false, VERGEUnits::separatorAlways));
    ui->labelImmature->setText(VERGEUnits::formatWithUnit(unit, balances.immature_balance, false, VERGEUnits::separatorAlways));
    ui->labelBonded->setText(VERGEUnits::formatWithUnit(unit, balances.bonded_balance, false, VERGEUnits::separatorAlways));
    ui->labelUnbonding->setText(VERGEUnits::formatWithUnit(unit, balances.unbonding_balance, false, VERGEUnits::separatorAlways));
    const CAmount unavailable = balances.balance - balances.spendable_balance;
    ui->labelUnavailable->setText(VERGEUnits::formatWithUnit(unit, unavailable, false, VERGEUnits::separatorAlways));
    ui->labelUnavailable->setVisible(unavailable != 0);
    ui->labelUnavailableText->setVisible(unavailable != 0);
    ui->labelTotal->setText(VERGEUnits::formatWithUnit(unit, balances.balance + balances.unconfirmed_balance + balances.immature_balance + balances.bonded_balance + balances.unbonding_balance, false, VERGEUnits::separatorAlways));
    ui->labelLegacy->setText(VERGEUnits::formatWithUnit(unit, balances.legacy_balance, false, VERGEUnits::separatorAlways));
    ui->labelPQ->setText(VERGEUnits::formatWithUnit(unit, balances.pq_balance, false, VERGEUnits::separatorAlways));
    ui->migrateLegacyButton->setEnabled(balances.pq_enabled && balances.legacy_balance > 0);
    ui->migrateLegacyButton->setToolTip(balances.pq_enabled
        ? tr("Move confirmed, unlocked legacy coins to a PQ address in this wallet. Review the fee and save a current wallet backup before sending.")
        : tr("Post-quantum transfers are not active on this network."));
    ui->labelWatchAvailable->setText(VERGEUnits::formatWithUnit(unit, balances.watch_only_balance, false, VERGEUnits::separatorAlways));
    ui->labelWatchPending->setText(VERGEUnits::formatWithUnit(unit, balances.unconfirmed_watch_only_balance, false, VERGEUnits::separatorAlways));
    ui->labelWatchImmature->setText(VERGEUnits::formatWithUnit(unit, balances.immature_watch_only_balance, false, VERGEUnits::separatorAlways));
    ui->labelWatchTotal->setText(VERGEUnits::formatWithUnit(unit, balances.watch_only_balance + balances.unconfirmed_watch_only_balance + balances.immature_watch_only_balance, false, VERGEUnits::separatorAlways));

    // only show immature (newly mined) balance if it's non-zero, so as not to complicate things
    // for the non-mining users
    bool showImmature = balances.immature_balance != 0;
    bool showWatchOnlyImmature = balances.immature_watch_only_balance != 0;

    // for symmetry reasons also show immature label when the watch-only one is shown
    ui->labelImmature->setVisible(showImmature || showWatchOnlyImmature);
    ui->labelImmatureText->setVisible(showImmature || showWatchOnlyImmature);
    ui->labelWatchImmature->setVisible(showWatchOnlyImmature); // show watch-only immature balance
    ui->watchImmatureCaption->setVisible(showWatchOnlyImmature);
}

void OverviewPage::migrateLegacyBalance()
{
    if (!walletModel || m_migrating) return;
    QScopedValueRollback<bool> migrating(m_migrating, true);
    WalletModel::UnlockContext unlock = walletModel->requestUnlock();
    if (!unlock.isValid()) return;
    interfaces::Wallet& wallet = walletModel->wallet();
    WalletPQMigration migration;
    std::string error;
    auto pending = wallet.createLegacyPQMigration(migration, error);
    if (!pending) {
        QMessageBox::warning(this, tr("Move legacy balance to PQ"), QString::fromStdString(error));
        return;
    }
    const int unit = walletModel->getOptionsModel()->getDisplayUnit();
    QString question = tr("Move <b>%1</b> to a new PQ address in wallet <b>%2</b>?")
        .arg(VERGEUnits::formatHtmlWithUnit(unit, migration.amount), GUIUtil::HtmlEscape(walletModel->getWalletName()));
    question += QString("<br /><br />%1<br /><tt>%2</tt><br /><br />%3: <b>%4</b>")
        .arg(tr("Destination (your wallet)"), QString::fromStdString(migration.address),
             tr("Transaction fee"), VERGEUnits::formatHtmlWithUnit(unit, migration.fee));
    question += QString("<br /><br />%1").arg(tr("This consolidates %1 legacy inputs. Bonds, immature coins and locked coins are not moved.")
        .arg(static_cast<qulonglong>(migration.inputs)));
    if (migration.remaining > 0) {
        question += QString("<br /><br />%1").arg(tr("Another transfer will be needed for %1 of remaining confirmed, unlocked legacy coins.")
            .arg(VERGEUnits::formatHtmlWithUnit(unit, migration.remaining)));
    }
    question += QString("<br /><br />%1").arg(tr("A new full wallet backup is required before sending. Your old backup or HD seed alone cannot recover this PQ address. Keep the backup secure."));
    SendConfirmationDialog confirmation(tr("Confirm legacy-to-PQ transfer"), question, SEND_CONFIRM_DELAY, this);
    if (confirmation.exec() != QMessageBox::Yes) return;
    const QString filename = GUIUtil::getSaveFileName(this, tr("Back up wallet before PQ transfer"),
        QStringLiteral("wallet-pq-backup.dat"), tr("Wallet Data (*.dat)"), nullptr);
    if (filename.isEmpty()) return;
    if (!wallet.backupWallet(filename.toLocal8Bit().constData())) {
        QMessageBox::critical(this, tr("Backup failed"), tr("The wallet backup failed. The transfer has not been sent. Choose a folder you can write to and try again."));
        return;
    }
    if (!pending->commit({{"comment", "Legacy to PQ migration"}}, {}, {}, error)) {
        QMessageBox::critical(this, tr("PQ transfer not broadcast"),
            tr("The transfer was not accepted: %1\nReview Transactions before retrying.").arg(QString::fromStdString(error)));
    } else {
        const uint256 txid = pending->get().GetHash();
        auto* requests = walletModel->getRecentRequestsTableModel();
        const bool listed = requests && requests->addMigrationTransaction(wallet.getWalletTx(txid));
        QString message = tr("%1 submitted to your PQ address. Waiting for confirmation.\nTransaction: %2")
            .arg(VERGEUnits::formatWithUnit(unit, migration.amount), QString::fromStdString(txid.GetHex()));
        if (!listed) {
            message += tr("\nThe transfer was submitted, but its address-list entry could not be saved. Your receiving key remains in this wallet. Do not repeat the transfer to repair the list.");
        }
        QMessageBox::information(this, tr("PQ transfer submitted"), message);
    }
    setBalance(wallet.getBalances());
}

// show/hide watch-only labels
void OverviewPage::updateWatchOnlyLabels(bool showWatchOnly)
{
    ui->watchOnlyBalances->setVisible(showWatchOnly);
    ui->labelSpendable->setVisible(showWatchOnly);      // show spendable label (only when watch-only is active)
    ui->labelWatchonly->setVisible(showWatchOnly);      // show watch-only label
    ui->lineWatchBalance->setVisible(showWatchOnly);    // show watch-only balance separator line
    ui->labelWatchAvailable->setVisible(showWatchOnly); // show watch-only available balance
    ui->labelWatchPending->setVisible(showWatchOnly);   // show watch-only pending balance
    ui->labelWatchTotal->setVisible(showWatchOnly);     // show watch-only total balance

    if (!showWatchOnly)
        ui->labelWatchImmature->hide();
}

void OverviewPage::setClientModel(ClientModel *model)
{
    this->clientModel = model;
    if(model)
    {
        // Show warning if this is a prerelease version
        connect(model, SIGNAL(alertsChanged(QString)), this, SLOT(updateAlerts(QString)));
        updateAlerts(model->getStatusBarWarnings());
    }
}

void OverviewPage::setWalletModel(WalletModel *model)
{
    this->walletModel = model;
    if(model && model->getOptionsModel())
    {
        // Set up transaction list
        filter.reset(new TransactionFilterProxy());
        filter->setSourceModel(model->getTransactionTableModel());
        filter->setLimit(NUM_ITEMS);
        filter->setDynamicSortFilter(true);
        filter->setSortRole(Qt::EditRole);
        filter->setShowInactive(false);
        filter->sort(TransactionTableModel::Date, Qt::DescendingOrder);

        ui->listTransactions->setModel(filter.get());
        ui->listTransactions->setModelColumn(TransactionTableModel::ToAddress);
        auto updateEmptyState = [this]() {
            const bool empty = !filter || filter->rowCount() == 0;
            ui->emptyTransactions->setVisible(empty);
            ui->listTransactions->setVisible(!empty);
        };
        connect(filter.get(), &QAbstractItemModel::rowsInserted, this, updateEmptyState);
        connect(filter.get(), &QAbstractItemModel::rowsRemoved, this, updateEmptyState);
        connect(filter.get(), &QAbstractItemModel::modelReset, this, updateEmptyState);
        updateEmptyState();

        // Keep up to date with wallet
        interfaces::Wallet& wallet = model->wallet();
        interfaces::WalletBalances balances = wallet.getBalances();
        setBalance(balances);
        connect(model, SIGNAL(balanceChanged(interfaces::WalletBalances)), this, SLOT(setBalance(interfaces::WalletBalances)));

        connect(model->getOptionsModel(), SIGNAL(displayUnitChanged(int)), this, SLOT(updateDisplayUnit()));

        updateWatchOnlyLabels(wallet.haveWatchOnly());
        connect(model, SIGNAL(notifyWatchonlyChanged(bool)), this, SLOT(updateWatchOnlyLabels(bool)));
    }

    // update the display unit, to not use the default ("XVG")
    updateDisplayUnit();
}

void OverviewPage::updateDisplayUnit()
{
    if(walletModel && walletModel->getOptionsModel())
    {
        if (m_balances.balance != -1) {
            setBalance(m_balances);
        }

        // Update txdelegate->unit with the current unit
        txdelegate->unit = walletModel->getOptionsModel()->getDisplayUnit();

        ui->listTransactions->update();
    }
}

void OverviewPage::updateAlerts(const QString &warnings)
{
    this->ui->labelAlerts->setVisible(!warnings.isEmpty());
    this->ui->labelAlerts->setText(warnings);
}

void OverviewPage::showOutOfSyncWarning(bool fShow)
{
    ui->labelWalletStatus->setVisible(fShow);
    ui->labelTransactionsStatus->setVisible(fShow);
}
