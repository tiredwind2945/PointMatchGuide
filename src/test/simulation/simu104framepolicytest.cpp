#include "simulation/core/simu104framepolicy.h"

#include <QCoreApplication>
#include <QDebug>

namespace {

bool require(bool condition, const char *message)
{
    if (!condition)
        qCritical() << message;
    return condition;
}

QByteArray iFrame(quint8 type)
{
    QByteArray frame(9, '\0');
    frame[0] = static_cast<char>(0x68);
    frame[1] = 5;
    frame[6] = static_cast<char>(type);
    return frame;
}

QByteArray uFrame(quint8 control)
{
    QByteArray frame(6, '\0');
    frame[0] = static_cast<char>(0x68);
    frame[1] = 4;
    frame[2] = static_cast<char>(control);
    return frame;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    bool ok = true;

    ok &= require(simu104FrameFunction(iFrame(100), false) == QStringLiteral("总召"),
                  "C_IC_NA_1 应分类为总召");
    ok &= require(simu104FrameFunction(iFrame(1), false) == QStringLiteral("遥信"),
                  "M_SP_NA_1 应分类为遥信");
    ok &= require(simu104FrameFunction(iFrame(13), false) == QStringLiteral("遥测"),
                  "M_ME_NC_1 应分类为遥测");
    ok &= require(simu104FrameFunction(iFrame(45), false) == QStringLiteral("遥控/遥调"),
                  "C_SC_NA_1 应分类为遥控/遥调");
    ok &= require(simu104FrameFunction(iFrame(103), false) == QStringLiteral("对时"),
                  "C_CS_NA_1 应分类为对时");
    ok &= require(simu104FrameFunction(uFrame(0x43), false) == QStringLiteral("测试帧"),
                  "TESTFR_ACT 应分类为测试帧");
    ok &= require(simu104FrameFunction(uFrame(0x07), false) == QStringLiteral("链路管理"),
                  "STARTDT_ACT 应分类为链路管理");
    ok &= require(simu104FrameFunction(iFrame(1), true) == QStringLiteral("总召"),
                  "总召窗口内的数据帧应归入总召");
    ok &= require(simu104FrameFunction(QByteArray::fromHex("0102"), false)
                      == QStringLiteral("104通信"),
                  "非法或不完整帧应安全归入通用分类");
    QByteArray giStart = iFrame(100);
    giStart[8] = 6;
    ok &= require(simu104StartsGeneralInterrogation(giStart),
                  "总召激活请求应打开服务端分类窗口");
    QByteArray giFinish = iFrame(100);
    giFinish[8] = 10;
    ok &= require(simu104FinishesGeneralInterrogation(giFinish),
                  "总召激活终止应关闭服务端分类窗口");

    return ok ? 0 : 1;
}
