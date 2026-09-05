#include "remotefileinfo.h"

namespace FileTransfer {

void registerMetaTypes()
{
    PowerComm::FileTransfer::registerMetaTypes();
    qRegisterMetaType<RemoteFileInfo>("FileTransfer::RemoteFileInfo");
    qRegisterMetaType<QList<RemoteFileInfo>>("QList<FileTransfer::RemoteFileInfo>");
    qRegisterMetaType<TransferRecord>("FileTransfer::TransferRecord");
}

ButtonFlags buttonFlagsForState(State state)
{
    switch (state) {
    case State::Idle:
        return {true, false, false, false, false, false};
    case State::Connecting:
        return {false, true, false, false, false, true};
    case State::Connected:
        // V1 尚未交付上传，避免向用户暴露无效入口。
        return {false, true, true, true, false, false};
    case State::Listing:
        return {false, true, false, false, false, true};
    case State::Downloading:
        return {false, true, false, false, false, true};
    case State::Uploading:
        return {false, true, false, false, false, true};
    case State::Cancelling:
        return {false, true, false, false, false, false};
    case State::Error:
        return {true, false, false, false, false, false};
    }
    return {};
}

QString stateText(State state)
{
    switch (state) {
    case State::Idle:
        return QStringLiteral("未连接");
    case State::Connecting:
        return QStringLiteral("正在连接");
    case State::Connected:
        return QStringLiteral("已连接");
    case State::Listing:
        return QStringLiteral("正在获取目录");
    case State::Downloading:
        return QStringLiteral("传输中");
    case State::Uploading:
        return QStringLiteral("传输中");
    case State::Cancelling:
        return QStringLiteral("正在取消");
    case State::Error:
        return QStringLiteral("错误");
    }
    return {};
}

} // namespace FileTransfer
