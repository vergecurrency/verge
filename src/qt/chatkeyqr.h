// Copyright (c) 2026 The Verge Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef VERGE_QT_CHATKEYQR_H
#define VERGE_QT_CHATKEYQR_H

#include <QByteArray>
#include <QImage>
#include <QString>
#include <QVector>

class ChatkeyQR
{
public:
    static constexpr int FRAME_INTERVAL_MS = 250;
    static constexpr int MAX_PAYLOAD_BYTES = 8192;
    static constexpr int MAX_FRAMES = 128;
    static constexpr int QUIET_MODULES = 4;

    bool setURI(const QString& uri, QString& error);
    int frameCount() const { return m_frames.size(); }
    int moduleCount() const { return m_width + 2 * QUIET_MODULES; }
    QString framePayload(int index) const;
    QImage frameImage(int index, int scale = 6) const;
    bool saveGIF(const QString& filename, QString& error) const;

private:
    struct Frame {
        QString payload;
        QByteArray modules;
    };
    QVector<Frame> m_frames;
    int m_width{0};
};

#endif // VERGE_QT_CHATKEYQR_H
