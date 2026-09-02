#include "custom_widgets/modeslideshow/modeslideshow.h"
#include "custom_widgets/modeslideshow/modecard.h"
#include <QPropertyAnimation>
#include <QGraphicsDropShadowEffect>
#include <QGraphicsOpacityEffect>
#include <QEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

// 宏：为控件添加阴影效果
#define CREATE_SHADOW(x)                                                      \
    do {                                                                      \
        auto *effect = new QGraphicsDropShadowEffect(x);                      \
        effect->setOffset(3, 3);                                              \
        effect->setBlurRadius(kShadowRadius);                                 \
        effect->setColor(QColor(64, 64, 64, 64));                            \
        x->setGraphicsEffect(effect);                                         \
    } while (0)

ModeSlideShow::ModeSlideShow(QWidget *parent)
    : QWidget(parent)
{
    setMinimumSize(300, 200);
    setCursor(Qt::PointingHandCursor);

    m_autoSlideTimer = new QTimer(this);
    m_autoSlideTimer->setInterval(5000);
    connect(m_autoSlideTimer, &QTimer::timeout,
            this, &ModeSlideShow::slideToRight);
}

// ---- 模式条目管理 ----

void ModeSlideShow::addMode(const QString &title, const QString &description,
                            const QPixmap &pixmap)
{
    int index = m_cards.size();

    // 创建卡片
    auto *card = new ModeCard(this);
    card->setTitle(title);
    card->setDescription(description);
    card->setPixmap(pixmap);
    card->setMinimumSize(1, 1);
    card->setMaximumSize(m_cardSize);
    card->resize(m_cardSize);
    CREATE_SHADOW(card);
    card->show();
    card->installEventFilter(this);
    m_cards.append(card);

    // 首张卡片自动选中
    if (index == 0)
        setCurrentIndex(0);
    else
        layoutCards();
}

void ModeSlideShow::clearModes()
{
    if (m_fadingCard)
    {
        m_fadingCard->deleteLater();
        m_fadingCard = nullptr;
    }
    for (auto *card : qAsConst(m_cards))
        card->deleteLater();
    m_cards.clear();
    m_currentIndex = -1;
    update();
}

int ModeSlideShow::modeCount() const { return m_cards.size(); }
int ModeSlideShow::currentIndex() const { return m_currentIndex; }
QSize ModeSlideShow::cardSize() const { return m_cardSize; }

void ModeSlideShow::setCardSize(const QSize &size)
{
    m_cardSize = size;
    for (auto *card : qAsConst(m_cards))
    {
        card->setMaximumSize(m_cardSize);
        card->resize(m_cardSize);
    }
    layoutCards();
}

// ---- 自动轮播 ----

void ModeSlideShow::setAutoSlide(int intervalMs)
{
    if (intervalMs > 0)
    {
        m_autoSlideTimer->setInterval(intervalMs);
        m_autoSlideTimer->start();
    }
    else
    {
        m_autoSlideTimer->stop();
    }
}

// ---- 几何布局计算（纯函数，可单元测试）----

ModeSlideShow::CardRects ModeSlideShow::computeCardRects(
    const QSize &widgetSize, const QSize &cardSize)
{
    CardRects r;
    int sw = widgetSize.width(), sh = widgetSize.height();
    int w = cardSize.width(), h = cardSize.height();
    double scale = kBackScale;
    int marginTop = sh / 2 - h / 2 - kShadowRadius / 2;

    // 居中卡片
    r.center = QRect(sw / 2 - w / 2, marginTop, w, h);

    const int sideW = int(w * scale);
    const int sideH = int(h * scale);
    const int sideY = marginTop + (h - sideH) / 2;
    // 相邻卡片只露出边缘预览，但左右位置严格对称。
    const int overlap = qMin(18, qMax(8, w / 24));

    // 左侧卡片
    r.left = QRect(
        r.center.left() + overlap - sideW,
        sideY,
        sideW,
        sideH);

    // 右侧卡片
    r.right = QRect(
        r.center.right() - overlap + 1,
        sideY,
        sideW,
        sideH);

    // 后方卡片
    r.back = QRect(
        sw / 2 - sideW / 2,
        sideY,
        sideW,
        sideH);

    return r;
}

QRect ModeSlideShow::computeMaxCardRect(const QSize &widgetSize)
{
    // 底部为模式指示点预留空间，四周为阴影预留空间。
    const int horizontalMargin = kShadowRadius;
    const int topMargin = kShadowRadius;
    const int bottomMargin = 48;
    return QRect(horizontalMargin,
                 topMargin,
                 qMax(1, widgetSize.width() - horizontalMargin * 2),
                 qMax(1, widgetSize.height() - topMargin - bottomMargin));
}

// ---- 切换逻辑 ----

void ModeSlideShow::setCurrentIndex(int index)
{
    int count = m_cards.size();
    if (count == 0) return;
    if (index < 0) index = 0;
    if (index >= count) index = count - 1;
    if (index == m_currentIndex && m_cards.at(index)->isSelected())
        return;

    // 重置自动轮播计时器
    if (m_autoSlideTimer->isActive())
        m_autoSlideTimer->start();

    bool leftToRight = m_currentIndex < index;

    // 取消当前卡片的选中态
    if (m_currentIndex >= 0 && m_currentIndex < count)
        m_cards.at(m_currentIndex)->setSelected(false);

    // 记录正在离开的卡片（用于淡出动画）
    ModeCard *leavingCard = nullptr;
    if (m_currentIndex >= 0 && m_currentIndex < count)
        leavingCard = m_cards.at(m_currentIndex);

    // 切换索引
    m_currentIndex = index;
    layoutCards();

    // 层级管理
    if (leftToRight && count > 2)
        m_cards.at((index + 1) % count)->raise();
    if (count > 2)
        m_cards.at((index + count - 1) % count)->raise();
    m_cards.at(index)->raise();
    if (m_fadingCard)
        m_fadingCard->raise();

    // 当前卡片选中态
    m_cards.at(index)->setSelected(true);

    // 淡出动画：创建离开卡片的副本并渐隐
    if (leavingCard && leavingCard != m_cards.at(index))
    {
        // 先清理旧的淡出副本
        if (m_fadingCard)
        {
            m_fadingCard->deleteLater();
            m_fadingCard = nullptr;
        }

        m_fadingCard = leavingCard->snapshot(this);
        m_fadingCard->setSelected(false);
        m_fadingCard->show();
        m_fadingCard->raise();

        // 透明度渐变动画
        auto *opacityEffect = new QGraphicsOpacityEffect(m_fadingCard);
        opacityEffect->setOpacity(1.0);
        m_fadingCard->setGraphicsEffect(opacityEffect);

        auto *fadeAni = new QPropertyAnimation(opacityEffect, "opacity", this);
        fadeAni->setStartValue(1.0);
        fadeAni->setEndValue(0.0);
        fadeAni->setEasingCurve(QEasingCurve::OutQuad);
        fadeAni->setDuration(250);
        connect(fadeAni, &QPropertyAnimation::finished, this, [this, fadeAni, opacityEffect]() {
            fadeAni->deleteLater();
            opacityEffect->deleteLater();
            if (m_fadingCard)
            {
                m_fadingCard->deleteLater();
                m_fadingCard = nullptr;
            }
        });
        fadeAni->start();
    }

    update();
    emit currentModeChanged(index);
}

void ModeSlideShow::slideToLeft()
{
    if (m_cards.isEmpty()) return;
    setCurrentIndex((m_currentIndex + m_cards.size() - 1) % m_cards.size());
}

void ModeSlideShow::slideToRight()
{
    if (m_cards.isEmpty()) return;
    setCurrentIndex((m_currentIndex + 1) % m_cards.size());
}

// ---- 布局 ----

void ModeSlideShow::layoutCards()
{
    if (m_cards.isEmpty()) return;

    // 中心卡片使用全部可用高度；宽度保留左右预览空间。三张架构图均由高度
    // 限制缩放，因此收窄卡片不会缩小当前图片，却能恢复轮播层次。
    const QRect availableRect = computeMaxCardRect(size());
    const int centerWidth = qMin(availableRect.width(),
                                 qMax(420, availableRect.width() * 3 / 4));
    const QSize centerSize(centerWidth, availableRect.height());
    const CardRects rects = computeCardRects(size(), centerSize);
    int count = m_cards.size();

    for (int i = 0; i < count; i++)
    {
        ModeCard *card = m_cards.at(i);
        const bool current = i == m_currentIndex;
        const bool left = count > 1
            && i == (m_currentIndex + count - 1) % count;
        const bool right = count > 1
            && i == (m_currentIndex + 1) % count;
        const bool visible = current || left || right;
        const QRect target = current ? rects.center
                           : left ? rects.left
                           : right ? rects.right
                                   : rects.back;

        card->setSelected(current);
        card->setSideOffset(0.0);
        card->setVisible(visible);
        if (visible) {
            // 先同步尺寸上限，否则旧的 320×300 限制会破坏目标几何。
            card->setMaximumSize(target.size());
            moveTo(card, target);
        }
    }
    // 中心卡片始终位于相邻预览之上，仅显示左右边缘。
    if (m_currentIndex >= 0 && m_currentIndex < count)
        m_cards.at(m_currentIndex)->raise();
}

void ModeSlideShow::moveTo(ModeCard *card, const QRect &target)
{
    if (card->geometry() == target)
        return;

    auto *ani = new QPropertyAnimation(card, "geometry", this);
    ani->setStartValue(card->geometry());
    ani->setEndValue(target);
    ani->setDuration(300);
    ani->setEasingCurve(QEasingCurve::OutQuad);
    connect(ani, &QPropertyAnimation::finished, ani, &QObject::deleteLater);
    ani->start();
}

// ---- 指示点 ----

void ModeSlideShow::updateDotsGeometry() { update(); } // paintEvent中计算

QRect ModeSlideShow::dotRect(int index) const
{
    int count = m_cards.size();
    if (count <= 0 || index < 0 || index >= count)
        return {};

    int totalW = count * kDotRadius * 2 + (count - 1) * (kDotSpacing - kDotRadius * 2);
    int startX = width() / 2 - totalW / 2;
    int cy = height() - 24;

    int x = startX + index * kDotSpacing;
    return QRect(x - kDotRadius, cy - kDotRadius,
                 kDotRadius * 2, kDotRadius * 2);
}

// ---- 事件处理 ----

void ModeSlideShow::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    layoutCards();
}

bool ModeSlideShow::eventFilter(QObject *obj, QEvent *event)
{
    if (event->type() == QEvent::MouseButtonRelease)
    {
        auto *card = qobject_cast<ModeCard *>(obj);
        if (card && m_cards.contains(card))
        {
            int idx = m_cards.indexOf(card);
            if (idx == m_currentIndex)
            {
                // 当前卡片被点击 → 确认选择
                emit modeActivated(m_currentIndex);
            }
            else
            {
                // 非当前卡片被点击 → 切换到该卡片
                setCurrentIndex(idx);
            }
        }
    }
    return QWidget::eventFilter(obj, event);
}

void ModeSlideShow::paintEvent(QPaintEvent *event)
{
    QWidget::paintEvent(event);

    // 绘制指示点
    int count = m_cards.size();
    if (count <= 1) return;

    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    for (int i = 0; i < count; i++)
    {
        QRect dr = dotRect(i);
        QColor color = (i == m_currentIndex) ? QColor("#1976D2") :
                       (i == m_hoverDot) ? QColor("#90CAF9") : QColor("#BDBDBD");
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawEllipse(dr.center(), kDotRadius, kDotRadius);
    }
}

void ModeSlideShow::mousePressEvent(QMouseEvent *event)
{
    // 检查是否点击了指示点
    int count = m_cards.size();
    for (int i = 0; i < count; i++)
    {
        if (dotRect(i).contains(event->pos()))
        {
            setCurrentIndex(i);
            return;
        }
    }
    QWidget::mousePressEvent(event);
}

void ModeSlideShow::mouseMoveEvent(QMouseEvent *event)
{
    int count = m_cards.size();
    int newHover = -1;
    for (int i = 0; i < count; i++)
    {
        if (dotRect(i).contains(event->pos()))
        {
            newHover = i;
            break;
        }
    }
    if (newHover != m_hoverDot)
    {
        m_hoverDot = newHover;
        update();
    }
}

void ModeSlideShow::leaveEvent(QEvent *event)
{
    QWidget::leaveEvent(event);
    if (m_hoverDot != -1)
    {
        m_hoverDot = -1;
        update();
    }
}
