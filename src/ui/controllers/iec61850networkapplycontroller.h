#pragma once

#include "core/iec61850networkrequestbuilder.h"

#include <QObject>
#include <functional>
#include <memory>

class QWidget;

/// 主页面与独立服务端共用的 IEC 61850 系统网络应用编排。
///
/// 负责提权设置主 IP、添加 IED 辅助 IP、回读确认以及 Linux 特权端口预绑定；
/// 不读取 Widget，也不启动协议服务。
class Iec61850NetworkApplyController : public QObject
{
    Q_OBJECT
public:
    using Completion = std::function<void(bool success, qintptr listenSocket)>;

    explicit Iec61850NetworkApplyController(QWidget *window);

    /// 异步应用请求；仅全部网侧回读成功时返回 success=true。
    void apply(const Iec61850NetworkApplyRequest &request,
               const Completion &completion);

private:
    struct ApplyState;

    void applyNext(const std::shared_ptr<ApplyState> &state);
    bool applyDirect(const Iec61850NetworkApplyLeg &leg, QString *error) const;
    bool verifyApplied(const Iec61850NetworkApplyLeg &leg, QString *error) const;
    void finish(const std::shared_ptr<ApplyState> &state, bool success,
                const QString &error = {});

    QWidget *m_window = nullptr;
};
