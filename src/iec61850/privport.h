#pragma once

#include <QtGlobal>
#include <QString>

/// 特权端口(<1024)绑定提权工具
///
/// Linux 下绑定 102 等特权端口需要 root。本模块复用网络设置同款 pkexec 提权机制：
/// 1. 主程序以普通用户调用 pkexec <本程序> --bind-61850 <json>，使子进程以 root 运行；
/// 2. root 子进程绑定并监听特权端口，将监听 fd 通过 Unix 域套接字 SCM_RIGHTS 传回；
/// 3. 主程序将 fd 注入 MMSLite gensock 监听（sockSetExternalListenSock）完成监听。
///
/// Windows 下程序本身以管理员(UAC)运行、端口 102 无需特权，本模块为空实现。
namespace PrivPort {

/// 主程序侧：发起 pkexec 提权绑定特权端口并等待接收监听 fd。
/// 成功返回监听 fd（>0，调用方负责注入 gensock 监听）；失败返回 -1 并填充 errMsg。
qintptr bindPrivilegedPort(const QString &ip, quint16 port, QString *errMsg);

/// root 提权子进程侧（main 处理 --bind-61850 参数时调用）：绑定端口并传出 fd。
/// 成功返回 0，失败返回非 0。
int bindPortAsRoot(const QString &jsonPath);

} // namespace PrivPort
