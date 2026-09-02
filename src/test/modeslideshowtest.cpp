// ModeSlideShow 轮播选择器单元测试
// 覆盖：几何布局计算、模式管理、索引切换、信号发射。
#include "custom_widgets/modeslideshow/modeslideshow.h"
#include "custom_widgets/modeslideshow/modecard.h"

#include <QSignalSpy>
#include <QSize>
#include <QRect>
#include <QtTest>

class ModeSlideShowTest : public QObject
{
    Q_OBJECT

private slots:
    // ---- computeCardRects 纯函数测试 ----
    void cardRects_centerIsHorizontallyCentered();
    void cardRects_sideCardsAreSmaller();
    void cardRects_sideCardsAreSymmetric();
    void cardRects_singleCardDegenerate();
    void maxCardRect_usesAvailableSpaceSymmetrically();

    // ---- 模式管理 ----
    void addMode_incrementsCount();
    void clearModes_resetsCount();

    // ---- 索引管理 ----
    void setCurrentIndex_clampsToValidRange();
    void setCurrentIndex_emitsCurrentModeChanged();
    void slideToRight_wrapsAround();
    void slideToLeft_wrapsAround();
    void slideToRight_onEmpty_noCrash();
    void slideToLeft_onEmpty_noCrash();
    void currentCard_fillsAndCentersInAvailableArea();

    // ---- ModeCard 基础 ----
    void modeCard_titleRoundTrip();
    void modeCard_descriptionRoundTrip();
    void modeCard_selectedState();
    void modeCard_snapshotCopy();
};

// ====================================================================
// computeCardRects 测试
// ====================================================================

void ModeSlideShowTest::cardRects_centerIsHorizontallyCentered()
{
    auto rects = ModeSlideShow::computeCardRects(QSize(800, 400), QSize(280, 180));

    // 居中卡片应水平居中
    int expectedX = 800 / 2 - 280 / 2;
    QCOMPARE(rects.center.x(), expectedX);
}

void ModeSlideShowTest::cardRects_sideCardsAreSmaller()
{
    auto rects = ModeSlideShow::computeCardRects(QSize(800, 400), QSize(280, 180));

    // 左右侧卡片宽度应小于主卡片
    QVERIFY(rects.left.width() < rects.center.width());
    QVERIFY(rects.right.width() < rects.center.width());
    // 后方卡片同样较小
    QVERIFY(rects.back.width() < rects.center.width());
}

void ModeSlideShowTest::cardRects_sideCardsAreSymmetric()
{
    const QSize widgetSize(752, 340);
    const auto rects = ModeSlideShow::computeCardRects(widgetSize,
                                                       QSize(546, 280));

    // Qt 偶数宽度像素矩形为 0..width-1，中心应与 QWidget::rect() 口径一致。
    QCOMPARE(rects.center.center().x(), QRect(QPoint(0, 0), widgetSize).center().x());
    QCOMPARE(rects.center.left() - rects.left.right(),
             rects.right.left() - rects.center.right());
    QCOMPARE(rects.left.size(), rects.right.size());
    QCOMPARE(rects.left.center().y(), rects.right.center().y());
}

void ModeSlideShowTest::cardRects_singleCardDegenerate()
{
    // 极小窗口仍能计算出有效矩形
    auto rects = ModeSlideShow::computeCardRects(QSize(100, 80), QSize(280, 180));
    QVERIFY(rects.center.isValid());
    QVERIFY(rects.left.isValid());
    QVERIFY(rects.right.isValid());
}

void ModeSlideShowTest::maxCardRect_usesAvailableSpaceSymmetrically()
{
    // 对应 800×500 对话框中扣除外边距后的轮播区域量级。
    const QSize widgetSize(752, 340);
    const QRect rect = ModeSlideShow::computeMaxCardRect(widgetSize);

    QCOMPARE(rect.left(), 12);
    QCOMPARE(widgetSize.width() - 1 - rect.right(), 12);
    QCOMPARE(rect.top(), 12);
    QCOMPARE(widgetSize.height() - rect.bottom() - 1, 48);
}

// ====================================================================
// 模式管理测试
// ====================================================================

void ModeSlideShowTest::addMode_incrementsCount()
{
    ModeSlideShow w;
    QCOMPARE(w.modeCount(), 0);

    w.addMode("站内远动校核", "单机闭环全功能验证");
    QCOMPARE(w.modeCount(), 1);

    w.addMode("主站模拟预验收", "模拟主站接收真实装置点位");
    QCOMPARE(w.modeCount(), 2);

    w.addMode("主厂站自动对点", "接收主站104初始化及逐点数据");
    QCOMPARE(w.modeCount(), 3);
}

void ModeSlideShowTest::clearModes_resetsCount()
{
    ModeSlideShow w;
    w.addMode("A", "descA");
    w.addMode("B", "descB");
    QCOMPARE(w.modeCount(), 2);

    w.clearModes();
    QCOMPARE(w.modeCount(), 0);
    QCOMPARE(w.currentIndex(), -1);
}

// ====================================================================
// 索引管理测试
// ====================================================================

void ModeSlideShowTest::setCurrentIndex_clampsToValidRange()
{
    ModeSlideShow w;
    w.addMode("A", "descA");
    w.addMode("B", "descB");

    w.setCurrentIndex(100);
    QCOMPARE(w.currentIndex(), 1);

    w.setCurrentIndex(-5);
    QCOMPARE(w.currentIndex(), 0);
}

void ModeSlideShowTest::setCurrentIndex_emitsCurrentModeChanged()
{
    ModeSlideShow w;
    w.addMode("A", "descA");
    w.addMode("B", "descB");
    w.addMode("C", "descC");

    QSignalSpy spy(&w, &ModeSlideShow::currentModeChanged);
    w.setCurrentIndex(2);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).toInt(), 2);
}

void ModeSlideShowTest::slideToRight_wrapsAround()
{
    ModeSlideShow w;
    w.addMode("A", "descA");
    w.addMode("B", "descB");
    w.setCurrentIndex(1);

    QSignalSpy spy(&w, &ModeSlideShow::currentModeChanged);
    w.slideToRight();
    QCOMPARE(spy.count(), 1);
    QCOMPARE(w.currentIndex(), 0); // 从最后 → 第一张
}

void ModeSlideShowTest::slideToLeft_wrapsAround()
{
    ModeSlideShow w;
    w.addMode("A", "descA");
    w.addMode("B", "descB");
    w.setCurrentIndex(0);

    QSignalSpy spy(&w, &ModeSlideShow::currentModeChanged);
    w.slideToLeft();
    QCOMPARE(spy.count(), 1);
    QCOMPARE(w.currentIndex(), 1); // 从第一张 → 最后一张
}

void ModeSlideShowTest::slideToRight_onEmpty_noCrash()
{
    ModeSlideShow w;
    w.slideToRight(); // 不崩溃
    QCOMPARE(w.modeCount(), 0);
}

void ModeSlideShowTest::slideToLeft_onEmpty_noCrash()
{
    ModeSlideShow w;
    w.slideToLeft(); // 不崩溃
    QCOMPARE(w.modeCount(), 0);
}

void ModeSlideShowTest::currentCard_fillsAndCentersInAvailableArea()
{
    ModeSlideShow w;
    w.resize(752, 340);
    w.addMode(QStringLiteral("模式"), QStringLiteral("说明"));
    w.show();

    auto *card = w.findChild<ModeCard *>();
    QVERIFY(card != nullptr);
    const QRect available = ModeSlideShow::computeMaxCardRect(w.size());
    QTRY_COMPARE(card->geometry().height(), available.height());
    QTRY_COMPARE(card->geometry().center().x(), w.rect().center().x());
}

// ====================================================================
// ModeCard 基础测试
// ====================================================================

void ModeSlideShowTest::modeCard_titleRoundTrip()
{
    ModeCard card;
    card.setTitle("测试模式");
    QCOMPARE(card.title(), QStringLiteral("测试模式"));
}

void ModeSlideShowTest::modeCard_descriptionRoundTrip()
{
    ModeCard card;
    card.setDescription("这是一段描述文字");
    QCOMPARE(card.description(), QStringLiteral("这是一段描述文字"));
}

void ModeSlideShowTest::modeCard_selectedState()
{
    ModeCard card;
    QVERIFY(!card.isSelected());
    card.setSelected(true);
    QVERIFY(card.isSelected());
    card.setSelected(false);
    QVERIFY(!card.isSelected());
}

void ModeSlideShowTest::modeCard_snapshotCopy()
{
    ModeCard card;
    card.setTitle("原始卡片");
    card.setDescription("原始描述");
    card.setSelected(true);

    ModeCard *copy = card.snapshot(nullptr);
    QVERIFY(copy != nullptr);
    QCOMPARE(copy->title(), card.title());
    QCOMPARE(copy->description(), card.description());
    QCOMPARE(copy->isSelected(), card.isSelected());
    QCOMPARE(copy->geometry(), card.geometry());
    delete copy;
}

QTEST_MAIN(ModeSlideShowTest)
#include "modeslideshowtest.moc"
