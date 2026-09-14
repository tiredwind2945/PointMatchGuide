#pragma once
#include <QByteArray>
#include <QImage>
#include <QString>

namespace QrFrameImage {
struct Result {
    QImage image;
    QString error;
    QString frameLabel;
};
Result encode(const QByteArray &frame);
}
