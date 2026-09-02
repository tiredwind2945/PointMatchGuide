#include "platform/network/networkhelper.h"

#include <QCoreApplication>
#include <QDebug>

// 提权助手启动链路的纯函数回归：
// Linux 通道建立界面设置网络经 pkexec + /bin/sh 中转执行（见 networkconfigcontroller），
// 引号转义或参数结构错误会直接导致 Ubuntu/麒麟上设置失败，这里固化关键行为。
namespace {

bool check(bool condition, const char *message)
{
    if (!condition) qCritical() << message;
    return condition;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    // ---- shellSingleQuote：普通串、内嵌单引号与空串都必须安全 ----
    const QString plain = WISCOM::NETWORK::shellSingleQuote(QStringLiteral("/tmp/pmg_ab12/bin"));
    if (!check(plain == QStringLiteral("'/tmp/pmg_ab12/bin'"),
               "plain path must be wrapped in single quotes")) return 1;

    // 单引号需替换为 '\''，保证 shell 拼接后仍是原字符串
    const QString embedded = WISCOM::NETWORK::shellSingleQuote(QStringLiteral("it's"));
    if (!check(embedded == QStringLiteral("'it'\\''s'"),
               "embedded single quote must be escaped as '\\''")) return 1;

    if (!check(WISCOM::NETWORK::shellSingleQuote(QString()) == QStringLiteral("''"),
               "empty string must stay quoted")) return 1;

    // 含空格/$ 的路径不允许被拆词或展开
    const QString spaced = WISCOM::NETWORK::shellSingleQuote(QStringLiteral("/opt/my app $HOME"));
    if (!check(spaced == QStringLiteral("'/opt/my app $HOME'"),
               "spaces and $ must stay inside quotes")) return 1;

    // ---- buildPkexecHelperArgs：固定为 /bin/sh -c <脚本> 三段结构 ----
    // 使用本进程真实路径，避免测试对平台路径语义（盘符/绝对化）的假设；
    // 路径本身含可执行名，足以覆盖“目录带空格”的转义场景
    const QString appPath = QCoreApplication::applicationFilePath();
    const QString binDir = QCoreApplication::applicationDirPath();
    const QString jsonFile = QStringLiteral("/tmp/pm g/pmg_net104_1a.json");
    const QStringList args = WISCOM::NETWORK::buildPkexecHelperArgs(
        appPath, QStringLiteral("--apply-net-104"), jsonFile);
    if (!check(args.size() == 3, "pkexec args must be exactly /bin/sh -c <script>")) return 1;
    if (!check(args.at(0) == QStringLiteral("/bin/sh") && args.at(1) == QStringLiteral("-c"),
               "launcher must go through root-owned /bin/sh")) return 1;

    const QString script = args.at(2);
    // 脚本必须补齐随包 Qt 运行库依赖的环境变量
    if (!check(script.contains(QStringLiteral("export LD_LIBRARY_PATH=")),
               "script must export LD_LIBRARY_PATH for bundled Qt libs")) return 1;
    if (!check(script.contains(WISCOM::NETWORK::shellSingleQuote(binDir)),
               "LD_LIBRARY_PATH must point at the quoted bin dir")) return 1;
    if (!check(script.contains(QStringLiteral("export QT_QPA_PLATFORM_PLUGIN_PATH=")),
               "script must export QT_QPA_PLATFORM_PLUGIN_PATH")) return 1;
    if (!check(script.contains(
                   WISCOM::NETWORK::shellSingleQuote(binDir + QStringLiteral("/plugins"))),
               "plugin path must be quoted and derived from bin dir")) return 1;
    // exec 保证退出码就是助手进程的真实结果
    if (!check(script.startsWith(QStringLiteral("export ")) && script.contains(QLatin1Char('\n'))
               && script.trimmed().endsWith(QLatin1Char('\'')),
               "script structure must be exports followed by exec")) return 1;
    // 程序、模式参数与 JSON 路径都要安全转义地出现在 exec 行中
    if (!check(script.contains(QStringLiteral("exec ")
                               + WISCOM::NETWORK::shellSingleQuote(appPath)
                               + QLatin1Char(' ')
                               + WISCOM::NETWORK::shellSingleQuote(QStringLiteral("--apply-net-104"))
                               + QLatin1Char(' ')
                               + WISCOM::NETWORK::shellSingleQuote(jsonFile)),
               "exec line must carry quoted app/mode/json arguments")) return 1;
    if (!check(!script.contains(QStringLiteral("\nexec \n")),
               "exec line must not contain empty unquoted arguments")) return 1;

    // ---- tailOfText：短文本原样保留，长文本截尾并加省略号前缀 ----
    if (!check(WISCOM::NETWORK::tailOfText(QStringLiteral("nmcli error"), 800)
               == QStringLiteral("nmcli error"),
               "short text must pass through unchanged")) return 1;

    QString longText;
    for (int i = 0; i < 100; ++i) longText += QStringLiteral("0123456789");
    const QString tail = WISCOM::NETWORK::tailOfText(longText, 50);
    if (!check(tail.size() == 51 && tail.startsWith(QChar(0x2026))
               && tail.right(50) == longText.right(50),
               "long text must keep the tail and prefix an ellipsis")) return 1;

    if (!check(WISCOM::NETWORK::tailOfText(QStringLiteral("  pad  "), 10)
               == QStringLiteral("pad"),
               "text must be trimmed before display")) return 1;

    // ---- missingIpv4Addresses：启动前必须回读全部所选 IED 副 IP ----
    const QStringList missing = WISCOM::NETWORK::missingIpv4Addresses(
        {QStringLiteral("192.168.1.10"), QStringLiteral("192.168.1.101/24")},
        {QStringLiteral("192.168.1.101"), QStringLiteral("192.168.1.102"),
         QStringLiteral("192.168.1.102"), QStringLiteral("invalid")});
    if (!check(missing == QStringList{QStringLiteral("192.168.1.102")},
               "missing aliases must be normalized, deduplicated and invalid input ignored")) return 1;

    if (!check(WISCOM::NETWORK::missingIpv4Addresses(
                   {QStringLiteral("10.0.0.1"), QStringLiteral("10.0.0.2")},
                   {QStringLiteral("10.0.0.1"), QStringLiteral("10.0.0.2")}).isEmpty(),
               "all configured aliases must pass verification")) return 1;

    qDebug() << "privilegedlaunch test passed";
    return 0;
}
