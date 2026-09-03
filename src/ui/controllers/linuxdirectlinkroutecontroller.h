#pragma once

#include "platform/network/linux/linuxdirectlinkroutepolicy.h"

#include <QObject>
#include <functional>

/// 通过现有 pkexec 提权助手应用 Linux 双直连同网段的主机路由。
class LinuxDirectLinkRouteController : public QObject
{
    Q_OBJECT
public:
    using Completion = std::function<void(bool success, const QString &error)>;

    explicit LinuxDirectLinkRouteController(QObject *parent = nullptr);
    void apply(const LinuxDirectLinkRouteConfig &config, Completion completion);
};
