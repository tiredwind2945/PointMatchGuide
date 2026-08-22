#include "modecard.h"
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
    QColor bg = m_selected ? QColor("#E3F2FD") : QColor("#FFFFFF");
    p.setPen(QPen(QColor("#D8D8D8"), 1));
    p.setBrush(bg);
    p.drawRoundedRect(rect(), kCardRadius, kCardRadius);

    if (width() < 50 || height() < 50)
        return;

    // 内容区域
    QRect content = rect().adjusted(12, 10, -12, -10);
    int so = static_cast<int>(m_sideOffset);
    content.adjust(so, 0, so, 0);

    int y = content.y();

    // 图片区域（上方）：按宽度缩放，保持宽高比
    if (!m_pixmap.isNull())
    {
        int imgW = content.width();
        int imgH = static_cast<int>(
            static_cast<double>(m_pixmap.height()) / m_pixmap.width() * imgW);
        // 图片占内容区高度的 80%，其余留给标题和描述
        int maxImgH = content.height() * 80 / 100;
        if (imgH > maxImgH)
        {
            imgH = maxImgH;
            imgW = static_cast<int>(
                static_cast<double>(m_pixmap.width()) / m_pixmap.height() * imgH);
        }
        QRect imgRect(content.x() + (content.width() - imgW) / 2,
                      y, imgW, imgH);

        // 裁剪圆角：图片区域使用子路径裁剪
        QPainterPath clipPath;
        int r = qMin(6, qMin(imgW, imgH) / 4);
        clipPath.addRoundedRect(imgRect, r, r);
        p.setClipPath(clipPath);
        p.drawPixmap(imgRect, m_pixmap);
        p.setClipping(false);

        y += imgH + 8;
    }

    // 标题
    if (!m_title.isEmpty() && y < content.bottom())
    {
        QFont tf = font();
        tf.setBold(true);
        tf.setPointSize(11);
        p.setFont(tf);
        p.setPen(m_selected ? QColor("#1565C0") : QColor("#212121"));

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
        p.setPen(QColor("#757575"));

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
