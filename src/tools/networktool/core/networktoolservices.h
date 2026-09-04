#pragma once

#include "networktooltypes.h"

#include <QStringList>

namespace NetworkTool::Services {

/// 交给 QProcess 执行的程序及参数。平台差异只在 Core 辅助层生成。
struct CommandSpec {
    QString program;
    QStringList arguments;
};

struct CaptureCopyResult {
    bool success = false;
    QString detail;
};

/// 枚举本机有效 IPv4 网卡，并补充平台可获得的描述、DNS、MTU 和速率。
QList<NetworkInterfaceInfo> networkInterfaces();

CommandSpec pingCommand(const PingRequest &request);
CommandSpec routeQueryCommand();
CommandSpec arpQueryCommand();
CommandSpec localPortQueryCommand();
CommandSpec captureCommand(const PacketCaptureRequest &request, const QString &outputPath);
QList<RouteInfo> parseSystemRouteOutput(const QString &output);

/// 将 Qt 网卡标识转换为抓包程序可识别的接口名。
QString captureInterfaceName(const QString &interfaceId);

/// 只做边界和字符级校验；具体 BPF 语义由抓包程序校验并返回可读错误。
bool isValidCaptureFilter(const QString &filter);
QString captureFailureSummary(const QString &standardError);
QString pingFailureSummary(const QString &output);

/// 将监听端口结果格式化为稳定输出；有权限时补充进程名。
QString formatLocalPortResult(const QString &output, quint16 port);

/// 生成不会覆盖现有抓包的输出路径；失败时返回空字符串并写入 error。
QString createCapturePath(const PacketCaptureRequest &request,
                          const QString &defaultDirectory,
                          QString *error);

/// 分块、原子地复制抓包文件，可安全放入后台任务执行。
CaptureCopyResult copyCaptureFile(const QString &sourcePath, const QString &destinationPath);

/// 增量读取传统 PCAP 文件，避免反复扫描整个抓包。
class PcapPacketCounter
{
public:
    void reset();
    quint64 update(const QString &path);
    quint64 count() const;

private:
    qint64 m_offset = 0;
    quint64 m_count = 0;
    bool m_headerRead = false;
    bool m_littleEndian = true;
};

} // namespace NetworkTool::Services
