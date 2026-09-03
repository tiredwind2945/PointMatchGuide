#ifndef STEPBAR_H
#define STEPBAR_H

#include <QWidget>
#include <QStringList>
#include <QVector>
#include <QRect>
#include <QColor>

class StepBar : public QWidget
{
    Q_OBJECT
    Q_PROPERTY(QColor activeColor MEMBER m_activeColor)
    Q_PROPERTY(QColor completedColor MEMBER m_completedColor)
    Q_PROPERTY(QColor pendingColor MEMBER m_pendingColor)
public:
    explicit StepBar(QWidget *parent = nullptr);

    void setStepCount(int count);
    void setCurrentStep(int step);
    void setStepTitles(const QStringList &titles);

signals:
    void stepClicked(int step);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    QSize sizeHint() const override;

private:
    int m_stepCount = 5;
    int m_currentStep = 1;
    QStringList m_titles;

    // QSS 管理颜色；绘制和点击共用单元格，避免窄窗口标题跨步。
    QColor m_activeColor{"#40beff"};
    QColor m_completedColor{"#62e7b2"};
    QColor m_pendingColor{"#9fc4ff"};
    QRect stepRect(int index) const;
};

#endif // STEPBAR_H
