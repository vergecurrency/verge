// Copyright (c) 2009-2017 The Bitcoin Core developers
// Copyright (c) 2018-2025 The Verge Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#if defined(HAVE_CONFIG_H)
#include <config/verge-config.h>
#endif

#include <qt/optionsdialog.h>
#include <qt/forms/ui_optionsdialog.h>

#include <qt/vergeunits.h>
#include <qt/guiutil.h>
#include <qt/numerictablewidgetitem.h>
#include <qt/optionsmodel.h>
#include <qt/walletmodel.h>
#include <qt/wallettheme.h>

#include <interfaces/node.h>
#include <validation.h> // for DEFAULT_SCRIPTCHECK_THREADS and MAX_SCRIPTCHECK_THREADS
#include <netbase.h>
#include <txdb.h> // for -dbcache defaults

#include <QCloseEvent>
#include <QComboBox>
#include <QDataWidgetMapper>
#include <QDir>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QIntValidator>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QScrollArea>
#include <QStyle>
#include <QTableWidget>
#include <QTimer>

#include <algorithm>
#include <limits>

OptionsDialog::OptionsDialog(QWidget *parent, bool enableWallet) :
    QDialog(parent),
    ui(new Ui::OptionsDialog),
    model(0),
    walletModel(0),
    initialStakingEnabled(false),
    initialStakingReserve(0),
    mapper(0),
    stakingSummaryLabel(new QLabel(this)),
    bondTable(new QTableWidget(this)),
    refreshBondsButton(new QPushButton(this)),
    unbondSelectedButton(new QPushButton(this)),
    unbondAllButton(new QPushButton(this)),
    stakingRefreshTimer(new QTimer(this)),
    initialTheme(WalletTheme::currentId()),
    themeSelector(new QComboBox(this))
{
    ui->setupUi(this);
    setWindowTitle(tr("Settings"));
    ui->verticalLayout->setStretch(0, 1);
    ui->tabWidget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    GUIUtil::EnableThemedDialogChrome(this);
    themeSelector->setObjectName(QStringLiteral("ThemeSelector"));
    themeSelector->setMinimumWidth(190);
    for (const QString& id : WalletTheme::themeIds()) {
        themeSelector->addItem(WalletTheme::themeLabel(id), id);
    }
    themeSelector->setCurrentIndex(themeSelector->findData(initialTheme));
    QLabel* themeLabel = new QLabel(tr("&Theme:"), ui->tabDisplay);
    themeLabel->setBuddy(themeSelector);
    QHBoxLayout* themeRow = new QHBoxLayout();
    themeRow->addWidget(themeLabel);
    themeRow->addWidget(themeSelector, 1);
    ui->verticalLayout_Display->insertLayout(0, themeRow);
    connect(themeSelector, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int index) {
        WalletTheme::setTheme(themeSelector->itemData(index).toString());
    });
    connect(this, &QDialog::finished, this, [this](int result) {
        WalletTheme::setTheme(result == QDialog::Accepted
            ? themeSelector->currentData().toString() : initialTheme, result == QDialog::Accepted);
    });
    if (enableWallet) {
        setMinimumSize(820, 640);
        ui->verticalLayout_Wallet->setContentsMargins(14, 14, 14, 14);
        ui->verticalLayout_Wallet->setSpacing(16);
        ui->stakingLayout->setContentsMargins(14, 20, 14, 14);
        ui->stakingLayout->setSpacing(12);
        ui->stakingReserveLayout->setSpacing(12);
        ui->verticalLayout_2->setContentsMargins(14, 20, 14, 14);
        ui->verticalLayout_2->setSpacing(10);
    }
    ui->stakingGroup->setEnabled(false);
    connect(ui->enableStaking, SIGNAL(toggled(bool)),
            ui->stakingReserveBalance, SLOT(setEnabled(bool)));

    stakingSummaryLabel->setObjectName(QStringLiteral("StakingSummaryLabel"));
    stakingSummaryLabel->setWordWrap(true);
    bondTable->setObjectName(QStringLiteral("StakingBondTable"));
    bondTable->setColumnCount(5);
    bondTable->setHorizontalHeaderLabels(
        QStringList() << tr("Amount") << tr("Confirmations")
                      << tr("Status") << tr("Blocks to unlock") << tr("Outpoint"));
    bondTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    bondTable->setSelectionMode(QAbstractItemView::ExtendedSelection);
    bondTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    bondTable->setAlternatingRowColors(true);
    bondTable->setMinimumHeight(180);
    bondTable->verticalHeader()->setVisible(false);
    bondTable->verticalHeader()->setDefaultSectionSize(42);
    bondTable->setShowGrid(false);
    bondTable->horizontalHeader()->setStretchLastSection(true);
    bondTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    bondTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    bondTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    bondTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    bondTable->setSortingEnabled(true);
    bondTable->sortByColumn(0, Qt::DescendingOrder);

    refreshBondsButton->setObjectName(QStringLiteral("DialogSecondaryButton"));
    refreshBondsButton->setText(tr("Refresh"));
    refreshBondsButton->setIcon(style()->standardIcon(QStyle::SP_BrowserReload));
    refreshBondsButton->setToolTip(tr("Refresh bond status from the active chain."));
    unbondSelectedButton->setObjectName(QStringLiteral("AddressBookDangerButton"));
    unbondSelectedButton->setText(tr("Unbond selected"));
    unbondSelectedButton->setToolTip(
        tr("Begin unbonding each selected complete bond."));
    unbondAllButton->setObjectName(QStringLiteral("AddressBookDangerButton"));
    unbondAllButton->setText(tr("Unbond all"));
    unbondSelectedButton->setIcon(WalletTheme::icon("arrow-up-right"));
    unbondAllButton->setIcon(WalletTheme::icon("arrow-up-right"));
    unbondAllButton->setToolTip(
        tr("Disable automatic staking and begin unbonding every bond."));

    QHBoxLayout *bondActions = new QHBoxLayout();
    bondActions->addWidget(refreshBondsButton);
    bondActions->addStretch();
    bondActions->addWidget(unbondSelectedButton);
    bondActions->addWidget(unbondAllButton);
    ui->stakingLayout->addWidget(stakingSummaryLabel);
    ui->stakingLayout->addWidget(bondTable);
    ui->stakingLayout->addLayout(bondActions);
    ui->stakingLayout->setSizeConstraint(QLayout::SetMinimumSize);
    if (enableWallet) {
        QWidget* contents = new QWidget();
        contents->setLayout(ui->tabWallet->layout());
        contents->layout()->setSizeConstraint(QLayout::SetMinimumSize);
        QScrollArea* scroll = new QScrollArea(ui->tabWallet);
        scroll->setObjectName("WalletSettingsScroll");
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setWidget(contents);
        QVBoxLayout* page = new QVBoxLayout(ui->tabWallet);
        page->setContentsMargins(0, 0, 0, 0);
        page->addWidget(scroll);
    }
    for (int index = 0; index < ui->tabWidget->count(); ++index) {
        QWidget* tab = ui->tabWidget->widget(index);
        if (tab != ui->tabWallet && tab->layout()) tab->layout()->setContentsMargins(20, 20, 20, 20);
    }

    connect(refreshBondsButton, SIGNAL(clicked()), this, SLOT(refreshStakeBonds()));
    connect(unbondSelectedButton, SIGNAL(clicked()), this, SLOT(unbondSelected()));
    connect(unbondAllButton, SIGNAL(clicked()), this, SLOT(unbondAll()));
    connect(bondTable, SIGNAL(itemSelectionChanged()),
            this, SLOT(updateBondActionState()));
    connect(stakingRefreshTimer, SIGNAL(timeout()),
            this, SLOT(refreshStakeBonds()));
    stakingRefreshTimer->setInterval(30000);

    /* Main elements init */
    ui->databaseCache->setMinimum(nMinDbCache);
    ui->databaseCache->setMaximum(nMaxDbCache);
    static const uint64_t GiB = 1024 * 1024 * 1024;
    static const uint64_t nMinDiskSpace = MIN_DISK_SPACE_FOR_BLOCK_FILES / GiB +
                          (MIN_DISK_SPACE_FOR_BLOCK_FILES % GiB) ? 1 : 0;
    ui->pruneSize->setMinimum(nMinDiskSpace);
    ui->threadsScriptVerif->setMinimum(-GetNumCores());
    ui->threadsScriptVerif->setMaximum(MAX_SCRIPTCHECK_THREADS);
    ui->pruneWarning->setVisible(false);
    ui->pruneWarning->setProperty("error", true);

    ui->pruneSize->setEnabled(false);
    connect(ui->prune, SIGNAL(toggled(bool)), ui->pruneSize, SLOT(setEnabled(bool)));

    /* Network elements init */
#ifndef USE_UPNP
    ui->mapPortUpnp->setEnabled(false);
#endif

    ui->proxyIp->setEnabled(false);
    ui->proxyPort->setEnabled(false);
    ui->proxyPort->setValidator(new QIntValidator(1, 65535, this));

    ui->proxyIpTor->setEnabled(false);
    ui->proxyPortTor->setEnabled(false);
    ui->proxyPortTor->setValidator(new QIntValidator(1, 65535, this));

    connect(ui->connectSocks, SIGNAL(toggled(bool)), ui->proxyIp, SLOT(setEnabled(bool)));
    connect(ui->connectSocks, SIGNAL(toggled(bool)), ui->proxyPort, SLOT(setEnabled(bool)));
    connect(ui->connectSocks, SIGNAL(toggled(bool)), this, SLOT(updateProxyValidationState()));

    connect(ui->connectSocksTor, SIGNAL(toggled(bool)), ui->proxyIpTor, SLOT(setEnabled(bool)));
    connect(ui->connectSocksTor, SIGNAL(toggled(bool)), ui->proxyPortTor, SLOT(setEnabled(bool)));
    connect(ui->connectSocksTor, SIGNAL(toggled(bool)), this, SLOT(updateProxyValidationState()));

    /* Window elements init */
#ifdef Q_OS_MAC
    /* remove Window tab on Mac */
    ui->tabWidget->removeTab(ui->tabWidget->indexOf(ui->tabWindow));
#endif

    /* remove Wallet tab in case of -disablewallet */
    if (!enableWallet) {
        ui->tabWidget->removeTab(ui->tabWidget->indexOf(ui->tabWallet));
    }

    /* Display elements init */
    QDir translations(":translations");

    ui->vergeAtStartup->setToolTip(ui->vergeAtStartup->toolTip().arg(WalletTheme::name()));
    ui->vergeAtStartup->setText(ui->vergeAtStartup->text().arg(WalletTheme::name()));

    ui->openVERGEConfButton->setToolTip(ui->openVERGEConfButton->toolTip().arg(WalletTheme::name()));

    ui->lang->setToolTip(ui->lang->toolTip().arg(WalletTheme::name()));
    ui->lang->addItem(QString("(") + tr("default") + QString(")"), QVariant(""));
    for (const QString &langStr : translations.entryList())
    {
        QLocale locale(langStr);

        /** check if the locale name consists of 2 parts (language_country) */
        if(langStr.contains("_"))
        {
#if QT_VERSION >= 0x040800
            /** display language strings as "native language - native country (locale name)", e.g. "Deutsch - Deutschland (de)" */
            ui->lang->addItem(locale.nativeLanguageName() + QString(" - ") + locale.nativeCountryName() + QString(" (") + langStr + QString(")"), QVariant(langStr));
#else
            /** display language strings as "language - country (locale name)", e.g. "German - Germany (de)" */
            ui->lang->addItem(QLocale::languageToString(locale.language()) + QString(" - ") + QLocale::countryToString(locale.country()) + QString(" (") + langStr + QString(")"), QVariant(langStr));
#endif
        }
        else
        {
#if QT_VERSION >= 0x040800
            /** display language strings as "native language (locale name)", e.g. "Deutsch (de)" */
            ui->lang->addItem(locale.nativeLanguageName() + QString(" (") + langStr + QString(")"), QVariant(langStr));
#else
            /** display language strings as "language (locale name)", e.g. "German (de)" */
            ui->lang->addItem(QLocale::languageToString(locale.language()) + QString(" (") + langStr + QString(")"), QVariant(langStr));
#endif
        }
    }
#if QT_VERSION >= 0x040700
    ui->thirdPartyTxUrls->setPlaceholderText("https://example.com/tx/%s");
#endif

    ui->unit->setModel(new VERGEUnits(this));

    /* Widget-to-option mapper */
    mapper = new QDataWidgetMapper(this);
    mapper->setSubmitPolicy(QDataWidgetMapper::ManualSubmit);
    mapper->setOrientation(Qt::Vertical);

    /* setup/change UI elements when proxy IPs are invalid/valid */
    ui->proxyIp->setCheckValidator(new ProxyAddressValidator(parent));
    ui->proxyIpTor->setCheckValidator(new ProxyAddressValidator(parent));
    connect(ui->proxyIp, SIGNAL(validationDidChange(QValidatedLineEdit *)), this, SLOT(updateProxyValidationState()));
    connect(ui->proxyIpTor, SIGNAL(validationDidChange(QValidatedLineEdit *)), this, SLOT(updateProxyValidationState()));
    connect(ui->proxyPort, SIGNAL(textChanged(const QString&)), this, SLOT(updateProxyValidationState()));
    connect(ui->proxyPortTor, SIGNAL(textChanged(const QString&)), this, SLOT(updateProxyValidationState()));
    WalletTheme::polish(this);
}

OptionsDialog::~OptionsDialog()
{
    delete ui;
}

void OptionsDialog::setWalletModel(WalletModel *_walletModel)
{
    walletModel = _walletModel;
    const bool available = walletModel != nullptr;
    ui->stakingGroup->setEnabled(available);
    if (!available) return;

    interfaces::Wallet& wallet = walletModel->wallet();
    initialStakingEnabled = wallet.isStakingEnabled();
    initialStakingReserve = wallet.getStakingReserveBalance();
    ui->enableStaking->setChecked(initialStakingEnabled);
    ui->stakingReserveBalance->setValue(initialStakingReserve);
    refreshStakeBonds();
    stakingRefreshTimer->start();
}

void OptionsDialog::refreshStakeBonds()
{
    const QSignalBlocker tableSignals(bondTable);
    const QSignalBlocker selectionSignals(bondTable->selectionModel());
    const bool sortingEnabled = bondTable->isSortingEnabled();
    bondTable->setSortingEnabled(false);
    QStringList selectedOutpoints;
    if (bondTable->selectionModel()) {
        for (const QModelIndex& index :
             bondTable->selectionModel()->selectedRows()) {
            QTableWidgetItem *item = bondTable->item(index.row(), 0);
            if (item) {
                selectedOutpoints.push_back(
                    item->data(Qt::UserRole).toString() +
                    QStringLiteral(":") +
                    QString::number(item->data(Qt::UserRole + 1).toULongLong()));
            }
        }
    }
    bondTable->setRowCount(0);
    if (!walletModel) {
        stakingSummaryLabel->setText(tr("No wallet loaded"));
        bondTable->setSortingEnabled(sortingEnabled);
        updateBondActionState();
        return;
    }

    const std::vector<interfaces::WalletStakeBond> bonds =
        walletModel->wallet().getStakeBonds();
    CAmount total = 0;
    CAmount eligible = 0;
    CAmount unbonding = 0;
    size_t bondCount = 0;
    const int displayUnit = walletModel->getOptionsModel()->getDisplayUnit();
    for (const interfaces::WalletStakeBond& bond : bonds) {
        const int row = bondTable->rowCount();
        bondTable->insertRow(row);
        if (bond.unlock_height == 0) {
            ++bondCount;
            total += bond.amount;
            if (bond.eligible) eligible += bond.amount;
        } else if (bond.unbond_pending || bond.blocks_until_unlock > 0) {
            unbonding += bond.amount;
        }

        QTableWidgetItem *amount = new NumericTableWidgetItem(
            VERGEUnits::formatWithUnit(displayUnit, bond.amount, false,
                                       VERGEUnits::separatorAlways), bond.amount);
        amount->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        amount->setData(Qt::UserRole, QString::fromStdString(bond.txid.GetHex()));
        amount->setData(Qt::UserRole + 1, static_cast<qulonglong>(bond.vout));
        const bool canUnbond =
            bond.unlock_height == 0 &&
            !bond.withdrawal_locked && !bond.eligibility_locked;
        amount->setData(Qt::UserRole + 2, canUnbond);
        bondTable->setItem(row, 0, amount);

        QTableWidgetItem *confirmations =
            new NumericTableWidgetItem(QString::number(bond.confirmations), bond.confirmations);
        confirmations->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        bondTable->setItem(row, 1, confirmations);

        QString status;
        if (bond.unbond_pending) {
            status = tr("Unbond pending");
        } else if (bond.unlock_height > 0) {
            status = bond.blocks_until_unlock > 0 ? tr("Unbonding") : tr("Unlocked");
        } else if (bond.withdrawal_locked || bond.eligibility_locked) {
            status = tr("Locked");
        } else if (bond.eligible) {
            status = tr("Eligible");
        } else if (bond.mature) {
            status = tr("Awaiting snapshot");
        } else {
            status = tr("Maturing");
        }
        QTableWidgetItem *statusItem = new QTableWidgetItem(status);
        bondTable->setItem(row, 2, statusItem);
        QTableWidgetItem *remaining = new NumericTableWidgetItem(
            bond.unbond_pending ? tr("Pending") : bond.unlock_height > 0
                ? QLocale().toString(static_cast<qlonglong>(bond.blocks_until_unlock))
                : QStringLiteral("-"),
            !bond.unbond_pending && bond.unlock_height > 0
                ? static_cast<qint64>(bond.blocks_until_unlock)
                : std::numeric_limits<qint64>::max());
        remaining->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        bondTable->setItem(row, 3, remaining);
        const QString outpoint =
            QString::fromStdString(bond.txid.GetHex()) + QStringLiteral(":") +
            QString::number(bond.vout);
        bondTable->setItem(row, 4, new QTableWidgetItem(outpoint));
        if (!canUnbond) {
            for (int column = 0; column < bondTable->columnCount(); ++column) {
                QTableWidgetItem *item = bondTable->item(row, column);
                item->setFlags(item->flags() & ~Qt::ItemIsSelectable);
                item->setToolTip(bond.unbond_pending
                    ? tr("Unbond transaction awaiting confirmation; the withdrawal lock has not started.")
                    : bond.unlock_height > 0
                        ? tr("Withdrawal unlock height: %1").arg(bond.unlock_height)
                        : tr("This bond is currently consensus-locked."));
            }
        }
    }

    bondTable->setSortingEnabled(sortingEnabled);
    for (int row = 0; row < bondTable->rowCount(); ++row) {
        const QTableWidgetItem* amount = bondTable->item(row, 0);
        if (amount->data(Qt::UserRole + 2).toBool() &&
            selectedOutpoints.contains(bondTable->item(row, 4)->text())) {
            bondTable->selectionModel()->select(
                bondTable->model()->index(row, 0),
                QItemSelectionModel::Select | QItemSelectionModel::Rows);
        }
    }

    stakingSummaryLabel->setText(
        tr("%1 owned bonds | %2 bonded | %3 eligible | %4 unbonding")
            .arg(bondCount)
            .arg(VERGEUnits::formatWithUnit(
                displayUnit, total, false, VERGEUnits::separatorAlways))
            .arg(VERGEUnits::formatWithUnit(
                displayUnit, eligible, false, VERGEUnits::separatorAlways))
            .arg(VERGEUnits::formatWithUnit(
                displayUnit, unbonding, false, VERGEUnits::separatorAlways)));
    updateBondActionState();
}

void OptionsDialog::updateBondActionState()
{
    const bool available = walletModel != nullptr;
    bool canUnbondAny = false;
    for (int row = 0; row < bondTable->rowCount(); ++row) {
        if (bondTable->item(row, 0)->data(Qt::UserRole + 2).toBool()) {
            canUnbondAny = true;
            break;
        }
    }
    unbondSelectedButton->setEnabled(
        available && !bondTable->selectionModel()->selectedRows().isEmpty());
    unbondAllButton->setEnabled(available && canUnbondAny);
    refreshBondsButton->setEnabled(available);
}

void OptionsDialog::unbondSelected()
{
    unbondRows(false);
}

void OptionsDialog::unbondAll()
{
    unbondRows(true);
}

void OptionsDialog::unbondRows(bool all)
{
    if (!walletModel) return;
    QModelIndexList rows;
    if (all) {
        for (int row = 0; row < bondTable->rowCount(); ++row) {
            if (bondTable->item(row, 0)->data(Qt::UserRole + 2).toBool()) {
                rows.push_back(bondTable->model()->index(row, 0));
            }
        }
    } else {
        rows = bondTable->selectionModel()->selectedRows();
    }
    if (rows.isEmpty()) return;

    struct SelectedBond {
        uint256 txid;
        uint32_t vout;
    };
    std::vector<SelectedBond> selectedBonds;
    selectedBonds.reserve(rows.size());
    CAmount total = 0;
    const std::vector<interfaces::WalletStakeBond> bonds =
        walletModel->wallet().getStakeBonds();
    for (const QModelIndex& index : rows) {
        const uint256 txid = uint256S(bondTable->item(index.row(), 0)
            ->data(Qt::UserRole).toString().toStdString());
        const QString txidText = QString::fromStdString(txid.GetHex());
        const uint32_t vout = static_cast<uint32_t>(
            bondTable->item(index.row(), 0)->data(Qt::UserRole + 1).toULongLong());
        for (const interfaces::WalletStakeBond& bond : bonds) {
            if (QString::fromStdString(bond.txid.GetHex()) == txidText &&
                bond.vout == vout) {
                total += bond.amount;
                break;
            }
        }
        selectedBonds.push_back(SelectedBond{txid, vout});
    }
    const int displayUnit = walletModel->getOptionsModel()->getDisplayUnit();
    const QString amount = VERGEUnits::formatWithUnit(
        displayUnit, total, false, VERGEUnits::separatorAlways);
    const uint32_t unbondingBlocks =
        walletModel->wallet().getStakeUnbondingBlocks();
    QString confirmation = tr("Begin unbonding %1 complete bond(s) totaling %2? The principal "
                              "will remain locked for %3 accepted blocks, and transaction "
                              "fees require separate available funds.")
        .arg(selectedBonds.size()).arg(amount)
        .arg(QLocale().toString(static_cast<qulonglong>(unbondingBlocks)));
    if (all) {
        confirmation += tr(" Automatic staking will be disabled to prevent replacement bonds.");
    }
    const QMessageBox::StandardButton choice = QMessageBox::warning(
        this, all ? tr("Unbond all stake") : tr("Unbond selected stake"),
        confirmation,
        QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
    if (choice != QMessageBox::Yes) return;

    WalletModel::UnlockContext unlock(walletModel->requestUnlock());
    if (!unlock.isValid()) return;

    if (all) {
        if (!walletModel->wallet().setStakingPolicy(
                false, walletModel->wallet().getStakingReserveBalance())) {
            QMessageBox::critical(this, tr("Staking settings"),
                                  tr("Automatic staking could not be disabled."));
            return;
        }
        ui->enableStaking->setChecked(false);
        initialStakingEnabled = false;
    }

    int completed = 0;
    QStringList errors;
    for (const SelectedBond& bond : selectedBonds) {
        interfaces::WalletUnbond result;
        std::string error;
        if (walletModel->wallet().unbondStake(
                bond.txid, bond.vout, result, error)) {
            ++completed;
        } else {
            errors.push_back(QStringLiteral("%1:%2 - %3")
                .arg(QString::fromStdString(bond.txid.GetHex()))
                .arg(bond.vout)
                .arg(QString::fromStdString(error)));
        }
    }
    refreshStakeBonds();

    if (completed > 0) {
        QMessageBox::information(
            this, tr("Unbonding started"),
            tr("%1 unbond transaction(s) were submitted. The withdrawal lock "
               "is %2 accepted blocks after each transaction confirms.")
                .arg(completed).arg(QLocale().toString(
                    static_cast<qulonglong>(unbondingBlocks))));
    }
    if (!errors.isEmpty()) {
        QMessageBox::critical(
            this, tr("Unbonding error"),
            tr("Some bonds could not be unbonded:\n%1")
                .arg(errors.join(QStringLiteral("\n"))));
    }
}

void OptionsDialog::setModel(OptionsModel *_model)
{
    this->model = _model;

    if(_model)
    {
        /* check if client restart is needed and show persistent message */
        if (_model->isRestartRequired())
            showRestartWarning(true);

        QString strLabel = _model->getOverriddenByCommandLine();
        if (strLabel.isEmpty())
            strLabel = tr("none");
        ui->overriddenByCommandLineLabel->setText(strLabel);

        mapper->setModel(_model);
        setMapper();
        mapper->toFirst();

        updateDefaultProxyNets();
    }

    /* warn when one of the following settings changes by user action (placed here so init via mapper doesn't trigger them) */

    /* Main */
    connect(ui->prune, SIGNAL(clicked(bool)), this, SLOT(showRestartWarning()));
    connect(ui->prune, SIGNAL(clicked(bool)), this, SLOT(togglePruneWarning(bool)));
    connect(ui->pruneSize, SIGNAL(valueChanged(int)), this, SLOT(showRestartWarning()));
    connect(ui->databaseCache, SIGNAL(valueChanged(int)), this, SLOT(showRestartWarning()));
    connect(ui->threadsScriptVerif, SIGNAL(valueChanged(int)), this, SLOT(showRestartWarning()));
    /* Wallet */
    connect(ui->spendZeroConfChange, SIGNAL(clicked(bool)), this, SLOT(showRestartWarning()));
    /* Network */
    connect(ui->allowIncoming, SIGNAL(clicked(bool)), this, SLOT(showRestartWarning()));
    connect(ui->connectSocks, SIGNAL(clicked(bool)), this, SLOT(showRestartWarning()));
    connect(ui->connectSocksTor, SIGNAL(clicked(bool)), this, SLOT(showRestartWarning()));
    /* Display */
    connect(ui->lang, SIGNAL(valueChanged()), this, SLOT(showRestartWarning()));
    connect(ui->thirdPartyTxUrls, SIGNAL(textChanged(const QString &)), this, SLOT(showRestartWarning()));
}

void OptionsDialog::setMapper()
{
    /* Main */
    mapper->addMapping(ui->vergeAtStartup, OptionsModel::StartAtStartup);
    mapper->addMapping(ui->threadsScriptVerif, OptionsModel::ThreadsScriptVerif);
    mapper->addMapping(ui->databaseCache, OptionsModel::DatabaseCache);
    mapper->addMapping(ui->prune, OptionsModel::Prune);
    mapper->addMapping(ui->pruneSize, OptionsModel::PruneSize);

    /* Wallet */
    mapper->addMapping(ui->spendZeroConfChange, OptionsModel::SpendZeroConfChange);
    mapper->addMapping(ui->coinControlFeatures, OptionsModel::CoinControlFeatures);

    /* Network */
    mapper->addMapping(ui->mapPortUpnp, OptionsModel::MapPortUPnP);
    mapper->addMapping(ui->allowIncoming, OptionsModel::Listen);

    mapper->addMapping(ui->connectSocks, OptionsModel::ProxyUse);
    mapper->addMapping(ui->proxyIp, OptionsModel::ProxyIP);
    mapper->addMapping(ui->proxyPort, OptionsModel::ProxyPort);

    mapper->addMapping(ui->connectSocksTor, OptionsModel::ProxyUseTor);
    mapper->addMapping(ui->proxyIpTor, OptionsModel::ProxyIPTor);
    mapper->addMapping(ui->proxyPortTor, OptionsModel::ProxyPortTor);

    /* Window */
#ifndef Q_OS_MAC
    mapper->addMapping(ui->hideTrayIcon, OptionsModel::HideTrayIcon);
    mapper->addMapping(ui->minimizeToTray, OptionsModel::MinimizeToTray);
    mapper->addMapping(ui->minimizeOnClose, OptionsModel::MinimizeOnClose);
#endif

    /* Display */
    mapper->addMapping(ui->lang, OptionsModel::Language);
    mapper->addMapping(ui->unit, OptionsModel::DisplayUnit);
    mapper->addMapping(ui->thirdPartyTxUrls, OptionsModel::ThirdPartyTxUrls);
}

void OptionsDialog::setOkButtonState(bool fState)
{
    ui->okButton->setEnabled(fState);
}

void OptionsDialog::on_resetButton_clicked()
{
    if(model)
    {
        // confirmation dialog
        QMessageBox::StandardButton btnRetVal = QMessageBox::question(this, tr("Confirm options reset"),
            tr("Client restart required to activate changes.") + "<br><br>" + tr("Client will be shut down. Do you want to proceed?"),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);

        if(btnRetVal == QMessageBox::Cancel)
            return;

        /* reset all options and close GUI */
        model->Reset();
        QApplication::quit();
    }
}

void OptionsDialog::on_openVERGEConfButton_clicked()
{
    /* explain the purpose of the config file */
    QMessageBox::information(this, tr("Configuration options"),
        tr("The configuration file is used to specify advanced user options which override GUI settings. "
           "Additionally, any command-line options will override this configuration file."));

    /* show an error if there was some problem opening the file */
    if (!GUIUtil::openVERGEConf())
        QMessageBox::critical(this, tr("Error"), tr("The configuration file could not be opened."));
}

void OptionsDialog::on_okButton_clicked()
{
    if (walletModel) {
        if (!ui->stakingReserveBalance->validate()) return;
        const CAmount reserve = ui->stakingReserveBalance->value();
        const bool enabled = ui->enableStaking->isChecked();
        if (enabled && (!initialStakingEnabled ||
                        reserve < initialStakingReserve)) {
            const QString amount = VERGEUnits::formatWithUnit(
                VERGEUnits::XVG, reserve, false,
                VERGEUnits::separatorAlways);
            const QMessageBox::StandardButton choice = QMessageBox::question(
                this, tr("Enable automatic staking"),
                tr("The wallet may create an on-chain bond from mature "
                   "spendable funds above the amount kept available (%1). "
                   "Existing bonds will not be resized. Continue?").arg(amount),
                QMessageBox::Yes | QMessageBox::Cancel,
                QMessageBox::Cancel);
            if (choice != QMessageBox::Yes) return;
        }
        if (!walletModel->wallet().setStakingPolicy(
                enabled, reserve)) {
            QMessageBox::critical(this, tr("Staking settings"),
                                  tr("The staking settings could not be saved."));
            return;
        }
    }
    mapper->submit();
    accept();
    updateDefaultProxyNets();
}

void OptionsDialog::closeEvent(QCloseEvent *event)
{
    // The custom title-bar close button should save just like the OK button.
    on_okButton_clicked();
    if (result() == QDialog::Accepted) {
        event->accept();
    } else {
        event->ignore();
    }
}

void OptionsDialog::on_cancelButton_clicked()
{
    reject();
}

void OptionsDialog::on_hideTrayIcon_stateChanged(int fState)
{
    if(fState)
    {
        ui->minimizeToTray->setChecked(false);
        ui->minimizeToTray->setEnabled(false);
    }
    else
    {
        ui->minimizeToTray->setEnabled(true);
    }
}

void OptionsDialog::togglePruneWarning(bool enabled)
{
    ui->pruneWarning->setVisible(!ui->pruneWarning->isVisible());
}

void OptionsDialog::showRestartWarning(bool fPersistent)
{
    ui->statusLabel->setProperty("error", true);
    WalletTheme::polish(ui->statusLabel);

    if(fPersistent)
    {
        ui->statusLabel->setText(tr("Client restart required to activate changes."));
    }
    else
    {
        ui->statusLabel->setText(tr("This change would require a client restart."));
        // clear non-persistent status label after 10 seconds
        // Todo: should perhaps be a class attribute, if we extend the use of statusLabel
        QTimer::singleShot(10000, this, SLOT(clearStatusLabel()));
    }
}

void OptionsDialog::clearStatusLabel()
{
    ui->statusLabel->clear();
    if (model && model->isRestartRequired()) {
        showRestartWarning(true);
    }
}

void OptionsDialog::updateProxyValidationState()
{
    QValidatedLineEdit *pUiProxyIp = ui->proxyIp;
    QValidatedLineEdit *otherProxyWidget = (pUiProxyIp == ui->proxyIpTor) ? ui->proxyIp : ui->proxyIpTor;
    if (pUiProxyIp->isValid() && (!ui->proxyPort->isEnabled() || ui->proxyPort->text().toInt() > 0) && (!ui->proxyPortTor->isEnabled() || ui->proxyPortTor->text().toInt() > 0))
    {
        setOkButtonState(otherProxyWidget->isValid()); //only enable ok button if both proxys are valid
        clearStatusLabel();
    }
    else
    {
        setOkButtonState(false);
        ui->statusLabel->setProperty("error", true);
        WalletTheme::polish(ui->statusLabel);
        ui->statusLabel->setText(tr("The supplied proxy address is invalid."));
    }
}

void OptionsDialog::updateDefaultProxyNets()
{
    proxyType proxy;
    std::string strProxy;
    QString strDefaultProxyGUI;

    model->node().getProxy(NET_IPV4, proxy);
    strProxy = proxy.proxy.ToStringIP() + ":" + proxy.proxy.ToStringPort();
    strDefaultProxyGUI = ui->proxyIp->text() + ":" + ui->proxyPort->text();
    (strProxy == strDefaultProxyGUI.toStdString()) ? ui->proxyReachIPv4->setChecked(true) : ui->proxyReachIPv4->setChecked(false);

    model->node().getProxy(NET_IPV6, proxy);
    strProxy = proxy.proxy.ToStringIP() + ":" + proxy.proxy.ToStringPort();
    strDefaultProxyGUI = ui->proxyIp->text() + ":" + ui->proxyPort->text();
    (strProxy == strDefaultProxyGUI.toStdString()) ? ui->proxyReachIPv6->setChecked(true) : ui->proxyReachIPv6->setChecked(false);

    model->node().getProxy(NET_TOR, proxy);
    strProxy = proxy.proxy.ToStringIP() + ":" + proxy.proxy.ToStringPort();
    strDefaultProxyGUI = ui->proxyIp->text() + ":" + ui->proxyPort->text();
    (strProxy == strDefaultProxyGUI.toStdString()) ? ui->proxyReachTor->setChecked(true) : ui->proxyReachTor->setChecked(false);
	
	model->node().getProxy(NET_I2P, proxy);
    strProxy = proxy.proxy.ToStringIP() + ":" + proxy.proxy.ToStringPort();
    strDefaultProxyGUI = ui->proxyIp->text() + ":" + ui->proxyPort->text();
    (strProxy == strDefaultProxyGUI.toStdString()) ? ui->proxyReachI2p->setChecked(true) : ui->proxyReachI2p->setChecked(false);
}

ProxyAddressValidator::ProxyAddressValidator(QObject *parent) :
QValidator(parent)
{
}

QValidator::State ProxyAddressValidator::validate(QString &input, int &pos) const
{
    Q_UNUSED(pos);
    // Validate the proxy
    CService serv(LookupNumeric(input.toStdString().c_str(), DEFAULT_GUI_PROXY_PORT));
    proxyType addrProxy = proxyType(serv, true);
    if (addrProxy.IsValid())
        return QValidator::Acceptable;

    return QValidator::Invalid;
}
