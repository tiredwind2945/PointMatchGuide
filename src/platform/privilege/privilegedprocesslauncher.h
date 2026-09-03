#pragma once

#include <QString>
#include <QStringList>

namespace PrivilegedProcessLauncher {

/// POSIX shell 单引号转义，仅供提权启动脚本组装和对应单元测试使用。
QString quoteForPosixShell(const QString &raw);

/// 构造经 pkexec 启动当前程序助手模式的参数列表。
QStringList buildPkexecArguments(const QString &appPath,
                                 const QString &modeArgument,
                                 const QString &requestFile);

/// 截取进程诊断输出的尾部，避免把无界文本直接展示到界面。
QString tailOfText(const QString &text, int maxChars);

/// 当前进程是否具备系统网络配置所需的管理员权限。
bool hasElevatedPrivileges();

} // namespace PrivilegedProcessLauncher
