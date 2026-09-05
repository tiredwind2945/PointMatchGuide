#include "ui/widgets/modeslideshow/modecard.h"
#include <QPainter>
#include <QPainterPath>
#include <QFontMetrics>
#include <QTextLayout>

ModeCard::ModeCard(QWidget *parent)
    : QWidget(parent)
{
    setMinimumSize(1, 1);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

void ModeCard::setTitle(const QString &title) { m_title = title; update(); }
void ModeCard::setDescription(const QString &desc) { m_description = desc; update(); }
void ModeCard::setPixmap(const QPixmap &pixmap) { m_pixmap = pixmap; update(); }
void ModeCard::setSelected(bool selected) { m_selected = selected; update(); }
void ModeCard::setSideOffset(double offset) { m_sideOffset = offset; update(); }

QString ModeCard::title() const { return m_title; }
QString ModeCard::description() const { return m_description; }
QPixmap ModeCard::pixmap() const { return m_pixmap; }
bool ModeCard::isSelected() const { return m_selected; }
double ModeCard::sideOffset() const { return m_sideOffset; }

ModeCard *ModeCard::snapshot(QWidget *parent) const
{
    auto *copy = new ModeCard(parent);
    copy->setGeometry(geometry());
    copy->m_title = m_title;
    copy->m_description = m_description;
    copy->m_pixmap = m_pixmap;
    copy->m_selected = m_selected;
    copy->m_sideOffset = m_sideOffset;
    copy->resize(size());
    return copy;
}

void ModeCard::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);

    // 圆角背景
    const QColor bg = m_selected ? QColor("#0D2B63") : QColor("#0A235C");
    const QColor border = m_selected ? QColor("#40BEFF") : QColor("#1A4D87");
    p.setPen(QPen(border, m_selected ? 2 : 1));
    p.setBrush(bg);
    p.drawRoundedRect(rect(), kCardRadius, kCardRadius);

    if (width() < 50 || height() < 50)
        return;

    // 内容区域
    QRect content = rect().adjusted(12, 10, -12, -10);
    int so = static_cast<int>(m_sideOffset);
    content.adjust(so, 0, so, 0);

    int y = content.y();

    // 图片使用整个内容区进行等比缩放，确保在固定大小的对话框内尽可能放大。
    // 标题和说明绘制在底部半透明信息层上，不再挤占图片的缩放空间。
    if (!m_pixmap.isNull())
    {
        const QSize imageSize = m_pixmap.size().scaled(content.size(),
                                                       Qt::KeepAspectRatio);
        const int imgW = imageSize.width();
        const int imgH = imageSize.height();
        QRect imgRect(content.x() + (content.width() - imgW) / 2,
                      content.y() + (content.height() - imgH) / 2,
                      imgW, imgH);

        // 裁剪圆角：图片区域使用子路径裁剪
        QPainterPath clipPath;
        int r = qMin(6, qMin(imgW, imgH) / 4);
        clipPath.addRoundedRect(imgRect, r, r);
        p.setClipPath(clipPath);
        p.drawPixmap(imgRect, m_pixmap);
        p.setClipping(false);

        // 信息层覆盖在图片底部，既保留模式说明，也让图片获得完整内容区。
        const int overlayHeight = qMin(92, qMax(58, content.height() / 3));
        const QRect overlayRect(content.x(), content.bottom() - overlayHeight + 1,
                                content.width(), overlayHeight);
        p.fillRect(overlayRect, QColor(10, 35, 92, 232));
        y = overlayRect.y() + 6;
    }

    // 标题
    if (!m_title.isEmpty() && y < content.bottom())
    {
        QFont tf = font();
        tf.setBold(true);
        tf.setPointSize(11);
        p.setFont(tf);
        p.setPen(m_selected ? QColor("#40BEFF") : QColor("#F0FCFF"));

        QFontMetrics fm(tf);
        int titleH = fm.height();
        QRect titleRect(content.x(), y, content.width(), titleH);
        QString elided = fm.elidedText(m_title, Qt::ElideRight, titleRect.width());
        p.drawText(titleRect, Qt::AlignHCenter | Qt::AlignVCenter, elided);
        y += titleH + 6;
    }

    // 描述文字
    if (!m_description.isEmpty() && y < content.bottom())
    {
        QFont df = font();
        df.setPointSize(9);
        p.setPen(QColor("#9FC4FF"));

        int remainH = content.bottom() - y;
        QRect descRect(content.x(), y, content.width(), remainH);
        drawDescription(p, descRect);
    }
}

void ModeCard::drawDescription(QPainter &p, const QRect &rect)
{
    if (rect.isEmpty() || m_description.isEmpty())
        return;

    QFont df = font();
    df.setPointSize(9);
    QFontMetrics fm(df);
    int lineH = fm.height();
    int maxLines = qMax(1, rect.height() / lineH);

    QTextLayout layout(m_description, df);
    QTextOption opt;
    opt.setWrapMode(QTextOption::WordWrap);
    opt.setAlignment(Qt::AlignLeft);
    layout.setTextOption(opt);

    layout.beginLayout();
    int y = 0;
    int lineIdx = 0;
    while (lineIdx < maxLines)
    {
        QTextLine line = layout.createLine();
        if (!line.isValid())
            break;

        line.setLineWidth(rect.width());

        if (lineIdx == maxLines - 1 && layout.lineCount() > maxLines)
        {
            QString text = m_description.mid(line.textStart());
            QString elided = fm.elidedText(text, Qt::ElideRight, rect.width());
            p.drawText(QPointF(rect.x(), rect.y() + y + fm.ascent()), elided);
        }
        else
        {
            p.drawText(QPointF(rect.x(), rect.y() + y + fm.ascent()),
                       m_description.mid(line.textStart(), line.textLength()));
        }
        y += lineH;
        ++lineIdx;
    }
    layout.endLayout();
}
