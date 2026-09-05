#include "qrframeimage.h"
#include <BitMatrix.h>
#include <MultiFormatWriter.h>
#include <exception>

QrFrameImage::Result QrFrameImage::encode(const QByteArray &frame)
{
    if (frame.isEmpty() || frame.size() > 2048)
        return {{}, QStringLiteral("二维码帧长度无效。")};
    try {
        std::wstring binary;
        binary.reserve(size_t(frame.size()));
        for (char byte : frame)
            binary.push_back(wchar_t(quint8(byte)));
        const auto matrix = ZXing::MultiFormatWriter(ZXing::BarcodeFormat::QRCode)
            .setEncoding(ZXing::CharacterSet::BINARY).setEccLevel(1).setMargin(4)
            .encode(binary, 420, 420);
        QImage image(matrix.width(), matrix.height(), QImage::Format_Grayscale8);
        if (image.isNull())
            return {{}, QStringLiteral("无法分配二维码图像。")};
        image.fill(255);
        for (int y = 0; y < matrix.height(); ++y)
            for (int x = 0; x < matrix.width(); ++x)
                image.scanLine(y)[x] = matrix.get(x, y) ? 0 : 255;
        return {image, {}};
    } catch (const std::exception &) {
        return {{}, QStringLiteral("二维码生成失败，请重新开始传输。")};
    }
}
