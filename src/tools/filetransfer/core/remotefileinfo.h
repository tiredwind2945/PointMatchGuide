#pragma once

#include <powercomm/filetransfer/filetransfertypes.h>

#include <QDateTime>
#include <QMetaType>
#include <QString>

namespace FileTransfer {

using Protocol = PowerComm::FileTransfer::Protocol;
using RemoteFileInfo = PowerComm::FileTransfer::RemoteFileInfo;
using ConnectionParam = PowerComm::FileTransfer::ConnectionParam;

/// 连接 / 传输状态机
enum class State {
    Idle,
    Connecting,
    Connected,
    Listing,
    Downloading,
    Uploading,
    Cancelling,
    Error
};

/// 传输方向
enum class Direction {
    Download,
    Upload
};

/// 传输结果
enum class TransferResult {
    Success,
    Failed,
    Cancelled
};

/// 传输记录（用于底部记录表）
struct TransferRecord {
    QDateTime startTime;
    Protocol protocol = Protocol::Iec104;
    Direction direction = Direction::Download;
    QString fileName;
    QString filePath;
    qint64 size = 0;
    TransferResult result = TransferResult::Failed;
    qint64 durationMs = 0;
};

/// 按钮使能矩阵
struct ButtonFlags {
    bool canConnect = false;
    bool canDisconnect = false;
    bool canRefresh = false;
    bool canDownload = false;
    bool canUpload = false;
    bool canStop = false;
};

/// 注册元类型
void registerMetaTypes();

/// 根据当前状态返回按钮使能矩阵
ButtonFlags buttonFlagsForState(State state);

/// 状态对应的中文描述
QString stateText(State state);

} // namespace FileTransfer

Q_DECLARE_METATYPE(FileTransfer::TransferRecord)
