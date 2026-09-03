#pragma once

#include <QLabel>

/// Plain-text display that wraps long paths as well as normal words.
/// QLabel's word-only size hint must not force a details panel wider than its viewport.
class WrappingLabel : public QLabel
{
    Q_OBJECT
    Q_PROPERTY(QString text READ text WRITE setText)
public:
    explicit WrappingLabel(QWidget *parent = nullptr);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
    int heightForWidth(int width) const override;
public slots:
    void setText(const QString &text);
protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;
private:
    void scheduleHeightUpdate();
    bool m_heightUpdatePending = false;
};
