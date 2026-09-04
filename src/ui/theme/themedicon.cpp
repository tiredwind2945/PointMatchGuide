#include "themedicon.h"

#include <QPainter>
#include <QPalette>
#include <QPixmap>

namespace {
QPixmap tintedPixmap(const QString &resourcePath, const QColor &color)
{
    QPixmap pixmap(resourcePath);
    if (pixmap.isNull())
        return {};

    QPainter painter(&pixmap);
    painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
    painter.fillRect(pixmap.rect(), color);
    return pixmap;
}
}

QIcon createThemedIcon(const QString &resourcePath, const QPalette &palette)
{
    QIcon icon;
    const QPixmap normal = tintedPixmap(
        resourcePath, palette.color(QPalette::Active, QPalette::Text));
    if (normal.isNull())
        return icon;

    const QPixmap highlighted = tintedPixmap(
        resourcePath, palette.color(QPalette::Active, QPalette::HighlightedText));
    const QPixmap disabled = tintedPixmap(
        resourcePath, palette.color(QPalette::Disabled, QPalette::Text));

    icon.addPixmap(normal, QIcon::Normal);
    icon.addPixmap(highlighted, QIcon::Active);
    icon.addPixmap(highlighted, QIcon::Selected);
    icon.addPixmap(disabled, QIcon::Disabled);
    return icon;
}
