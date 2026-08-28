// IEC 61850 服务端模拟界面纯逻辑单元测试
//
// 覆盖 iec61850simuhelper.h：
//   - nextAutoValue：周期（递增/回绕/负步长）、随机（边界/中值/越界截断）、
//     正弦（幅值范围/序列推进）三类模式的正常、边界输入；
//   - pointMatchesFilter：空过滤全通过、IED/类型/FC 单项与组合过滤、
//     关键字匹配引用或描述（不区分大小写）、"全部" 语义。
//   - serverStartHasFinished：启动中继续等待，已运行/失败停止立即结束等待。

#include "iec61850simuhelper.h"
#include "simu61850pointloader.h"
#include "core/simucommunicationeventpolicy.h"

#include <QtTest>

class Iec61850SimuHelperTest : public QObject
{
    Q_OBJECT

private slots:
    // ---- nextAutoValue：周期模式 ----
    void periodicStepWithinRange();
    void periodicWrapsAboveMax();
    void periodicWrapsBelowMin();
    void periodicExactBoundaryKeepsValue();

    // ---- nextAutoValue：随机模式 ----
    void randomBoundaries();
    void randomMidValue();
    void randomOutOfRangeClamped();

    // ---- nextAutoValue：正弦模式 ----
    void sineStartsAtMid();
    void sineStaysWithinRange();

    // ---- pointMatchesFilter ----
    void emptyFilterMatchesAll();
    void allKeywordMatchesAll();
    void iedFilter();
    void typeFilter();
    void fcFilterCaseInsensitive();
    void keywordMatchesRefOrDesc();
    void combinedFiltersAreAnd();

    // ---- serverStartHasFinished ----
    void serverStartTerminalStates();
    void pointReceiverPolicy();
    void scdPointsAreNormalized();
    void scdUnsupportedPointsAreIgnored();
    void rawFramesAreSuppressedDuringGeneralInterrogation();
    void rawFrameCacheIsBounded();
};

void Iec61850SimuHelperTest::scdPointsAreNormalized()
{
    IEDInfo ied;
    ied.name = QStringLiteral("IED_A");
    Point point;
    point.fc = QStringLiteral("MX");
    point.reference = QStringLiteral("IED_ALD0/MMXU1.A.phsA");
    point.lnClass = QStringLiteral("MMXU");
    point.lnInst = QStringLiteral("1");
    point.desc = QStringLiteral("A相电流");
    ied.points.append(point);

    const auto points = Iec61850Simu::pointsFromScd({ied});
    QCOMPARE(points.size(), 1);
    QCOMPARE(points.first().iedName, QStringLiteral("IED_A"));
    QCOMPARE(points.first().pointType, int(PointType::YC));
    QCOMPARE(points.first().desc, QStringLiteral("A相电流"));
}

void Iec61850SimuHelperTest::scdUnsupportedPointsAreIgnored()
{
    IEDInfo ied;
    ied.name = QStringLiteral("IED_A");
    Point unsupported;
    unsupported.fc = QStringLiteral("CF");
    unsupported.reference = QStringLiteral("IED_ALD0/LLN0.Mod");
    Point emptyReference;
    emptyReference.fc = QStringLiteral("ST");
    ied.points = {unsupported, emptyReference};

    QVERIFY(Iec61850Simu::pointsFromScd({ied}).isEmpty());
}

// ---------------------------------------------------------------------------
// 周期模式
// ---------------------------------------------------------------------------

void Iec61850SimuHelperTest::periodicStepWithinRange()
{
    // 正常：范围内递增
    const double next = Iec61850Simu::nextAutoValue(
        Iec61850Simu::AutoMode::Periodic, 10.0, 1.0, 0.0, 300.0, 0, 0.0);
    QCOMPARE(next, 11.0);
}

void Iec61850SimuHelperTest::periodicWrapsAboveMax()
{
    // 边界：超过最大回绕到最小
    const double next = Iec61850Simu::nextAutoValue(
        Iec61850Simu::AutoMode::Periodic, 300.0, 1.0, 0.0, 300.0, 0, 0.0);
    QCOMPARE(next, 0.0);
}

void Iec61850SimuHelperTest::periodicWrapsBelowMin()
{
    // 边界：负步长低于最小回绕到最大
    const double next = Iec61850Simu::nextAutoValue(
        Iec61850Simu::AutoMode::Periodic, 0.0, -1.0, 0.0, 300.0, 0, 0.0);
    QCOMPARE(next, 300.0);
}

void Iec61850SimuHelperTest::periodicExactBoundaryKeepsValue()
{
    // 边界：恰好到达最大/最小不回绕
    QCOMPARE(Iec61850Simu::nextAutoValue(
                 Iec61850Simu::AutoMode::Periodic, 299.0, 1.0, 0.0, 300.0, 0, 0.0),
             300.0);
    QCOMPARE(Iec61850Simu::nextAutoValue(
                 Iec61850Simu::AutoMode::Periodic, 1.0, -1.0, 0.0, 300.0, 0, 0.0),
             0.0);
}

// ---------------------------------------------------------------------------
// 随机模式
// ---------------------------------------------------------------------------

void Iec61850SimuHelperTest::randomBoundaries()
{
    // rand01=0 → 最小值；rand01=1 → 最大值
    QCOMPARE(Iec61850Simu::nextAutoValue(
                 Iec61850Simu::AutoMode::Random, 0.0, 1.0, 10.0, 20.0, 0, 0.0),
             10.0);
    QCOMPARE(Iec61850Simu::nextAutoValue(
                 Iec61850Simu::AutoMode::Random, 0.0, 1.0, 10.0, 20.0, 0, 1.0),
             20.0);
}

void Iec61850SimuHelperTest::randomMidValue()
{
    // rand01=0.5 → 区间中值
    QCOMPARE(Iec61850Simu::nextAutoValue(
                 Iec61850Simu::AutoMode::Random, 0.0, 1.0, 0.0, 300.0, 0, 0.5),
             150.0);
}

void Iec61850SimuHelperTest::randomOutOfRangeClamped()
{
    // 异常输入：rand01 越界时被截断到 [0,1]，结果不超出 [min,max]
    QCOMPARE(Iec61850Simu::nextAutoValue(
                 Iec61850Simu::AutoMode::Random, 0.0, 1.0, 0.0, 300.0, 0, -0.5),
             0.0);
    QCOMPARE(Iec61850Simu::nextAutoValue(
                 Iec61850Simu::AutoMode::Random, 0.0, 1.0, 0.0, 300.0, 0, 1.5),
             300.0);
}

// ---------------------------------------------------------------------------
// 正弦模式
// ---------------------------------------------------------------------------

void Iec61850SimuHelperTest::sineStartsAtMid()
{
    // tick=0 时 sin(0)=0 → 区间中点
    const double v = Iec61850Simu::nextAutoValue(
        Iec61850Simu::AutoMode::Sine, 0.0, 1.0, 0.0, 300.0, 0, 0.0);
    QVERIFY(qAbs(v - 150.0) < 1e-9);
}

void Iec61850SimuHelperTest::sineStaysWithinRange()
{
    // 任意拍号结果都落在 [min,max] 内（含浮点误差裕量）
    for (int tick = 0; tick < 200; ++tick) {
        const double v = Iec61850Simu::nextAutoValue(
            Iec61850Simu::AutoMode::Sine, 0.0, 1.0, 10.0, 20.0, tick, 0.0);
        QVERIFY(v >= 10.0 - 1e-9);
        QVERIFY(v <= 20.0 + 1e-9);
    }
    // 序列随拍号推进而变化
    const double v1 = Iec61850Simu::nextAutoValue(
        Iec61850Simu::AutoMode::Sine, 0.0, 1.0, 0.0, 300.0, 1, 0.0);
    const double v2 = Iec61850Simu::nextAutoValue(
        Iec61850Simu::AutoMode::Sine, 0.0, 1.0, 0.0, 300.0, 2, 0.0);
    QVERIFY(!qFuzzyCompare(v1, v2));
}

// ---------------------------------------------------------------------------
// 过滤谓词
// ---------------------------------------------------------------------------

void Iec61850SimuHelperTest::emptyFilterMatchesAll()
{
    // 空过滤条件任何点都通过
    QVERIFY(Iec61850Simu::pointMatchesFilter(
        QString(), 0, QString(), QString(),
        QStringLiteral("IED1"), 1, QStringLiteral("ST"),
        QStringLiteral("LD1/LN1$ST$Pos"), QStringLiteral("断路器位置")));
}

void Iec61850SimuHelperTest::allKeywordMatchesAll()
{
    // "全部" 与空串等价
    QVERIFY(Iec61850Simu::pointMatchesFilter(
        QStringLiteral("全部"), 0, QStringLiteral("全部"), QString(),
        QStringLiteral("IED1"), 2, QStringLiteral("MX"),
        QStringLiteral("LD1/MMXU1$MX$TotW"), QStringLiteral("总有功")));
}

void Iec61850SimuHelperTest::iedFilter()
{
    QVERIFY(Iec61850Simu::pointMatchesFilter(
        QStringLiteral("IED1"), 0, QString(), QString(),
        QStringLiteral("IED1"), 1, QStringLiteral("ST"),
        QStringLiteral("LD1/LN1$ST$Pos"), QString()));
    QVERIFY(!Iec61850Simu::pointMatchesFilter(
        QStringLiteral("IED2"), 0, QString(), QString(),
        QStringLiteral("IED1"), 1, QStringLiteral("ST"),
        QStringLiteral("LD1/LN1$ST$Pos"), QString()));
}

void Iec61850SimuHelperTest::typeFilter()
{
    // filterType>0 时严格匹配；0 表示不过滤
    QVERIFY(Iec61850Simu::pointMatchesFilter(
        QString(), 1, QString(), QString(),
        QString(), 1, QString(), QString(), QString()));
    QVERIFY(!Iec61850Simu::pointMatchesFilter(
        QString(), 2, QString(), QString(),
        QString(), 1, QString(), QString(), QString()));
}

void Iec61850SimuHelperTest::fcFilterCaseInsensitive()
{
    // FC 过滤不区分大小写（SCD 引用与下拉统一大写，防御小写输入）
    QVERIFY(Iec61850Simu::pointMatchesFilter(
        QString(), 0, QStringLiteral("st"), QString(),
        QString(), 1, QStringLiteral("ST"), QString(), QString()));
    QVERIFY(!Iec61850Simu::pointMatchesFilter(
        QString(), 0, QStringLiteral("MX"), QString(),
        QString(), 1, QStringLiteral("ST"), QString(), QString()));
}

void Iec61850SimuHelperTest::keywordMatchesRefOrDesc()
{
    // 关键字匹配引用或描述，不区分大小写；前后空白忽略
    QVERIFY(Iec61850Simu::pointMatchesFilter(
        QString(), 0, QString(), QStringLiteral("mmxu"),
        QString(), 2, QStringLiteral("MX"),
        QStringLiteral("LD1/MMXU1$MX$TotW"), QString()));
    QVERIFY(Iec61850Simu::pointMatchesFilter(
        QString(), 0, QString(), QStringLiteral(" 断路器 "),
        QString(), 1, QStringLiteral("ST"),
        QStringLiteral("LD1/LN1$ST$Pos"), QStringLiteral("断路器位置")));
    QVERIFY(!Iec61850Simu::pointMatchesFilter(
        QString(), 0, QString(), QStringLiteral("不存在"),
        QString(), 1, QStringLiteral("ST"),
        QStringLiteral("LD1/LN1$ST$Pos"), QStringLiteral("断路器位置")));
}

void Iec61850SimuHelperTest::combinedFiltersAreAnd()
{
    // 组合条件按 AND：任一不满足即排除
    QVERIFY(Iec61850Simu::pointMatchesFilter(
        QStringLiteral("IED1"), 2, QStringLiteral("MX"), QStringLiteral("有功"),
        QStringLiteral("IED1"), 2, QStringLiteral("MX"),
        QStringLiteral("LD1/MMXU1$MX$TotW"), QStringLiteral("总有功")));
    QVERIFY(!Iec61850Simu::pointMatchesFilter(
        QStringLiteral("IED1"), 1, QStringLiteral("MX"), QStringLiteral("有功"),
        QStringLiteral("IED1"), 2, QStringLiteral("MX"),
        QStringLiteral("LD1/MMXU1$MX$TotW"), QStringLiteral("总有功")));
}

void Iec61850SimuHelperTest::serverStartTerminalStates()
{
    // 使用与 PowerCommCore 相同的三态顺序，验证迁移后的重复启动与失败路径。
    enum class State { Stopped, Starting, Running };
    QVERIFY(Iec61850Simu::serverStartHasFinished(
        State::Stopped, State::Stopped, State::Running));
    QVERIFY(!Iec61850Simu::serverStartHasFinished(
        State::Starting, State::Stopped, State::Running));
    QVERIFY(Iec61850Simu::serverStartHasFinished(
        State::Running, State::Stopped, State::Running));
}

void Iec61850SimuHelperTest::pointReceiverPolicy()
{
    const QString target = QStringLiteral("IED1LD0/LLN0$ST$Pos$stVal");
    const QStringList gooseRefs{target};

    // 正常：MMS association 在线时不依赖 GOOSE DataSet。
    QVERIFY(Iec61850Simu::pointHasReceiver(true, false, {}, target));
    // 正常：无 MMS 时，仅 DataSet 内的点可由 GOOSE 接收。
    QVERIFY(Iec61850Simu::pointHasReceiver(false, true, gooseRefs, target));
    // 边界：GOOSE 在运行，但非 DataSet 点和空引用都不能操作。
    QVERIFY(!Iec61850Simu::pointHasReceiver(
        false, true, gooseRefs, QStringLiteral("IED1LD0/MMXU1$MX$A$mag$f")));
    QVERIFY(!Iec61850Simu::pointHasReceiver(false, true, gooseRefs, QString()));
    // 异常状态：两条接收路径均不可用时必须拒绝。
    QVERIFY(!Iec61850Simu::pointHasReceiver(false, false, gooseRefs, target));
}

void Iec61850SimuHelperTest::rawFramesAreSuppressedDuringGeneralInterrogation()
{
    // 总召期间仅显示开始/完成摘要；结束后普通通信帧必须恢复显示。
    QVERIFY(!Iec61850Simu::shouldDisplayRawFrame(true));
    QVERIFY(Iec61850Simu::shouldDisplayRawFrame(false));
}

void Iec61850SimuHelperTest::rawFrameCacheIsBounded()
{
    // 正常、边界和异常行数均不得让列表保留数超过设定上限。
    QCOMPARE(SimuCommunicationEventPolicy::rawFrameRowsToDiscard(500), 0);
    QCOMPARE(SimuCommunicationEventPolicy::rawFrameRowsToDiscard(505), 5);
    QCOMPARE(SimuCommunicationEventPolicy::rawFrameRowsToDiscard(-1), 0);
}

QTEST_MAIN(Iec61850SimuHelperTest)
#include "iec61850simuhelpertest.moc"
