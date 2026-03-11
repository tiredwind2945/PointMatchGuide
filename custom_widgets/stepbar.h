#ifndef STEPBAR_H
#define STEPBAR_H

#include <QWidget>
#include <QStringList>
#include <QVector>
#include <QRect>

class StepBar : public QWidget
{
    Q_OBJECT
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

    QVector<QRect> m_clickRects;   // 每一步的点击区域
};

#endif // STEPBAR_H
