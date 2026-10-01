#include "managednetworkrecovery.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMap>
#include <QSet>
#include <QSaveFile>
#ifdef Q_OS_LINUX
#include <sys/stat.h>
#include <unistd.h>
#endif
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <sddl.h>
#include <aclapi.h>
#endif

namespace {
constexpr qint64 maxBytes = 16 * 1024 * 1024;
ManagedNetworkRecoverySnapshot unknown(const QString &error)
{ return {false, error, {}}; }
QString describe(const QJsonObject &entry)
{
    const QString kind = entry.value("kind").toString(), key = entry.value("key").toString();
    const auto applied = entry.value("applied").toObject();
    const QString card = applied.value("dev").toString();
    if (kind == "address") return QStringLiteral("辅助 IP：%1%2").arg(key, card.isEmpty() ? QString() : QStringLiteral(" · 网卡 %1").arg(card));
    if (kind == "route") return QStringLiteral("回程路由：%1%2").arg(key, card.isEmpty() ? QString() : QStringLiteral(" · 网卡 %1").arg(card));
    if (kind == "link") return QStringLiteral("网卡启用状态：%1").arg(key);
    if (kind == "sysctl" || kind == "hostmode") return QStringLiteral("网络参数：%1").arg(key);
    return QStringLiteral("网络资源：%1 · %2").arg(kind, key);
}
ManagedNetworkRecoverySnapshot decode(const QByteArray &bytes, bool summary)
{
    const auto doc = QJsonDocument::fromJson(bytes);
    if (!doc.isObject()) return unknown(QStringLiteral("网络恢复记录损坏，请由权限助手检查。"));
    const auto object = doc.object();
    if (!summary) return ManagedNetworkRecovery::fromState(object);
    if (object.value("version").toInt() != 1 || !object.value("resources").isArray())
        return unknown(QStringLiteral("网络清理摘要无效，请由权限助手检查。"));
    ManagedNetworkRecoverySnapshot result;
    for (const auto &value : object.value("resources").toArray()) {
        if (!value.isString() || value.toString().isEmpty()) return unknown(QStringLiteral("网络清理摘要无效。"));
        result.resources.append(value.toString());
    }
    return result;
}
#ifdef Q_OS_WIN
constexpr auto summaryKey = L"SOFTWARE\\PointMatchGuideReceiverNetworkSummary";
ManagedNetworkRecoverySnapshot readKey(const wchar_t *path, bool summary)
{
    HKEY key = nullptr;
    const auto opened = RegOpenKeyExW(HKEY_LOCAL_MACHINE, path, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &key);
    if (opened == ERROR_FILE_NOT_FOUND) return {};
    if (opened != ERROR_SUCCESS) return unknown(QStringLiteral("恢复记录暂不可读取；确认后由权限助手检查。"));
    DWORD type = 0, size = 0;
    auto status = RegQueryValueExW(key, L"State", nullptr, &type, nullptr, &size);
    QByteArray bytes;
    if (status == ERROR_SUCCESS && type == REG_BINARY && size <= maxBytes) {
        bytes.resize(int(size));
        status = RegQueryValueExW(key, L"State", nullptr, &type, reinterpret_cast<BYTE *>(bytes.data()), &size);
    } else if (status == ERROR_SUCCESS) status = ERROR_INVALID_DATA;
    RegCloseKey(key);
    if (status == ERROR_FILE_NOT_FOUND) return {};
    return status == ERROR_SUCCESS ? decode(bytes, summary) : unknown(QStringLiteral("网络恢复记录无法读取。"));
}
#endif
}

QString ManagedNetworkRecoverySnapshot::preview() const
{
    QString text = QStringLiteral("清理本机由本工具管理的临时网络配置，范围可能包含之前工程的记录。\n保留原有网络配置和工程参数；不会启动通信服务。\n");
    if (!known) return text + QStringLiteral("\n%1\n无法预先列出明细；权限助手会核对恢复记录，外部修改不会被强行覆盖。").arg(error);
    return text + QStringLiteral("\n待清理/恢复 %1 项：\n").arg(resources.size()) + resources.join('\n');
}

ManagedNetworkRecoverySnapshot ManagedNetworkRecovery::fromState(const QJsonObject &state)
{
    if (state.isEmpty()) return {};
    if (state.value("version").toDouble() != 1.0) return unknown(QStringLiteral("网络恢复记录版本无效。"));
    const bool pending = state.value("phase") == "pending";
    const auto base = pending ? state.value("previous").toObject() : state;
    if (base.value("version").toDouble() != 1.0 || base.value("phase") != "committed" || !base.value("resources").isArray()
        || (pending && !state.value("changes").isArray())) return unknown(QStringLiteral("网络恢复记录格式无效。"));
    QMap<QString, QJsonObject> entries;
    QSet<QString> pendingIds;
    for (const auto &value : base.value("resources").toArray()) {
        const auto entry = value.toObject();
        const QString id = entry.value("kind").toString() + ':' + entry.value("key").toString();
        if (entry.value("kind").toString().isEmpty() || entry.value("key").toString().isEmpty()
            || !entry.contains("original") || !entry.contains("applied") || entry.value("applied").isNull() || entries.contains(id))
            return unknown(QStringLiteral("网络恢复记录资源无效。"));
        entries.insert(id, entry);
    }
    if (pending) for (const auto &value : state.value("changes").toArray()) {
        const auto change = value.toObject();
        const QString id = change.value("kind").toString() + ':' + change.value("key").toString();
        if (change.value("kind").toString().isEmpty() || change.value("key").toString().isEmpty()
            || !change.contains("before") || !change.contains("after")) return unknown(QStringLiteral("未完成网络事务记录无效。"));
        if (pendingIds.contains(id)) return unknown(QStringLiteral("未完成网络事务资源重复。"));
        pendingIds.insert(id);
        auto entry = entries.value(id, change);
        if (!entry.contains("original")) entry.insert("original", change.value("before"));
        entry.insert("applied", change.value("after"));
        entries.insert(id, entry);
    }
    ManagedNetworkRecoverySnapshot result;
    for (auto it = entries.cbegin(); it != entries.cend(); ++it) {
        const auto &entry = it.value();
        if (entry.value("original") != entry.value("applied") || pendingIds.contains(it.key()))
            result.resources.append((pendingIds.contains(it.key()) ? QStringLiteral("未完成事务 · ") : QString()) + describe(entry));
    }
    return result;
}

ManagedNetworkRecoverySnapshot ManagedNetworkRecovery::read()
{
#ifdef Q_OS_LINUX
    QFile file(QStringLiteral("/run/pointmatchguide-network-summary.json"));
    bool summary = file.exists();
    if (!summary) {
        // Older installations keep the journal private; retain an explicit recovery entry when its state is unknown.
        if (!QFile::exists(QStringLiteral("/run/pointmatchguide-network"))) return {};
        file.setFileName(QStringLiteral("/run/pointmatchguide-network/state.json"));
    }
    struct stat metadata{};
    const auto path = QFile::encodeName(file.fileName());
    if (::lstat(path.constData(), &metadata) != 0) return unknown(QStringLiteral("恢复记录暂不可读取；确认后由权限助手检查。"));
    if (!S_ISREG(metadata.st_mode) || metadata.st_uid != 0 || (metadata.st_mode & 0022) != 0)
        return unknown(QStringLiteral("网络恢复记录权限异常。"));
    if (!file.open(QIODevice::ReadOnly) || file.size() > maxBytes) return unknown(QStringLiteral("网络恢复记录无法读取。"));
    return decode(file.readAll(), summary);
#elif defined(Q_OS_WIN)
    HKEY key = nullptr;
    const auto status = RegOpenKeyExW(HKEY_LOCAL_MACHINE, summaryKey, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &key);
    if (key) RegCloseKey(key);
    return status == ERROR_FILE_NOT_FOUND ? readKey(L"SOFTWARE\\PointMatchGuideReceiverNetwork", false) : readKey(summaryKey, true);
#else
    return {};
#endif
}

QString ManagedNetworkRecovery::publish(const QJsonObject &state)
{
    const auto snapshot = fromState(state);
    if (!snapshot.known) return snapshot.error;
    const QByteArray data = QJsonDocument(QJsonObject{{"version", 1}, {"resources", QJsonArray::fromStringList(snapshot.resources)}}).toJson(QJsonDocument::Compact);
#ifdef Q_OS_LINUX
    if (::geteuid() != 0) return QStringLiteral("网络摘要发布需要管理员权限。");
    QSaveFile file(QStringLiteral("/run/pointmatchguide-network-summary.json"));
    if (!file.open(QIODevice::WriteOnly)) return file.errorString();
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
    if (file.write(data) != data.size() || !file.commit()) return file.errorString();
#elif defined(Q_OS_WIN)
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"O:BAG:BAD:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;KR;;;BU)", SDDL_REVISION_1, &descriptor, nullptr))
        return QStringLiteral("无法创建网络摘要访问控制。");
    SECURITY_ATTRIBUTES security{sizeof(SECURITY_ATTRIBUTES), descriptor, FALSE};
    HKEY key = nullptr;
    const auto opened = RegCreateKeyExW(HKEY_LOCAL_MACHINE, summaryKey, 0, nullptr, REG_OPTION_VOLATILE,
        KEY_SET_VALUE | WRITE_DAC | KEY_WOW64_64KEY, &security, &key, nullptr);
    LocalFree(descriptor);
    if (opened != ERROR_SUCCESS) return QStringLiteral("无法发布网络摘要（%1）。").arg(opened);
    const auto written = RegSetValueExW(key, L"State", 0, REG_BINARY, reinterpret_cast<const BYTE *>(data.constData()), DWORD(data.size()));
    RegCloseKey(key);
    if (written != ERROR_SUCCESS) return QStringLiteral("无法写入网络摘要（%1）。").arg(written);
#endif
    return {};
}
