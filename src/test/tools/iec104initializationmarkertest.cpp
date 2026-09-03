#include "integration/powercomm/communicationfacades.h"

#include <QCoreApplication>
#include <QDebug>

namespace {

bool require(bool condition, const char *message)
{
    if (!condition)
        qCritical() << message;
    return condition;
}

QByteArray marker(quint16 commonAddress)
{
    // TI=100, VSQ=1, COT=10, OA=0, CA, IOA=0, QOI=20。
    QByteArray asdu(10, '\0');
    asdu[0] = static_cast<char>(100);
    asdu[1] = static_cast<char>(1);
    asdu[2] = static_cast<char>(10);
    asdu[4] = static_cast<char>(commonAddress & 0xFF);
    asdu[5] = static_cast<char>((commonAddress >> 8) & 0xFF);
    asdu[9] = static_cast<char>(20);
    return asdu;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    bool ok = true;
    const QByteArray valid = marker(0x1234);
    ok &= require(Iec104Client::isInitializationCompleteAsdu(valid, 0x1234),
                  "精确匹配的初始化完成标志应被接受");

    for (int offset : {0, 1, 2, 6, 9}) {
        QByteArray invalid = valid;
        invalid[offset] = static_cast<char>(static_cast<quint8>(invalid.at(offset)) ^ 0x01);
        ok &= require(!Iec104Client::isInitializationCompleteAsdu(invalid, 0x1234),
                      "TI/VSQ/COT/IOA/QOI 任一不符均应拒绝");
    }
    QByteArray nonZeroOriginator = valid;
    nonZeroOriginator[3] = static_cast<char>(37);
    ok &= require(Iec104Client::isInitializationCompleteAsdu(nonZeroOriginator, 0x1234),
                  "非零 OA 不属于约定条件，不应阻止初始化完成");
    QByteArray testFlag = valid;
    testFlag[2] = static_cast<char>(0x80 | 10);
    ok &= require(!Iec104Client::isInitializationCompleteAsdu(testFlag, 0x1234),
                  "带测试位的 COT 不得视为约定标志");
    ok &= require(!Iec104Client::isInitializationCompleteAsdu(valid, 0x1235),
                  "公共地址不一致时应拒绝标志");
    ok &= require(!Iec104Client::isInitializationCompleteAsdu(valid.left(9), 0x1234),
                  "长度不完整时应拒绝标志");
    return ok ? 0 : 1;
}
