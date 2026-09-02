#pragma once

#include "ifiletransferclient.h"

namespace FileTransfer {

/// 根据协议类型创建对应的文件传输客户端实例
IFileTransferClient *createClient(Protocol protocol, QObject *parent = nullptr);

} // namespace FileTransfer
