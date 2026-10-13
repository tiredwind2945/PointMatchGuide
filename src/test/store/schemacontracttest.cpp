// 数据库 Schema 契约测试：权威 SQL、Store 运行时建表结果和设计文档字段覆盖必须一致。
#include "pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.h"
#include "pointmatch/masterstationsimulation/store/preacceptancestore.h"
#include "pointmatch/stationremotecheck/store/yxstrategystore.h"
#include "pointmatch/stationremotecheck/store/yxbatchstore.h"
#include "pointmatch/sequenceforwarding/store/sequenceforwardingstore.h"
#include "pointmatch/stationremotecheck/store/backendverificationstore.h"
#include "store/configuration/channelconfigstore.h"
#include "store/configuration/pointmatchconfigstore.h"
#include "store/configuration/pointtableimportconfigstore.h"
#include "store/metadata/configstore.h"
#include "store/metadata/projectstore.h"
#include "store/pointdata/iedstore.h"
#include "store/pointdata/mappingstore.h"
#include "store/pointdata/pointtablestore.h"

#include <QCoreApplication>
#include <QFile>
#include <QMap>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QTemporaryDir>

#include <algorithm>
#include <cstdio>
#include <functional>

namespace {

int g_failures = 0;

void fail(const QString &message)
{
    std::fprintf(stderr, "FAIL: %s\n", message.toUtf8().constData());
    ++g_failures;
}

QString quotedIdentifier(QString identifier)
{
    identifier.replace(QLatin1Char('"'), QStringLiteral("\"\""));
    return QStringLiteral("\"") + identifier + QStringLiteral("\"");
}

QString normalized(QString value)
{
    value = value.trimmed().toLower();
    value.remove(QLatin1Char(' '));
    value.remove(QLatin1Char('\t'));
    value.remove(QLatin1Char('\r'));
    value.remove(QLatin1Char('\n'));
    return value;
}

QStringList splitSqlStatements(const QString &script)
{
    QStringList statements;
    QString current;
    bool singleQuoted = false;
    bool doubleQuoted = false;
    bool lineComment = false;

    for (int index = 0; index < script.size(); ++index) {
        const QChar ch = script.at(index);
        const QChar next = index + 1 < script.size() ? script.at(index + 1) : QChar();

        if (lineComment) {
            if (ch == QLatin1Char('\n')) {
                lineComment = false;
                current.append(QLatin1Char(' '));
            }
            continue;
        }
        if (!singleQuoted && !doubleQuoted && ch == QLatin1Char('-')
            && next == QLatin1Char('-')) {
            lineComment = true;
            ++index;
            continue;
        }
        if (ch == QLatin1Char('\'') && !doubleQuoted) {
            current.append(ch);
            if (singleQuoted && next == QLatin1Char('\'')) {
                current.append(next);
                ++index;
            } else {
                singleQuoted = !singleQuoted;
            }
            continue;
        }
        if (ch == QLatin1Char('"') && !singleQuoted)
            doubleQuoted = !doubleQuoted;
        if (ch == QLatin1Char(';') && !singleQuoted && !doubleQuoted) {
            const QString trimmed = current.trimmed();
            const bool triggerStatement = trimmed.startsWith(
                QStringLiteral("CREATE TRIGGER"), Qt::CaseInsensitive);
            if (triggerStatement && !trimmed.endsWith(
                    QStringLiteral("END"), Qt::CaseInsensitive)) {
                current.append(ch);
                continue;
            }
            const QString statement = trimmed;
            if (!statement.isEmpty())
                statements.append(statement);
            current.clear();
            continue;
        }
        current.append(ch);
    }

    const QString trailing = current.trimmed();
    if (!trailing.isEmpty())
        statements.append(trailing);
    return statements;
}

bool executeSchemaFile(QSqlDatabase database, const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        fail(QStringLiteral("无法读取 Schema 文件：%1").arg(path));
        return false;
    }
    const auto statements = splitSqlStatements(QString::fromUtf8(file.readAll()));
    for (const QString &statement : statements) {
        QSqlQuery query(database);
        if (!query.exec(statement)) {
            fail(QStringLiteral("执行 Schema 失败（%1）：%2")
                     .arg(path, query.lastError().text()));
            return false;
        }
    }
    return true;
}

void verifyDocumentationCoverage(QSqlDatabase database, const QString &documentationPath)
{
    QFile file(documentationPath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        fail(QStringLiteral("无法读取数据库设计文档：%1").arg(documentationPath));
        return;
    }
    const QStringList lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'));

    QStringList tableNames;
    QSqlQuery tables(database);
    if (!tables.exec(QStringLiteral(
            "SELECT name FROM sqlite_master WHERE type='table' "
            "AND name NOT LIKE 'sqlite_%' ORDER BY name"))) {
        fail(QStringLiteral("读取文档覆盖表清单失败：%1").arg(tables.lastError().text()));
        return;
    }
    while (tables.next())
        tableNames.append(tables.value(0).toString());
    tables.finish();

    for (const QString &table : tableNames) {
        int sectionStart = -1;
        const QString tableToken = QStringLiteral(" %1 ").arg(table);
        for (int index = 0; index < lines.size(); ++index) {
            if (lines.at(index).startsWith(QStringLiteral("### "))
                && lines.at(index).contains(tableToken)) {
                sectionStart = index;
                break;
            }
        }
        if (sectionStart < 0) {
            fail(QStringLiteral("数据库设计文档缺少表章节：%1").arg(table));
            continue;
        }

        int sectionEnd = lines.size();
        for (int index = sectionStart + 1; index < lines.size(); ++index) {
            if (lines.at(index).startsWith(QStringLiteral("### "))
                || lines.at(index).startsWith(QStringLiteral("## "))) {
                sectionEnd = index;
                break;
            }
        }
        const QString section = lines.mid(sectionStart, sectionEnd - sectionStart)
                                    .join(QLatin1Char('\n'));

        QSqlQuery columns(database);
        if (!columns.exec(QStringLiteral("PRAGMA table_info(%1)")
                              .arg(quotedIdentifier(table)))) {
            fail(QStringLiteral("读取文档覆盖字段失败：%1").arg(columns.lastError().text()));
            continue;
        }
        while (columns.next()) {
            const QString column = columns.value(1).toString();
            if (!section.contains(QStringLiteral("| %1 |").arg(column))) {
                fail(QStringLiteral("数据库设计文档的 %1 章节缺少字段：%2")
                         .arg(table, column));
            }
        }
    }
}

QStringList checkExpressions(const QString &createSql)
{
    const QString sql = normalized(createSql);
    QStringList expressions;
    int offset = 0;
    while ((offset = sql.indexOf(QStringLiteral("check("), offset)) >= 0) {
        const int expressionStart = offset + 6;
        int depth = 1;
        bool quoted = false;
        int cursor = expressionStart;
        for (; cursor < sql.size() && depth > 0; ++cursor) {
            const QChar ch = sql.at(cursor);
            if (ch == QLatin1Char('\'')) {
                if (quoted && cursor + 1 < sql.size()
                    && sql.at(cursor + 1) == QLatin1Char('\'')) {
                    ++cursor;
                } else {
                    quoted = !quoted;
                }
            } else if (!quoted && ch == QLatin1Char('(')) {
                ++depth;
            } else if (!quoted && ch == QLatin1Char(')')) {
                --depth;
            }
        }
        if (depth != 0)
            break;
        expressions.append(sql.mid(expressionStart, cursor - expressionStart - 1));
        offset = cursor;
    }
    std::sort(expressions.begin(), expressions.end());
    return expressions;
}

QSet<QString> schemaSnapshot(QSqlDatabase database)
{
    QSet<QString> snapshot;
    QSqlQuery tables(database);
    if (!tables.exec(QStringLiteral(
            "SELECT name, sql FROM sqlite_master WHERE type='table' "
            "AND name NOT LIKE 'sqlite_%' ORDER BY name"))) {
        fail(QStringLiteral("读取表清单失败：%1").arg(tables.lastError().text()));
        return snapshot;
    }

    QMap<QString, QString> createSqlByTable;
    while (tables.next())
        createSqlByTable.insert(tables.value(0).toString(), tables.value(1).toString());
    tables.finish();

    for (auto tableIt = createSqlByTable.cbegin(); tableIt != createSqlByTable.cend(); ++tableIt) {
        const QString table = tableIt.key();
        snapshot.insert(QStringLiteral("table|%1").arg(table));
        for (const QString &check : checkExpressions(tableIt.value()))
            snapshot.insert(QStringLiteral("check|%1|%2").arg(table, check));

        QSqlQuery columns(database);
        if (!columns.exec(QStringLiteral("PRAGMA table_info(%1)").arg(quotedIdentifier(table)))) {
            fail(QStringLiteral("读取字段失败：%1").arg(columns.lastError().text()));
            continue;
        }
        while (columns.next()) {
            snapshot.insert(QStringLiteral("column|%1|%2|%3|%4|%5|%6")
                                .arg(table, columns.value(1).toString(),
                                     normalized(columns.value(2).toString()),
                                     columns.value(3).toString(),
                                     normalized(columns.value(4).toString()),
                                     columns.value(5).toString()));
        }

        QSqlQuery foreignKeys(database);
        if (!foreignKeys.exec(
                QStringLiteral("PRAGMA foreign_key_list(%1)").arg(quotedIdentifier(table)))) {
            fail(QStringLiteral("读取外键失败：%1").arg(foreignKeys.lastError().text()));
            continue;
        }
        while (foreignKeys.next()) {
            snapshot.insert(QStringLiteral("foreignkey|%1|%2|%3|%4|%5|%6|%7|%8")
                                .arg(table, foreignKeys.value(2).toString(),
                                     foreignKeys.value(3).toString(),
                                     foreignKeys.value(4).toString(),
                                     normalized(foreignKeys.value(5).toString()),
                                     normalized(foreignKeys.value(6).toString()),
                                     normalized(foreignKeys.value(7).toString()),
                                     normalized(foreignKeys.value(8).toString())));
        }

        QSqlQuery indexes(database);
        if (!indexes.exec(QStringLiteral("PRAGMA index_list(%1)").arg(quotedIdentifier(table)))) {
            fail(QStringLiteral("读取索引失败：%1").arg(indexes.lastError().text()));
            continue;
        }
        while (indexes.next()) {
            const QString indexName = indexes.value(1).toString();
            const bool automatic = indexName.startsWith(QStringLiteral("sqlite_autoindex_"));
            QStringList indexedColumns;
            QSqlQuery indexColumns(database);
            if (!indexColumns.exec(
                    QStringLiteral("PRAGMA index_info(%1)").arg(quotedIdentifier(indexName)))) {
                fail(QStringLiteral("读取索引字段失败：%1").arg(indexColumns.lastError().text()));
                continue;
            }
            while (indexColumns.next())
                indexedColumns.append(indexColumns.value(2).toString());

            QString predicate;
            if (!automatic) {
                QSqlQuery definition(database);
                definition.prepare(QStringLiteral(
                    "SELECT sql FROM sqlite_master WHERE type='index' AND name=?"));
                definition.addBindValue(indexName);
                if (definition.exec() && definition.next()) {
                    const QString indexSql = normalized(definition.value(0).toString());
                    const int whereOffset = indexSql.indexOf(QStringLiteral("where"));
                    if (whereOffset >= 0)
                        predicate = indexSql.mid(whereOffset + 5);
                }
            }
            snapshot.insert(QStringLiteral("index|%1|%2|%3|%4|%5|%6")
                                .arg(table, automatic ? QStringLiteral("<auto>") : indexName,
                                     indexes.value(2).toString(),
                                     normalized(indexes.value(3).toString()),
                                     indexes.value(4).toString(),
                                     indexedColumns.join(QLatin1Char(',')) + predicate));
        }
        indexes.finish();
    }
    return snapshot;
}

void compareSchemas(const QString &label, const QSet<QString> &expected,
                    const QSet<QString> &actual)
{
    QStringList missing = (expected - actual).values();
    QStringList unexpected = (actual - expected).values();
    std::sort(missing.begin(), missing.end());
    std::sort(unexpected.begin(), unexpected.end());
    for (const QString &entry : missing)
        fail(QStringLiteral("%1 运行时缺少：%2").arg(label, entry));
    for (const QString &entry : unexpected)
        fail(QStringLiteral("%1 运行时多出：%2").arg(label, entry));
}

QSet<QString> createReferenceSchema(const QString &connectionName, const QString &databasePath,
                                    const QString &schemaPath,
                                    const QString &documentationPath)
{
    QSet<QString> snapshot;
    {
        QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        database.setDatabaseName(databasePath);
        if (!database.open()) {
            fail(QStringLiteral("无法打开参考数据库：%1").arg(database.lastError().text()));
        } else if (executeSchemaFile(database, schemaPath)) {
            verifyDocumentationCoverage(database, documentationPath);
            snapshot = schemaSnapshot(database);
        }
        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return snapshot;
}

QSet<QString> createRuntimeConfigSchema(const QString &connectionName,
                                        const QString &databasePath)
{
    QSet<QString> snapshot;
    {
        QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        database.setDatabaseName(databasePath);
        if (!database.open()) {
            fail(QStringLiteral("无法打开运行时配置库：%1").arg(database.lastError().text()));
        } else {
            ConfigStore store;
            store.setDatabase(database);
            store.createTables();
            snapshot = schemaSnapshot(database);
        }
        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return snapshot;
}

QSet<QString> createRuntimeProjectSchema(const QString &connectionName,
                                         const QString &databasePath)
{
    QSet<QString> snapshot;
    {
        QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        database.setDatabaseName(databasePath);
        if (!database.open()) {
            fail(QStringLiteral("无法打开运行时工程库：%1").arg(database.lastError().text()));
        } else {
            ProjectStore project;
            IedStore ied;
            PointTableStore points;
            MappingStore mapping;
            MasterStationPointMatchStore masterStation;
            BackendVerificationStore backend;
            SequenceForwardingStore sequence;
            YxBatchStore batch; batch.setDatabase(database);
            if (!batch.createTables()) fail(QStringLiteral("遥信批次建表失败"));
            YxStrategyStore strategy; strategy.setDatabase(database);
            if (!strategy.createTables()) fail(QStringLiteral("遥信策略建表失败"));
            PreAcceptanceStore preAcceptance;
            ChannelConfigStore channel;
            PointMatchConfigStore pointMatchConfig;
            PointTableImportConfigStore importConfig;
            project.setDatabase(database);
            ied.setDatabase(database);
            points.setDatabase(database);
            mapping.setDatabase(database);
            masterStation.setDatabase(database);
            backend.setDatabase(database);
            sequence.setDatabase(database);
            preAcceptance.setDatabase(database);
            channel.setDatabase(database);
            pointMatchConfig.setDatabase(database);
            importConfig.setDatabase(database);
            project.createTables();
            if (!ied.createTables()) fail(QStringLiteral("IED 建表失败"));
            if (!points.createTables()) fail(QStringLiteral("点表建表失败"));
            if (!mapping.createTables()) fail(QStringLiteral("映射建表失败"));
            masterStation.createTables();
            if(!backend.createTables())fail(QStringLiteral("后台过程归档建表失败"));
            if(!sequence.createTables())fail(QStringLiteral("顺序转发保护建表失败"));
            if (!preAcceptance.createTables()) fail(QStringLiteral("主站预验收建表失败"));
            if (!channel.createTables()) fail(QStringLiteral("通道建表失败"));
            pointMatchConfig.createTables();
            importConfig.createTables();
            snapshot = schemaSnapshot(database);
        }
        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return snapshot;
}

template<class Store>
bool createTables(QSqlDatabase db, QString* error)
{
    Store store;
    store.setDatabase(db);
    return store.createTables(error);
}

QVariantList tableRows(QSqlDatabase db, const QString& table)
{
    QSqlQuery query(db);
    if (!query.exec("SELECT * FROM " + table + " ORDER BY id")) {
        fail(query.lastError().text());
        return {};
    }
    QVariantList result;
    while (query.next())
        for (int column = 0; column < query.record().count(); ++column)
            result.append(query.value(column));
    return result;
}

void verifyNonMigratingCreation(const QString& directory, const QString& schemaPath)
{
    const struct Case {
        QString table, missingColumn, seed;
        std::function<bool(QSqlDatabase, QString*)> create;
    } cases[] = {
        {"ied", "ip_b", "INSERT INTO ied(id,name) VALUES(1,'preserved')", createTables<IedStore>},
        {"master_point", "ratio", "INSERT INTO master_point(id,project_id,master_point_no,name) VALUES(1,1,1,'preserved')", createTables<PointTableStore>},
        {"point_mapping", "manual_confirmed", "INSERT INTO point_mapping(id,project_id,rcd_point_id,notes) VALUES(1,1,1,'preserved')", createTables<MappingStore>},
        {"protocol_61850_config", "dual_network_enabled", "INSERT INTO protocol_61850_config(id,project_id,scd_file) VALUES(1,1,'preserved')", createTables<ChannelConfigStore>},
        {"protocol_61850_config", "sntp_server", "INSERT INTO protocol_61850_config(id,project_id,scd_file) VALUES(1,1,'preserved')", createTables<ChannelConfigStore>},
    };
    int index = 0;
    for (const auto& test : cases) {
        const auto connection = QStringLiteral("schema-no-migration-%1").arg(index++);
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE", connection);
            db.setDatabaseName(directory + '/' + connection + ".db");
            if (!db.open() || !executeSchemaFile(db, schemaPath)) {
                fail(QStringLiteral("无法创建表结构拒绝测试的数据库"));
            } else {
                QSqlQuery query(db);
                const auto check = [&](const QString& sql) {
                    if (!query.exec(sql)) fail(query.lastError().text());
                };
                check("INSERT INTO project(id,name) VALUES(1,'test')");
                check("INSERT INTO rcd_point(id,project_id,order_index) VALUES(1,1,1)");
                check(test.seed);
                // Verify successful repeated creation preserves both schema and existing data.
                const auto currentSchema = schemaSnapshot(db);
                const auto currentRows = tableRows(db, test.table);
                QString error = "stale";
                if (!test.create(db, &error) || !error.isEmpty()) fail("当前表重复建表失败：" + error);
                if (schemaSnapshot(db) != currentSchema || tableRows(db, test.table) != currentRows)
                    fail("重复建表修改了现有结构或数据：" + test.table);

                check("ALTER TABLE " + test.table + " DROP COLUMN " + test.missingColumn);
                const auto oldSchema = schemaSnapshot(db);
                const auto oldRows = tableRows(db, test.table);
                for (bool foreignKeys : {false, true}) {
                    check(QStringLiteral("PRAGMA foreign_keys=%1").arg(foreignKeys ? "ON" : "OFF"));
                    error.clear();
                    if (test.create(db, &error) || !error.contains(test.table)
                        || !error.contains(test.missingColumn) || !error.contains(QStringLiteral("不迁移历史库")))
                        fail("未拒绝缺字段表结构：" + test.table + " / " + error);
                    if (schemaSnapshot(db) != oldSchema || tableRows(db, test.table) != oldRows)
                        fail("拒绝表结构时修改了原数据或 Schema：" + test.table);
                    check("PRAGMA foreign_keys");
                    if (!query.next() || query.value(0).toBool() != foreignKeys)
                        fail("建表修改了调用方外键设置：" + test.table);
                }
            }
            db.close();
        }
        QSqlDatabase::removeDatabase(connection);
    }
    const auto connection = QStringLiteral("schema-create-errors");
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", connection);
        db.setDatabaseName(":memory:");
        if (!db.open()) fail(db.lastError().text());
        QSqlQuery query(db);
        if (!query.exec("PRAGMA query_only=ON")) fail(query.lastError().text());
        for (const auto& test : cases) {
            QString error;
            if (test.create(db, &error) || error.isEmpty() || !db.tables().isEmpty())
                fail("只读数据库建表错误未正确返回：" + test.table);
        }
        if (!query.exec("PRAGMA query_only=OFF")
            || !query.exec("CREATE TABLE idx_scd_ref(id INTEGER)"))
            fail(query.lastError().text());
        const auto beforeFailure = schemaSnapshot(db);
        if (!db.transaction()) fail(db.lastError().text());
        QString creationError;
        if (createTables<IedStore>(db, &creationError) || creationError.isEmpty())
            fail(QStringLiteral("索引建表失败未向调用方返回错误"));
        if (!db.rollback() || schemaSnapshot(db) != beforeFailure)
            fail(QStringLiteral("调用方回滚未恢复失败建表前的结构"));
        db.close();
        for (const auto& test : cases) {
            QString error;
            if (test.create(db, &error) || !error.contains(QStringLiteral("未打开")))
                fail("未打开数据库建表错误未正确返回：" + test.table);
        }
    }
    QSqlDatabase::removeDatabase(connection);
}

void verifyProtectionDefinitions(const QString &schemaPath)
{
    const QString connection=QStringLiteral("schema_protection_definitions");
    {
        auto db=QSqlDatabase::addDatabase("QSQLITE",connection);db.setDatabaseName(":memory:");
        if(!db.open() || !executeSchemaFile(db,schemaPath)){fail(QStringLiteral("保护定义测试初始化失败"));return;}
        // 无事件时外键不足以保护主键；禁用外键以单独验证身份冻结触发器。
        QSqlQuery identity(db);
        if(!identity.exec("PRAGMA foreign_keys=OFF") || !identity.exec("INSERT INTO project(id,name) VALUES(1,'identity-test')")
            || !identity.exec("INSERT INTO master_station_point_match_run(id,project_id,task_id,operator_name,basis_json) VALUES(99,1,'empty-task','operator','{}')")
            || !identity.exec("INSERT INTO master_simulation_run(id,project_id,state,started_at,operator_name,channel,endpoint,points_json,files_json,validation_json,channels_json,comparison_window_ms,yc_tolerance_pct) VALUES(99,1,'RUNNING','2026-10-13T10:00:00Z','operator',0,'endpoint','[]','[]','[]','[]',1000,0)"))
            fail(QStringLiteral("空批次身份测试初始化失败"));
        if(identity.exec("UPDATE master_station_point_match_run SET id=100 WHERE id=99")
            ||identity.exec("UPDATE master_simulation_run SET id=100 WHERE id=99")
            ||identity.exec("UPDATE master_simulation_run SET project_id=2 WHERE id=99"))
            fail(QStringLiteral("没有事件的空批次身份未冻结"));
        identity.exec("PRAGMA foreign_keys=ON");
        using Check=std::function<bool(const QSqlDatabase&,QString*)>;
        struct Guard{QString name,table,operation;Check validate,create;};
        QVector<Guard> guards;
        for(const auto &operation:{QString("update"),QString("delete")}){
            guards.append({"point_acceptance_no_"+operation,"point_acceptance_record",operation,MappingStore::validateProtection,createTables<MappingStore>});
            guards.append({"station_yx_batch_no_"+operation,"station_yx_batch",operation,YxBatchStore::validateProtection,createTables<YxBatchStore>});
            guards.append({"station_yx_strategy_no_"+operation,"station_yx_strategy",operation,YxStrategyStore::validateProtection,createTables<YxStrategyStore>});
            guards.append({"master_simulation_event_no_"+operation,"master_simulation_event",operation,PreAcceptanceStore::validateProtection,createTables<PreAcceptanceStore>});
            guards.append({"master_simulation_confirmation_no_"+operation,"master_simulation_confirmation",operation,PreAcceptanceStore::validateProtection,createTables<PreAcceptanceStore>});
            guards.append({"sequence_forwarding_attempt_no_"+operation,"sequence_forwarding_attempt",operation,SequenceForwardingStore::validateSchema,createTables<SequenceForwardingStore>});
        }
        guards.append({"master_simulation_basis_immutable","master_simulation_run","update",PreAcceptanceStore::validateProtection,createTables<PreAcceptanceStore>});
        guards.append({"sequence_forwarding_run_basis_immutable","sequence_forwarding_run","update",SequenceForwardingStore::validateSchema,createTables<SequenceForwardingStore>});
        guards.append({"sequence_forwarding_run_audit_no_delete","sequence_forwarding_run","delete",SequenceForwardingStore::validateSchema,createTables<SequenceForwardingStore>});
        for(const auto &guard:guards){
            QString error;if(!guard.validate(db,&error)){fail(guard.name+" 正常保护定义被拒绝："+error);continue;}
            QSqlQuery query(db);query.prepare("SELECT sql FROM sqlite_master WHERE type='trigger' AND name=?");query.addBindValue(guard.name);
            if(!query.exec() || !query.next()){fail(guard.name+" 原定义读取失败");continue;}const QString original=query.value(0).toString();query.finish();
            if(!query.exec("DROP TRIGGER "+guard.name) || !query.exec("CREATE TRIGGER "+guard.name+" BEFORE "+guard.operation+" ON "+guard.table+" BEGIN SELECT 1; END")){fail(guard.name+" 篡改测试初始化失败");continue;}
            if(guard.validate(db,&error) || error.isEmpty() || guard.create(db,&error) || error.isEmpty())fail(guard.name+" 同名空触发器未拒绝");
            if(!query.exec("DROP TRIGGER "+guard.name) || !query.exec(original))fail(guard.name+" 原定义恢复失败");
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(connection);
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication application(argc, argv);
    QTemporaryDir directory;
    if (!directory.isValid()) {
        fail(QStringLiteral("无法创建临时目录"));
        return 1;
    }

    const QString databaseDirectory = QString::fromUtf8(PMG_DATABASE_DIR);
    const QString documentationPath = databaseDirectory + QStringLiteral("/数据库设计.md");
    std::fprintf(stderr, "schema contract: config reference\n");
    const auto expectedConfig = createReferenceSchema(
        QStringLiteral("schema_reference_config"),
        directory.filePath(QStringLiteral("reference-config.db")),
        databaseDirectory + QStringLiteral("/configschema.sql"), documentationPath);
    std::fprintf(stderr, "schema contract: config runtime\n");
    const auto actualConfig = createRuntimeConfigSchema(
        QStringLiteral("schema_runtime_config"),
        directory.filePath(QStringLiteral("runtime-config.db")));
    compareSchemas(QStringLiteral("config.db"), expectedConfig, actualConfig);

    std::fprintf(stderr, "schema contract: project reference\n");
    const auto expectedProject = createReferenceSchema(
        QStringLiteral("schema_reference_project"),
        directory.filePath(QStringLiteral("reference-project.db")),
        databaseDirectory + QStringLiteral("/projectschema.sql"), documentationPath);
    std::fprintf(stderr, "schema contract: project runtime\n");
    const auto actualProject = createRuntimeProjectSchema(
        QStringLiteral("schema_runtime_project"),
        directory.filePath(QStringLiteral("runtime-project.db")));
    compareSchemas(QStringLiteral("project.db"), expectedProject, actualProject);

    verifyNonMigratingCreation(directory.path(), databaseDirectory + QStringLiteral("/projectschema.sql"));
    verifyProtectionDefinitions(databaseDirectory + QStringLiteral("/projectschema.sql"));

    std::printf("schema contract: %d failures\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
