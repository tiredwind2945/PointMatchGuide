#pragma once

#include <QString>
#include <QVector>

/// IEC 61850 报告接收方角色。角色只由工程配置中的源 IP 识别，未配置或不匹配
/// 的 association 不参与“远动机 + 监控后台均就绪”的转发判定。
enum class Iec61850ClientRole {
    Unknown,
    RemoteDevice,
    MonitoringBackend
};

/// 顺序转发/自动对点使用的 Client 身份配置。
struct Iec61850ClientReadinessConfig {
    QString remoteDeviceClientIp;
    QString monitoringBackendClientIp;
    bool requireDualClientReport = true;
};

/// 产品层维护的 Association 状态摘要，不携带协议栈对象或 UI 类型。
struct Iec61850ClientReceiverSession {
    quint64 associationId = 0;
    QString remoteIp;
    QString iedName;
    bool connected = false;
    bool reportEnabled = false;
};

/// 多 Client 的角色识别与报告就绪规则。
class Iec61850ClientReadinessPolicy
{
public:
    static Iec61850ClientRole roleForRemoteIp(
        const QString &remoteIp, const Iec61850ClientReadinessConfig &config);
    static QString roleName(Iec61850ClientRole role);
    /// 指定 IED 上某角色是否至少有一条已连接且 RptEna 的 association。
    static bool isRoleReady(Iec61850ClientRole role, const QString &iedName,
                            const QVector<Iec61850ClientReceiverSession> &sessions,
                            const Iec61850ClientReadinessConfig &config);
    /// 双 Client 模式要求两个配置 IP 均有效且分别报告就绪；兼容模式只要求
    /// 至少一条 association 已启用报告。
    static bool isForwardingReady(const QString &iedName,
                                  const QVector<Iec61850ClientReceiverSession> &sessions,
                                  const Iec61850ClientReadinessConfig &config);
    static QString readinessError(const QString &iedName,
                                  const QVector<Iec61850ClientReceiverSession> &sessions,
                                  const Iec61850ClientReadinessConfig &config);
};
