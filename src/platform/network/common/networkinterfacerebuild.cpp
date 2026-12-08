#include "networkinterfacerebuild.h"
#include "receivernetworkplan.h"

#include <QJsonArray>
#include <QSet>
#include <algorithm>

namespace {
QString rollback(const QJsonArray &entries, int started, const NetworkInterfaceRebuild::Backend &backend, bool staged)
{
    QStringList failures;
    if (staged) {
        if (!backend.clearForRestore) return QStringLiteral("恢复后端不支持分阶段网卡清理。");
        for (int i = started - 1; i >= 0; --i) {
            const auto item = entries.at(i).toObject();
            const NetworkInterfaceRebuild::Target target{item.value("interface").toString(), item.value("configuration").toObject()};
            const auto error = backend.clearForRestore(target, item.value("snapshot").toObject());
            if (!error.isEmpty()) failures.append(target.interfaceName + QStringLiteral("：") + error);
        }
        if (!failures.isEmpty()) return failures.join('\n');
    }
    for (int i = started - 1; i >= 0; --i) {
        const auto item = entries.at(i).toObject();
        const NetworkInterfaceRebuild::Target target{item.value("interface").toString(),
                                                      item.value("configuration").toObject()};
        const auto error = backend.restore(target, item.value("snapshot").toObject());
        if (!error.isEmpty()) failures.append(target.interfaceName + QStringLiteral("：") + error);
    }
    return failures.join('\n');
}

}

QString NetworkInterfaceRebuild::targetsForStatic104(
    const QVector<NetworkStaticConfiguration::Settings> &settings, QVector<Target> *targets)
{
    if (!targets) return QStringLiteral("网卡目标输出为空。");
    targets->clear();
    if (settings.isEmpty() || settings.size() > 4) return QStringLiteral("104 网卡数量必须为 1 至 4。");
    QSet<QString> cards, ips;
    for (const auto &item : settings) {
        const auto error = NetworkStaticConfiguration::validate(item);
        if (!error.isEmpty()) return error;
        if (cards.contains(item.netcard) || ips.contains(item.ip))
            return QStringLiteral("104 网卡或本机 IP 重复。");
        cards.insert(item.netcard); ips.insert(item.ip);
        targets->append({item.netcard, {{"kind", "static104"}, {"ip", item.ip}, {"mask", item.mask},
            {"gateway", item.gateway}, {"addresses", QJsonArray{item.ip}}, {"sources", QJsonArray{item.ip}},
            {"peers", QJsonArray{}}, {"direct", false}}});
    }
    return {};
}

QString NetworkInterfaceRebuild::targetsForPlan(const ReceiverNetworkPlan &plan, QVector<Target> *targets)
{
    if (!targets) return QStringLiteral("网卡目标输出为空。");
    targets->clear();
    if (!plan.rebuildInterfaces || plan.serviceOnly)
        return QStringLiteral("该网络方案未授权整卡重建。");
    const auto error = ReceiverNetworkPlanPolicy::validate(plan);
    if (!error.isEmpty()) return error;
    QVector<Target> result;
    const auto merge = [&result](const QString &card, const QJsonObject &configuration) {
        for (auto &target : result) {
            if (target.interfaceName != card) continue;
            if (configuration.value("ip") != target.configuration.value("ip")) {
                target.configuration.insert("secondaryLocalIp", configuration.value("ip"));
                target.configuration.insert("secondaryLocalMask", configuration.value("mask"));
            }
            for (const auto &key : {QStringLiteral("addresses"), QStringLiteral("sources"), QStringLiteral("peers")}) {
                auto values = target.configuration.value(key).toArray();
                for (const auto &value : configuration.value(key).toArray())
                    if (!values.contains(value)) values.append(value);
                target.configuration.insert(key, values);
            }
            auto peerGateways = target.configuration.value("peerGateways").toObject();
            const auto additions = configuration.value("peerGateways").toObject();
            for (auto it = additions.begin(); it != additions.end(); ++it) peerGateways.insert(it.key(), it.value());
            target.configuration.insert("peerGateways", peerGateways);
            if (target.configuration.value("gateway").toString().isEmpty()
                && !configuration.value("gateway").toString().isEmpty()) {
                for (const auto &key : {QStringLiteral("gateway"), QStringLiteral("gatewayIp"), QStringLiteral("gatewayMask")})
                    target.configuration.insert(key, configuration.value(key));
            }
            return;
        }
        result.append({card, configuration});
    };
    for (const auto &leg : plan.legs) {
        if (plan.directLink) {
            for (const auto &peer : leg.peers) {
                const bool carrier = peer.interfaceName == leg.carrier;
                if (plan.directIedOnly) {
                    QJsonObject configuration{{"ip", carrier ? leg.addresses.first() : QString()},
                        {"mask", carrier ? leg.mask : QString()},
                        {"addresses", carrier ? QJsonArray::fromStringList(leg.addresses) : QJsonArray{}},
                        {"sources", QJsonArray::fromStringList(leg.addresses)},
                        {"peers", QJsonArray{peer.ip}}, {"direct", true}, {"directIedOnly", true}};
                    if (carrier && !leg.iedNamesByAddress.isEmpty())
                        configuration.insert("iedNamesByAddress", leg.iedNamesByAddress);
                    merge(peer.interfaceName, configuration);
                    continue;
                }
                const auto ips = carrier ? leg.addresses : QStringList{peer.localIp};
                merge(peer.interfaceName, {{"ip", peer.localIp}, {"mask", peer.localMask},
                    {"addresses", QJsonArray::fromStringList(ips)},
                    {"sources", QJsonArray::fromStringList(leg.addresses)},
                    {"peers", QJsonArray{peer.ip}}, {"direct", true},
                    {"gateway", peer.localGateway}, {"gatewayIp", peer.localIp}, {"gatewayMask", peer.localMask}});
            }
        } else {
            QJsonArray peers;
            QJsonObject peerGateways;
            for (const auto &peer : leg.peers) {
                peers.append(peer.ip);
                if (leg.routeViaGateway) peerGateways.insert(peer.ip, leg.gateway);
            }
            merge(leg.carrier, {{"ip", leg.addresses.first()}, {"mask", leg.mask},
                {"addresses", QJsonArray::fromStringList(leg.addresses)},
                {"sources", QJsonArray::fromStringList(leg.addresses)}, {"peers", peers}, {"direct", false},
                {"gateway", leg.gateway}, {"gatewayIp", leg.addresses.first()}, {"gatewayMask", leg.mask},
                {"peerGateways", peerGateways}});
        }
    }
    *targets = result;
    return {};
}
namespace {
QString finishRollback(const QString &reason, const QJsonArray &entries, int started,
                       const NetworkInterfaceRebuild::Backend &backend, bool staged = false)
{
    if (backend.beginRollback) backend.beginRollback();
    const QString error = rollback(entries, started, backend, staged);
    if (!error.isEmpty())
        return reason + QStringLiteral("\n恢复失败，已保留恢复记录：\n") + error;
    const QString saved = backend.persist({});
    if (!saved.isEmpty())
        return reason + QStringLiteral("\n网络已恢复，但无法清除恢复记录：") + saved;
    return reason + QStringLiteral("\n已恢复原网络配置。");
}
bool validBackend(const NetworkInterfaceRebuild::Backend &backend)
{
    return backend.snapshot && backend.apply && backend.restore && backend.verify && backend.persist;
}
bool readPending(const QJsonObject &journal, QJsonArray *entries, int *started)
{
    if (journal.value("version") != 1 || journal.value("phase") != "pending"
        || !journal.value("entries").isArray() || !journal.value("started").isDouble()
        || (journal.contains("staged") && !journal.value("staged").isBool())
        || (journal.contains("discarding") && !journal.value("discarding").isBool()))
        return false;
    *entries = journal.value("entries").toArray();
    *started = journal.value("started").toInt(-1);
    if (entries->isEmpty() || entries->size() > 32 || *started < 0 || *started > entries->size()
        || journal.value("started").toDouble() != double(*started))
        return false;
    QSet<QString> names;
    for (const auto &value : *entries) {
        const auto entry = value.toObject();
        const auto name = entry.value("interface").toString();
        if (!value.isObject() || name.isEmpty() || name != name.trimmed() || names.contains(name)
            || entry.value("configuration").toObject().isEmpty() || entry.value("snapshot").toObject().isEmpty())
            return false;
        names.insert(name);
    }
    return true;
}
int replacementKind(const QJsonValue &entry)
{
    const auto config = entry.toObject().value("configuration").toObject();
    if (config.value("directIedOnly") == true && config.value("direct") == true && !config.contains("kind")) return 1;
    if (config.value("kind") == "static104" && config.value("direct") == false && !config.contains("directIedOnly")) return 2;
    return 0;
}
}

QString NetworkInterfaceRebuild::apply(const QVector<Target> &targets, const QJsonObject &existingJournal,
                                       const Backend &backend)
{
    if (!existingJournal.isEmpty())
        return QStringLiteral("存在未完成的网卡重建记录，请先恢复，未修改网络。");
    if (!validBackend(backend) || targets.isEmpty() || targets.size() > 32)
        return QStringLiteral("网卡重建事务参数不完整。");
    QJsonArray entries;
    QSet<QString> names;
    QSet<QString> profiles;
    for (const auto &target : targets) {
        QString name = target.interfaceName.trimmed();
        if (name.isEmpty() || name != target.interfaceName
            || names.contains(name) || target.configuration.isEmpty())
            return QStringLiteral("重建网卡名称或目标配置无效、重复。");
        names.insert(name);
        QJsonObject snapshot;
        const auto error = backend.snapshot(target, &snapshot);
        if (!error.isEmpty())
            return QStringLiteral("网卡 %1：%2").arg(target.interfaceName, error);
        if (snapshot.isEmpty())
            return QStringLiteral("无法完整读取网卡 %1 的原配置。").arg(target.interfaceName);
        const auto profile = snapshot.value("uuid").toString().toLower();
        if (backend.prepare && !profile.isEmpty() && profiles.contains(profile))
            return QStringLiteral("多个网卡使用同一活动连接，无法分别配置：") + target.interfaceName;
        if (!profile.isEmpty()) profiles.insert(profile);
        entries.append(QJsonObject{{"interface", target.interfaceName},
                                   {"configuration", target.configuration}, {"snapshot", snapshot}});
    }
    const bool staged = bool(backend.prepare);
    if (staged && !backend.clearForRestore) return QStringLiteral("分阶段网卡恢复后端不完整。");
    if (staged) {
        for (qsizetype i = 0; i < entries.size(); ++i) {
            auto entry = entries.at(i).toObject();
            auto snapshot = entry.value("snapshot").toObject();
            snapshot.insert("staged", true); entry.insert("snapshot", snapshot); entries[i] = entry;
        }
    }
    QJsonObject journal{{"version", 1}, {"phase", "pending"}, {"started", 0}, {"entries", entries}};
    if (staged) journal.insert("staged", true);
    auto error = backend.persist(journal);
    if (!error.isEmpty()) return QStringLiteral("无法保存网络恢复记录，未修改网络：") + error;
    int started = 0;
    for (int i = 0; i < targets.size(); ++i) {
        // 在首个系统操作之前持久记录：进程中断时也须恢复正在修改的网卡。
        journal.insert("started", i + 1);
        error = backend.persist(journal);
        if (!error.isEmpty()) return finishRollback(error, entries, started, backend, staged);
        started = i + 1;
        error = staged ? backend.prepare(targets.at(i), entries.at(i).toObject().value("snapshot").toObject())
                       : backend.apply(targets.at(i), entries.at(i).toObject().value("snapshot").toObject());
        if (!error.isEmpty()) return finishRollback(error, entries, started, backend, staged);
    }
    if (staged) {
        if (backend.verifyCleared) {
            for (int i = 0; i < targets.size(); ++i) {
                error = backend.verifyCleared(targets.at(i), entries.at(i).toObject().value("snapshot").toObject());
                if (!error.isEmpty())
                    return finishRollback(QStringLiteral("网卡 %1：%2").arg(targets.at(i).interfaceName, error),
                        entries, started, backend, true);
            }
        }
        for (int i = 0; i < targets.size(); ++i) {
            error = backend.apply(targets.at(i), entries.at(i).toObject().value("snapshot").toObject());
            if (!error.isEmpty()) return finishRollback(error, entries, started, backend, true);
        }
    }
    for (int i = 0; i < targets.size(); ++i) {
        error = backend.verify(targets.at(i), entries.at(i).toObject().value("snapshot").toObject());
        if (!error.isEmpty()) return finishRollback(error, entries, started, backend, staged);
    }
    if (backend.finalize) {
        error = backend.finalize();
        if (!error.isEmpty()) return finishRollback(error, entries, started, backend, staged);
    }
    error = backend.persist({});
    if (!error.isEmpty()) {
        // 清除日志的失败可能发生在持久化已经生效之后；恢复前重新落盘，
        // 避免恢复过程中再次中断时丢失原始配置。
        const QString saved = backend.persist(journal);
        if (!saved.isEmpty())
            return QStringLiteral("无法确认网络恢复记录状态，已停止后续修改：%1；%2").arg(error, saved);
        return finishRollback(QStringLiteral("无法提交网络恢复记录：") + error, entries, started, backend, staged);
    }
    return {};
}

QString NetworkInterfaceRebuild::recover(const QJsonObject &journal, const Backend &backend)
{
    if (journal.isEmpty()) return {};
    QJsonArray entries;
    int started = 0;
    if (!validBackend(backend) || !readPending(journal, &entries, &started))
        return QStringLiteral("网卡恢复记录损坏，未修改网络。");
    if (journal.value("discarding").toBool() || std::any_of(entries.cbegin(), entries.cend(), replacementKind))
        return QStringLiteral("旧 104 和 61850 直连配置不会恢复。");
    if (backend.beginRollback) backend.beginRollback();
    const auto error = rollback(entries, started, backend, journal.value("staged").toBool());
    if (!error.isEmpty()) return QStringLiteral("上次网络重建尚未恢复：\n") + error;
    return backend.persist({});
}

QString NetworkInterfaceRebuild::forgetReplacementJournal(const QJsonObject &journal, const Persist &persist, bool *forgotten)
{
    *forgotten = false;
    const auto declared = journal.value("entries").toArray();
    const auto first = std::find_if(declared.cbegin(), declared.cend(), replacementKind);
    if (!journal.value("discarding").toBool() && first == declared.cend())
        return {};
    QJsonArray entries;
    int started = 0;
    const int kind = first == declared.cend() ? 0 : replacementKind(*first);
    if (!kind || !persist || !readPending(journal, &entries, &started)
        || !std::all_of(entries.cbegin(), entries.cend(), [kind](const auto &entry) { return replacementKind(entry) == kind; }))
        return QStringLiteral("旧重建记录无效或包含其他方案，未修改网络。");
    const auto error = persist({});
    *forgotten = error.isEmpty();
    return error;
}
