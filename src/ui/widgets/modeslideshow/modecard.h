#pragma once

#include <QWidget>
#include <QPixmap>
#include <QString>

/// 模式卡片组件：圆角矩形背景，上方图片 + 标题 + 说明文字。
/// 作为 ModeSlideShow 的子卡片使用，支持圆角裁剪绘制和水平偏移动画。
class ModeCard : public QWidget
{
    Q_OBJECT
    Q_PROPERTY(double sideOffset READ sideOffset WRITE setSideOffset)
public:
    explicit ModeCard(QWidget *parent = nullptr);

    void setTitle(const QString &title);
    void setDescription(const QString &description);
    void setPixmap(const QPixmap &pixmap);
    void setSelected(bool selected);

    QString title() const;
    QString description() const;
    QPixmap pixmap() const;
    bool isSelected() const;

    void setSideOffset(double offset);
    double sideOffset() const;

    ModeCard *snapshot(QWidget *parent) const;

    static constexpr int kCardRadius = 10;
    static constexpr int kImageMargin = 8;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    void drawDescription(QPainter &p, const QRect &rect);

    QString m_title;
    QString m_description;
    QPixmap m_pixmap;
    bool m_selected = false;
    double m_sideOffset = 0.0;
};
