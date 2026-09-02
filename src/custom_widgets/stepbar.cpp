#include "custom_widgets/stepbar.h"
#include <QPainter>
#include <QMouseEvent>
#include <QFontMetrics>

StepBar::StepBar(QWidget *parent) : QWidget(parent)
{
    setMinimumHeight(64);
    setCursor(Qt::PointingHandCursor);
}

QSize StepBar::sizeHint() const
{
    return QSize(900,64);
}

void StepBar::setStepCount(int count)
{
    // 非法步数不能导致绘制时除零。
    m_stepCount = qMax(1,count);
    m_currentStep = qBound(1,m_currentStep,m_stepCount);
    updateGeometry();
    update();
}

void StepBar::setCurrentStep(int step)
{
    m_currentStep = qBound(1,step,m_stepCount);
    update();
}

void StepBar::setStepTitles(const QStringList &titles)
{
    m_titles = titles;
    update();
}

QRect StepBar::stepRect(int index) const
{
    // 绘制与命中测试共用边界，整数余数也归属于最后几个单元。
    const int left = width()*index/m_stepCount;
    const int right = width()*(index+1)/m_stepCount;
    return QRect(left,0,right-left,height());
}

void StepBar::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    for (int i=0;i<m_stepCount;++i) {
        const QRect cell = stepRect(i).adjusted(6,8,-6,-8);
        if (cell.width()<30) continue;
        const bool current = i+1==m_currentStep;
        const bool complete = i+1<m_currentStep;
        const QColor color = current ? m_activeColor : complete ? m_completedColor : m_pendingColor;
        if (current) {
            QColor tint = m_activeColor;
            tint.setAlpha(24);
            painter.setPen(Qt::NoPen);
            painter.setBrush(tint);
            painter.drawRoundedRect(cell,8,8);
        }
        const int radius=14;
        const QPoint center(cell.left()+radius+10,cell.center().y());
        QColor fill=color;
        fill.setAlpha(current?64:28);
        painter.setPen(QPen(color,current?2:1));
        painter.setBrush(fill);
        painter.drawEllipse(center,radius,radius);
        QFont numberFont=font();
        numberFont.setPixelSize(14);
        numberFont.setBold(true);
        painter.setFont(numberFont);
        painter.setPen(color);
        if (complete) {
            // 直接绘制勾线，不依赖各平台中文字体是否包含勾选字符。
            painter.setPen(QPen(color,2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            const QPointF check[] = {QPointF(center.x()-5,center.y()),
                QPointF(center.x()-1,center.y()+4),QPointF(center.x()+6,center.y()-4)};
            painter.drawPolyline(check,3);
        } else {
            painter.drawText(QRect(center.x()-radius,center.y()-radius,2*radius,2*radius),
                             Qt::AlignCenter,QString::number(i+1));
        }
        QFont titleFont=font();
        titleFont.setBold(current);
        painter.setFont(titleFont);
        const QRect textRect(center.x()+radius+10,cell.top(),
                             qMax(0,cell.right()-center.x()-radius-18),cell.height());
        // 长标题省略，不跨单元覆盖下一步。
        const QString title=i<m_titles.size()?m_titles[i]:QString();
        painter.drawText(textRect,Qt::AlignVCenter|Qt::AlignLeft,
                         QFontMetrics(titleFont).elidedText(title,Qt::ElideRight,textRect.width()));
    }
}

void StepBar::mousePressEvent(QMouseEvent *event)
{
    if (event->button()!=Qt::LeftButton) return;
    for (int i=0;i<m_stepCount;++i)
        if (stepRect(i).contains(event->pos())) {
            emit stepClicked(i+1);
            return;
        }
}
