#include "managednetworktransaction.h"

#include <QMap>
#include <QSet>
#include <QJsonDocument>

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
            && !(current.isNull() && entry.value("kind") != "sysctl" && entry.value("kind") != "hostmode"))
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
}

QString ManagedNetworkTransaction::apply(const QVector<ManagedNetworkResource> &desired,
                                         const QJsonObject &input, const Backend &backend)
{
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
        const QString error = undo(state.value("changes").toArray(), backend);
        if (!error.isEmpty())
            return QStringLiteral("上次中断事务尚未恢复：\n") + error;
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
        if (wanted.contains(key) || resource.value.isNull() || resource.value.isUndefined())
            return QStringLiteral("目标资源重复或为空：") + key;
        wanted.insert(key);
        QJsonValue current;
        const QString error = backend.read(resource.kind, resource.key, &current);
        if (!error.isEmpty())
            return error;
        const QJsonValue target = reusableTarget(resource, current);
        const bool owned = previous.contains(key) && current == previous.value(key).value("applied");
        // 失踪资源按本次新增补齐；漂移后仍可用的资源只借用，放弃旧的删除权限。
        // 设置类允许按当前需求重设，但恢复基线必须是本次实际值，而非过期快照。
        if (!owned && !current.isNull() && current != target
            && resource.kind != "sysctl" && resource.kind != "hostmode" && resource.kind != "link")
            return conflict(QStringLiteral("当前资源与目标配置冲突，未修改网络："), spec, target, current);
        auto requirement = spec;
        requirement.insert("after", target);
        required.append(requirement);
        if (current != target) {
            auto change = spec;
            change.insert("before", current);
            change.insert("after", target);
            changes.append(change);
        }
        if (owned || current != target) {
            auto entry = spec;
            entry.insert("original", owned ? previous.value(key).value("original") : current);
            entry.insert("applied", target);
            next.append(entry);
        }
    }
    // 新链路、地址和路由先就位，再逆序清理废弃资源；旧网卡必须最后恢复。
    // 否则先 down 旧网卡会使仍待迁移的路由产生 linkdown 标记，破坏校验及回滚。
    const auto oldResources = state.value("resources").toArray();
    for (int i = oldResources.size() - 1; i >= 0; --i) {
        auto entry = oldResources.at(i).toObject();
        if (wanted.contains(id(entry)))
            continue;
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
    if (error.isEmpty() || !needsCommit)
        return error;
    const QString rollback = undo(changes, backend);
    const QString persistence = rollback.isEmpty() ? backend.persist(state) : QString();
    return error + (rollback.isEmpty() && persistence.isEmpty()
        ? QStringLiteral("\n已回滚，恢复应用前状态。")
        : QStringLiteral("\n恢复未完成，已保留恢复记录，请勿启动服务：\n") + rollback + persistence);
}
