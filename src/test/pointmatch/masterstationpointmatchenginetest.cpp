#include "pointmatch/masterstationpointmatch/core/masterstationpointmatchengine.h"

#include <QCoreApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTimer>
#include <QtMath>
#include <functional>
#include <limits>

namespace {
using FinishReason = MasterStationPointMatchEngine::FinishReason;
using Outcome = PointMatchTransport::UpdateResult;

class FakeTransport final : public PointMatchTransport
{
public:
    struct Request
    {
        quint64 id = 0;
        QString reference;
        int type = 0;
        QVariant value;
        QDateTime timestamp;
        quint8 quality = 0;
        bool started = false;
    };
    bool connected104 = true, running61850 = true, receivers = true, acceptRequests = true;
    bool autoReply = true;
    bool disconnectOnRejectedRequest = false;
    PointMatchReadiness readiness = PointMatchReadiness::Ready;
    QVector<Request> requests;
    QHash<quint64, Request> pending;
    QVector<Request> writes;
    int cancelCount = 0;
    quint64 nextId = 1;
    QSet<QString> disconnectedIeds;
    QHash<QString, bool> gatewayValues;
    QVariantList sessions;

    bool is104Connected() const override { return connected104; }
    int commonAddress() const override { return 1; }
    bool is61850ServerRunning() const override { return running61850; }
    int clientCount() const override { return receivers ? 1 : 0; }
    bool hasRequiredReportReceivers() const override { return receivers; }
    QString masterReceiverIssue() const override { return QStringLiteral("测试接收方源 IP 不匹配"); }
    QVariantList mmsSessionSnapshot() const override { return sessions; }
    bool is61850PointReady(const QString &, int) const override { return readiness == PointMatchReadiness::Ready; }
    bool is61850PointChannelReady(const QString &reference, int) const override
    {
        const auto gate = gatewayNetworkTarget(reference);
        const auto ied = gate.isValid() ? gate.iedName : reference.section('/', 0, 0);
        return receivers && !disconnectedIeds.contains(ied);
    }
    PointMatchReadiness asyncPointReadiness(const QString &reference, int) const override
    {
        if (!running61850) return PointMatchReadiness::ServerStopped;
        if (gatewayNetworkTarget(reference).isValid()) return PointMatchReadiness::Ready;
        if (!receivers) return PointMatchReadiness::ClientDisconnected;
        return readiness;
    }
    bool readYXValue(const QString &reference, bool &value) const override
    {
        if (!running61850 || !gatewayNetworkTarget(reference).isValid()) return false;
        value = gatewayValues.value(reference, false);
        return true;
    }
    bool simulateYX(const QString &, bool, quint8, const QDateTime &) override { return false; }
    bool simulateYC(const QString &, double, quint8, const QDateTime &) override { return false; }
    bool sendRemoteControl(int, bool) override { return false; }
    bool sendSetpoint(int, double) override { return false; }
    quint64 requestUpdate(const QString &reference, int type, const QVariant &value,
                          const QDateTime &timestamp, quint8 quality = 0) override
    {
        if (!acceptRequests) {
            if (disconnectOnRejectedRequest) connected104 = false;
            return 0;
        }
        Request request{nextId++, reference, type, value, timestamp, quality, false};
        requests.append(request);
        pending.insert(request.id, request);
        if (autoReply)
            QTimer::singleShot(0, this, [this, id = request.id] { complete(id, Outcome::Updated); });
        return request.id;
    }
    void cancelUpdate(quint64 id) override
    {
        ++cancelCount;
        if (!pending.contains(id) || pending.value(id).started) return;
        QTimer::singleShot(0, this, [this, id] { complete(id, Outcome::Cancelled); });
    }
    void complete(quint64 id, Outcome outcome)
    {
        if (!pending.contains(id)) return;
        const auto request = pending.take(id);
        if (outcome == Outcome::Updated) {
            writes.append(request);
            if (gatewayNetworkTarget(request.reference).isValid())
                gatewayValues.insert(request.reference, request.value.toBool());
        }
        emit updateFinished(id, outcome);
    }
    void receiveYX(quint32 ioa, bool value, quint8 quality = 0, const QDateTime &timestamp = {})
    { emit yxReceived(ioa, value, quality, timestamp); }
    void receiveYC(quint32 ioa, float value, quint8 quality = 0, const QDateTime &timestamp = {})
    { emit ycReceived(ioa, value, quality, timestamp); }
};

bool require(bool condition, const char *message)
{
    if (!condition) qCritical() << message;
    return condition;
}

bool waitFor(const std::function<bool()> &condition)
{
    QElapsedTimer timer;
    timer.start();
    while (!condition() && timer.elapsed() < 1000)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    return condition();
}

PointMappingRecord mapping(int id, int number, int type = PointType::YX)
{
    PointMappingRecord point;
    point.id = point.masterPointId = point.rcdPointId = point.scdPointId = id;
    point.rcdPointNo = number;
    point.masterIoa = type == PointType::YC ? 0x4000 + number : number;
    point.masterAsdu = 1;
    point.masterPointType = point.rcdPointType = point.scdPointType = type;
    point.rcdPointName = QStringLiteral("RCD点%1").arg(id);
    point.masterPointName = QStringLiteral("主站点%1").arg(id);
    point.iedName = QStringLiteral("IED1");
    point.scdReference = QStringLiteral("IED1/Point%1").arg(id);
    point.masterRatio = 1;
    point.mappingStatus = QStringLiteral("AUTO");
    return point;
}

struct Fixture
{
    FakeTransport transport;
    MasterStationPointMatchEngine engine;
    QVector<MasterStationPointMatchResult> results;
    QVector<FinishReason> finished;
    QStringList events;

    explicit Fixture(int communicationRecoveryTimeoutMs = 30000)
        : engine(&transport, nullptr, communicationRecoveryTimeoutMs)
    {
        QObject::connect(&engine, &MasterStationPointMatchEngine::pointProcessed,
                         [&] (const auto &result) { results.append(result); events.append("point"); });
        QObject::connect(&engine, &MasterStationPointMatchEngine::finished,
                         [&] (auto reason) { finished.append(reason); events.append("finished"); });
    }
    ~Fixture()
    {
        engine.stop();
        const auto requests = transport.pending.keys();
        for (auto id : requests) transport.complete(id, Outcome::Cancelled);
    }
    bool start(const QVector<PointMappingRecord> &points)
    {
        engine.setMappings(points);
        QString error;
        if (!engine.start(&error)) { qCritical() << error; return false; }
        return true;
    }
};

bool initializationValuesForwarded()
{
    Fixture f;
    QVector<int> receivedPointIds;
    QObject::connect(&f.engine, &MasterStationPointMatchEngine::pointReceived,
        [&receivedPointIds](int id) { receivedPointIds.append(id); });
    f.transport.receiveYX(7, true);
    bool ok = require(f.start({mapping(1, 7), mapping(2, 8, PointType::YC)}), "启动失败");
    ok &= require(f.engine.isRunning() && f.transport.requests.isEmpty()
                  && f.results.isEmpty(), "开始时不得遍历点表发送或处理开始前的样本");
    f.transport.autoReply = false;
    f.transport.receiveYX(999, true);
    f.transport.receiveYX(7, true);
    f.transport.receiveYX(7, false);
    f.transport.receiveYC(0x4008, 20);
    ok &= require(receivedPointIds == QVector<int>({1, 1, 2}) && f.results.isEmpty(),
                  "只对表内已接纳点立即通知跟随定位，不等待转发回执");
    ok &= require(waitFor([&] { return f.transport.requests.size() == 1; })
                  && f.results.isEmpty(), "没有完成标志时首个初始化点应直接派发");
    for (int index = 0; index < 3; ++index) {
        ok &= require(waitFor([&] { return f.transport.requests.size() == index + 1; }),
                      "初始化值应逐条按接收顺序派发");
        f.transport.complete(f.transport.requests[index].id, Outcome::Updated);
    }
    ok &= require(f.results.size() == 3 && f.transport.writes.size() == 3
                  && f.transport.writes[0].value.toBool()
                  && !f.transport.writes[1].value.toBool()
                  && f.transport.writes[2].value.toFloat() == 20.0f
                  && f.results[0].sequence == 1 && f.results[1].sequence == 2
                  && f.results[2].sequence == 3,
                  "初始化合分和遥测都应保序转发并记录实际回执");
    emit f.transport.initializationComplete();
    f.transport.receiveYX(7, true);
    ok &= require(waitFor([&] { return f.transport.requests.size() == 4; }),
                  "可选完成标志不应改变转发状态");
    f.transport.complete(f.transport.requests[3].id, Outcome::Updated);
    return ok;
}

bool receivedIoaOffset()
{
    bool ok = true;
    for (int offset : {0, 1, -1}) {
        Fixture f;
        if (offset != 0) f.engine.setIoaOffset(offset);
        ok &= require(f.start({mapping(1, 1), mapping(2, 1, PointType::YC)}),
                      "地址偏移测试启动失败");
        const quint32 rawYx = quint32(1 - offset);
        const quint32 rawYc = quint32(0x4001 - offset);
        emit f.transport.masterStationYxReceived(rawYx, true, 0, {}, {});
        emit f.transport.masterStationYcReceived(rawYc, 12.5f, 0, {}, {});
        ok &= require(waitFor([&] { return f.results.size() == 2; })
                      && f.results[0].ioa == 1 && f.results[0].masterPointId == 1
                      && f.results[1].ioa == 0x4001 && f.results[1].masterPointId == 2
                      && f.transport.writes.size() == 2
                      && f.transport.writes[0].value.toBool()
                      && f.transport.writes[1].value.toDouble() == 12.5,
                      "接收地址应叠加偏移后定位并记录，点值保持原有处理");
    }
    {
        Fixture f;
        auto last = mapping(1, 1);
        last.masterIoa = 0xFFFFFF;
        f.engine.setIoaOffset(-1);
        ok &= require(f.start({last}), "地址下溢测试启动失败");
        emit f.transport.masterStationYxReceived(0, true, 0, {}, {});
        emit f.transport.masterStationYcReceived(0, 12.5f, 0, {}, {});
        QCoreApplication::processEvents();
        ok &= require(f.results.isEmpty() && f.transport.requests.isEmpty(),
                      "地址下溢不得回绕到有效点或派发更新");
    }
    {
        Fixture f;
        f.engine.setIoaOffset(1);
        ok &= require(f.start({mapping(1, 1), mapping(2, 1, PointType::YC)}),
                      "地址上溢测试启动失败");
        emit f.transport.masterStationYxReceived(0xFFFFFF, true, 0, {}, {});
        emit f.transport.masterStationYcReceived(0xFFFFFF, 12.5f, 0, {}, {});
        QCoreApplication::processEvents();
        ok &= require(f.results.isEmpty() && f.transport.requests.isEmpty(),
                      "地址上溢不得回绕或派发更新");
    }
    return ok;
}

bool taskScopeAndContinuedSequence()
{
    Fixture f;
    const QVector<PointMappingRecord> points{mapping(1, 7), mapping(2, 8, PointType::YC), mapping(3, 9)};
    f.engine.setMappings(points);
    f.engine.setTaskScope({1, 2});
    QString error;
    bool ok = require(f.engine.start(&error, 41), "应从已保存序号继续任务");
    QVector<int> accepted;
    QObject::connect(&f.engine, &MasterStationPointMatchEngine::pointReceived,
                     [&accepted](int id) { accepted.append(id); });
    f.engine.setTaskScope({3});
    f.transport.receiveYX(9, true);
    f.transport.receiveYX(7, true);
    f.transport.receiveYC(0x4008, 20);
    ok &= require(waitFor([&] { return f.results.size() == 3; }), "任务过程结果缺失");
    ok &= require(f.results[0].sequence == 42 && f.results[0].status == "OUT_OF_SCOPE"
                  && f.results[0].convertedValue.isEmpty() && f.results[0].masterPointId == 3
                  && f.results[2].sequence == 44 && f.transport.writes.size() == 2
                  && accepted == QVector<int>({1, 2}),
                  "范围应冻结，范围外样本保留审计但不转发或通知范围覆盖");
    f.engine.stop();
    ok &= require(f.engine.start(&error, 44), "同任务继验应保持范围与序号");
    f.transport.receiveYX(7, false);
    ok &= require(waitFor([&] { return f.results.size() == 4; }) && f.results.last().sequence == 45,
                  "继验过程序号不得重置或覆盖历史");
    f.engine.stop();
    f.engine.setTaskScope({});
    ok &= require(!f.engine.start(&error), "显式空范围不能按全表启动");
    f.engine.clearTaskScope();
    f.transport.receivers = false;
    ok &= require(!f.engine.start(&error) && error == f.transport.masterReceiverIssue(),
                  "启动时接收方失配应保留通信层诊断");
    f.transport.receivers = true;
    ok &= require(f.engine.start(&error), "未指定范围应保留全表旧行为");
    f.engine.stop();
    ok &= require(!f.engine.start(&error, std::numeric_limits<quint64>::max()), "序号上限须拒绝启动");
    const quint64 sqliteMaximum = static_cast<quint64>(std::numeric_limits<qint64>::max());
    ok &= require(!f.engine.start(&error, sqliteMaximum), "SQLite 有符号序号上限不得启动新记录");
    ok &= require(f.engine.start(&error, sqliteMaximum - 1), "最后一个合法 SQLite 序号仍可记录");
    f.engine.pause();
    f.transport.receiveYX(7, true);
    ok &= require(waitFor([&] { return f.results.size() == 5; })
                  && f.results.last().sequence == sqliteMaximum,
                  "最终合法序号不得溢出 SQLite signed64");
    f.engine.resume();
    ok &= require(!f.engine.retryResult(f.results.last(), &error), "序号耗尽时重发不得生成 SQLite 溢出记录");
    f.transport.receiveYX(7, false);
    ok &= require(!f.engine.isRunning() && f.results.size() == 5, "序号耗尽时新样本应终止，不能回绕或溢出");
    return ok;
}

bool explicitRetryPreservesSample()
{
    Fixture f;
    auto inverted = mapping(1, 7);
    inverted.rcdNegative = 1;
    bool ok = require(f.start({inverted, mapping(2, 8, PointType::YC), mapping(3, 9)}), "重发测试启动失败");
    const auto timestamp = QDateTime::currentDateTime().addSecs(-30);
    f.engine.pause();
    f.transport.receiveYX(7, true, 0x80, timestamp);
    f.transport.receiveYC(0x4008, 12.5f, 0, timestamp);
    ok &= require(waitFor([&] { return f.results.size() == 2; }), "暂停样本必须保存过程记录");
    const auto yx = f.results[0];
    const auto yc = f.results[1];
    QString error;
    ok &= require(!f.engine.retryResult(yx, &error), "暂停状态不能显式重发");
    f.engine.resume();
    ok &= require(f.transport.requests.isEmpty(), "继续不能自动回放旧样本");
    ok &= require(f.engine.retryResult(yx, &error) && f.engine.retryResult(yc, &error), "有效失败样本应可显式重发");
    ok &= require(waitFor([&] { return f.results.size() == 4; }), "重发终态缺失");
    ok &= require(f.results[2].sequence == 3 && f.results[2].retryOfSequence == 1
                  && f.results[3].sequence == 4 && f.results[3].retryOfSequence == 2
                  && f.transport.writes.size() == 2 && !f.transport.writes[0].value.toBool()
                  && f.transport.writes[0].quality == 0x20 && f.transport.writes[0].timestamp == timestamp
                  && f.transport.writes[1].value.toDouble() == 12.5
                  && f.results[3].timestamp == timestamp,
                  "重发须保留源时标和原值，重新转换并生成新序号与真实回执");
    ok &= require(!f.engine.retryResult(f.results[2], &error), "已更新样本不能重发");
    auto invalid = yx;
    invalid.receivedValue = "true";
    ok &= require(!f.engine.retryResult(invalid, &error), "非法遥信值不得重发");
    invalid = yc;
    invalid.receivedValue = "inf";
    ok &= require(!f.engine.retryResult(invalid, &error), "非有限遥测不得重发");
    invalid = yx;
    invalid.masterPointId = 3;
    ok &= require(!f.engine.retryResult(invalid, &error), "身份与路由不符不得重发");
    invalid = yx;
    invalid.reference = "IED1/Stale";
    ok &= require(!f.engine.retryResult(invalid, &error), "陈旧引用不得重发");
    invalid = yx;
    invalid.timestamp = {};
    ok &= require(!f.engine.retryResult(invalid, &error), "无原始时标不得重发");
    invalid = yx;
    invalid.sequence = 99;
    ok &= require(!f.engine.retryResult(invalid, &error), "未来序号不得重发");
    f.engine.stop();
    f.engine.setTaskScope({2});
    ok &= require(f.engine.start(&error, 4), "范围测试继验失败");
    ok &= require(!f.engine.retryResult(yx, &error), "范围外旧样本不得重发");
    f.transport.acceptRequests = false;
    ok &= require(f.engine.retryResult(yc, &error), "受理前失败应保存新尝试");
    ok &= require(waitFor([&] { return f.results.size() == 5; })
                  && f.results.last().status == "SEND_FAILED" && f.results.last().retryOfSequence == 2,
                  "显式重发仍须按真实失败回执记录");
    f.transport.acceptRequests = true;
    const float precise = 1.00325365e-36f;
    f.engine.pause();
    f.transport.receiveYC(0x4008, precise, 0, timestamp);
    ok &= require(waitFor([&] { return f.results.size() == 6; }), "精确浮点样本保存失败");
    f.engine.resume();
    ok &= require(f.engine.retryResult(f.results.last(), &error), "精确浮点样本重发失败");
    ok &= require(waitFor([&] { return f.results.size() == 7; })
                  && f.transport.writes.last().value.toDouble() == static_cast<double>(precise),
                  "持久样本文本须支持完整 FLOAT32 往返，重发不得改变原值");
    return ok;
}

bool retryRejectsSupersededInFlightSample()
{
    Fixture f;
    bool ok = require(f.start({mapping(1, 7)}), "新样本重发互斥测试启动失败");
    f.engine.pause();
    f.transport.receiveYX(7, true);
    ok &= require(waitFor([&] { return f.results.size() == 1; }), "暂停记录缺失");
    const auto saved = f.results.first();
    f.engine.resume();
    f.transport.autoReply = false;
    f.transport.receiveYX(7, false);
    ok &= require(waitFor([&] { return f.transport.requests.size() == 1; }), "新样本尚未进入在途状态");
    QString error;
    ok &= require(!f.engine.retryResult(saved, &error) && f.results.size() == 1,
                  "较新值即使尚未保存或完成回执，也不得被旧样本显式重发覆盖");
    f.transport.complete(1, Outcome::Updated);
    return ok;
}

MasterStationRoute communicationRoute(int id, int number, const QString &iedName = "IED1")
{
    MasterStationRoute route{mapping(id, number), 0, true};
    route.mapping.scdPointId = 0;
    route.mapping.iedName = iedName;
    route.mapping.rcdReference = route.mapping.scdReference = QStringLiteral("Gate.LD0.%1.netAErr").arg(iedName);
    return route;
}

bool communicationRouteAdmission()
{
    Fixture f;
    QString error;
    const auto valid = communicationRoute(1, 7);
    bool ok = true;
    for (int kind = 0; kind < 8; ++kind) {
        auto invalid = valid;
        switch (kind) {
        case 0: invalid.mapping.iedName = "IED2"; break;
        case 1: invalid.mapping.scdReference += ' '; break;
        case 2: invalid.mapping.rcdNegative = 1; break;
        case 3: invalid.mapping.masterPointType = PointType::YC; break;
        case 4: invalid.mapping.rcdComposite = true; break;
        case 5: invalid.mapping.mappingStatus = "UNMAPPED"; break;
        case 6: invalid.mapping.masterAsdu = 2; break;
        case 7: invalid.mapping.scdReference = invalid.mapping.rcdReference = "Gate.LD0.IED1.netCErr"; break;
        }
        f.engine.setRoutes({invalid});
        ok &= require(!f.engine.start(&error), "无效通信控制路由不得启动");
    }
    f.engine.setRoutes({valid});
    ok &= require(f.engine.start(&error), "正极性遥信 Gate 路由无需伪造 SCD 点应可启动");
    f.transport.receiveYX(7, true, 0x80);
    ok &= require(waitFor([&] { return f.results.size() == 1; })
                  && f.results[0].status == "INVALID_VALUE" && f.transport.requests.isEmpty(),
                  "通信控制坏品质样本不能改变实际网络");
    return ok;
}

bool plannedCommunicationLossAndRecovery()
{
    Fixture f;
    auto gate = communicationRoute(1, 7);
    gate.mapping.rcdReference = gate.mapping.scdReference = "Gate.LD0.IED1.netErr";
    f.engine.setRoutes({gate});
    QString error;
    bool ok = require(f.engine.start(&error), "通信控制测试启动失败");
    f.transport.autoReply = false;
    f.transport.receiveYX(7, true);
    ok &= require(waitFor([&] { return f.transport.requests.size() == 1; }), "断网请求未提交");
    f.transport.receivers = false;
    emit f.transport.channelStateChanged();
    ok &= require(f.engine.isRunning() && !f.engine.isStopping(), "在途计划断网不能误判意外断线");
    f.transport.complete(1, Outcome::Updated);
    ok &= require(f.results.size() == 1 && f.results[0].status == "UPDATED" && f.engine.isRunning(),
                  "已确认断网后应继续接收恢复指令");
    ok &= require(f.engine.canStartWithoutReceivers(), "纯启动检查须识别已确认禁用的 Gate");
    f.engine.stop();
    ok &= require(f.engine.start(&error, 1), "同协议会话继验应读取已确认的实际禁用状态");
    f.transport.receiveYX(7, false);
    ok &= require(waitFor([&] { return f.transport.requests.size() == 2; }), "无 association 时仍须允许恢复网络");
    f.transport.complete(2, Outcome::Updated);
    emit f.transport.channelStateChanged();
    ok &= require(f.engine.isRunning() && !f.engine.isStopping(), "恢复回执后必须等待 MMS 重新接入");
    ok &= require(!f.engine.canStartWithoutReceivers(), "已恢复网络不能以历史禁用记录豁免启动准入");
    f.transport.receivers = true;
    emit f.transport.channelStateChanged();
    ok &= require(f.engine.isRunning(), "真实重新接入应结束恢复等待");
    f.transport.receivers = false;
    emit f.transport.channelStateChanged();
    ok &= require(!f.engine.isRunning() && f.finished.last() == FinishReason::ChannelInterrupted,
                  "恢复后意外断线不得沿用断网豁免");
    return ok;
}

bool communicationFailuresStayBounded()
{
    const auto gate = communicationRoute(1, 7);
    QString error;
    bool ok = true;
    {
        Fixture f(5);
        f.engine.setRoutes({gate});
        ok &= require(f.engine.start(&error), "恢复超时测试启动失败");
        f.transport.receiveYX(7, true);
        ok &= require(waitFor([&] { return f.results.size() == 1; }), "断网回执缺失");
        f.transport.receivers = false;
        emit f.transport.channelStateChanged();
        f.transport.receiveYX(7, false);
        ok &= require(waitFor([&] { return f.results.size() == 2; }), "恢复回执缺失");
        ok &= require(waitFor([&] { return !f.engine.isRunning(); })
                      && f.finished.last() == FinishReason::ChannelInterrupted,
                      "恢复等待逾期应中断，不能永久豁免断线");
    }
    {
        Fixture f;
        auto ordinary = mapping(2, 8);
        ordinary.iedName = "IED2";
        ordinary.scdReference = "IED2/Point2";
        f.engine.setRoutes({gate, {ordinary, 0}});
        ok &= require(f.engine.start(&error), "多 IED 测试启动失败");
        f.transport.receiveYX(7, true);
        ok &= require(waitFor([&] { return f.results.size() == 1; }), "断网回执缺失");
        f.transport.disconnectedIeds.insert("IED1");
        emit f.transport.channelStateChanged();
        ok &= require(f.engine.isRunning(), "只应豁免计划断开的 IED");
        f.transport.disconnectedIeds.insert("IED2");
        emit f.transport.channelStateChanged();
        ok &= require(!f.engine.isRunning(), "其他普通 IED 意外断线仍须中断");
    }
    {
        Fixture f;
        f.engine.setRoutes({gate});
        ok &= require(f.engine.start(&error), "断网失败测试启动失败");
        f.transport.autoReply = false;
        f.transport.receiveYX(7, true);
        ok &= require(waitFor([&] { return f.transport.requests.size() == 1; }), "断网请求未提交");
        f.transport.receivers = false;
        emit f.transport.channelStateChanged();
        f.transport.complete(1, Outcome::Rejected);
        ok &= require(!f.engine.isRunning() && f.results[0].status == "SEND_FAILED",
                      "失败断网请求不能留下计划断线豁免");
    }
    {
        Fixture f;
        f.engine.setRoutes({gate});
        ok &= require(f.engine.start(&error), "104 断线测试启动失败");
        f.transport.receiveYX(7, true);
        ok &= require(waitFor([&] { return f.results.size() == 1; }), "断网回执缺失");
        f.transport.connected104 = false;
        emit f.transport.channelStateChanged();
        ok &= require(!f.engine.isRunning(), "计划 MMS 断网不得豁免 104 断线");
    }
    {
        Fixture f(5);
        f.engine.setRoutes({gate});
        ok &= require(f.engine.start(&error), "再次计划断网测试启动失败");
        f.transport.receiveYX(7, true);
        ok &= require(waitFor([&] { return f.results.size() == 1; }), "首个断网回执缺失");
        f.transport.receivers = false;
        emit f.transport.channelStateChanged();
        f.transport.receiveYX(7, false);
        ok &= require(waitFor([&] { return f.results.size() == 2; }), "恢复回执缺失");
        f.transport.receiveYX(7, true);
        ok &= require(waitFor([&] { return f.results.size() == 3; }), "再次断网回执缺失");
        QElapsedTimer elapsed;
        elapsed.start();
        waitFor([&] { return elapsed.elapsed() >= 10; });
        ok &= require(f.engine.isRunning(), "再次计划断网应取消先前的重连等待，旧超时不能误中断");
    }
    return ok;
}

bool communicationStartReadinessUsesRequestedScope()
{
    Fixture f;
    const auto gate = communicationRoute(1, 7);
    const auto ordinary = mapping(2, 8);
    f.engine.setRoutes({gate, {ordinary, 0}});
    f.engine.setTaskScope({2});
    f.transport.receivers = false;
    f.transport.gatewayValues.insert(gate.mapping.scdReference, true);
    bool ok = require(!f.engine.canStartWithoutReceivers(), "当前普通点范围不能借用范围外 Gate 豁免");
    ok &= require(f.engine.canStartWithoutReceivers({1}) && f.engine.canStartWithoutReceivers({1, 2}),
                  "所选新任务或历史 Gate 范围应依据已确认禁用状态准入");
    ok &= require(!f.engine.canStartWithoutReceivers({2}) && !f.engine.canStartWithoutReceivers({})
                  && !f.engine.canStartWithoutReceivers({99}), "范围外或空范围 Gate 不得豁免 receiver 准入");
    ok &= require(!f.engine.canStartWithoutReceivers(), "纯检查不能改变当前冻结范围");
    f.transport.gatewayValues[gate.mapping.scdReference] = false;
    ok &= require(!f.engine.canStartWithoutReceivers({1}), "未禁用或已恢复 Gate 不得豁免");
    f.transport.gatewayValues[gate.mapping.scdReference] = true;
    f.transport.connected104 = false;
    ok &= require(!f.engine.canStartWithoutReceivers({1}), "范围内计划禁用不得豁免 104 断开");
    f.transport.connected104 = true;
    f.transport.running61850 = false;
    ok &= require(!f.engine.canStartWithoutReceivers({1}), "范围内计划禁用不得豁免模拟服务停止");
    return ok;
}

bool rejectedRequestSettlesCurrentResultBeforeFinish()
{
    Fixture f;
    bool ok = require(f.start({mapping(1, 7)}), "未受理请求收口测试启动失败");
    f.transport.acceptRequests = false;
    f.transport.disconnectOnRejectedRequest = true;
    f.transport.receiveYX(7, true);
    f.transport.receiveYX(7, false);
    ok &= require(waitFor([&] { return !f.engine.isRunning(); }), "拒绝请求并丢失链路后应结束");
    ok &= require(f.results.size() == 2 && f.results[0].sequence == 1
                  && f.results[0].status == "SEND_FAILED" && f.results[1].sequence == 2
                  && f.results[1].status == "CANCELLED"
                  && f.events == QStringList({"point", "point", "finished"}),
                  "无回执受理失败必须先发布当前点，再收口后续队列及运行终态");
    return ok;
}

bool pauseWithoutInitializationGate()
{
    Fixture f;
    bool ok = require(f.start({mapping(1, 7), mapping(2, 8, PointType::YC)}), "启动失败");
    f.transport.autoReply = false;
    f.transport.receiveYX(7, true);
    ok &= require(waitFor([&] { return f.transport.requests.size() == 1; }), "异步更新未提交");
    f.transport.receiveYX(7, false);
    f.engine.pause();
    f.transport.receiveYC(0x4008, std::numeric_limits<float>::infinity());
    f.engine.resume();
    f.transport.complete(1, Outcome::Updated);
    ok &= require(waitFor([&] { return f.results.size() == 3; }), "暂停数据未收口");
    ok &= require(f.results.size() == 3 && f.results[0].status == "UPDATED"
                  && f.results[1].status == "PAUSED" && f.results[1].mappingId == 1
                  && f.results[2].status == "PAUSED" && f.transport.requests.size() == 1,
                  "暂停排队及暂停新数据不得恢复补发；在途更新保留真实结果");
    f.transport.autoReply = true;
    f.transport.receiveYX(7, false);
    ok &= require(waitFor([&] { return f.results.size() == 4; }), "恢复后新样本未处理");
    f.engine.stop();
    f.transport.receiveYX(7, true);
    ok &= require(!f.engine.isRunning() && f.results.size() == 4
                  && f.finished.size() == 1, "停止后事件必须忽略");
    return ok;
}

bool valuesQualityAndFifo()
{
    Fixture f;
    auto inverted = mapping(1, 7);
    inverted.rcdNegative = 1;
    auto measured = mapping(2, 8, PointType::YC);
    measured.masterRatio = 160;
    bool ok = require(f.start({inverted, measured}), "启动失败");
    const auto source = QDateTime::currentDateTime().addSecs(-5);
    const auto received = source.addSecs(2);
    f.transport.autoReply = false;
    emit f.transport.masterStationYxReceived(7, true, 0x80, source, received);
    f.transport.receiveYX(7, true);
    emit f.transport.masterStationYcReceived(0x4008, 12.5f, 0x01, {}, received);
    f.transport.receiveYX(7, false);
    ok &= require(waitFor([&] { return f.transport.requests.size() == 1; }), "首个请求未提交");
    ok &= require(f.results.isEmpty() && f.transport.pending.size() == 1, "实际回执前不得显示成功或并行派发");
    const auto first = f.transport.requests.first();
    ok &= require(!first.value.toBool() && first.quality == 0x20 && first.timestamp == source,
                  "取反、异常品质及有效源时间必须传给请求");
    for (int index = 0; index < 4; ++index) {
        ok &= require(waitFor([&] { return f.transport.requests.size() == index + 1; }), "FIFO下一个请求缺失");
        f.transport.complete(f.transport.requests[index].id, Outcome::Updated);
    }
    ok &= require(f.results.size() == 4 && f.transport.writes.size() == 4
                  && !f.transport.writes[0].value.toBool() && !f.transport.writes[1].value.toBool()
                  && f.transport.writes[3].value.toBool(), "FIFO应保留重复值且按极性转换");
    ok &= require(f.transport.writes[2].value.toDouble() == static_cast<double>(12.5f)
                  && f.transport.writes[2].quality == 0x20
                  && f.transport.writes[2].timestamp == received,
                  "遥测应原值转发并保留 OV 品质和接收时间");
    ok &= require(f.results[2].receivedValue == f.results[2].convertedValue,
                  "遥测接收值和转发值应显示一致");
    for (int index = 0; index < f.results.size(); ++index)
        ok &= require(f.results[index].sequence == quint64(index + 1) && f.results[index].status == "UPDATED",
                      "结果必须按接收序号排序并等待实际回执");
    ok &= require(f.results[0].pointName == inverted.masterPointName && f.results[0].receivedValue == "1"
                  && f.results[0].convertedValue == "0", "结果必须保存主站名和真实转换值");
    f.engine.stop();
    ok &= require(f.start({inverted}), "重新启动失败");
    f.transport.autoReply = true;
    f.transport.receiveYX(7, true);
    ok &= require(waitFor([&] { return f.results.size() == 5; }) && f.results.last().sequence == 1,
                  "新运行序号须从1开始");
    return ok;
}

bool masterIoaAndCompositeChild()
{
    Fixture f;
    auto ordinary = mapping(1, 7);
    ordinary.masterIoa = 107;
    auto composite = mapping(2, 8);
    composite.rcdComposite = true;
    composite.masterIoa = 108;
    MasterStationRoute child;
    child.mapping = composite;
    child.mapping.id = 0;
    child.mapping.masterPointId = 3;
    child.mapping.masterPointName = QStringLiteral("子信号主站点");
    child.mapping.masterIoa = 208;
    child.mapping.rcdNegative = 1;
    child.mapping.scdReference = QStringLiteral("IED1/Child");
    child.childMemberId = 42;
    f.engine.setRoutes({{ordinary, 0}, {composite, 0}, child});
    QString error;
    bool ok = require(f.engine.validMappingCount() == 2 && f.engine.start(&error),
                      "仅普通点与已绑定子信号可执行");
    f.transport.receiveYX(7, true);
    f.transport.receiveYC(7, 1);
    f.transport.receiveYX(108, true);
    f.transport.receiveYX(107, true);
    f.transport.receiveYX(208, true);
    ok &= require(waitFor([&] { return f.results.size() == 3; }), "点表内接收结果缺失");
    ok &= require(f.transport.writes.size() == 2
                  && f.results[0].status == "UNMAPPED"
                  && f.results[0].ioa == 108
                  && f.results[1].masterPointId == 1
                  && f.results[2].masterPointId == 3
                  && f.results[2].childMemberId == 42
                  && f.results[0].sequence == 1 && f.results[1].sequence == 2
                  && f.results[2].sequence == 3
                  && f.transport.writes[1].reference == child.mapping.scdReference
                  && f.transport.writes[1].value.toBool(),
                  "应忽略点表外 IOA、阻断合成输出并直接转发子信号值");
    f.engine.stop();
    Fixture selectedOutput;
    MasterStationRoute outputLeaf{composite, 42};
    outputLeaf.mapping.scdReference = child.mapping.scdReference;
    outputLeaf.mapping.rcdNegative = 1;
    selectedOutput.engine.setRoutes({outputLeaf});
    ok &= require(selectedOutput.engine.start(&error), "合成输出选中子信号后应可执行");
    selectedOutput.transport.receiveYX(108, true);
    ok &= require(waitFor([&] { return selectedOutput.results.size() == 1; })
                  && selectedOutput.results.first().childMemberId == 42
                  && selectedOutput.results.first().status == "UPDATED"
                  && selectedOutput.transport.writes.size() == 1
                  && selectedOutput.transport.writes.first().value.toBool(),
                  "合成输出 IOA 应将原始遥信值直接写入选中的 SCD 子信号");
    Fixture duplicate;
    MasterPointRecord first;
    first.id = 1;
    first.pointType = PointType::YX;
    first.ioa = 107;
    MasterPointRecord second = first;
    second.id = 4;
    MasterPointRecord childMaster;
    childMaster.id = 3;
    childMaster.pointType = PointType::YX;
    childMaster.ioa = 208;
    duplicate.engine.setRoutes({{ordinary, 0}, child}, {first, second, childMaster});
    ok &= require(duplicate.engine.validMappingCount() == 1
                  && duplicate.engine.start(&error), "重复主站 IOA 不得算作可执行点");
    duplicate.transport.receiveYX(107, true);
    ok &= require(waitFor([&] { return duplicate.results.size() == 1; })
                  && duplicate.results.first().status == "AMBIGUOUS"
                  && duplicate.transport.requests.isEmpty(), "重复主站 IOA 不得派发");
    Fixture orphan;
    orphan.engine.setRoutes({{ordinary, 0}}, {childMaster});
    ok &= require(orphan.engine.validMappingCount() == 0 && !orphan.engine.start(&error),
                  "点表外的映射不得单独使任务可启动");
    Fixture conflictingMapping;
    auto incomplete = ordinary;
    incomplete.id = 9;
    incomplete.scdPointId = 0;
    conflictingMapping.engine.setRoutes({{ordinary, 0}, {incomplete, 0}, child},
                                        {first, childMaster});
    ok &= require(conflictingMapping.engine.validMappingCount() == 1
                  && conflictingMapping.engine.start(&error),
                  "同一主站点的无效映射也应阻断该点，其他点仍可转发");
    conflictingMapping.transport.receiveYX(107, true);
    conflictingMapping.transport.receiveYX(208, true);
    ok &= require(waitFor([&] { return conflictingMapping.results.size() == 2; })
                  && conflictingMapping.results[0].status == "AMBIGUOUS"
                  && conflictingMapping.results[1].status == "UPDATED"
                  && conflictingMapping.transport.writes.size() == 1
                  && conflictingMapping.transport.writes.first().reference == child.mapping.scdReference,
                  "一条有效、一条无效的主站映射不得被当作唯一映射发送");
    Fixture measurement;
    MasterStationRoute ycChild = child;
    ycChild.mapping.masterPointId = 5;
    ycChild.mapping.masterPointType = ycChild.mapping.scdPointType = PointType::YC;
    ycChild.mapping.masterIoa = 9;
    ycChild.mapping.masterRatio = 2;
    ycChild.mapping.scdReference = QStringLiteral("IED1/MeasuredChild");
    ycChild.childMemberId = 43;
    measurement.engine.setRoutes({ycChild});
    ok &= require(measurement.engine.start(&error), "合法子信号遥测应允许启动");
    measurement.transport.receiveYC(0x4009, 20);
    ok &= require(waitFor([&] { return measurement.results.size() == 1; })
                  && measurement.results.first().status == "UPDATED"
                  && measurement.results.first().childMemberId == 43
                  && measurement.transport.writes.size() == 1
                  && measurement.transport.writes.first().value.toDouble() == 20.0
                  && measurement.results.first().receivedValue == measurement.results.first().convertedValue,
                  "子信号遥测应原值更新叶子");
    return ok;
}

bool mappingAndValueRejections()
{
    Fixture f;
    QString error;
    bool ok = true;
    for (int invalidKind = 0; invalidKind < 10; ++invalidKind) {
        auto point = mapping(1, 7);
        switch (invalidKind) {
        case 0: point.rcdComposite = true; break;
        case 1: point.rcdNegative = 2; break;
        case 2: point.rcdNegative = -1; break;
        case 3: point.scdPointType = PointType::YC; break;
        case 4: point.masterAsdu = 2; break;
        case 5: point.mappingStatus = "PASS"; break;
        case 6: point.scdReference.clear(); break;
        case 7: point.rcdPointNo = 0; break;
        case 8: point.masterIoa = 0; break;
        case 9: point.masterIoa = 0x1000000; break;
        }
        f.engine.setMappings({point});
        ok &= require(f.engine.validMappingCount() == 0 && !f.engine.start(&error), "非法映射不应允许启动");
    }
    for (double ratio : {0.0, -1.0, std::numeric_limits<double>::infinity(),
                         std::numeric_limits<double>::quiet_NaN()}) {
        Fixture ratioIgnored;
        auto point = mapping(2, 8, PointType::YC); point.masterRatio = ratio;
        ok &= require(ratioIgnored.start({point}), "遥测变比不参与转发准入");
        ratioIgnored.transport.receiveYC(0x4008, 12.5f);
        ok &= require(waitFor([&] { return ratioIgnored.results.size() == 1; })
                      && ratioIgnored.results.first().status == "UPDATED"
                      && ratioIgnored.results.first().receivedValue == ratioIgnored.results.first().convertedValue
                      && ratioIgnored.transport.writes.size() == 1
                      && ratioIgnored.transport.writes.first().value.toDouble() == 12.5,
                      "遥测原值转发不得依赖点表变比");
    }
    auto wildcard = mapping(1, 7); wildcard.masterAsdu = 0;
    auto duplicate = mapping(2, 9);
    auto duplicate2 = mapping(3, 9);
    auto ignoredRatio = mapping(4, 8, PointType::YC); ignoredRatio.masterRatio = 0.5;
    f.engine.setMappings({duplicate, duplicate2});
    ok &= require(!f.engine.start(&error), "全部歧义映射不得启动");
    ok &= require(f.start({wildcard, duplicate, duplicate2, ignoredRatio}), "有唯一映射时应允许启动");
    f.transport.receiveYX(999, true);
    f.transport.receiveYX(9, true);
    f.transport.receiveYC(0x4008, std::numeric_limits<float>::infinity());
    f.transport.receiveYC(0x4008, std::numeric_limits<float>::quiet_NaN());
    f.transport.receiveYC(0x4008, std::numeric_limits<float>::max());
    f.transport.receiveYC(0x4008, -std::numeric_limits<float>::max());
    ok &= require(waitFor([&] { return f.results.size() == 5; }), "点表内拒绝结果缺失");
    ok &= require(f.transport.requests.size() == 2 && f.results[0].status == "AMBIGUOUS"
                  && f.results[1].status == "INVALID_VALUE"
                  && f.results[2].status == "INVALID_VALUE"
                  && f.results[3].status == "UPDATED" && f.results[3].mappingId == 4
                  && f.results[4].status == "UPDATED"
                  && f.transport.writes.size() == 2
                  && f.transport.writes[0].value.toDouble() == std::numeric_limits<float>::max()
                  && f.transport.writes[1].value.toDouble() == -std::numeric_limits<float>::max(),
                  "点表外 IOA 应忽略，非有限遥测拒绝，有限 FLOAT32 值应原样转发");
    f.engine.stop();
    auto maximum = mapping(4, 8, PointType::YC);
    ok &= require(f.start({maximum}), "合法最大值测试启动失败");
    f.transport.receiveYC(0x4008, std::numeric_limits<float>::max());
    ok &= require(waitFor([&] { return f.results.size() == 6; }) && f.results.last().status == "UPDATED",
                  "FLOAT32最大有限值应允许转发");
    return ok;
}

bool readinessAndFailedRequests()
{
    Fixture f;
    bool ok = require(f.start({mapping(1, 7)}), "启动失败");
    for (auto readiness : {PointMatchReadiness::IedDisconnected, PointMatchReadiness::ReferenceUnavailable,
                           PointMatchReadiness::TypeMismatch, PointMatchReadiness::PointStopped}) {
        const int count = f.results.size(); f.transport.readiness = readiness;
        f.transport.receiveYX(7, true);
        ok &= require(waitFor([&] { return f.results.size() == count + 1; }), "就绪失败结果缺失");
        ok &= require(f.results.last().status == "SEND_FAILED" && f.results.last().mappingId == 1
                      && !f.results.last().reference.isEmpty(), "失败必须保留目标追踪信息");
    }
    f.transport.readiness = PointMatchReadiness::Ready;
    f.transport.acceptRequests = false;
    f.transport.receiveYX(7, true);
    ok &= require(waitFor([&] { return f.results.size() == 5; }) && f.results.last().status == "SEND_FAILED",
                  "请求未受理应显示失败");
    f.transport.acceptRequests = true; f.transport.autoReply = false;
    f.transport.receiveYX(7, true);
    ok &= require(waitFor([&] { return f.transport.requests.size() == 1; }), "请求未提交");
    f.transport.complete(1, Outcome::Rejected);
    ok &= require(f.results.size() == 6 && f.results.last().status == "SEND_FAILED"
                  && f.engine.isRunning(), "拒绝回执不得显示成功，正常拒绝保留运行");
    return ok;
}

bool stoppingAndTimeouts()
{
    bool ok = true;
    for (bool started : {false, true}) {
        Fixture f; f.transport.autoReply = false;
        ok &= require(f.start({mapping(1, 7)}), "启动失败");
        f.transport.receiveYX(7, true);
        ok &= require(waitFor([&] { return f.transport.requests.size() == 1; }), "请求未提交");
        f.transport.pending[1].started = started;
        f.transport.receiveYX(7, false);
        f.engine.stop();
        f.transport.receiveYX(7, true);
        QString error;
        ok &= require(f.engine.isRunning() && f.engine.isStopping() && f.finished.isEmpty()
                      && !f.engine.start(&error), "在途请求结算前不得结束或重新开始");
        if (started) {
            QCoreApplication::processEvents();
            ok &= require(f.results.isEmpty() && f.finished.isEmpty(), "已开始原子请求必须等待实际终态");
            f.transport.complete(1, Outcome::Updated);
        } else {
            ok &= require(waitFor([&] { return !f.engine.isRunning(); }), "排队请求取消未结束");
        }
        ok &= require(!f.engine.isRunning() && f.results.size() == 2 && f.finished.size() == 1
                      && f.finished.first() == FinishReason::UserStopped && f.events.last() == "finished"
                      && f.results[0].status == (started ? "UPDATED" : "CANCELLED")
                      && f.results[1].status == "CANCELLED" && f.transport.requests.size() == 1
                      && f.transport.writes.size() == (started ? 1 : 0),
                      "停止须按真实结果收口在途操作并取消未派发样本");
        emit f.transport.updateFinished(1, Outcome::Updated);
        ok &= require(f.results.size() == 2 && f.finished.size() == 1, "重复回执不得污染终态");
    }
    for (bool started : {false, true}) {
        Fixture f; f.transport.autoReply = false;
        ok &= require(f.start({mapping(1, 7)}), "启动失败");
        f.transport.receiveYX(7, true);
        ok &= require(waitFor([&] { return f.transport.requests.size() == 1; }), "请求未提交");
        f.transport.pending[1].started = started;
        f.transport.receiveYX(7, false);
        if (started) {
            emit f.transport.updateDelayed(1);
            ok &= require(f.engine.isRunning() && f.engine.isStopping() && f.finished.isEmpty(),
                          "已开始请求超时不得提前释放运行");
            f.transport.complete(1, Outcome::Updated);
        } else {
            f.transport.complete(1, Outcome::TimedOut);
        }
        ok &= require(!f.engine.isRunning() && f.finished.size() == 1
                      && f.finished.first() == FinishReason::UpdateTimedOut
                      && f.results.size() == 2 && f.results[1].status == "CANCELLED"
                      && f.transport.requests.size() == 1, "超时必须中断后续派发且准确结束");
        ok &= require(f.results.first().status == (started ? "UPDATED" : "TIMEOUT"),
                      "超时与已开始操作的真实回执须区别记录");
    }
    return ok;
}

bool channelInterruptionAndReentrantStop()
{
    bool ok = true;
    {
        Fixture f;
        f.transport.sessions = {QVariantMap{{"id", "a"}, {"ied", "IED1"}, {"leg", "A"}},
                                QVariantMap{{"id", "b"}, {"ied", "IED1"}, {"leg", "B"}}};
        ok &= require(f.start({mapping(1, 7)}), "双网会话测试启动失败");
        f.transport.sessions.removeFirst(); emit f.transport.channelStateChanged();
        ok &= require(!f.engine.isRunning() && f.finished.size() == 1
                      && f.finished[0] == FinishReason::ChannelInterrupted,
                      "同一 IED 的一个 MMS 会话断开仍须中断");
    }
    {
        Fixture f;
        f.transport.sessions = {QVariantMap{{"id", "a"}, {"ied", "IED1"}, {"leg", "A"}},
                                QVariantMap{{"id", "b"}, {"ied", "IED1"}, {"leg", "B"}}};
        f.engine.setRoutes({communicationRoute(1, 7)});
        ok &= require(f.engine.start(), "通信控制双网测试启动失败");
        f.transport.autoReply = false; f.transport.receiveYX(7, true);
        ok &= require(waitFor([&] { return !f.transport.requests.isEmpty(); }), "断网请求未提交");
        f.transport.sessions.removeFirst(); emit f.transport.channelStateChanged();
        ok &= require(f.engine.isRunning() && !f.engine.isStopping(), "计划断开的 A 网不能中断任务");
        f.transport.sessions.clear(); emit f.transport.channelStateChanged();
        ok &= require(f.engine.isStopping(), "计划断网不得掩盖 B 网意外断开");
        f.transport.complete(1, Outcome::Cancelled);
    }
    {
        Fixture f; f.transport.autoReply = false;
        ok &= require(f.start({mapping(1, 7)}), "迟到终态测试启动失败");
        f.transport.receiveYX(7, true);
        ok &= require(waitFor([&] { return f.transport.requests.size() == 1; }), "请求未提交");
        f.transport.pending[1].started = true;
        f.transport.connected104 = false; emit f.transport.channelStateChanged();
        QEventLoop wait; QTimer::singleShot(2400, &wait, &QEventLoop::quit); wait.exec();
        ok &= require(!f.engine.isRunning() && f.engine.hasUnsettledUpdate()
                      && f.results.size() == 1 && f.results[0].status == "UNKNOWN"
                      && f.finished.size() == 1 && f.finished[0] == FinishReason::ChannelInterrupted,
                      "未返回的在途请求必须结束本轮并保留未知结果");
        f.transport.connected104 = true;
        ok &= require(!f.engine.start(), "真实终态返回前不得启动新轮");
        f.transport.complete(1, Outcome::Updated);
        ok &= require(!f.engine.hasUnsettledUpdate() && f.results.size() == 1
                      && f.engine.start(), "迟到终态仅解除保护，不改写未知记录");
        f.engine.stop();
    }
    for (int channel = 0; channel < 3; ++channel) {
        Fixture f; f.transport.autoReply = false;
        ok &= require(f.start({mapping(1, 7)}), "启动失败");
        f.transport.receiveYX(7, true);
        ok &= require(waitFor([&] { return f.transport.requests.size() == 1; }), "请求未提交");
        f.transport.pending[1].started = true;
        if (channel == 0) f.transport.connected104 = false;
        if (channel == 1) f.transport.running61850 = false;
        if (channel == 2) f.transport.receivers = false;
        emit f.transport.channelStateChanged();
        f.transport.receiveYX(7, false);
        ok &= require(f.engine.isRunning() && f.engine.isStopping() && f.finished.isEmpty(),
                      "断线必须保留未结算原子更新");
        f.transport.complete(1, Outcome::Updated);
        ok &= require(!f.engine.isRunning() && f.finished.size() == 1
                      && f.finished.first() == FinishReason::ChannelInterrupted
                      && f.results.size() == 1, "断线必须以明确中断原因结束且不接受新数据");
    }
    Fixture f;
    ok &= require(f.start({mapping(1, 7)}), "启动失败");
    QObject::connect(&f.engine, &MasterStationPointMatchEngine::pointProcessed,
                     [&] (const auto &) { f.engine.stop(); });
    f.transport.receiveYX(7, true);
    f.transport.receiveYX(7, false);
    ok &= require(waitFor([&] { return !f.engine.isRunning(); }) && f.results.size() == 2
                  && f.finished.size() == 1 && f.results[1].status == "CANCELLED"
                  && f.events.last() == "finished", "保存回调重入停止须完整结算且只结束一次");
    Fixture overflow; overflow.transport.autoReply = false;
    ok &= require(overflow.start({mapping(1, 7)}), "启动失败");
    for (int index = 0; index < 4097; ++index) overflow.transport.receiveYX(7, index % 2);
    ok &= require(!overflow.engine.isRunning() && overflow.results.size() == 4097
                  && overflow.finished.size() == 1 && overflow.finished[0] == FinishReason::QueueOverflow
                  && overflow.transport.requests.isEmpty(), "接收积压必须有限收口且不继续派发");
    Fixture restarted;
    ok &= require(restarted.start({mapping(1, 7)}), "启动失败");
    restarted.engine.stop();
    ok &= require(restarted.finished.size() == 1, "收到点前也必须可以停止");
    ok &= require(restarted.start({mapping(1, 7)}), "重新启动失败");
    restarted.transport.receiveYX(7, true);
    restarted.engine.stop();
    ok &= require(restarted.results.size() == 1 && restarted.results.last().status == "CANCELLED",
                  "尚未提交的接收样本须在停止时结算");
    ok &= require(restarted.start({mapping(1, 7)}), "重新启动失败");
    restarted.transport.receiveYX(7, false);
    ok &= require(waitFor([&] { return restarted.results.size() == 2; })
                  && restarted.transport.writes.size() == 1
                  && !restarted.transport.writes.first().value.toBool()
                  && restarted.results.last().sequence == 1,
                  "旧运行排队回调不得派发旧样本或扰乱新运行");
    return ok;
}
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    bool ok = true;
    ok &= initializationValuesForwarded();
    ok &= receivedIoaOffset();
    ok &= taskScopeAndContinuedSequence();
    ok &= explicitRetryPreservesSample();
    ok &= retryRejectsSupersededInFlightSample();
    ok &= communicationRouteAdmission();
    ok &= plannedCommunicationLossAndRecovery();
    ok &= communicationFailuresStayBounded();
    ok &= communicationStartReadinessUsesRequestedScope();
    ok &= rejectedRequestSettlesCurrentResultBeforeFinish();
    ok &= pauseWithoutInitializationGate();
    ok &= valuesQualityAndFifo();
    ok &= masterIoaAndCompositeChild();
    ok &= mappingAndValueRejections();
    ok &= readinessAndFailedRequests();
    ok &= stoppingAndTimeouts();
    ok &= channelInterruptionAndReentrantStop();
    return ok ? 0 : 1;
}
