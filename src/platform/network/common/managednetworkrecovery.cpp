#include "managednetworkrecovery.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMap>
#include <QSet>
#include <QSaveFile>
#include <QRegularExpression>
#ifdef Q_OS_LINUX
#include <sys/stat.h>
#include <cerrno>
#include <unistd.h>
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
    if (kind == "sysctl") return QStringLiteral("网络参数：%1").arg(key);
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
ManagedNetworkRecoverySnapshot merge(const ManagedNetworkRecoverySnapshot &left,
                                     const ManagedNetworkRecoverySnapshot &right)
{
    ManagedNetworkRecoverySnapshot result;
    result.known = left.known && right.known;
    result.error = QStringList{left.error, right.error}.filter(QRegularExpression(".+")).join('\n');
    result.resources = left.resources;
    result.resources.append(right.resources);
    return result;
}
ManagedNetworkRecoverySnapshot rebuildState(const QJsonObject &object)
{
    if (object.isEmpty()) return {};
    const auto entries = object.value("entries").toArray();
    const int started = object.value("started").toInt(-1);
    if (object.value("version") != 1 || object.value("phase") != "pending"
        || !object.value("entries").isArray() || entries.isEmpty() || entries.size() > 32
        || !object.value("started").isDouble() || started < 0 || started > entries.size()
        || object.value("started").toDouble() != double(started))
        return unknown(QStringLiteral("整卡网络恢复记录损坏。"));
    ManagedNetworkRecoverySnapshot result;
    for (const auto &value : entries) {
        const auto entry = value.toObject();
        const auto name = entry.value("interface").toString();
        static const QRegularExpression validName(
            QStringLiteral("^[a-zA-Z0-9_-]{1,15}$")
        );
        if (!value.isObject() || !validName.match(name).hasMatch())
            return unknown(QStringLiteral("整卡网络恢复记录包含无效网卡。"));
        result.resources.append(QStringLiteral("未完成整卡重建 · 网卡 %1").arg(name));
    }
    return result;
}
ManagedNetworkRecoverySnapshot readRebuild(bool privileged)
{
#ifndef Q_OS_LINUX
    Q_UNUSED(privileged);
    return {};
#else
    const QString path = privileged ? QStringLiteral("/var/lib/pointmatchguide-network/rebuild.json")
                                    : QStringLiteral("/var/lib/pointmatchguide-network-summary.json");
    struct stat metadata{};
    if (::lstat(QFile::encodeName(path).constData(), &metadata) != 0) {
        if (errno == ENOENT && (privileged || !QFile::exists(QStringLiteral("/var/lib/pointmatchguide-network")))) return {};
        return unknown(QStringLiteral("整卡网络恢复记录暂不可读取。"));
    }
    if (!S_ISREG(metadata.st_mode) || metadata.st_uid != 0
        || (metadata.st_mode & (privileged ? 0077 : 0022)) != 0)
        return unknown(QStringLiteral("整卡网络恢复记录权限异常。"));
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > maxBytes)
        return unknown(QStringLiteral("整卡网络恢复记录无法读取。"));
    if (!privileged) return decode(file.readAll(), true);
    const auto doc = QJsonDocument::fromJson(file.readAll());
    return doc.isObject() ? rebuildState(doc.object()) : unknown(QStringLiteral("整卡网络恢复记录损坏。"));
#endif
}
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

ManagedNetworkRecoverySnapshot ManagedNetworkRecovery::fromRebuildState(const QJsonObject &state)
{
    return rebuildState(state);
}

QString ManagedNetworkRecovery::validate104CardState(const QJsonObject &state, const QString &card)
{
    if (state.isEmpty()) return {};
    if (card.trimmed().isEmpty() || state.value("phase") != "committed" || !fromState(state).known)
        return QStringLiteral("旧网络记录未完成或损坏，无法确认 104 网卡归属。");
    for (const auto &value : state.value("resources").toArray()) {
        const auto entry = value.toObject();
        const auto kind = entry.value("kind").toString(), key = entry.value("key").toString();
        QString ownedCard;
        if (kind == "address" || kind == "route") {
            if (!entry.value("applied").isObject()) return QStringLiteral("旧网络记录缺少网卡归属。");
            ownedCard = entry.value("applied").toObject().value("dev").toString();
            if (ownedCard.isEmpty()) return QStringLiteral("旧网络记录缺少网卡归属。");
        } else if (kind == "link") ownedCard = key;
        else if (kind == "sysctl") {
            static const QRegularExpression pattern(QStringLiteral("^net\\.ipv4\\.conf\\.([a-zA-Z0-9_-]{1,15})\\.(arp_ignore|arp_announce|arp_filter)$"));
            const auto match = pattern.match(key);
            if (!match.hasMatch()) return QStringLiteral("旧网络参数记录损坏。");
            ownedCard = match.captured(1);
        } else return QStringLiteral("旧网络记录包含未知资源。");
        if (ownedCard == card) return QStringLiteral("104 网卡 %1 仍被旧 61850 网络记录使用，请先清理或选择其他网卡。").arg(card);
    }
    return {};
}

QString ManagedNetworkRecovery::validate104Card(const QString &card)
{
#ifndef Q_OS_LINUX
    Q_UNUSED(card);
    return QStringLiteral("当前平台不支持网络配置。");
#else
    if (readRebuild(true).needsRecovery()) return QStringLiteral("存在待恢复的整卡网络记录，未应用 104 网络。");
    const QString path = QStringLiteral("/run/pointmatchguide-network/state.json");
    struct stat metadata{};
    if (::lstat(QFile::encodeName(path).constData(), &metadata) != 0)
        return errno == ENOENT ? QString() : QStringLiteral("旧网络记录无法读取。");
    if (!S_ISREG(metadata.st_mode) || metadata.st_uid != 0 || (metadata.st_mode & 0077) != 0)
        return QStringLiteral("旧网络记录权限异常。");
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > maxBytes) return QStringLiteral("旧网络记录无法读取。");
    const auto document = QJsonDocument::fromJson(file.readAll());
    if (!document.isObject()) return QStringLiteral("旧网络记录损坏。");
    return validate104CardState(document.object(), card);

#endif
}

ManagedNetworkRecoverySnapshot ManagedNetworkRecovery::read()
{
#ifndef Q_OS_LINUX
    return {};
#else
    const auto managed = []() -> ManagedNetworkRecoverySnapshot {
    QFile file(QStringLiteral("/run/pointmatchguide-network-summary.json"));
    bool summary = file.exists();
    if (!summary) {
        // Older installations keep the journal private; retain an explicit recovery entry when its state is unknown.
        if (!QFile::exists(QStringLiteral("/run/pointmatchguide-network"))) return {};
        file.setFileName(QStringLiteral("/run/pointmatchguide-network/state.json"));
        struct stat privateMetadata{};
        if (::lstat(QFile::encodeName(file.fileName()).constData(), &privateMetadata) != 0 && errno == ENOENT) {
            if (QFile::exists(QStringLiteral("/run/pointmatchguide-network/apply.lock")))
                return unknown(QStringLiteral("网络操作正在执行，请稍后刷新。"));
            return {};
        }
    }
    struct stat metadata{};
    const auto path = QFile::encodeName(file.fileName());
    if (::lstat(path.constData(), &metadata) != 0) return unknown(QStringLiteral("恢复记录暂不可读取；确认后由权限助手检查。"));
    if (!S_ISREG(metadata.st_mode) || metadata.st_uid != 0 || (metadata.st_mode & 0022) != 0)
        return unknown(QStringLiteral("网络恢复记录权限异常。"));
    if (!file.open(QIODevice::ReadOnly) || file.size() > maxBytes) return unknown(QStringLiteral("网络恢复记录无法读取。"));
    return decode(file.readAll(), summary);
    }();
    return merge(managed, readRebuild(false));
    return {};

#endif
}

ManagedNetworkRecoverySnapshot ManagedNetworkRecovery::readManagedAuthoritative()
{
#ifndef Q_OS_LINUX
    return {};
#else
    const QString path = QStringLiteral("/run/pointmatchguide-network/state.json");
    struct stat metadata{};
    if (::lstat(QFile::encodeName(path).constData(), &metadata) != 0)
        return errno == ENOENT ? ManagedNetworkRecoverySnapshot{} : unknown(QStringLiteral("网络恢复记录无法读取。"));
    if (!S_ISREG(metadata.st_mode) || metadata.st_uid != 0 || (metadata.st_mode & 0077) != 0)
        return unknown(QStringLiteral("网络恢复记录权限异常。"));
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > maxBytes)
        return unknown(QStringLiteral("网络恢复记录无法读取。"));
    return decode(file.readAll(), false);
    return {};

#endif
}

ManagedNetworkRecoverySnapshot ManagedNetworkRecovery::readAuthoritative()
{
    return merge(readManagedAuthoritative(), readRebuildAuthoritative());
}

ManagedNetworkRecoverySnapshot ManagedNetworkRecovery::readRebuildAuthoritative()
{
    return readRebuild(true);
    return {};
}

QString ManagedNetworkRecovery::publishRebuild(const QJsonObject &state)
{
#ifndef Q_OS_LINUX
    Q_UNUSED(state);
    return QStringLiteral("当前平台不支持网络配置。");
#else
    if (::geteuid() != 0) return QStringLiteral("网络摘要发布需要管理员权限。");
    const auto snapshot = rebuildState(state);
    if (!snapshot.known) return snapshot.error;
    const auto data = QJsonDocument(QJsonObject{{"version", 1},
        {"resources", QJsonArray::fromStringList(snapshot.resources)}}).toJson(QJsonDocument::Compact);
    QSaveFile file(QStringLiteral("/var/lib/pointmatchguide-network-summary.json"));
    if (!file.open(QIODevice::WriteOnly)) return file.errorString();
    if (!file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner
                             | QFileDevice::ReadGroup | QFileDevice::ReadOther)) return file.errorString();
    if (file.write(data) != data.size() || !file.commit()) return file.errorString();
    return {};
    Q_UNUSED(state);
    return QStringLiteral("当前平台不支持整卡网络恢复摘要。");

#endif
}

QString ManagedNetworkRecovery::publish(const QJsonObject &state)
{
#ifndef Q_OS_LINUX
    Q_UNUSED(state);
    return QStringLiteral("当前平台不支持网络配置。");
#else
    const auto snapshot = fromState(state);
    if (!snapshot.known) return snapshot.error;
    const QByteArray data = QJsonDocument(QJsonObject{{"version", 1}, {"resources", QJsonArray::fromStringList(snapshot.resources)}}).toJson(QJsonDocument::Compact);
    if (::geteuid() != 0) return QStringLiteral("网络摘要发布需要管理员权限。");
    QSaveFile file(QStringLiteral("/run/pointmatchguide-network-summary.json"));
    if (!file.open(QIODevice::WriteOnly)) return file.errorString();
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
    if (file.write(data) != data.size() || !file.commit()) return file.errorString();
    return {};

#endif
}
