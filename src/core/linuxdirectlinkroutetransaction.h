#pragma once

#include "linuxdirectlinkroutepolicy.h"

#include <QByteArray>
#include <QStringList>
#include <functional>

/// 命令结果保留原始二进制输出，用于无损保存/恢复内核路由属性。
struct DirectLinkCommandResult
{
    bool success = false;
    QByteArray output;
    QString error;
};

/// 无系统调用的事务编排；测试注入假执行器，生产由提权 helper 执行命令。
class LinuxDirectLinkRouteTransaction
{
public:
    using Executor = std::function<DirectLinkCommandResult(
        const QString &, const QStringList &, const QByteArray &)>;

    /// 成功返回空串；失败返回原始错误及回滚状态。调用方必须串行执行同机事务。
    static QString apply(const LinuxDirectLinkRouteConfig &config, const Executor &execute);
};
