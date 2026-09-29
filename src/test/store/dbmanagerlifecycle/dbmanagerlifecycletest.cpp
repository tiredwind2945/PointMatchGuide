// 回归：关闭/重开工程、失败初始化和 QApplication 之前的数据库清理。
#include "store/facade/dbmanager.h"

#include <QCoreApplication>
#include <QFile>
#include <QScopeGuard>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <cstdio>

namespace {
int failures = 0;
int connectionWarnings = 0;

void check(bool ok, const char *message)
{
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        ++failures;
    }
}

void messageHandler(QtMsgType, const QMessageLogContext &, const QString &message)
{
    // removeDatabase 在 Store 仍持有副本时会发出警告，不能只检查连接名消失。
    if (message.contains(QStringLiteral("still in use"))
        || message.contains(QStringLiteral("duplicate connection name")))
        ++connectionWarnings;
    std::fprintf(stderr, "%s\n", message.toLocal8Bit().constData());
}
}

int main(int argc, char **argv)
{
    {
        QCoreApplication app(argc, argv);
        const auto previousHandler = qInstallMessageHandler(messageHandler);
        const auto restoreHandler = qScopeGuard([previousHandler] {
            qInstallMessageHandler(previousHandler);
        });
        QTemporaryDir directory;
        check(directory.isValid(), "temporary directory");
        if (!directory.isValid())
            return 1;

        auto &manager = DBManager::instance();
        {
            // 与 App 相同的清理顺序；作用域返回后仍有 QCoreApplication。
            const auto cleanup = qScopeGuard([&manager] {
                manager.closeProject();
                manager.closeConfig();
            });
            manager.closeProject();
            manager.closeConfig();
            check(!manager.initConfig(directory.filePath("missing/config.db")),
                  "invalid config path fails");
            manager.closeConfig();
            check(!QSqlDatabase::contains("config_conn"), "failed config released");
            const QString configPath = directory.filePath("config.db");
            check(manager.initConfig(configPath), "config opens");
            using Permission = DBManager::UserPermission;
            check(!manager.canCurrentUser(Permission::ManageUsers),
                  "startup identity cannot manage accounts");
#if POINTMATCH_ENABLE_TEST_SECURITY
            check(manager.currentUsername().isEmpty()
                      && !manager.canCurrentUser(Permission::Operate)
                      && !manager.canCurrentUser(Permission::SignReport),
                  "security mode requires login before operations and reports");
#else
            check(manager.currentUsername() == QStringLiteral("本地操作员")
                      && manager.currentUserId() == 0
                      && manager.canCurrentUser(Permission::Operate)
                      && manager.canCurrentUser(Permission::SignReport),
                  "daily mode provides local identity and password-free operations");
            check(manager.recordSecurityAudit("LOCAL_OPERATION", "test", "", "SUCCESS"),
                  "local identity can be recorded in audit without a database account");
#endif
            check(!manager.login("admin", "wrong") && !manager.login("", ""),
                  "account validation still rejects invalid and empty credentials");
            check(!manager.reauthenticateCurrentUser("admin123"),
                  "local or absent identity is not an authenticated account");
            UserInfo admin;
            check(manager.login("admin", "admin123", &admin), "config Store usable");
            check(admin.mustChangePassword && manager.canCurrentUser(Permission::ManageUsers)
                      && manager.canCurrentUser(Permission::Operate)
                      && manager.canCurrentUser(Permission::SignReport),
                  "administrator retains permissions and initial password requirement");
            check(manager.reauthenticateCurrentUser("admin123")
                      && !manager.reauthenticateCurrentUser("wrong"),
                  "password reauthentication retains credential checks");
            check(manager.addUser("reader", "ReaderPass2026", QStringLiteral("只读用户")),
                  "create read-only account");
            check(manager.login("reader", "ReaderPass2026"), "read-only account login");
            check(!manager.canCurrentUser(Permission::ManageUsers),
                  "read-only account cannot manage users");
#if POINTMATCH_ENABLE_TEST_SECURITY
            check(!manager.canCurrentUser(Permission::Operate)
                      && !manager.canCurrentUser(Permission::SignReport),
                  "security mode enforces read-only role");
#else
            check(manager.canCurrentUser(Permission::Operate)
                      && manager.canCurrentUser(Permission::SignReport),
                  "daily operation permissions do not depend on account role");
#endif
            manager.closeConfig();
            manager.closeConfig();
            check(manager.currentUsername().isEmpty()
                      && !manager.canCurrentUser(Permission::Operate)
                      && !manager.canCurrentUser(Permission::SignReport),
                  "closed configuration clears identity and operation permissions");
            check(manager.initConfig(configPath), "config reopens after repeated close");

            manager.closeConfig();
            const QString legacyConfigPath = directory.filePath("legacy-config.db");
            const QString legacyConnectionName = QStringLiteral("legacy_config_seed");
            {
                QSqlDatabase legacyDatabase = QSqlDatabase::addDatabase(
                    QStringLiteral("QSQLITE"), legacyConnectionName);
                legacyDatabase.setDatabaseName(legacyConfigPath);
                check(legacyDatabase.open(), "open legacy config database");
                QSqlQuery legacy(legacyDatabase);
                check(legacy.exec(QStringLiteral(
                          "CREATE TABLE users ("
                          "id INTEGER PRIMARY KEY AUTOINCREMENT, "
                          "username TEXT NOT NULL UNIQUE, password TEXT NOT NULL, "
                          "role TEXT NOT NULL DEFAULT 'operator', "
                          "enable INTEGER NOT NULL DEFAULT 1, "
                          "last_login_time DATETIME, "
                          "created_at DATETIME DEFAULT CURRENT_TIMESTAMP)")),
                      "create incompatible legacy user table");
                check(legacy.exec(QStringLiteral(
                          "INSERT INTO users (username, password, role) "
                          "VALUES ('legacy', 'plaintext', 'operator')")),
                      "seed legacy plaintext user");
                legacyDatabase.close();
            }
            QSqlDatabase::removeDatabase(legacyConnectionName);
            check(manager.initConfig(legacyConfigPath),
                  "incompatible config is replaced with current schema");
            check(manager.getAllUsers().size() == 1
                      && manager.login(QStringLiteral("admin"), QStringLiteral("admin123")),
                  "replacement config seeds initial administrator");
            QSqlQuery currentSchema(QSqlDatabase::database(QStringLiteral("config_conn")));
            check(currentSchema.exec(QStringLiteral("PRAGMA table_info(users)")),
                  "replacement user schema is readable");
            bool hasPasswordHash = false;
            bool hasPlaintextPassword = false;
            while (currentSchema.next()) {
                const QString column = currentSchema.value(1).toString();
                hasPasswordHash = hasPasswordHash || column == QStringLiteral("password_hash");
                hasPlaintextPassword = hasPlaintextPassword || column == QStringLiteral("password");
            }
            check(hasPasswordHash && !hasPlaintextPassword,
                  "legacy plaintext user table is discarded");

            check(!manager.openProject(directory.filePath("absent")),
                  "missing project fails");
            manager.closeProject();

            QTemporaryDir invalidProjectDirectory;
            check(invalidProjectDirectory.isValid(), "invalid project directory");
            const QString invalidConnectionName = QStringLiteral("invalid_project_seed");
            {
                QSqlDatabase invalidDatabase = QSqlDatabase::addDatabase(
                    QStringLiteral("QSQLITE"), invalidConnectionName);
                invalidDatabase.setDatabaseName(
                    invalidProjectDirectory.filePath(QStringLiteral("project.db")));
                check(invalidDatabase.open(), "open invalid project seed database");
                QSqlQuery seed(invalidDatabase);
                check(seed.exec(QStringLiteral(
                          "CREATE TABLE project ("
                          "id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL, "
                          "description TEXT, point_match_mode TEXT NOT NULL DEFAULT "
                          "'station_remote_check', created_at DATETIME DEFAULT CURRENT_TIMESTAMP)")),
                      "create legacy project table without singleton constraint");
                check(seed.exec(QStringLiteral(
                          "INSERT INTO project (name) VALUES ('first'), ('second')")),
                      "seed multiple project records");
                invalidDatabase.close();
            }
            QSqlDatabase::removeDatabase(invalidConnectionName);
            check(!manager.openProject(invalidProjectDirectory.path()),
                  "project database with multiple records is rejected");
            check(!manager.isProjectOpen() && !QSqlDatabase::contains("project_conn"),
                  "rejected project connection is fully released");

            {
                QFile project(directory.filePath("project.db"));
                check(project.open(QIODevice::WriteOnly), "create empty project");
            }
            for (int iteration = 0; iteration < 3; ++iteration) {
                check(manager.openProject(directory.path()), "project reopens");
                check(manager.ensureProject("lifecycle", "", "station_remote_check") > 0,
                      "project Store usable after reopen");
                PointMatchConfig invalidConfig;
                check(!manager.savePointMatchConfig(999999, invalidConfig),
                      "point-match config rejects an unknown project");
                manager.closeProject();
                manager.closeProject();
                check(!manager.isProjectOpen() && manager.currentProjectId() == 0,
                      "closed project state reset");
                check(!QSqlDatabase::contains("project_conn"), "project connection removed");
            }
            // 留下两个打开的连接，验证退出守卫释放各 Store，而不是只测试手动关闭。
            check(manager.openProject(directory.path()), "project open at shutdown");
        }
        check(!QSqlDatabase::contains("config_conn")
                  && !QSqlDatabase::contains("project_conn"), "scope cleanup removed both connections");
        check(connectionWarnings == 0, "no live-handle or duplicate-connection warnings");
    }
    // 模拟 main 返回后的静态单例析构：Qt 全局设施已清理，重复 close 必须为空操作。
    DBManager::instance().closeProject();
    DBManager::instance().closeConfig();
    std::printf("database lifecycle: %d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
