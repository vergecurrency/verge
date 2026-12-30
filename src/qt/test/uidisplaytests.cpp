// Copyright (c) 2026 Verge
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#if defined(HAVE_CONFIG_H)
#include <config/verge-config.h>
#endif

#include <qt/test/uidisplaytests.h>
#include <qt/guiutil.h>
#include <qt/clientmodel.h>
#include <qt/networkstyle.h>
#include <qt/vergegui.h>
#include <qt/sendcoinsdialog.h>
#include <qt/sendcoinsentry.h>
#include <qt/coincontroldialog.h>
#include <qt/optionsdialog.h>
#include <qt/transactiontablemodel.h>
#include <qt/wallettheme.h>
#include <qt/splashscreen.h>
#include <qt/modaloverlay.h>
#include <qt/rpcconsole.h>
#include <qt/trafficgraphwidget.h>

#include <qt/numerictablewidgetitem.h>
#include <qt/transactionstatusdelegate.h>
#include <qt/overviewpage.h>
#include <qt/optionsmodel.h>
#include <qt/platformstyle.h>
#include <qt/vergeunits.h>
#include <qt/walletmodel.h>
#include <qt/addresstablemodel.h>
#include <qt/addressbookpage.h>
#include <qt/receivecoinsdialog.h>
#include <qt/receiverequestdialog.h>
#include <qt/stealthpqreceiver.h>
#include <wallet/stealthpq.h>
#include <script/sign.h>
#include <qt/recentrequeststablemodel.h>
#include <qt/vergeamountfield.h>
#include <qt/sendmessagesentry.h>
#include <qt/messagemodel.h>
#include <qt/chatkeyqr.h>
#include <qt/third_party/bc-ur/bytewords.hpp>
#include <qt/third_party/bc-ur/cbor-lite.hpp>
#include <qt/third_party/bc-ur/ur-decoder.hpp>
#include <qt/third_party/bc-ur/ur-encoder.hpp>
#include <qt/third_party/bc-ur/xoshiro256.hpp>
#include <interfaces/node.h>
#include <interfaces/wallet.h>
#include <chainparams.h>
#include <base58.h>
#include <key_io.h>
#include <pos/pqcrypto.h>
#include <primitives/block.h>
#include <script/pq.h>
#include <smsg/smessage.h>
#include <validation.h>
#include <clientversion.h>
#include <streams.h>
#include <test/setup_common.h>
#include <wallet/wallet.h>
#include <wallet/coincontrol.h>
#include <wallet/mnemonic.h>

#include <QHeaderView>
#include <QImage>
#include <QStandardItemModel>
#include <QTableWidget>
#include <QTableView>
#include <QTest>
#include <QLabel>
#include <QPushButton>
#include <QApplication>
#include <QMessageBox>
#include <QTimer>
#include <QComboBox>
#include <QCheckBox>
#include <QFileDialog>
#include <QTemporaryDir>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTextEdit>
#include <QPlainTextEdit>
#include <QClipboard>
#include <QLineEdit>
#include <QInputDialog>
#include <QListView>
#include <QSignalSpy>
#include <QToolBar>
#include <QToolButton>
#include <QTabWidget>
#include <QSettings>
#include <QFrame>
#include <QRadioButton>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QVBoxLayout>
#include <QStandardItemModel>

#include <algorithm>
#include <limits>
#include <memory>
#include <cmath>

namespace {
struct WalletDatabaseCleanup {
    std::shared_ptr<CWallet>& wallet;
    ~WalletDatabaseCleanup()
    {
        if (wallet) wallet->GetDBHandle().Flush(true);
    }
};

struct RestoreTheme {
    QString id{WalletTheme::currentId()};
    QVariant saved{QSettings().value("uiTheme")};
    ~RestoreTheme()
    {
        WalletTheme::setTheme(id);
        if (saved.isValid()) QSettings().setValue("uiTheme", saved);
        else QSettings().remove("uiTheme");
    }
};

double Contrast(const QColor& first, const QColor& second)
{
    const auto luminance = [](const QColor& c) {
        const auto channel = [](double value) {
            return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * channel(c.redF()) + 0.7152 * channel(c.greenF()) + 0.0722 * channel(c.blueF());
    };
    const double a = luminance(first), b = luminance(second);
    return (std::max(a, b) + 0.05) / (std::min(a, b) + 0.05);
}
}

void UIDisplayTests::mnemonicHistoryFilter()
{
    const std::string commands[] = {
        "importmnemonic \"public test phrase\" '{\"range\":[0,1]}'",
        "IMPORTMNEMONIC(\"public test phrase\")",
        "help(importmnemonic(\"public test phrase\"))",
        "setpqhdseed \"public test phrase\"",
        "sendtostealthpqaddress vergespqmainExample 10",
        "help(SENDTOSTEALTHPQADDRESS(vergespqmainExample,10))",
    };
    const std::string expected[] = {
        "importmnemonic(\xe2\x80\xa6)", "IMPORTMNEMONIC(\xe2\x80\xa6)",
        "help(importmnemonic(\xe2\x80\xa6))",
        "setpqhdseed(\xe2\x80\xa6)",
        "sendtostealthpqaddress(\xe2\x80\xa6)",
        "help(SENDTOSTEALTHPQADDRESS(\xe2\x80\xa6))",
    };
    for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); ++i) {
        std::string result, filtered;
        QVERIFY(RPCConsole::RPCParseCommandLine(nullptr, result, commands[i], false, &filtered));
        QCOMPARE(filtered, expected[i]);
        QVERIFY(filtered.find("public test phrase") == std::string::npos);
        QVERIFY(filtered.find("vergespqmainExample") == std::string::npos);
    }
}

void UIDisplayTests::chatkeyQRTransport()
{
    // Published BC-UR vectors, not just our own encoder/decoder round trip.
    const ur::ByteVector bytewords{0, 1, 2, 128, 255};
    QCOMPARE(QString::fromStdString(ur::Bytewords::encode(ur::Bytewords::style::minimal, bytewords)),
             QStringLiteral("aeadaolazmjendeoti"));
    ur::ByteVector cbor;
    CborLite::encodeBytes(cbor, ur::Xoshiro256("Wolf").next_data(50));
    const std::string single = ur::UREncoder::encode(ur::UR("bytes", cbor));
    QCOMPARE(QString::fromStdString(single), QStringLiteral(
        "ur:bytes/hdeymejtswhhylkepmykhhtsytsnoyoyaxaedsuttydmmhhpktpmsrjtgwdpfnsboxgwlbaawzuefywkdplrsrjynbvygabwjldapfcsdwkbrkch"));
    QVERIFY(ur::URDecoder::decode(single).cbor() == cbor);
    cbor.clear();
    CborLite::encodeBytes(cbor, ur::Xoshiro256("Wolf").next_data(256));
    ur::UREncoder encoder(ur::UR("bytes", cbor), 30);
    std::vector<std::string> parts;
    for (int i = 0; i < 20; ++i) parts.push_back(encoder.next_part());
    QCOMPARE(QString::fromStdString(parts[0]), QStringLiteral(
        "ur:bytes/1-9/lpadascfadaxcywenbpljkhdcahkadaemejtswhhylkepmykhhtsytsnoyoyaxaedsuttydmmhhpktpmsrjtdkgslpgh"));
    QCOMPARE(QString::fromStdString(parts[11]), QStringLiteral(
        "ur:bytes/12-9/lpbnascfadaxcywenbpljkhdcarllaluzmdmgstospeyiefmwejlwtpedamktksrvlcygmzemovovllarodtmtbnptrs"));
    ur::URDecoder decoder;
    QVERIFY(!decoder.receive_part("not a UR"));
    // Discard a systematic part, reverse the remainder, and repeat each frame.
    for (int i = int(parts.size()) - 1; i >= 1 && !decoder.is_complete(); --i) {
        decoder.receive_part(parts[i]);
        decoder.receive_part(parts[i]);
    }
    QVERIFY(decoder.is_success());
    QCOMPARE(QString::fromStdString(decoder.result_ur().type()), QStringLiteral("bytes"));
    QVERIFY(decoder.result_ur().cbor() == cbor);
}

void UIDisplayTests::pqChatkeyEntry()
{
    if (!smsg::PQMessagingAvailable()) QSKIP("PQ messaging backend is unavailable");
    const std::string network = Params().NetworkIDString();
    BasicTestingSetup setup(CBaseChainParams::REGTEST);
    struct Restore {
        std::string network;
        std::shared_ptr<CWallet> wallet;
        ~Restore() { smsgModule.pwallet = wallet; SelectParams(network); }
    } restore{network, smsgModule.pwallet};
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const fs::path directory = fs::path(temporary.path().toStdString()) / "wallet";
    fs::create_directories(directory);
    auto wallet = std::make_shared<CWallet>("pq-chatkey-ui-test", WalletDatabase::Create(directory));
    WalletDatabaseCleanup cleanup{wallet};
    bool first_run = false;
    QVERIFY(wallet->LoadWallet(first_run) == DBErrors::LOAD_OK);
    QVERIFY(wallet->SetMaxVersion(FEATURE_LATEST));
    CPubKey routing_key;
    {
        LOCK(wallet->cs_wallet);
        WalletBatch batch(wallet->GetDBHandle());
        routing_key = wallet->GenerateNewKey(batch);
    }
    QVERIFY(routing_key.IsValid());
    QVERIFY(wallet->GenerateSmsgPQKey(routing_key.GetID()));
    smsgModule.pwallet = wallet;
    const QString address = QString::fromStdString(CBitcoinAddress(routing_key.GetID()).ToString());
    std::string exported;
    QCOMPARE(smsgModule.GetLocalPublicKey(address.toStdString(), exported), smsg::SMSG_NO_ERROR);
    const QString chatkey = QString::fromStdString(exported);
    QVERIFY(chatkey.startsWith("QXchat1"));
    QVERIFY(chatkey.size() > 4000);
    // A locked model avoids opening a message database; input validation needs only public keys.
    QVERIFY(wallet->EncryptWallet(SecureString{"pq-chatkey-ui-test"}));
    QVERIFY(wallet->IsLocked());
    auto node = interfaces::MakeNode();
    OptionsModel options(*node);
    std::unique_ptr<const PlatformStyle> style(PlatformStyle::instantiate("other"));
    WalletModel wallet_model(interfaces::MakeWallet(wallet), *node, style.get(), &options);
    MessageModel model(&wallet_model);
    SendMessagesEntry entry;
    entry.setModel(&model);
    auto* field = entry.findChild<QLineEdit*>("sendTo");
    auto* message = entry.findChild<QPlainTextEdit*>("messageText");
    QVERIFY(field && message);
    QVERIFY(!entry.findChild<QLineEdit*>("publicKey"));
    QVERIFY(field->maxLength() >= chatkey.size());
    message->setPlainText("PQ chatkey paste regression");

    QApplication::clipboard()->setText(chatkey);
    field->setFocus();
    QTest::keyClick(field, Qt::Key_V, Qt::ControlModifier);
    QCOMPARE(field->text(), chatkey);
    QVERIFY(entry.validate());
    QCOMPARE(entry.getValue().address, address);
    QCOMPARE(entry.getValue().pubkey, chatkey);

    entry.clear();
    QApplication::clipboard()->setText("  " + chatkey + "\n");
    QVERIFY(QMetaObject::invokeMethod(&entry, "on_pasteButton_clicked", Qt::DirectConnection));
    QCOMPARE(field->text(), chatkey);
    message->setPlainText("PQ chatkey paste regression");
    QVERIFY(entry.validate());

    const QString legacy = "oSGb3UJ1qtgTNHGHBVMmhqNCjsWBvYU6hk-287nyG5ZwqJTKA2r4EPCiNFymhoVsrEkSUGxysH4QiSgM";
    field->setText(legacy);
    QCOMPARE(field->text(), legacy);
    QVERIFY(!entry.validate());
    QVERIFY(entry.validationError().contains("Legacy chatkeys"));

    smsg::PQMessagingPublicKey decoded;
    QVERIFY(smsg::DecodePQChatKey(exported, decoded));
    decoded.network = Params().GetConsensus().nPoSNetworkId + 1;
    field->setText(QString::fromStdString(smsg::EncodePQChatKey(decoded)));
    QVERIFY(!entry.validate());
    QVERIFY(entry.validationError().contains("different network"));

    QString damaged = chatkey;
    damaged[150] = damaged[150] == QLatin1Char('A') ? QLatin1Char('B') : QLatin1Char('A');
    field->setText(damaged);
    QVERIFY(!entry.validate());
    CKey other;
    other.MakeNewKey(true);
    const QString other_address = QString::fromStdString(CBitcoinAddress(other.GetPubKey().GetID()).ToString());
    field->setText(other_address + '-' + chatkey);
    QVERIFY(!entry.validate());
    QVERIFY(entry.validationError().contains("does not match"));

    SendMessagesRecipient recipient;
    recipient.address = address;
    recipient.pubkey = chatkey;
    recipient.label = "PQ messaging";
    recipient.message = "Restored recipient";
    entry.setValue(recipient);
    QCOMPARE(field->text(), chatkey);
    QCOMPARE(field->cursorPosition(), 0);
    QVERIFY(entry.validate());
    QCOMPARE(entry.getValue().label, recipient.label);
    QCOMPARE(entry.getValue().message, recipient.message);
    field->setText(other_address);
    QVERIFY(!entry.validate());
    QVERIFY(entry.getValue().pubkey.isEmpty());
    field->setText(address);
    QVERIFY(QMetaObject::invokeMethod(&entry, "on_sendTo_editingFinished", Qt::DirectConnection));
    QCOMPARE(field->text(), chatkey);
    QVERIFY(entry.validate());

    ReceiveRequestDialog share;
    share.setModel(&wallet_model);
    share.setInfo(SendCoinsRecipient(address, "PQ chatkey", 0, QString()), ReceiveRequestDialog::ChatkeyRequest);
    QVERIFY(QMetaObject::invokeMethod(&share, "on_btnCopyAddress_clicked", Qt::DirectConnection));
    QCOMPARE(QApplication::clipboard()->text(), chatkey);

#ifndef USE_QRCODE
    QVERIFY2(qEnvironmentVariable("VERGE_QT_TEST_QR_OUTPUT").isEmpty(),
             "Chatkey QR export requires QR support; configure with --with-qrencode");
#endif
#ifdef USE_QRCODE
    QVERIFY(QMetaObject::invokeMethod(&share, "on_btnCopyURI_clicked", Qt::DirectConnection));
    const QString chat_uri = QApplication::clipboard()->text();
    ChatkeyQR animation;
    QString error;
    QVERIFY2(animation.setURI(chat_uri, error), qPrintable(error));
    QVERIFY(animation.frameCount() > 2);
    QVERIFY(animation.frameCount() <= ChatkeyQR::MAX_FRAMES);
    ur::URDecoder uri_decoder;
    for (int i = animation.frameCount() - 1; i >= 1 && !uri_decoder.is_complete(); --i) {
        uri_decoder.receive_part(animation.framePayload(i).toStdString());
    }
    QVERIFY(uri_decoder.is_success());
    ur::ByteVector uri_bytes;
    auto cbor_first = uri_decoder.result_ur().cbor().begin();
    const auto cbor_end = uri_decoder.result_ur().cbor().end();
    CborLite::decodeBytes(cbor_first, cbor_end, uri_bytes);
    QVERIFY(cbor_first == cbor_end);
    QCOMPARE(QByteArray(reinterpret_cast<const char*>(uri_bytes.data()), int(uri_bytes.size())), chat_uri.toUtf8());
    QVERIFY(animation.frameImage(-1).isNull());
    QVERIFY(animation.frameImage(animation.frameCount()).isNull());
    QVERIFY(animation.frameImage(0, 0).isNull());
    const QImage marked = animation.frameImage(0);
    QVERIFY(!marked.isNull());
    for (int y = 0; y < marked.height(); ++y) {
        for (int x = 0; x < marked.width(); ++x) {
            if (x < 24 || y < 24 || x >= marked.width() - 24 || y >= marked.height() - 24) {
                QCOMPARE(marked.pixel(x, y), qRgb(255, 255, 255));
            }
        }
    }

    const QString file = temporary.path() + "/chatkey-v.gif";
    QVERIFY2(animation.saveGIF(file, error), qPrintable(error));
    QImageReader reader(file, "gif");
    QVERIFY(reader.supportsAnimation());
    QCOMPARE(reader.imageCount(), animation.frameCount());
    QCOMPARE(reader.loopCount(), -1);
    for (int i = 0; i < animation.frameCount(); ++i) {
        const QImage frame = reader.read();
        QVERIFY2(!frame.isNull(), qPrintable(reader.errorString()));
        QCOMPARE(frame.convertToFormat(QImage::Format_RGB32), animation.frameImage(i));
        QCOMPARE(reader.nextImageDelay(), ChatkeyQR::FRAME_INTERVAL_MS);
    }
    QVERIFY(!animation.saveGIF(temporary.path() + "/missing/chatkey.gif", error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!QFileInfo::exists(temporary.path() + "/missing/chatkey.gif"));
    // Unicode paths and replacing an existing file use the same atomic writer.
    const QString unicode_file = temporary.path() + QString::fromUtf8("/chatkey-\xc3\xa9.gif");
    QVERIFY(animation.saveGIF(unicode_file, error));
    QVERIFY(animation.saveGIF(unicode_file, error));
    ChatkeyQR invalid;
    QVERIFY(!invalid.setURI(QStringLiteral("verge:bad?chatkey=not-a-key"), error));
    QVERIFY(!invalid.setURI(chat_uri + QString(ChatkeyQR::MAX_PAYLOAD_BYTES, QLatin1Char('x')), error));
    QCOMPARE(invalid.frameCount(), 0);
    QVERIFY(!invalid.saveGIF(temporary.path() + "/empty.gif", error));

    QRImageWidget* animated_widget = share.findChild<QRImageWidget*>("ReceiveRequestQRCode");
    QVERIFY(animated_widget && animated_widget->isAnimated());
    QTimer* frame_timer = animated_widget->findChild<QTimer*>("ChatkeyQRFrameTimer");
    QVERIFY(frame_timer && !frame_timer->isActive());
    share.resize(600, 720);
    share.show();
    QCoreApplication::processEvents();
    QVERIFY(frame_timer->isActive());
    QToolButton* pause = share.findChild<QToolButton*>("ChatkeyQRPause");
    QVERIFY(!share.findChild<QCheckBox*>("ChatkeyQRBrand"));
    QLabel* counter = share.findChild<QLabel*>("ChatkeyQRFrameCounter");
    QVERIFY(pause && counter);
    const QString initial_counter = counter->text();
    QTRY_VERIFY(counter->text() != initial_counter);
    pause->click();
    QVERIFY(!frame_timer->isActive());
    const QImage paused_frame = animated_widget->exportImage();
    QTest::qWait(ChatkeyQR::FRAME_INTERVAL_MS + 30);
    QCOMPARE(animated_widget->exportImage(), paused_frame);
    animated_widget->copyImage();
    QCOMPARE(QApplication::clipboard()->text(), chat_uri);
    pause->click();
    QVERIFY(frame_timer->isActive());
    share.hide();
    QVERIFY(!frame_timer->isActive());
    share.show();
    QCoreApplication::processEvents();
    QVERIFY(frame_timer->isActive());

    QString qr_output = qEnvironmentVariable("VERGE_QT_TEST_QR_OUTPUT");
    if (qr_output.isEmpty()) {
        const QString screenshots = qEnvironmentVariable("VERGE_QT_TEST_SCREENSHOTS");
        if (!screenshots.isEmpty()) qr_output = screenshots + "/chatkey-qr";
    }
    if (!qr_output.isEmpty()) {
        QVERIFY(QDir().mkpath(qr_output));
        QVERIFY(animation.saveGIF(qr_output + "/chatkey-v.gif", error));
        QJsonArray frames;
        for (int i = 0; i < animation.frameCount(); ++i) {
            frames.push_back(animation.framePayload(i));
            for (int scale : {3, 4}) {
                const QString filename = QStringLiteral("/v-%1-%2.png").arg(scale).arg(i);
                QVERIFY(animation.frameImage(i, scale).save(qr_output + filename));
            }
        }
        QFile manifest(qr_output + "/manifest.json");
        QVERIFY(manifest.open(QIODevice::WriteOnly));
        const QJsonObject data{{"uri", chat_uri}, {"frames", frames}, {"interval_ms", ChatkeyQR::FRAME_INTERVAL_MS}};
        QVERIFY(manifest.write(QJsonDocument(data).toJson()) > 0);
        QVERIFY(share.grab().save(qr_output + "/dialog.png"));
    }
    share.setInfo(SendCoinsRecipient(address, "Payment", 0, QString()));
    QVERIFY(!animated_widget->isAnimated());
    QVERIFY(!frame_timer->isActive());
    QVERIFY(!animated_widget->exportImage().isNull());
    QVERIFY(share.findChild<QWidget*>("ChatkeyQRControls")->isHidden());
    share.close();
#endif

    entry.resize(729, 300);
    entry.show();
    QCoreApplication::processEvents();
    QVERIFY(field->geometry().bottom() < message->geometry().top());
    const QString screenshots = qEnvironmentVariable("VERGE_QT_TEST_SCREENSHOTS");
    if (!screenshots.isEmpty()) QVERIFY(entry.grab().save(screenshots + "/pq-chatkey-entry.png"));
    entry.clear();
    QVERIFY(entry.isClear());
}

void UIDisplayTests::pqChatkeyCreation_data()
{
    QTest::addColumn<int>("entrypoint");
    QTest::newRow("chat-address-book") << 0;
    QTest::newRow("receive-chatkey-button") << 1;
    QTest::newRow("legacy-receive-messaging") << 2;
}

void UIDisplayTests::pqChatkeyCreation()
{
    QFETCH(int, entrypoint);
    if (!smsg::PQMessagingAvailable()) QSKIP("PQ messaging backend is unavailable");
    const std::string network = Params().NetworkIDString();
    BasicTestingSetup setup(CBaseChainParams::MAIN);
    CBlockIndex genesis;
    struct Restore {
        std::string network;
        CBlockIndex* tip;
        std::shared_ptr<CWallet> wallet;
        std::vector<smsg::SecMsgAddress> addresses;
        smsg::SecMsgOptions options;
        bool native_dialogs;
        ~Restore()
        {
            smsgModule.pwallet = wallet;
            smsgModule.addresses = std::move(addresses);
            smsgModule.options = options;
            chainActive.SetTip(tip);
            SelectParams(network);
            QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, native_dialogs);
        }
    } restore{network, chainActive.Tip(), smsgModule.pwallet, smsgModule.addresses,
              smsgModule.options, QApplication::testAttribute(Qt::AA_DontUseNativeDialogs)};
    genesis.nHeight = 0;
    chainActive.SetTip(&genesis);
    QVERIFY(!Params().GetConsensus().ArePQRulesActive(1));
    smsgModule.addresses.clear();
    smsgModule.options.fNewAddressRecv = true;
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, true);
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const fs::path directory = fs::path(temporary.path().toStdString()) / "wallet";
    fs::create_directories(directory);
    auto wallet = std::make_shared<CWallet>("mainnet-chatkey-creation-test", WalletDatabase::Create(directory));
    WalletDatabaseCleanup cleanup{wallet};
    bool first_run = false;
    QVERIFY(wallet->LoadWallet(first_run) == DBErrors::LOAD_OK);
    QVERIFY(wallet->SetMaxVersion(FEATURE_LATEST));
    {
        LOCK(wallet->cs_wallet);
        WalletBatch batch(wallet->GetDBHandle());
        QVERIFY(wallet->GenerateNewKey(batch).IsValid());
    }
    const SecureString passphrase{"mainnet-chatkey-creation-test"};
    QVERIFY(wallet->EncryptWallet(passphrase));
    smsgModule.pwallet = wallet;
    auto node = interfaces::MakeNode();
    OptionsModel options(*node);
    std::unique_ptr<const PlatformStyle> style(PlatformStyle::instantiate("other"));
    WalletModel model(interfaces::MakeWallet(wallet), *node, style.get(), &options);
    QObject::connect(&model, &WalletModel::requireUnlock, [&]() { QVERIFY(wallet->Unlock(passphrase)); });
    AddressBookPage book(style.get(), AddressBookPage::ForEditing, AddressBookPage::ChatAddressesTab);
    book.setWalletModel(&model);
    ReceiveCoinsDialog receive(style.get());
    receive.setModel(&model);
    const QString backup = temporary.path() + "/messaging-backup.dat";
    bool unexpected = false;
    bool shared = false;
    int backup_prompts = 0;
    int ticks = 0;
    QTimer dialogs;
    dialogs.setInterval(10);
    QObject::connect(&dialogs, &QTimer::timeout, [&]() {
        QWidget* modal = QApplication::activeModalWidget();
        if (++ticks > 1000) {
            unexpected = true;
            if (auto* dialog = qobject_cast<QDialog*>(modal)) dialog->reject();
        } else if (auto* input = qobject_cast<QInputDialog*>(modal)) {
            input->setTextValue(QStringLiteral("Mainnet PQ chatkey"));
            input->accept();
        } else if (auto* question = qobject_cast<QMessageBox*>(modal)) {
            if (question->windowTitle() == "Back up PQ messaging keys" && question->button(QMessageBox::Save)) {
                ++backup_prompts;
                question->button(QMessageBox::Save)->click();
            } else {
                unexpected = true;
                qWarning() << "Unexpected chatkey creation dialog:" << question->text();
                question->accept();
            }
        } else if (auto* file = qobject_cast<QFileDialog*>(modal)) {
            if (QWidget* focused = file->focusWidget()) focused->clearFocus();
            file->selectFile(backup);
            static_cast<QDialog*>(file)->accept();
        } else if (auto* dialog = qobject_cast<QDialog*>(modal)) {
            if (dialog->windowTitle() == "Created chatkey") {
                auto* details = dialog->findChild<QTextEdit*>("ReceiveRequestDetails");
                shared = details && details->toPlainText().contains("QXchat1");
                dialog->accept();
            }
        }
    });
    dialogs.start();
    if (entrypoint == 0) {
        QVERIFY(QMetaObject::invokeMethod(&book, "on_newAddress_clicked", Qt::DirectConnection));
    } else if (entrypoint == 1) {
        QVERIFY(QMetaObject::invokeMethod(&receive, "on_createChatkeyButton_clicked", Qt::DirectConnection));
    } else {
        auto* types = receive.findChild<QComboBox*>("addressType");
        auto* messaging = receive.findChild<QCheckBox*>("allowMessaging");
        QVERIFY(types && messaging);
        types->setCurrentIndex(types->findText("Legacy"));
        QVERIFY(messaging->isEnabled());
        messaging->setChecked(true);
        QVERIFY(QMetaObject::invokeMethod(&receive, "on_receiveButton_clicked", Qt::DirectConnection));
        QCOMPARE(model.getRecentRequestsTableModel()->rowCount({}), 1);
    }
    dialogs.stop();
    QVERIFY(!unexpected);
    QCOMPARE(backup_prompts, 1);
    QVERIFY(QFileInfo::exists(backup));
    QVERIFY(wallet->IsLocked());
    // A full backup may prefill internal PQ keys; coin-address activation stays disabled.
    QVERIFY(!model.wallet().getBalances().pq_enabled);
    QCOMPARE(smsgModule.addresses.size(), size_t{1});
    const auto& local = smsgModule.addresses.front();
    QVERIFY(local.fReceiveEnabled);
    smsg::PQMessagingPublicKey key;
    QVERIFY(wallet->GetSmsgPQPublicKey(local.address, key));
    QCOMPARE(key.network, uint32_t{1});
    const std::string address = CBitcoinAddress(local.address).ToString();
    std::string chatkey;
    QCOMPARE(smsgModule.GetLocalPublicKey(address, chatkey, true), smsg::SMSG_NO_ERROR);
    QVERIFY(chatkey.compare(0, 7, "QXchat1") == 0);
    QCOMPARE(smsgModule.addresses.size(), size_t{1});
    if (entrypoint == 0) {
        const auto requests = book.findChildren<ReceiveRequestDialog*>();
        QCOMPARE(requests.size(), 1);
        auto* details = requests[0]->findChild<QTextEdit*>("ReceiveRequestDetails");
        QVERIFY(details && details->toPlainText().contains("QXchat1"));
        requests[0]->close();
    } else if (entrypoint == 1) {
        QVERIFY(shared);
    }
}

void UIDisplayTests::saveFileDefaultDirectory()
{
    QTemporaryDir application_directory;
    QVERIFY(application_directory.isValid());
    struct RestoreDirectory {
        QString previous{QDir::currentPath()};
        ~RestoreDirectory() { QDir::setCurrent(previous); }
    } restore;
    QVERIFY(QDir::setCurrent(application_directory.path()));
    QString expected = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QFileInfo documents(expected);
    if (expected.isEmpty() || !documents.isDir() || !documents.isWritable()) expected = QDir::homePath();
    QCOMPARE(GUIUtil::getDefaultSavePath(QString()), expected);
    for (const QString& filename : {QStringLiteral("wallet-pq-backup.dat"), QStringLiteral("wallet-pq-messaging.dat")}) {
        const QString path = GUIUtil::getDefaultSavePath(filename);
        QVERIFY(QDir::isAbsolutePath(path));
        QCOMPARE(QFileInfo(path).absolutePath(), QDir(expected).absolutePath());
        QCOMPARE(QFileInfo(path).fileName(), filename);
        QVERIFY(QFileInfo(path).absolutePath() != application_directory.path());
    }
    const QString explicit_path = application_directory.filePath("chosen-wallet.dat");
    QCOMPARE(GUIUtil::getDefaultSavePath(explicit_path), explicit_path);
}

void UIDisplayTests::pqReceiveFlow() try
{
    if (!pos::experimental::MLDSA44Available()) QSKIP("ML-DSA-44 is unavailable");
    const std::string network = Params().NetworkIDString();
    BasicTestingSetup setup(CBaseChainParams::REGTEST);
    CBlockIndex genesis;
    struct Restore {
        std::string network;
        CBlockIndex* tip;
        ~Restore() { chainActive.SetTip(tip); SelectParams(network); }
    } restore{network, chainActive.Tip()};
    SelectParams(CBaseChainParams::REGTEST);
    genesis.nHeight = 0;
    chainActive.SetTip(&genesis);
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const fs::path directory = fs::path(temporary.path().toStdString()) / "wallet";
    fs::create_directories(directory);
    auto wallet = std::make_shared<CWallet>("pq-receive-test", WalletDatabase::Create(directory));
    WalletDatabaseCleanup cleanup{wallet};
    bool first_run = false;
    QVERIFY(wallet->LoadWallet(first_run) == DBErrors::LOAD_OK);
    {
        // Keep this fixture classical to exercise migration to PQ receiving.
        LOCK(wallet->cs_wallet);
        WalletBatch batch(wallet->GetDBHandle());
        QVERIFY(wallet->GenerateNewKey(batch).IsValid());
    }
    auto node = interfaces::MakeNode();
    OptionsModel options(*node);
    std::unique_ptr<const PlatformStyle> style(PlatformStyle::instantiate("other"));
    WalletModel model(interfaces::MakeWallet(wallet), *node, style.get(), &options);
    ReceiveCoinsDialog page(style.get());
    page.setModel(&model);
    auto* types = page.findChild<QComboBox*>("addressType");
    auto* messaging = page.findChild<QCheckBox*>("allowMessaging");
    QVERIFY(types && messaging);
    const int pq = types->findText("Post-quantum (PQ)");
    const int legacy = types->findText("Legacy");
    const int stealth = types->findText("Stealth");
    const int stealth_pq = types->findText("StealthPQ");
    QVERIFY(pq >= 0 && legacy >= 0 && stealth >= 0 && stealth_pq >= 0);
    QCOMPARE(types->currentIndex(), pq);
    QVERIFY(!messaging->isEnabled());
    types->setCurrentIndex(legacy);
    QVERIFY(messaging->isEnabled());
    messaging->setChecked(true);
    types->setCurrentIndex(stealth);
    QVERIFY(!messaging->isEnabled());
    QVERIFY(!messaging->isChecked());
    types->setCurrentIndex(pq);

    // Direct callers cannot generate PQ receiving credentials on an inactive network.
    ScopedPoSBondRulesHeight activation(std::numeric_limits<int>::max());
    std::string address, error;
    QVERIFY(!model.wallet().createPQReceiveAddress("inactive", address, error));
    CAmount registration_fee = 0;
    QVERIFY(!model.wallet().prepareStealthPQProfile(registration_fee, error));
    QVERIFY(address.empty());
    QVERIFY(!wallet->HasPQKeys());
    QMetaObject::invokeMethod(&page, "updatePQAvailability", Qt::DirectConnection,
        Q_ARG(interfaces::WalletBalances, model.wallet().getBalances()));
    QVERIFY(types->currentIndex() != pq);
    QVERIFY(!(types->model()->flags(types->model()->index(pq, 0)) & Qt::ItemIsEnabled));
    QVERIFY(!(types->model()->flags(types->model()->index(stealth_pq, 0)) & Qt::ItemIsEnabled));
    activation.Set(1);
    QMetaObject::invokeMethod(&page, "updatePQAvailability", Qt::DirectConnection,
        Q_ARG(interfaces::WalletBalances, model.wallet().getBalances()));
    QCOMPARE(types->currentIndex(), pq);
    QVERIFY(types->model()->flags(types->model()->index(pq, 0)) & Qt::ItemIsEnabled);
    QVERIFY(types->model()->flags(types->model()->index(stealth_pq, 0)) & Qt::ItemIsEnabled);

    const SecureString passphrase{"pq-receive-test"};
    QVERIFY(wallet->EncryptWallet(passphrase));
    QVERIFY(wallet->IsLocked());
    QVERIFY(!model.wallet().createPQReceiveAddress("locked", address, error));
    QVERIFY(!model.wallet().prepareStealthPQProfile(registration_fee, error));
    QVERIFY(address.empty());
    QString reason;
    QVERIFY(model.getAddressTableModel()->addPQRow("cancel unlock", reason).isEmpty());
    QVERIFY(!wallet->HasPQKeys());
    QObject::connect(&model, &WalletModel::requireUnlock, [&wallet, &passphrase]() {
        QVERIFY(wallet->Unlock(passphrase));
    });
    auto* history = model.getRecentRequestsTableModel();
    QCOMPARE(history->rowCount({}), 0);

    QTimer dialogs;
    dialogs.setInterval(10);
    bool save = false;
    bool cancel_file = false;
    bool fail_backup = false;
    bool saw_backup_failure = false;
    bool unexpected = false;
    int ticks = 0;
    const QString backup = temporary.path() + "/pq-backup.dat";
    QObject::connect(&dialogs, &QTimer::timeout, [&]() {
        ++ticks;
        QWidget* modal = QApplication::activeModalWidget();
        if (ticks > 300) {
            unexpected = true;
            if (auto* dialog = qobject_cast<QDialog*>(modal)) dialog->reject();
        } else if (auto* question = qobject_cast<QMessageBox*>(modal)) {
            if (fail_backup && question->windowTitle() == "Backup failed") {
                saw_backup_failure = true;
                QVERIFY(question->text().contains("folder you can write to"));
                question->accept();
                return;
            }
            auto* button = question->button(save ? QMessageBox::Save : QMessageBox::Cancel);
            if (button) button->click();
            else {
                qWarning() << "Unexpected PQ receive dialog:" << question->windowTitle() << question->text();
                unexpected = true;
                question->accept();
            }
        } else if (auto* file = qobject_cast<QFileDialog*>(modal)) {
            if (cancel_file) file->reject();
            else {
                // Qt 6.4 selectFile() does not update a focused filename editor.
                if (QWidget* focused = file->focusWidget()) focused->clearFocus();
                const QString destination = fail_backup
                    ? QString::fromStdString((directory / "wallet.dat").string())
                    : backup;
                file->selectFile(destination);
                QCOMPARE(file->selectedFiles().size(), 1);
                QCOMPARE(QFileInfo(file->selectedFiles().front()).absoluteFilePath(),
                         QFileInfo(destination).absoluteFilePath());
                // The wallet backend, not the overwrite prompt, must reject a self-backup.
                file->setOption(QFileDialog::DontConfirmOverwrite, true);
                static_cast<QDialog*>(file)->accept();
            }
        }
    });
    dialogs.start();
    QVERIFY(QMetaObject::invokeMethod(&page, "on_receiveButton_clicked", Qt::DirectConnection));
    QVERIFY(!unexpected);
    QCOMPARE(history->rowCount({}), 0);
    QVERIFY(page.findChildren<ReceiveRequestDialog*>().isEmpty());
    QVERIFY(wallet->IsLocked());
    QVERIFY(wallet->HasPQKeys());

    save = true;
    cancel_file = true;
    ticks = 0;
    QVERIFY(QMetaObject::invokeMethod(&page, "on_receiveButton_clicked", Qt::DirectConnection));
    QVERIFY(!unexpected);
    QCOMPARE(history->rowCount({}), 0);
    QVERIFY(page.findChildren<ReceiveRequestDialog*>().isEmpty());
    cancel_file = false;
    fail_backup = true;
    ticks = 0;
    QVERIFY(QMetaObject::invokeMethod(&page, "on_receiveButton_clicked", Qt::DirectConnection));
    QVERIFY(!unexpected);
    QVERIFY(saw_backup_failure);
    QCOMPARE(history->rowCount({}), 0);
    QVERIFY(page.findChildren<ReceiveRequestDialog*>().isEmpty());
    QVERIFY(wallet->IsLocked());
    fail_backup = false;
    ticks = 0;
    page.findChild<VERGEAmountField*>("ReceiveAmountField")->setValue(123 * COIN);
    QVERIFY(QMetaObject::invokeMethod(&page, "on_receiveButton_clicked", Qt::DirectConnection));
    dialogs.stop();
    QVERIFY(!unexpected);
    QVERIFY(fs::exists(fs::path(backup.toStdString())));
    QVERIFY(wallet->IsLocked());
    QCOMPARE(history->rowCount({}), 1);
    const auto& recipient = history->entry(0).recipient;
    const auto destination = DecodeDestination(recipient.address.toStdString());
    QVERIFY(boost::get<PQKeyHash>(&destination));
    QVERIFY(wallet->HavePQKey(boost::get<PQKeyHash>(destination)));
    QCOMPARE(recipient.amount, CAmount(123 * COIN));
    QCOMPARE(model.getAddressTableModel()->purposeForAddress(recipient.address), QString("receive"));
    const auto requests = page.findChildren<ReceiveRequestDialog*>();
    QCOMPARE(requests.size(), 1);
    auto* details = requests[0]->findChild<QTextEdit*>("ReceiveRequestDetails");
    QVERIFY(details && details->toPlainText().contains(recipient.address));
    SendCoinsRecipient parsed;
    QVERIFY(GUIUtil::parseVERGEURI(GUIUtil::formatVERGEURI(recipient), &parsed));
    QCOMPARE(parsed.address, recipient.address);
    QCOMPARE(parsed.amount, recipient.amount);
#ifdef USE_QRCODE
    auto* qr = requests[0]->findChild<QRImageWidget*>("ReceiveRequestQRCode");
    QVERIFY(qr && !qr->exportImage().isNull());
#endif
    requests[0]->close();

    types->setCurrentIndex(stealth_pq);
    QVERIFY(!messaging->isEnabled());
    QVERIFY(!page.findChild<VERGEAmountField*>("ReceiveAmountField")->isEnabled());
    auto* create_code = page.findChild<QPushButton*>("ReceivePrimaryButton");
    QVERIFY(create_code);
    QCOMPARE(create_code->text(), QString("Manage StealthPQ codes"));
    bool saw_manager = false;
    QTimer::singleShot(0, [&] {
        auto* modal = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!modal) return;
        auto* code = modal->findChild<QPlainTextEdit*>("StealthPQReceivingCode");
        auto* copy = modal->findChild<QPushButton*>("StealthPQCopy");
        auto* create = modal->findChild<QPushButton*>("StealthPQRegister");
        auto* warning = modal->findChild<QLabel*>("StealthPQScanWarning");
        saw_manager = warning && warning->isHidden() && code && code->isReadOnly() && code->toPlainText().isEmpty() &&
            copy && !copy->isEnabled() && create && create->isEnabled();
        modal->reject();
    });
    create_code->click();
    QVERIFY(saw_manager);
    QVERIFY(model.wallet().listStealthPQCodes().empty());
    QCOMPARE(history->rowCount({}), 1);
    QVERIFY(wallet->IsLocked());

    // Reopen the encrypted backup with a receiving profile. The manager must
    // distinguish first unlock from a catch-up that could not reserve a scan.
    {
        pos::experimental::MLDSA44Key root;
        QVERIFY(wallet->Unlock(passphrase));
        QVERIFY(wallet->GetPQKey(boost::get<PQKeyHash>(destination), root));
        QVERIFY(wallet->Lock());
        stealthpq::Profile profile;
        CScript registration;
        QVERIFY(stealthpq::CreateProfile("regtest", root, profile, registration));
        // BDB rejects two open databases with the same file ID.
        wallet->GetDBHandle().Flush(false);
        auto restored = std::make_shared<CWallet>("pq-receive-restored", WalletDatabase::Create(fs::path(backup.toStdString())));
        WalletDatabaseCleanup restored_cleanup{restored};
        QVERIFY(WalletBatch(restored->GetDBHandle()).WriteStealthPQProfile(uint256S("ab"), profile));
        QVERIFY(restored->LoadWallet(first_run) == DBErrors::LOAD_OK);
        WalletModel restored_model(interfaces::MakeWallet(restored), *node, style.get(), &options);
        auto warning_text = [&]() {
            QString text;
            QObject timer_context;
            QTimer::singleShot(0, &timer_context, [&] {
                auto* modal = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!modal) return;
                auto* warning = modal->findChild<QLabel*>("StealthPQScanWarning");
                if (warning && warning->isVisible()) text = warning->text();
                modal->reject();
            });
            stealthpq::ShowReceiver(&page, restored_model);
            return text;
        };
        QVERIFY(warning_text().contains("Unlock the wallet"));
        QVERIFY(restored->Unlock(passphrase));
        WalletRescanReserver busy(restored.get());
        QVERIFY(busy.reserve());
        QVERIFY(!restored->CatchUpStealthPQ());
        QVERIFY(warning_text().contains("scan incomplete"));
    }

    for (int points : {10, 12, 16}) {
        QFont font = page.font();
        font.setPointSize(points);
        page.setFont(font);
        page.resize(QSize(1000, 800).expandedTo(page.minimumSizeHint()));
        page.show();
        QCoreApplication::processEvents();
        QVERIFY(types->width() >= types->sizeHint().width());
        QVERIFY(types->geometry().bottom() < messaging->geometry().top());
        const QString screenshots = qEnvironmentVariable("VERGE_QT_TEST_SCREENSHOTS");
        if (!screenshots.isEmpty()) QVERIFY(page.grab().save(screenshots + QString("/pq-receive-%1.png").arg(points)));
    }
}
catch (const std::exception& error)
{
    QFAIL(error.what());
}

void UIDisplayTests::stealthPQCodeRequiresBackup() try
{
    if (!pos::experimental::MLDSA44Available()) QSKIP("ML-DSA-44 is unavailable");
    struct RestoreNetwork {
        std::string network;
        ~RestoreNetwork() { SelectParams(network); }
    } restore{Params().NetworkIDString()};
    TestChain100Setup chain;
    ScopedPoSBondRulesHeight activation(1);
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const fs::path directory = fs::path(temporary.path().toStdString()) / "wallet";
    fs::create_directories(directory);
    auto wallet = std::make_shared<CWallet>("stealthpq-backup", WalletDatabase::Create(directory));
    WalletDatabaseCleanup cleanup{wallet};
    bool first_run = false;
    QVERIFY(wallet->LoadWallet(first_run) == DBErrors::LOAD_OK);
    wallet->SetBroadcastTransactions(false);

    // Confirm a registration that no backup includes.
    stealthpq::Profile profile;
    pos::experimental::MLDSA44Key root;
    CScript registration;
    QVERIFY(wallet->GeneratePQKey(profile.root));
    QVERIFY(wallet->GetPQKey(profile.root, root));
    QVERIFY(stealthpq::CreateProfile("regtest", root, profile, registration));
    CMutableTransaction setup;
    setup.vout.emplace_back(0, registration);
    {
        LOCK2(cs_main, wallet->cs_wallet);
        CWalletTx wtx(wallet.get(), MakeTransactionRef(setup));
        wtx.SetMerkleBranch(chainActive.Tip(), 1);
        QVERIFY(wallet->AddToWallet(wtx, true, &profile));
    }
    const auto listed = wallet->ListStealthPQCodes();
    QCOMPARE(listed.size(), size_t{1});
    QVERIFY(listed[0].backup_required && !listed[0].code.empty());
    const auto expected = QString::fromStdString(listed[0].code);

    auto node = interfaces::MakeNode();
    OptionsModel options(*node);
    WalletModel model(interfaces::MakeWallet(wallet), *node, nullptr, &options);
    enum Step { DECLINE, CANCEL_FILE, FAIL, SAVE, COPY, DONE } step = DECLINE;
    QStringList problems;
    const auto expect = [&](bool condition, const char* what) { if (!condition) problems << QString("%1: %2").arg(int(step)).arg(what); };
    const QString backup = temporary.path() + "/backup.dat";
    QApplication::clipboard()->clear();
    int ticks = 0;
    bool clicked = false;
    bool saw_failure = false;
    QTimer driver;
    driver.setInterval(10);
    QObject::connect(&driver, &QTimer::timeout, [&] {
        QWidget* modal = QApplication::activeModalWidget();
        if (!modal) return;
        if (++ticks > 1000) {
            expect(false, "timed out");
            qobject_cast<QDialog*>(modal)->reject();
        } else if (auto* box = qobject_cast<QMessageBox*>(modal)) {
            if (box->windowTitle() == "Backup failed") {
                expect(step == FAIL, "backup failed");
                saw_failure = true;
                box->accept();
            } else {
                box->button(step == DECLINE ? QMessageBox::Cancel : QMessageBox::Save)->click();
            }
        } else if (auto* file = qobject_cast<QFileDialog*>(modal)) {
            if (step == CANCEL_FILE) {
                file->reject();
                return;
            }
            if (QWidget* focused = file->focusWidget()) focused->clearFocus();
            // Copying a wallet over itself must fail.
            file->selectFile(step == FAIL ? QString::fromStdString((directory / "wallet.dat").string()) : backup);
            file->setOption(QFileDialog::DontConfirmOverwrite, true);
            static_cast<QDialog*>(file)->accept();
        } else if (auto* code = modal->findChild<QPlainTextEdit*>("StealthPQReceivingCode")) {
            auto* copy = modal->findChild<QPushButton*>("StealthPQCopy");
            if (clicked) {
                const bool saved = step >= SAVE;
                expect(code->toPlainText() == (saved ? expected : QString()), "code visibility");
                expect(wallet->ListStealthPQCodes()[0].backup_required == !saved, "backup state");
                expect(QApplication::clipboard()->text() == (step == COPY ? expected : QString()), "clipboard");
                step = Step(step + 1);
                clicked = false;
            }
            if (step == DONE) {
                static_cast<QDialog*>(modal)->reject();
                return;
            }
            expect(copy->isEnabled(), "button enabled");
            expect(copy->text() == (step == COPY ? "Copy receiving code" : "Back up to view code"), "button text");
            clicked = true;
            // Deliver later so the timer can drive the nested dialogs.
            QMetaObject::invokeMethod(copy, "click", Qt::QueuedConnection);
        }
    });
    driver.start();
    stealthpq::ShowReceiver(nullptr, model);
    driver.stop();
    QVERIFY2(problems.isEmpty(), qPrintable(problems.join("; ")));
    QCOMPARE(int(step), int(DONE));
    QVERIFY(saw_failure);
    QVERIFY(fs::exists(fs::path(backup.toStdString())));
}
catch (const std::exception& error)
{
    QFAIL(error.what());
}

void UIDisplayTests::stealthPQSendFlow()
{
    if (!pos::experimental::MLDSA44Available()) QSKIP("ML-DSA-44 is unavailable");
    struct RestoreNetwork {
        std::string network;
        ~RestoreNetwork() { SelectParams(network); }
    } restore{Params().NetworkIDString()};
    TestChain100Setup chain;
    for (int i = 0; i < 5; ++i) {
        chain.CreateAndProcessBlock({}, GetScriptForRawPubKey(chain.coinbaseKey.GetPubKey()));
    }
    auto wallet = std::make_shared<CWallet>("stealthpq-sender", WalletDatabase::CreateMock());
    bool first_run = false;
    QVERIFY(wallet->LoadWallet(first_run) == DBErrors::LOAD_OK);
    SecureString mnemonic;
    std::string seed_error;
    QVERIFY(wallet_mnemonic::CreateMnemonic(mnemonic));
    QVERIFY2(wallet->SetPQHDSeed(mnemonic, 0, true, seed_error), seed_error.c_str());
    {
        LOCK2(cs_main, wallet->cs_wallet);
        QVERIFY(wallet->AddKeyPubKey(chain.coinbaseKey, chain.coinbaseKey.GetPubKey()));
        WalletRescanReserver reserver(wallet.get());
        QVERIFY(reserver.reserve());
        QVERIFY(wallet->ScanForWalletTransactions(chainActive.Genesis(), nullptr, reserver, true) == nullptr);
    }
    wallet->SetBroadcastTransactions(false);
    // Publish an encrypted profile in a real block and check the registration boundary.
    pos::experimental::MLDSA44Key root;
    QVERIFY(root.MakeNewKey());
    stealthpq::Profile profile;
    CScript registration;
    QVERIFY(stealthpq::CreateProfile("regtest", root, profile, registration));
    const auto& coin = *chain.m_coinbase_txns.front();
    CMutableTransaction setup;
    setup.vin.emplace_back(coin.GetHash(), 0);
    setup.vout.emplace_back(0, registration);
    setup.vout.emplace_back(coin.vout[0].nValue - COIN, coin.vout[0].scriptPubKey);
    QVERIFY(SignSignature(chain.keystore, coin, setup, 0, SIGHASH_ALL));
    const int height = chainActive.Height() + 1;
    chain.CreateAndProcessBlock({setup}, GetScriptForRawPubKey(chain.coinbaseKey.GetPubKey()));
    QCOMPARE(chainActive.Height(), height);
    ScopedPoSBondRulesHeight activation(height + 1);
    QVERIFY(stealthpq::ReceivingCode(Params(), height, profile).empty());
    activation.Set(height);
    const auto test_code = QString::fromStdString(stealthpq::ReceivingCode(*CreateChainParams("test"), height, profile));
    const auto main_code = QString::fromStdString(stealthpq::ReceivingCode(*CreateChainParams("main"), 9759120, profile));
    const auto code = QString::fromStdString(stealthpq::ReceivingCode(Params(), height, profile));
    QVERIFY(main_code.startsWith("vergespqmain"));
    QVERIFY(test_code.startsWith("vergetestspq"));
    QVERIFY(code.startsWith("vergespqreg3"));
    QCOMPARE(code.size(), 108);
    QVERIFY(!IsValidDestination(DecodeDestination(code.toStdString())));
    std::unique_ptr<const PlatformStyle> style(PlatformStyle::instantiate("other"));
    auto node = interfaces::MakeNode();
    OptionsModel options(*node);
    WalletModel model(interfaces::MakeWallet(wallet), *node, style.get(), &options);
    QVERIFY(model.wallet().getBalance() > 5 * COIN);
    SendCoinsDialog page(style.get());
    page.setModel(&model);
    auto* entry = page.findChild<SendCoinsEntry*>();
    QVERIFY(entry);
    auto* pay_to = entry->findChild<QLineEdit*>("SendEntryField");
    QVERIFY(pay_to);
    QVERIFY(pay_to->placeholderText().contains("StealthPQ"));
    activation.Set(height + 2);
    Q_EMIT model.balanceChanged(model.wallet().getBalances());
    QVERIFY(!pay_to->placeholderText().contains("StealthPQ"));
    QApplication::clipboard()->setText(code);
    pay_to->paste();
    QVERIFY(pay_to->text().isEmpty());
    QVERIFY(QMetaObject::invokeMethod(entry, "on_pasteButton_clicked", Qt::DirectConnection));
    QVERIFY(pay_to->text().isEmpty());
    activation.Set(height);
    Q_EMIT model.balanceChanged(model.wallet().getBalances());
    QVERIFY(pay_to->placeholderText().contains("StealthPQ"));
    entry->setAmount(5 * COIN);
    for (const auto& wrong_network : {test_code, main_code}) {
        QApplication::clipboard()->setText(wrong_network + '\n');
        pay_to->paste();
        QCOMPARE(pay_to->text(), wrong_network);
        QVERIFY(!entry->validate(*node));
        pay_to->clear();
    }
    QApplication::clipboard()->setText(code + '\n');
    pay_to->paste();
    QCOMPARE(pay_to->text(), code);
    activation.Set(height + 2);
    QVERIFY(!entry->validate(*node));
    activation.Set(height);
    QVERIFY(entry->validate(*node));
    QVERIFY(model.wallet().getBalances().pq_enabled);

    const size_t initial_transactions = wallet->mapWallet.size();
    bool cancel = true;
    bool saw_confirmation = false;
    bool unexpected = false;
    QString error;
    const auto capture_error = [&](const QString&, const QString& message, unsigned int) {
        if (!error.isEmpty()) error += '\n';
        error += message;
    };
    QObject::connect(&model, &WalletModel::message, this, capture_error);
    QObject::connect(&page, &SendCoinsDialog::message, this, capture_error);
    QTimer dialogs;
    QObject::connect(&dialogs, &QTimer::timeout, [&] {
        auto* modal = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (auto* confirmation = qobject_cast<SendConfirmationDialog*>(modal)) {
            saw_confirmation = true;
            unexpected = !confirmation->text().contains(code);
            auto* choice = confirmation->button(cancel ? QMessageBox::Cancel : QMessageBox::Yes);
            choice->setEnabled(true);
            choice->click();
        } else if (modal) {
            unexpected = true;
            modal->reject();
        }
    });
    dialogs.start(10);
    QVERIFY(QMetaObject::invokeMethod(&page, "on_sendButton_clicked", Qt::DirectConnection));
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(!unexpected);
    QVERIFY(saw_confirmation);
    QCOMPARE(pay_to->text(), code);
    QCOMPARE(wallet->mapWallet.size(), initial_transactions);
    saw_confirmation = false;
    uint256 sent;
    QObject::connect(&page, &SendCoinsDialog::coinsSent, [&](const uint256& txid) { sent = txid; });
    cancel = false;
    QVERIFY(QMetaObject::invokeMethod(&page, "on_sendButton_clicked", Qt::DirectConnection));
    dialogs.stop();
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(!unexpected);
    QVERIFY(saw_confirmation);
    QCOMPARE(wallet->mapWallet.size(), initial_transactions + 1);
    const auto transaction = wallet->mapWallet.find(sent);
    QVERIFY(transaction != wallet->mapWallet.end());
    const auto& outputs = transaction->second.tx->vout;
    stealthpq::Bytes ciphertext, pub;
    QVERIFY(std::any_of(outputs.begin(), outputs.end(), [&](const CTxOut& output) {
        return output.nValue == 0 && stealthpq::ReadAnnouncement(output.scriptPubKey, ciphertext);
    }));
    QVERIFY(stealthpq::Recognize("regtest", profile, ciphertext, pub));
    stealthpq::Child child{setup.GetHash(), ciphertext, pub};
    pos::experimental::MLDSA44Key signing_key;
    QVERIFY(stealthpq::SpendingKey("regtest", profile, child, root, signing_key));
    std::vector<unsigned char, secure_allocator<unsigned char>> seed;
    QVERIFY(!signing_key.GetSeed(seed));
    QVERIFY(seed.empty());
    child.ciphertext[0] ^= 1;
    QVERIFY(!stealthpq::SpendingKey("regtest", profile, child, root, signing_key));
    QVERIFY(!signing_key.IsValid());

    const auto expected = GetPQScript(pos::experimental::GetMLDSA44KeyId(pub));
    QVERIFY(std::any_of(outputs.begin(), outputs.end(), [&](const CTxOut& output) {
        return output.nValue == 5 * COIN && output.scriptPubKey == expected;
    }));
}

void UIDisplayTests::pqMigrationAddresses()
{
    if (!pos::experimental::MLDSA44Available()) QSKIP("ML-DSA-44 is unavailable");
    const std::string network = Params().NetworkIDString();
    BasicTestingSetup setup(CBaseChainParams::REGTEST);
    struct RestoreNetwork {
        std::string network;
        ~RestoreNetwork() { SelectParams(network); }
    } restore{network};
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const fs::path directory = fs::path(temporary.path().toStdString()) / "wallet";
    fs::create_directories(directory);
    auto wallet = std::make_shared<CWallet>("pq-migration-addresses", WalletDatabase::Create(directory));
    WalletDatabaseCleanup cleanup{wallet};
    bool first_run = false;
    QVERIFY(wallet->LoadWallet(first_run) == DBErrors::LOAD_OK);
    std::vector<CTxDestination> destinations;
    for (int i = 0; i < 4; ++i) {
        uint256 id;
        QVERIFY(wallet->GeneratePQKey(id));
        destinations.emplace_back(PQKeyHash(id));
        QVERIFY(wallet->SetAddressBook(destinations.back(), "PQ migration", "receive"));
    }
    const auto address = [&](int i) { return QString::fromStdString(EncodeDestination(destinations[i])); };
    const auto save_transaction = [&](const CTxDestination& destination, const std::string& comment, int nonce) {
        CMutableTransaction tx;
        tx.vin.emplace_back(COutPoint(uint256S("01"), nonce));
        tx.vout.emplace_back(10 * COIN, GetScriptForDestination(destination));
        CWalletTx wtx(wallet.get(), MakeTransactionRef(tx));
        wtx.mapValue["comment"] = comment;
        LOCK2(cs_main, wallet->cs_wallet);
        return wallet->AddToWallet(wtx);
    };
    QVERIFY(save_transaction(destinations[0], "Legacy to PQ migration", 0));
    QVERIFY(save_transaction(destinations[1], "Legacy to PQ migration", 1));
    QVERIFY(save_transaction(destinations[2], "Ordinary payment", 2));
    // A receive request already saved for a migration must not be duplicated.
    RecentRequestEntry existing;
    existing.id = 7;
    existing.date = QDateTime::fromSecsSinceEpoch(1700000000);
    existing.recipient = SendCoinsRecipient(address(1), "Previously saved", 0, "Keep this message");
    CDataStream stream(SER_DISK, CLIENT_VERSION);
    stream << existing;
    QVERIFY(wallet->AddDestData(destinations[1], "rr7", stream.str()));

    auto node = interfaces::MakeNode();
    OptionsModel options(*node);
    std::unique_ptr<const PlatformStyle> style(PlatformStyle::instantiate("other"));
    {
        WalletModel model(interfaces::MakeWallet(wallet), *node, style.get(), &options);
        ReceiveCoinsDialog page(style.get());
        page.setModel(&model);
        auto* history = model.getRecentRequestsTableModel();
        auto* table = page.findChild<QTableView*>("ReceiveHistoryTable");
        QVERIFY(table && table->model() == history);
        QCOMPARE(history->rowCount({}), 2);
        const auto find_address = [&](const QString& wanted) {
            for (int row = 0; row < history->rowCount({}); ++row) {
                if (history->entry(row).recipient.address == wanted) return row;
            }
            return -1;
        };
        QVERIFY(find_address(address(0)) >= 0);
        const int existing_row = find_address(address(1));
        QVERIFY(existing_row >= 0);
        QCOMPARE(history->entry(existing_row).recipient.message, QString("Keep this message"));
        QCOMPARE(history->entry(existing_row).date, existing.date);
        QCOMPARE(find_address(address(2)), -1); // Not a migration.
        QCOMPARE(find_address(address(3)), -1); // Prepared key, but no submitted transaction.
        const auto transactions = model.wallet().getLegacyPQMigrationTxs();
        QCOMPARE(transactions.size(), size_t(2));
        for (const auto& transaction : transactions) QVERIFY(history->addMigrationTransaction(transaction));
        QCOMPARE(history->rowCount({}), 2);

        QVERIFY(save_transaction(destinations[3], "Legacy to PQ migration", 3));
        const auto submitted = model.wallet().getLegacyPQMigrationTxs();
        for (const auto& transaction : submitted) QVERIFY(history->addMigrationTransaction(transaction));
        QCOMPARE(history->rowCount({}), 3);
        const int migration_row = find_address(address(3));
        QVERIFY(migration_row >= 0);
        QCOMPARE(history->entry(migration_row).recipient.label, QString("PQ migration"));
        QCOMPARE(history->entry(migration_row).recipient.amount, CAmount(0));
        for (const auto& transaction : submitted) {
            if (transaction.txout_address.front() == destinations[3]) {
                QCOMPARE(history->entry(migration_row).date, QDateTime::fromSecsSinceEpoch(transaction.time));
            }
        }
        QVERIFY(model.wallet().isSpendable(destinations[3]));
        QVERIFY(history->removeRows(migration_row, 1));
        QCOMPARE(history->rowCount({}), 2);
        for (const auto& transaction : submitted) QVERIFY(history->addMigrationTransaction(transaction));
        QCOMPARE(history->rowCount({}), 2);
        // Even a migration-tagged transaction must not publish a foreign destination.
        CMutableTransaction foreign;
        foreign.vout.emplace_back(COIN, GetPQScript(uint256S("abcd")));
        interfaces::WalletTx unknown{};
        unknown.tx = MakeTransactionRef(foreign);
        unknown.value_map["comment"] = "Legacy to PQ migration";
        QVERIFY(!history->addMigrationTransaction(unknown));
        QVERIFY(!history->addMigrationTransaction({}));
    }
    // Checkpoint and close file handles without shutting down the process-wide environment.
    wallet->GetDBHandle().Flush(false);
    wallet.reset();
    wallet = std::make_shared<CWallet>("pq-migration-addresses", WalletDatabase::Create(directory));
    QVERIFY(wallet->LoadWallet(first_run) == DBErrors::LOAD_OK);
    QVERIFY(!first_run);
    WalletModel reopened(interfaces::MakeWallet(wallet), *node, style.get(), &options);
    auto* history = reopened.getRecentRequestsTableModel();
    QCOMPARE(history->rowCount({}), 2);
    for (int row = 0; row < history->rowCount({}); ++row) {
        const QString saved = history->entry(row).recipient.address;
        QVERIFY(saved == address(0) || saved == address(1));
    }
    QVERIFY(reopened.wallet().isSpendable(destinations[0]));
    QVERIFY(reopened.wallet().isSpendable(destinations[3]));
}

void UIDisplayTests::pqOverviewBalances()
{
    const std::string network = Params().NetworkIDString();
    struct RestoreNetwork {
        std::string network;
        ~RestoreNetwork() { SelectParams(network); }
    } restore{network};
    SelectParams(CBaseChainParams::REGTEST);
    auto node = interfaces::MakeNode();
    OptionsModel options(*node);
    std::unique_ptr<const PlatformStyle> style(PlatformStyle::instantiate("other"));
    auto wallet = std::make_shared<CWallet>("pq-ui-test", WalletDatabase::CreateMock());
    WalletModel model(interfaces::MakeWallet(wallet), *node, style.get(), &options);
    for (QTimer* timer : model.findChildren<QTimer*>()) timer->stop();
    OverviewPage page(style.get());
    page.setWalletModel(&model);
    interfaces::WalletBalances balances;
    balances.balance = 10 * COIN;
    balances.spendable_balance = 8 * COIN;
    balances.unconfirmed_balance = 2 * COIN;
    balances.immature_balance = 3 * COIN;
    balances.bonded_balance = 3 * COIN;
    balances.unbonding_balance = COIN;
    balances.legacy_balance = 7 * COIN;
    balances.pq_balance = 12 * COIN;
    balances.pq_enabled = true;
    page.setBalance(balances);
    auto* legacy = page.findChild<QLabel*>("labelLegacy");
    auto* pq = page.findChild<QLabel*>("labelPQ");
    auto* button = page.findChild<QPushButton*>("migrateLegacyButton");
    // Balance value widgets have themed object names after construction.
    const auto values = page.findChildren<QLabel*>("OverviewSecondaryBalance");
    QVERIFY(!values.empty());
    const int unit = options.getDisplayUnit();
    const auto amount_label = [&page](const char* category) -> QLabel* {
        for (auto* label : page.findChildren<QLabel*>()) {
            if (label->property("balanceCategory").toString() == QLatin1String(category)) return label;
        }
        return nullptr;
    };
    auto* spendable = amount_label("spendable");
    auto* bonded = amount_label("bonded");
    auto* unbonding = amount_label("unbonding");
    auto* unavailable = amount_label("unavailable");
    QVERIFY(spendable && bonded && unbonding && unavailable);
    const auto formatted = [unit](CAmount amount) {
        return VERGEUnits::formatWithUnit(unit, amount, false, VERGEUnits::separatorAlways);
    };
    QCOMPARE(spendable->text(), formatted(8 * COIN));
    QCOMPARE(bonded->text(), formatted(3 * COIN));
    QCOMPARE(unbonding->text(), formatted(COIN));
    QCOMPARE(unavailable->text(), formatted(2 * COIN));
    QVERIFY(!unavailable->isHidden());
    auto changed = balances;
    changed.spendable_balance = changed.balance;
    QVERIFY(changed.balanceChanged(balances));
    page.setBalance(changed);
    QCOMPARE(spendable->text(), formatted(10 * COIN));
    QVERIFY(unavailable->isHidden());
    changed = balances;
    changed.bonded_balance -= COIN;
    changed.unbonding_balance += COIN;
    QVERIFY(changed.balanceChanged(balances));
    page.setBalance(changed);
    QCOMPARE(bonded->text(), formatted(2 * COIN));
    QCOMPARE(unbonding->text(), formatted(2 * COIN));
    page.setBalance(balances);
    const QString legacy_text = VERGEUnits::formatWithUnit(unit, balances.legacy_balance, false, VERGEUnits::separatorAlways);
    const QString pq_text = VERGEUnits::formatWithUnit(unit, balances.pq_balance, false, VERGEUnits::separatorAlways);
    for (QLabel* label : values) {
        if (label->text() == legacy_text) legacy = label;
        if (label->text() == pq_text) pq = label;
    }
    QVERIFY(legacy && pq && button);
    QVERIFY(legacy != pq);
    QCOMPARE(legacy->text(), legacy_text);
    QCOMPARE(pq->text(), pq_text);
    const QString total_text = VERGEUnits::formatWithUnit(unit, 19 * COIN, false, VERGEUnits::separatorAlways);
    bool have_total = false;
    for (const auto* label : page.findChildren<QLabel*>("OverviewPrimaryBalance")) {
        have_total |= label->text() == total_text;
    }
    QVERIFY(have_total);
    QVERIFY(button->isEnabled());
    const auto previous = balances;
    balances.pq_enabled = false;
    QVERIFY(balances.balanceChanged(previous));
    page.setBalance(balances);
    QVERIFY(!button->isEnabled());
    balances.pq_enabled = true;
    balances.legacy_balance = 0;
    page.setBalance(balances);
    QVERIFY(!button->isEnabled());
    balances.legacy_balance = 7 * COIN;
    page.setBalance(balances);
    QVERIFY(button->isEnabled());
    bool refused = false;
    QTimer::singleShot(0, [&refused]() {
        if (auto* message = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            refused = true;
            message->accept();
        }
    });
    button->click(); // No active chain or peers: refuse without generating keys or sending.
    QVERIFY(refused);
    QVERIFY(!wallet->HasPQKeys());
    QVERIFY(wallet->mapWallet.empty());

    for (int points : {10, 12, 16}) {
        QFont font = page.font();
        font.setPointSize(points);
        page.setFont(font);
        for (int width : {900, 1280, 1920}) {
            page.resize(QSize(width, 800).expandedTo(page.minimumSizeHint()));
            page.show();
            QCoreApplication::processEvents();
            QVERIFY(button->width() >= button->minimumSizeHint().width());
            QVERIFY(legacy->geometry().bottom() < pq->geometry().top());
            QVERIFY(pq->mapTo(&page, pq->rect().bottomRight()).y() < button->mapTo(&page, QPoint(0, 0)).y());
            QVERIFY(legacy->fontMetrics().horizontalAdvance(legacy->text()) <= legacy->contentsRect().width());
            QVERIFY(pq->fontMetrics().horizontalAdvance(pq->text()) <= pq->contentsRect().width());
            for (const auto* label : {spendable, bonded, unbonding, unavailable}) {
                QVERIFY(label->fontMetrics().horizontalAdvance(label->text()) <= label->contentsRect().width());
            }
            QVERIFY(bonded->geometry().bottom() < unbonding->geometry().top());
            const QString screenshots = qEnvironmentVariable("VERGE_QT_TEST_SCREENSHOTS");
            if (!screenshots.isEmpty()) {
                QVERIFY(page.grab().save(screenshots + QString("/pq-overview-%1-%2.png").arg(points).arg(width)));
            }
        }
    }
}

void UIDisplayTests::spendableBalanceUpdates() try
{
    TestChain100Setup setup;
    auto wallet = std::make_shared<CWallet>("spendable-ui-test", WalletDatabase::CreateMock());
    bool first_run = false;
    QVERIFY(wallet->LoadWallet(first_run) == DBErrors::LOAD_OK);
    COutPoint outpoint;
    {
        LOCK2(cs_main, wallet->cs_wallet);
        QVERIFY(wallet->AddKeyPubKey(setup.coinbaseKey, setup.coinbaseKey.GetPubKey()));
        CMutableTransaction funding;
        funding.vin.emplace_back(COutPoint(uint256S("feed01"), 0));
        funding.vout.emplace_back(1000 * COIN, GetScriptForDestination(setup.coinbaseKey.GetPubKey().GetID()));
        CWalletTx wtx(wallet.get(), MakeTransactionRef(funding));
        wtx.SetMerkleBranch(chainActive.Tip(), 1);
        QVERIFY(wallet->AddToWallet(wtx));
        outpoint = COutPoint(wtx.GetHash(), 0);
        wallet->BlockConnected(std::make_shared<CBlock>(), chainActive.Tip(), {});
    }
    auto node = interfaces::MakeNode();
    OptionsModel options(*node);
    std::unique_ptr<const PlatformStyle> style(PlatformStyle::instantiate("other"));
    WalletModel model(interfaces::MakeWallet(wallet), *node, style.get(), &options);
    for (QTimer* timer : model.findChildren<QTimer*>()) timer->stop();
    OverviewPage page(style.get());
    page.setWalletModel(&model);
    interfaces::WalletBalances last;
    int updates = 0;
    connect(&model, &WalletModel::balanceChanged, [&](const interfaces::WalletBalances& balances) {
        last = balances;
        ++updates;
    });
    model.pollBalanceChanged();
    QCOMPARE(updates, 1);
    QCOMPARE(last.balance, 1000 * COIN);
    QCOMPARE(last.spendable_balance, 1000 * COIN);
    const int height = node->getNumBlocks();
    model.pollBalanceChanged();
    QCOMPARE(updates, 1);
    model.wallet().lockCoin(outpoint);
    model.pollBalanceChanged();
    QCOMPARE(node->getNumBlocks(), height);
    QCOMPARE(updates, 2);
    QCOMPARE(last.balance, 1000 * COIN);
    QCOMPARE(last.spendable_balance, CAmount{0});
    model.wallet().unlockCoin(outpoint);
    model.pollBalanceChanged();
    QCOMPARE(updates, 3);
    QCOMPARE(last.spendable_balance, 1000 * COIN);
}
catch (const std::exception& error)
{
    QFAIL(error.what());
}

void UIDisplayTests::coinControlInputs_data()
{
    QTest::addColumn<bool>("funded");
    QTest::addColumn<bool>("tree_mode");
    QTest::newRow("empty-list") << false << false;
    QTest::newRow("empty-tree") << false << true;
    QTest::newRow("legacy-and-pq-list") << true << false;
    QTest::newRow("legacy-and-pq-tree") << true << true;
}

void UIDisplayTests::coinControlInputs() try
{
    QFETCH(bool, funded);
    QFETCH(bool, tree_mode);
    if (funded && !pos::experimental::MLDSA44Available()) QSKIP("ML-DSA-44 is unavailable");
    TestChain100Setup setup;
    auto wallet = std::make_shared<CWallet>("coin-control-ui-test", WalletDatabase::CreateMock());
    bool first_run = false;
    QVERIFY(wallet->LoadWallet(first_run) == DBErrors::LOAD_OK);
    if (funded) {
        uint256 pq_id;
        QVERIFY(wallet->GeneratePQKey(pq_id));
        LOCK2(cs_main, wallet->cs_wallet);
        QVERIFY(wallet->AddKeyPubKey(setup.coinbaseKey, setup.coinbaseKey.GetPubKey()));
        CMutableTransaction funding;
        funding.vin.emplace_back(COutPoint(uint256S("feed02"), 0));
        funding.vout.emplace_back(1000 * COIN, GetScriptForDestination(setup.coinbaseKey.GetPubKey().GetID()));
        funding.vout.emplace_back(2000 * COIN, GetPQScript(pq_id));
        CWalletTx wtx(wallet.get(), MakeTransactionRef(funding));
        wtx.SetMerkleBranch(chainActive.Tip(), 1);
        QVERIFY(wallet->AddToWallet(wtx));
        wallet->BlockConnected(std::make_shared<CBlock>(), chainActive.Tip(), {});
    }
    auto node = interfaces::MakeNode();
    OptionsModel options(*node);
    std::unique_ptr<const PlatformStyle> style(PlatformStyle::instantiate("other"));
    WalletModel model(interfaces::MakeWallet(wallet), *node, style.get(), &options);
    for (QTimer* timer : model.findChildren<QTimer*>()) timer->stop();
    struct RestoreCoinControl {
        CCoinControl control{*CoinControlDialog::coinControl()};
        QList<CAmount> amounts{CoinControlDialog::payAmounts};
        bool subtract_fee{CoinControlDialog::fSubtractFeeFromAmount};
        ~RestoreCoinControl()
        {
            *CoinControlDialog::coinControl() = control;
            CoinControlDialog::payAmounts = amounts;
            CoinControlDialog::fSubtractFeeFromAmount = subtract_fee;
        }
    } restore;
    CoinControlDialog::coinControl()->SetNull();
    CoinControlDialog::payAmounts.clear();
    CoinControlDialog::fSubtractFeeFromAmount = false;
    CoinControlDialog dialog(style.get());
    // These names are shared with the Send page's statistics updater.
    for (const char* name : {"labelCoinControlQuantity", "labelCoinControlAmount",
             "labelCoinControlFee", "labelCoinControlAfterFee", "labelCoinControlBytes",
             "labelCoinControlLowOutput", "labelCoinControlChange",
             "labelCoinControlQuantityText", "labelCoinControlAmountText",
             "labelCoinControlFeeText", "labelCoinControlAfterFeeText", "labelCoinControlBytesText",
             "labelCoinControlLowOutputText", "labelCoinControlChangeText"}) {
        QVERIFY2(dialog.findChild<QLabel*>(name), name);
    }
    dialog.setModel(&model);
    QRadioButton* mode = nullptr;
    const QString mode_text = tree_mode ? CoinControlDialog::tr("Tree mode") : CoinControlDialog::tr("List mode");
    for (auto* button : dialog.findChildren<QRadioButton*>()) {
        if (button->text() == mode_text) mode = button;
    }
    QVERIFY(mode);
    mode->click();
    auto* quantity = dialog.findChild<QLabel*>("labelCoinControlQuantity");
    auto* amount = dialog.findChild<QLabel*>("labelCoinControlAmount");
    auto* change = dialog.findChild<QLabel*>("labelCoinControlChange");
    QCOMPARE(quantity->text(), QString("0"));
    QCOMPARE(amount->text(), VERGEUnits::formatWithUnit(options.getDisplayUnit(), 0));
    QVERIFY(!change->isEnabled());
    QVERIFY(QMetaObject::invokeMethod(&dialog, "buttonSelectAllClicked", Qt::DirectConnection));
    QCOMPARE(quantity->text(), QString(funded ? "2" : "0"));
    QCOMPARE(amount->text(), VERGEUnits::formatWithUnit(options.getDisplayUnit(), funded ? 3000 * COIN : 0));
    CoinControlDialog::payAmounts.append(100 * COIN);
    CoinControlDialog::updateLabels(&model, &dialog);
    QVERIFY(change->isEnabled());
    QVERIFY(QMetaObject::invokeMethod(&dialog, "buttonSelectAllClicked", Qt::DirectConnection));
    QCOMPARE(quantity->text(), QString("0"));
    CoinControlDialog::payAmounts.clear();
    dialog.show();
    QCoreApplication::processEvents();
    dialog.close();

    SendCoinsDialog send(style.get());
    send.setModel(&model);
    bool opened = false;
    QTimer::singleShot(0, [&opened]() {
        if (auto* inputs = qobject_cast<CoinControlDialog*>(QApplication::activeModalWidget())) {
            opened = true;
            inputs->accept();
        }
    });
    QVERIFY(QMetaObject::invokeMethod(&send, "coinControlButtonClicked", Qt::DirectConnection));
    QVERIFY(opened);
}
catch (const std::exception& error)
{
    QFAIL(error.what());
}

void UIDisplayTests::walletShellLayout() try
{
    RestoreTheme restore;
    BasicTestingSetup setup(CBaseChainParams::REGTEST);
    auto node = interfaces::MakeNode();
    OptionsModel options(*node);
    ClientModel client(*node, &options);
    std::unique_ptr<const PlatformStyle> style(PlatformStyle::instantiate("other"));
    std::unique_ptr<const NetworkStyle> network(NetworkStyle::instantiate("regtest"));
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const fs::path directory = fs::path(temporary.path().toStdString()) / "wallet";
    fs::create_directories(directory);
    auto wallet = std::make_shared<CWallet>("Layout test", WalletDatabase::Create(directory));
    WalletDatabaseCleanup cleanup{wallet};
    bool first_run = false;
    QVERIFY(wallet->LoadWallet(first_run) == DBErrors::LOAD_OK);
    QVERIFY(wallet->SetMaxVersion(FEATURE_LATEST));
    QVERIFY(wallet->TopUpKeyPool(1));
    QVERIFY(wallet->EncryptWallet(SecureString{"isolated-layout-test"}));
    WalletModel model(interfaces::MakeWallet(wallet), *node, style.get(), &options);
    QSettings().setValue("SidebarCollapsed", false);
    VERGEGUI window(*node, style.get(), network.get());
    struct WindowCleanup {
        VERGEGUI& window;
        ~WindowCleanup() { window.setClientModel(nullptr); window.removeAllWallets(); }
    } window_cleanup{window};
    window.setClientModel(&client);
    QVERIFY(window.addWallet(&model));
    QVERIFY(window.setCurrentWallet(model.getWalletName()));
    auto* sidebar = window.findChild<QToolBar*>("ShellToolbar");
    auto* collapse = window.findChild<QToolButton*>("SidebarToggle");
    auto* overview = window.findChild<OverviewPage*>();
    QVERIFY(sidebar && collapse && overview);
    QCOMPARE(window.toolBarArea(sidebar), Qt::LeftToolBarArea);
    QTRY_COMPARE(sidebar->width(), 208);
    QVERIFY(!WalletTheme::icon("layout-dashboard").isNull());

    QSignalSpy sendRequested(overview, &OverviewPage::sendRequested);
    auto* send = overview->findChild<QPushButton*>("quickSend");
    QVERIFY(send);
    send->click();
    QCOMPARE(sendRequested.count(), 1);
    QVERIFY(window.findChild<SendCoinsDialog*>()->isVisibleTo(&window));
    QVERIFY(QMetaObject::invokeMethod(&window, "gotoOverviewPage"));

    interfaces::WalletBalances balances;
    balances.balance = 12345678 * COIN;
    balances.spendable_balance = balances.balance - 1000 * COIN;
    balances.bonded_balance = 16000000 * COIN;
    balances.unbonding_balance = 4000000 * COIN;
    balances.unconfirmed_balance = 125 * COIN;
    balances.immature_balance = 500000 * COIN;
    balances.legacy_balance = 500000 * COIN;
    balances.pq_balance = balances.balance + balances.bonded_balance + balances.unbonding_balance + balances.unconfirmed_balance;
    balances.pq_enabled = true;
    overview->setBalance(balances);

    // Exercise the production delegates with deterministic, non-wallet transaction data.
    // No transaction is constructed, signed or broadcast by this layout fixture.
    QStandardItemModel sample(5, TransactionTableModel::Amount + 1);
    const QList<qint64> amounts{2500 * COIN, -125 * COIN, 500000 * COIN, -1000000 * COIN, 75 * COIN};
    for (int row = 0; row < sample.rowCount(); ++row) {
        const bool confirmed = row != 1;
        const QDateTime date = QDateTime::fromSecsSinceEpoch(1796358900 - row * 3600);
        sample.setData(sample.index(row, TransactionTableModel::Date), date.toString("dd MMM yyyy, hh:mm"));
        sample.setData(sample.index(row, TransactionTableModel::Type), amounts[row] < 0 ? "Sent to" : "Received with");
        sample.setData(sample.index(row, TransactionTableModel::ToAddress), row % 2 == 0 ? "PQ savings" : "Development wallet");
        sample.setData(sample.index(row, TransactionTableModel::Amount), VERGEUnits::formatWithUnit(VERGEUnits::XVG, amounts[row]));
        for (int column = 0; column < sample.columnCount(); ++column) {
            const QModelIndex index = sample.index(row, column);
            sample.setData(index, amounts[row], TransactionTableModel::AmountRole);
            sample.setData(index, date, TransactionTableModel::DateRole);
            sample.setData(index, confirmed, TransactionTableModel::ConfirmedRole);
            sample.setData(index, confirmed ? TransactionStatus::Confirmed : TransactionStatus::Unconfirmed, TransactionTableModel::StatusRole);
            sample.setData(index, confirmed ? 12 : 0, TransactionTableModel::DepthRole);
        }
    }
    sample.setHorizontalHeaderLabels({"Status", "Watch-only", "Date", "Type", "Label / address", "Amount (XVG)"});
    auto* recent = overview->findChild<QListView*>("listTransactions");
    QVERIFY(recent);
    recent->setModel(&sample);
    recent->setModelColumn(TransactionTableModel::ToAddress);
    recent->show();
    overview->findChild<QLabel*>("emptyTransactions")->hide();
    for (QTimer* timer : model.findChildren<QTimer*>()) timer->stop();

    const QString screenshots = qEnvironmentVariable("VERGE_QT_TEST_SCREENSHOTS");
    if (auto* overlay = window.findChild<ModalOverlay*>()) {
        overlay->closeClicked();
        QTest::qWait(350);
    }
    if (!screenshots.isEmpty()) {
        SplashScreen splash(*node, Qt::Window, network.get());
        splash.showProgressMessage("Loading wallet...", 72, Qt::AlignLeft, QColor("#edf1f5"));
        splash.show();
        QCoreApplication::processEvents();
        QVERIFY(splash.grab().save(screenshots + "/splash-vergeQX.png"));
        splash.hide();
    }
    const QStringList pages{"gotoOverviewPage", "gotoSendCoinsPage", "gotoReceiveCoinsPage",
        "gotoHistoryPage", "gotoMessagesPage", "gotoGamesPage"};
    for (const QString& theme : WalletTheme::themeIds()) {
        QVERIFY(WalletTheme::setTheme(theme));
        for (const QSize size : {QSize(1280, 840), QSize(1000, 740)}) {
            window.resize(size);
            window.show();
            QCoreApplication::processEvents();
            QCOMPARE(window.width(), size.width());
            for (const QString& page : pages) {
                QVERIFY(QMetaObject::invokeMethod(&window, page.toLatin1().constData()));
                QCoreApplication::processEvents();
                QCOMPARE(window.width(), size.width());
                if (page == "gotoOverviewPage") {
                    const auto values = overview->findChildren<QLabel*>("OverviewPrimaryBalance");
                    QCOMPARE(values.size(), 2);
                    for (QLabel* value : values) {
                        QVERIFY(value->fontMetrics().horizontalAdvance(value->text()) <= value->contentsRect().width());
                    }
                    const QRect first(values[0]->mapTo(overview, QPoint()), values[0]->size());
                    const QRect second(values[1]->mapTo(overview, QPoint()), values[1]->size());
                    QVERIFY(!first.intersects(second));
                }
                if (page == "gotoSendCoinsPage") {
                    for (QToolButton* button : window.findChildren<QToolButton*>()) {
                        if (!button->isVisibleTo(&window) || !button->objectName().startsWith("SendEntry")) continue;
                        const QRect buttonRect(button->mapTo(&window, QPoint()), button->size());
                        QVERIFY(window.rect().contains(buttonRect));
                    }
                }
                if (!screenshots.isEmpty()) {
                    QVERIFY(window.grab().save(screenshots + QString("/wallet-%1-%2-%3.png").arg(theme, page).arg(size.width())));
                }
            }
            QVERIFY(QMetaObject::invokeMethod(&window, "gotoOverviewPage"));
            collapse->setChecked(true);
            QCoreApplication::processEvents();
            QTRY_COMPARE(sidebar->width(), 72);
            if (!screenshots.isEmpty()) {
                QVERIFY(window.grab().save(screenshots + QString("/wallet-%1-collapsed-%2.png").arg(theme).arg(size.width())));
            }
            collapse->setChecked(false);
            QCoreApplication::processEvents();
            QTRY_COMPARE(sidebar->width(), 208);
        }
    }

    OptionsDialog settings(nullptr, true);
    settings.setModel(&options);
    settings.setWalletModel(&model);
    settings.resize(1000, 760);
    settings.show();
    QCoreApplication::processEvents();
    auto* tabs = settings.findChild<QTabWidget*>();
    QVERIFY(tabs);
    for (int index = 0; index < tabs->count(); ++index) {
        tabs->setCurrentIndex(index);
        QCoreApplication::processEvents();
        if (!screenshots.isEmpty()) {
            QVERIFY(settings.grab().save(screenshots + QString("/settings-%1.png").arg(index)));
        }
    }
    auto* themes = settings.findChild<QComboBox*>("ThemeSelector");
    QVERIFY(themes);
    tabs->setCurrentWidget(settings.findChild<QWidget*>("tabDisplay"));
    for (const QString& id : WalletTheme::themeIds()) {
        themes->setCurrentIndex(themes->findData(id));
        QCoreApplication::processEvents();
        QCOMPARE(WalletTheme::currentId(), id);
        QCOMPARE(settings.grab().toImage().pixelColor(0, 0).name(),
            WalletTheme::color(WalletTheme::Color::PopupBorder).name());
        if (!screenshots.isEmpty()) {
            QVERIFY(settings.grab().save(screenshots + QString("/settings-theme-%1.png").arg(id)));
        }
    }
    settings.reject();
}
catch (const std::exception& error)
{
    QFAIL(error.what());
}

void UIDisplayTests::trafficGraphColors()
{
    QCOMPARE(TrafficGraphWidget::inboundColor(), QColor("#ff4fd8"));
    QCOMPARE(TrafficGraphWidget::outboundColor(), QColor("#b46cff"));
    auto node = interfaces::MakeNode();
    OptionsModel options(*node);
    ClientModel client(*node, &options);
    std::unique_ptr<const PlatformStyle> style(PlatformStyle::instantiate("other"));
    RPCConsole console(*node, style.get(), nullptr);
    struct ConsoleCleanup {
        RPCConsole& console;
        ~ConsoleCleanup() { console.setClientModel(nullptr); }
    } cleanup{console};
    console.setClientModel(&client);
    auto* tabs = console.findChild<QTabWidget*>();
    QVERIFY(tabs);
    tabs->setCurrentIndex(RPCConsole::TAB_GRAPH);
    console.resize(1000, 720);
    console.show();
    QCoreApplication::processEvents();
    QVERIFY(console.property("walletPopup").toBool());
    QCOMPARE(console.grab().toImage().pixelColor(0, 0).name(),
        WalletTheme::color(WalletTheme::Color::PopupBorder).name());
    const QList<QPair<QString, QColor>> series{
        {"TrafficReceivedLegend", TrafficGraphWidget::inboundColor()},
        {"TrafficSentLegend", TrafficGraphWidget::outboundColor()}
    };
    for (const auto& item : series) {
        auto* swatch = console.findChild<QFrame*>(item.first);
        QVERIFY(swatch && swatch->isVisibleTo(&console));
        const QImage image = swatch->grab().toImage();
        QVERIFY(!image.isNull());
        QCOMPARE(image.pixelColor(image.width() / 2, image.height() / 2), item.second);
    }
    const QString screenshots = qEnvironmentVariable("VERGE_QT_TEST_SCREENSHOTS");
    if (!screenshots.isEmpty()) QVERIFY(console.grab().save(screenshots + "/rpc-traffic-colors.png"));
}

void UIDisplayTests::themeSelection()
{
    RestoreTheme restore;
    BasicTestingSetup setup(CBaseChainParams::REGTEST);
    auto node = interfaces::MakeNode();
    OptionsModel options(*node);
    QVERIFY(WalletTheme::setTheme("retrowave", true));
    {
        OptionsDialog settings(nullptr, false);
        settings.setModel(&options);
        auto* selector = settings.findChild<QComboBox*>("ThemeSelector");
        QVERIFY(selector);
        QCOMPARE(selector->count(), 5);
        QCOMPARE(selector->currentData().toString(), QString("retrowave"));
        selector->setCurrentIndex(selector->findData("daylight"));
        QCOMPARE(WalletTheme::currentId(), QString("daylight"));
        const int arcade = selector->findData("arcade");
        QVERIFY(arcade >= 0);
        QCOMPARE(selector->itemText(arcade), QString("Arcade"));
        selector->setCurrentIndex(arcade);
        QCOMPARE(WalletTheme::currentId(), QString("arcade"));
        QCOMPARE(QSettings().value("uiTheme").toString(), QString("retrowave"));
        settings.reject();
        QCOMPARE(WalletTheme::currentId(), QString("retrowave"));
    }
    {
        OptionsDialog settings(nullptr, false);
        settings.setModel(&options);
        auto* selector = settings.findChild<QComboBox*>("ThemeSelector");
        QVERIFY(selector);
        selector->setCurrentIndex(selector->findData("arcade"));
        QVERIFY(QMetaObject::invokeMethod(&settings, "on_okButton_clicked"));
        QCOMPARE(settings.result(), int(QDialog::Accepted));
        QCOMPARE(QSettings().value("uiTheme").toString(), QString("arcade"));
    }
    QVERIFY(WalletTheme::setTheme("ember"));
    WalletTheme::apply(*qApp);
    QCOMPARE(WalletTheme::currentId(), QString("arcade"));
    QVERIFY(!WalletTheme::setTheme("missing-theme", true));
    QCOMPARE(WalletTheme::currentId(), QString("arcade"));
    QCOMPARE(QSettings().value("uiTheme").toString(), QString("arcade"));
    QSettings().setValue("uiTheme", "missing-theme");
    WalletTheme::apply(*qApp);
    QCOMPARE(WalletTheme::currentId(), QString("retrowave"));
}

void UIDisplayTests::unbondStakingPolicy_data()
{
    QTest::addColumn<bool>("enabled");
    QTest::addColumn<bool>("all");
    QTest::addColumn<bool>("confirm");
    QTest::newRow("selected-enabled") << true << false << true;
    QTest::newRow("selected-disabled") << false << false << true;
    QTest::newRow("all-enabled") << true << true << true;
    QTest::newRow("all-disabled") << false << true << true;
    QTest::newRow("selected-cancelled") << true << false << false;
    QTest::newRow("all-cancelled") << true << true << false;
}

void UIDisplayTests::unbondStakingPolicy() try
{
    QFETCH(bool, enabled);
    QFETCH(bool, all);
    QFETCH(bool, confirm);
    BasicTestingSetup setup(CBaseChainParams::REGTEST);
    CBlockIndex genesis;
    struct RestoreChain {
        CBlockIndex* tip{chainActive.Tip()};
        bool importing{fImporting};
        ~RestoreChain() { chainActive.SetTip(tip); fImporting = importing; }
    } restore;
    chainActive.SetTip(&genesis);
    fImporting = true;
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const fs::path directory = fs::path(temporary.path().toStdString()) / "wallet";
    fs::create_directories(directory);
    auto wallet = std::make_shared<CWallet>("unbond-policy-test", WalletDatabase::Create(directory));
    WalletDatabaseCleanup cleanup{wallet};
    bool first_run = false;
    QVERIFY(wallet->LoadWallet(first_run) == DBErrors::LOAD_OK);
    wallet->BlockConnected(std::make_shared<CBlock>(), &genesis, {});
    auto node = interfaces::MakeNode();
    OptionsModel options(*node);
    std::unique_ptr<const PlatformStyle> style(PlatformStyle::instantiate("other"));
    WalletModel model(interfaces::MakeWallet(wallet), *node, style.get(), &options);
    for (QTimer* timer : model.findChildren<QTimer*>()) timer->stop();
    const CAmount reserve = 12345 * COIN;
    QVERIFY(model.wallet().setStakingPolicy(enabled, reserve));
    OptionsDialog settings(nullptr, true);
    settings.setModel(&options);
    settings.setWalletModel(&model);
    auto* toggle = settings.findChild<QCheckBox*>("enableStaking");
    auto* table = settings.findChild<QTableWidget*>("StakingBondTable");
    QVERIFY(toggle && table);
    QCOMPARE(toggle->isChecked(), enabled);

    // Stale rows exercise the UI policy even when the backend rejects the withdrawal.
    // This fixture never funds, signs or broadcasts a transaction.
    table->setSortingEnabled(false);
    table->setRowCount(2);
    for (int row = 0; row < 2; ++row) {
        auto* amount = new QTableWidgetItem("1000 XVG");
        amount->setData(Qt::UserRole, QString::fromStdString(uint256S(row == 0 ? "01" : "02").GetHex()));
        amount->setData(Qt::UserRole + 1, 0);
        amount->setData(Qt::UserRole + 2, true);
        table->setItem(row, 0, amount);
    }
    table->selectRow(0);
    QString confirmation, error;
    bool unexpected = false;
    QTimer dialogs;
    dialogs.setInterval(10);
    QObject::connect(&dialogs, &QTimer::timeout, [&]() {
        auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        if (!box) return;
        if (box->standardButtons().testFlag(QMessageBox::Yes)) {
            confirmation = box->text();
            box->button(confirm ? QMessageBox::Yes : QMessageBox::Cancel)->click();
        } else {
            if (box->windowTitle() == "Unbonding error") error = box->text();
            else unexpected = true;
            box->accept();
        }
    });
    QTimer watchdog;
    watchdog.setSingleShot(true);
    QObject::connect(&watchdog, &QTimer::timeout, [&]() {
        unexpected = true;
        if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dialog->reject();
    });
    dialogs.start();
    watchdog.start(5000);
    QVERIFY(QMetaObject::invokeMethod(&settings, all ? "unbondAll" : "unbondSelected", Qt::DirectConnection));
    dialogs.stop();
    watchdog.stop();
    QVERIFY(!unexpected);
    QVERIFY(!confirmation.isEmpty());
    QCOMPARE(confirmation.contains("Automatic staking will be disabled"), all);
    if (confirm) QCOMPARE(error.count("chain is still synchronizing"), all ? 2 : 1);
    else QVERIFY(error.isEmpty());
    const bool expected = enabled && !(all && confirm);
    QCOMPARE(toggle->isChecked(), expected);
    QCOMPARE(model.wallet().isStakingEnabled(), expected);
    QCOMPARE(model.wallet().getStakingReserveBalance(), reserve);
    QVERIFY(QMetaObject::invokeMethod(&settings, "on_okButton_clicked", Qt::DirectConnection));
    QCOMPARE(settings.result(), int(QDialog::Accepted));
    QCOMPARE(model.wallet().isStakingEnabled(), expected);
    QCOMPARE(model.wallet().getStakingReserveBalance(), reserve);
}
catch (const std::exception& error)
{
    QFAIL(error.what());
}

void UIDisplayTests::popupFrames()
{
    RestoreTheme restore;
    const QIcon icon = WalletTheme::icon("wallet");
    std::unique_ptr<const PlatformStyle> style(PlatformStyle::instantiate("other"));
    const QIcon legacyIcon = style->TextColorIcon(":/icons/export");
    QWidget host;
    host.resize(500, 320);
    QDialog embedded(&host, Qt::Widget);
    embedded.setWindowFlags(Qt::Widget);
    QVERIFY(!embedded.isWindow());
    embedded.resize(250, 180);
    QDialog popup(&host);
    popup.resize(320, 220);
    for (const QString& id : WalletTheme::themeIds()) {
        QVERIFY(WalletTheme::setTheme(id));
        QVERIFY(!qApp->styleSheet().contains('@'));
        using Color = WalletTheme::Color;
        for (const Color background : {Color::Window, Color::Surface}) {
            QVERIFY(Contrast(WalletTheme::color(Color::Text), WalletTheme::color(background)) >= 4.5);
            QVERIFY(Contrast(WalletTheme::color(Color::Muted), WalletTheme::color(background)) >= 4.5);
        }
        QVERIFY(Contrast(WalletTheme::color(Color::Primary), WalletTheme::color(Color::PrimaryText)) >= 4.5);
        for (const auto& item : {qMakePair(icon, Color::Icon), qMakePair(legacyIcon, Color::Text)}) {
            const QImage image = item.first.pixmap(24, 24).toImage();
            bool colored = false;
            for (int y = 0; y < image.height() && !colored; ++y) {
                for (int x = 0; x < image.width(); ++x) {
                    if (image.pixelColor(x, y).alpha() != 255) continue;
                    QCOMPARE(image.pixelColor(x, y).name(), WalletTheme::color(item.second).name());
                    colored = true;
                    break;
                }
            }
            QVERIFY(colored);
        }
        host.show();
        embedded.show();
        popup.show();
        QCoreApplication::processEvents();
        QVERIFY(popup.property("walletPopup").toBool());
        QVERIFY(!embedded.property("walletPopup").toBool());
        QVERIFY(!host.property("walletPopup").toBool());
        const QImage image = popup.grab().toImage();
        QCOMPARE(image.pixelColor(0, 0).name(), WalletTheme::color(Color::PopupBorder).name());
        QVERIFY(image.pixelColor(0, 0) != image.pixelColor(10, 10));
        popup.hide();
    }
}

void UIDisplayTests::confirmationBadges()
{
    QStandardItemModel model(1, 1);
    const QModelIndex index = model.index(0, 0);
    const auto check = [&](TransactionStatus::Status status, qint64 depth,
                           const QString& text, bool confirmed) {
        model.setData(index, status, TransactionTableModel::StatusRole);
        model.setData(index, depth, TransactionTableModel::DepthRole);
        QCOMPARE(TransactionStatusDelegate::badgeText(index), text);
        QCOMPARE(TransactionStatusDelegate::isConfirmed(index), confirmed);
    };

    check(TransactionStatus::Unconfirmed, 0, QStringLiteral("Unconfirmed"), false);
    check(TransactionStatus::Offline, 0, QStringLiteral("Unconfirmed"), false);
    check(TransactionStatus::OpenUntilBlock, 0, QStringLiteral("Unconfirmed"), false);
    check(TransactionStatus::OpenUntilDate, 0, QStringLiteral("Unconfirmed"), false);
    check(TransactionStatus::Confirming, 1, QStringLiteral("Confirmed"), true);
    check(TransactionStatus::Confirmed, 6, QStringLiteral("Confirmed"), true);
    check(TransactionStatus::Immature, 1, QStringLiteral("Confirmed"), true);
    check(TransactionStatus::MaturesWarning, 1, QStringLiteral("Confirmed"), true);
    check(TransactionStatus::Offline, 2, QStringLiteral("Confirmed"), true);
    check(TransactionStatus::Conflicted, -1, QStringLiteral("Conflicted"), false);
    check(TransactionStatus::Abandoned, 0, QStringLiteral("Abandoned"), false);
    check(TransactionStatus::NotAccepted, 0, QStringLiteral("Not accepted"), false);
    check(TransactionStatus::Confirmed, 0, QStringLiteral("Unconfirmed"), false);
}

void UIDisplayTests::badgeRendering()
{
    QStandardItemModel model(1, 1);
    const QModelIndex index = model.index(0, 0);
    QFont font;
    font.setPointSize(11);
    model.setData(index, TransactionStatus::Confirmed, TransactionTableModel::StatusRole);
    model.setData(index, 1, TransactionTableModel::DepthRole);

    const QSize size = TransactionStatusDelegate::badgeSize(index, font);
    QVERIFY(size.width() <= TransactionStatusDelegate::maximumBadgeSize(font).width());
    QVERIFY(size.width() >= QFontMetrics(font).horizontalAdvance(QStringLiteral("Confirmed")) + 20);
    QImage image(size + QSize(8, 8), QImage::Format_ARGB32);
    const QRect rect(QPoint(4, 4), size);
    const auto render = [&]() {
        image.fill(Qt::transparent);
        QPainter painter(&image);
        TransactionStatusDelegate::paintBadge(&painter, rect, index, font);
    };
    render();
    QCOMPARE(image.pixelColor(rect.left() + 5, rect.center().y()), QColor("#15372a"));
    QCOMPARE(image.pixelColor(0, 0).alpha(), 0);

    model.setData(index, TransactionStatus::Unconfirmed, TransactionTableModel::StatusRole);
    model.setData(index, 0, TransactionTableModel::DepthRole);
    render();
    QCOMPARE(image.pixelColor(rect.left() + 5, rect.center().y()), QColor("#421f2a"));

    font.setPointSize(24);
    const QSize larger = TransactionStatusDelegate::badgeSize(index, font);
    QVERIFY(larger.width() > size.width());
    QVERIFY(larger.height() > size.height());
}

void UIDisplayTests::numericBondSorting()
{
    QTableWidget table(4, 4);
    table.setSelectionBehavior(QAbstractItemView::SelectRows);
    table.setHorizontalHeaderLabels(QStringList() << QStringLiteral("Amount")
        << QStringLiteral("Confirmations") << QStringLiteral("Blocks to unlock")
        << QStringLiteral("Outpoint"));
    const qint64 values[4][3] = {
        {10000000000, 1000, 100}, {2000000000, 9, 10},
        {9000000000, 80, 2}, {20000000000000000, 2, std::numeric_limits<qint64>::max()}
    };
    const QString amounts[] = {QStringLiteral("10,000 XVG"), QStringLiteral("2,000 XVG"),
        QStringLiteral("9,000 XVG"), QStringLiteral("20,000,000,000 XVG")};
    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 3; ++column) {
            const QString text = column == 0 ? amounts[row] : column == 2 && row == 3
                ? QStringLiteral("Pending") : QString::number(values[row][column]);
            auto* item = new NumericTableWidgetItem(text, values[row][column]);
            item->setData(Qt::UserRole, row);
            item->setData(Qt::UserRole + 1, row + 10);
            item->setData(Qt::UserRole + 2, true);
            table.setItem(row, column, item);
        }
        table.setItem(row, 3, new QTableWidgetItem(QString::number(row)));
    }
    table.setSortingEnabled(true);
    table.sortByColumn(0, Qt::DescendingOrder);
    table.selectRow(1);
    const int selected = table.item(1, 0)->data(Qt::UserRole).toInt();
    const auto verify = [&](int column, Qt::SortOrder order) {
        for (int row = 0; row < 4; ++row) {
            const int id = table.item(row, 0)->data(Qt::UserRole).toInt();
            QCOMPARE(table.item(row, 3)->text(), QString::number(id));
            QCOMPARE(table.item(row, 0)->data(Qt::UserRole + 1).toInt(), id + 10);
            QVERIFY(table.item(row, 0)->data(Qt::UserRole + 2).toBool());
            if (row > 0) {
                const qint64 previous = table.item(row - 1, column)->data(NumericTableWidgetItem::SortValueRole).toLongLong();
                const qint64 current = table.item(row, column)->data(NumericTableWidgetItem::SortValueRole).toLongLong();
                QVERIFY(order == Qt::AscendingOrder ? previous <= current : previous >= current);
            }
        }
        const QModelIndexList selection = table.selectionModel()->selectedRows();
        QCOMPARE(selection.size(), 1);
        QCOMPARE(table.item(selection.front().row(), 0)->data(Qt::UserRole).toInt(), selected);
    };
    table.resize(640, 240);
    table.show();
    QCoreApplication::processEvents();
    for (int column = 0; column < 3; ++column) {
        table.sortItems(column, Qt::AscendingOrder);
        verify(column, Qt::AscendingOrder);
        QHeaderView* header = table.horizontalHeader();
        QTest::mouseClick(header->viewport(), Qt::LeftButton, Qt::NoModifier,
            QPoint(header->sectionViewportPosition(column) + header->sectionSize(column) / 2,
                   header->height() / 2));
        QCOMPARE(header->sortIndicatorSection(), column);
        QCOMPARE(header->sortIndicatorOrder(), Qt::DescendingOrder);
        verify(column, Qt::DescendingOrder);
    }
}
