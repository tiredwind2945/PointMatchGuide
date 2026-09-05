#pragma once

#include <QString>
#include <QStringList>
#include <functional>

namespace NetworkDhcpConfiguration {
struct Result {
    bool success = false;
    QString error;
    QString output;
};
enum class Backend { Windows, NetworkManager };
// 命令以参数数组传递；可注入无副作用执行器验证失败和部分应用路径。
using Runner = std::function<Result(const QString &, const QStringList &)>;
QString validateInterface(const QString &interfaceName);
Result apply(const QString &interfaceName, Backend backend, const Runner &runner);
// 仅由管理员助手调用，不配置 DNS；Linux 需要已有活动 NetworkManager 连接。
Result apply(const QString &interfaceName);
}
