#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

struct Iec104ChannelConfig
{
    QString remoteIp;
    bool enabled = false;
};

/// 每工程唯一的 IEC 104 客户端配置。
struct Iec104Config
{
    QString netcard;
    QString ip;
    QString mask;
    QString gateway;
    QString remoteIp;
    int remotePort = 2404;
    int timeout = 3000;
    int asdu = 1;
    int commonAddressSize = 2;
    int scoFormat = 0;
    int receiveIoaOffset = 0;
    QVector<Iec104ChannelConfig> channels;
    int activeChannel = 0;
    // Versioned device configuration, carried in channels_json for every mode.
    QString deviceConfigJson;
};

/// 每工程唯一的 IEC 61850 服务配置。
struct Protocol61850Config
{
    int projectId = 0;
    QString version = "Edition 1";
    int mmsPort = 102;
    QString timeSync = "本地时钟";
    QString sntpServer;
    QString sntpInterface;
    bool gooseEnabled = false;
    bool svEnabled = false;
    QString scdFile;
    QString subnet;
    QString netcard;
    QString netType = "A";
    bool dualNetworkEnabled = false;
    QString localIp;
    QString localMask;
    QString localGateway;
    QString netcardB;
    QString localIpB;
    QString localMaskB;
    QString localGatewayB;
    QStringList selectedIeds;
    QString remoteDeviceClientIp;
    QString monitoringBackendClientIp;
    QString remoteDeviceInterface;
    QString monitoringBackendInterface;
    QString receiverNetworkJson;
};

/// 自动对点执行参数，对应每工程一条 point_match_config 记录。
struct PointMatchConfig
{
    double ycErrorThresholdPct = 0.5;
    int timeToleranceSec = 2;
    bool requireQualityGood = true;
    int timeoutMs = 5000;
    int retryCount = 1;
    int sendIntervalMs = 200;
};

/// 点表导入偏移参数，按文件类型分别保存。
struct PointTableImportConfig
{
    int fileType = 0;
    int yxOffset = 0;
    int ycOffset = 0;
    int ykOffset = 0;
    int ytOffset = 0;
};
