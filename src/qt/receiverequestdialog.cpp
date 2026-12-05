// Copyright (c) 2009-2017 The Bitcoin Core developers
// Copyright (c) 2018-2025 The Verge Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/receiverequestdialog.h>
#include <qt/forms/ui_receiverequestdialog.h>

#include <qt/vergeunits.h>
#include <qt/guiconstants.h>
#include <qt/guiutil.h>
#include <qt/optionsmodel.h>
#include <qt/walletmodel.h>
#include <qt/wallettheme.h>

#include <smsg/smessage.h>

#include <QClipboard>
#include <QDrag>
#include <QDialogButtonBox>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QTextDocument>
#include <QUrl>
#include <QTimer>
#include <QToolButton>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QShowEvent>
#include <QResizeEvent>

#if defined(HAVE_CONFIG_H)
#include <config/verge-config.h> /* for USE_QRCODE */
#endif

#ifdef USE_QRCODE
#include <qrencode.h>
#endif


namespace {
QPixmap GetLabelPixmap(const QLabel* label)
{
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
    return label->pixmap(Qt::ReturnByValue);
#else
    const QPixmap* pixmap = label->pixmap();
    return pixmap ? *pixmap : QPixmap();
#endif
}

QString EncodeUriValue(const QString& value)
{
    return QString::fromLatin1(QUrl::toPercentEncoding(value));
}

QString GetLocalChatkey(const QString& address)
{
    std::string publicKey;
    if (smsgModule.GetLocalPublicKey(address.toStdString(), publicKey) != smsg::SMSG_NO_ERROR) {
        return QString();
    }
    return QString::fromStdString(publicKey);
}

QString FormatChatkeyURI(const QString& address, const QString& chatkey, const QString& label)
{
    QString uri = QStringLiteral("verge:%1?chatkey=%2").arg(address, EncodeUriValue(chatkey));
    if (!label.isEmpty()) {
        uri += QStringLiteral("&label=%1").arg(EncodeUriValue(label));
    }
    return uri;
}

QString DialogURIForRecipient(const SendCoinsRecipient& info, const QString& chatkey)
{
    if (!chatkey.isEmpty()) {
        return FormatChatkeyURI(info.address, chatkey, info.label);
    }
    return GUIUtil::formatVERGEURI(info);
}
} // namespace

QRImageWidget::QRImageWidget(QWidget *parent):
    QLabel(parent), contextMenu(new QMenu(this)), animationTimer(new QTimer(this))
{
    saveAction = contextMenu->addAction(tr("&Save Image..."), this, SLOT(saveImage()));
    copyAction = contextMenu->addAction(tr("&Copy Image"), this, SLOT(copyImage()));
    animationTimer->setObjectName("ChatkeyQRFrameTimer");
    animationTimer->setInterval(ChatkeyQR::FRAME_INTERVAL_MS);
    connect(animationTimer, &QTimer::timeout, this, [this]() {
        if (!isAnimated()) return;
        frameIndex = (frameIndex + 1) % animation.frameCount();
        renderFrame();
    });
}

QImage QRImageWidget::exportImage()
{
    if (isAnimated()) return animation.frameImage(frameIndex);
    const QPixmap exported = property("qrExportImage").value<QPixmap>();
    if (!exported.isNull()) return exported.toImage();
    const QPixmap pm = GetLabelPixmap(this);
    if (pm.isNull())
        return QImage();
    return pm.toImage();
}

bool QRImageWidget::setChatkeyURI(const QString& uri, QString& error)
{
    clearAnimation();
    if (!animation.setURI(uri, error)) return false;
    animationURI = uri;
    setMinimumHeight(std::max(minimumHeight(), animation.moduleCount() * 4));
    saveAction->setText(tr("Save Animated &GIF..."));
    copyAction->setText(tr("Copy Chatkey &URI"));
    if (animationControls) animationControls->show();
    renderFrame();
    updateAnimationState();
    return true;
}

void QRImageWidget::clearAnimation()
{
    animationTimer->stop();
    animation = ChatkeyQR();
    animationURI.clear();
    frameIndex = 0;
    paused = false;
    setProperty("qrExportImage", QVariant());
    clear();
    saveAction->setText(tr("&Save Image..."));
    copyAction->setText(tr("&Copy Image"));
    if (animationControls) animationControls->hide();
}

QWidget* QRImageWidget::createAnimationControls(QWidget* parent)
{
    if (animationControls) return animationControls;
    animationControls = new QWidget(parent);
    animationControls->setObjectName("ChatkeyQRControls");
    QHBoxLayout* layout = new QHBoxLayout(animationControls);
    layout->setContentsMargins(4, 0, 4, 0);
    pauseButton = new QToolButton(animationControls);
    pauseButton->setObjectName("ChatkeyQRPause");
    pauseButton->setFixedSize(36, 32);
    pauseButton->setAutoRaise(true);
    connect(pauseButton, &QToolButton::clicked, this, [this]() {
        paused = !paused;
        updateAnimationState();
    });
    frameCounter = new QLabel(animationControls);
    frameCounter->setObjectName("ChatkeyQRFrameCounter");
    frameCounter->setFont(WalletTheme::fixedFont(10));
    frameCounter->setFixedWidth(frameCounter->fontMetrics().boundingRect(QStringLiteral("128 / 128")).width() + 8);
    layout->addStretch();
    layout->addWidget(pauseButton);
    layout->addWidget(frameCounter);
    layout->addStretch();
    animationControls->setVisible(isAnimated());
    updateAnimationState();
    renderFrame();
    return animationControls;
}

void QRImageWidget::renderFrame()
{
    if (!isAnimated()) return;
    const int available = std::max(1, std::min(contentsRect().width(), contentsRect().height()));
    const int scale = std::max(1, std::min(6, available / animation.moduleCount()));
    setPixmap(QPixmap::fromImage(animation.frameImage(frameIndex, scale)));
    if (frameCounter) frameCounter->setText(QStringLiteral("%1 / %2").arg(frameIndex + 1).arg(animation.frameCount()));
}

void QRImageWidget::updateAnimationState()
{
    if (pauseButton) {
        pauseButton->setIcon(WalletTheme::icon(paused ? "play" : "pause"));
        pauseButton->setToolTip(paused ? tr("Resume animation") : tr("Pause animation"));
        pauseButton->setAccessibleName(pauseButton->toolTip());
    }
    if (isAnimated() && isVisible() && !paused) animationTimer->start();
    else animationTimer->stop();
}

void QRImageWidget::showEvent(QShowEvent* event)
{
    QLabel::showEvent(event);
    updateAnimationState();
}

void QRImageWidget::hideEvent(QHideEvent* event)
{
    animationTimer->stop();
    QLabel::hideEvent(event);
}

void QRImageWidget::resizeEvent(QResizeEvent* event)
{
    QLabel::resizeEvent(event);
    renderFrame();
}

void QRImageWidget::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && !GetLabelPixmap(this).isNull())
    {
        event->accept();
        QMimeData *mimeData = new QMimeData;
        if (isAnimated()) mimeData->setText(animationURI);
        else mimeData->setImageData(exportImage());

        QDrag *drag = new QDrag(this);
        drag->setMimeData(mimeData);
        drag->exec();
    } else {
        QLabel::mousePressEvent(event);
    }
}

void QRImageWidget::saveImage()
{
    if (GetLabelPixmap(this).isNull())
        return;
    const bool animated = isAnimated();
    const bool wasActive = animationTimer->isActive();
    animationTimer->stop();
    QString fn = GUIUtil::getSaveFileName(this, animated ? tr("Save Animated Chatkey") : tr("Save QR Code"),
        animated ? QStringLiteral("chatkey.gif") : QString(), animated ? tr("Animated GIF (*.gif)") : tr("PNG Image (*.png)"), nullptr);
    if (!fn.isEmpty())
    {
        QString error;
        const bool saved = animated ? animation.saveGIF(fn, error) : exportImage().save(fn);
        if (!saved) QMessageBox::warning(this, tr("Save QR code failed"), error.isEmpty() ? tr("Unable to save the QR image.") : error);
    }
    if (wasActive) updateAnimationState();
}

void QRImageWidget::copyImage()
{
    if (GetLabelPixmap(this).isNull())
        return;
    if (isAnimated()) GUIUtil::setClipboard(animationURI);
    else QApplication::clipboard()->setImage(exportImage());
}

void QRImageWidget::contextMenuEvent(QContextMenuEvent *event)
{
    if (GetLabelPixmap(this).isNull())
        return;
    contextMenu->exec(event->globalPos());
}

ReceiveRequestDialog::ReceiveRequestDialog(QWidget *parent) :
    QDialog(parent),
    ui(new Ui::ReceiveRequestDialog),
    model(0),
    requestMode(PaymentRequest)
{
    ui->setupUi(this);
    setMinimumSize(560, 660);
    ui->lblQRCode->setObjectName("ReceiveRequestQRCode");
    ui->verticalLayout_3->insertWidget(1, ui->lblQRCode->createAnimationControls(this));
    ui->outUri->setObjectName("ReceiveRequestDetails");
    ui->outUri->setReadOnly(true);
    ui->outUri->document()->setDocumentMargin(14);
    ui->btnCopyURI->setObjectName("ReceiveRequestActionButton");
    ui->btnCopyAddress->setObjectName("ReceiveRequestActionButton");
    ui->btnSaveAs->setObjectName("ReceiveRequestActionButton");
    if (QPushButton* close_button = ui->buttonBox->button(QDialogButtonBox::Close)) {
        close_button->setObjectName("DialogSecondaryButton");
    }

#ifndef USE_QRCODE
    ui->btnSaveAs->setVisible(false);
    ui->lblQRCode->setVisible(false);
#endif

    connect(ui->btnSaveAs, SIGNAL(clicked()), ui->lblQRCode, SLOT(saveImage()));
}

ReceiveRequestDialog::~ReceiveRequestDialog()
{
    delete ui;
}

bool ReceiveRequestDialog::preparePQChatkey(QWidget* parent, WalletModel* model, const QString& address)
{
    if (!model) return false;
    auto unlocked = model->requestUnlock();
    if (!unlocked.isValid()) return false;
    std::string key;
    if (smsgModule.GetLocalPublicKey(address.toStdString(), key, true) != smsg::SMSG_NO_ERROR) {
        QMessageBox::warning(parent, tr("PQ messaging keys"), tr("Unable to save PQ messaging keys. ML-KEM-768 and ML-DSA-44 support is required."));
        return false;
    }
    if (QMessageBox::question(parent, tr("Back up PQ messaging keys"),
        tr("These new messaging keys are not recoverable from an older backup or the HD seed. Save a full wallet backup before sharing the chatkey."),
        QMessageBox::Save | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Save) return false;
    const QString filename = GUIUtil::getSaveFileName(parent, tr("Back up wallet for PQ messaging"),
        QStringLiteral("wallet-pq-messaging.dat"), tr("Wallet Data (*.dat)"), nullptr);
    if (filename.isEmpty()) return false;
    if (!model->wallet().backupWallet(filename.toLocal8Bit().constData())) {
        QMessageBox::critical(parent, tr("Backup failed"), tr("The keys are saved in the wallet, but the backup failed. The chatkey has not been displayed. Choose a folder you can write to and try again."));
        return false;
    }
    return true;
}

void ReceiveRequestDialog::setModel(WalletModel *_model)
{
    this->model = _model;

    if (_model)
        connect(_model->getOptionsModel(), SIGNAL(displayUnitChanged(int)), this, SLOT(update()));

    // update the display unit if necessary
    update();
}

void ReceiveRequestDialog::setInfo(const SendCoinsRecipient &_info)
{
    setInfo(_info, PaymentRequest);
}

void ReceiveRequestDialog::setInfo(const SendCoinsRecipient &_info, RequestMode mode)
{
    this->info = _info;
    this->requestMode = mode;
    update();
}

void ReceiveRequestDialog::update()
{
    if(!model)
        return;
    QString target = info.label;
    if(target.isEmpty())
        target = info.address;
    const QString chatkey = GetLocalChatkey(info.address);
    const bool isChatkey = requestMode == ChatkeyRequest && !chatkey.isEmpty();
    setWindowTitle(isChatkey ? tr("Share chatkey for %1").arg(target) : tr("Request payment to %1").arg(target));

    QString uri = DialogURIForRecipient(info, isChatkey ? chatkey : QString());
    ui->btnSaveAs->setEnabled(false);
    ui->btnSaveAs->setText(isChatkey ? tr("Save GIF...") : tr("Save Image..."));
    ui->btnCopyAddress->setText(isChatkey ? tr("Copy Chatkey") : tr("Copy Address"));
    QString html;
    html += "<html><font face='verdana, arial, helvetica, sans-serif'>";
    html += "<b>" + (isChatkey ? tr("Chatkey information") : tr("Payment information")) + "</b><br>";
    html += "<b>"+tr("URI")+"</b>: ";
    html += "<a href=\""+uri+"\">" + GUIUtil::HtmlEscape(uri) + "</a><br>";
    if (isChatkey) {
        html += "<b>"+tr("Chatkey")+"</b>: " + GUIUtil::HtmlEscape(chatkey) + "<br>";
        smsg::PQMessagingPublicKey key;
        if (smsg::DecodePQChatKey(chatkey.toStdString(), key))
            html += "<b>" + tr("PQ fingerprint") + "</b>: " + QString::fromStdString(key.Fingerprint().GetHex()) + "<br>";
    } else {
        html += "<b>"+tr("Address")+"</b>: " + GUIUtil::HtmlEscape(info.address) + "<br>";
    }
    if(info.amount && !isChatkey)
        html += "<b>"+tr("Amount")+"</b>: " + VERGEUnits::formatHtmlWithUnit(model->getOptionsModel()->getDisplayUnit(), info.amount) + "<br>";
    if(!info.label.isEmpty())
        html += "<b>"+tr("Label")+"</b>: " + GUIUtil::HtmlEscape(info.label) + "<br>";
    if(!info.message.isEmpty() && !isChatkey)
        html += "<b>"+tr("Message")+"</b>: " + GUIUtil::HtmlEscape(info.message) + "<br>";
    if(model->isMultiwallet()) {
        html += "<b>"+tr("Wallet")+"</b>: " + GUIUtil::HtmlEscape(model->getWalletName()) + "<br>";
    }
    ui->outUri->setText(html);

#ifdef USE_QRCODE
    ui->lblQRCode->clearAnimation();
    ui->lblQRCode->setText("");
    if (isChatkey) {
        QString error;
        ui->lblQRCode->setMinimumHeight(360);
        if (ui->lblQRCode->setChatkeyURI(uri, error)) ui->btnSaveAs->setEnabled(true);
        else ui->lblQRCode->setText(error);
        return;
    }
    ui->lblQRCode->setMinimumHeight(320);
    if(!uri.isEmpty())
    {
        // limit URI length
        if (uri.length() > (isChatkey ? int(smsg::PQ_CHATKEY_MAX_SIZE + 256) : MAX_URI_LENGTH))
        {
            ui->lblQRCode->setText(tr("Resulting URI too long, try to reduce the text for label / message."));
        } else {
            QRcode *code = QRcode_encodeString(uri.toUtf8().constData(), 0, QR_ECLEVEL_L, QR_MODE_8, 1);
            if (!code)
            {
                ui->lblQRCode->setText(tr("Error encoding URI into QR Code."));
                return;
            }
            QImage qrImage = QImage(code->width + 8, code->width + 8, QImage::Format_RGB32);
            qrImage.fill(0xffffff);
            unsigned char *p = code->data;
            for (int y = 0; y < code->width; y++)
            {
                for (int x = 0; x < code->width; x++)
                {
                    qrImage.setPixel(x + 4, y + 4, ((*p & 1) ? 0x0 : 0xffffff));
                    p++;
                }
            }
            QRcode_free(code);

            QImage qrAddrImage = QImage(QR_IMAGE_SIZE, QR_IMAGE_SIZE+20, QImage::Format_RGB32);
            qrAddrImage.fill(0xffffff);
            QPainter painter(&qrAddrImage);
            painter.drawImage(0, 0, qrImage.scaled(QR_IMAGE_SIZE, QR_IMAGE_SIZE));
            QFont font = GUIUtil::fixedPitchFont();
            QRect paddedRect = qrAddrImage.rect();

            // calculate ideal font size
            const QString qrCaption = info.address;
            qreal font_size = GUIUtil::calculateIdealFontSize(paddedRect.width() - 20, qrCaption, font);
            font.setPointSizeF(font_size);

            painter.setFont(font);
            paddedRect.setHeight(QR_IMAGE_SIZE+12);
            painter.drawText(paddedRect, Qt::AlignBottom|Qt::AlignCenter, qrCaption);
            painter.end();

            ui->lblQRCode->setPixmap(QPixmap::fromImage(qrAddrImage));
            ui->btnSaveAs->setEnabled(true);
        }
    }
#endif
}

void ReceiveRequestDialog::on_btnCopyURI_clicked()
{
    GUIUtil::setClipboard(DialogURIForRecipient(info, requestMode == ChatkeyRequest ? GetLocalChatkey(info.address) : QString()));
}

void ReceiveRequestDialog::on_btnCopyAddress_clicked()
{
    const QString chatkey = requestMode == ChatkeyRequest ? GetLocalChatkey(info.address) : QString();
    GUIUtil::setClipboard(chatkey.isEmpty() ? info.address : chatkey);
}
