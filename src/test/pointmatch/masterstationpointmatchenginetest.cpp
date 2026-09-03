#include "projectdata/pointtypes.h"
#include "pointmatch/masterstationpointmatch/core/masterstationpointmatchengine.h"
#include "pointmatch/common/core/pointmatchtransport.h"

#include <QCoreApplication>
#include <QDebug>
#include <QtMath>

namespace {

class FakeTransport final : public PointMatchTransport
{
public:
    bool connected104 = true;
    bool running61850 = true;
    int clients = 1;
    bool requiredReceivers = true;
    int yxSendCount = 0;
    int ycSendCount = 0;
    QString lastReference;
    QVariant lastValue;
    quint8 lastQuality = 0;
    QDateTime lastTimestamp;
    bool pointReady = true;

    bool is104Connected() const override { return connected104; }
    int commonAddress() const override { return 1; }
    bool is61850ServerRunning() const override { return running61850; }
    int clientCount() const override { return clients; }
    bool hasRequiredReportReceivers() const override { return requiredReceivers && clients > 0; }
    bool is61850PointReady(const QString &, int) const override { return pointReady; }
    bool readYXValue(const QString &, bool &value) const override { value = false; return pointReady; }
    bool simulateYX(const QString &reference, bool value, quint8 quality,
                    const QDateTime &timestamp) override
    {
        ++yxSendCount;
        lastReference = reference;
        lastValue = value;
        lastQuality = quality;
        lastTimestamp = timestamp;
        return true;
    }
    bool simulateYC(const QString &reference, double value, quint8 quality,
                    const QDateTime &timestamp) override
    {
        ++ycSendCount;
        lastReference = reference;
        lastValue = value;
        lastQuality = quality;
        lastTimestamp = timestamp;
        return true;
    }
    bool sendRemoteControl(int, bool) override { return false; }
    bool sendSetpoint(int, double) override { return false; }

    void receiveYX(quint32 ioa, bool value)
    {
        emit yxReceived(ioa, value, 0, QDateTime::currentDateTime());
    }
    void receiveYC(quint32 ioa, float value)
    {
        emit ycReceived(ioa, value, 0, QDateTime::currentDateTime());
    }
    void completeInitialization() { emit initializationComplete(); }
};

bool require(bool condition, const char *message)
{
    if (!condition)
        qCritical() << message;
    return condition;
}

PointMappingRecord mapping(int id, int rcdPointNo, int type, const QString &reference,
                           double ratio = 1.0)
{
    PointMappingRecord result;
    result.id = id;
    result.masterPointId = id;
    result.rcdPointId = id;
    result.scdPointId = id;
    // 主站 IOA 故意与 RCD 点号不同，验证本模式只按 RCD 派生地址寻址。
    result.masterIoa = rcdPointNo + 10000;
    result.rcdPointNo = rcdPointNo;
    result.masterAsdu = 1;
    result.masterPointType = type;
    result.rcdPointType = type;
    result.scdPointType = type;
    result.masterPointName = QStringLiteral("测试点%1").arg(id);
    result.iedName = QStringLiteral("IED1");
    result.scdReference = reference;
    result.masterRatio = ratio;
    result.mappingStatus = QStringLiteral("AUTO");
    return result;
}

quint32 rcdIoa(int pointType, int pointNo)
{
    return static_cast<quint32>(normalize104Ioa(pointType, pointNo));
}

}  // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    bool ok = true;
    FakeTransport transport;
    MasterStationPointMatchEngine engine(&transport);
    QVector<MasterStationPointMatchResult> results;
    QObject::connect(&engine, &MasterStationPointMatchEngine::pointProcessed,
                     [&results](const MasterStationPointMatchResult &result) {
        results.append(result);
    });

    engine.setMappings({mapping(1, 1001, PointType::YX, QStringLiteral("IED1LD0/LLN0.Alm.stVal")),
                        mapping(2, 2001, PointType::YC, QStringLiteral("IED1LD0/MMXU1.A.phsA.cVal.mag.f"), 2.0)});
    QString error;
    ok &= require(engine.start(&error), "通道和映射就绪时应允许启动");

    ok &= require(engine.isWaitingInitialization(), "启动后应等待104初始化完成标志");
    transport.receiveYX(1001, true);
    ok &= require(transport.yxSendCount == 0 && results.isEmpty(),
                  "初始化期间的数据不得转发或计入自动对点结果");
    transport.completeInitialization();
    ok &= require(!engine.isWaitingInitialization(), "收到初始化完成标志后应放行后续数据");

    transport.receiveYX(1001, true);
    ok &= require(transport.yxSendCount == 1 && transport.lastValue.toBool(),
                  "遥信应转发到唯一 Reference");
    ok &= require(!results.isEmpty() && results.last().status == QStringLiteral("UPDATED"),
                  "遥信成功状态应为 UPDATED");

    transport.receiveYC(rcdIoa(PointType::YC, 2001), 12.5f);
    ok &= require(transport.ycSendCount == 1
                      && qFuzzyCompare(transport.lastValue.toDouble(), 6.25),
                  "遥测一次值应除以主站变比转换为二次值");

    const QDateTime sourceTime = QDateTime::currentDateTime().addSecs(-5);
    emit transport.yxReceived(1001, false, 0x80, sourceTime);
    ok &= require(transport.lastQuality == 0x20 && transport.lastTimestamp == sourceTime,
                  "无效品质和源时标必须转换并传递到 61850 模型");

    transport.pointReady = false;
    transport.receiveYX(1001, true);
    ok &= require(results.last().status == QStringLiteral("SEND_FAILED")
                      && results.last().mappingId == 1
                      && !results.last().reference.isEmpty(),
                  "目标 IED 不可用时不得更新模型且必须保留映射追踪信息");
    transport.pointReady = true;

    transport.receiveYX(9999, true);
    ok &= require(results.last().status == QStringLiteral("UNMAPPED")
                      && transport.yxSendCount == 2,
                  "未知 IOA 不得发送 61850");

    engine.pause();
    transport.receiveYX(1001, false);
    ok &= require(results.last().status == QStringLiteral("PAUSED")
                      && results.last().mappingId == 1
                      && transport.yxSendCount == 2,
                  "暂停期间收到的数据不得补发且必须关联原映射");
    engine.stop();

    engine.setMappings({mapping(3, 3001, PointType::YX, QStringLiteral("A")),
                        mapping(4, 3001, PointType::YX, QStringLiteral("B"))});
    ok &= require(engine.validMappingCount() == 0 && !engine.start(&error),
                  "全部映射均存在歧义时必须禁止启动");
    engine.setMappings({mapping(3, 3001, PointType::YX, QStringLiteral("A")),
                        mapping(4, 3001, PointType::YX, QStringLiteral("B")),
                        mapping(10, 3010, PointType::YX, QStringLiteral("C"))});
    ok &= require(engine.start(&error), "存在至少一个唯一映射时应允许启动");
    transport.completeInitialization();
    transport.receiveYX(3001, true);
    ok &= require(results.last().status == QStringLiteral("AMBIGUOUS"),
                  "运行中的重复 IOA 必须拒绝转发");
    engine.stop();

    PointMappingRecord wrongType = mapping(5, 4001, PointType::YC,
        QStringLiteral("IED1LD0/LLN0.Alm.stVal"), 1.0);
    wrongType.scdPointType = PointType::YX;
    engine.setMappings({wrongType});
    ok &= require(engine.validMappingCount() == 0,
                  "主站与 SCD 类型冲突的映射不得进入执行索引");

    engine.setMappings({mapping(6, 4002, PointType::YC,
                                QStringLiteral("IED1LD0/MMXU1.A.mag.f"), 0.0)});
    ok &= require(engine.validMappingCount() == 0,
                  "零或非法遥测变比不得进入执行索引");

    PointMappingRecord wrongAsdu = mapping(7, 4003, PointType::YX,
                                           QStringLiteral("IED1LD0/LLN0.Alm2.stVal"));
    wrongAsdu.masterAsdu = 2;
    engine.setMappings({wrongAsdu});
    ok &= require(engine.validMappingCount() == 0,
                  "公共地址与当前 104 通道不一致的映射不得执行");

    PointMappingRecord invalidStatus = mapping(11, 4005, PointType::YX,
                                                QStringLiteral("IED1LD0/LLN0.Alm5.stVal"));
    invalidStatus.mappingStatus = QStringLiteral("PASS");
    engine.setMappings({invalidStatus});
    ok &= require(engine.validMappingCount() == 0,
                  "校验结果 PASS 不能被误当作映射状态，页面与引擎仅接受 AUTO/MANUAL");

    engine.setMappings({mapping(8, 4004, PointType::YX,
                                 QStringLiteral("IED1LD0/LLN0.Alm3.stVal"))});
    transport.connected104 = false;
    ok &= require(!engine.start(&error) && error.contains(QStringLiteral("104")),
                  "104 未连接时必须禁止启动");
    transport.connected104 = true;

    // 回归：远动机/网关机未接入时禁止启动；运行中全部断开必须自动停止，
    // 且停止后收到的点位不得再产生“模型已更新”结果。
    engine.setMappings({mapping(9, 5001, PointType::YX,
                                 QStringLiteral("IED1LD0/LLN0.Alm4.stVal"))});
    transport.clients = 0;
    ok &= require(!engine.start(&error) && error.contains(QStringLiteral("接入")),
                  "远动机未接入 61850 服务时必须禁止启动");

    transport.clients = 1;
    ok &= require(engine.start(&error), "远动机接入后应允许重新启动");
    transport.completeInitialization();
    const int resultCountBeforeDisconnect = results.size();
    transport.clients = 0;
    emit transport.channelStateChanged();
    ok &= require(!engine.isRunning(),
                  "客户端全部断开后必须自动停止转发");
    transport.receiveYX(5001, true);
    ok &= require(results.size() == resultCountBeforeDisconnect,
                  "自动停止后收到的遥信不得产生新的处理结果");

    return ok ? 0 : 1;
}
