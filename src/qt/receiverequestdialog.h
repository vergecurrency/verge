// Copyright (c) 2009-2017 The Bitcoin Core developers
// Copyright (c) 2018-2025 The Verge Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef VERGE_QT_RECEIVEREQUESTDIALOG_H
#define VERGE_QT_RECEIVEREQUESTDIALOG_H

#include <qt/walletmodel.h>
#include <qt/chatkeyqr.h>

#include <QDialog>
#include <QImage>
#include <QLabel>
#include <QPainter>
#include <QPointer>

namespace Ui {
    class ReceiveRequestDialog;
}

QT_BEGIN_NAMESPACE
class QMenu;
class QTimer;
class QToolButton;
QT_END_NAMESPACE

/* Label widget for QR code. This image can be dragged, dropped, copied and saved
 * to disk.
 */
class QRImageWidget : public QLabel
{
    Q_OBJECT

public:
    explicit QRImageWidget(QWidget *parent = 0);
    QImage exportImage();
    bool setChatkeyURI(const QString& uri, QString& error);
    void clearAnimation();
    bool isAnimated() const { return animation.frameCount() != 0; }
    QWidget* createAnimationControls(QWidget* parent);

public Q_SLOTS:
    void saveImage();
    void copyImage();

protected:
    virtual void mousePressEvent(QMouseEvent *event);
    virtual void contextMenuEvent(QContextMenuEvent *event);
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    QMenu *contextMenu;
    QAction* saveAction;
    QAction* copyAction;
    QTimer* animationTimer;
    ChatkeyQR animation;
    QString animationURI;
    int frameIndex{0};
    bool paused{false};
    QPointer<QWidget> animationControls;
    QPointer<QLabel> frameCounter;
    QPointer<QToolButton> pauseButton;
    void renderFrame();
    void updateAnimationState();
};

class ReceiveRequestDialog : public QDialog
{
    Q_OBJECT

public:
    enum RequestMode {
        PaymentRequest,
        ChatkeyRequest
    };

    explicit ReceiveRequestDialog(QWidget *parent = 0);
    ~ReceiveRequestDialog();

    void setModel(WalletModel *model);
    void setInfo(const SendCoinsRecipient &info);
    void setInfo(const SendCoinsRecipient &info, RequestMode mode);
    /** Persist and enable messaging credentials, then require a successful backup before sharing. */
    static bool preparePQChatkey(QWidget* parent, WalletModel* model, const QString& address);

private Q_SLOTS:
    void on_btnCopyURI_clicked();
    void on_btnCopyAddress_clicked();

    void update();

private:
    Ui::ReceiveRequestDialog *ui;
    WalletModel *model;
    SendCoinsRecipient info;
    RequestMode requestMode;
};

#endif // VERGE_QT_RECEIVEREQUESTDIALOG_H
