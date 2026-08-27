#pragma once

#include <QDateTime>
#include <QByteArray>
#include <QMetaType>
#include <QString>

namespace FileTransfer {

/// 协议类型
enum class Protocol {
    Iec104,
    Iec61850
};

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

/// 远端文件信息
struct RemoteFileInfo {
    QString name;
    QString fullPath;
    bool isDirectory = false;
    qint64 size = 0;
    QDateTime modifyTime;
    /// 协议侧不透明文件标识；IEC 104 使用两字节小端 NOF。
    QByteArray protocolId;
};

/// 连接参数
struct ConnectionParam {
    QString host;
    quint16 port = 0;
    Protocol protocol = Protocol::Iec104;

    /// IEC 104 专用：公共地址
    quint16 ca = 0;
    /// 传输超时（毫秒）
    int timeoutMs = 10000;
    /// 重试次数
    int retryCount = 3;
    /// IEC 61850 专用：MMS 文件读取块大小
    int blockSize = 65536;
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

Q_DECLARE_METATYPE(FileTransfer::RemoteFileInfo)
Q_DECLARE_METATYPE(FileTransfer::TransferRecord)
