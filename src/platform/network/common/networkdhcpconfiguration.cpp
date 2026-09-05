#include "networkdhcpconfiguration.h"
#include <QProcess>
#include <QRegularExpression>
#include <QFileInfo>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace NetworkDhcpConfiguration {
QString validateInterface(const QString &interfaceName)
{
    const QString name = interfaceName.trimmed();
    if (name.isEmpty() || name.size() > 256)
        return QStringLiteral("请选择有效的网卡。");
    for (const QChar ch : name) {
        if (ch.isNull() || ch.category() == QChar::Other_Control)
            return QStringLiteral("网卡名称包含非法字符。");
    }
    return {};
}

Result apply(const QString &interfaceName, Backend backend, const Runner &runner)
{
    const QString error = validateInterface(interfaceName);
    if (!error.isEmpty())
        return {false, error, {}};
    if (!runner)
        return {false, QStringLiteral("网络配置执行器不可用。"), {}};
    const QString name = interfaceName.trimmed();
    if (backend == Backend::Windows) {
        return runner(QStringLiteral("netsh"),
            {"interface", "ipv4", "set", "address", "name=" + name, "source=dhcp"});
    }
    // UUID 避免连接名称中的冒号、空格和转义字符导致配置到其他连接。
    const Result query = runner(QStringLiteral("nmcli"),
        {"-g", "GENERAL.CON-UUID", "device", "show", name});
    if (!query.success)
        return query;
    const QString uuid = query.output.trimmed();
    static const QRegularExpression uuidPattern(
        QStringLiteral("^[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$"));
    if (!uuidPattern.match(uuid).hasMatch())
        return {false, QStringLiteral("所选网卡没有活动的 NetworkManager 连接，请在系统网络设置中恢复 DHCP。"), {}};
    const Result modify = runner(QStringLiteral("nmcli"),
        {"connection", "modify", "uuid", uuid, "ipv4.method", "auto",
         "ipv4.addresses", "", "ipv4.gateway", ""});
    if (!modify.success)
        return modify;
    const Result activate = runner(QStringLiteral("nmcli"),
        {"--wait", "15", "connection", "up", "uuid", uuid, "ifname", name});
    if (!activate.success)
        return {false, QStringLiteral("已保存 DHCP 配置，但连接激活失败：%1").arg(activate.error), {}};
    return {true, {}, {}};
}

Result apply(const QString &interfaceName)
{
#ifdef Q_OS_WIN
    const Backend backend = Backend::Windows;
#else
    const Backend backend = Backend::NetworkManager;
#endif
    return apply(interfaceName, backend, [](const QString &program, const QStringList &arguments) -> Result {
        // 助手已提权，只运行系统工具，不能从工作目录或用户 PATH 查找同名程序。
        QString executable;
#ifdef Q_OS_WIN
        wchar_t systemDirectory[MAX_PATH];
        const UINT length = GetSystemDirectoryW(systemDirectory, MAX_PATH);
        if (length > 0 && length < MAX_PATH)
            executable = QString::fromWCharArray(systemDirectory) + QStringLiteral("/netsh.exe");
#else
        for (const QString &path : {QStringLiteral("/usr/bin/nmcli"), QStringLiteral("/bin/nmcli")}) {
            if (QFileInfo(path).isExecutable()) {
                executable = path;
                break;
            }
        }
#endif
        if (executable.isEmpty())
            return {false, QStringLiteral("找不到 %1；请在系统网络设置中恢复 DHCP。").arg(program), {}};
        QProcess process;
        process.start(executable, arguments);
        if (!process.waitForStarted(5000))
            return {false, process.errorString(), {}};
        if (!process.waitForFinished(20000)) {
            process.kill();
            process.waitForFinished();
            return {false, QStringLiteral("DHCP 配置执行超时，系统配置可能已部分生效，请刷新检查。"), {}};
        }
        const QString output = QString::fromLocal8Bit(process.readAllStandardOutput()).trimmed();
        QString error = QString::fromLocal8Bit(process.readAllStandardError()).trimmed();
        if (process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0)
            return {true, {}, output};
        if (error.isEmpty()) error = output;
        return {false, error.isEmpty() ? QStringLiteral("DHCP 配置失败（退出码 %1）。").arg(process.exitCode()) : error, {}};
    });
}
}
