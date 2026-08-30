#include "core/sequenceforwardingengine.h"
#include "core/pointmatchtransport.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QHash>
#include <QTimer>

#include <cstdio>

namespace {

class FakeTransport final : public PointMatchTransport
{
public:
    bool serverRunning = true;
    int clients = 1;
    bool requiredReceivers = true;
    bool pointReady = true;
    bool yxReadable = true;
    bool updateSucceeds = true;
    bool failYxOn = false;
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
    result.scdReference = reference;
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

}  // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    bool ok = true;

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
        ok &= require(!engine.start({item(1, 1, PointType::YX, QStringLiteral("YX1"))}),
                      "没有 IEC 61850 客户端时必须拒绝启动");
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
        config.yxTransferMode = SequenceForwardingTransferMode::Automatic;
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
        config.ycTransferMode = SequenceForwardingTransferMode::Automatic;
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
        config.yxTransferMode = SequenceForwardingTransferMode::Manual;
        auto yx = item(1, 1, PointType::YX, QStringLiteral("YX1"));
        yx.testValue = true;
        ok &= require(engine.start({yx}, config), "手动遥信任务应启动");
        ok &= require(waitForFinish(engine), "手动遥信任务应完成");
        ok &= require(transport.yxWrites == QStringList{QStringLiteral("YX1=1")},
                      "手动遥信只能发送表格设置的一个状态");
    }

    {
        FakeTransport transport;
        SequenceForwardingEngine engine(&transport);
        SequenceForwardingConfig config;
        config.sendIntervalMs = 0;
        config.ycTransferMode = SequenceForwardingTransferMode::Manual;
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
        config.yxTransferMode = SequenceForwardingTransferMode::Manual;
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
        int finishes = 0;
        QObject::connect(&engine, &SequenceForwardingEngine::finished,
                         [&](int, int, int, int, SequenceForwardingFinishReason) {
            terminal = true;
            ++finishes;
        });
        QObject::connect(&engine, &SequenceForwardingEngine::attemptRecorded,
                         [&](const SequenceForwardingAttemptRecord &) { engine.stop(); });
        QObject::connect(&engine, &SequenceForwardingEngine::pointFinished,
                         [&](const SequenceForwardingResult &) { ++results; });
        ok &= require(engine.start({item(1, 1, PointType::YC, "YC1")}, 0), "停止测试应启动");
        ok &= require(waitForFinish(engine), "attempt 回调停止应结束任务");
        QCoreApplication::processEvents();
        ok &= require(terminal && finishes == 1 && results == 0 && transport.ycTargets.size() == 1,
                      "终态后不再回报点完成，也不得继续重试");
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
        config.ycTransferMode = manual ? SequenceForwardingTransferMode::Manual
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
