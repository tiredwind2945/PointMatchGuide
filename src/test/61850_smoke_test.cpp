// IEC 61850 移植内核冒烟测试（可独立运行，不依赖 GUI/数据库）
//
// 用法：pmg_61850_smoke [SCD文件] [端口]
//   默认端口 1102；SCD 可选（空则启动空服务）。
//   启动后尝试 TCP 连接并发送最小 COTP CR（RFC1006），
//   只要收到任何响应字节即认为协议栈传输层工作正常。
//   退出码：0=通过 1=参数/超时 2=服务启动失败

#include <QCoreApplication>
#include <QTcpSocket>
#include <QTimer>
#include <QtDebug>

#include "iec61850/ported61850server.h"

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    const QString scdFile = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QString();
    const int port = argc > 2 ? QString::fromLocal8Bit(argv[2]).toInt() : 1102;

    Ported61850Server server;
    server.setScdFile(scdFile);

    QString errMsg;
    if (!server.startServer("127.0.0.1", port, &errMsg)) {
        qCritical() << "FAIL: 服务启动失败:" << errMsg;
        return 2;
    }
    qInfo() << "OK: 服务已启动 127.0.0.1:" << port
            << (scdFile.isEmpty() ? QString("(空模型)") : QString("SCD=" + scdFile));

    QTcpSocket sock;
    QByteArray response;
    bool gotResponse = false;
    bool disconnected = false;

    QObject::connect(&sock, &QTcpSocket::connected, &sock, [&sock]() {
        // 最小 COTP CR：TPKT(4) + LI=06 + CR + DST/SRC/class
        const QByteArray cr = QByteArray::fromHex("0300000b06e00001000200");
        sock.write(cr);
    });
    QObject::connect(&sock, &QTcpSocket::readyRead, &sock, [&]() {
        response += sock.readAll();
        gotResponse = true;
    });
    QObject::connect(&sock, &QTcpSocket::disconnected, &sock, [&]() {
        disconnected = true;
    });

    QObject::connect(&sock, &QTcpSocket::errorOccurred, &sock,
                     [&](QAbstractSocket::SocketError e) {
        qWarning() << "socket error:" << e;
        disconnected = true;
    });

    sock.connectToHost("127.0.0.1", port);

    // 3 秒内只要有响应字节就算传输层通过
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &app, [&]() {
        if (gotResponse) {
            qInfo() << "OK: 收到传输层响应字节数 =" << response.size()
                    << "首个字节 =0x" + QString::number(
                           response.isEmpty() ? 0 : quint8(response.at(0)), 16);
            app.exit(0);
        } else {
            qWarning() << "FAIL: 3 秒内未收到任何响应"
                       << (disconnected ? "(连接被关闭)" : "(连接无响应)");
            app.exit(1);
        }
    });
    timer.start(3000);

    return app.exec();
}
