#pragma once

#include <QWidget>
#include <QList>
#include <QPixmap>
#include <QRect>
#include <QSize>
#include <QTimer>
#include <QColor>

class ModeCard;
class QPropertyAnimation;

/// 模式轮播选择器：卡片以"中心 + 两侧缩小"的轮播形式排列，
/// 支持自动轮播、点击指示点/卡片切换，以及点击当前卡片确认选择。
/// 参考 Qt-SlideShow 项目的 3D 轮播布局，适配为模式选择场景。
class ModeSlideShow : public QWidget
{
    Q_OBJECT
public:
    explicit ModeSlideShow(QWidget *parent = nullptr);

    // ---- 模式条目管理 ----
    void addMode(const QString &title, const QString &description,
                 const QPixmap &pixmap = QPixmap());
    void clearModes();
    int modeCount() const;

    // ---- 当前状态 ----
    int currentIndex() const;

    // ---- 卡片尺寸 ----
    void setCardSize(const QSize &size);
    QSize cardSize() const;

    // ---- 自动轮播 ----
    void setAutoSlide(int intervalMs); // 0 停止自动轮播

    // ---- 几何布局计算（静态，便于单元测试）----
    struct CardRects
    {
        QRect center;  // 当前居中卡片
        QRect left;    // 左侧缩小卡片
        QRect right;   // 右侧缩小卡片
        QRect back;    // 后方卡片（多于2张时可见）
    };
    static CardRects computeCardRects(const QSize &widgetSize,
                                      const QSize &cardSize);

public slots:
    void setCurrentIndex(int index);
    void slideToLeft();
    void slideToRight();

signals:
    void currentModeChanged(int index);
    void modeActivated(int index);

protected:
    void resizeEvent(QResizeEvent *event) override;
    bool eventFilter(QObject *obj, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    void layoutCards();
    void moveTo(ModeCard *card, const QRect &target);
    void updateDotsGeometry();
    QRect dotRect(int index) const;

    QList<ModeCard *> m_cards;
    int m_currentIndex = -1;

    QTimer *m_autoSlideTimer;
    ModeCard *m_fadingCard = nullptr;

    int m_hoverDot = -1; // 鼠标悬停的指示点索引，-1表示无悬停
    QSize m_cardSize = QSize(320, 300);

    static constexpr int kShadowRadius = 12;
    static constexpr double kBackScale = 0.8;
    static constexpr double kSideOffside = 0.5;
    static constexpr int kDotRadius = 5;
    static constexpr int kDotSpacing = 14;
    static constexpr int kMaxSideOffset = 20;
};
