#include "simulation/core/simu61850framepolicy.h"

#include <QCoreApplication>
#include <QDebug>

namespace {

bool require(bool condition, const char *message)
{
    if (!condition)
        qCritical() << message;
    return condition;
}

QByteArray wrapMms(const QByteArray &pdu)
{
    QByteArray frame = QByteArray::fromHex("020103a0");
    frame.append(static_cast<char>(pdu.size()));
    frame.append(pdu);
    return frame;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    bool ok = true;

    ok &= require(simu61850FrameFunction(wrapMms(QByteArray::fromHex("a300")))
                      == QStringLiteral("变位"),
                  "InformationReport 应分类为变位");
    ok &= require(simu61850FrameFunction(wrapMms(QByteArray::fromHex("a005020101a400")))
                      == QStringLiteral("数据读取"),
                  "MMS Read 应分类为数据读取");
    ok &= require(simu61850FrameFunction(wrapMms(QByteArray::fromHex("a105020101a500")))
                      == QStringLiteral("数据写入"),
                  "MMS Write 应分类为数据写入");
    ok &= require(simu61850FrameFunction("IED$LLN0$RP$RptEna")
                      == QStringLiteral("报告控制"),
                  "RCB 配置应分类为报告控制");
    ok &= require(simu61850FrameFunction("IED$CSWI1$Oper")
                      == QStringLiteral("遥控/遥调"),
                  "Operate 应分类为遥控/遥调");
    ok &= require(simu61850FrameFunction(QByteArray(), true) == QStringLiteral("总召"),
                  "总召窗口内的报文应分类为总召");
    ok &= require(simu61850FrameFunction(QByteArray::fromHex("0300001611e0"))
                      == QStringLiteral("关联"),
                  "COTP CR 应分类为关联");
    ok &= require(simu61850FrameFunction("invalid") == QStringLiteral("MMS通信"),
                  "非法或不完整帧应安全归入通用分类");

    return ok ? 0 : 1;
}
