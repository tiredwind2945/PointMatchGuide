#include "custom_widgets/wrappinglabel.h"
#include <QEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QStyle>
#include <QStyleOption>
#include <QTextLayout>
#include <QTimer>
#include <QtMath>

namespace {
qreal prepareLayout(QTextLayout &layout, int width)
{
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout.setTextOption(option);
    layout.beginLayout();
    qreal height = 0;
    while (true) {
        QTextLine line = layout.createLine();
        if (!line.isValid()) break;
        line.setLineWidth(qMax(1,width));
        line.setPosition(QPointF(0,height));
        height += line.height();
    }
    layout.endLayout();
    return height;
}
}

WrappingLabel::WrappingLabel(QWidget *parent) : QLabel(parent)
{
    setWordWrap(true);
    setTextFormat(Qt::PlainText);
    setAlignment(Qt::AlignLeft|Qt::AlignTop);
    setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Minimum);
}

QSize WrappingLabel::sizeHint() const
{
    const int preferredWidth = 320;
    return QSize(preferredWidth,heightForWidth(preferredWidth));
}

QSize WrappingLabel::minimumSizeHint() const
{
    return QSize(0,fontMetrics().lineSpacing()+2*margin());
}

int WrappingLabel::heightForWidth(int width) const
{
    const QMargins inset = contentsMargins();
    // Explicit newlines remain line breaks in QTextLayout, not visible glyphs.
    QString displayText = text();
    displayText.replace(QLatin1Char('\n'),QChar::LineSeparator);
    QTextLayout layout(displayText,font());
    const qreal height = prepareLayout(layout,width-inset.left()-inset.right()-2*margin());
    return qMax(fontMetrics().lineSpacing(),qCeil(height))
        +inset.top()+inset.bottom()+2*margin();
}

void WrappingLabel::setText(const QString &value)
{
    QLabel::setText(value);
    scheduleHeightUpdate();
}

void WrappingLabel::scheduleHeightUpdate()
{
    if (m_heightUpdatePending) return;
    m_heightUpdatePending = true;
    // Leave resize/layout callbacks before updating the minimum height.
    QTimer::singleShot(0,this,[this]() {
        m_heightUpdatePending = false;
        const int height = heightForWidth(width());
        if (minimumHeight()!=height) setMinimumHeight(height);
        updateGeometry();
        update();
    });
}

void WrappingLabel::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    QStyleOption option;
    option.initFrom(this);
    style()->drawPrimitive(QStyle::PE_Widget,&option,&painter,this);
    const QRect content = contentsRect().adjusted(margin(),margin(),-margin(),-margin());
    QString displayText = text();
    displayText.replace(QLatin1Char('\n'),QChar::LineSeparator);
    QTextLayout layout(displayText,font());
    prepareLayout(layout,content.width());
    painter.setPen(palette().color(foregroundRole()));
    painter.setClipRect(content);
    layout.draw(&painter,content.topLeft());
}

void WrappingLabel::resizeEvent(QResizeEvent *event)
{
    QLabel::resizeEvent(event);
    if (event->size().width()!=event->oldSize().width()) scheduleHeightUpdate();
}

void WrappingLabel::changeEvent(QEvent *event)
{
    QLabel::changeEvent(event);
    if (event->type()==QEvent::FontChange || event->type()==QEvent::StyleChange
        || event->type()==QEvent::ContentsRectChange)
        scheduleHeightUpdate();
}
