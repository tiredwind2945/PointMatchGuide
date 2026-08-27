#include "core/filetransfer/remotefileinfo.h"
#include "ui/controllers/filetransfercontroller.h"

#include <QCoreApplication>
#include <QTimer>

using namespace FileTransfer;

/// 覆盖连接尚未完成时关闭“文件传输”应用的线程与对象释放路径。
int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    FileTransferController controller;

    ConnectionParam param;
    param.host = QStringLiteral("127.0.0.1");
    param.port = 1;
    param.protocol = Protocol::Iec104;
    param.timeoutMs = 100;
    controller.connectToHost(param);

    QTimer::singleShot(20, &controller, [&controller, &app]() {
        controller.shutdown();
        app.quit();
    });
    QTimer::singleShot(2000, &app, &QCoreApplication::quit);
    return app.exec();
}
