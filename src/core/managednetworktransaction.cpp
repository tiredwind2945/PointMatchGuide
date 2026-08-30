#include "managednetworktransaction.h"

#include <QMap>
#include <QSet>

namespace {
QString id(const QJsonObject &entry) { return entry.value("kind").toString() + ':' + entry.value("key").toString(); }
QJsonObject committed(const QJsonArray &entries) { return {{"version", 1}, {"phase", "committed"}, {"resources", entries}}; }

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
        QJsonValue current;
        const QString error = backend.read(entry.value("kind").toString(), entry.value("key").toString(), &current);
        if (!error.isEmpty())
            return error;
        if (current != entry.value("applied"))
            return QStringLiteral("本工具管理的资源已被外部修改，请检查后重试：") + id(entry);
        previous.insert(id(entry), entry);
    }

    QSet<QString> wanted;
    QJsonArray next, changes;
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
        const bool owned = previous.contains(key);
        // 不接管用户已有地址/路由；完全一致时仅借用，今后不删除。
        if (!owned && !current.isNull() && current != resource.value
            && resource.kind != "sysctl" && resource.kind != "hostmode" && resource.kind != "link")
            return QStringLiteral("存在非本工具管理的冲突资源，未修改网络：") + key;
        if (current != resource.value) {
            auto change = spec;
            change.insert("before", current);
            change.insert("after", resource.value);
            changes.append(change);
        }
        if (owned || current != resource.value) {
            auto entry = spec;
            entry.insert("original", owned ? previous.value(key).value("original") : current);
            entry.insert("applied", resource.value);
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
        changes.append(QJsonObject{{"kind", entry.value("kind")}, {"key", entry.value("key")},
            {"before", entry.value("applied")}, {"after", entry.value("original")}});
    }
    if (changes.isEmpty())
        return backend.verify ? backend.verify() : QString();

    // 写前日志必须成功；崩溃/被杀后下次调用先回滚，再处理新方案。
    const QJsonObject pending{{"version", 1}, {"phase", "pending"}, {"previous", state}, {"changes", changes}};
    QString error = backend.persist(pending);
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
        for (const auto &value : changes) {
            const auto change = value.toObject();
            QJsonValue current;
            error = backend.read(change.value("kind").toString(), change.value("key").toString(), &current);
            if (error.isEmpty() && current != change.value("after"))
                error = QStringLiteral("应用后回读不一致：") + id(change);
            if (!error.isEmpty())
                break;
        }
    }
    if (error.isEmpty() && backend.verify)
        error = backend.verify();
    if (error.isEmpty())
        error = backend.persist(committed(next));
    if (error.isEmpty())
        return {};
    const QString rollback = undo(changes, backend);
    const QString persistence = rollback.isEmpty() ? backend.persist(state) : QString();
    return error + (rollback.isEmpty() && persistence.isEmpty()
        ? QStringLiteral("\n已回滚，恢复应用前状态。")
        : QStringLiteral("\n恢复未完成，已保留恢复记录，请勿启动服务：\n") + rollback + persistence);
}
