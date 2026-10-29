#pragma once

#include "logging/communication/communicationlogrecords.h"

#include <QByteArray>
#include <QString>

namespace PowerComm { struct Error; }

namespace PowerComm::Iec104 {
struct FrameObservation;
struct ProtocolDiagnostic;
enum class ExchangeKind;
}

// IEC104 客户端/服务端共用的通信日志记录装配：协议名、通道、方向、层级、
// 原始字节与关联号等字段只在这里维护一份。
namespace Iec104Shared {

constexpr auto ClientChannelId = "client";
constexpr auto ServerChannelId = "server";

/// 会话标识与端点：客户端用当前连接快照，服务端用会话 id 与对端地址。
/// 通道标识决定记录归属到哪个通道，缺失会被通信日志丢弃，因此这里禁止默认
/// 构造与聚合初始化，只能经工厂创建，由工厂统一填入通道标识。
class LogEndpoint
{
public:
    /// 客户端通道：sessionId 为空表示该记录不属于某个连接会话。
    static LogEndpoint client(const QString &channelId, const QString &sessionId = {},
                              const QString &remoteEndpoint = {},
                              const QString &localEndpoint = {});
    /// 服务端通道：sessionId 为该连接的会话标识。
    static LogEndpoint server(const QString &sessionId = {},
                              const QString &remoteEndpoint = {},
                              const QString &localEndpoint = {});

    QString channelId;
    QString sessionId;
    QString localEndpoint;
    QString remoteEndpoint;

private:
    LogEndpoint(QString channelId, QString sessionId, QString remoteEndpoint,
                QString localEndpoint);
};

CommunicationEventRecord makeEventRecord(const LogEndpoint &endpoint,
                                        const QString &severity,
                                        const QString &categoryKey,
                                        const QString &categoryLabel,
                                        const QString &summary,
                                        const QString &correlationId = {});

/// functionLabel 与 summary 由调用方传入已本地化文本，避免把界面文案
/// 搬进共享层。
ProtocolFrameRecord makeRawFrameRecord(const LogEndpoint &endpoint,
                                       const QByteArray &frame, bool sent,
                                       const QString &functionLabel,
                                       const QString &summary,
                                       const QString &correlationId = {});

/// 字节解析及捕获时间来自 Core；这里只装配显示字段，禁止重新解码 APDU。
ProtocolFrameRecord makeObservedFrameRecord(const LogEndpoint &endpoint,
                                            const PowerComm::Iec104::FrameObservation &observation);
CommunicationEventRecord makeDiagnosticRecord(const LogEndpoint &endpoint,
                                               const PowerComm::Iec104::ProtocolDiagnostic &diagnostic);
/// 原始错误上下文独立保存，不覆盖产品侧请求、会话或连接状态字段。
void appendErrorMetadata(CommunicationEventRecord &record, const PowerComm::Error &error);
QString clientRequestCorrelationId(const LogEndpoint &endpoint, quint64 requestId);
/// 只消费 Core 明确给出的交换身份；0/None 不能制造一个可关联的请求。
QString exchangeCorrelationId(const LogEndpoint &endpoint,
                              PowerComm::Iec104::ExchangeKind kind, quint64 exchangeId);

}
