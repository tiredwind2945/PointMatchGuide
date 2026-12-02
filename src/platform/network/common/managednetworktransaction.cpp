#include "managednetworktransaction.h"

#include <QMap>
#include <QSet>
#include <QJsonDocument>

QJsonObject ManagedNetworkFeedback::toJson() const
{
    return {{"warnings", QJsonArray::fromStringList(warnings)},
            {"confirmations", confirmations}, {"timeSync", timeSync}};
}

ManagedNetworkFeedback ManagedNetworkFeedback::fromJson(const QJsonObject &object)
{
    ManagedNetworkFeedback result;
    for (const auto &value : object.value("warnings").toArray())
        if (value.isString()) result.warnings.append(value.toString());
    result.confirmations = object.value("confirmations").toArray();
    result.timeSync = object.value("timeSync").toObject();
    return result;
}

namespace {
QString id(const QJsonObject &entry) { return entry.value("kind").toString() + ':' + entry.value("key").toString(); }
QJsonObject committed(const QJsonArray &entries) { return {{"version", 1}, {"phase", "committed"}, {"resources", entries}}; }

QString conflict(const QString &message, const QJsonObject &spec,
                 const QJsonValue &expected, const QJsonValue &current)
{
    // 展示实际差异而非只报资源键，便于现场区分缺失、异卡地址及路由冲突。
    const auto describe = [](const QJsonValue &value) {
        if (value.isNull()) return QStringLiteral("不存在");
        return QString::fromUtf8(QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact));
    };
    return message + id(spec) + QStringLiteral("\n期望：%1\n当前：%2")
        .arg(describe(expected), describe(current));
}

QJsonValue reusableTarget(const ManagedNetworkResource &resource, const QJsonValue &current)
{
    const auto actual = current.toObject();
    const QString device = resource.value.toObject().value("dev").toString();
    // 地址可用性只要求同 IP、同承载网卡；前缀/租约/平台标记保持原样。
    // 重复地址由后端返回冲突对象（无 dev/local），不能走借用分支。
    if (resource.kind == "address" && !device.isEmpty()
        && actual.value("dev") == device && actual.value("local") == resource.key)
        return current;
    return resource.value;
}

bool canConfirmAddressMove(const ManagedNetworkResource &resource, const QJsonValue &current)
{
    auto canonical = resource.value.toObject();
    const auto actual = current.toObject();
    const QString oldCard = actual.value("dev").toString();
    // 只允许确认迁移与平台规范一致的静态 /32 辅助地址。主地址/DHCP 等需系统侧处理，
    // 避免删 primary 时影响其他 secondary，且保证失败时能按原样恢复。
    if (resource.kind != "address" || oldCard.isEmpty() || oldCard == canonical.value("dev").toString()
        || canonical.value("local") != resource.key || canonical.value("prefixlen") != 32)
        return false;
    canonical.insert("dev", oldCard);
    if (canonical.contains("label")) canonical.insert("label", oldCard);
    return current == canonical;
}

QString moveSourceCard(const QJsonObject &change)
{
    const QString source = change.value("before").toObject().value("dev").toString();
    const QString destination = change.value("after").toObject().value("dev").toString();
    return !destination.isEmpty() && destination != source ? source : QString();
}

void appendDesiredChange(QJsonArray &changes, const QJsonObject &change)
{
    // Linux 删除旧网卡最后一个 IPv4 时会撤掉该卡路由。先迁移同卡的接收方路由，
    // 将实际顺序写入 pending，这样中断或失败时可先还原地址、再还原路由。
    if (change.value("kind") == "route") {
        const QString source = moveSourceCard(change);
        if (!source.isEmpty()) {
            for (qsizetype i = 0; i < changes.size(); ++i) {
                const auto previous = changes.at(i).toObject();
                if (previous.value("kind") == "address" && moveSourceCard(previous) == source) {
                    changes.insert(i, change);
                    return;
                }
            }
        }
    }
    changes.append(change);
}

// 先确认所有资源都处于事务预期状态，再按逆序恢复。遇到外部修改不猜测、不覆盖。
QString undo(const QJsonArray &changes, const ManagedNetworkTransaction::Backend &backend)
{
    for (const auto &value : changes) {
        const auto entry = value.toObject();
        QJsonValue current;
        const QString error = backend.read(entry.value("kind").toString(), entry.value("key").toString(), &current);
        if (!error.isEmpty())
            return error;
        if (current != entry.value("before") && current != entry.value("after")
            && !(current.isNull() && entry.value("kind") != "sysctl"))
            return QStringLiteral("资源已被外部修改，停止恢复：") + id(entry);
    }
    QStringList errors;
    for (int i = changes.size() - 1; i >= 0; --i) {
        const auto entry = changes.at(i).toObject();
        QJsonValue current;
        QString error = backend.read(entry.value("kind").toString(), entry.value("key").toString(), &current);
        if (error.isEmpty() && current != entry.value("before")) {
            error = backend.write(entry.value("kind").toString(), entry.value("key").toString(), entry.value("before"));
            if (error.isEmpty()) {
                error = backend.read(entry.value("kind").toString(), entry.value("key").toString(), &current);
                if (error.isEmpty() && current != entry.value("before"))
                    error = QStringLiteral("恢复后回读不一致：") + id(entry);
            }
        }
        if (!error.isEmpty())
            errors.append(error);
    }
    return errors.join('\n');
}

QString cleanupOld(const QJsonObject &state, const QSet<QString> &wanted,
                   const ManagedNetworkTransaction::Backend &backend, ManagedNetworkFeedback *feedback)
{
    QJsonArray next, changes;
    const auto entries = state.value("resources").toArray();
    for (const auto &entry : entries)
        if (wanted.contains(id(entry.toObject()))) next.append(entry);
    const int warningsBefore = feedback->warnings.size();
    for (int i = entries.size() - 1; i >= 0; --i) {
        const auto entry = entries.at(i).toObject();
        if (wanted.contains(id(entry))) continue;
        QJsonValue current;
        const QString error = backend.read(entry.value("kind").toString(), entry.value("key").toString(), &current);
        if (!error.isEmpty() || (current != entry.value("original") && current != entry.value("applied"))) {
            feedback->warnings.append(QStringLiteral("旧资源保留待清理：") + id(entry) + '\n'
                + (error.isEmpty() ? conflict(QStringLiteral("当前状态已变化："), entry, entry.value("applied"), current) : error));
            continue;
        }
        if (current != entry.value("original"))
            changes.append(QJsonObject{{"kind", entry.value("kind")}, {"key", entry.value("key")},
                {"before", current}, {"after", entry.value("original")}});
    }
    // 有依赖项无法清理时，整批旧资源保留，尤其不能先 down 仍承载保留地址的旧网卡。
    if (feedback->warnings.size() != warningsBefore || next == entries) return {};
    const QJsonObject pending{{"version", 1}, {"phase", "pending"}, {"purpose", "cleanup"},
        {"previous", state}, {"changes", changes}};
    QString error = backend.persist(pending);
    if (!error.isEmpty()) return error; // 记录可靠性仍是硬边界，不能无记录修改系统。
    // 把旧 applied 恢复到 original，顺序保持资源逆序；失败只回滚这批清理。
    for (const auto &value : changes) {
        const auto change = value.toObject();
        QJsonValue current;
        error = backend.read(change.value("kind").toString(), change.value("key").toString(), &current);
        if (error.isEmpty() && current != change.value("before"))
            error = QStringLiteral("清理前资源发生变化：") + id(change);
        if (error.isEmpty()) error = backend.write(change.value("kind").toString(), change.value("key").toString(), change.value("after"));
        if (error.isEmpty()) error = backend.read(change.value("kind").toString(), change.value("key").toString(), &current);
        if (error.isEmpty() && current != change.value("after")) error = QStringLiteral("清理后回读不一致：") + id(change);
        if (!error.isEmpty()) break;
    }
    if (!error.isEmpty()) {
        const QString rollback = undo(changes, backend);
        feedback->warnings.append(QStringLiteral("新配置已应用；旧资源清理未完成，保留记录：\n") + error
            + (rollback.isEmpty() ? QString() : QStringLiteral("\n旧资源恢复未完成：") + rollback));
        // 保留 applied/original 两端的历史证据；后续只清理精确匹配的旧资源。
        return backend.persist(state);
    }
    return backend.persist(committed(next));
}
}

QString ManagedNetworkTransaction::apply(const QVector<ManagedNetworkResource> &desired,
                                         const QJsonObject &input, const Backend &backend,
                                         ManagedNetworkFeedback *feedback)
{
    ManagedNetworkFeedback ignored;
    if (!feedback) feedback = &ignored;
    *feedback = {};
    if (!backend.read || !backend.write || !backend.persist)
        return QStringLiteral("网络事务后端不完整。");
    QJsonObject state = input.isEmpty() ? committed({}) : input;
    if (state.value("version").toDouble() != 1.0)
        return QStringLiteral("网络归属记录版本不支持，未修改网络。");
    if (state.value("phase") == "pending") {
        const auto previous = state.value("previous").toObject();
        if (!state.value("changes").isArray() || previous.value("version").toDouble() != 1.0
            || previous.value("phase") != "committed" || !previous.value("resources").isArray())
            return QStringLiteral("未完成事务记录损坏，禁止网络应用。");
        // 可选清理中断不阻塞新配置。保留旧证据，由后续清理核对实际状态，禁止盲目覆盖。
        const bool cleanup = state.value("purpose") == "cleanup";
        const QString error = cleanup ? QString() : undo(state.value("changes").toArray(), backend);
        if (!error.isEmpty())
            return QStringLiteral("上次中断事务尚未恢复：\n") + error;
        if (cleanup) feedback->warnings.append(QStringLiteral("上次旧资源清理中断，已保留记录并按当前配置继续。"));
        state = state.value("previous").toObject();
        const QString saved = backend.persist(state);
        if (!saved.isEmpty())
            return saved;
    }
    if (state.value("phase") != "committed" || !state.value("resources").isArray())
        return QStringLiteral("网络归属记录损坏，未修改网络。");

    QMap<QString, QJsonObject> previous;
    for (const auto &value : state.value("resources").toArray()) {
        const auto entry = value.toObject();
        if (entry.isEmpty() || previous.contains(id(entry)) || !entry.contains("original")
            || !entry.contains("applied") || entry.value("applied").isNull()
            || entry.value("kind").toString().isEmpty() || entry.value("key").toString().isEmpty())
            return QStringLiteral("网络归属记录重复或损坏。");
        // 历史记录仅用于判断可否改写/清理，不能在检查当前目标前一票否决启动。
        previous.insert(id(entry), entry);
    }

    QSet<QString> wanted;
    QJsonArray next, changes, required;
    for (const auto &resource : desired) {
        const QJsonObject spec{{"kind", resource.kind}, {"key", resource.key}};
        const QString key = id(spec);
        if (wanted.contains(key) || resource.value.isNull() || resource.value.isUndefined()) {
            feedback->confirmations = {};
            return QStringLiteral("目标资源重复或为空：") + key;
        }
        wanted.insert(key);
        QJsonValue current;
        const QString error = backend.read(resource.kind, resource.key, &current);
        if (!error.isEmpty()) {
            feedback->confirmations = {};
            return error;
        }
        const QJsonValue target = reusableTarget(resource, current);
        const bool owned = previous.contains(key) && current == previous.value(key).value("applied");
        const QJsonObject move{{"kind", resource.kind}, {"key", resource.key}, {"before", current}, {"after", target}};
        const bool confirmable = canConfirmAddressMove(resource, current);
        const bool approved = confirmable && backend.approvedMoves.contains(move);
        // 失踪资源按本次新增补齐；漂移后仍可用的资源只借用，放弃旧的删除权限。
        // 设置类允许按当前需求重设，但恢复基线必须是本次实际值，而非过期快照。
        if (!owned && !approved && !current.isNull() && current != target
            && resource.kind != "sysctl" && resource.kind != "link") {
            if (confirmable) feedback->confirmations.append(move);
            else {
                feedback->confirmations = {};
                return conflict(QStringLiteral("当前资源与目标配置冲突，未修改网络："), spec, target, current);
            }
        }
        auto requirement = spec;
        requirement.insert("after", target);
        required.append(requirement);
        if (current != target) {
            auto change = spec;
            change.insert("before", current);
            change.insert("after", target);
            appendDesiredChange(changes, change);
        }
        if (owned || current != target) {
            auto entry = spec;
            entry.insert("original", owned ? previous.value(key).value("original") : current);
            entry.insert("applied", target);
            next.append(entry);
        }
    }
    if (!feedback->confirmations.isEmpty())
        return QStringLiteral("以下辅助地址需要确认迁移；尚未应用本次配置。");
    const auto oldResources = state.value("resources").toArray();
    if (backend.validateAddressMoves && !desired.isEmpty()) {
        const auto error = backend.validateAddressMoves(changes, oldResources);
        if (!error.isEmpty()) return error;
    }
    // 新链路、地址和路由先就位，再逆序清理废弃资源；旧网卡必须最后恢复。
    // 否则先 down 旧网卡会使仍待迁移的路由产生 linkdown 标记，破坏校验及回滚。
    for (int i = 0; i < oldResources.size(); ++i) {
        // 记录保留原依赖顺序，稍后的可选清理才逆序；显式恢复此处直接逆序执行。
        auto entry = oldResources.at(desired.isEmpty() ? oldResources.size() - 1 - i : i).toObject();
        if (wanted.contains(id(entry)))
            continue;
        if (!desired.isEmpty()) {
            // 旧记录只用于稍后的尽力清理，不在本次配置应用前读取或比较旧网卡。
            next.append(entry);
            continue;
        }
        QJsonValue current;
        const QString error = backend.read(entry.value("kind").toString(), entry.value("key").toString(), &current);
        if (!error.isEmpty())
            return error;
        // 已恢复原状（例如本工具新增的地址已消失）无需再写，也不保留陈旧归属。
        if (current == entry.value("original"))
            continue;
        if (current != entry.value("applied"))
            return conflict(QStringLiteral("旧资源已变化，无法安全删除或恢复："),
                            entry, entry.value("applied"), current);
        changes.append(QJsonObject{{"kind", entry.value("kind")}, {"key", entry.value("key")},
            {"before", current}, {"after", entry.value("original")}});
    }
    // 即使仅由“管理”改为“借用”而不写网络，也必须持久化新的归属记录。
    const bool needsCommit = !changes.isEmpty() || next != state.value("resources").toArray();

    // 写前日志必须成功；崩溃/被杀后下次调用先回滚，再处理新方案。
    const QJsonObject pending{{"version", 1}, {"phase", "pending"}, {"previous", state}, {"changes", changes}};
    QString error = needsCommit ? backend.persist(pending) : QString();
    if (!error.isEmpty())
        return QStringLiteral("无法保存恢复记录，未修改网络：") + error;
    for (const auto &value : changes) {
        const auto change = value.toObject();
        QJsonValue current;
        error = backend.read(change.value("kind").toString(), change.value("key").toString(), &current);
        if (error.isEmpty() && current != change.value("before"))
            error = QStringLiteral("应用前资源发生变化：") + id(change);
        if (error.isEmpty() && !desired.isEmpty() && backend.validateAddressMoves
            && change.value("kind") == "address" && !moveSourceCard(change).isEmpty())
            error = backend.validateAddressMoves({change}, oldResources);
        if (error.isEmpty())
            error = backend.write(change.value("kind").toString(), change.value("key").toString(), change.value("after"));
        if (!error.isEmpty())
            break;
    }
    if (error.isEmpty()) {
        // 本次不写入的借用地址也需回读，避免准备与执行之间资源变化仍误报成功。
        QJsonArray checks = changes;
        for (const auto &requirement : required) checks.append(requirement);
        for (const auto &value : checks) {
            const auto change = value.toObject();
            QJsonValue current;
            error = backend.read(change.value("kind").toString(), change.value("key").toString(), &current);
            if (error.isEmpty() && current != change.value("after"))
                error = conflict(QStringLiteral("应用后回读不一致："), change, change.value("after"), current);
            if (!error.isEmpty())
                break;
        }
    }
    if (error.isEmpty() && backend.verify)
        error = backend.verify();
    if (error.isEmpty() && needsCommit)
        error = backend.persist(committed(next));
    if (error.isEmpty() && !desired.isEmpty()) {
        error = cleanupOld(committed(next), wanted, backend, feedback);
        for (const auto &value : required) {
            if (!error.isEmpty()) break;
            const auto requirement = value.toObject();
            QJsonValue current;
            error = backend.read(requirement.value("kind").toString(), requirement.value("key").toString(), &current);
            if (error.isEmpty() && current != requirement.value("after"))
                error = conflict(QStringLiteral("当前目标回读不一致："), requirement, requirement.value("after"), current);
        }
        // 即使旧资源清理失败，也只有当前配置不可用才阻止服务启动。
        if (error.isEmpty() && backend.verify) error = backend.verify();
        return error;
    }
    if (error.isEmpty() || !needsCommit)
        return error;
    const QString rollback = undo(changes, backend);
    const QString persistence = rollback.isEmpty() ? backend.persist(state) : QString();
    return error + (rollback.isEmpty() && persistence.isEmpty()
        ? QStringLiteral("\n已回滚，恢复应用前状态。")
        : QStringLiteral("\n恢复未完成，已保留恢复记录，请勿启动服务：\n") + rollback + persistence);
}
