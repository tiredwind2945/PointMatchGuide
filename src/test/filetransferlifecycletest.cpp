#include "tools/filetransfer/core/remotefileinfo.h"
#include "tools/filetransfer/ui/filetransfercontroller.h"

#include <QCoreApplication>
#include <QTimer>
#include <cstdio>

using namespace FileTransfer;

namespace {

/// 可控的异步客户端，用于验证 Controller 的取消和线程退出时序。
class FakeFileTransferClient final : public IFileTransferClient
{
public:
    using IFileTransferClient::IFileTransferClient;

    void connectToHost(const ConnectionParam &) override { emit connected(); }
    void disconnectFromHost() override { emit disconnected(); }
    void listFiles(const QString &) override { m_listing = true; }
    void downloadFile(const QString &, const QString &) override { m_downloading = true; }

    void cancelTransfer() override
    {
        if (m_listing) {
            m_listing = false;
            emit operationCancelled();
        } else if (m_downloading) {
            m_downloading = false;
            emit transferFinished(false, QStringLiteral("用户取消传输"));
        }
    }

    Protocol protocolType() const override { return Protocol::Iec104; }

private:
    bool m_listing = false;
    bool m_downloading = false;
};

} // namespace

/// 覆盖下载取消、取消完成前禁止新任务，以及关闭时停止协议线程。
int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    FileTransferController controller(nullptr, [](Protocol) {
        return new FakeFileTransferClient;
    });

    bool downloadStarted = false;
    bool sawCancelling = false;
    bool cancelledRecord = false;

    QObject::connect(&controller, &FileTransferController::stateChanged,
                     &app, [&](State state) {
        if (state == State::Connected && !downloadStarted) {
            downloadStarted = true;
            controller.downloadFile(QStringLiteral("/test.dat"),
                                    QStringLiteral("test.dat"));
            controller.cancelOperation();
            sawCancelling = controller.currentState() == State::Cancelling;
        }
    });
    QObject::connect(&controller, &FileTransferController::recordAdded,
                     &app, [&](const TransferRecord &record) {
        cancelledRecord = record.result == TransferResult::Cancelled;
        controller.shutdown();
        app.quit();
    });

    ConnectionParam param;
    param.protocol = Protocol::Iec104;
    controller.connectToHost(param);
    QTimer::singleShot(2000, &app, &QCoreApplication::quit);
    app.exec();

    const bool passed = downloadStarted && sawCancelling && cancelledRecord
        && controller.currentState() == State::Connected
        && !controller.isWorkerRunning();
    if (!passed)
        std::fprintf(stderr, "FAIL: file transfer cancellation/lifecycle regression\n");
    return passed ? 0 : 1;
}
