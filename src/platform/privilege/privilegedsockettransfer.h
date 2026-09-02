#pragma once

#include <QtGlobal>
#include <QString>

namespace PrivilegedSocketTransfer {

/// 创建用于接收 root 助手传回监听句柄的 Unix 域监听端点。
qintptr createReceiver(const QString &socketPath, QString *errorMsg = nullptr);

/// 从已建立的端点接收 SCM_RIGHTS 句柄并关闭接收端点。
qintptr receiveSocket(qintptr receiver, const QString &socketPath,
                       QString *errorMsg = nullptr);

/// root 助手绑定 TCP 端口并把监听句柄传给普通用户主进程。
bool bindAndSend(const QString &ip, quint16 port, const QString &socketPath,
                 QString *errorMsg = nullptr);

/// 关闭尚未消费的接收端点并清理路径。
void closeReceiver(qintptr receiver, const QString &socketPath);

} // namespace PrivilegedSocketTransfer
