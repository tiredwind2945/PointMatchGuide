#include "projectdata/pointtypes.h"
#include "pointmatch/sequenceforwarding/core/sequenceforwardingengine.h"
#include "pointmatch/sequenceforwarding/core/sequenceforwarding.h"
#include "pointmatch/common/core/pointmatchtransport.h"
#include "projectdata/matching/gatewaynetworkpolicy.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QHash>
#include <QSet>
#include <QTimer>

#include <cstdio>
#include <limits>

namespace {

class FakeTransport final : public PointMatchTransport
{
public:
    bool serverRunning = true;
    int clients = 1;
    bool requiredReceivers = true;
    bool pointReady = true;
    bool pointChannelReady = true;
    bool yxReadable = true;
    bool updateSucceeds = true;
    bool failYxOn = false;
    QSet<QString> unavailableChannels;
    QHash<QString, bool> yxValues;
    QStringList yxWrites;
    QStringList ycWrites;
    QVector<double> ycTargets;

    bool is104Connected() const override { return false; }
    int commonAddress() const override { return 0; }
    bool is61850ServerRunning() const override { return serverRunning; }
    int clientCount() const override { return clients; }
    bool hasRequiredReportReceivers() const override { return requiredReceivers && clients > 0; }
    bool is61850PointReady(const QString &, int) const override { return pointReady; }
    bool is61850PointChannelReady(const QString &reference, int) const override
    {
        return hasRequiredReportReceivers() && pointChannelReady
            && !unavailableChannels.contains(reference);
    }
    bool readYXValue(const QString &reference, bool &value) const override
    {
        value = yxValues.value(reference, false);
        return pointReady && yxReadable;
    }
    bool simulateYX(const QString &reference, bool value, quint8,
                    const QDateTime &) override
    {
        yxWrites.append(reference + (value ? QStringLiteral("=1") : QStringLiteral("=0")));
        yxValues.insert(reference, value);
        return updateSucceeds && (!failYxOn || !value);
    }
    bool simulateYC(const QString &reference, double value, quint8,
                    const QDateTime &) override
    {
        ycWrites.append(reference + QStringLiteral("=%1").arg(value, 0, 'f', 2));
        ycTargets.append(value);
        return updateSucceeds;
    }
    int dispatchDelayMs = 0;
    int completionDelayMs = 0;
    int timeoutMs = -1;
    quint64 nextRequestId = 0;
    QSet<quint64> queued, executing;
    quint64 requestUpdate(const QString &ref, int type, const QVariant &value,
                          const QDateTime &timestamp, quint8 = 0) override
    {
        const quint64 id = ++nextRequestId;
        queued.insert(id);
        QTimer::singleShot(dispatchDelayMs, this, [this, id, ref, type, value, timestamp]() {
            if (!queued.remove(id))
                return;
            executing.insert(id);
            const bool success = type == PointType::YX
                ? simulateYX(ref, value.toBool(), 0, timestamp)
                : simulateYC(ref, value.toDouble(), 0, timestamp);
            QTimer::singleShot(completionDelayMs, this, [this, id, success]() {
                executing.remove(id);
                emit updateFinished(id, success ? UpdateResult::Updated : UpdateResult::Rejected);
            });
        });
        if (timeoutMs >= 0) {
            QTimer::singleShot(timeoutMs, this, [this, id]() {
                if (queued.remove(id))
                    emit updateFinished(id, UpdateResult::TimedOut);
                else if (executing.contains(id))
                    emit updateDelayed(id);
            });
        }
        return id;
    }
    void cancelUpdate(quint64 id) override
    {
        if (queued.remove(id)) {
            QTimer::singleShot(0, this, [this, id]() {
                emit updateFinished(id, UpdateResult::Cancelled);
            });
        }
    }
    bool sendRemoteControl(int, bool) override { return false; }
    bool sendSetpoint(int, double) override { return false; }
};

bool require(bool condition, const char *message)
{
    if (!condition)
        std::fprintf(stderr, "FAIL: %s\n", message);
    return condition;
}

SequenceForwardingItem item(int rcdId, int order, int type, const QString &reference)
{
    SequenceForwardingItem result;
    result.mappingId = rcdId;
    result.rcdPointId = rcdId;
    result.scdPointId = rcdId;
    result.orderIndex = order;
    result.pointNo = rcdId;
    result.pointType = type;
    result.pointName = reference;
    result.rcdReference = reference;
    result.scdReference = reference;
    return result;
}

SequenceForwardingItem gatewayItem(int rcdId, int order, const QString &reference,
                                   bool value)
{
    auto result = item(rcdId, order, PointType::YX, reference);
    result.scdPointId = 0;
    result.testValue = value;
    return result;
}

bool waitForFinish(SequenceForwardingEngine &engine, int timeoutMs = 1000)
{
    QEventLoop loop;
    bool finished = false;
    QObject::connect(&engine, &SequenceForwardingEngine::finished,
                     &loop, [&loop, &finished](int, int, int, int,
                                               SequenceForwardingFinishReason) {
                         finished = true;
                         loop.quit();
                     });
    QTimer::singleShot(timeoutMs, &loop, &QEventLoop::quit);
    loop.exec();
    return finished;
}

// 引擎回归：时序、暂停/停止、重试和发送值。
int runEngineTests()
{
    bool ok = true;
    {
        FakeTransport transport;
        transport.completionDelayMs = 3000;
        SequenceForwardingEngine engine(&transport);
        SequenceForwardingConfig config;
        config.sendIntervalMs = 0;
        config.transferMode = SequenceForwardingTransferMode::Manual;
        auto point = item(1, 1, PointType::YX, QStringLiteral("YX1"));
        point.testValue = true;
        QVector<SequenceForwardingResult> results;
        QObject::connect(&engine, &SequenceForwardingEngine::pointFinished,
                         [&results](const auto &result) { results.append(result); });
        ok &= require(engine.start({point}, config), "迟到终态测试应启动");
        QTimer::singleShot(50, &engine, [&engine] { engine.stop(); });
        ok &= require(waitForFinish(engine, 2600) && engine.hasUnsettledUpdate()
                      && results.size() == 1 && results.first().status == "UNKNOWN",
                      "未返回的在途更新必须结束并保留未知结果");
        ok &= require(!engine.start({point}, config), "真实终态返回前不得启动新轮");
        QEventLoop late; QTimer::singleShot(1100, &late, &QEventLoop::quit); late.exec();
        ok &= require(!engine.hasUnsettledUpdate() && results.size() == 1
                      && engine.canStart({point}, config), "迟到终态仅解除保护，不改写未知记录");
    }
    {
        FakeTransport transport; // 构造时通道已经就绪。
        SequenceForwardingEngine engine(&transport);
        QVector<bool> readiness;
        QObject::connect(&engine, &SequenceForwardingEngine::readinessChanged,
                         [&](bool ready) { readiness.append(ready); });
        transport.clients = 0;
        emit transport.channelStateChanged();
        ok &= require(readiness == QVector<bool>{false},
                      "initially connected engine must notify its first disconnect");
    }
    {
        FakeTransport transport;
        transport.clients = 0;
        SequenceForwardingEngine engine(&transport);
        QVector<bool> readiness;
        QObject::connect(&engine, &SequenceForwardingEngine::readinessChanged,
                         [&](bool ready) { readiness.append(ready); });
        // 未启动转发也会收到两个远动机的多 IED 接入通知；相同状态不应反复刷新 UI。
        for (int i = 0; i < 200; ++i)
            emit transport.channelStateChanged();
        ok &= require(readiness.isEmpty(), "unchanged disconnected state must not flood idle UI");
        transport.clients = 1;
        for (int i = 0; i < 200; ++i)
            emit transport.channelStateChanged();
        ok &= require(readiness == QVector<bool>{true} && transport.yxWrites.isEmpty()
                      && transport.ycWrites.isEmpty(), "idle connection burst must emit one readiness change and no writes");
        ok &= require(engine.start({item(1, 1, PointType::YC, "YC1")}, 0),
                      "ready task should start after connection burst");
        SequenceForwardingResult disconnectedResult;
        QObject::connect(&engine, &SequenceForwardingEngine::pointFinished,
                         [&](const auto &result) { disconnectedResult = result; });
        transport.clients = 0;
        emit transport.channelStateChanged();
        ok &= require(waitForFinish(engine) && !engine.isPaused()
                          && disconnectedResult.status == QLatin1String("FAILED")
                          && disconnectedResult.reason.contains(QStringLiteral("已自动跳过")),
                      "automatic task must fail and skip a disconnected point instead of pausing");
        transport.clients = 1;
        emit transport.channelStateChanged();
        ok &= require(readiness == QVector<bool>({true, false, true}),
                      "disconnect and reconnection must still publish readiness changes");
    }
    {
        FakeTransport transport;
        transport.unavailableChannels.insert(QStringLiteral("YC1"));
        SequenceForwardingEngine engine(&transport);
        QVector<SequenceForwardingResult> results;
        int skipped = 0;
        QObject::connect(&engine, &SequenceForwardingEngine::pointSkipped,
                         [&](int, int, const auto &, PointMatchReadiness) { ++skipped; });
        QObject::connect(&engine, &SequenceForwardingEngine::pointFinished,
                         [&](const auto &result) { results.append(result); });
        ok &= require(engine.start({item(1, 1, PointType::YC, "YC1"),
                                    item(2, 2, PointType::YC, "YC2")}, 0),
                      "task containing a disconnected target IED should start");
        ok &= require(waitForFinish(engine) && skipped == 1 && results.size() == 2
                          && results.at(0).status == QLatin1String("FAILED")
                          && results.at(0).reason.contains(QStringLiteral("目标 IED 未连接"))
                          && results.at(1).status == QLatin1String("COMPLETED")
                          && transport.ycWrites == QStringList{QStringLiteral("YC2=2.00")},
                      "disconnected target must be recorded and skipped while later points continue");
    }
    {
        FakeTransport transport;
        SequenceForwardingEngine engine(&transport);
        SequenceForwardingResult recorded;
        int processed = -1;
        QObject::connect(&engine, &SequenceForwardingEngine::attemptRecorded,
                         [&](const auto &attempt) { if (attempt.action == "YX_OFF") engine.stop(); });
        QObject::connect(&engine, &SequenceForwardingEngine::pointFinished,
                         [&](const auto &result) { recorded = result; });
        QObject::connect(&engine, &SequenceForwardingEngine::finished,
                         [&](int, int count, int, int, auto) { processed = count; });
        engine.start({item(1, 1, PointType::YX, "YX1")}, 0);
        ok &= require(waitForFinish(engine) && recorded.status == "PARTIAL"
                      && recorded.sentValue == QStringLiteral("分") && processed == 1
                      && transport.yxWrites == QStringList{"YX1=0"},
                      "off success followed by stop must persist a partial point, without on");
    }
    for (bool executing : {false, true}) {
        FakeTransport transport;
        transport.dispatchDelayMs = executing ? 0 : 50;
        transport.completionDelayMs = executing ? 50 : 0;
        transport.timeoutMs = 5;
        SequenceForwardingEngine engine(&transport);
        SequenceForwardingConfig config;
        config.transferMode = SequenceForwardingTransferMode::Automatic;
        config.retryCount = 3;
        QString status;
        bool responsive = false, stillRunningAtDeadline = false;
        QObject::connect(&engine, &SequenceForwardingEngine::pointFinished,
                         [&](const auto &result) { status = result.status; });
        QTimer::singleShot(15, &engine, [&]() {
            responsive = true;
            stillRunningAtDeadline = engine.isRunning();
        });
        engine.start({item(1, 1, PointType::YC, "YC1"), item(2, 2, PointType::YC, "YC2")}, config);
        ok &= require(waitForFinish(engine), "timed out request must settle");
        QEventLoop drain;
        QTimer::singleShot(65, &drain, &QEventLoop::quit);
        drain.exec();
        ok &= require(responsive && transport.ycTargets.size() == (executing ? 1 : 0)
                      && status == (executing ? "COMPLETED" : "FAILED")
                      && (!executing || stillRunningAtDeadline),
                      "timeout must not block, duplicate, retry or declare executing write stopped early");
    }
    {
        FakeTransport transport;
        transport.dispatchDelayMs = 50;
        SequenceForwardingEngine engine(&transport);
        QString status;
        QObject::connect(&engine, &SequenceForwardingEngine::pointFinished,
                         [&](const auto &result) { status = result.status; });
        engine.start({item(1, 1, PointType::YC, "OLD")}, 0);
        QTimer::singleShot(5, &engine, &SequenceForwardingEngine::stop);
        ok &= require(waitForFinish(engine) && status == "PENDING", "queued cancellation stays unexecuted");
        emit transport.updateFinished(1, PointMatchTransport::UpdateResult::Updated);
        transport.dispatchDelayMs = 0;
        engine.start({item(2, 1, PointType::YC, "NEW")}, 0);
        ok &= require(waitForFinish(engine), "restart after cancellation must complete");
        QEventLoop drain;
        QTimer::singleShot(65, &drain, &QEventLoop::quit);
        drain.exec();
        ok &= require(transport.ycWrites == QStringList{"NEW=2.00"},
                      "cancelled and stale callbacks cannot write into the next run");
    }


    {
        FakeTransport transport;
        SequenceForwardingEngine engine(&transport);
        // 传入乱序任务，Engine 必须按 orderIndex 排序并只执行遥信。
        ok &= require(engine.start({item(2, 2, PointType::YX, QStringLiteral("YX2")),
                                    item(1, 1, PointType::YX, QStringLiteral("YX1"))}, 0),
                      "遥信任务应启动");
        ok &= require(waitForFinish(engine), "遥信任务应完成");
        ok &= require(transport.yxWrites == QStringList{
                          QStringLiteral("YX1=0"), QStringLiteral("YX1=1"),
                          QStringLiteral("YX2=0"), QStringLiteral("YX2=1")},
                      "每个遥信点应按 RCD 顺序完整发送分、合两个状态");
    }

    {
        FakeTransport transport;
        SequenceForwardingEngine engine(&transport);
        ok &= require(engine.start({item(1, 1, PointType::YC, QStringLiteral("YC1")),
                                    item(2, 2, PointType::YC, QStringLiteral("YC2"))}, 0, 10.0),
                      "遥测任务应启动");
        ok &= require(waitForFinish(engine), "遥测任务应完成");
        ok &= require(transport.ycWrites == QStringList{
                          QStringLiteral("YC1=11.00"), QStringLiteral("YC2=12.00")},
                      "遥测发送值必须为点号加偏移量");
    }

    {
        FakeTransport transport;
        transport.yxValues.insert(QStringLiteral("YX1"), true);
        SequenceForwardingEngine engine(&transport);
        bool pausedBetweenPhases = false;
        QObject::connect(&engine, &SequenceForwardingEngine::attemptRecorded,
                         [&engine, &pausedBetweenPhases](
                             const SequenceForwardingAttemptRecord &attempt) {
                             if (attempt.action == QLatin1String("YX_OFF")) {
                                 engine.pause();
                                 pausedBetweenPhases = engine.isPaused();
                                 QTimer::singleShot(0, &engine,
                                                    &SequenceForwardingEngine::resume);
                             }
                         });
        ok &= require(engine.start({item(1, 1, PointType::YX, QStringLiteral("YX1"))}, 0),
                      "分合两个阶段之间的暂停场景应启动");
        ok &= require(waitForFinish(engine), "分合两个阶段之间暂停后应可继续");
        ok &= require(pausedBetweenPhases && transport.yxWrites == QStringList{
                          QStringLiteral("YX1=0"), QStringLiteral("YX1=1")},
                      "暂停和继续必须能在遥信分、合两个阶段之间生效");
    }

    {
        FakeTransport transport;
        SequenceForwardingEngine engine(&transport);
        bool pausedAfterFirst = false;
        QObject::connect(&engine, &SequenceForwardingEngine::pointFinished,
                         [&engine, &pausedAfterFirst](const SequenceForwardingResult &result) {
                             if (result.queueIndex == 1) {
                                 engine.pause();
                                 pausedAfterFirst = engine.isPaused();
                                 QTimer::singleShot(0, &engine,
                                                    &SequenceForwardingEngine::resume);
                             }
                         });
        ok &= require(engine.start({item(1, 1, PointType::YX, QStringLiteral("YX1")),
                                    item(2, 2, PointType::YX, QStringLiteral("YX2"))}, 10),
                      "暂停场景的遥信任务应启动");
        ok &= require(waitForFinish(engine), "暂停后继续的任务应完成");
        ok &= require(pausedAfterFirst && transport.yxWrites.size() == 4,
                      "暂停后继续不得丢失剩余顺序任务");
    }

    {
        FakeTransport transport;
        SequenceForwardingEngine engine(&transport);
        ok &= require(!engine.start({}), "空任务必须拒绝启动");
        ok &= require(!engine.start({item(1, 1, PointType::YX, QStringLiteral("YX1")),
                                     item(2, 2, PointType::YC, QStringLiteral("YC1"))}),
                      "遥信遥测混合任务必须拒绝启动");
        transport.clients = 0;
        SequenceForwardingResult skippedResult;
        QObject::connect(&engine, &SequenceForwardingEngine::pointFinished,
                         [&](const auto &result) { skippedResult = result; });
        ok &= require(engine.start({item(1, 1, PointType::YX, QStringLiteral("YX1"))}),
                      "自动任务在没有 Client 时仍应创建并逐点记录结果");
        ok &= require(waitForFinish(engine)
                          && skippedResult.status == QLatin1String("FAILED")
                          && skippedResult.reason.contains(QStringLiteral("Client 未连接")),
                      "没有 Client 的自动点必须记录失败并跳过");
    }

    {
        FakeTransport transport;
        SequenceForwardingEngine engine(&transport);
        int failures = 0;
        QObject::connect(&engine, &SequenceForwardingEngine::pointFinished,
                         [&failures](const SequenceForwardingResult &result) {
                             if (result.status == QLatin1String("FAILED"))
                                 ++failures;
                         });
        transport.pointReady = false;
        ok &= require(engine.start({item(1, 1, PointType::YX, QStringLiteral("YX1"))}, 0),
                      "链路已就绪时允许启动，单点可用性在执行阶段判断");
        ok &= require(waitForFinish(engine), "不可用点任务应结束");
        ok &= require(failures == 1, "不可用 IEC 61850 点必须记录失败");
    }

    {
        FakeTransport transport;
        SequenceForwardingEngine engine(&transport);
        SequenceForwardingConfig config;
        config.sendIntervalMs = 0;
        config.retryCount = 2;
        config.transferMode = SequenceForwardingTransferMode::Automatic;
        transport.failYxOn = true;
        int writeAttempts = 0;
        QObject::connect(&engine, &SequenceForwardingEngine::attemptRecorded,
                         [&writeAttempts](const SequenceForwardingAttemptRecord &attempt) {
                             if (attempt.action == QLatin1String("YX_ON"))
                                 ++writeAttempts;
                         });
        ok &= require(engine.start({item(1, 1, PointType::YX, QStringLiteral("YX1"))}, config),
                      "带重试配置的任务应启动");
        ok &= require(waitForFinish(engine), "重试任务应结束");
        // 目标值写入失败时，按重试参数完成 3 次尝试。
        ok &= require(writeAttempts == 3, "失败重试必须产生独立的多次尝试记录");
        ok &= require(transport.yxWrites == QStringList{
                          QStringLiteral("YX1=0"), QStringLiteral("YX1=1"),
                          QStringLiteral("YX1=1"), QStringLiteral("YX1=1")},
                      "遥信合状态重试必须重发合状态，且不重复分状态");
    }

    {
        FakeTransport transport;
        SequenceForwardingEngine engine(&transport);
        SequenceForwardingConfig config;
        config.sendIntervalMs = 0;
        config.ycValueOffset = 7.5;
        config.transferMode = SequenceForwardingTransferMode::Automatic;
        ok &= require(engine.start({item(1, 1, PointType::YC, QStringLiteral("YC1")),
                                    item(2, 2, PointType::YC, QStringLiteral("YC2"))}, config),
                      "遥测偏移量任务应启动");
        ok &= require(waitForFinish(engine), "遥测偏移量任务应完成");
        ok &= require(transport.ycWrites == QStringList{
                          QStringLiteral("YC1=8.50"), QStringLiteral("YC2=9.50")},
                  "遥测偏移量应按每个点号独立计算");
    }

    {
        FakeTransport transport;
        SequenceForwardingEngine engine(&transport);
        SequenceForwardingConfig config;
        config.sendIntervalMs = 0;
        config.transferMode = SequenceForwardingTransferMode::Manual;
        auto yx = item(1, 1, PointType::YX, QStringLiteral("YX1"));
        yx.testValue = true;
        ok &= require(engine.start({yx}, config), "手动遥信任务应启动");
        ok &= require(waitForFinish(engine), "手动遥信任务应完成");
        ok &= require(transport.yxWrites == QStringList{QStringLiteral("YX1=1")},
                      "手动遥信只能发送表格设置的一个状态");
    }

    {
        FakeTransport transport;
        transport.clients = 0;
        transport.requiredReceivers = false;
        SequenceForwardingEngine engine(&transport);
        SequenceForwardingConfig config;
        config.sendIntervalMs = 0;
        config.transferMode = SequenceForwardingTransferMode::Manual;
        const auto network = gatewayItem(
            60, 60, QStringLiteral("Gate.LD0.P_B5011A.netErr"), false);
        ok &= require(engine.canStart({network}, config),
                      "无客户端时通信控制点的分状态必须允许恢复 IED 连接");
        ok &= require(engine.start({network}, config), "通信控制点任务应启动");
        emit transport.channelStateChanged();
        ok &= require(!engine.isPaused(), "通信控制点执行时客户端离线不能暂停自身");
        ok &= require(waitForFinish(engine)
                          && transport.yxWrites == QStringList{
                              QStringLiteral("Gate.LD0.P_B5011A.netErr=0")},
                      "通信控制点应沿异步传输端口发送分状态");

        auto ordinary = item(61, 61, PointType::YX, QStringLiteral("IED/YX"));
        ordinary.testValue = false;
        ok &= require(!engine.canStart({ordinary}, config),
                      "无客户端时普通遥信仍必须拒绝启动");
        ok &= require(!engine.canStart({network, ordinary}, config),
                      "混合队列含普通遥信时仍必须要求客户端在线");
    }

    {
        FakeTransport transport;
        SequenceForwardingEngine engine(&transport);
        SequenceForwardingConfig config;
        config.sendIntervalMs = 0;
        config.transferMode = SequenceForwardingTransferMode::Manual;
        auto yc = item(1, 1, PointType::YC, QStringLiteral("YC1"));
        yc.testValue = 66.25;
        ok &= require(engine.start({yc}, config), "手动遥测任务应启动");
        ok &= require(waitForFinish(engine), "手动遥测任务应完成");
        ok &= require(transport.ycWrites == QStringList{QStringLiteral("YC1=66.25")},
                      "手动遥测必须发送表格设置值而非点号偏移值");
    }

    {
        FakeTransport transport;
        SequenceForwardingEngine engine(&transport);
        SequenceForwardingConfig config;
        config.transferMode = SequenceForwardingTransferMode::Manual;
        ok &= require(!engine.canStart(
                          {item(1, 1, PointType::YX, QStringLiteral("YX1"))}, config),
                      "手动模式缺少设置值时必须拒绝启动");
    }

    // attempt 持久化失败的同步 stop：终态后不能再产生点结果或重试。
    for (bool writeSucceeds : {true, false}) {
        FakeTransport transport;
        transport.updateSucceeds = writeSucceeds;
        SequenceForwardingEngine engine(&transport);
        bool terminal = false;
        int results = 0;
        bool resultAfterTerminal = false;
        int finishes = 0;
        QObject::connect(&engine, &SequenceForwardingEngine::finished,
                         [&](int, int, int, int, SequenceForwardingFinishReason) {
            terminal = true;
            ++finishes;
        });
        QObject::connect(&engine, &SequenceForwardingEngine::attemptRecorded,
                         [&](const SequenceForwardingAttemptRecord &) { engine.stop(); });
        QObject::connect(&engine, &SequenceForwardingEngine::pointFinished,
                         [&](const SequenceForwardingResult &) { resultAfterTerminal |= terminal; ++results; });
        ok &= require(engine.start({item(1, 1, PointType::YC, "YC1")}, 0), "停止测试应启动");
        ok &= require(waitForFinish(engine), "attempt 回调停止应结束任务");
        QCoreApplication::processEvents();
        ok &= require(terminal && finishes == 1 && results == 1 && !resultAfterTerminal && transport.ycTargets.size() == 1,
                      "确认过的写入先结算点结果，再结束运行；终态后无事件或重试");
    }
    // result 持久化槽位同步 stop 时，摘要计数必须已经一致。
    for (bool writeSucceeds : {true, false}) {
        FakeTransport transport;
        transport.updateSucceeds = writeSucceeds;
        SequenceForwardingEngine engine(&transport);
        int processed = -1, succeeded = -1, failed = -1;
        QObject::connect(&engine, &SequenceForwardingEngine::finished,
                         [&](int, int p, int s, int f, SequenceForwardingFinishReason) {
            processed = p; succeeded = s; failed = f;
        });
        QObject::connect(&engine, &SequenceForwardingEngine::pointFinished,
                         [&](const SequenceForwardingResult &) { engine.stop(); });
        engine.start({item(1, 1, PointType::YC, "YC1"), item(2, 2, PointType::YC, "YC2")}, 0);
        ok &= require(waitForFinish(engine), "result 回调停止应结束任务");
        ok &= require(processed == 1 && processed == succeeded + failed
                          && succeeded == (writeSucceeds ? 1 : 0) && transport.ycTargets.size() == 1,
                      "停止摘要计数应一致且第二点不得执行");
    }
    {
        FakeTransport transport;
        SequenceForwardingEngine engine(&transport);
        QObject::connect(&engine, &SequenceForwardingEngine::pointStarted,
                         [&](int, int, const SequenceForwardingItem &) { engine.stop(); });
        engine.start({item(1, 1, PointType::YC, "YC1")}, 0);
        ok &= require(waitForFinish(engine) && transport.ycTargets.isEmpty(),
                      "pointStarted 回调停止不得继续写值");
    }
    {
        FakeTransport transport;
        SequenceForwardingEngine engine(&transport);
        engine.start({item(1, 1, PointType::YC, "OLD")}, 0);
        engine.stop();
        engine.start({item(2, 1, PointType::YC, "NEW")}, 0);
        ok &= require(waitForFinish(engine) && transport.ycWrites == QStringList{"NEW=2.00"},
                      "停止后立即重启不执行旧队列回调");
    }
    for (bool manual : {false, true}) {
        FakeTransport transport;
        SequenceForwardingEngine engine(&transport);
        QString recorded, attempted;
        QObject::connect(&engine, &SequenceForwardingEngine::pointFinished,
                         [&](const SequenceForwardingResult &result) { recorded = result.sentValue; });
        QObject::connect(&engine, &SequenceForwardingEngine::attemptRecorded,
                         [&](const SequenceForwardingAttemptRecord &attempt) { attempted = attempt.value; });
        SequenceForwardingConfig config;
        config.sendIntervalMs = 0;
        config.ycValueOffset = 0.125;
        config.transferMode = manual ? SequenceForwardingTransferMode::Manual
                                     : SequenceForwardingTransferMode::Automatic;
        auto point = item(7, 1, PointType::YC, "YC7");
        point.testValue = 7.123456789;
        engine.start({point}, config);
        ok &= require(waitForFinish(engine) && transport.ycTargets.size() == 1
                          && recorded.toDouble() == transport.ycTargets.first()
                          && attempted == recorded,
                      "手动/自动遥测的实际发送值、尝试记录和结果记录必须一致");
    }
    return ok ? 0 : 1;
}

SequenceForwardingItem item(int rcdId, int order, int type)
{
    SequenceForwardingItem result;
    result.rcdPointId = rcdId;
    result.scdPointId = rcdId;
    result.orderIndex = order;
    result.pointType = type;
    result.scdReference = QStringLiteral("ref%1").arg(rcdId);
    return result;
}

// 领域回归：参数代码、表格行集合、选择保留和可执行性。
int runPolicyTests()
{
    bool ok = true;

    SequenceForwardingConfig defaults;
    ok &= require(defaults.transferMode == SequenceForwardingTransferMode::Manual,
                  "全局转发方式默认应为手动转发");
    for (const auto mode : {SequenceForwardingTransferMode::Manual,
                            SequenceForwardingTransferMode::Automatic}) {
        ok &= require(sequenceForwardingTransferModeFromCode(sequenceForwardingTransferModeCode(mode)) == mode,
                      "转发模式持久化代码应可往返恢复");
        ok &= require(!sequenceForwardingTransferModeName(mode).isEmpty(), "转发模式应有展示名称");
    }
    ok &= require(sequenceForwardingTransferModeFromCode(QString()) == SequenceForwardingTransferMode::Manual
                      && sequenceForwardingTransferModeFromCode(QStringLiteral("UNKNOWN"))
                          == SequenceForwardingTransferMode::Manual,
                  "空或未知模式代码应安全回退手动模式");
    defaults.transferMode = SequenceForwardingTransferMode::Automatic;
    ok &= require(defaults.transferMode == SequenceForwardingTransferMode::Automatic,
                  "遥信和遥测必须共用全局转发方式");

    // 首次加载默认全选；刷新、排序和切换子信号不扩大发送范围。
    const QHash<int, bool> selection{{11, true}, {22, false}};
    ok &= require(SequenceForwardingPolicy::restoredSelection(11, true, {}, true),
                  "首次加载可执行点应默认选中");
    ok &= require(!SequenceForwardingPolicy::restoredSelection(22, true, selection, false)
                      && SequenceForwardingPolicy::restoredSelection(11, true, selection, false),
                  "按稳定 RCD 主键保留取消和选中状态");
    ok &= require(!SequenceForwardingPolicy::restoredSelection(33, true, selection, false),
                  "刷新中新出现的点不应自动加入发送范围");
    ok &= require(!SequenceForwardingPolicy::restoredSelection(11, false, selection, false)
                      && !SequenceForwardingPolicy::restoredSelection(0, true, {}, true),
                  "失效点和无 RCD 的参考行不可选中");
    ok &= require(!SequenceForwardingPolicy::restoredSelection(11, true, {{11, false}}, false),
                  "全不选后刷新仍不选中");
    for (double value : {7.125, -0.001, 0.123456789012345, 1000000000.001, 0.0}) {
        ok &= require(SequenceForwardingPolicy::formatYcValue(value).toDouble() == value,
                      "遥测记录必须能无损还原为发送目标");
    }
    ok &= require(SequenceForwardingPolicy::formatYcValue(179.1) == QStringLiteral("179.1"),
                  "遥测发送值不得展开 double 的末尾二进制误差");

    // 验收进度只累计成功 attempt：遥信分、合均成功，遥测任意一次成功。
    SequenceForwardingAcceptanceProgress acceptance;
    acceptance.recordSuccessfulAttempt(QStringLiteral("YX_WRITE"), QStringLiteral("合"));
    ok &= require(!acceptance.isAccepted(PointType::YX),
                  "遥信只成功一个状态时不能验收");
    acceptance.recordSuccessfulAttempt(QStringLiteral("YX_OFF"), QStringLiteral("分"));
    ok &= require(acceptance.isAccepted(PointType::YX),
                  "遥信分、合均成功后应验收");
    ok &= require(!acceptance.isAccepted(PointType::YC),
                  "遥信成功记录不能误验收遥测");
    acceptance.recordSuccessfulAttempt(QStringLiteral("YC_WRITE"), QStringLiteral("1.1"));
    ok &= require(acceptance.isAccepted(PointType::YC),
                  "遥测任意一次成功后应验收");

    // 手动批次结束提示只统计从未尝试的点；失败尝试不应误报为“未转发”。
    QVector<SequenceForwardingResultRecord> manualResults(3);
    manualResults[0].rcdPointId = 101;
    manualResults[0].pointType = PointType::YX;
    manualResults[1].rcdPointId = 102;
    manualResults[1].pointType = PointType::YX;
    manualResults[2].rcdPointId = 201;
    manualResults[2].pointType = PointType::YC;
    SequenceForwardingAttemptRecord yxOn;
    yxOn.rcdPointId = 101;
    yxOn.action = QStringLiteral("YX_WRITE");
    yxOn.value = QStringLiteral("合");
    yxOn.success = true;
    SequenceForwardingAttemptRecord yxFailed = yxOn;
    yxFailed.rcdPointId = 102;
    yxFailed.success = false;
    auto manualProgress = SequenceForwardingPolicy::summarizeManualSession(
        manualResults, {yxOn, yxFailed});
    ok &= require(manualProgress.hasAnyAttempt()
                      && manualProgress.yx.totalCount == 2
                      && manualProgress.yx.attemptedCount == 2
                      && manualProgress.yx.unattemptedCount == 0
                      && manualProgress.yx.singleStateCount == 1
                      && manualProgress.yc.totalCount == 1
                      && manualProgress.yc.attemptedCount == 0
                      && manualProgress.yc.unattemptedCount == 1
                      && manualProgress.hasCoverageWarning(),
                  "手动批次应区分未转发、失败和遥信单状态");
    SequenceForwardingAttemptRecord yxOff = yxOn;
    yxOff.action = QStringLiteral("YX_WRITE");
    yxOff.value = QStringLiteral("分");
    SequenceForwardingAttemptRecord yc = yxOn;
    yc.rcdPointId = 201;
    yc.action = QStringLiteral("YC_WRITE");
    yc.value = QStringLiteral("201.1");
    manualProgress = SequenceForwardingPolicy::summarizeManualSession(
        manualResults, {yxOn, yxFailed, yxOff, yc});
    ok &= require(manualProgress.yx.singleStateCount == 0
                      && manualProgress.yc.unattemptedCount == 0
                      && !manualProgress.hasCoverageWarning(),
                  "全部点已尝试且遥信分合齐全时不应提示遗漏");

    // 同类型判定
    ok &= require(SequenceForwardingPolicy::isHomogeneous(
                      {item(1, 1, PointType::YX), item(2, 2, PointType::YX)}),
                  "同类型遥信集合应为同类型");
    ok &= require(!SequenceForwardingPolicy::isHomogeneous({}),
                  "空集合不应视为同类型");
    ok &= require(!SequenceForwardingPolicy::isHomogeneous(
                      {item(1, 1, PointType::YX), item(2, 2, PointType::YC)}),
                  "遥信遥测混排不应视为同类型");
    ok &= require(!SequenceForwardingPolicy::isHomogeneous(
                      {item(1, 1, PointType::YK)}),
                  "遥控不应视为顺序转发同类型");

    // 顺序唯一性
    ok &= require(SequenceForwardingPolicy::isOrderValid(
                      {item(1, 1, PointType::YX), item(2, 3, PointType::YX)}),
                  "非连续但唯一的顺序值应合法");
    ok &= require(!SequenceForwardingPolicy::isOrderValid(
                      {item(1, 1, PointType::YX), item(2, 1, PointType::YX)}),
                  "重复顺序值应判为非法");
    ok &= require(!SequenceForwardingPolicy::isOrderValid(
                      {item(1, 0, PointType::YX)}),
                  "缺失顺序（0）应判为非法");

    // 可执行性原因代码
    RcdPointRecord rcd;
    rcd.id = 1;
    rcd.orderIndex = 1;
    rcd.pointType = PointType::YX;
    PointMappingRecord mapping;
    mapping.id = 9;
    mapping.scdPointId = 5;
    mapping.scdReference = QStringLiteral("IED1/ref");
    mapping.scdPointType = PointType::YX;
    ok &= require(SequenceForwardingPolicy::executabilityCode(PointType::YX, rcd, mapping).isEmpty(),
                  "映射完整应可执行");
    mapping.id = 0;
    ok &= require(SequenceForwardingPolicy::executabilityCode(PointType::YX, rcd, mapping)
                      == QStringLiteral("UNMAPPED"),
                  "未映射应返回 UNMAPPED");
    ok &= require(SequenceForwardingPolicy::executabilityReason(QStringLiteral("UNMAPPED"))
                      == QStringLiteral("未建立 RCD 到 IEC 61850 点的映射"),
                  "稳定原因代码应转换为可读中文");
    ok &= require(SequenceForwardingPolicy::executabilityReason(QStringLiteral("CUSTOM_REASON"))
                      == QStringLiteral("CUSTOM_REASON"),
                  "未知原因代码必须保留原文");
    mapping.id = 9;
    mapping.mappingStatus = QStringLiteral("MANUAL");
    mapping.scdPointId = 0;
    ok &= require(SequenceForwardingPolicy::executabilityCode(PointType::YX, rcd, mapping)
                      == QStringLiteral("MAPPING_CONFLICT"),
                  "映射冲突应返回 MAPPING_CONFLICT");
    mapping.mappingStatus = QStringLiteral("CONFLICT");
    mapping.scdPointId = 5;
    ok &= require(SequenceForwardingPolicy::executabilityCode(PointType::YX, rcd, mapping)
                      == QStringLiteral("MAPPING_CONFLICT"),
                  "多个候选映射应返回 MAPPING_CONFLICT");
    mapping.mappingStatus.clear();
    mapping.scdPointId = 5;
    mapping.scdReference.clear();
    ok &= require(SequenceForwardingPolicy::executabilityCode(PointType::YX, rcd, mapping)
                      == QStringLiteral("REFERENCE_EMPTY"),
                  "Reference 为空应返回 REFERENCE_EMPTY");
    mapping.scdReference = QStringLiteral("IED1/ref");
    mapping.scdPointType = PointType::YC;
    ok &= require(SequenceForwardingPolicy::executabilityCode(PointType::YX, rcd, mapping)
                      == QStringLiteral("TYPE_MISMATCH"),
                  "类型不兼容应返回 TYPE_MISMATCH");
    mapping.scdPointType = PointType::YX;
    ok &= require(SequenceForwardingPolicy::executabilityCode(PointType::YK, rcd, mapping)
                      == QStringLiteral("DIRECTION_UNSUPPORTED"),
                  "遥控应返回 DIRECTION_UNSUPPORTED");
    RcdPointRecord rcdBadOrder = rcd;
    rcdBadOrder.orderIndex = 0;
    ok &= require(SequenceForwardingPolicy::executabilityCode(PointType::YX, rcdBadOrder, mapping)
                      == QStringLiteral("ORDER_INVALID"),
                  "无效顺序应返回 ORDER_INVALID");
    rcd.reference = QStringLiteral("Gate.LD0.P_B5011A.netAErr");
    rcd.orderIndex = 60;
    mapping.id = 9;
    mapping.mappingStatus.clear();
    mapping.scdPointId = 0;
    mapping.scdReference.clear();
    mapping.scdPointType = PointType::Unknown;
    const GatewayNetworkTarget gateway = gatewayNetworkTarget(rcd.reference);
    ok &= require(gateway.iedName == QStringLiteral("P_B5011A")
                      && gateway.networkLeg == QStringLiteral("A"),
                  "通信控制 Reference 应解析出目标 IED 和 A/B 网");
    ok &= require(gatewayNetworkTarget(
                      QStringLiteral("Gate.LD0.P_B5011A.netBErr")).networkLeg
                      == QStringLiteral("B"),
                  "B 网通信控制 Reference 应解析为 B 网");
    rcd.reference = QStringLiteral("Gate.LD0.P_B5011A.netErr");
    ok &= require(gatewayNetworkTarget(rcd.reference).networkLeg == QStringLiteral("A")
                      && SequenceForwardingPolicy::executabilityCode(PointType::YX, rcd, mapping).isEmpty(),
                  "无网别通信点按 A 网解析且无需 SCD 叶子");
    ok &= require(SequenceForwardingPolicy::executabilityCode(PointType::YX, rcd, mapping).isEmpty(),
                  "通信控制点无 SCD 叶子时仍应可执行");
    rcd.reference = QStringLiteral("Gate.LD0.P_B5011A.netCErr");
    ok &= require(!gatewayNetworkTarget(rcd.reference).isValid()
                      && SequenceForwardingPolicy::executabilityCode(PointType::YX, rcd, mapping)
                          == QStringLiteral("UNMAPPED"),
                  "非 A/B 网伪点不能误判为通信控制点");

    // 遥测发送值：RCD 点号加偏移量。
    SequenceForwardingConfig config;
    config.ycValueOffset = 50.0;
    double v = 0.0;
    ok &= require(SequenceForwardingPolicy::ycTestValue(config, 0, v) && v == 50.0,
                  "点号 0 应使用偏移量本身");
    ok &= require(SequenceForwardingPolicy::ycTestValue(config, 7, v) && v == 57.0,
                  "点号 7 应发送点号加偏移量");

    config.ycValueOffset = std::numeric_limits<double>::quiet_NaN();
    ok &= require(!SequenceForwardingPolicy::ycTestValue(config, 1, v),
                  "NaN 偏移量应拒发非法值");

    // 手动值必须是明确且可写入的类型。
    bool yxValue = false;
    ok &= require(SequenceForwardingPolicy::manualYxValue(QVariant(true), yxValue) && yxValue,
                  "手动遥信合状态应通过校验");
    ok &= require(!SequenceForwardingPolicy::manualYxValue(QVariant(QStringLiteral("合")), yxValue),
                  "手动遥信文本值不得隐式转换");
    double ycValue = 0.0;
    ok &= require(SequenceForwardingPolicy::manualYcValue(QVariant(12.5), ycValue)
                      && qFuzzyCompare(ycValue + 1.0, 13.5),
                  "手动遥测数值应通过校验");
    ok &= require(!SequenceForwardingPolicy::manualYcValue(
                      QVariant(std::numeric_limits<double>::infinity()), ycValue),
                  "手动遥测 Inf 应拒绝发送");
    ok &= require(SequenceForwardingPolicy::initialManualYcValue(60, 0.1, ycValue)
                      && qAbs(ycValue - 60.1) < 0.000001,
                  "手动遥测初始值应使用共享偏移量");
    ok &= require(SequenceForwardingPolicy::nextManualYcValue(ycValue, 0.25, ycValue)
                      && qAbs(ycValue - 60.35) < 0.000001,
                  "手动遥测单点成功后应继续增加共享偏移量");
    double overflowYcValue = 0.0;
    ok &= require(!SequenceForwardingPolicy::nextManualYcValue(
                      std::numeric_limits<double>::max(), 0.1, overflowYcValue),
                  "手动遥测步进产生 Inf 时应拒绝更新下一次值");

    // buildTaskRows：任务表以主站点表为行基准。
    {
        // 空输入应返回空集合。
        const auto empty = SequenceForwardingPolicy::buildTaskRows(
            PointType::YX, {}, {}, {});
        ok &= require(empty.isEmpty(), "空输入应返回空行集合");

        // 遥信场景：两个 YX 主站（一个已配对、一个未配对）、
        // 两个 YX RCD、一个 YC RCD、一个 YK 主站。
        // 非当前类型的主站/RCD 一律不进入本 Tab。
        RcdPointRecord yxRcd;
        yxRcd.id = 1;
        yxRcd.orderIndex = 1;
        yxRcd.pointType = PointType::YX;
        RcdPointRecord ycRcd;
        ycRcd.id = 2;
        ycRcd.orderIndex = 2;
        ycRcd.pointType = PointType::YC;
        RcdPointRecord extraYxRcd;
        extraYxRcd.id = 3;
        extraYxRcd.orderIndex = 3;
        extraYxRcd.pointType = PointType::YX;
        MasterPointRecord yxMaster;
        yxMaster.id = 10;
        yxMaster.masterPointNo = 3001;
        yxMaster.pointType = PointType::YX;
        MasterPointRecord yxMasterFree;
        yxMasterFree.id = 11;
        yxMasterFree.masterPointNo = 1001;
        yxMasterFree.pointType = PointType::YX;
        MasterPointRecord ykMaster;
        ykMaster.id = 12;
        ykMaster.masterPointNo = 5001;
        ykMaster.pointType = PointType::YK;
        PointMappingRecord paired;
        paired.masterPointId = 10;
        paired.rcdPointId = 1;

        // 主站行全部保留（按点号升序），未配对的主站退化为参考行；
        // 已配对 RCD 不再作为兜底行；YC/YK 被类型过滤掉。
        const auto rows = SequenceForwardingPolicy::buildTaskRows(
            PointType::YX,
            {ycRcd, extraYxRcd, yxRcd},
            {yxMaster, yxMasterFree, ykMaster},
            {paired});
        ok &= require(rows.size() == 2, "YX 应只得到 2 行（主站行）");
        ok &= require(rows[0].masterPointId == 11 && rows[0].rcdPointId == 0,
                      "未配对主站行（点号 1001）应在前且无 RCD");
        ok &= require(rows[1].masterPointId == 10 && rows[1].rcdPointId == 1,
                      "已配对主站行（点号 3001）应在后且携带 RCD");
        ok &= require(std::none_of(rows.cbegin(), rows.cend(), [](const auto &row) {
                          return row.rcdPointId == 3;
                      }),
                      "主站点表未覆盖的 RCD 必须从页面隐藏");

        // 没有主站点时页面没有可见行，RCD 业务数据本身不受影响。
        const auto hidden = SequenceForwardingPolicy::buildTaskRows(
            PointType::YX, {yxRcd}, {}, {});
        ok &= require(hidden.isEmpty(), "没有主站点时不得显示 RCD 兜底行");

        // 两个主站映射到同一 RCD：只归属第一个主站行，第二个退化为参考行，
        // 避免同一 RCD 被重复转发。
        PointMappingRecord dup2;
        dup2.masterPointId = 11;
        dup2.rcdPointId = 1;
        const auto dup = SequenceForwardingPolicy::buildTaskRows(
            PointType::YX, {yxRcd}, {yxMaster, yxMasterFree}, {paired, dup2});
        ok &= require(dup.size() == 2
                          && dup[0].rcdPointId == 1
                          && dup[1].rcdPointId == 0,
                      "同一 RCD 只归属一个主站行，重复主站退化为参考行");

        // 非当前类型的主站不产生当前 Tab 的行，其关联 RCD 也不能越界显示。
        PointMappingRecord wrongTypePairing;
        wrongTypePairing.masterPointId = 12;   // YK 主站
        wrongTypePairing.rcdPointId = 1;       // YX RCD
        const auto wrongType = SequenceForwardingPolicy::buildTaskRows(
            PointType::YX, {yxRcd}, {ykMaster}, {wrongTypePairing});
        ok &= require(wrongType.isEmpty(),
                      "非当前类型主站的关联 RCD 不得作为兜底行显示");
    }

    return ok ? 0 : 1;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    // 合并源码和测试目标，但保留 CTest 的独立分组及单项失败定位。
    const QStringList arguments = app.arguments();
    if (arguments.size() == 1) {
        int result = runEngineTests();
        result |= runPolicyTests();
        return result;
    }
    if (arguments.size() == 2 && arguments.at(1) == QLatin1String("--engine"))
        return runEngineTests();
    if (arguments.size() == 2 && arguments.at(1) == QLatin1String("--policy"))
        return runPolicyTests();
    require(false, "未知测试分组");
    return 2;
}
