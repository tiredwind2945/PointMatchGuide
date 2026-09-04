#include "tools/networktool/core/networktoolvalidation.h"
#include "tools/networktool/core/networktoolservices.h"

#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

class NetworkToolValidationTest : public QObject
{
    Q_OBJECT
private slots:
    void acceptsIpv4AndDomain();
    void rejectsUnsafeOrUnsupportedTargets();
    void createsCaptureFilters();
    void validatesPortRange();
    void parsesWindowsPingOutput();
    void parsesLinuxPingOutput();
    void handlesEmptyPingOutput();
    void analyzesRouteTable();
    void formatsPingStatistics();
    void formatsRouteAnalysis();
    void parsesChineseWindowsPingOutput();
    void parsesArpOutputs();
    void filtersExactListeningPort();
    void ignoresRemoteAndEstablishedPorts();
    void parsesLinuxGatewayRoutesAndMetrics();
    void choosesLowestMetricForEqualPrefixes();
    void createsUniqueCapturePathsWithoutOverwrite();
    void validatesAndClassifiesCaptureFilters();
    void classifiesPingFailures();
    void countsIncrementalPcapRecords();
};

void NetworkToolValidationTest::acceptsIpv4AndDomain()
{
    QVERIFY(NetworkTool::isValidTarget(QStringLiteral("192.168.1.10")));
    QVERIFY(NetworkTool::isValidTarget(QStringLiteral("ied-01.station.local")));
    QVERIFY(NetworkTool::isValidTarget(QStringLiteral(" localhost ")));
}

void NetworkToolValidationTest::rejectsUnsafeOrUnsupportedTargets()
{
    QVERIFY(!NetworkTool::isValidTarget(QString()));
    QVERIFY(!NetworkTool::isValidTarget(QStringLiteral("2001:db8::1")));
    QVERIFY(!NetworkTool::isValidTarget(QStringLiteral("127.0.0.1 && shutdown")));
    QVERIFY(!NetworkTool::isValidTarget(QStringLiteral("-invalid.example")));
    QVERIFY(!NetworkTool::isValidTarget(QStringLiteral("invalid-.example")));
}

void NetworkToolValidationTest::createsCaptureFilters()
{
    QCOMPARE(NetworkTool::captureFilter(QString(), 2404), QStringLiteral("tcp port 2404"));
    QCOMPARE(NetworkTool::captureFilter(QStringLiteral("192.168.1.10"), 102),
             QStringLiteral("host 192.168.1.10 and tcp port 102"));
}

void NetworkToolValidationTest::validatesPortRange()
{
    QVERIFY(NetworkTool::isValidPort(1));
    QVERIFY(NetworkTool::isValidPort(2404));
    QVERIFY(NetworkTool::isValidPort(65535));
    QVERIFY(!NetworkTool::isValidPort(0));
    QVERIFY(!NetworkTool::isValidPort(-1));
    QVERIFY(!NetworkTool::isValidPort(65536));
}

void NetworkToolValidationTest::parsesWindowsPingOutput()
{
    const QString output = QStringLiteral(
        "Pinging 192.168.1.10 with 32 bytes of data:\n"
        "Reply from 192.168.1.10: bytes=32 time=1ms TTL=64\n"
        "Reply from 192.168.1.10: bytes=32 time=2ms TTL=64\n"
        "Reply from 192.168.1.10: bytes=32 time=1ms TTL=64\n"
        "Reply from 192.168.1.10: bytes=32 time=3ms TTL=64\n"
        "Ping statistics for 192.168.1.10:\n"
        "    Packets: Sent = 4, Received = 4, Lost = 0 (0% loss),\n"
        "Approximate round trip times in milli-seconds:\n"
        "    Minimum = 1ms, Maximum = 3ms, Average = 1ms");
    const auto stats = NetworkTool::parsePingOutput(output);
    QVERIFY(stats.valid);
    QCOMPARE(stats.sent, 4);
    QCOMPARE(stats.received, 4);
    QCOMPARE(stats.lost, 0);
    QCOMPARE(stats.lossRate, 0.0);
    QCOMPARE(stats.minMs, 1.0);
    QCOMPARE(stats.maxMs, 3.0);
    QCOMPARE(stats.avgMs, 1.0);
}

void NetworkToolValidationTest::parsesLinuxPingOutput()
{
    const QString output = QStringLiteral(
        "PING 192.168.1.10 (192.168.1.10) 56(84) bytes of data.\n"
        "64 bytes from 192.168.1.10: icmp_seq=1 ttl=64 time=0.123 ms\n"
        "64 bytes from 192.168.1.10: icmp_seq=2 ttl=64 time=0.456 ms\n"
        "64 bytes from 192.168.1.10: icmp_seq=3 ttl=64 time=0.789 ms\n"
        "--- 192.168.1.10 ping statistics ---\n"
        "3 packets transmitted, 3 received, 0% packet loss, time 2003ms\n"
        "rtt min/avg/max/mdev = 0.123/0.456/0.789/0.012 ms");
    const auto stats = NetworkTool::parsePingOutput(output);
    QVERIFY(stats.valid);
    QCOMPARE(stats.sent, 3);
    QCOMPARE(stats.received, 3);
    QCOMPARE(stats.lost, 0);
    QCOMPARE(stats.lossRate, 0.0);
    QVERIFY(qAbs(stats.minMs - 0.123) < 0.001);
    QVERIFY(qAbs(stats.avgMs - 0.456) < 0.001);
    QVERIFY(qAbs(stats.maxMs - 0.789) < 0.001);
}

void NetworkToolValidationTest::handlesEmptyPingOutput()
{
    const auto stats1 = NetworkTool::parsePingOutput(QString());
    QVERIFY(!stats1.valid);
    QCOMPARE(stats1.sent, 0);

    const auto stats2 = NetworkTool::parsePingOutput(QStringLiteral("some random text"));
    QVERIFY(!stats2.valid);
}

void NetworkToolValidationTest::analyzesRouteTable()
{
    QList<NetworkTool::NetworkInterfaceInfo> interfaces;
    NetworkTool::NetworkInterfaceInfo iface;
    iface.id = QStringLiteral("eth0");
    iface.name = QStringLiteral("以太网2");
    iface.ipv4Address = QStringLiteral("192.168.1.10");
    interfaces.append(iface);

    NetworkTool::NetworkInterfaceInfo iface2;
    iface2.id = QStringLiteral("eth1");
    iface2.name = QStringLiteral("以太网");
    iface2.ipv4Address = QStringLiteral("10.10.10.50");
    interfaces.append(iface2);

    QList<NetworkTool::RouteInfo> routes;
    NetworkTool::RouteInfo defaultRoute;
    defaultRoute.destination = QStringLiteral("0.0.0.0");
    defaultRoute.netmask = QStringLiteral("0.0.0.0");
    defaultRoute.gateway = QStringLiteral("192.168.1.1");
    defaultRoute.interfaceName = QStringLiteral("以太网2");
    routes.append(defaultRoute);

    NetworkTool::RouteInfo localRoute;
    localRoute.destination = QStringLiteral("192.168.1.0");
    localRoute.netmask = QStringLiteral("255.255.255.0");
    localRoute.gateway = QStringLiteral("On-link");
    localRoute.interfaceName = QStringLiteral("以太网2");
    routes.append(localRoute);

    NetworkTool::RouteInfo remoteRoute;
    remoteRoute.destination = QStringLiteral("10.0.0.0");
    remoteRoute.netmask = QStringLiteral("255.0.0.0");
    remoteRoute.gateway = QStringLiteral("10.10.10.1");
    remoteRoute.interfaceName = QStringLiteral("以太网");
    routes.append(remoteRoute);

    // 测试直连目标
    auto result1 = NetworkTool::analyzeRouteFromTable(
        QStringLiteral("192.168.1.100"), routes, interfaces);
    QVERIFY(result1.valid);
    QCOMPARE(result1.interfaceName, QStringLiteral("以太网2"));
    QCOMPARE(result1.localIp, QStringLiteral("192.168.1.10"));
    QVERIFY(result1.isOnLink);

    // 测试远程目标
    auto result2 = NetworkTool::analyzeRouteFromTable(
        QStringLiteral("10.10.10.5"), routes, interfaces);
    QVERIFY(result2.valid);
    QCOMPARE(result2.interfaceName, QStringLiteral("以太网"));
    QCOMPARE(result2.localIp, QStringLiteral("10.10.10.50"));
    QCOMPARE(result2.nextHop, QStringLiteral("10.10.10.1"));
}

void NetworkToolValidationTest::formatsPingStatistics()
{
    NetworkTool::PingStatistics stats;
    stats.sent = 4;
    stats.received = 3;
    stats.lost = 1;
    stats.lossRate = 25.0;
    stats.minMs = 1.0;
    stats.maxMs = 5.0;
    stats.avgMs = 2.0;
    stats.valid = true;

    const QString formatted = NetworkTool::formatPingStatistics(stats);
    QVERIFY(formatted.contains(QStringLiteral("已发送 4")));
    QVERIFY(formatted.contains(QStringLiteral("已接收 3")));
    QVERIFY(formatted.contains(QStringLiteral("丢失 1")));
    QVERIFY(formatted.contains(QStringLiteral("25.0%")));

    QVERIFY(NetworkTool::formatPingStatistics(NetworkTool::PingStatistics{})
            .contains(QStringLiteral("无有效统计信息")));
}

void NetworkToolValidationTest::formatsRouteAnalysis()
{
    NetworkTool::RouteAnalysisResult result;
    result.valid = true;
    result.target = QStringLiteral("192.168.1.100");
    result.interfaceName = QStringLiteral("以太网2");
    result.localIp = QStringLiteral("192.168.1.10");
    result.nextHop = QStringLiteral("On-link");

    const QString formatted = NetworkTool::formatRouteAnalysis(result);
    QVERIFY(formatted.contains(QStringLiteral("192.168.1.100")));
    QVERIFY(formatted.contains(QStringLiteral("以太网2")));
    QVERIFY(formatted.contains(QStringLiteral("192.168.1.10")));

    QVERIFY(NetworkTool::formatRouteAnalysis(NetworkTool::RouteAnalysisResult{})
            .contains(QStringLiteral("无法分析")));
}

void NetworkToolValidationTest::parsesChineseWindowsPingOutput()
{
    const QString output = QStringLiteral(
        "数据包: 已发送 = 4，已接收 = 3，丢失 = 1 (25% 丢失)，\n"
        "往返行程的估计时间(以毫秒为单位):\n"
        "最短 = 1ms，最长 = 5ms，平均 = 2ms");
    const auto stats = NetworkTool::parsePingOutput(output);
    QVERIFY(stats.valid);
    QCOMPARE(stats.sent, 4);
    QCOMPARE(stats.received, 3);
    QCOMPARE(stats.lost, 1);
    QCOMPARE(stats.avgMs, 2.0);
}

void NetworkToolValidationTest::parsesArpOutputs()
{
    const auto windows = NetworkTool::parseArpOutput(QStringLiteral(
        "  192.168.1.1          00-50-56-c0-00-01     动态\n"));
    QCOMPARE(windows.size(), 1);
    QCOMPARE(windows.first().macAddress, QStringLiteral("00-50-56-c0-00-01"));

    // 不使用 linux 作为变量名：GCC 在部分配置下将其定义为平台预处理宏。
    const auto linuxEntries = NetworkTool::parseArpOutput(QStringLiteral(
        "192.168.1.1 dev eth0 lladdr 00:50:56:c0:00:01 REACHABLE\n"));
    QCOMPARE(linuxEntries.size(), 1);
    QCOMPARE(linuxEntries.first().type, QStringLiteral("REACHABLE"));
}

void NetworkToolValidationTest::filtersExactListeningPort()
{
    const QString output = QStringLiteral(
        "TCP  0.0.0.0:2404  0.0.0.0:0  LISTENING  100\n"
        "TCP  0.0.0.0:12404 0.0.0.0:0  LISTENING  101\n"
        "LISTEN 0 128 [::]:2404 [::]:* users\n");
    const QStringList matched = NetworkTool::filterListeningPort(output, 2404);
    QCOMPARE(matched.size(), 2);
    QVERIFY(!matched.join('\n').contains(QStringLiteral(":12404")));
}

void NetworkToolValidationTest::ignoresRemoteAndEstablishedPorts()
{
    const QString output = QStringLiteral(
        "TCP  192.168.1.10:50000  192.168.1.20:2404  ESTABLISHED  100\n"
        "TCP  0.0.0.0:2404       0.0.0.0:0          ESTABLISHED  101\n"
        "TCP  0.0.0.0:2404       0.0.0.0:0          LISTENING    102\n");
    const QStringList matched = NetworkTool::filterListeningPort(output, 2404);
    QCOMPARE(matched.size(), 1);
    QVERIFY(matched.first().contains(QStringLiteral("LISTENING")));
    QVERIFY(matched.first().endsWith(QStringLiteral("102")));
}

void NetworkToolValidationTest::parsesLinuxGatewayRoutesAndMetrics()
{
    const QString output = QStringLiteral(
        "default via 192.168.1.1 dev eth0 proto dhcp metric 200\n"
        "default via 10.10.10.1 dev eth1 proto static metric 50\n"
        "10.0.0.0/8 via 192.168.1.254 dev eth0 proto static metric 10\n"
        "192.168.1.0/24 dev eth0 proto kernel scope link\n");
    const auto routes = NetworkTool::parseRouteOutput(
        output, NetworkTool::RouteOutputPlatform::Linux);
    QCOMPARE(routes.size(), 4);
    QCOMPARE(routes.at(2).destination, QStringLiteral("10.0.0.0"));
    QCOMPARE(routes.at(2).netmask, QStringLiteral("255.0.0.0"));
    QCOMPARE(routes.at(2).gateway, QStringLiteral("192.168.1.254"));
    QCOMPARE(routes.at(2).interfaceName, QStringLiteral("eth0"));
    QCOMPARE(routes.at(2).metric, 10);
}

void NetworkToolValidationTest::choosesLowestMetricForEqualPrefixes()
{
    QList<NetworkTool::RouteInfo> routes{
        {QStringLiteral("0.0.0.0"), QStringLiteral("0.0.0.0"),
         QStringLiteral("192.168.1.1"), QStringLiteral("eth0"), 200},
        {QStringLiteral("0.0.0.0"), QStringLiteral("0.0.0.0"),
         QStringLiteral("10.10.10.1"), QStringLiteral("eth1"), 50}
    };
    QList<NetworkTool::NetworkInterfaceInfo> interfaces;
    NetworkTool::NetworkInterfaceInfo first;
    first.id = QStringLiteral("eth0");
    first.name = QStringLiteral("以太网 1");
    first.ipv4Address = QStringLiteral("192.168.1.10");
    interfaces.append(first);
    NetworkTool::NetworkInterfaceInfo second;
    second.id = QStringLiteral("eth1");
    second.name = QStringLiteral("以太网 2");
    second.ipv4Address = QStringLiteral("10.10.10.50");
    interfaces.append(second);

    const auto result = NetworkTool::analyzeRouteFromTable(
        QStringLiteral("8.8.8.8"), routes, interfaces);
    QVERIFY(result.valid);
    QCOMPARE(result.interfaceName, QStringLiteral("以太网 2"));
    QCOMPARE(result.nextHop, QStringLiteral("10.10.10.1"));
}

void NetworkToolValidationTest::createsUniqueCapturePathsWithoutOverwrite()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    NetworkTool::PacketCaptureRequest request;
    request.interfaceId = QStringLiteral("eth0");
    QString error;
    const QString first = NetworkTool::Services::createCapturePath(request, directory.path(), &error);
    QVERIFY2(!first.isEmpty(), qPrintable(error));
    const QString second = NetworkTool::Services::createCapturePath(request, directory.path(), &error);
    QVERIFY2(!second.isEmpty(), qPrintable(error));
    QVERIFY(first != second);
    QVERIFY(!QFile::exists(first));
    QVERIFY(!QFile::exists(second));

    const QString existing = directory.filePath(QStringLiteral("existing.pcap"));
    QFile file(existing);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.close();
    request.outputPath = existing;
    QVERIFY(NetworkTool::Services::createCapturePath(request, directory.path(), &error).isEmpty());
    QVERIFY(error.contains(QStringLiteral("已存在")));
}

void NetworkToolValidationTest::validatesAndClassifiesCaptureFilters()
{
    QVERIFY(NetworkTool::Services::isValidCaptureFilter(
        QStringLiteral("host 192.168.1.10 and tcp port 2404")));
    QVERIFY(!NetworkTool::Services::isValidCaptureFilter(QStringLiteral("tcp port 2404\ninvalid")));
    QCOMPARE(NetworkTool::Services::captureFailureSummary(
                 QStringLiteral("tcpdump: syntax error in filter expression")),
             QStringLiteral("过滤表达式无效，请检查后重试"));
    QCOMPARE(NetworkTool::Services::captureFailureSummary(
                 QStringLiteral("Permission denied")),
             QStringLiteral("抓包权限不足"));
}

void NetworkToolValidationTest::classifiesPingFailures()
{
    QCOMPARE(NetworkTool::Services::pingFailureSummary(
                 QStringLiteral("Ping request could not find host device.invalid")),
             QStringLiteral("Ping 域名解析失败"));
    QCOMPARE(NetworkTool::Services::pingFailureSummary(
                 QStringLiteral("Destination Host Unreachable")),
             QStringLiteral("Ping 目标不可达"));
    QCOMPARE(NetworkTool::Services::pingFailureSummary(
                 QStringLiteral("Request timed out.")),
             QStringLiteral("Ping 超时"));
    QCOMPARE(NetworkTool::Services::pingFailureSummary(
                 QStringLiteral("General failure.")),
             QStringLiteral("本地网络异常"));
}

void NetworkToolValidationTest::countsIncrementalPcapRecords()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("sample.pcap"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    const QByteArray globalHeader = QByteArray::fromHex(
        "d4c3b2a1020004000000000000000000ffff000001000000");
    const QByteArray record = QByteArray::fromHex(
        "0000000000000000040000000400000001020304");
    QCOMPARE(file.write(globalHeader), static_cast<qint64>(globalHeader.size()));
    QCOMPARE(file.write(record), static_cast<qint64>(record.size()));
    file.flush();

    NetworkTool::Services::PcapPacketCounter counter;
    QCOMPARE(counter.update(path), quint64(1));
    QCOMPARE(file.write(record), static_cast<qint64>(record.size()));
    file.flush();
    QCOMPARE(counter.update(path), quint64(2));
    file.close();
}

QTEST_APPLESS_MAIN(NetworkToolValidationTest)
#include "networktoolvalidationtest.moc"
