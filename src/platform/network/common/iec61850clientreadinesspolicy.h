#pragma once

#include <QString>
#include <QVector>
#include <QHash>

/// IEC 61850 报告接收方角色。角色只由工程配置中的源 IP 识别，未配置或不匹配
/// 的 association 仅在状态展示中标识为“未识别”，仍可作为报告接收方。
enum class Iec61850ClientRole {
    Unknown,
    RemoteDevice,
    MonitoringBackend
};

/// 顺序转发/自动对点使用的 Client 身份配置。
struct Iec61850ClientReadinessConfig {
    QString remoteDeviceClientIp;
    QString monitoringBackendClientIp;
    /// 当前列表中的全部启用接收方；同一角色可配置多个源 IP。
    QHash<QString, Iec61850ClientRole> receiverRoles;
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
    /// 指定 IED 上某角色是否至少有一条已连接的 association。
    static bool isRoleReady(Iec61850ClientRole role, const QString &iedName,
                            const QVector<Iec61850ClientReceiverSession> &sessions,
                            const Iec61850ClientReadinessConfig &config);
    /// 目标 IED 只要存在一条已连接的 association，即可转发。
    static bool isForwardingReady(const QString &iedName,
                                  const QVector<Iec61850ClientReceiverSession> &sessions,
                                  const Iec61850ClientReadinessConfig &config);
    static QString readinessError(const QString &iedName,
                                  const QVector<Iec61850ClientReceiverSession> &sessions,
                                  const Iec61850ClientReadinessConfig &config);
};
