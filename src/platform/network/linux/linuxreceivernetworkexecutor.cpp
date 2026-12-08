#include "linuxreceivernetworkexecutor.h"
#include "platform/network/common/managednetworkrecovery.h"
#include "platform/network/common/managednetworktransaction.h"
#include "platform/network/linux/linuxnetworkresourcecodec.h"
#include "platform/network/linux/linuxinterfacerebuild.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QLockFile>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#ifdef Q_OS_LINUX
#include <sys/stat.h>
#include <unistd.h>
#include <cerrno>
#endif

namespace {
// 只在独立提权进程内同步执行。绝不使用 shell 拼接网络命令。
QString run(const QString &program, const QStringList &args, QByteArray *output = nullptr)
{
    const QString path = QStandardPaths::findExecutable(program, {"/usr/sbin", "/sbin", "/usr/bin", "/bin"});
    if (path.isEmpty())
        return QStringLiteral("缺少系统命令：") + program;
    QProcess process;
    process.start(path, args);
    if (!process.waitForStarted(10000))
        return process.errorString();
    process.closeWriteChannel();
    if (!process.waitForFinished(10000)) {
        process.kill();
        process.waitForFinished(1000);
        return QStringLiteral("网络命令超时：") + program + ' ' + args.join(' ');
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
        return QString::fromUtf8(process.readAllStandardError()).trimmed()
            + QStringLiteral(" [%1 %2]").arg(program, args.join(' '));
    if (output)
        *output = process.readAllStandardOutput();
    return {};
}

QString query(const QStringList &args, QJsonArray *rows)
{
    QByteArray output;
    const QString error = run("ip", args, &output);
    if (!error.isEmpty())
        return error;
    const auto document = QJsonDocument::fromJson(output);
    if (!document.isArray())
        return QStringLiteral("ip 命令未返回有效 JSON，请检查 iproute2 版本。");
    *rows = document.array();
    return {};
}

bool validCard(const QString &card)
{
    static const QRegularExpression pattern("^[a-zA-Z0-9_-]{1,15}$");
    return pattern.match(card).hasMatch() && card != "lo" && card != "all" && card != "default";
}

bool validKey(const QString &kind, const QString &key)
{
    if (kind == "link")
        return validCard(key);
    if (kind == "sysctl") {
        static const QRegularExpression pattern("^net\\.ipv4\\.conf\\.([a-zA-Z0-9_-]{1,15})\\.(arp_ignore|arp_announce|arp_filter)$");
        const auto match = pattern.match(key);
        return match.hasMatch() && (match.captured(1) == "all" || validCard(match.captured(1)));
    }
    return (kind == "address" || kind == "route") && !key.isEmpty()
        && Iec61850NetworkValidation::validateClientAddress(key, "IP", true).isEmpty();
}

QString readResource(const QString &kind, const QString &key, QJsonValue *value)
{
    if (!validKey(kind, key))
        return QStringLiteral("网络资源键不合法：") + kind + ':' + key;
    if (kind == "sysctl") {
        QByteArray output;
        const QString error = run("sysctl", {"-n", key}, &output);
        bool ok = false;
        const int setting = output.trimmed().toInt(&ok);
        if (!error.isEmpty() || !ok || setting < 0 || setting > 8)
            return error.isEmpty() ? QStringLiteral("ARP 参数回读异常：") + key : error;
        *value = setting;
        return {};
    }
    QJsonArray rows;
    if (kind == "link") {
        const QString error = query({"-j", "link", "show", "dev", key}, &rows);
        if (!error.isEmpty() || rows.size() != 1)
            return error.isEmpty() ? QStringLiteral("未找到网卡：") + key : error;
        *value = rows.first().toObject().value("flags").toArray().contains("UP");
        return {};
    }
    if (kind == "route") {
        const QString error = query({"-N", "-j", "-4", "route", "show", "table", "main", "exact", key + "/32"}, &rows);
        if (!error.isEmpty())
            return error;
        *value = LinuxNetworkResourceCodec::routeSnapshot(rows, key);
        return {};
    }
    const QString error = query({"-j", "-4", "address", "show"}, &rows);
    if (!error.isEmpty())
        return error;
    *value = QJsonValue(QJsonValue::Null);
    for (const auto &row : rows) {
        const auto link = row.toObject();
        for (const auto &address : link.value("addr_info").toArray()) {
            const auto info = address.toObject();
            if (info.value("local") != key)
                continue;
            if (!value->isNull()) {
                *value = QJsonObject{{"duplicateAddress", key}};
                return {};
            }
            const QString card = link.value("ifname").toString();
            QJsonObject normalized{{"dev", card}, {"local", key}, {"prefixlen", info.value("prefixlen")},
                {"noprefixroute", info.value("noprefixroute").toBool()}, {"label", info.value("label").toString(card)}};
            // 动态租约不能被当成本工具可管理的永久辅助地址。
            if (info.value("dynamic").toBool() || info.value("valid_life_time").toDouble(4294967295.0) != 4294967295.0)
                normalized.insert("dynamic", true);
            *value = normalized;
        }
    }
    return {};
}

QString writeResource(const QString &kind, const QString &key, const QJsonValue &target)
{
    if (!validKey(kind, key))
        return QStringLiteral("非法网络资源。");
    if (kind == "sysctl") {
        const int number = target.toInt(-1);
        const int maximum = key.endsWith("arp_ignore") ? 8 : (key.endsWith("arp_announce") ? 2 : 1);
        if (!target.isDouble() || number < 0 || number > maximum)
            return QStringLiteral("非法 ARP 参数值。");
        return run("sysctl", {"-w", key + '=' + QString::number(number)});
    }
    if (kind == "link") {
        if (!target.isBool())
            return QStringLiteral("非法网卡状态。");
        return run("ip", {"link", "set", "dev", key, target.toBool() ? "up" : "down"});
    }
    QJsonValue current;
    QString error = readResource(kind, key, &current);
    if (!error.isEmpty())
        return error;
    const auto old = current.toObject();
    const auto desired = target.toObject();
    if ((!current.isNull() && !validCard(old.value("dev").toString()))
        || (!target.isNull() && !validCard(desired.value("dev").toString())))
        return QStringLiteral("网络资源网卡不合法，禁止覆盖。");
    if (kind == "route") {
        if ((!current.isNull() && old.value("protocol").toInt() != LinuxNetworkResourceCodec::routeProtocol)
            || (!target.isNull() && desired.value("protocol").toInt() != LinuxNetworkResourceCodec::routeProtocol))
            return QStringLiteral("拒绝删除或恢复非本工具协议标记的路由。");
        if (!current.isNull()) {
            error = run("ip", {"-4", "route", "del", key + "/32", "dev", old.value("dev").toString(),
                "proto", QString::number(LinuxNetworkResourceCodec::routeProtocol), "table", "main"});
            if (!error.isEmpty())
                return error;
        }
        return target.isNull() ? QString() : run("ip", {"-4", "route", "add", key + "/32", "dev", desired.value("dev").toString(),
            "scope", "link", "proto", QString::number(LinuxNetworkResourceCodec::routeProtocol), "table", "main"});
    }
    if ((!current.isNull() && (old.value("prefixlen").toInt(-1) < 0 || old.value("dynamic").toBool()))
        || (!target.isNull() && (desired.value("prefixlen").toInt(-1) < 0 || desired.value("prefixlen").toInt() > 32)))
        return QStringLiteral("非法或动态地址，禁止覆盖。");
    if (!current.isNull()) {
        error = run("ip", {"-4", "address", "del", key + '/' + QString::number(old.value("prefixlen").toInt()), "dev", old.value("dev").toString()});
        if (!error.isEmpty())
            return error;
    }
    return target.isNull() ? QString() : run("ip", {"-4", "address", "add", key + '/' + QString::number(desired.value("prefixlen").toInt()),
        "dev", desired.value("dev").toString(), "noprefixroute"});
}

QString validateAddressMoves(const QJsonArray &changes, const QJsonArray &owned)
{
    // 只在跨卡迁移时查询内核。按实际写入顺序计算旧卡何时失去最后一个 IPv4。
    QHash<QString, QString> sourceCard;
    for (const auto &value : changes) {
        const auto change = value.toObject();
        const auto from = change.value("before").toObject().value("dev").toString();
        const auto to = change.value("after").toObject().value("dev").toString();
        if (change.value("kind") == "address" && !from.isEmpty() && !to.isEmpty() && from != to)
            sourceCard.insert(change.value("key").toString(), from);
    }
    if (sourceCard.isEmpty()) return {};
    QJsonArray interfaces;
    auto error = query({"-j", "-4", "address", "show"}, &interfaces);
    if (!error.isEmpty()) return error;
    QHash<QString, qsizetype> count;
    for (const auto &value : interfaces) {
        const auto row = value.toObject();
        count.insert(row.value("ifname").toString(), row.value("addr_info").toArray().size());
    }
    QSet<QString> drained;
    for (const auto &value : changes) {
        const auto change = value.toObject();
        if (change.value("kind") != "address") continue;
        const auto from = change.value("before").toObject().value("dev").toString();
        const auto to = change.value("after").toObject().value("dev").toString();
        if (from == to) continue;
        if (!from.isEmpty() && --count[from] == 0) drained.insert(from);
        if (!to.isEmpty()) ++count[to];
    }
    QHash<QString, QJsonValue> ownedRoutes;
    for (const auto &value : owned) {
        const auto entry = value.toObject();
        if (entry.value("kind") == "route") ownedRoutes.insert(entry.value("key").toString(), entry.value("applied"));
    }
    // 使用各表的完整结果，按 dev 筛选的 ip 命令会隐藏多路径的下一跳。
    QJsonArray routes;
    error = query({"-N", "-j", "-4", "route", "show", "table", "all"}, &routes);
    if (!error.isEmpty()) return error;
    for (const auto &value : routes) {
        const auto route = value.toObject();
        // 即使旧卡仍有其他地址，删除路由显式选用的源地址也会使该路由消失。
        QString card = sourceCard.value(route.value("prefsrc").toString());
        const auto routeCard = route.value("dev").toString();
        if (card.isEmpty() && drained.contains(routeCard)) card = routeCard;
        if (card.isEmpty()) {
            for (const auto &entry : route.value("nexthops").toArray()) {
                const auto hopCard = entry.toObject().value("dev").toString();
                if (drained.contains(hopCard)) { card = hopCard; break; }
            }
        }
        if (card.isEmpty()) continue;
        const auto dst = route.value("dst").toString();
        const auto ip = dst.endsWith("/32") ? dst.chopped(3) : dst;
        const auto table = route.value("table").toVariant().toString();
        const auto protocol = route.value("protocol").toVariant().toString();
        const auto type = route.value("type").toVariant().toString();
        if (table == "255" && protocol == "2" && type == "2" && route.value("dev") == card
            && route.value("prefsrc") == ip && sourceCard.value(ip) == card)
            continue; // 由内核为正在搬迁的本地 IPv4 生成的 host 路由。
        if ((table.isEmpty() || table == "254") && ownedRoutes.contains(ip)
            && LinuxNetworkResourceCodec::routeSnapshot({route}, ip) == ownedRoutes.value(ip))
            continue;
        return QStringLiteral("从网卡 %1 迁移 IPv4 将影响非受管路由 %2。").arg(card, dst);
    }
    return {};
}

QVector<ManagedNetworkResource> resources(const ReceiverNetworkPlan &plan)
{
    QVector<ManagedNetworkResource> result;
    QSet<QString> cards;
    for (const auto &networkLeg : plan.legs) {
        // serviceOnly 方案没有 peer，承载网卡本身仍是事务管理的链路资源。
        if (plan.serviceOnly && !cards.contains(networkLeg.carrier)) {
            cards.insert(networkLeg.carrier);
            result.append({"link", networkLeg.carrier, true});
        }
        for (const auto &peer : networkLeg.peers) {
            if (!cards.contains(peer.interfaceName)) {
                cards.insert(peer.interfaceName);
                result.append({"link", peer.interfaceName, true});
            }
        }
    }
    // 每个新增 IP 使用独立 /32，避免删除一个 primary 地址时内核连带删除同前缀 secondary。
    // 掩码用于方案同网段校验；不替换用户已有主 IP/前缀，也不生成隐式宽前缀路由。
    for (const auto &networkLeg : plan.legs) {
        for (const auto &ip : networkLeg.addresses)
            result.append({"address", ip, QJsonObject{{"dev", networkLeg.carrier},
                {"local", ip}, {"prefixlen", 32}, {"noprefixroute", true},
                {"label", networkLeg.carrier}}});
    }
    // 两种接线都显式限定已配置接收方的回程网卡，避免被同网段既有宽前缀路由抢占。
    for (const auto &networkLeg : plan.legs) {
        for (const auto &peer : networkLeg.peers)
            result.append({"route", peer.ip,
                QJsonObject{{"dst", peer.ip + "/32"}, {"dev", peer.interfaceName},
                    {"scope", "link"},
                    {"protocol", LinuxNetworkResourceCodec::routeProtocol}}});
    }
    if (plan.directLink) {
        result.append({"sysctl", "net.ipv4.conf.all.arp_ignore", 0});
        for (const auto &card : cards) {
            const QString key = "net.ipv4.conf." + card;
            result.append({"sysctl", key + ".arp_ignore", 0});
            result.append({"sysctl", key + ".arp_announce", 2});
            result.append({"sysctl", key + ".arp_filter", 1});
        }
    }
    return result;
}

QString verify(const ReceiverNetworkPlan &plan)
{
    if (!plan.directLink) {
        QJsonValue all;
        QString error = readResource("sysctl", "net.ipv4.conf.all.arp_ignore", &all);
        if (!error.isEmpty())
            return error;
        for (const auto &networkLeg : plan.legs) {
            QJsonValue card;
            error = readResource("sysctl",
                "net.ipv4.conf." + networkLeg.carrier + ".arp_ignore", &card);
            if (!error.isEmpty())
                return error;
            if (qMax(all.toInt(), card.toInt()) > 1)
                return QStringLiteral("%1 网交换机网卡现有 ARP 应答限制不支持本方案，请检查系统配置。")
                    .arg(networkLeg.name);
        }
    }
    // 不以 ping 代替回程验证；逐服务源 IP 检查实际策略路由，避免 policy rule 绕过 main。
    for (const auto &networkLeg : plan.legs) {
        for (const auto &peer : networkLeg.peers) {
            for (const auto &source : networkLeg.addresses) {
                QJsonArray rows;
                const QString error = query(
                    {"-j", "-4", "route", "get", peer.ip, "from", source}, &rows);
                if (!error.isEmpty())
                    return error;
                if (rows.size() != 1
                    || rows.first().toObject().value("dev") != peer.interfaceName
                    || rows.first().toObject().contains("gateway"))
                    return QStringLiteral("%1 网实际回程与方案不符：%2 → %3，请检查策略路由。")
                        .arg(networkLeg.name, source, peer.ip);
            }
        }
    }
    return {};
}
}

static QString applyNetwork(const ReceiverNetworkPlan &plan, bool restoreOnly, ManagedNetworkFeedback *feedback,
                            const std::function<QString()> &beforeCommit,
                            const QVector<NetworkInterfaceRebuild::Target> *staticTargets)
{
#ifndef Q_OS_LINUX
    Q_UNUSED(plan);
    Q_UNUSED(restoreOnly);
    Q_UNUSED(feedback);
    Q_UNUSED(beforeCommit);
    Q_UNUSED(staticTargets);
    return QStringLiteral("接收方网络应用仅支持 Linux。");
#else
    if (geteuid() != 0)
        return QStringLiteral("需要管理员权限。");
    if (!restoreOnly && !staticTargets) {
        const QString error = ReceiverNetworkPlanPolicy::validate(plan);
        if (!error.isEmpty())
            return error;
    }
    // /run 随系统启动清空：网络改动和恢复记录都只属于当前内核运行期。
    const QByteArray directory("/run/pointmatchguide-network");
    if (::mkdir(directory.constData(), 0700) != 0 && errno != EEXIST)
        return QStringLiteral("无法创建网络归属记录目录。");
    struct stat metadata{};
    if (::lstat(directory.constData(), &metadata) != 0 || !S_ISDIR(metadata.st_mode)
        || metadata.st_uid != 0 || (metadata.st_mode & 0077) != 0)
        return QStringLiteral("网络归属目录权限不安全，拒绝执行。");
    QLockFile lock(QString::fromUtf8(directory) + "/apply.lock");
    lock.setStaleLockTime(0);
    if (!lock.tryLock(0))
        return QStringLiteral("其他网络应用正在执行，未修改网络。");
    const QString statePath = QString::fromUtf8(directory) + "/state.json";
    const auto readManaged = [statePath](QJsonObject *state) -> QString {
        *state = {};
        QFile file(statePath);
        if (!file.exists()) return {};
        if (QFileInfo(file).isSymLink() || !file.open(QIODevice::ReadOnly) || file.size() > 16 * 1024 * 1024)
            return QStringLiteral("无法安全读取网络恢复记录。");
        const auto document = QJsonDocument::fromJson(file.readAll());
        if (!document.isObject()) return QStringLiteral("网络恢复记录损坏，禁止覆盖。");
        *state = document.object();
        return {};
    };
    const auto writeManaged = [statePath](const QJsonObject &object) -> QString {
        QSaveFile output(statePath);
        if (!output.open(QIODevice::WriteOnly)) return output.errorString();
        if (!output.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)) return output.errorString();
        const auto data = QJsonDocument(object).toJson(QJsonDocument::Compact);
        if (output.write(data) != data.size() || !output.commit()) return output.errorString();
        return ManagedNetworkRecovery::publish(object);
    };
    const QByteArray recoveryDir("/var/lib/pointmatchguide-network");
    if (::mkdir(recoveryDir.constData(), 0700) != 0 && errno != EEXIST)
        return QStringLiteral("无法创建整卡网络恢复目录。");
    struct stat recoveryMetadata{};
    if (::lstat(recoveryDir.constData(), &recoveryMetadata) != 0 || !S_ISDIR(recoveryMetadata.st_mode)
        || recoveryMetadata.st_uid != 0 || (recoveryMetadata.st_mode & 0077) != 0)
        return QStringLiteral("整卡网络恢复目录权限不安全。");
    const QString rebuildPath = QString::fromUtf8(recoveryDir) + "/rebuild.json";
    QJsonObject journal;
    QFile rebuildFile(rebuildPath);
    struct stat rebuildMetadata{};
    if (::lstat(QFile::encodeName(rebuildPath).constData(), &rebuildMetadata) == 0) {
        if (!S_ISREG(rebuildMetadata.st_mode) || rebuildMetadata.st_uid != 0 || (rebuildMetadata.st_mode & 0077) != 0
            || !rebuildFile.open(QIODevice::ReadOnly) || rebuildFile.size() > 16 * 1024 * 1024)
            return QStringLiteral("整卡网络恢复记录权限异常或无法读取。");
        const auto document = QJsonDocument::fromJson(rebuildFile.readAll());
        if (!document.isObject()) return QStringLiteral("整卡网络恢复记录损坏，禁止修改网络。");
        journal = document.object();
        rebuildFile.close();
    } else if (errno != ENOENT) {
        return QStringLiteral("无法检查整卡网络恢复记录。");
    }
    const auto writeRebuild = [rebuildPath](const QJsonObject &stored) -> QString {
        const auto data = QJsonDocument(stored).toJson(QJsonDocument::Compact);
        if (data.size() > 16 * 1024 * 1024) return QStringLiteral("整卡恢复记录过大，无法安全保存。");
        QSaveFile file(rebuildPath);
        if (!file.open(QIODevice::WriteOnly)) return file.errorString();
        if (!file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)) return file.errorString();
        if (file.write(data) != data.size() || !file.commit()) return file.errorString();
        return ManagedNetworkRecovery::publishRebuild(stored);
    };
    bool forgotten = false;
    auto journalError = NetworkInterfaceRebuild::forgetReplacementJournal(journal, writeRebuild, &forgotten);
    if (!journalError.isEmpty()) return journalError;
    if (forgotten) journal = {};

    if (staticTargets || (!restoreOnly && plan.directIedOnly)) {
        if (!journal.isEmpty())
            return QStringLiteral("另有未完成的交换机网络事务，未修改本次所选网卡。");
        QVector<NetworkInterfaceRebuild::Target> targets;
        auto error = staticTargets ? QString() : NetworkInterfaceRebuild::targetsForPlan(plan, &targets);
        if (staticTargets) targets = *staticTargets;
        if (!error.isEmpty()) return error;
        const auto runner = LinuxInterfaceRebuild::systemRunner();
        error = LinuxInterfaceRebuild::validateAddressOwnership(targets, runner);
        if (error.isEmpty()) error = LinuxInterfaceRebuild::assignDirectRoutingTable(&targets, runner);
        if (!error.isEmpty()) return error;
        QJsonObject state, remaining;
        error = readManaged(&state);
        if (!error.isEmpty()) return error;
        QStringList cards;
        for (const auto &target : targets) cards.append(target.interfaceName);
        error = LinuxInterfaceRebuild::partitionLegacyState(state, cards, &remaining, /*keepGlobalParameters=*/true);
        if (!error.isEmpty()) return error;
        error = LinuxInterfaceRebuild::replaceIpv4(targets, runner, [&] {
            if (state.isEmpty() || state == remaining) return QString();
            return writeManaged(remaining);
        });
        if (error.isEmpty() && beforeCommit) error = beforeCommit();
        return error;
    }

    QJsonObject previousManaged, remainingManaged;
    if (!journal.isEmpty()) {
        if (!journal.value("previousManaged").isObject() || !journal.value("remainingManaged").isObject())
            return QStringLiteral("整卡网络恢复记录缺少旧网络归属信息。");
        previousManaged = journal.value("previousManaged").toObject();
        remainingManaged = journal.value("remainingManaged").toObject();
        if (previousManaged.value("version") != 1 || previousManaged.value("phase") != "committed"
            || remainingManaged.value("version") != 1 || remainingManaged.value("phase") != "committed"
            || !ManagedNetworkRecovery::fromState(previousManaged).known
            || !ManagedNetworkRecovery::fromState(remainingManaged).known)
            return QStringLiteral("整卡网络恢复记录中的旧网络归属信息损坏。");
    }
    bool commitReady = false;
    auto rebuildBackend = LinuxInterfaceRebuild::backend(LinuxInterfaceRebuild::systemRunner());
    rebuildBackend.beginRollback = [&commitReady]() { commitReady = false; };
    rebuildBackend.persist = [writeRebuild, writeManaged, &previousManaged, &remainingManaged, &commitReady](const QJsonObject &object) {
        QJsonObject stored = object;
        if (object.isEmpty()) {
            if (!previousManaged.isEmpty()) {
                const auto error = writeManaged(commitReady ? remainingManaged : previousManaged);
                if (!error.isEmpty()) return error;
            }
        } else {
            // 若提交写入失败后重新保存 pending，后续恢复必须保留原旧记录。
            if (commitReady) commitReady = false;
            stored.insert("previousManaged", previousManaged);
            stored.insert("remainingManaged", remainingManaged);
        }
        return writeRebuild(stored);
    };
    if (!journal.isEmpty()) {
        const auto error = NetworkInterfaceRebuild::recover(journal, rebuildBackend);
        if (!error.isEmpty()) return error;
        journal = {};
        commitReady = false;
    }
    const auto summaryError = ManagedNetworkRecovery::publishRebuild({});
    if (!summaryError.isEmpty()) return summaryError;
    QJsonObject state;
    auto stateError = readManaged(&state);
    if (!stateError.isEmpty()) return stateError;
    const auto applyRebuild = [&]() -> QString {
        stateError = readManaged(&state);
        if (!stateError.isEmpty()) return stateError;
        QVector<NetworkInterfaceRebuild::Target> targets;
        auto error = NetworkInterfaceRebuild::targetsForPlan(plan, &targets);
        if (!error.isEmpty()) return error;
        error = LinuxInterfaceRebuild::validateAddressOwnership(targets, LinuxInterfaceRebuild::systemRunner());
        if (!error.isEmpty()) return error;
        QStringList cards;
        for (const auto &target : targets) cards.append(target.interfaceName);
        previousManaged = state.isEmpty() ? QJsonObject{{"version", 1}, {"phase", "committed"}, {"resources", QJsonArray{}}} : state;
        error = LinuxInterfaceRebuild::partitionLegacyState(previousManaged, cards, &remainingManaged);
        if (!error.isEmpty()) return error;
        rebuildBackend.finalize = [&beforeCommit, &commitReady]() {
            const auto error = beforeCommit ? beforeCommit() : QString();
            if (error.isEmpty()) commitReady = true;
            return error;
        };
        return NetworkInterfaceRebuild::apply(targets, journal, rebuildBackend);
    };
    if (!restoreOnly && plan.rebuildInterfaces) return applyRebuild();
    ManagedNetworkTransaction::Backend backend;
    backend.read = readResource;
    backend.write = writeResource;
    backend.approvedMoves = plan.approvedMoves;
    backend.validateAddressMoves = validateAddressMoves;
    backend.persist = writeManaged;
    if (!restoreOnly)
        backend.verify = [plan]() { return verify(plan); };
    // 同卡地址复用由事务在 pending 恢复后统一判断，避免提前取到过期快照。
    const auto desired = restoreOnly ? QVector<ManagedNetworkResource>() : resources(plan);
    return ManagedNetworkTransaction::apply(desired, state, backend, feedback);
#endif
}

QString LinuxReceiverNetworkExecutor::apply(const ReceiverNetworkPlan &plan, bool restoreOnly,
                                             ManagedNetworkFeedback *feedback,
                                             const std::function<QString()> &beforeCommit)
{
    return applyNetwork(plan, restoreOnly, feedback, beforeCommit, nullptr);
}

QString LinuxReceiverNetworkExecutor::applyStatic104(const QVector<NetworkStaticConfiguration::Settings> &settings)
{
    QVector<NetworkInterfaceRebuild::Target> targets;
    const auto error = NetworkInterfaceRebuild::targetsForStatic104(settings, &targets);
    return error.isEmpty() ? applyNetwork({}, false, nullptr, {}, &targets) : error;
}
