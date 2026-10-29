#include "simulation/iec104triage.h"

#include <QCoreApplication>
#include <QtTest>

using namespace Iec104Triage;

namespace {

/// 一次"快速失败、未收到任何字节"的连接尝试。
Input refusedInput()
{
    Input input;
    input.attemptFailed = true;
    input.attemptDurationMs = 120;
    input.attemptReceivedFrames = 0;
    input.lastError = QStringLiteral("IEC104 连接失败（目标不可达或拒绝）");
    return input;
}

Input connectedInput()
{
    Input input;
    input.connected = true;
    return input;
}

}

/// 覆盖快速排查的判定契约：五步骨架、自动归类、手动查看时的"成立/不成立/证据不足"。
/// 只看会话事实，不解析报文。
class Iec104TriageTest : public QObject
{
    Q_OBJECT

private slots:
    void doesNotInferRefusalFromFastFailure();
    void doesNotInferTimeoutFromSlowFailure();
    void doesNotInferStartdtFromFrames();
    void reportsUnknownInterrogationFailure();
    void classifiesGeneralInterrogationTimeout();
    void reportsIdleBeforeAnyConnection();
    void reportsNoBusinessDataWithoutHeartbeatClaim();
    void historyDoesNotHideCurrentState();
    void healthyAfterDataArrives();
    void classifiesPartialInterrogation();
    void ignoresPartialWithoutPointTable();
    void classifiesAllInvalidQuality();
    void keepsPartialWhenSomeQualityValid();
    void classifiesStaleTimestamp();
    void classifiesClockSkewAsTimezone();
    void staleDataRequiresFreshDataFlow();
    void interrogationUsesCurrentWindowAndUnknownConfirmation();
    void quietStationIsNotAutomaticallyFaulty();
    void manualSceneRefusesWhenNotHolding();
    void manualSceneWithoutEvidenceIsInsufficient();
    void alwaysProducesFiveSteps();
    void exposesSceneCatalog();
    void usesObservedConnectionAndInterrogationStages();
    void catalogCoversTransientScenes();
    void manualDisconnectIsNotAFailure();
    void droppedSessionIsReportedAsLinkLost();
    void commandFailureGetsItsOwnScene();
};

void Iec104TriageTest::doesNotInferRefusalFromFastFailure()
{
    const Verdict verdict = evaluate(refusedInput());
    QCOMPARE(verdict.sceneKey, QStringLiteral("connection-failed"));
    QCOMPARE(verdict.severity, Severity::Critical);
    QCOMPARE(verdict.steps.size(), 5);
    QVERIFY(verdict.reason.contains(QStringLiteral("120")));
    QVERIFY(verdict.reason.contains(refusedInput().lastError));
    for (const Step &step : verdict.steps)
        QVERIFY(step.state != StepState::Done);
    QCOMPARE(evaluateScene(QStringLiteral("tcp-refused"), refusedInput()).applicability,
             Applicability::Insufficient);
}

void Iec104TriageTest::doesNotInferTimeoutFromSlowFailure()
{
    Input input = refusedInput();
    input.attemptDurationMs = 21000;
    const Verdict verdict = evaluate(input);
    QCOMPARE(verdict.sceneKey, QStringLiteral("connection-failed"));
    QCOMPARE(evaluateScene(QStringLiteral("tcp-timeout"), input).applicability,
             Applicability::Insufficient);
}

void Iec104TriageTest::doesNotInferStartdtFromFrames()
{
    Input input = refusedInput();
    input.attemptReceivedFrames = 2;
    const Verdict verdict = evaluate(input);
    QCOMPARE(verdict.sceneKey, QStringLiteral("connection-failed"));
    QCOMPARE(evaluateScene(QStringLiteral("startdt"), input).applicability,
             Applicability::Insufficient);
}

void Iec104TriageTest::reportsUnknownInterrogationFailure()
{
    Input input = connectedInput();
    input.interrogationFailed = true;
    const Verdict verdict = evaluate(input);
    QCOMPARE(verdict.sceneKey, QStringLiteral("gi-none"));
    QCOMPARE(verdict.steps.at(3).state, StepState::Failed);
    QVERIFY(!verdict.headline.contains(QStringLiteral("否定")));
}

void Iec104TriageTest::classifiesGeneralInterrogationTimeout()
{
    Input input = connectedInput();
    input.interrogationFailed = true;
    input.interrogationTimedOut = true;
    input.receivedDataCount = 642;
    input.giReceivedPoints = 10;
    const Verdict verdict = evaluate(input);
    QCOMPARE(verdict.sceneKey, QStringLiteral("gi-aborted"));
    QVERIFY(verdict.reason.contains(QStringLiteral("10")));
    QVERIFY(!verdict.reason.contains(QStringLiteral("642")));
}

void Iec104TriageTest::reportsIdleBeforeAnyConnection()
{
    // 还没连接时不能报"未发现异常"：那会把"没开始"说成"一切正常"。
    const Verdict verdict = evaluate(Input{});
    QCOMPARE(verdict.sceneKey, QStringLiteral("idle"));
    QCOMPARE(verdict.severity, Severity::Ok);
    QCOMPARE(verdict.steps.size(), 5);
    // 未连接时没有任何步骤在执行：出现 running 会让界面画成"正在建立连接"。
    for (const Step &step : verdict.steps)
        QVERIFY(step.state != StepState::Running);
}

void Iec104TriageTest::reportsNoBusinessDataWithoutHeartbeatClaim()
{
    Input input = connectedInput();
    const Verdict verdict = evaluate(input);
    QCOMPARE(verdict.sceneKey, QStringLiteral("heartbeat"));
    QCOMPARE(verdict.severity, Severity::Warning);
    QVERIFY(!verdict.reason.contains(QStringLiteral("链路测试正常")));
    QVERIFY(verdict.boundary.contains(QStringLiteral("心跳")));
    QVERIFY(verdict.steps.at(4).state != StepState::Done);
}

void Iec104TriageTest::historyDoesNotHideCurrentState()
{
    Input input = connectedInput();
    input.disconnectCount = 3;
    input.receivedDataCount = 100;
    const Verdict restored = evaluate(input);
    QCOMPARE(restored.sceneKey, QStringLiteral("healthy"));
    QVERIFY(restored.reason.contains(QStringLiteral("3")));
    input.connected = false;
    input.linkLost = true;
    QCOMPARE(evaluate(input).sceneKey, QStringLiteral("drop-loop"));
    input.manualDisconnect = true;
    QCOMPARE(evaluate(input).sceneKey, QStringLiteral("manual-disconnect"));
    input.manualDisconnect = false;
    input.connecting = true;
    QCOMPARE(evaluate(input).sceneKey, QStringLiteral("connecting"));
}

void Iec104TriageTest::healthyAfterDataArrives()
{
    Input input = connectedInput();
    input.interrogationCompleted = true;
    input.receivedDataCount = 1290;
    input.lastDataAgeMs = 800;
    const Verdict verdict = evaluate(input);
    QCOMPARE(verdict.sceneKey, QStringLiteral("healthy"));
    QCOMPARE(verdict.severity, Severity::Ok);
}

void Iec104TriageTest::classifiesPartialInterrogation()
{
    Input input = connectedInput();
    input.interrogationCompleted = true;
    input.giDefinedPoints = 1290;
    input.giReceivedPoints = 1187;
    input.receivedDataCount = 1187;
    input.giMissingPoints = 103;
    input.giMissingExamples = {QStringLiteral("0x004003 主变油温")};
    input.giValidQuality = 1187;

    const Verdict verdict = evaluate(input);
    QCOMPARE(verdict.sceneKey, QStringLiteral("gi-partial"));
    QCOMPARE(verdict.severity, Severity::Warning);
    QVERIFY(verdict.headline.contains(QStringLiteral("103")));
    QVERIFY(verdict.reason.contains(QStringLiteral("1187")));
    QVERIFY(verdict.reason.contains(QStringLiteral("1290")));
    QVERIFY(verdict.reason.contains(QStringLiteral("主变油温")));
    QCOMPARE(verdict.steps.at(3).state, StepState::Done);
}

void Iec104TriageTest::ignoresPartialWithoutPointTable()
{
    // 没有点表就没有比对基准：不能凭空报"缺 1290 点"。
    Input input = connectedInput();
    input.interrogationCompleted = true;
    input.giReceivedPoints = 1187;
    input.receivedDataCount = 1187;
    input.giDefinedPoints = 0;
    input.giValidQuality = 1187;
    QCOMPARE(evaluate(input).sceneKey, QStringLiteral("healthy"));
}

void Iec104TriageTest::classifiesAllInvalidQuality()
{
    Input input = connectedInput();
    input.interrogationCompleted = true;
    input.giReceivedPoints = 1290;
    input.receivedDataCount = 1290;
    input.giInvalidQuality = 1290;
    input.giValidQuality = 0;
    const Verdict verdict = evaluate(input);
    QCOMPARE(verdict.sceneKey, QStringLiteral("all-invalid"));
    QVERIFY(verdict.reason.contains(QStringLiteral("1290")));
    QVERIFY(verdict.boundary.contains(QStringLiteral("不能一概解释为无效")));
    QVERIFY(!verdict.reason.contains(QStringLiteral("采集或通道没有投入")));
}

void Iec104TriageTest::keepsPartialWhenSomeQualityValid()
{
    Input input = connectedInput();
    input.interrogationCompleted = true;
    input.giReceivedPoints = 1290;
    input.receivedDataCount = 1290;
    input.giInvalidQuality = 1289;
    input.giValidQuality = 1;
    input.giDefinedPoints = 1290;
    input.giMissingPoints = 0;
    // 只要有一个有效点，就不能断言"全部无效"。
    QCOMPARE(evaluate(input).sceneKey, QStringLiteral("healthy"));
}

void Iec104TriageTest::classifiesStaleTimestamp()
{
    Input input = connectedInput();
    input.interrogationCompleted = true;
    input.receivedDataCount = 1290;
    input.timestampFromDevice = true;
    input.lastTimestampAgeMs = 18 * 60 * 1000;   // 18 分钟，且不是整小时
    input.lastDataAgeMs = 3000;                 // 帧流仍在到达，"报文在送"前提成立
    input.giCompletedAgeMs = 1000;
    input.spontaneousSinceGi = 5;

    const Verdict verdict = evaluate(input);
    QCOMPARE(verdict.sceneKey, QStringLiteral("stale-data"));
    QVERIFY(verdict.reason.contains(QStringLiteral("不能证明数据未刷新")));
}

void Iec104TriageTest::classifiesClockSkewAsTimezone()
{
    Input input = connectedInput();
    input.interrogationCompleted = true;
    input.receivedDataCount = 1290;
    input.timestampFromDevice = true;
    input.lastTimestampAgeMs = 60 * 60 * 1000 + 2000;  // 整小时 + 2 秒
    input.lastDataAgeMs = 3000;
    input.giCompletedAgeMs = 1000;
    input.spontaneousSinceGi = 5;

    const Verdict verdict = evaluate(input);
    QCOMPARE(verdict.sceneKey, QStringLiteral("stale-data"));
    // 同一个检查，两种解释必须分开写，否则会误导现场去重启采集。
    QVERIFY(verdict.reason.contains(QStringLiteral("时区")));
}

void Iec104TriageTest::staleDataRequiresFreshDataFlow()
{
    // 时标落后 18 分钟，但数据流本身 10 分钟前就停了：
    // "报文在送"前提不成立，不能再按"时标不刷新"误导现场去查采集。
    Input input = connectedInput();
    input.interrogationCompleted = true;
    input.receivedDataCount = 1290;
    input.timestampFromDevice = true;
    input.lastTimestampAgeMs = 18 * 60 * 1000;
    input.lastDataAgeMs = 10 * 60 * 1000;
    input.giCompletedAgeMs = 1000;
    input.spontaneousSinceGi = 5;
    const Verdict noFreshSample = evaluate(input);
    QCOMPARE(noFreshSample.sceneKey, QStringLiteral("healthy"));
    QVERIFY(noFreshSample.boundary.contains(QStringLiteral("不能证明持续更新")));
    QVERIFY(noFreshSample.steps.at(4).state != StepState::Done);

    // 手动查看同一场景也必须明确说不成立。
    const Verdict manual = evaluateScene(QStringLiteral("stale-data"), input);
    QCOMPARE(manual.applicability, Applicability::DoesNotHold);
}

void Iec104TriageTest::interrogationUsesCurrentWindowAndUnknownConfirmation()
{
    Input input = connectedInput();
    input.interrogationFailed = true;
    input.lastError = QStringLiteral("总召失败：连接关闭");
    const Verdict failed = evaluate(input);
    QCOMPARE(failed.sceneKey, QStringLiteral("gi-none"));
    QVERIFY(!failed.headline.contains(QStringLiteral("否定")));
    QVERIFY(failed.reason.contains(input.lastError));

    input = connectedInput();
    input.interrogationPending = true;
    input.interrogationElapsedMs = 15000;
    input.receivedDataCount = 25; // 之前的业务点不是本次总召结果
    input.giReceivedPoints = 0;
    const Verdict pending = evaluate(input);
    QCOMPARE(pending.sceneKey, QStringLiteral("gi-none"));
    QVERIFY(pending.boundary.contains(QStringLiteral("激活确认")));
    QVERIFY(!pending.reason.contains(QStringLiteral("没有激活确认")));
    input.interrogationElapsedMs = 14999;
    QCOMPARE(evaluate(input).sceneKey, QStringLiteral("gi-running"));
    input.interrogationElapsedMs = 15001;
    input.giReceivedPoints = 1;
    QCOMPARE(evaluate(input).sceneKey, QStringLiteral("gi-running"));
}

void Iec104TriageTest::quietStationIsNotAutomaticallyFaulty()
{
    Input input = connectedInput();
    input.interrogationCompleted = true;
    input.receivedDataCount = 10;
    input.giCompletedAgeMs = 70000;
    input.spontaneousSinceGi = 0;
    QCOMPARE(evaluate(input).sceneKey, QStringLiteral("healthy"));
    const Verdict manual = evaluateScene(QStringLiteral("no-spontaneous"), input);
    QCOMPARE(manual.applicability, Applicability::Holds);
    QVERIFY(manual.reason.contains(QStringLiteral("不能确认")));
    QVERIFY(!manual.reason.contains(QStringLiteral("数据完整")));
    for (const QString &action : manual.actions)
        QVERIFY(!action.contains(QStringLiteral("断路器实际变位")));
    input.giCompletedAgeMs = 59999;
    QCOMPARE(evaluateScene(QStringLiteral("no-spontaneous"), input).applicability,
             Applicability::DoesNotHold);
}

void Iec104TriageTest::manualSceneRefusesWhenNotHolding()
{
    // 会话卡在 TCP，用户却手动查看"总召没反应"：必须明确说不成立。
    const Verdict verdict = evaluateScene(QStringLiteral("gi-none"), refusedInput());
    QCOMPARE(verdict.applicability, Applicability::DoesNotHold);
    QVERIFY(verdict.headline.contains(QStringLiteral("不满足")));
    QVERIFY(verdict.reason.contains(QStringLiteral("不满足")));
    QVERIFY(verdict.actions.isEmpty());
    QCOMPARE(verdict.steps.size(), 5);
    // 不成立的场景只能保留五步骨架：不能保留"假设成立时"的失败步骤与已排除结论，
    // 否则界面会同时出现绿色"不成立"和红色"第 1 步失败"。
    QVERIFY(verdict.excluded.isEmpty());
    QVERIFY(verdict.where.contains(QStringLiteral("不成立")));
    for (const Step &step : verdict.steps) {
        QCOMPARE(step.state, StepState::Skipped);
        QCOMPARE(step.text, QStringLiteral("—"));
    }

    // 反过来：场景成立时不能被误标。
    Input giInput = connectedInput();
    giInput.interrogationFailed = true;
    const Verdict holding = evaluateScene(QStringLiteral("gi-none"), giInput);
    QCOMPARE(holding.applicability, Applicability::Holds);
}

void Iec104TriageTest::manualSceneWithoutEvidenceIsInsufficient()
{
    // "我一连主站就断"无法从本方日志判断，只能给证据不足。
    const Verdict verdict = evaluateScene(QStringLiteral("master-kicked"), connectedInput());
    QCOMPARE(verdict.applicability, Applicability::Insufficient);
    QVERIFY(!verdict.boundary.isEmpty());
}

void Iec104TriageTest::alwaysProducesFiveSteps()
{
    const QVector<Input> inputs{refusedInput(), connectedInput()};
    for (const Input &input : inputs) {
        const Verdict verdict = evaluate(input);
        QCOMPARE(verdict.steps.size(), 5);
    }
}

void Iec104TriageTest::usesObservedConnectionAndInterrogationStages()
{
    Input input;
    input.connecting = true;
    input.tcpOpened = true;
    const Verdict connecting = evaluate(input);
    QCOMPARE(connecting.sceneKey, QStringLiteral("connecting"));
    QCOMPARE(connecting.steps.at(0).state, StepState::Done);
    QCOMPARE(connecting.steps.at(1).state, StepState::Running);
    input.connecting = false;
    input.attemptFailed = true;
    const Verdict startdt = evaluate(input);
    QCOMPARE(startdt.sceneKey, QStringLiteral("startdt"));
    QCOMPARE(startdt.steps.at(0).state, StepState::Done);
    QVERIFY(startdt.boundary.contains(QStringLiteral("不能证明")));
    QCOMPARE(evaluateScene(QStringLiteral("startdt"), input).applicability, Applicability::Holds);
    input.tcpOpened = false;
    QCOMPARE(evaluate(input).sceneKey, QStringLiteral("connection-failed"));
    QCOMPARE(evaluateScene(QStringLiteral("startdt"), input).applicability, Applicability::Insufficient);

    input = connectedInput();
    input.interrogationPending = true;
    input.interrogationElapsedMs = 15000;
    QCOMPARE(evaluate(input).sceneKey, QStringLiteral("gi-none"));
    QVERIFY(!evaluate(input).reason.contains(QStringLiteral("肯定确认")));
    input.interrogationConfirmation = InterrogationConfirmation::Positive;
    QVERIFY(evaluate(input).reason.contains(QStringLiteral("激活肯定确认")));
    input.interrogationPending = false;
    input.interrogationFailed = true;
    input.interrogationTimedOut = true;
    const Verdict timedOut = evaluate(input);
    QCOMPARE(timedOut.sceneKey, QStringLiteral("gi-aborted"));
    QVERIFY(timedOut.reason.contains(QStringLiteral("激活肯定确认")));
    input.interrogationTimedOut = false;
    input.interrogationConfirmation = InterrogationConfirmation::Negative;
    const Verdict negative = evaluate(input);
    QCOMPARE(negative.sceneKey, QStringLiteral("gi-none"));
    QVERIFY(negative.headline.contains(QStringLiteral("否定确认")));
}

void Iec104TriageTest::exposesSceneCatalog()
{
    const QStringList keys = sceneKeys();
    QVERIFY(keys.contains(QStringLiteral("tcp-refused")));
    QVERIFY(keys.contains(QStringLiteral("gi-aborted")));
    QVERIFY(keys.contains(QStringLiteral("gi-partial")));
    QVERIFY(keys.contains(QStringLiteral("all-invalid")));
    QVERIFY(keys.contains(QStringLiteral("stale-data")));
    QVERIFY(keys.contains(QStringLiteral("no-spontaneous")));
    QVERIFY(keys.contains(QStringLiteral("idle")));
    QVERIFY(keys.contains(QStringLiteral("command-failed")));
    QVERIFY(keys.contains(QStringLiteral("connection-failed")));
    QCOMPARE(keys.size(), 20);
    for (const QString &key : keys)
        QVERIFY(!sceneTitle(key).isEmpty());
}

void Iec104TriageTest::catalogCoversTransientScenes()
{
    // 自动判定会给出"正在连接 / 总召进行中"，这两个键必须出现在场景目录里：
    // 否则选择器找不到当前类别，会退回第一组"未连接 / 连不上"。
    Input connectingInput;
    connectingInput.connecting = true;
    QCOMPARE(evaluate(connectingInput).sceneKey, QStringLiteral("connecting"));

    Input interrogationInput = connectedInput();
    interrogationInput.interrogationPending = true;
    QCOMPARE(evaluate(interrogationInput).sceneKey, QStringLiteral("gi-running"));

    const QStringList keys = sceneKeys();
    QVERIFY(keys.contains(QStringLiteral("connecting")));
    QVERIFY(keys.contains(QStringLiteral("gi-running")));
    QVERIFY(!sceneTitle(QStringLiteral("connecting")).isEmpty());
    QVERIFY(!sceneTitle(QStringLiteral("gi-running")).isEmpty());
}

void Iec104TriageTest::manualDisconnectIsNotAFailure()
{
    // 用户主动断开/取消连接是正常结束：不能给"连接超时""STARTDT 未确认"这类失败结论。
    Input input;
    input.manualDisconnect = true;
    input.attemptDurationMs = 180000;   // 整个会话的时长，不能被当成连接耗时
    input.receivedDataCount = 1290;
    const Verdict verdict = evaluate(input);
    QCOMPARE(verdict.sceneKey, QStringLiteral("manual-disconnect"));
    QCOMPARE(verdict.severity, Severity::Ok);
    QVERIFY(!verdict.headline.contains(QStringLiteral("超时")));
    QVERIFY(!verdict.headline.contains(QStringLiteral("STARTDT")));

    // 即使控制器漏标了失败位，主动断开也必须排在失败判定之前。
    Input stale = input;
    stale.attemptFailed = true;
    QCOMPARE(evaluate(stale).sceneKey, QStringLiteral("manual-disconnect"));

    // 手动查看该场景时判定为成立。
    QCOMPARE(evaluateScene(QStringLiteral("manual-disconnect"), input).applicability,
             Applicability::Holds);

    // 重新连接过程中不能再显示"已手动断开"。
    Input reconnecting = input;
    reconnecting.connecting = true;
    QCOMPARE(evaluate(reconnecting).sceneKey, QStringLiteral("connecting"));
}

void Iec104TriageTest::droppedSessionIsReportedAsLinkLost()
{
    // 会话曾建立后断开：不能退化成"连接无响应/被拒绝"。
    Input input;
    input.linkLost = true;
    input.receivedDataCount = 300;
    input.attemptReceivedFrames = 0;    // Core 在通知断开前已清零收帧计数
    input.attemptDurationMs = 300000;   // 整个会话时长，不是连接耗时
    const Verdict verdict = evaluate(input);
    QCOMPARE(verdict.sceneKey, QStringLiteral("link-lost"));
    QCOMPARE(verdict.severity, Severity::Warning);
    QVERIFY(!verdict.headline.contains(QStringLiteral("超时")));

    // 掉线后 attemptFailed 为 true、attemptReceivedFrames 保留整个会话的收帧数：
    // "STARTDT 未确认"不能据此判成立——该会话确认过 STARTDT，之后才掉线。
    Input dropped = input;
    dropped.attemptFailed = true;
    dropped.attemptReceivedFrames = 500;
    QCOMPARE(evaluate(dropped).sceneKey, QStringLiteral("link-lost"));
    QCOMPARE(evaluateScene(QStringLiteral("startdt"), dropped).applicability,
             Applicability::DoesNotHold);
    QCOMPARE(evaluateScene(QStringLiteral("tcp-refused"), dropped).applicability,
             Applicability::DoesNotHold);
    QCOMPARE(evaluateScene(QStringLiteral("tcp-timeout"), dropped).applicability,
             Applicability::DoesNotHold);

    // 反复掉线仍优先给"连上又断"。
    Input loop = input;
    loop.disconnectCount = 2;
    QCOMPARE(evaluate(loop).sceneKey, QStringLiteral("drop-loop"));

    // 主动断开优先于掉线解释。
    Input manual = input;
    manual.manualDisconnect = true;
    QCOMPARE(evaluate(manual).sceneKey, QStringLiteral("manual-disconnect"));

    // 自动重连过程中回到"正在连接"。
    Input reconnecting = input;
    reconnecting.connecting = true;
    QCOMPARE(evaluate(reconnecting).sceneKey, QStringLiteral("connecting"));
}

void Iec104TriageTest::commandFailureGetsItsOwnScene()
{
    // 命令失败不落在五步骨架内，但在链路与数据核对都干净时给出独立结论。
    Input input = connectedInput();
    input.receivedDataCount = 300;
    input.lastCommandFailed = true;
    input.lastCommandFailure = QStringLiteral("遥控执行失败：装置否定");
    const Verdict verdict = evaluate(input);
    QCOMPARE(verdict.sceneKey, QStringLiteral("command-failed"));
    QVERIFY(verdict.headline.contains(QStringLiteral("装置否定")));
    QVERIFY(verdict.actions.size() >= 2);
    QCOMPARE(verdict.steps.size(), 5);
    QCOMPARE(verdict.steps.at(0).state, StepState::Done);   // 链路两步保持完成
    QCOMPARE(verdict.steps.at(2).state, StepState::Skipped); // 命令不属于五步

    // 数据完整性问题仍优先于单次命令失败：先修更根本的问题。
    input.interrogationCompleted = true;
    input.giDefinedPoints = 300;
    input.giMissingPoints = 5;
    QCOMPARE(evaluate(input).sceneKey, QStringLiteral("gi-partial"));

    // 链路场景更优先：掉线后命令失败不再展示。
    Input lost = input;
    lost.linkLost = true;
    lost.connected = false;
    QCOMPARE(evaluate(lost).sceneKey, QStringLiteral("link-lost"));

    // 手动查看按事实成立——即使已经掉线，命令失败仍是本会话发生过的事。
    Input dropped = lost;
    dropped.attemptFailed = true;
    QCOMPARE(evaluateScene(QStringLiteral("command-failed"), dropped).applicability,
             Applicability::Holds);
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("PowerCommTests"));
    QCoreApplication::setApplicationName(QStringLiteral("Iec104TriageTest"));
    Iec104TriageTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "iec104triagetest.moc"
