// Copyright (c) 2026 The Verge Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#if defined(HAVE_CONFIG_H)
#include <config/verge-config.h>
#endif

#include <qt/chatkeyqr.h>
#include <qt/third_party/bc-ur/cbor-lite.hpp>
#include <qt/third_party/bc-ur/ur-encoder.hpp>
#include <qt/third_party/cgif/cgif.h>
#include <smsg/pqcrypto.h>

#include <QCoreApplication>
#include <QPainter>
#include <QPolygonF>
#include <QSaveFile>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
#include <memory>

#ifdef USE_QRCODE
#include <qrencode.h>
#endif

constexpr int ChatkeyQR::FRAME_INTERVAL_MS;
constexpr int ChatkeyQR::MAX_PAYLOAD_BYTES;
constexpr int ChatkeyQR::MAX_FRAMES;
constexpr int ChatkeyQR::QUIET_MODULES;

namespace {
QString Error(const char* text)
{
    return QCoreApplication::translate("ChatkeyQR", text);
}

int WriteGIF(void* context, const uint8_t* data, size_t size)
{
    QSaveFile* file = static_cast<QSaveFile*>(context);
    return file->write(reinterpret_cast<const char*>(data), qint64(size)) == qint64(size) ? 0 : -1;
}
} // namespace

bool ChatkeyQR::setURI(const QString& uri, QString& error)
{
    m_frames.clear();
    m_width = 0;
    error.clear();
#ifndef USE_QRCODE
    Q_UNUSED(uri);
    error = Error("QR code support is not available in this build.");
    return false;
#else
    const QByteArray payload = uri.toUtf8();
    const QUrl parsed(uri, QUrl::StrictMode);
    const QUrlQuery query(parsed);
    smsg::PQMessagingPublicKey public_key;
    if (payload.isEmpty() || payload.size() > MAX_PAYLOAD_BYTES || !parsed.isValid() ||
        parsed.scheme() != QStringLiteral("verge") || parsed.path().isEmpty() ||
        !smsg::DecodePQChatKey(query.queryItemValue(QStringLiteral("chatkey"), QUrl::FullyDecoded).toStdString(), public_key)) {
        error = Error("Invalid or oversized chatkey URI.");
        return false;
    }

    try {
        const ur::ByteVector bytes(payload.begin(), payload.end());
        ur::ByteVector cbor;
        CborLite::encodeBytes(cbor, bytes);
        ur::UREncoder encoder(ur::UR("bytes", cbor), 160);
        const size_t count = encoder.is_single_part() ? 1 : encoder.seq_len() * 2;
        if (count > MAX_FRAMES) {
            error = Error("Chatkey animation has too many frames.");
            return false;
        }

        QVector<Frame> frames;
        int version = 0;
        for (size_t i = 0; i < count; ++i) {
            Frame frame;
            frame.payload = QString::fromStdString(encoder.next_part()).toUpper();
            const QByteArray text = frame.payload.toLatin1();
            std::unique_ptr<QRcode, decltype(&QRcode_free)> code(
                QRcode_encodeString(text.constData(), 0, QR_ECLEVEL_H, QR_MODE_8, 1), QRcode_free);
            if (!code) {
                error = Error("Unable to encode a chatkey QR frame.");
                return false;
            }
            version = std::max(version, code->version);
            frames.push_back(std::move(frame));
        }
        // All frames use one symbol size, even when sequence-number lengths differ.
        for (Frame& frame : frames) {
            const QByteArray text = frame.payload.toLatin1();
            std::unique_ptr<QRcode, decltype(&QRcode_free)> code(
                QRcode_encodeString(text.constData(), version, QR_ECLEVEL_H, QR_MODE_8, 1), QRcode_free);
            if (!code) {
                error = Error("Unable to encode a chatkey QR frame.");
                return false;
            }
            m_width = code->width;
            frame.modules = QByteArray(reinterpret_cast<const char*>(code->data), m_width * m_width);
        }
        m_frames = std::move(frames);
        return true;
    } catch (const std::exception&) {
        m_width = 0;
        error = Error("Unable to prepare the chatkey animation.");
        return false;
    }
#endif
}

QString ChatkeyQR::framePayload(int index) const
{
    return index >= 0 && index < frameCount() ? m_frames[index].payload : QString();
}

QImage ChatkeyQR::frameImage(int index, int scale) const
{
    if (index < 0 || index >= frameCount() || scale < 1 || scale > 8) return QImage();
    const QByteArray& modules = m_frames[index].modules;
    QImage image(moduleCount() * scale, moduleCount() * scale, QImage::Format_RGB32);
    image.fill(Qt::white);
    QPainter painter(&image);
    painter.setPen(Qt::NoPen);
    painter.setBrush(Qt::black);
    for (int y = 0; y < m_width; ++y) {
        for (int x = 0; x < m_width; ++x) {
            if (modules[y * m_width + x] & 1) {
                painter.drawRect((x + QUIET_MODULES) * scale, (y + QUIET_MODULES) * scale, scale, scale);
            }
        }
    }
    painter.save();
    painter.translate(image.width() / 2.0, image.height() / 2.0);
    painter.scale(scale, scale);
    const qreal w = std::min(qreal(22), m_width * 0.25);
    const qreal h = w * 0.8;
    const QPolygonF outline(QVector<QPointF>{
        {-w / 2, -h / 2}, {-w * 0.28, -h / 2}, {0, h * 0.18},
        {w * 0.28, -h / 2}, {w / 2, -h / 2}, {w * 0.09, h / 2}, {-w * 0.09, h / 2}});
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(Qt::white, 0.9, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
    painter.drawPolygon(outline);
    painter.setPen(QPen(Qt::black, 0.25, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
    painter.drawPolygon(outline);
    painter.restore();

    // libqrencode documents bit 7 as functional (non-data) modules. Never cover these.
    for (int y = 0; y < m_width; ++y) {
        for (int x = 0; x < m_width; ++x) {
            const unsigned char module = modules[y * m_width + x];
            if (module & 0x80) {
                painter.fillRect((x + QUIET_MODULES) * scale, (y + QUIET_MODULES) * scale,
                                 scale, scale, module & 1 ? Qt::black : Qt::white);
            }
        }
    }
    return image;
}

bool ChatkeyQR::saveGIF(const QString& filename, QString& error) const
{
    error.clear();
    if (m_frames.isEmpty()) {
        error = Error("No chatkey animation is available.");
        return false;
    }
    QSaveFile output(filename);
    if (!output.open(QIODevice::WriteOnly)) {
        error = output.errorString();
        return false;
    }
    uint8_t palette[] = {255, 255, 255, 0, 0, 0};
    CGIF_Config config{};
    config.width = config.height = uint16_t(moduleCount() * 6);
    config.pGlobalPalette = palette;
    config.numGlobalPaletteEntries = 2;
    config.attrFlags = CGIF_ATTR_IS_ANIMATED;
    config.genFlags = CGIF_GEN_KEEP_IDENT_FRAMES;
    config.numLoops = CGIF_INFINITE_LOOP;
    config.pWriteFn = WriteGIF;
    config.pContext = &output;
    CGIF* gif = cgif_newgif(&config);
    if (!gif) {
        output.cancelWriting();
        error = Error("Unable to create the animated GIF.");
        return false;
    }
    bool success = true;
    for (int i = 0; i < frameCount(); ++i) {
        const QImage image = frameImage(i);
        if (image.isNull()) {
            success = false;
            break;
        }
        QByteArray pixels(image.width() * image.height(), 0);
        for (int y = 0; y < image.height(); ++y) {
            const QRgb* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
            for (int x = 0; x < image.width(); ++x) {
                pixels[y * image.width() + x] = row[x] == qRgb(255, 255, 255) ? 0 : 1;
            }
        }
        CGIF_FrameConfig frame{};
        frame.pImageData = reinterpret_cast<uint8_t*>(pixels.data());
        frame.delay = FRAME_INTERVAL_MS / 10;
        if (cgif_addframe(gif, &frame) != CGIF_OK) {
            success = false;
            break;
        }
    }
    success = cgif_close(gif) == CGIF_OK && success;
    if (!success) {
        output.cancelWriting();
        error = Error("Unable to write the animated GIF.");
        return false;
    }
    if (!output.commit()) {
        error = output.errorString();
        return false;
    }
    return true;
}
