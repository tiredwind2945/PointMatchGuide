#include "core/formalpointmatchengine.h"
#include "core/pointmatchtransport.h"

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
    int yxSendCount = 0;
    int ycSendCount = 0;
    QString lastReference;
    QVariant lastValue;

    bool is104Connected() const override { return connected104; }
    bool is61850ServerRunning() const override { return running61850; }
    int clientCount() const override { return clients; }
    bool simulateYX(const QString &reference, bool value) override
    {
        ++yxSendCount;
        lastReference = reference;
        lastValue = value;
        return true;
    }
    bool simulateYC(const QString &reference, double value) override
    {
        ++ycSendCount;
        lastReference = reference;
        lastValue = value;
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
};

bool require(bool condition, const char *message)
{
    if (!condition)
        qCritical() << message;
    return condition;
}

PointMappingRecord mapping(int id, int ioa, int type, const QString &reference,
                           double ratio = 1.0)
{
    PointMappingRecord result;
    result.id = id;
    result.masterPointId = id;
    result.rcdPointId = id;
    result.scdPointId = id;
    result.masterIoa = ioa;
    result.masterPointType = type;
    result.masterPointName = QStringLiteral("测试点%1").arg(id);
    result.iedName = QStringLiteral("IED1");
    result.scdReference = reference;
    result.masterRatio = ratio;
    result.mappingStatus = QStringLiteral("AUTO");
    return result;
}

}  // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    bool ok = true;
    FakeTransport transport;
    FormalPointMatchEngine engine(&transport);
    QVector<FormalPointMatchResult> results;
    QObject::connect(&engine, &FormalPointMatchEngine::pointProcessed,
                     [&results](const FormalPointMatchResult &result) {
        results.append(result);
    });

    engine.setMappings({mapping(1, 1001, PointType::YX, QStringLiteral("IED1LD0/LLN0.Alm.stVal")),
                        mapping(2, 2001, PointType::YC, QStringLiteral("IED1LD0/MMXU1.A.phsA.cVal.mag.f"), 2.0)});
    QString error;
    ok &= require(engine.start(&error), "通道和映射就绪时应允许启动");

    transport.receiveYX(1001, true);
    ok &= require(transport.yxSendCount == 1 && transport.lastValue.toBool(),
                  "遥信应转发到唯一 Reference");
    ok &= require(!results.isEmpty() && results.last().status == QStringLiteral("UPDATED"),
                  "遥信成功状态应为 UPDATED");

    transport.receiveYC(2001, 12.5f);
    ok &= require(transport.ycSendCount == 1
                      && qFuzzyCompare(transport.lastValue.toDouble(), 25.0),
                  "遥测应按主站变比转换");

    transport.receiveYX(9999, true);
    ok &= require(results.last().status == QStringLiteral("UNMAPPED")
                      && transport.yxSendCount == 1,
                  "未知 IOA 不得发送 61850");

    engine.pause();
    transport.receiveYX(1001, false);
    ok &= require(results.last().status == QStringLiteral("PAUSED")
                      && transport.yxSendCount == 1,
                  "暂停期间收到的数据不得补发");
    engine.stop();

    engine.setMappings({mapping(3, 3001, PointType::YX, QStringLiteral("A")),
                        mapping(4, 3001, PointType::YX, QStringLiteral("B"))});
    ok &= require(engine.start(&error), "存在映射时应允许启动");
    transport.receiveYX(3001, true);
    ok &= require(results.last().status == QStringLiteral("AMBIGUOUS"),
                  "同一 IOA 的多映射必须拒绝转发");
    engine.stop();

    transport.connected104 = false;
    ok &= require(!engine.start(&error) && error.contains(QStringLiteral("104")),
                  "104 未连接时必须禁止启动");

    return ok ? 0 : 1;
}
