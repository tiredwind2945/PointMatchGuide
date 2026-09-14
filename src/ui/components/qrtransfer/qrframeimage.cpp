#include "qrframeimage.h"
#include <BitMatrix.h>
#include <MultiFormatWriter.h>
#include <exception>

namespace {
QString frameLabel(const QByteArray &frame)
{
    if (frame.size() < 24)
        return QStringLiteral("未知帧");
    const auto type = quint8(frame[5]);
    if (type == 1)
        return QStringLiteral("SESSION 起始帧");
    if (type == 2 && frame.size() >= 28) {
        quint32 index = 0;
        for (int i = 24; i < 28; ++i)
            index = (index << 8) | quint8(frame[i]);
        return QStringLiteral("DATA #%1").arg(index);
    }
    if (type == 3)
        return QStringLiteral("ROUND_END 轮次结束帧");
    if (type == 4)
        return QStringLiteral("FEEDBACK 反馈帧");
    return QStringLiteral("未知帧");
}
}

QrFrameImage::Result QrFrameImage::encode(const QByteArray &frame)
{
    if (frame.isEmpty() || frame.size() > 2048)
        return {{}, QStringLiteral("二维码帧长度无效。"), {}};
    try {
        // Keep PCQR/1 as the payload protocol, but make the QR image payload
        // printable so phone cameras and generic QR scanners can recognize it.
        // The receiver removes this envelope before parsing the binary frame.
        const QByteArray envelope = QByteArrayLiteral("PCQR1:") + frame.toBase64();
        std::wstring text;
        text.reserve(size_t(envelope.size()));
        for (char byte : envelope)
            text.push_back(wchar_t(quint8(byte)));
        const auto matrix = ZXing::MultiFormatWriter(ZXing::BarcodeFormat::QRCode)
            .setEncoding(ZXing::CharacterSet::UTF8).setEccLevel(1).setMargin(4)
            .encode(text, 420, 420);
        QImage image(matrix.width(), matrix.height(), QImage::Format_Grayscale8);
        if (image.isNull())
            return {{}, QStringLiteral("无法分配二维码图像。"), {}};
        image.fill(255);
        for (int y = 0; y < matrix.height(); ++y)
            for (int x = 0; x < matrix.width(); ++x)
                image.scanLine(y)[x] = matrix.get(x, y) ? 0 : 255;
        return {image, {}, frameLabel(frame)};
    } catch (const std::exception &) {
        return {{}, QStringLiteral("二维码生成失败，请重新开始传输。"), {}};
    }
}
