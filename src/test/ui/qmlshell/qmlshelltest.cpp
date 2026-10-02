#include <QStandardPaths>
#include "ui/qml/workflowstate.h"
#include "ui/qml/filecontentstate.h"
#include "pointmatch/common/core/projectmode.h"
#include "ui/widgets/quickwindowchrome.h"
#include "ui/qml/importpagestate.h"
#include "store/metadata/projectstore.h"
#include "store/pointdata/pointtablestore.h"
#include "store/pointdata/iedstore.h"
#include "store/pointdata/mappingstore.h"
#include "ui/context/workflowprerequisites.h"
#include "pointmatch/stationremotecheck/store/backendverificationstore.h"
#include "store/configuration/pointmatchconfigstore.h"
#include "store/configuration/channelconfigstore.h"
#include <QLockFile>
#include <QSqlQuery>
#include <QSqlError>
#include <QTemporaryDir>
#include <QUuid>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QtTest>

class QmlShellTest : public QObject
{
    Q_OBJECT
    static bool createProject(const QString &directory, const QString &name = QStringLiteral("测试站"), bool scd = false, bool mapped = false)
    {
        const QString connection = QUuid::createUuid().toString();
        bool ok = false;
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
            db.setDatabaseName(directory + QStringLiteral("/project.db"));
            if (db.open()) {
                ProjectStore projects;
                projects.setDatabase(db);
                projects.createTables();
                PointTableStore points;
                points.setDatabase(db);
                points.createTables();
                IedStore ieds;
                ieds.setDatabase(db);
                ieds.createTables();
                BackendVerificationStore backend; backend.setDatabase(db); backend.createTables();
                PointMatchConfigStore config; config.setDatabase(db); config.createTables();
                ChannelConfigStore channels; channels.setDatabase(db); channels.createTables();
                MappingStore mappings; mappings.setDatabase(db); mappings.createTables();
                QSqlQuery query(db);
                query.prepare(QStringLiteral("INSERT INTO project(id,name) VALUES(1,?)"));
                query.addBindValue(name);
                ok = query.exec()
                    && projects.saveProjectFile(2, QStringLiteral("1"), QStringLiteral("旧.rcd"), QStringLiteral("/old.rcd")) > 0
                    && projects.saveProjectFile(2, QStringLiteral("2"), QStringLiteral("当前.rcd"), QStringLiteral("/current.rcd")) > 0
                    && query.exec(QStringLiteral("INSERT INTO rcd_point(project_id,order_index,point_no,point_type) VALUES(1,1,1,1),(1,2,2,1),(1,1,3,2)"));
                if (!ok) qWarning() << query.lastError();
                if (ok && scd) {
                    ok = projects.saveProjectFile(1, QStringLiteral("1"), QStringLiteral("station.scd"), QStringLiteral("/station.scd")) > 0;
                }
                if (ok && mapped) {
                    const int ied = ieds.saveIED("IED", "", "", "S1", "127.0.0.1");
                    const int point = ieds.saveScdPoint(1, ied, "signal", "", 1, "ST", "LD0", "GGIO", "1", "Ind", "stVal", "IEDLD0/GGIO1$ST$Ind$stVal", "IED");
                    ok = ok && mappings.savePointMapping(1, point, 1, 0, 0, 1, "AUTO") > 0;
                    ok = ok && query.exec("UPDATE rcd_point SET name='signal',reference='IEDLD0/GGIO1$ST$Ind$stVal' WHERE id=1");
                }
            }
        }
        QSqlDatabase::removeDatabase(connection);
        return ok;
    }
    static QByteArray cimeContent()
    {
        return "<Substation::SB>\n# 1 station Station /Station\n</Substation::SB>\n"
               "<FesYX::SB>\n# 1 signal unused station unused Alarm 1 0\n</FesYX::SB>\n"
               "<FesYC::SB>\n# 1 measurement unused station unused Voltage 1 0\n</FesYC::SB>\n";
    }
    static bool writeFile(const QString &path, const QByteArray &data)
    {
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
    }
    static QVariantMap currentCime(const ProjectImportOverview &overview)
    {
        for (const auto &file : overview.files)
            if (file.value(QStringLiteral("file_type")).toInt() == 3) return file;
        return {};
    }
    static bool executeSql(const QString &directory, const QString &sql)
    {
        const QString connection = QUuid::createUuid().toString();
        bool ok = false;
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
            db.setDatabaseName(directory + QStringLiteral("/project.db"));
            if (db.open()) {
                QSqlQuery query(db);
                ok = query.exec(sql);
            }
        }
        QSqlDatabase::removeDatabase(connection);
        return ok;
    }
private slots:
    void initTestCase() { QStandardPaths::setTestModeEnabled(true); QQuickStyle::setStyle(QStringLiteral("Basic")); }
    void navigationContract()
    {
        WorkflowState state;
        QSignalSpy changed(&state, &WorkflowState::currentPageChanged);
        QCOMPARE(state.currentPage(), 0);
        QCOMPARE(state.pages().size(), 5);
        state.setCurrentPage(4);
        QCOMPARE(state.currentPage(), 0);
        WorkflowPrerequisites prerequisites;
        prerequisites.hasProject = true;
        prerequisites.mode = ProjectMode::kStationRemoteCheck;
        prerequisites.fileTypes = {1, 2};
        prerequisites.simulationAvailable = true;
        prerequisites.reportAvailable = true;
        state.setNavigation(prerequisites.navigation());
        for (int page = 1; page < 5; ++page) {
            state.setCurrentPage(page);
            QCOMPARE(state.currentTitle(), state.pages().at(page));
        }
        QCOMPARE(changed.size(), 4);
        state.setCurrentPage(4);
        state.setCurrentPage(-1);
        state.setCurrentPage(5);
        QCOMPARE(state.currentPage(), 4);
        QCOMPARE(changed.size(), 4);
        state.setNavigation({});
        QCOMPARE(state.currentPage(), 4);
        auto invalid = prerequisites.navigation();
        invalid[0] = QVariantMap{{"available", false}};
        state.setNavigation(invalid);
        QCOMPARE(state.currentPage(), 4);
        prerequisites.reportAvailable = false;
        state.setNavigation(prerequisites.navigation());
        QCOMPARE(state.currentPage(), 0);
        QCOMPARE(changed.size(), 5);
        state.setCurrentPage(4);
        QCOMPARE(state.currentPage(), 0);
    }
    void themeContract()
    {
        WorkflowState state;
        QSignalSpy changed(&state, &WorkflowState::themeChanged);
        for (int theme : {1, 2, 0}) {
            state.setTheme(theme);
            QCOMPARE(state.theme(), theme);
        }
        state.setTheme(0);
        state.setTheme(-1);
        state.setTheme(3);
        QCOMPARE(state.theme(), 0);
        QCOMPARE(changed.size(), 3);
    }
    void themeMenuMatchesAppearance()
    {
        WorkflowState state;
        ImportPageState imports;
        QTemporaryDir directory;
        QVERIFY(createProject(directory.path(), QStringLiteral("主题测试站"), true));
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{QStringLiteral("workflow"), QVariant::fromValue(&state)},
                                     {QStringLiteral("imports"), QVariant::fromValue(&imports)}});
        engine.load(QUrl(QStringLiteral("qrc:/qml/workflowshell.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        imports.openProject(QUrl::fromLocalFile(directory.path()));
        QTRY_VERIFY(!imports.busy());
        QVERIFY(imports.hasProject());
        const QStringList names{QStringLiteral("标准主题"), QStringLiteral("浅色主题"), QStringLiteral("深色主题")};
        auto *menu = window->findChild<QObject *>(QStringLiteral("menu_theme"));
        QVERIFY(menu);
        QList<QColor> backgrounds;
        for (int theme = 0; theme < names.size(); ++theme) {
            QQuickItem *item = nullptr;
            // Menu delegates are reparented into the popup visual tree.
            QVERIFY(QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem *, item), Q_ARG(int, theme)));
            QVERIFY(item);
            QCOMPARE(item->objectName(), QStringLiteral("act_theme_%1").arg(theme));
            QCOMPARE(item->property("text").toString(), names.at(theme));
            QVERIFY(QMetaObject::invokeMethod(item, "triggered"));
            QTRY_COMPARE(state.theme(), theme);
            QTRY_VERIFY(item->property("checked").toBool());
            QCOMPARE(window->property("standard").toBool(), theme == 0);
            QCOMPARE(window->property("dark").toBool(), theme != 1);
            QVERIFY(!backgrounds.contains(window->color()));
            backgrounds.append(window->color());
            const QString captureDirectory = qEnvironmentVariable("PMG_QML_THEME_CAPTURE_DIR");
            if (!captureDirectory.isEmpty()) {
                QTest::qWait(100);
                QVERIFY(window->grabWindow().save(captureDirectory + QStringLiteral("/theme%1.png").arg(theme)));
            }
        }
        QCOMPARE(warnings.size(), 0);
    }
    void readOnlyProjectOverview()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QVERIFY(createProject(directory.path()));
        QFile database(directory.filePath(QStringLiteral("project.db")));
        QVERIFY(database.open(QIODevice::ReadOnly));
        const auto before = database.readAll();
        database.close();
        const auto connections = QSqlDatabase::connectionNames();
        const auto result = ProjectOverviewReader::read(directory.path());
        QVERIFY2(result.isValid(), qPrintable(result.error));
        QCOMPARE(result.name, QStringLiteral("测试站"));
        QCOMPARE(result.files.size(), 1);
        QCOMPARE(result.files.first().value(QStringLiteral("version")).toString(), QStringLiteral("2"));
        QCOMPARE(result.counts.value(2).value(QStringLiteral("遥信")), 2);
        QCOMPARE(result.counts.value(2).value(QStringLiteral("遥测")), 1);
        QCOMPARE(QSqlDatabase::connectionNames(), connections);
        QVERIFY(database.open(QIODevice::ReadOnly));
        QCOMPARE(database.readAll(), before);
    }
    void invalidProject_data()
    {
        QTest::addColumn<QString>("mutation");
        QTest::newRow("empty-project") << QStringLiteral("DELETE FROM project");
        QTest::newRow("missing-files-table") << QStringLiteral("DROP TABLE project_file");
        QTest::newRow("missing-points-table") << QStringLiteral("DROP TABLE rcd_point");
        QTest::newRow("duplicate-current-file") << QStringLiteral("UPDATE project_file SET is_current=1");
    }
    void invalidProject()
    {
        QFETCH(QString, mutation);
        QTemporaryDir directory;
        QVERIFY(createProject(directory.path()));
        QVERIFY(executeSql(directory.path(), mutation));
        const auto result = ProjectOverviewReader::read(directory.path());
        QVERIFY(!result.isValid());
        QVERIFY(!result.error.isEmpty());
    }
    void missingAndCorruptDatabase()
    {
        QTemporaryDir directory;
        QVERIFY(!ProjectOverviewReader::read(directory.path()).isValid());
        QVERIFY(!QFile::exists(directory.filePath(QStringLiteral("project.db"))));
        QFile corrupt(directory.filePath(QStringLiteral("project.db")));
        QVERIFY(corrupt.open(QIODevice::WriteOnly));
        corrupt.write("not a database");
        corrupt.close();
        QVERIFY(!ProjectOverviewReader::read(directory.path()).isValid());
        QVERIFY(!ProjectOverviewReader::read(QString()).isValid());
    }
    void projectWithoutImportsAndMultipleProjects()
    {
        QTemporaryDir directory;
        QVERIFY(createProject(directory.path()));
        QVERIFY(executeSql(directory.path(), QStringLiteral("DELETE FROM project_file")));
        const auto empty = ProjectOverviewReader::read(directory.path());
        QVERIFY2(empty.isValid(), qPrintable(empty.error));
        QVERIFY(empty.files.isEmpty());
        // A malformed external database can lack the single-project CHECK constraint.
        QVERIFY(executeSql(directory.path(), QStringLiteral("PRAGMA foreign_keys=OFF")));
        QVERIFY(executeSql(directory.path(), QStringLiteral("DROP TABLE project")));
        QVERIFY(executeSql(directory.path(), QStringLiteral("CREATE TABLE project(id INTEGER,name TEXT,point_match_mode TEXT)")));
        QVERIFY(executeSql(directory.path(), QStringLiteral("INSERT INTO project VALUES(1,'one','station_remote_check'),(2,'two','station_remote_check')")));
        const auto multiple = ProjectOverviewReader::read(directory.path());
        QVERIFY(!multiple.isValid());
        QVERIFY(!multiple.error.isEmpty());
    }
    void projectSessionLifecycle()
    {
        QTemporaryDir first;
        QTemporaryDir second;
        QTemporaryDir missing;
        QVERIFY(createProject(first.path()));
        QVERIFY(createProject(second.path(), QStringLiteral("第二站")));
        ImportPageState state;
        QCOMPARE(state.files().size(), 4);
        for (const auto &file : state.files())
            QVERIFY(file.toMap().value(QStringLiteral("counts")).toMap().isEmpty());
        state.openProject(QUrl::fromLocalFile(first.path()));
        QVERIFY(state.busy());
        QTRY_VERIFY(!state.busy());
        QVERIFY(state.hasProject());
        QCOMPARE(state.files().at(1).toMap().value(QStringLiteral("fileName")).toString(), QStringLiteral("当前.rcd"));
        const auto counts = state.files().at(1).toMap().value(QStringLiteral("counts")).toMap();
        QCOMPARE(counts.value(QStringLiteral("遥信")).toInt(), 2);
        QCOMPARE(counts.value(QStringLiteral("遥测")).toInt(), 1);
        QCOMPARE(counts.value(QStringLiteral("遥控")).toInt(), 0);
        QCOMPARE(counts.value(QStringLiteral("遥调")).toInt(), 0);
        state.openProject(QUrl::fromLocalFile(missing.path()));
        QTRY_VERIFY(!state.busy());
        QVERIFY(!state.error().isEmpty());
        QCOMPARE(state.projectName(), QStringLiteral("测试站"));
        QCOMPARE(state.files().at(1).toMap().value(QStringLiteral("counts")).toMap(), counts);
        state.openProject(QUrl(QStringLiteral("https://example.com/project")));
        QVERIFY(!state.busy());
        QCOMPARE(state.projectName(), QStringLiteral("测试站"));
        state.openProject(QUrl::fromLocalFile(second.path()));
        QTRY_VERIFY(!state.busy());
        QCOMPARE(state.projectName(), QStringLiteral("第二站"));
        QVERIFY(state.error().isEmpty());
        state.refresh();
        state.closeProject();
        QTRY_VERIFY(!state.busy());
        QVERIFY(!state.hasProject());
        QVERIFY(!state.files().at(1).toMap().value(QStringLiteral("loaded")).toBool());
        QVERIFY(state.files().at(1).toMap().value(QStringLiteral("counts")).toMap().isEmpty());
        state.openProject(QUrl::fromLocalFile(first.path()));
        QTRY_VERIFY(!state.busy());
        QCOMPARE(state.projectName(), QStringLiteral("测试站"));
        const auto connections = QSqlDatabase::connectionNames();
        {
            ImportPageState closing;
            closing.openProject(QUrl::fromLocalFile(second.path()));
        }
        QCOMPARE(QSqlDatabase::connectionNames(), connections);
    }
    void cimeImportCommitAndReplace()
    {
        QTemporaryDir directory;
        QTemporaryDir source;
        QVERIFY(createProject(directory.path(), QStringLiteral("测试站"), true));
        const QString path = source.filePath(QStringLiteral("points.e"));
        QVERIFY(writeFile(path, cimeContent()));
        const auto first = CimeImportTask::run(directory.path(), path);
        QVERIFY2(first.committed, qPrintable(first.error));
        QCOMPARE(first.saved, 2);
        const auto overview = ProjectOverviewReader::read(directory.path());
        QVERIFY(overview.isValid());
        QCOMPARE(overview.counts.value(3).value(QStringLiteral("遥信")), 1);
        QCOMPARE(overview.counts.value(3).value(QStringLiteral("遥测")), 1);
        const auto firstFile = currentCime(overview);
        QCOMPARE(firstFile.value(QStringLiteral("version")).toString(), QStringLiteral("1"));
        QFile snapshot(firstFile.value(QStringLiteral("file_path")).toString());
        QVERIFY(snapshot.open(QIODevice::ReadOnly));
        QCOMPARE(snapshot.readAll(), cimeContent());
        snapshot.close();
        const auto second = CimeImportTask::run(directory.path(), path);
        QVERIFY2(second.committed, qPrintable(second.error));
        const auto replacement = ProjectOverviewReader::read(directory.path());
        QCOMPARE(currentCime(replacement).value(QStringLiteral("version")).toString(), QStringLiteral("2"));
        QCOMPARE(replacement.counts.value(3), overview.counts.value(3));
        QVERIFY(QFile::exists(snapshot.fileName()));
        QCOMPARE(QDir(directory.filePath(QStringLiteral("files/cime"))).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size(), 2);
    }
    void cimeImportRollback_data()
    {
        QTest::addColumn<QString>("failure");
        QTest::newRow("invalid-content") << QStringLiteral("invalid");
        QTest::newRow("no-points") << QStringLiteral("empty");
        QTest::newRow("write-error") << QStringLiteral("points");
        QTest::newRow("registration-error") << QStringLiteral("registration");
        QTest::newRow("missing-source") << QStringLiteral("missing");
    }
    void cimeImportRollback()
    {
        QFETCH(QString, failure);
        QTemporaryDir directory;
        QTemporaryDir source;
        QVERIFY(createProject(directory.path(), QStringLiteral("测试站"), true));
        const QString path = source.filePath(QStringLiteral("points.e"));
        QVERIFY(writeFile(path, cimeContent()));
        QVERIFY(CimeImportTask::run(directory.path(), path).committed);
        const auto original = ProjectOverviewReader::read(directory.path());
        if (failure == QStringLiteral("invalid")) QVERIFY(writeFile(path, "invalid data"));
        if (failure == QStringLiteral("empty")) QVERIFY(writeFile(path, "<Substation::SB>\n# 1 station Station /Station\n</Substation::SB>\n"));
        if (failure == QStringLiteral("missing")) QVERIFY(QFile::remove(path));
        if (failure == QStringLiteral("points"))
            QVERIFY(executeSql(directory.path(), QStringLiteral("CREATE TRIGGER fail_write BEFORE INSERT ON cime_records BEGIN SELECT RAISE(ABORT,'injected write failure'); END")));
        if (failure == QStringLiteral("registration"))
            QVERIFY(executeSql(directory.path(), QStringLiteral("CREATE TRIGGER fail_register BEFORE INSERT ON project_file BEGIN SELECT RAISE(ABORT,'injected registration failure'); END")));
        const auto failed = CimeImportTask::run(directory.path(), path);
        QVERIFY(!failed.committed);
        QVERIFY(!failed.error.isEmpty());
        const auto after = ProjectOverviewReader::read(directory.path());
        QCOMPARE(currentCime(after), currentCime(original));
        QCOMPARE(after.counts, original.counts);
        QCOMPARE(QDir(directory.filePath(QStringLiteral("files/cime"))).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size(), 1);
    }
    void cimeImportGuardsAndSession()
    {
        QTemporaryDir directory;
        QTemporaryDir withoutScd;
        QTemporaryDir source;
        QVERIFY(createProject(directory.path(), QStringLiteral("测试站"), true));
        QVERIFY(createProject(withoutScd.path()));
        const QString path = source.filePath(QStringLiteral("points.e"));
        QVERIFY(writeFile(path, cimeContent()));
        QVERIFY(!CimeImportTask::run(withoutScd.path(), path).committed);
        QLockFile lock(directory.filePath(QStringLiteral(".qmlimport.lock")));
        QVERIFY(lock.tryLock(0));
        QVERIFY(!CimeImportTask::run(directory.path(), path).committed);
        lock.unlock();
        ImportPageState state;
        state.importCime(QUrl::fromLocalFile(path));
        QVERIFY(!state.busy());
        QVERIFY(!state.error().isEmpty());
        state.openProject(QUrl::fromLocalFile(directory.path()));
        QTRY_VERIFY(!state.busy());
        QVERIFY(state.canImportCime());
        state.importCime(QUrl::fromLocalFile(path));
        QVERIFY(state.importing());
        state.closeProject();
        state.openProject(QUrl::fromLocalFile(withoutScd.path()));
        state.importCime(QUrl::fromLocalFile(path));
        QCOMPARE(state.projectDirectory(), directory.path());
        QTRY_VERIFY(!state.busy());
        QVERIFY(!state.importing());
        QVERIFY2(state.error().isEmpty(), qPrintable(state.error()));
        QVERIFY(!state.status().isEmpty());
        QVERIFY(state.files().at(3).toMap().value(QStringLiteral("loaded")).toBool());
        QCOMPARE(state.files().at(3).toMap().value(QStringLiteral("version")).toString(), QStringLiteral("1"));
        const auto oldFiles = state.files();
        state.importCime(QUrl::fromLocalFile(source.filePath(QStringLiteral("missing.e"))));
        QTRY_VERIFY(!state.busy());
        QVERIFY(!state.error().isEmpty());
        QCOMPARE(state.files(), oldFiles);
        const auto connections = QSqlDatabase::connectionNames();
        {
            ImportPageState finishing;
            finishing.openProject(QUrl::fromLocalFile(directory.path()));
            QTRY_VERIFY(!finishing.busy());
            finishing.importCime(QUrl::fromLocalFile(path));
            QVERIFY(finishing.importing());
        }
        QCOMPARE(QSqlDatabase::connectionNames(), connections);
        QCOMPARE(currentCime(ProjectOverviewReader::read(directory.path())).value(QStringLiteral("version")).toString(), QStringLiteral("2"));
    }
    void fileContentReaderAndFilters()
    {
        QTemporaryDir directory;
        QVERIFY(createProject(directory.path(), QStringLiteral("点位工程"), true));
        QVERIFY(executeSql(directory.path(), "INSERT INTO ied(id,name) VALUES(1,'IED_A'),(2,'IED_B'),(3,'EMPTY')"));
        QVERIFY(executeSql(directory.path(), "INSERT INTO scd_point(project_id,ied_id,ied_name,point_type,reference,description) VALUES(1,1,'IED_A',1,'IED_A/Alarm.stVal','报警'),(1,2,'IED_B',2,'IED_B/Voltage.mag','电压')"));
        QVERIFY(executeSql(directory.path(), "UPDATE rcd_point SET name='Alarm',reference='IED_A/Alarm.stVal',negative=1 WHERE id=1"));
        QVERIFY(executeSql(directory.path(), "INSERT INTO rcd_merged_member(project_id,rcd_point_id,sequence_no,reference,is_selected) VALUES(1,1,1,'IED_A/member.stVal',1)"));
        QVERIFY(executeSql(directory.path(), "INSERT INTO project_file(file_type,version,file_name,file_path) VALUES(3,'1','model.e','/missing/model.e'),(4,'1','points.xlsx','/missing/points.xlsx')"));
        QVERIFY(executeSql(directory.path(), "INSERT INTO master_point(project_id,master_point_no,name,point_type,ioa,asdu,ratio) VALUES(1,10,'电压',2,100,1,2.5)"));
        QVERIFY(executeSql(directory.path(), "INSERT INTO cime_records(cime_type,mrid,name,path_name,file_md5) VALUES('Substation','station','测试站','/station','hash')"));
        const auto connections = QSqlDatabase::connectionNames();
        const auto scd = FileContentReader::read(directory.path(), 1);
        QVERIFY2(scd.error.isEmpty(), qPrintable(scd.error));
        QCOMPARE(scd.rows.size(), 2); QCOMPARE(scd.ieds.size(), 3);
        QCOMPARE(scd.rows.first().cells.at(2), QStringLiteral("IED_A/Alarm.stVal"));
        FileContentModel model;
        model.replace(scd.rows);
        model.filter(" voltage ", QStringLiteral("遥测"), "IED_B");
        QCOMPARE(model.rowCount(), 1);
        model.filter("Voltage", QStringLiteral("遥信"), "IED_B");
        QCOMPARE(model.rowCount(), 0);
        model.filter("", "", "EMPTY"); QCOMPARE(model.rowCount(), 0);
        model.filter("", "", ""); QCOMPARE(model.rowCount(), 2);
        QVERIFY(!model.data(model.index(99), Qt::UserRole + 1).isValid());
        const auto rcd = FileContentReader::read(directory.path(), 2);
        QVERIFY2(rcd.error.isEmpty(), qPrintable(rcd.error));
        QCOMPARE(rcd.rows.size(), 3);
        QCOMPARE(rcd.rows.first().cells.at(6), QStringLiteral("是"));
        QVERIFY(rcd.rows.first().details.contains("IED_A/member.stVal"));
        const auto master = FileContentReader::read(directory.path(), 4);
        QVERIFY2(master.error.isEmpty(), qPrintable(master.error));
        QCOMPARE(master.rows.size(), 1); QCOMPARE(master.rows.first().cells.at(5), QStringLiteral("2.5"));
        const auto cime = FileContentReader::read(directory.path(), 3);
        QVERIFY2(cime.error.isEmpty(), qPrintable(cime.error));
        QCOMPARE(cime.rows.size(), 1); QCOMPARE(cime.rows.first().type, QStringLiteral("Substation"));
        QVERIFY(executeSql(directory.path(), "DELETE FROM master_point"));
        const auto empty = FileContentReader::read(directory.path(), 4);
        QVERIFY(empty.error.isEmpty()); QVERIFY(empty.rows.isEmpty());
        QVERIFY(!FileContentReader::read(directory.path(), 0).error.isEmpty());
        QVERIFY(!FileContentReader::read(directory.filePath("missing"), 1).error.isEmpty());
        QVERIFY(!QFileInfo::exists(directory.filePath("missing/project.db")));
        QVERIFY(executeSql(directory.path(), "UPDATE project_file SET is_current=0 WHERE file_type=4"));
        QVERIFY(!FileContentReader::read(directory.path(), 4).error.isEmpty());
        QVERIFY(executeSql(directory.path(), "UPDATE project_file SET is_current=1 WHERE file_type=2"));
        QVERIFY(!FileContentReader::read(directory.path(), 2).error.isEmpty());
        QVERIFY(executeSql(directory.path(), "DROP TABLE scd_point"));
        const auto broken = FileContentReader::read(directory.path(), 1);
        QVERIFY(!broken.error.isEmpty()); QVERIFY(broken.rows.isEmpty()); QVERIFY(broken.ieds.isEmpty());
        QCOMPARE(QSqlDatabase::connectionNames(), connections);
    }
    void fileContentRequestLifecycle()
    {
        QTemporaryDir directory;
        QVERIFY(createProject(directory.path(), QStringLiteral("测试站"), true));
        ImportPageState imports;
        auto *content = qobject_cast<FileContentState *>(imports.fileContent());
        QVERIFY(content);
        content->openFile(2); QVERIFY(!content->error().isEmpty());
        imports.openProject(QUrl::fromLocalFile(directory.path()));
        QTRY_VERIFY(!imports.busy()); QVERIFY(imports.hasProject());
        content->openFile(1);
        content->openFile(2);
        QTRY_VERIFY(!content->loading());
        QVERIFY2(content->error().isEmpty(), qPrintable(content->error()));
        QCOMPARE(content->total(), 3);
        QCOMPARE(content->headers().first(), QStringLiteral("点号"));
        content->openFile(2);
        content->clear();
        QTest::qWait(100);
        QVERIFY(!content->loading()); QCOMPARE(content->total(), 0);
        content->openFile(2);
        imports.closeProject();
        QTest::qWait(100);
        QVERIFY(!content->loading()); QCOMPARE(content->total(), 0);
        QVERIFY(content->headers().isEmpty());
    }
    void windowTitleFollowsActiveProject()
    {
        WorkflowState state;
        ImportPageState imports;
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{QStringLiteral("workflow"), QVariant::fromValue(&state)},
                                     {QStringLiteral("imports"), QVariant::fromValue(&imports)}});
        engine.load(QUrl(QStringLiteral("qrc:/qml/workflowshell.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        auto *label = window->findChild<QObject *>(QStringLiteral("lbl_window_title"));
        QVERIFY(label);
        QCOMPARE(window->title(), QStringLiteral("自动对点向导"));
        for (const auto &mode : {ProjectMode::kStationRemoteCheck, ProjectMode::kMasterStationSimulation,
                                ProjectMode::kMasterStationPointMatch, ProjectMode::kSequenceForwarding}) {
            QTemporaryDir directory;
            const QString name = QStringLiteral("工程-") + QString::fromUtf8(mode);
            QVERIFY(createProject(directory.path(), name));
            QVERIFY(executeSql(directory.path(), QStringLiteral("UPDATE project SET point_match_mode='%1'").arg(QString::fromUtf8(mode))));
            imports.openProject(QUrl::fromLocalFile(directory.path()));
            QTRY_VERIFY(!imports.busy());
            QVERIFY(imports.hasProject());
            const QString expected = QStringLiteral("自动对点向导 — %1 【%2】")
                .arg(name, ProjectMode::displayName(QString::fromUtf8(mode)));
            QTRY_COMPARE(window->title(), expected);
            QCOMPARE(label->property("text").toString(), expected);
            // Failed switches must retain the current project's title.
            imports.openProject(QUrl::fromLocalFile(directory.filePath(QStringLiteral("missing"))));
            QTRY_VERIFY(!imports.busy());
            QVERIFY(!imports.error().isEmpty());
            QCOMPARE(window->title(), expected);
        }
        imports.closeProject();
        QTRY_COMPARE(window->title(), QStringLiteral("自动对点向导"));
        QCOMPARE(label->property("text").toString(), window->title());
        QCOMPARE(warnings.size(), 0);
    }
    void qmlBindingsAndLifetime()
    {
        WorkflowState state;
        QTemporaryDir directory;
        QTemporaryDir source;
        const QString cime = source.filePath(QStringLiteral("points.e"));
        QVERIFY(writeFile(cime, cimeContent()));
        QVERIFY(createProject(directory.path(), QStringLiteral("测试站"), true, true));
        for (int cycle = 0; cycle < 2; ++cycle) {
            ImportPageState imports;
            QQmlApplicationEngine engine;
            QSignalSpy warnings(&engine, &QQmlEngine::warnings);
            engine.setInitialProperties({{QStringLiteral("workflow"), QVariant::fromValue(&state)},
                                         {QStringLiteral("imports"), QVariant::fromValue(&imports)}});
            engine.load(QUrl(QStringLiteral("qrc:/qml/workflowshell.qml")));
            QVERIFY(!engine.rootObjects().isEmpty());
            auto *root = engine.rootObjects().first();
            auto *title = root->findChild<QObject *>(QStringLiteral("lbl_page_title"));
            QVERIFY(title);
            auto *window = qobject_cast<QQuickWindow *>(root);
            QVERIFY(window);
            // Repeater delegates belong to the visual tree, not necessarily the QObject tree.
            const auto findItem = [](auto &&self, QQuickItem *item, const QString &name) -> QQuickItem * {
                if (item->objectName() == name)
                    return item;
                for (auto *child : item->childItems()) {
                    if (auto *found = self(self, child, name))
                        return found;
                }
                return nullptr;
            };
            auto *importButton = findItem(findItem, window->contentItem(), QStringLiteral("btn_page_0"));
            QVERIFY(importButton);
            auto *projectManager = root->findChild<QObject *>(QStringLiteral("dlg_project_manager"));
            QVERIFY(projectManager);
            QTRY_VERIFY(projectManager->property("visible").toBool());
            QVERIFY(!importButton->isVisible());
            QVERIFY(window->flags().testFlag(Qt::FramelessWindowHint));
            auto *maximize = findItem(findItem, window->contentItem(), QStringLiteral("btn_window_maximize"));
            auto *minimize = findItem(findItem, window->contentItem(), QStringLiteral("btn_window_minimize"));
            auto *closeControl = findItem(findItem, window->contentItem(), QStringLiteral("btn_window_close"));
            auto *dragArea = findItem(findItem, window->contentItem(), QStringLiteral("area_window_drag"));
            QVERIFY(maximize && minimize && closeControl && dragArea);
            auto *chrome = root->findChild<QuickWindowChrome *>(QStringLiteral("adapter_window_chrome"));
            QVERIFY(chrome);
            QCOMPARE(chrome->maximizeButton(), maximize);
            QCOMPARE(chrome->minimizeButton(), minimize);
            QCOMPARE(chrome->closeButton(), closeControl);
            QVERIFY(chrome->titleBar());
            const auto clickControl = [window](QQuickItem *item) {
                QTest::qWait(50); // Allow layout to follow the window-state transition.
                QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                                  item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
            };
            // A modal startup page must not swallow the window controls.
            clickControl(maximize);
            QTRY_COMPARE(window->visibility(), QWindow::Maximized);
            clickControl(maximize);
            QTRY_COMPARE(window->visibility(), QWindow::Windowed);
            QTest::mouseDClick(window, Qt::LeftButton, Qt::NoModifier,
                              dragArea->mapToScene(QPointF(80, 23)).toPoint());
            QTRY_COMPARE(window->visibility(), QWindow::Maximized);
            clickControl(maximize);
            QTRY_COMPARE(window->visibility(), QWindow::Windowed);
            clickControl(minimize);
            QTRY_COMPARE(window->visibility(), QWindow::Minimized);
            window->showNormal();
            QTRY_COMPARE(window->visibility(), QWindow::Windowed);
            QVERIFY(projectManager->property("visible").toBool());
            clickControl(closeControl);
            QTRY_VERIFY(!window->isVisible());
            window->showNormal();
            QTRY_VERIFY(window->isVisible());
            imports.openProject(QUrl::fromLocalFile(directory.path()));
            QTRY_VERIFY(!imports.busy());
            QVERIFY(imports.hasProject());
            QTRY_VERIFY(!projectManager->property("visible").toBool());
            QTRY_VERIFY(state.canEnter(4));
            state.setCurrentPage(4);
            QTRY_VERIFY(importButton->isVisible() && importButton->isEnabled());
            clickControl(importButton); // Wait for startup-popup/window layout transitions before hit testing.
            QTRY_COMPARE(state.currentPage(), 0);
            imports.openProject(QUrl::fromLocalFile(directory.path()));
            QTRY_VERIFY(!imports.busy());
            QVERIFY(imports.hasProject());
            QCoreApplication::processEvents();
            state.setCurrentPage(2);
            auto *channelCombo = findItem(findItem, window->contentItem(), QStringLiteral("cmb_network_active"));
            QVERIFY(channelCombo);
            auto *channelPopup = channelCombo->property("popup").value<QObject *>();
            QVERIFY(channelPopup);
            QVERIFY(QMetaObject::invokeMethod(channelPopup, "open"));
            QTRY_VERIFY(channelPopup->property("visible").toBool());
            QCoreApplication::processEvents();
            QVERIFY(QMetaObject::invokeMethod(channelPopup, "close"));
            state.setCurrentPage(0);
            auto *detailsButton = findItem(findItem, window->contentItem(), QStringLiteral("btn_file_details_1"));
            QVERIFY(detailsButton);
            QVERIFY(detailsButton->isEnabled());
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                              detailsButton->mapToScene(QPointF(detailsButton->width() / 2,
                                                                detailsButton->height() / 2)).toPoint());
            auto *dialog = root->findChild<QObject *>(QStringLiteral("dlg_import_file"));
            QVERIFY(dialog);
            QTRY_VERIFY(dialog->property("visible").toBool());
            auto *path = dialog->findChild<QObject *>(QStringLiteral("txt_import_file_path"));
            QVERIFY(path);
            QCOMPARE(path->property("text").toString(), QStringLiteral("/current.rcd"));
            auto *content = qobject_cast<FileContentState *>(imports.fileContent());
            QVERIFY(content);
            QTRY_VERIFY(!content->loading());
            QVERIFY2(content->error().isEmpty(), qPrintable(content->error()));
            QCOMPARE(content->total(), 3);
            auto *pointsView = findItem(findItem, window->contentItem(), QStringLiteral("lsv_file_content_points"));
            QVERIFY(pointsView);
            QTRY_COMPARE(pointsView->property("count").toInt(), 3);
            auto *searchField = dialog->findChild<QObject *>(QStringLiteral("le_file_content_search"));
            QVERIFY(searchField);
            searchField->setProperty("text", "no-such-point");
            QTRY_COMPARE(pointsView->property("count").toInt(), 0);
            searchField->setProperty("text", "");
            QTRY_COMPARE(pointsView->property("count").toInt(), 3);
            if (cycle == 0 && qEnvironmentVariableIsSet("PMG_QML_CONTENT_CAPTURE")) {
                QTest::qWait(100);
                QVERIFY(window->grabWindow().save(qEnvironmentVariable("PMG_QML_CONTENT_CAPTURE")));
            }
            QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
            imports.importCime(QUrl::fromLocalFile(cime));
            QVERIFY(imports.importing());
            clickControl(closeControl);
            QVERIFY(window->isVisible());
            QTRY_VERIFY(!imports.busy());
            QVERIFY2(imports.error().isEmpty(), qPrintable(imports.error()));
            auto *message = root->findChild<QObject *>(QStringLiteral("dlg_workflow_message"));
            QVERIFY(message);
            QVERIFY(message->property("visible").toBool());
            QVERIFY(QMetaObject::invokeMethod(message, "close"));
            if (cycle == 0 && qEnvironmentVariableIsSet("PMG_QML_CAPTURE")) {
                window->resize(1920, 1000);
                QTest::qWait(250);
                QVERIFY(window->grabWindow().save(qEnvironmentVariable("PMG_QML_CAPTURE")));
            }
            if (cycle == 0) {
                const QString captureDirectory = qEnvironmentVariable("PMG_QML_LAYOUT_CAPTURE_DIR");
                for (const QSize size : {QSize(1280, 900), QSize(820, 600)}) {
                    window->resize(size);
                    for (int page = 0; page < state.pages().size(); ++page) {
                        state.setCurrentPage(page);
                        QTest::qWait(30);
                        QVERIFY(window->isVisible());
                        auto *context = root->findChild<QObject *>(QStringLiteral("row_project_context"));
                        QVERIFY(!context);
                        if (page == 0) {
                            auto *viewport = findItem(findItem, window->contentItem(), QStringLiteral("view_import_files"));
                            QVERIFY(viewport);
                            qreal totalHeight = 0;
                            for (int index = 0; index < 4; ++index) {
                                auto *card = findItem(findItem, window->contentItem(), QStringLiteral("card_import_file_%1").arg(index));
                                QVERIFY(card);
                                QVERIFY(card->height() >= card->implicitHeight());
                                totalHeight += card->height();
                            }
                            const qreal available = viewport->property("availableHeight").toReal();
                            QVERIFY(totalHeight >= available - 1);
                            if (size.width() >= 1052)
                                QVERIFY(qAbs(totalHeight - available) < 2);
                        }
                        if (!captureDirectory.isEmpty())
                            QVERIFY(window->grabWindow().save(captureDirectory + QStringLiteral("/page%1-%2.png").arg(page).arg(size.width())));
                    }
                }
                window->resize(1920, 1000);
                state.setTheme(2);
                state.setCurrentPage(0);
                QTest::qWait(30);
                if (!captureDirectory.isEmpty())
                    QVERIFY(window->grabWindow().save(captureDirectory + QStringLiteral("/import-dark.png")));
                state.setTheme(0);
            }
            imports.closeProject();
            QTRY_VERIFY(!imports.hasProject());
            QTRY_VERIFY(projectManager->property("visible").toBool());
            QVERIFY(!importButton->isVisible());
            imports.openProject(QUrl::fromLocalFile(directory.path()));
            QTRY_VERIFY(!imports.busy());
            QVERIFY(imports.hasProject());
            QTRY_VERIFY(!projectManager->property("visible").toBool());
            state.setCurrentPage(2);
            auto *networkPage = root->findChild<QObject *>(QStringLiteral("page_network"));
            auto *reportPage = root->findChild<QObject *>(QStringLiteral("page_report"));
            QVERIFY(networkPage);
            QVERIFY(reportPage);
            QTRY_VERIFY(networkPage->property("visible").toBool());
            QVERIFY(!reportPage->property("visible").toBool());
            state.setTheme(2);
            QTRY_VERIFY(root->property("dark").toBool());
            state.setTheme(1);
            QTRY_VERIFY(!root->property("dark").toBool());
            QTRY_VERIFY(state.canEnter(4));
            state.setCurrentPage(4);
            QTRY_VERIFY(reportPage->property("visible").toBool());
            QVERIFY(!networkPage->property("visible").toBool());
            QCOMPARE(title->property("text").toString(), QStringLiteral("执行报告"));
            QCoreApplication::processEvents();
            QCOMPARE(warnings.size(), 0);
        }
    }
};
QTEST_MAIN(QmlShellTest)
#include "qmlshelltest.moc"
