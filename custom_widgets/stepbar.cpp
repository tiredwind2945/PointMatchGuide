#include "stepbar.h"
#include <QPainter>
#include <QMouseEvent>

StepBar::StepBar(QWidget *parent)
    : QWidget(parent)
{
    setMinimumHeight(60);
    setCursor(Qt::PointingHandCursor);
}

QSize StepBar::sizeHint() const
{
    return QSize(800, 60);
}

void StepBar::setStepCount(int count)
{
    m_stepCount = count;
    update();
}

void StepBar::setCurrentStep(int step)
{
    m_currentStep = step;
    update();
}

void StepBar::setStepTitles(const QStringList &titles)
{
    m_titles = titles;
    update();
}

void StepBar::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    int h = height();
    int centerY = h / 2;

    int radius = 12;          // 主圆
    int haloRadius = 16;      // 底圈
    int textOffset = 10;
    int stepSpacing = width() / m_stepCount;

    QColor doneColor("#2ecc71");
    QColor currentColor("#16a085");
    QColor pendingColor("#777777");
    QColor haloColor("#333333");

    m_clickRects.clear();

    for (int i = 0; i < m_stepCount; ++i) {
        int stepIndex = i + 1;
        int cx = stepSpacing / 2 + i * stepSpacing;

        // ===== 箭头 =====
        if (i > 0) {
            p.setPen(QPen(QColor("#999999")));
            QFont arrowFont = font();
            arrowFont.setPointSize(14);
            p.setFont(arrowFont);

            p.drawText(QRect(cx - stepSpacing + radius,
                             centerY - 10,
                             stepSpacing - radius * 2,
                             20),
                       Qt::AlignCenter, "→");
        }

        // ===== 底圈（装饰）=====
        p.setPen(Qt::NoPen);
        p.setBrush(haloColor);
        p.drawEllipse(QPoint(cx, centerY), haloRadius, haloRadius);

        // ===== 主圆 =====
        QColor circleColor;
        if (stepIndex < m_currentStep)
            circleColor = doneColor;
        else if (stepIndex == m_currentStep)
            circleColor = currentColor;
        else
            circleColor = pendingColor;

        p.setBrush(circleColor);
        p.drawEllipse(QPoint(cx, centerY), radius, radius);

        // ===== 圆内文字 =====
        p.setPen(Qt::white);
        QFont f = font();
        f.setBold(true);
        p.setFont(f);

        QString innerText = (stepIndex < m_currentStep)
                                ? "✔"
                                : QString::number(stepIndex);

        p.drawText(QRect(cx - radius, centerY - radius,
                         radius * 2, radius * 2),
                   Qt::AlignCenter, innerText);

        // ===== 右侧标题 =====
        QRect textRect(cx + radius + textOffset,
                       centerY - 12,
                       stepSpacing - radius * 2,
                       24);

        if (i < m_titles.size()) {
            p.setPen(Qt::white);
            p.setFont(font());
            p.drawText(textRect,
                       Qt::AlignVCenter | Qt::AlignLeft,
                       m_titles[i]);
        }

        // ===== 点击区域（圆 + 文字整体）=====
        QRect clickRect(cx - haloRadius,
                        centerY - haloRadius,
                        stepSpacing,
                        haloRadius * 2);

        m_clickRects.append(clickRect);
    }
}

void StepBar::mousePressEvent(QMouseEvent *event)
{
    for (int i = 0; i < m_clickRects.size(); ++i) {
        if (m_clickRects[i].contains(event->pos())) {
            emit stepClicked(i + 1);
            break;
        }
    }
}
