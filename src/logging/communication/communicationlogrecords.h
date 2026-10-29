#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <QVariantMap>
#include <QVector>

struct ProtocolFieldRecord
{
    QString name;
    QString value;
    QString description;
    int depth = 0;
    int byteOffset = -1;
    int byteLength = 0;
    bool valid = true;
};
struct CommunicationEventRecord
{
    quint64 sequence = 0;
    // UTC 观察时间。适配器未提供时，由 CommunicationLogController 在入队时补当前 UTC 时间。
    QDateTime observedAtUtc;
    // 单调时钟时间（微秒）；只有来源及 clock 相同的记录才可相减。
    qint64 monotonicOffsetUs = -1;
    QString timestampSource;
    QString monotonicSource;
    QString monotonicClock;
    QString protocol;
    QString channelId;
    QString sessionId;
    QString localEndpoint;
    QString remoteEndpoint;
    QString severity;
    QString categoryKey;
    QString categoryLabel;
    QString summary;
    QString detail;
    // 接入方提供的记录来源说明；缺失时不推断错误来源。
    QString sourceText;
    QString correlationId;
    QVector<quint64> relatedFrameIds;
    QVariantMap metadata;
    bool isAnomaly() const
    {
        return severity.compare(QStringLiteral("warning"), Qt::CaseInsensitive) == 0
            || severity.compare(QStringLiteral("error"), Qt::CaseInsensitive) == 0;
    }
};

struct ProtocolFrameRecord
{
    quint64 sequence = 0;
    // UTC 捕获时间，缺省处理同 CommunicationEventRecord::observedAtUtc。
    QDateTime observedAtUtc;
    // 单调时钟时间（微秒）；缺省由控制器补 GUI 观察时间，不能冒充协议采集时间。
    qint64 monotonicOffsetUs = -1;
    QString timestampSource;
    QString monotonicSource;
    QString monotonicClock;
    QString protocol;
    QString channelId;
    QString sessionId;
    QString localEndpoint;
    QString remoteEndpoint;
    QString direction;
    QString layerKey;
    QString layerLabel;
    QString functionKey;
    QString functionLabel;
    QString summary;
    int originalByteCount = 0;
    QByteArray rawBytes;
    bool fullDataAvailable = true;
    // 抓包导出所需的链路层类型（LINKTYPE_*，见 communicationlogexporter）。
    // 当前接入的适配器只提供协议层报文，保持 -1，表示该记录不能用于 PCAP/PCAPNG 导出。
    int captureLinkType = -1;
    QString correlationId;
    QString parseState = QStringLiteral("notParsed");
    QString parseError;
    // 结构化解析字段，由协议适配器填充；通用日志服务不解析协议字节。
    QVector<ProtocolFieldRecord> fields;
    QVariantMap metadata;
};

// 在用户发起保存时冻结的值对象，编码和写盘可以安全地移交后台线程。
struct CommunicationLogSnapshot
{
    QString kind;
    QVector<CommunicationEventRecord> events;
    QVector<ProtocolFrameRecord> frames;
    QVariantMap context;
};
