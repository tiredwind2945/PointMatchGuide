#pragma once

#include <QString>

/// GOOSE 原始套接字提权工具（Linux AF_PACKET）
///
/// GOOSE 为二层组播报文，需 AF_PACKET 原始套接字（CAP_NET_RAW，即 root 权限）。
/// 复用 61850 特权端口同款 pkexec 机制：
///   1. 主程序以普通用户调用 pkexec <本程序> --goose-open <json>；
///   2. root 子进程打开 AF_PACKET 套接字并绑定网卡、加入组播，将 fd 经 SCM_RIGHTS 传回；
///   3. 主程序直接读写该 fd 完成 GOOSE 收发。
/// Windows 下 AF_PACKET 不存在，本模块为空实现（GOOSE 仅 Linux 支持）。
namespace GooseRoot {

/// root 提权子进程侧（main 处理 --goose-open 参数时调用）。
/// 成功返回 0，失败返回非 0。
int openSocketAsRoot(const QString &jsonPath);

} // namespace GooseRoot
