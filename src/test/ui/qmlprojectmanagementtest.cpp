#include "store/facade/projectsessionrepository.h"
#include "store/metadata/recentprojectrepository.h"
#include "store/metadata/projectoverviewreader.h"
#include "store/metadata/projectstore.h"
#include "store/facade/projectmaintenancerepository.h"
#include "ui/qml/states/importpagestate.h"
#include "ui/qml/states/projectmanagementstate.h"
#include "ui/qml/states/workflowstate.h"
#include "test/projectdata/qmlimportfixture.h"
#include "projectdata/import/projectcreationtask.h"
#include "pointmatch/common/core/projectmode.h"
#include "ui/qml/states/networkpagestate.h"
#include "ui/qml/states/reportpagestate.h"
#include <QtTest>
#include <QtConcurrentRun>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QTemporaryDir>
#include <QSettings>
#include <QStandardPaths>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QQuickItem>
#include <QQmlApplicationEngine>
#include <QRegularExpression>
#include <QLockFile>
#include <QUuid>
#include <QScopeGuard>
#include <QSemaphore>
#include <QThreadPool>
#include <algorithm>

class QmlProjectManagementTest final : public QObject {
    Q_OBJECT
    QString m_caseConfigDirectory;
    static NewProjectRequest request(const QString&parent,const QString&name="新工程"){
        return {parent,name,"测试变电站","220 kV","工程测试","station_remote_check"};
    }
    static QByteArray contents(const QString &path){QFile f(path);if(!f.open(QIODevice::ReadOnly))return {};return f.readAll();}
    static QVariant scalar(const QString &path, const QString &sql) {
        const auto name = QUuid::createUuid().toString(); QVariant out;
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE", name); db.setDatabaseName(path);
            if (db.open()) { QSqlQuery query(db); if (query.exec(sql) && query.next()) out = query.value(0); }
        }
        QSqlDatabase::removeDatabase(name); return out;
    }
    static bool execute(const QString &path, const QStringList &statements) {
        const auto name = QUuid::createUuid().toString(); bool ok = false;
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE", name); db.setDatabaseName(path);
            ok = db.open(); QSqlQuery query(db);
            for (const auto &sql : statements) if (ok) ok = query.exec(sql);
        }
        QSqlDatabase::removeDatabase(name); return ok;
    }
    static QString creationScd(ProjectFixture &fixture) {
        auto data = contents(fixture.scd());
        data.replace("<IED name=", "<IED manufacturer=\"Example\" name=");
        data.insert(data.indexOf("<IED"), "<Substation name=\"大同\" desc=\"测试工程说明\"/>");
        return fixture.write("大同220kV.scd", data);
    }
private slots:
    void initTestCase(){QQuickStyle::setStyle("Basic");QStandardPaths::setTestModeEnabled(true);QCoreApplication::setApplicationName("QmlProjectManagementTest-"+QUuid::createUuid().toString(QUuid::WithoutBraces));}
    void init() {
        // Each case owns its account/recent-project namespace, including failed cases.
        QCoreApplication::setApplicationName("QmlProjectManagementTest-" + QUuid::createUuid().toString(QUuid::WithoutBraces));
        m_caseConfigDirectory = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    }
    void cleanup() {
        QVERIFY(!m_caseConfigDirectory.isEmpty());
        QVERIFY(QFileInfo(m_caseConfigDirectory).fileName().startsWith("QmlProjectManagementTest-"));
        QVERIFY(QDir(m_caseConfigDirectory).removeRecursively());
        m_caseConfigDirectory.clear();
    }
    void createModes_data(){QTest::addColumn<QString>("mode");for(auto mode:{"station_remote_check","master_station_simulation","master_station_point_match","sequence_forwarding"})QTest::newRow(mode)<<QString(mode);}
    void createModes(){
        QFETCH(QString,mode);QTemporaryDir parent;auto r=request(parent.path());r.mode=mode;const auto result=ProjectSessionRepository::create(r);QVERIFY2(result.error.isEmpty(),qPrintable(result.error));
        const auto overview=ProjectOverviewReader::read(result.directory);QVERIFY(overview.isValid());QCOMPARE(overview.name,r.name);QCOMPARE(overview.mode,mode);QVERIFY(overview.files.isEmpty());
        QSettings info(result.directory+"/project_info.ini",QSettings::IniFormat);QCOMPARE(info.value("Info/stationName").toString(),r.station);QCOMPARE(info.value("Info/mode").toString(),mode);
        for(auto folder:{"files/scd","files/point","files/rcd","files/cime","report","logs","temp"})QVERIFY(QFileInfo(result.directory+"/"+folder).isDir());
        QFile schema(QStringLiteral(PMG_PROJECT_SCHEMA));QVERIFY(schema.open(QIODevice::ReadOnly));const auto sql=QString::fromUtf8(schema.readAll());
        QSet<QString> expected;QRegularExpression names("CREATE\\s+(?:UNIQUE\\s+)?(?:TABLE|INDEX|TRIGGER)\\s+IF NOT EXISTS\\s+(\\w+)");auto matches=names.globalMatch(sql);while(matches.hasNext())expected.insert(matches.next().captured(1));
        const auto name=QUuid::createUuid().toString();
        {
            auto db=QSqlDatabase::addDatabase("QSQLITE",name);db.setDatabaseName(result.directory+"/project.db");QVERIFY(db.open());QSqlQuery q(db);
            QVERIFY(q.exec("SELECT name FROM sqlite_master WHERE name NOT LIKE 'sqlite_%'"));QSet<QString> actual;while(q.next())actual.insert(q.value(0).toString());QCOMPARE(actual,expected);
            QVERIFY(q.exec("PRAGMA foreign_key_check"));QVERIFY(!q.next());QVERIFY(q.exec("SELECT COUNT(*) FROM project"));QVERIFY(q.next());QCOMPARE(q.value(0).toInt(),1);
        }
        QSqlDatabase::removeDatabase(name);
    }
    void invalidNames_data(){QTest::addColumn<QString>("name");for(auto n:{"",".","..","../escape","a/b","a\\b","a:","CON","nul.txt","LPT1","end."," end","end "})QTest::newRow(n)<<QString(n);QTest::newRow("too-long")<<QString(121,'x');}
    void invalidNames(){QFETCH(QString,name);QTemporaryDir dir;auto r=request(dir.path(),name);QVERIFY(!ProjectSessionRepository::create(r).error.isEmpty());QVERIFY(QDir(dir.path()).entryList(QDir::AllEntries|QDir::Hidden|QDir::NoDotAndDotDot).isEmpty());}
    void conflictsAndConcurrentCreation(){
        QTemporaryDir dir;const auto r=request(dir.path());const auto created=ProjectSessionRepository::create(r);QVERIFY(created.error.isEmpty());const auto original=contents(created.directory+"/project.db");
        QVERIFY(!ProjectSessionRepository::create(r).error.isEmpty());QCOMPARE(contents(created.directory+"/project.db"),original);
        auto concurrent=request(dir.path(),"并发工程");auto a=QtConcurrent::run([=]{return ProjectSessionRepository::create(concurrent);});auto b=QtConcurrent::run([=]{return ProjectSessionRepository::create(concurrent);});a.waitForFinished();b.waitForFinished();QVERIFY(a.result().error.isEmpty()!=b.result().error.isEmpty());
        QVERIFY(QDir(dir.path()).entryList({".newproject-*"},QDir::Dirs|QDir::Hidden|QDir::NoDotAndDotDot).isEmpty());
        auto missing=request(dir.path()+"/missing");QVERIFY(!ProjectSessionRepository::create(missing).error.isEmpty());QVERIFY(!QFileInfo::exists(missing.parentDirectory));
        auto unknown=request(dir.path(),"unknown");unknown.mode="bad-mode";QVERIFY(!ProjectSessionRepository::create(unknown).error.isEmpty());
    }
    void recentPersistenceAndReadOnlyOpen(){
        QTemporaryDir dir;const auto a=ProjectSessionRepository::create(request(dir.path(),"甲")),b=ProjectSessionRepository::create(request(dir.path(),"乙"));QVERIFY(a.error.isEmpty());QVERIFY(b.error.isEmpty());const auto config=dir.filePath("config.db");
        const auto bytes=contents(a.directory+"/project.db");QVERIFY(RecentProjectRepository::remember(config,a.directory).error.isEmpty());QVERIFY(RecentProjectRepository::remember(config,b.directory).error.isEmpty());
        auto recent=RecentProjectRepository::remember(config,a.directory+"/../甲");QVERIFY(recent.error.isEmpty());QCOMPARE(recent.projects.size(),2);QCOMPARE(recent.projects.first().path,a.directory);QCOMPARE(contents(a.directory+"/project.db"),bytes);
        QVERIFY(!RecentProjectRepository::remember(config,dir.filePath("missing")).error.isEmpty());QCOMPARE(RecentProjectRepository::read(config).projects.size(),2);
        recent=RecentProjectRepository::remove(config,a.directory);QVERIFY(recent.error.isEmpty());QCOMPARE(recent.projects.size(),1);QVERIFY(QFileInfo::exists(a.directory+"/project.db"));
        QFile bad(dir.filePath("bad.db"));QVERIFY(bad.open(QIODevice::WriteOnly));bad.write("not sqlite");bad.close();QVERIFY(!RecentProjectRepository::read(bad.fileName()).error.isEmpty());
    }
    void recentSnapshotsEraseMissingDirectoriesPermanently() {
        QTemporaryDir parent;
        const auto a = ProjectSessionRepository::create(request(parent.path(), "待移走工程"));
        const auto b = ProjectSessionRepository::create(request(parent.path(), "保留工程"));
        QVERIFY(a.error.isEmpty()); QVERIFY(b.error.isEmpty());
        const auto config = parent.filePath("config.db");
        const auto original = RecentProjectRepository::remember(config, a.directory);
        QVERIFY(original.error.isEmpty()); QCOMPARE(original.projects.size(), 1);
        const auto kept = RecentProjectRepository::remember(config, b.directory);
        QVERIFY(kept.error.isEmpty());
        const auto bytes = contents(b.directory + "/project.db");
        QVERIFY(QDir(a.directory).removeRecursively());

        auto recent = RecentProjectRepository::read(config);
        QVERIFY2(recent.error.isEmpty(), qPrintable(recent.error));
        QCOMPARE(recent.projects.size(), 1); QCOMPARE(recent.projects.first().path, b.directory);
        QCOMPARE(scalar(config, "SELECT COUNT(*) FROM recent_projects").toInt(), 1);
        QCOMPARE(recent.projects.first().id, kept.projects.first().id);
        QCOMPARE(recent.projects.first().lastOpenTime, kept.projects.first().lastOpenTime);
        QCOMPARE(contents(b.directory + "/project.db"), bytes);
        QVERIFY(!QFileInfo::exists(a.directory));

        const auto c = ProjectSessionRepository::create(request(parent.path(), "新增工程"));
        QVERIFY(c.error.isEmpty());
        recent = RecentProjectRepository::remember(config, c.directory);
        QVERIFY(recent.error.isEmpty()); QCOMPARE(recent.projects.size(), 2);
        QCOMPARE(recent.projects.first().path, c.directory);
        QCOMPARE(recent.projects.last().path, b.directory);
        recent = RecentProjectRepository::remove(config, c.directory);
        QVERIFY(recent.error.isEmpty()); QCOMPARE(recent.projects.size(), 1);
        QCOMPARE(recent.projects.first().path, b.directory);
        QVERIFY(QFileInfo::exists(c.directory + "/project.db"));
        QVERIFY(QDir(b.directory).removeRecursively());
        recent = RecentProjectRepository::read(config);
        QVERIFY(recent.error.isEmpty()); QVERIFY(recent.projects.isEmpty());
        QCOMPARE(scalar(config, "SELECT COUNT(*) FROM recent_projects").toInt(), 0);

        const auto restored = ProjectSessionRepository::create(request(parent.path(), "待移走工程"));
        QVERIFY(restored.error.isEmpty()); QCOMPARE(restored.directory, a.directory);
        recent = RecentProjectRepository::read(config);
        QVERIFY(recent.error.isEmpty()); QVERIFY(recent.projects.isEmpty());
        QCOMPARE(scalar(config, "SELECT COUNT(*) FROM recent_projects").toInt(), 0);
        recent = RecentProjectRepository::remember(config, restored.directory);
        QVERIFY(recent.error.isEmpty()); QCOMPARE(recent.projects.size(), 1);
        QVERIFY(QFile::remove(restored.directory + "/project.db"));
        recent = RecentProjectRepository::read(config);
        QVERIFY(recent.error.isEmpty()); QCOMPARE(recent.projects.size(), 1);
        QCOMPARE(recent.projects.first().path, restored.directory);
    }
    void recentCleanupFailureRollsBack_data() {
        QTest::addColumn<int>("operation");
        QTest::newRow("read") << 0;
        QTest::newRow("remember") << 1;
        QTest::newRow("remove") << 2;
    }
    void recentCleanupFailureRollsBack() {
        QFETCH(int, operation);
        QTemporaryDir parent;
        const auto a = ProjectSessionRepository::create(request(parent.path(), "工程甲"));
        const auto b = ProjectSessionRepository::create(request(parent.path(), "工程乙"));
        const auto c = ProjectSessionRepository::create(request(parent.path(), "工程丙"));
        QVERIFY(a.error.isEmpty()); QVERIFY(b.error.isEmpty()); QVERIFY(c.error.isEmpty());
        const auto config = parent.filePath("config.db");
        QVERIFY(RecentProjectRepository::remember(config, a.directory).error.isEmpty());
        QVERIFY(RecentProjectRepository::remember(config, b.directory).error.isEmpty());
        if (operation == 2) QVERIFY(RecentProjectRepository::remember(config, c.directory).error.isEmpty());
        QVERIFY(QDir(a.directory).removeRecursively()); QVERIFY(QDir(b.directory).removeRecursively());
        // The second stale-record deletion fails after the first one has succeeded.
        QVERIFY(execute(config, {"CREATE TRIGGER injected_cleanup BEFORE DELETE ON recent_projects "
                                 "WHEN OLD.name = '工程甲' BEGIN SELECT RAISE(ABORT,'injected failure'); END"}));
        const auto result = operation == 0 ? RecentProjectRepository::read(config)
            : operation == 1 ? RecentProjectRepository::remember(config, c.directory)
                             : RecentProjectRepository::remove(config, c.directory);
        QVERIFY(!result.error.isEmpty()); QVERIFY(result.projects.isEmpty());
        QCOMPARE(scalar(config, "SELECT COUNT(*) FROM recent_projects").toInt(), operation == 2 ? 3 : 2);
        QCOMPARE(scalar(config, "SELECT COUNT(*) FROM recent_projects WHERE name = '工程丙'").toInt(), operation == 2 ? 1 : 0);
        QVERIFY(QFileInfo::exists(c.directory + "/project.db"));
        QVERIFY(execute(config, {"DROP TRIGGER injected_cleanup"}));
        const auto refreshed = RecentProjectRepository::read(config);
        QVERIFY2(refreshed.error.isEmpty(), qPrintable(refreshed.error));
        QCOMPARE(refreshed.projects.size(), operation == 2 ? 1 : 0);
        QCOMPARE(scalar(config, "SELECT COUNT(*) FROM recent_projects").toInt(), operation == 2 ? 1 : 0);
    }
    void openingProjectManagerErasesMissingDirectories_data() {
        QTest::addColumn<int>("removedCount");
        QTest::addColumn<bool>("replaceWithFile");
        QTest::newRow("existing-directories") << 0 << false;
        QTest::newRow("selected-directory-deleted") << 1 << false;
        QTest::newRow("all-directories-deleted") << 2 << false;
        QTest::newRow("directory-replaced-with-file") << 1 << true;
    }
    void openingProjectManagerErasesMissingDirectories() {
        QFETCH(int, removedCount);
        QFETCH(bool, replaceWithFile);
        QTemporaryDir parent;
        const auto a = ProjectSessionRepository::create(request(parent.path(), "工程甲"));
        const auto b = ProjectSessionRepository::create(request(parent.path(), "工程乙"));
        QVERIFY(a.error.isEmpty()); QVERIFY(b.error.isEmpty());
        ImportPageState imports; WorkflowState workflow;
        auto *projects = qobject_cast<ProjectManagementState *>(imports.projects());
        QVERIFY(projects);
        projects->remember(a.directory); QTRY_VERIFY(!projects->busy());
        projects->remember(b.directory); QTRY_VERIFY(!projects->busy());
        projects->selectProject(a.directory); QTRY_VERIFY(!projects->previewBusy());
        QCOMPARE(projects->details().value("name").toString(), QString("工程甲"));
        if (removedCount > 0) QVERIFY(QDir(a.directory).removeRecursively());
        if (removedCount > 1) QVERIFY(QDir(b.directory).removeRecursively());
        if (replaceWithFile) {
            QFile file(a.directory); QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("not a project directory"); file.close();
        }

        QQmlApplicationEngine engine; QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        auto *dialog = window->findChild<QObject *>("dlg_project_manager"); QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("visible").toBool()); QTRY_VERIFY(!projects->busy());
        QCOMPARE(projects->recentProjects().size(), 2 - removedCount);
        const auto config = QDir(m_caseConfigDirectory).filePath("config.db");
        QCOMPARE(scalar(config, "SELECT COUNT(*) FROM recent_projects").toInt(), 2 - removedCount);
        auto *list = window->findChild<QObject *>("lsv_recent_projects"); QVERIFY(list);
        QTRY_COMPARE(list->property("count").toInt(), 2 - removedCount);
        QTRY_VERIFY(!projects->previewBusy());
        QVERIFY(projects->message().isEmpty()); QVERIFY(projects->historyError().isEmpty());
        QVERIFY(projects->previewError().isEmpty());
        if (removedCount == 2) {
            QVERIFY(projects->selectedPath().isEmpty()); QVERIFY(projects->details().isEmpty());
        } else {
            QCOMPARE(projects->selectedPath(), removedCount == 0 ? a.directory : b.directory);
            QCOMPARE(projects->details().value("name").toString(), removedCount == 0 ? QString("工程甲") : QString("工程乙"));
        }
        if (removedCount > 0 && !replaceWithFile) {
            const auto restored = ProjectSessionRepository::create(request(parent.path(), "工程甲"));
            QVERIFY(restored.error.isEmpty());
            projects->refresh(); QTRY_VERIFY(!projects->busy()); QTRY_VERIFY(!projects->previewBusy());
            QCOMPARE(projects->recentProjects().size(), 2 - removedCount);
            QTRY_COMPARE(list->property("count").toInt(), 2 - removedCount);
        }
        QVERIFY(!imports.hasProject()); QCOMPARE(warnings.size(), 0);
    }
    void metadataEditPreservesEngineeringAndUpdatesAllViews() {
        QTemporaryDir parent;
        const auto created = ProjectSessionRepository::create(request(parent.path(), "原工程"));
        QVERIFY(created.error.isEmpty());
        const auto config = parent.filePath("config.db"), database = created.directory + "/project.db";
        QVERIFY(RecentProjectRepository::remember(config, created.directory).error.isEmpty());
        const auto recentBefore = RecentProjectRepository::read(config).projects.first();
        QVERIFY(execute(database, {"INSERT INTO rcd_point(project_id,order_index,point_no,point_type,name) VALUES(1,0,17,1,'原点表')"}));
        const auto expected = ProjectMaintenanceRepository::read(created.directory);
        QVERIFY2(expected.isValid(), qPrintable(expected.error));
        ProjectMetadataEdit edit{"新工程名称", "新变电站", "500 kV", "更新后的工程说明", "sequence_forwarding"};
        const auto result = ProjectMaintenanceRepository::edit(expected, edit, config);
        QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
        QVERIFY(QFileInfo::exists(created.directory));
        QVERIFY(!QFileInfo::exists(parent.filePath(edit.name)));
        const auto overview = ProjectOverviewReader::read(created.directory);
        QVERIFY(overview.isValid()); QCOMPARE(overview.name, edit.name); QCOMPARE(overview.mode, edit.mode);
        QCOMPARE(overview.metadata.value("station").toString(), edit.station);
        QCOMPARE(overview.metadata.value("description").toString(), edit.description);
        QCOMPARE(overview.metadata.value("voltage").toString(), edit.voltage);
        QCOMPARE(overview.metadata.value("modeId").toString(), edit.mode);
        QCOMPARE(scalar(database, "SELECT description FROM project").toString(), edit.station);
        QCOMPARE(scalar(database, "SELECT name FROM rcd_point WHERE point_no=17").toString(), QString("原点表"));
        const auto recentAfter = RecentProjectRepository::read(config).projects.first();
        QCOMPARE(recentAfter.name, edit.name); QCOMPARE(recentAfter.stationName, edit.station);
        QCOMPARE(recentAfter.path, created.directory); QCOMPARE(recentAfter.id, recentBefore.id);
        QCOMPARE(recentAfter.lastOpenTime, recentBefore.lastOpenTime);
        QSettings info(created.directory + "/project_info.ini", QSettings::IniFormat);
        QCOMPARE(info.value("Info/name").toString(), edit.name); QCOMPARE(info.value("Info/mode").toString(), edit.mode);
        QCOMPARE(info.value("Info/description").toString(), edit.description);
        QVERIFY(!info.value("Info/createTime").toString().isEmpty());
    }
    void maintenanceRejectsInvalidStaleAndLockedInputs() {
        QTemporaryDir parent;
        const auto created = ProjectSessionRepository::create(request(parent.path())); QVERIFY(created.error.isEmpty());
        const auto config = parent.filePath("config.db"), database = created.directory + "/project.db";
        QVERIFY(RecentProjectRepository::remember(config, created.directory).error.isEmpty());
        const auto expected = ProjectMaintenanceRepository::read(created.directory); QVERIFY(expected.isValid());
        const auto dbBytes = contents(database), iniBytes = contents(created.directory + "/project_info.ini");
        ProjectMetadataEdit edit{"正常名称", "测试站", "220 kV", "说明", "station_remote_check"};
        auto invalid = edit; invalid.name = "../escape";
        QVERIFY(!ProjectMaintenanceRepository::edit(expected, invalid, config).error.isEmpty());
        invalid = edit; invalid.mode = "unknown-mode";
        QVERIFY(!ProjectMaintenanceRepository::edit(expected, invalid, config).error.isEmpty());
        invalid = edit; invalid.description = QString(2001, 'x');
        QVERIFY(!ProjectMaintenanceRepository::edit(expected, invalid, config).error.isEmpty());
        invalid = edit; invalid.station.clear();
        QVERIFY(!ProjectMaintenanceRepository::edit(expected, invalid, config).error.isEmpty());
        QLockFile lock(created.directory + "/.qmlimport.lock"); lock.setStaleLockTime(0); QVERIFY(lock.tryLock());
        QVERIFY(!ProjectMaintenanceRepository::edit(expected, edit, config).error.isEmpty());
        QVERIFY(!ProjectMaintenanceRepository::remove(expected, config).error.isEmpty()); lock.unlock();
        QCOMPARE(contents(database), dbBytes); QCOMPARE(contents(created.directory + "/project_info.ini"), iniBytes);
        QSettings info(created.directory + "/project_info.ini", QSettings::IniFormat);
        info.setValue("Info/description", "另一个任务已修改"); info.sync();
        QVERIFY(!ProjectMaintenanceRepository::edit(expected, edit, config).error.isEmpty());
        QVERIFY(!ProjectMaintenanceRepository::remove(expected, config).error.isEmpty());
        QVERIFY(QFileInfo::exists(database)); QCOMPARE(RecentProjectRepository::read(config).projects.size(), 1);
    }
    void metadataCommitFailureRestoresIniAndDatabase() {
        QTemporaryDir parent;
        const auto created = ProjectSessionRepository::create(request(parent.path())); QVERIFY(created.error.isEmpty());
        const auto config = parent.filePath("config.db"), database = created.directory + "/project.db";
        QVERIFY(RecentProjectRepository::remember(config, created.directory).error.isEmpty());
        QVERIFY(execute(database, {
            "CREATE TABLE injected_parent(id INTEGER PRIMARY KEY)",
            "CREATE TABLE injected_child(parent INTEGER REFERENCES injected_parent(id) DEFERRABLE INITIALLY DEFERRED)",
            "CREATE TRIGGER injected_commit_failure AFTER UPDATE OF name ON project BEGIN INSERT INTO injected_child VALUES(999); END"}));
        const auto expected = ProjectMaintenanceRepository::read(created.directory); QVERIFY(expected.isValid());
        ProjectMetadataEdit edit{"无法提交", "新站", "500 kV", "不应保存", "sequence_forwarding"};
        const auto result = ProjectMaintenanceRepository::edit(expected, edit, config);
        QVERIFY(!result.error.isEmpty());
        QCOMPARE(contents(created.directory + "/project_info.ini"), expected.iniContents);
        QCOMPARE(scalar(database, "SELECT name FROM project").toString(), expected.overview.name);
        QCOMPARE(scalar(database, "SELECT COUNT(*) FROM injected_child").toInt(), 0);
        QCOMPARE(RecentProjectRepository::read(config).projects.first().name, expected.overview.name);
    }
    void safeDeleteRemovesOnlyConfirmedEngineeringDirectory() {
        QTemporaryDir parent;
        const auto a = ProjectSessionRepository::create(request(parent.path(), "待删除"));
        const auto b = ProjectSessionRepository::create(request(parent.path(), "保留"));
        QVERIFY(a.error.isEmpty()); QVERIFY(b.error.isEmpty());
        const auto config = parent.filePath("config.db");
        QVERIFY(RecentProjectRepository::remember(config, a.directory).error.isEmpty());
        QVERIFY(RecentProjectRepository::remember(config, b.directory).error.isEmpty());
        const auto snapshot = ProjectMaintenanceRepository::read(a.directory); QVERIFY(snapshot.isValid());
        const auto result = ProjectMaintenanceRepository::remove(snapshot, config);
        QVERIFY2(result.error.isEmpty(), qPrintable(result.error)); QVERIFY(result.directoryRemoved);
        QVERIFY(!QFileInfo::exists(a.directory)); QVERIFY(QFileInfo::exists(b.directory + "/project.db"));
        const auto recent = RecentProjectRepository::read(config); QVERIFY(recent.error.isEmpty());
        QCOMPARE(recent.projects.size(), 1); QCOMPARE(recent.projects.first().path, b.directory);
        QVERIFY(QDir(parent.path()).entryList({".deletedproject-*"}, QDir::Dirs | QDir::Hidden).isEmpty());
        QVERIFY(!ProjectMaintenanceRepository::remove(snapshot, config).error.isEmpty());
        QVERIFY(!ProjectMaintenanceRepository::read(QDir::rootPath()).isValid());
        QVERIFY(!ProjectMaintenanceRepository::read(parent.path()).isValid());
        const auto invalid = parent.filePath("无效工程"); QVERIFY(QDir().mkpath(invalid));
        QFile file(invalid + "/project.db"); QVERIFY(file.open(QIODevice::WriteOnly)); file.write("invalid sqlite"); file.close();
        QFile ini(invalid + "/project_info.ini"); QVERIFY(ini.open(QIODevice::WriteOnly)); ini.write("[Info]\nname=invalid\n"); ini.close();
        QVERIFY(!ProjectMaintenanceRepository::read(invalid).isValid()); QVERIFY(QFileInfo::exists(file.fileName()));
        QFile oversized(b.directory + "/project_info.ini"); QVERIFY(oversized.open(QIODevice::WriteOnly));
        QVERIFY(oversized.write(QByteArray(1024 * 1024 + 1, 'x')) > 1024 * 1024); oversized.close();
        const auto tooLarge = ProjectMaintenanceRepository::read(b.directory);
        QVERIFY(!tooLarge.isValid()); QVERIFY(tooLarge.error.contains("大小"));
    }
    void deleteConfigFailureRetainsDirectoryAndShortcuts() {
        QTemporaryDir parent;
        const auto created = ProjectSessionRepository::create(request(parent.path())); QVERIFY(created.error.isEmpty());
        const auto config = parent.filePath("config.db");
        QVERIFY(RecentProjectRepository::remember(config, created.directory).error.isEmpty());
        QVERIFY(execute(config, {"CREATE TRIGGER injected_delete BEFORE DELETE ON recent_projects BEGIN SELECT RAISE(ABORT,'injected failure'); END"}));
        const auto snapshot = ProjectMaintenanceRepository::read(created.directory); QVERIFY(snapshot.isValid());
        const auto result = ProjectMaintenanceRepository::remove(snapshot, config);
        QVERIFY(!result.error.isEmpty()); QVERIFY(!result.directoryRemoved);
        QVERIFY(QFileInfo::exists(created.directory + "/project.db"));
        QCOMPARE(RecentProjectRepository::read(config).projects.size(), 1);
    }
#ifdef Q_OS_UNIX
    void deleteRejectsSymbolicDirectoriesAndMembers() {
        QTemporaryDir parent, outside;
        const auto created = ProjectSessionRepository::create(request(parent.path())); QVERIFY(created.error.isEmpty());
        const auto config = parent.filePath("config.db"); QVERIFY(RecentProjectRepository::remember(config, created.directory).error.isEmpty());
        const auto linked = parent.filePath("linked"); QVERIFY(QFile::link(created.directory, linked));
        QVERIFY(!ProjectMaintenanceRepository::read(linked).isValid());
        QFile protectedFile(outside.filePath("keep.txt")); QVERIFY(protectedFile.open(QIODevice::WriteOnly)); protectedFile.write("protected"); protectedFile.close();
        QVERIFY(QFile::link(outside.path(), created.directory + "/outside"));
        const auto snapshot = ProjectMaintenanceRepository::read(created.directory); QVERIFY(snapshot.isValid());
        const auto result = ProjectMaintenanceRepository::remove(snapshot, config);
        QVERIFY(!result.error.isEmpty()); QVERIFY(!result.directoryRemoved);
        QCOMPARE(contents(protectedFile.fileName()), QByteArray("protected"));
        QVERIFY(QFileInfo::exists(created.directory + "/project.db"));
        QVERIFY(QFile::remove(created.directory + "/outside")); QVERIFY(QFile::remove(linked));
    }
#endif
    void maintenanceStateFreezesSelectionAndSessionUntilCancelOrCompletion() {
        QTemporaryDir parent;
        const auto a = ProjectSessionRepository::create(request(parent.path(), "工程甲"));
        const auto b = ProjectSessionRepository::create(request(parent.path(), "工程乙"));
        QVERIFY(a.error.isEmpty()); QVERIFY(b.error.isEmpty());
        ImportPageState imports;
        auto *projects = qobject_cast<ProjectManagementState *>(imports.projects());
        QVERIFY(projects); projects->remember(a.directory); QTRY_VERIFY(!projects->busy());
        projects->remember(b.directory); QTRY_VERIFY(!projects->busy());
        projects->selectProject(a.directory); QTRY_VERIFY(!projects->previewBusy());
        QTRY_VERIFY(projects->canMaintain());
        projects->confirmDelete(); QVERIFY(QFileInfo::exists(a.directory)); // No prepared confirmation.
        projects->prepareDelete(); QVERIFY(projects->mutationPending()); QVERIFY(imports.busy());
        projects->selectProject(b.directory); QCOMPARE(projects->selectedPath(), a.directory);
        QCOMPARE(projects->pendingDetails().value("path").toString(), a.directory);
        imports.openProject(QUrl::fromLocalFile(b.directory)); QVERIFY(!imports.hasProject());
        imports.prepareImport(1, QUrl::fromLocalFile(parent.filePath("missing.scd"))); QVERIFY(!imports.importing());
        projects->cancelMaintenance(); QVERIFY(!projects->protectsSession()); QVERIFY(!imports.busy());
        QVERIFY(QFileInfo::exists(a.directory));
        imports.openProject(QUrl::fromLocalFile(b.directory)); QTRY_VERIFY(!imports.busy());
        QVERIFY(imports.hasProject()); QTRY_VERIFY(!projects->busy());
        projects->selectProject(b.directory); QTRY_VERIFY(!projects->previewBusy());
        QVERIFY(!projects->canMaintain()); projects->prepareDelete(); QVERIFY(!projects->mutationPending());
        QVERIFY(projects->message().contains("关闭"));
        projects->selectProject(a.directory); QTRY_VERIFY(!projects->previewBusy()); QTRY_VERIFY(projects->canMaintain());
        auto *network = qobject_cast<NetworkPageState *>(imports.network()); QTRY_VERIFY(!network->busy());
        const auto fields = network->fields();
        projects->prepareEdit(); QVERIFY(projects->mutationPending()); QVERIFY(network->parametersFrozen());
        imports.closeProject(); QVERIFY(imports.hasProject());
        imports.refresh(); QVERIFY(imports.error().contains("工程维护"));
        network->setField("remotePort", 3333); QCOMPARE(network->fields(), fields);
        network->startServer(); QVERIFY(!network->activeServer()); QVERIFY(network->preview().isEmpty());
        projects->saveEdit("工程甲新名称", "新站", "500 kV", "说明", "sequence_forwarding");
        QVERIFY(projects->maintaining()); QTRY_VERIFY(!projects->busy());
        QVERIFY(!projects->mutationPending()); QCOMPARE(imports.projectDirectory(), b.directory);
        QTRY_VERIFY(!projects->previewBusy()); QCOMPARE(projects->details().value("name").toString(), QString("工程甲新名称"));
        projects->prepareDelete(); QVERIFY(projects->mutationPending()); projects->confirmDelete();
        QVERIFY(projects->maintaining()); QTRY_VERIFY(!projects->busy());
        QVERIFY(!QFileInfo::exists(a.directory)); QVERIFY(QFileInfo::exists(b.directory));
        imports.closeProject(); QVERIFY(!imports.hasProject());
    }
    void maintenanceQmlDialogsRequireExplicitDeleteConfirmation() {
        QTemporaryDir parent;
        const auto created = ProjectSessionRepository::create(request(parent.path(), "界面待维护工程"));
        QVERIFY(created.error.isEmpty());
        ImportPageState imports; WorkflowState workflow;
        auto *projects = qobject_cast<ProjectManagementState *>(imports.projects());
        projects->remember(created.directory); QTRY_VERIFY(!projects->busy());
        QQmlApplicationEngine engine; QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        window->resize(1440, 1000);
        std::function<QObject *(QObject *, const QString &)> find = [&](QObject *object, const QString &name) -> QObject * {
            if (object->objectName() == name) return object;
            for (auto *child : object->children()) if (auto *result = find(child, name)) return result;
            if (auto *item = qobject_cast<QQuickItem *>(object))
                for (auto *child : item->childItems()) if (auto *result = find(child, name)) return result;
            return nullptr;
        };
        QTRY_VERIFY(!projects->busy()); projects->selectProject(created.directory);
        QTRY_VERIFY(!projects->previewBusy()); QTRY_VERIFY(projects->canMaintain());
        auto *edit = find(window, "btn_edit_selected_project"); QVERIFY(edit); QVERIFY(edit->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(edit, "clicked"));
        auto *editDialog = find(window, "dlg_edit_project"); QVERIFY(editDialog); QTRY_VERIFY(editDialog->property("visible").toBool());
        auto *name = find(window, "le_edit_project_name"); QVERIFY(name); QCOMPARE(name->property("text").toString(), QString("界面待维护工程"));
        name->setProperty("text", "界面已维护工程");
        auto *station = find(window, "le_edit_project_station"); QVERIFY(station); station->setProperty("text", "界面新站");
        auto *description = find(window, "le_edit_project_description"); QVERIFY(description); description->setProperty("text", "界面编辑说明");
        auto *mode = find(window, "cmb_edit_project_mode"); QVERIFY(mode); mode->setProperty("currentIndex", 3);
        auto *save = find(window, "btn_save_project_edit"); QVERIFY(save); QVERIFY(save->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(save, "clicked")); QTRY_VERIFY(!projects->busy());
        QTRY_VERIFY(!editDialog->property("visible").toBool()); QTRY_VERIFY(!projects->previewBusy());
        QCOMPARE(projects->details().value("name").toString(), QString("界面已维护工程"));
        QCOMPARE(projects->details().value("modeId").toString(), QString("sequence_forwarding"));
        auto *remove = find(window, "btn_delete_selected_project"); QVERIFY(remove); QTRY_VERIFY(remove->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(remove, "clicked"));
        auto *deleteDialog = find(window, "dlg_delete_project"); QVERIFY(deleteDialog); QTRY_VERIFY(deleteDialog->property("visible").toBool());
        auto *confirm = find(window, "btn_confirm_project_delete");
        QVERIFY(confirm); QVERIFY(confirm->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(deleteDialog, "close")); QTRY_VERIFY(!projects->mutationPending());
        QVERIFY(QFileInfo::exists(created.directory + "/project.db"));
        QVERIFY(QMetaObject::invokeMethod(remove, "clicked")); QTRY_VERIFY(deleteDialog->property("visible").toBool());
        QVERIFY(confirm->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(confirm, "clicked")); QTRY_VERIFY(!projects->busy());
        QVERIFY(!QFileInfo::exists(created.directory)); QTRY_VERIFY(!deleteDialog->property("visible").toBool());
        QCOMPARE(warnings.size(), 0);
    }
    void discardedOpenDoesNotRegister(){
        QTemporaryDir dir;const auto created=ProjectSessionRepository::create(request(dir.path()));QVERIFY(created.error.isEmpty());
        ImportPageState imports;auto*projects=qobject_cast<ProjectManagementState*>(imports.projects());
        imports.openProject(QUrl::fromLocalFile(created.directory));imports.closeProject();QTRY_VERIFY(!imports.busy());QVERIFY(!imports.hasProject());
        projects->refresh();QTRY_VERIFY(!projects->busy());QVERIFY(projects->recentProjects().isEmpty());
    }
    void selectedScdFolderPersistsForLaterImports(){
        ProjectFixture fixture;
        const QString source = creationScd(fixture);
        const QUrl expected = QUrl::fromLocalFile(QFileInfo(source).absolutePath());
        {
            ImportPageState imports;
            auto *projects = qobject_cast<ProjectManagementState *>(imports.projects());
            QVERIFY(projects);
            projects->prepareScd(QUrl::fromLocalFile(source));
            QTRY_VERIFY(!projects->scdBusy());
            QVERIFY(projects->scdReady());
            QCOMPARE(imports.importFolder(), expected);
            QCOMPARE(QSettings().value("ImportDir").toString(), expected.toLocalFile());
            projects->prepareScd(QUrl::fromLocalFile(fixture.source.filePath("missing.scd")));
            QCOMPARE(imports.importFolder(), expected);
        }
        ImportPageState reopened;
        QCOMPARE(reopened.importFolder(), expected);
    }
    void scdLoadingBlocksWorkflowUntilEachWorkerFinishes(){
        ProjectFixture fixture;
        const QString scd = creationScd(fixture);
        QTemporaryDir parent;
        ImportPageState imports;
        WorkflowState workflow;
        auto *projects = qobject_cast<ProjectManagementState *>(imports.projects());
        QVERIFY(projects);
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl(QStringLiteral("qrc:/qml/workflowshell.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = engine.rootObjects().first();
        auto *overlay = window->findChild<QObject *>(QStringLiteral("overlay_blocking_progress"));
        auto *title = window->findChild<QObject *>(QStringLiteral("lbl_blocking_progress_title"));
        auto *progress = window->findChild<QObject *>(QStringLiteral("prg_blocking_progress"));
        QVERIFY(overlay && title && progress);
        QVERIFY(progress->property("indeterminate").toBool());
        QTRY_VERIFY(!projects->busy());
        QVERIFY(!overlay->property("visible").toBool());

        projects->prepareScd(QUrl::fromLocalFile(scd));
        QVERIFY(projects->scdBusy());
        QVERIFY(overlay->property("visible").toBool());
        QCOMPARE(title->property("text").toString(), QStringLiteral("正在加载 SCD"));
        QTRY_VERIFY(!projects->scdBusy());
        QVERIFY(!overlay->property("visible").toBool());

        projects->setParentDirectory(QUrl::fromLocalFile(parent.path()));
        projects->createProject(QStringLiteral("等待提示工程"), QStringLiteral("测试站"), QStringLiteral("220kV"),
                                {}, QStringLiteral("station_remote_check"), {0});
        QVERIFY(projects->creating());
        QVERIFY(overlay->property("visible").toBool());
        QTRY_VERIFY(!projects->creating());
        QTRY_VERIFY(imports.hasProject());
        QVERIFY(!overlay->property("visible").toBool());
        QTRY_VERIFY(!imports.busy());
        imports.prepareImport(1, QUrl::fromLocalFile(scd));
        QVERIFY(imports.scdLoading());
        QVERIFY(overlay->property("visible").toBool());
        QTRY_VERIFY(imports.awaitingConfirmation());
        QVERIFY(!overlay->property("visible").toBool());
        imports.confirmImport({0}, {});
        QVERIFY(imports.scdLoading());
        QVERIFY(overlay->property("visible").toBool());
        QTRY_VERIFY(!imports.busy());
        QVERIFY2(imports.error().isEmpty(), qPrintable(imports.error()));
        QVERIFY(!overlay->property("visible").toBool());
    }
    void scdLoadingBlocksFormInput_data() {
        QTest::addColumn<bool>("validScd");
        QTest::newRow("successful-read") << true;
        QTest::newRow("failed-read") << false;
    }
    void scdLoadingBlocksFormInput() {
        QFETCH(bool, validScd);
        ProjectFixture fixture;
        const QString source = validScd ? creationScd(fixture) : fixture.write("invalid.scd", "<SCL>");
        ImportPageState imports;
        WorkflowState workflow;
        auto *projects = qobject_cast<ProjectManagementState *>(imports.projects());
        QVERIFY(projects);
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl(QStringLiteral("qrc:/qml/workflowshell.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        window->resize(1920, 1080);
        auto *dialog = window->findChild<QObject *>(QStringLiteral("dlg_project_manager"));
        auto *field = window->findChild<QQuickItem *>(QStringLiteral("le_new_project_scd"));
        auto *overlay = window->findChild<QQuickItem *>(QStringLiteral("overlay_blocking_progress"));
        auto *browse = window->findChild<QObject *>(QStringLiteral("btn_project_browse"));
        QVERIFY(dialog && field && overlay && browse);
        QTRY_VERIFY(!projects->busy());
        QVERIFY(QMetaObject::invokeMethod(dialog, "showNew"));
        QVERIFY(dialog->setProperty("creationStep", 1));
        QTRY_VERIFY(field->isVisible() && field->width() > 0);
        QTest::qWait(50); // Let the popup transition and form layout finish before hit testing.
        const QPoint position = field->mapToScene(QPointF(field->width() / 2, field->height() / 2)).toPoint();
        QTest::mouseMove(window, QPoint(10, 100));
        QTest::mouseMove(window, position);
        QTRY_VERIFY(field->property("hovered").toBool());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, position);
        QTRY_VERIFY(field->hasActiveFocus());
        QTRY_VERIFY(!projects->busy());

        // Keep the real preview worker queued so input assertions do not race a small SCD read.
        auto *pool = QThreadPool::globalInstance();
        const int previousThreadCount = pool->maxThreadCount();
        pool->setMaxThreadCount(1);
        QSemaphore started, proceed;
        auto blocker = QtConcurrent::run([&] { started.release(); proceed.acquire(); });
        const auto unblock = [&] {
            proceed.release();
            blocker.waitForFinished();
            pool->setMaxThreadCount(previousThreadCount);
        };
        auto resumeWorker = qScopeGuard(unblock);
        QVERIFY(started.tryAcquire(1, 5000));
        projects->prepareScd(QUrl::fromLocalFile(source));
        QVERIFY(projects->scdBusy());
        QVERIFY(overlay->isVisible());
        QVERIFY(overlay->hasActiveFocus());
        const QString previousText = field->property("text").toString();
        QTest::mouseMove(window, QPoint(10, 100));
        QTest::mouseMove(window, position);
        QVERIFY(!field->property("hovered").toBool());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, position);
        QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, position);
        for (const char key : QByteArray("blocked"))
            QTest::keyClick(window, key);
        QTest::keyClick(window, Qt::Key_Tab);
        QTest::keyClick(window, Qt::Key_Escape);
        QCOMPARE(field->property("text").toString(), previousText);
        QVERIFY(!field->hasActiveFocus());
        QVERIFY(overlay->hasActiveFocus());
        QVERIFY(dialog->property("visible").toBool());
        QSignalSpy browseClicks(browse, SIGNAL(clicked()));
        QVERIFY(browseClicks.isValid());
        auto *browseItem = qobject_cast<QQuickItem *>(browse);
        QVERIFY(browseItem && browseItem->isEnabled());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          browseItem->mapToScene(QPointF(browseItem->width() / 2, browseItem->height() / 2)).toPoint());
        QCOMPARE(browseClicks.count(), 0);

        unblock();
        resumeWorker.dismiss();
        QTRY_VERIFY(!projects->scdBusy());
        QVERIFY(!overlay->isVisible());
        QCOMPARE(projects->scdReady(), validScd);
        QCOMPARE(projects->scdError().isEmpty(), validScd);
        if (validScd) {
            auto *picker = window->findChild<QObject *>(QStringLiteral("dlg_new_project_ieds"));
            QVERIFY(picker);
            QVERIFY(QMetaObject::invokeMethod(picker, "close"));
        }
        QTest::mouseMove(window, QPoint(10, 100));
        QTest::mouseMove(window, position);
        QTRY_VERIFY(field->property("hovered").toBool());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, position);
        QTRY_VERIFY(field->hasActiveFocus());
    }
    void scdCreation_data(){
        QTest::addColumn<QString>("mode");
        for (const char *mode : {"station_remote_check", "master_station_simulation", "master_station_point_match", "sequence_forwarding"})
            QTest::newRow(mode) << QString(mode);
    }
    void creationWithoutScd_data() {
        QTest::addColumn<QString>("mode");
        QTest::addColumn<bool>("allowed");
        QTest::newRow("station-requires-scd") << QString("station_remote_check") << false;
        QTest::newRow("master-scd-optional") << QString("master_station_simulation") << true;
        QTest::newRow("forwarding-requires-scd") << QString("master_station_point_match") << false;
        QTest::newRow("sequence-requires-scd") << QString("sequence_forwarding") << false;
    }
    void creationWithoutScd() {
        QFETCH(QString, mode);
        QFETCH(bool, allowed);
        QTemporaryDir parent;
        auto data = request(parent.path()); data.mode = mode;
        QCOMPARE(ProjectMode::uiPolicy(mode).creationRequiresScd, !allowed);
        ImportPageState imports;
        auto *projects = qobject_cast<ProjectManagementState *>(imports.projects());
        QVERIFY(projects);
        const auto modes = projects->modes();
        const auto entry = std::find_if(modes.cbegin(), modes.cend(), [&mode](const QVariant &value) {
            return value.toMap().value("key").toString() == mode;
        });
        QVERIFY(entry != modes.cend());
        QCOMPARE(entry->toMap().value("creationRequiresScd").toBool(), !allowed);
        const auto result = ProjectCreationTask::create(data, {}, {});
        if (!allowed) {
            QVERIFY(!result.error.isEmpty());
            QVERIFY(result.directory.isEmpty());
            QVERIFY(QDir(parent.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty());
            return;
        }
        QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
        const auto overview = ProjectOverviewReader::read(result.directory);
        QVERIFY2(overview.isValid(), qPrintable(overview.error));
        QCOMPARE(overview.name, data.name);
        QCOMPARE(overview.mode, mode);
        QVERIFY(overview.files.isEmpty());
        QCOMPARE(scalar(result.directory + "/project.db", "SELECT COUNT(*) FROM ied").toInt(), 0);
        QCOMPARE(scalar(result.directory + "/project.db", "SELECT COUNT(*) FROM scd_point").toInt(), 0);
        QCOMPARE(scalar(result.directory + "/project.db", "SELECT COUNT(*) FROM master_point").toInt(), 0);
        QVERIFY(QDir(parent.path()).entryList({".newproject-*"}, QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty());
    }
    void optionalScdCreationRejectsInvalidInputsAndConflicts() {
        QTemporaryDir parent;
        auto data = request(parent.path(), "主站工程"); data.mode = "master_station_simulation";
        QVERIFY(!ProjectCreationTask::create(data, {}, {0}).error.isEmpty());
        auto invalid = data; invalid.mode = "unknown";
        QVERIFY(!ProjectCreationTask::create(invalid, {}, {}).error.isEmpty());
        QVERIFY(ProjectMode::uiPolicy(invalid.mode).creationRequiresScd);
        invalid = data; invalid.name = "../escape";
        QVERIFY(!ProjectCreationTask::create(invalid, {}, {}).error.isEmpty());
        invalid = data; invalid.parentDirectory = parent.filePath("missing");
        QVERIFY(!ProjectCreationTask::create(invalid, {}, {}).error.isEmpty());
        QVERIFY(QDir(parent.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty());
        auto a = QtConcurrent::run([data] { return ProjectCreationTask::create(data, {}, {}); });
        auto b = QtConcurrent::run([data] { return ProjectCreationTask::create(data, {}, {}); });
        a.waitForFinished(); b.waitForFinished();
        QVERIFY(a.result().error.isEmpty() != b.result().error.isEmpty());
        const auto database = parent.filePath(data.name + "/project.db");
        const auto original = contents(database);
        QVERIFY(!original.isEmpty());
        QVERIFY(!ProjectCreationTask::create(data, {}, {}).error.isEmpty());
        QCOMPARE(contents(database), original);
        data.name = "已有文件";
        QFile file(parent.filePath(data.name));
        QVERIFY(file.open(QIODevice::WriteOnly)); file.write("keep"); file.close();
        QVERIFY(!ProjectCreationTask::create(data, {}, {}).error.isEmpty());
        QCOMPARE(contents(file.fileName()), QByteArray("keep"));
        QVERIFY(QDir(parent.path()).entryList({".newproject-*"}, QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty());
    }
    void optionalScdFailureRequiresExplicitClear() {
        ProjectFixture fixture;
        QTemporaryDir parent;
        ImportPageState imports;
        auto *projects = qobject_cast<ProjectManagementState *>(imports.projects());
        QVERIFY(projects);
        projects->setParentDirectory(QUrl::fromLocalFile(parent.path()));
        const auto mode = QString("master_station_simulation");
        projects->prepareScd(QUrl::fromLocalFile(fixture.write("bad.scd", "<SCL>")));
        QTRY_VERIFY(!projects->scdBusy());
        QVERIFY(projects->scdSelected());
        QVERIFY(!projects->scdReady());
        QVERIFY(!projects->scdError().isEmpty());
        projects->createProject("主站工程", "测试站", "", "", mode, {});
        QVERIFY(!projects->creating());
        QVERIFY(!projects->message().isEmpty());
        QVERIFY(!QFileInfo::exists(parent.filePath("主站工程")));
        projects->clearScd();
        QVERIFY(!projects->scdSelected());
        QVERIFY(projects->scdError().isEmpty());
        projects->createProject("主站工程", "", "", "", mode, {});
        QVERIFY(!projects->creating());
        projects->createProject("主站工程", "测试站", "", "", mode, {0});
        QVERIFY(!projects->creating());
        QVERIFY(!QFileInfo::exists(parent.filePath("主站工程")));
        projects->createProject("主站工程", "测试站", "220kV", "无 SCD", mode, {});
        QVERIFY(projects->creating());
        QVERIFY(imports.busy());
        QTRY_VERIFY(imports.hasProject() && !imports.busy() && !projects->busy());
        QCOMPARE(imports.projectDirectory(), parent.filePath("主站工程"));
        QCOMPARE(imports.projectMode(), QString("主站模拟预验收"));
        const auto overview = ProjectOverviewReader::read(imports.projectDirectory());
        QVERIFY(overview.isValid());
        QVERIFY(overview.files.isEmpty());
        QCOMPARE(scalar(imports.projectDirectory() + "/project.db", "SELECT COUNT(*) FROM ied").toInt(), 0);
    }
    void qmlModeCardsAndCommunication() {
        ImportPageState imports;
        WorkflowState workflow;
        auto *projects = qobject_cast<ProjectManagementState *>(imports.projects());
        QVERIFY(projects);
        QQmlApplicationEngine engine;
        QList<QQmlError> warnings;
        connect(&engine, &QQmlApplicationEngine::warnings, this, [&warnings](const QList<QQmlError> &errors) { warnings += errors; });
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        std::function<QObject *(QObject *, const QString &)> find = [&](QObject *object, const QString &name) -> QObject * {
            if (object->objectName() == name) return object;
            for (auto *child : object->children()) if (auto *found = find(child, name)) return found;
            if (auto *item = qobject_cast<QQuickItem *>(object))
                for (auto *child : item->childItems()) if (auto *found = find(child, name)) return found;
            return nullptr;
        };
        auto *manager = find(window, "dlg_project_manager");
        QVERIFY(manager);
        auto *modeTitle = find(window, "lbl_project_mode_selection");
        QVERIFY(modeTitle);
        QVERIFY(!modeTitle->property("visible").toBool());
        QTRY_VERIFY(!projects->busy() && !imports.busy());
        QVERIFY(QMetaObject::invokeMethod(manager, "showNew"));
        QTRY_VERIFY(modeTitle->property("visible").toBool());
        auto *picker = qobject_cast<QQuickItem *>(find(window, "grp_new_project_modes"));
        auto *communication = find(window, "dlg_project_mode_diagram");
        auto *close = find(window, "btn_close_project_mode_diagram");
        QVERIFY(picker); QVERIFY(communication); QVERIFY(close);
        const auto capture = qEnvironmentVariable("PMG_QML_CREATION_CAPTURE_DIR");
        if (!capture.isEmpty()) QVERIFY(QDir().mkpath(capture));
        const QList<QStringList> required = {{"SCD", "RCD", "主站点表"}, {"主站点表"}, {"SCD", "RCD", "主站点表"}, {"SCD", "RCD", "主站点表"}};
        for (int index = 0; index < 4; ++index) {
            QSignalSpy rendered(window, &QQuickWindow::frameSwapped);
            window->requestUpdate();
            QVERIFY(rendered.wait(1000));
            auto *card = qobject_cast<QQuickItem *>(find(window, "rdo_project_mode_" + QString::number(index)));
            QVERIFY(card);
            QTRY_VERIFY(card->width() > 0 && card->height() > 0);
            const QRectF pickerBounds(0, 0, picker->width(), picker->height());
            const QRectF cardBounds = card->mapRectToItem(picker, QRectF(0, 0, card->width(), card->height()));
            QVERIFY(pickerBounds.contains(cardBounds));
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, card->mapToScene(QPointF(32, 32)).toPoint());
            QCOMPARE(picker->property("currentIndex").toInt(), index);
            QCOMPARE(manager->property("creationStep").toInt(), 0);
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, card->mapToScene(QPointF(32, 32)).toPoint());
            QVERIFY(card->property("checked").toBool());
            QCOMPARE(projects->modes()[index].toMap().value("requiredFiles").toStringList(), required[index]);
            // Viewing another mode must not change the selected creation mode.
            const int previewIndex = (index + 1) % 4;
            auto *button = find(window, "btn_project_mode_diagram_" + QString::number(previewIndex));
            QVERIFY(button);
            QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
            QTRY_VERIFY(communication->property("visible").toBool());
            QCOMPARE(picker->property("currentIndex").toInt(), index);
            const auto expected = projects->modes()[previewIndex].toMap();
            QCOMPARE(communication->property("title").toString(), expected.value("name").toString());
            auto *preview = find(window, "grp_project_mode_preview");
            QVERIFY(preview);
            QTRY_VERIFY(preview->property("item").value<QObject *>());
            auto *graphic = preview->property("item").value<QObject *>();
            QVERIFY(graphic);
            QCOMPARE(graphic->property("modeKey").toString(), expected.value("key").toString());
            QColor previous;
            for (int theme : {0, 1, 2}) {
                workflow.setTheme(theme);
                QTRY_VERIFY(graphic->property("color").value<QColor>() != previous);
                previous = graphic->property("color").value<QColor>();
                QList<QQuickItem *> pending{qobject_cast<QQuickItem *>(graphic)};
                QList<QQuickItem *> images;
                int remoteLabels = 0;
                while (!pending.isEmpty()) {
                    auto *item = pending.takeLast();
                    if (item->objectName() == "img_project_mode_device") images.append(item);
                    if (item->property("text").toString() == "通信网关机 / 远动机") ++remoteLabels;
                    pending.append(item->childItems());
                }
                QCOMPARE(remoteLabels, 1);
                QCOMPARE(images.size(), QList<int>({3, 5, 3, 2})[previewIndex]);
                for (auto *image : images) QTRY_COMPARE(image->property("status").toInt(), 1);
                QCOMPARE(picker->property("currentIndex").toInt(), index);
                if (!capture.isEmpty()) {
                    QTest::qWait(50);
                    QVERIFY(window->grabWindow().save(capture + "/diagram-" + QString::number(previewIndex) + "-" + QString::number(theme) + ".png"));
                }
            }
            QVERIFY(QMetaObject::invokeMethod(close, "clicked"));
            QTRY_VERIFY(!communication->property("visible").toBool());
        }
        auto *lastCard = qobject_cast<QQuickItem *>(find(window, "rdo_project_mode_3"));
        QVERIFY(lastCard);
        lastCard->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Left);
        QCOMPARE(picker->property("currentIndex").toInt(), 2);
        QTest::keyClick(window, Qt::Key_Left);
        QCOMPARE(picker->property("currentIndex").toInt(), 1);
        QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(picker->property("currentIndex").toInt(), 2);
        QTest::keyClick(window, Qt::Key_Down);
        QCOMPARE(picker->property("currentIndex").toInt(), 3);
        QCOMPARE(manager->property("creationStep").toInt(), 0);
        if (!capture.isEmpty()) {
            for (int theme : {0, 1, 2}) {
                workflow.setTheme(theme);
                QTest::qWait(50);
                QVERIFY(window->grabWindow().save(capture + "/cards-" + QString::number(theme) + ".png"));
            }
        }
        QVERIFY(QMetaObject::invokeMethod(find(window, "btn_confirm_project_mode"), "clicked"));
        QCOMPARE(manager->property("creationStep").toInt(), 1);
        QVERIFY(!modeTitle->property("visible").toBool());
        QVERIFY(!find(window, "grp_new_project_materials"));
        if (!capture.isEmpty()) {
            QTest::qWait(50);
            QVERIFY(window->grabWindow().save(capture + "/information.png"));
        }
        QStringList messages;
        for (const auto &warning : warnings) messages.append(warning.toString());
        QVERIFY2(warnings.isEmpty(), qPrintable(messages.join('\n')));
    }
    void qmlMasterCreationWithoutScd() {
        ProjectFixture fixture;
        QTemporaryDir parent;
        ImportPageState imports;
        WorkflowState workflow;
        auto *projects = qobject_cast<ProjectManagementState *>(imports.projects());
        QVERIFY(projects);
        projects->setParentDirectory(QUrl::fromLocalFile(parent.path()));
        QQmlApplicationEngine engine;
        QList<QQmlError> warnings;
        connect(&engine, &QQmlApplicationEngine::warnings, this, [&warnings](const QList<QQmlError> &errors) { warnings += errors; });
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        window->resize(1440, 900);
        std::function<QObject *(QObject *, const QString &)> find = [&](QObject *object, const QString &name) -> QObject * {
            if (object->objectName() == name) return object;
            for (auto *child : object->children()) if (auto *found = find(child, name)) return found;
            if (auto *item = qobject_cast<QQuickItem *>(object))
                for (auto *child : item->childItems()) if (auto *found = find(child, name)) return found;
            return nullptr;
        };
        auto *dialog = find(window, "dlg_project_manager"); QVERIFY(dialog);
        QTRY_VERIFY(!projects->busy() && !imports.busy());
        QVERIFY(QMetaObject::invokeMethod(dialog, "showNew"));
        auto *mode = find(window, "grp_new_project_modes"); QVERIFY(mode);
        auto *name = find(window, "le_new_project_name"); QVERIFY(name);
        auto *station = find(window, "le_new_project_station"); QVERIFY(station);
        auto *create = find(window, "btn_create_project"); QVERIFY(create);
        mode->setProperty("currentIndex", 1);
        auto *next = find(window, "btn_confirm_project_mode"); QVERIFY(next);
        QVERIFY(QMetaObject::invokeMethod(next, "clicked"));
        QCOMPARE(dialog->property("creationStep").toInt(), 1);
        QVERIFY(name->property("enabled").toBool());
        QVERIFY(station->property("enabled").toBool());
        QVERIFY(!create->property("enabled").toBool());
        name->setProperty("text", "无 SCD 主站工程");
        QVERIFY(!create->property("enabled").toBool());
        station->setProperty("text", "测试站");
        QTRY_VERIFY(create->property("enabled").toBool());
        for (const int index : {0, 2, 3}) {
            mode->setProperty("currentIndex", index);
            QTRY_VERIFY(!create->property("enabled").toBool());
            QVERIFY(!name->property("enabled").toBool());
        }
        mode->setProperty("currentIndex", 1);
        QTRY_VERIFY(create->property("enabled").toBool());
        projects->prepareScd(QUrl::fromLocalFile(fixture.write("bad.scd", "<SCL>")));
        QTRY_VERIFY(!projects->scdBusy());
        QVERIFY(projects->scdSelected());
        QVERIFY(!projects->scdError().isEmpty());
        QVERIFY(!create->property("enabled").toBool());
        auto *clear = find(window, "btn_clear_new_project_scd"); QVERIFY(clear);
        QVERIFY(clear->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(clear, "clicked"));
        QVERIFY(!projects->scdSelected());
        QCOMPARE(name->property("text").toString(), QString("无 SCD 主站工程"));
        QCOMPARE(station->property("text").toString(), QString("测试站"));
        QTRY_VERIFY(create->property("enabled").toBool());
        const auto capture = qEnvironmentVariable("PMG_QML_MASTER_CREATION_CAPTURE");
        if (!capture.isEmpty()) {
            QTest::qWait(100);
            QVERIFY(window->grabWindow().save(capture));
        }
        QSignalSpy creationNotice(&imports, &ImportPageState::importSucceeded);
        QVERIFY(QMetaObject::invokeMethod(create, "clicked"));
        QVERIFY(projects->creating());
        QTRY_VERIFY(imports.hasProject() && !imports.busy() && !projects->busy());
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(imports.projectDirectory(), parent.filePath("无 SCD 主站工程"));
        QCOMPARE(imports.projectMode(), QString("主站模拟预验收"));
        QVERIFY(ProjectOverviewReader::read(imports.projectDirectory()).files.isEmpty());
        QCOMPARE(scalar(imports.projectDirectory() + "/project.db", "SELECT COUNT(*) FROM ied").toInt(), 0);
        QTRY_COMPARE(creationNotice.size(), 1);
        QVERIFY(!creationNotice.first().first().toString().contains("SCD 导入成功"));
        QVERIFY(creationNotice.first().first().toString().contains("主站点表"));
        for (const auto &warning : warnings) qWarning() << warning;
        QCOMPARE(warnings.size(), 0);
    }
    void scdCreation(){
        QFETCH(QString, mode);
        ProjectFixture fixture; QTemporaryDir parent;
        const auto source = creationScd(fixture);
        const auto prepared = ProjectCreationTask::prepareScd(source);
        QVERIFY2(prepared.isValid(), qPrintable(prepared.error));
        QCOMPARE(prepared.information.value("name").toString(), QString("大同"));
        QCOMPARE(prepared.information.value("description").toString(), QString("测试工程说明"));
        QCOMPARE(prepared.information.value("voltage").toString(), QString("220kV"));
        QCOMPARE(prepared.information.value("manufacturers").toString(), QString("Example"));
        QCOMPARE(prepared.ieds.size(), 2);
        QVERIFY(prepared.recognitionSummary.contains(QStringLiteral("SCD 解析检查")));
        const auto original = contents(source);
        QVERIFY(QFile::remove(source)); // Creation consumes the selected stable snapshot.
        auto data = request(parent.path(), "SCD工程"); data.mode = mode;
        const auto result = ProjectCreationTask::create(data, prepared.prepared, {1});
        QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
        const auto overview = ProjectOverviewReader::read(result.directory);
        QVERIFY2(overview.isValid(), qPrintable(overview.error));
        QCOMPARE(overview.mode, mode); QCOMPARE(overview.files.size(), 1);
        const auto registered = overview.files.first().value("file_path").toString();
        QVERIFY(registered.startsWith(result.directory + "/files/scd/"));
        QCOMPARE(contents(registered), original);
        QCOMPARE(overview.counts.value(1).value("遥信"), qint64(1));
        QCOMPARE(scalar(result.directory + "/project.db", "SELECT name FROM ied").toString(), QString("IED2"));
        QSettings info(result.directory + "/project_info.ini", QSettings::IniFormat);
        QCOMPARE(info.value("Info/manufacturer").toString(), QString("Example"));
        QVERIFY(QDir(parent.path()).entryList({".newproject-*"}, QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty());
    }
    void largeScdReadAndSelectedCreation_data() {
        QTest::addColumn<QString>("fieldFile");
        QTest::addColumn<int>("expectedIeds");
        QTest::addColumn<int>("expectedPoints");
        QTest::newRow("synthetic-instances") << QString() << 2 << 2;
        const auto fieldFile = qEnvironmentVariable("PMG_SCD_REGRESSION_FILE");
        if (!fieldFile.isEmpty())
            QTest::newRow("datong-station") << fieldFile << 176 << 86524;
    }
    void largeScdReadAndSelectedCreation() {
        QFETCH(QString, fieldFile);
        QFETCH(int, expectedIeds);
        QFETCH(int, expectedPoints);
        ProjectFixture fixture;
        QTemporaryDir parent;
        QString source = fieldFile;
        if (source.isEmpty()) {
            auto xml = contents(creationScd(fixture));
            QByteArray instance = "<LN lnClass=\"GGIO\" inst=\"1\" lnType=\"T\"><DOI name=\"Ind\" desc=\"实例信号\">";
            for (int i = 0; i < 20000; ++i)
                instance += "<SDI name=\"nested\"><DAI name=\"stVal\"><Val>true</Val></DAI></SDI>";
            instance += "</DOI></LN>";
            xml.replace("<LN lnClass=\"GGIO\" inst=\"1\" lnType=\"T\"/>", instance);
            source = fixture.write("large.scd", xml);
        }
        ImportPageState imports;
        auto *projects = qobject_cast<ProjectManagementState *>(imports.projects());
        QVERIFY(projects);
        projects->setParentDirectory(QUrl::fromLocalFile(parent.path()));
        projects->prepareScd(QUrl::fromLocalFile(source));
        QVERIFY(projects->scdBusy());
        QTRY_VERIFY_WITH_TIMEOUT(!projects->scdBusy(), 60000);
        QVERIFY2(projects->scdReady(), qPrintable(projects->scdError()));
        const auto ieds = projects->scdIeds();
        QCOMPARE(ieds.size(), expectedIeds);
        int points = 0, selected = -1;
        for (int i = 0; i < ieds.size(); ++i) {
            const int count = ieds.at(i).toMap().value("count").toInt();
            points += count;
            if (selected < 0 && count > 0) selected = i;
        }
        QCOMPARE(points, expectedPoints);
        QVERIFY(selected >= 0);
        QVERIFY(projects->scdRecognitionSummary().contains("SCD 解析检查"));
        QVERIFY(!imports.hasProject());
        QVERIFY(QDir(parent.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty());
        projects->createProject("大文件工程", "测试站", "500kV", "", "station_remote_check", {selected});
        QTRY_VERIFY_WITH_TIMEOUT(!projects->creating(), 60000);
        QTRY_VERIFY_WITH_TIMEOUT(imports.hasProject() && !imports.busy(), 60000);
        const auto database = imports.projectDirectory() + "/project.db";
        QCOMPARE(scalar(database, "SELECT COUNT(*) FROM ied").toInt(), 1);
        QCOMPARE(scalar(database, "SELECT COUNT(*) FROM scd_point").toInt(), ieds.at(selected).toMap().value("count").toInt());
        imports.closeProject();
        QVERIFY(!imports.hasProject());
    }
    void scdFailuresAndMandatorySelection(){
        ProjectFixture fixture; QTemporaryDir parent;
        QVERIFY(!ProjectCreationTask::prepareScd({}).isValid());
        QVERIFY(!ProjectCreationTask::prepareScd(fixture.source.filePath("missing.scd")).isValid());
        QVERIFY(!ProjectCreationTask::prepareScd(fixture.write("bad.scd", "<SCL>")).isValid());
        QVERIFY(!ProjectCreationTask::prepareScd(fixture.write("wrong.scd", "<other/>")).isValid());
        auto data = request(parent.path());
        QVERIFY(!ProjectCreationTask::create(data, {}, {}).error.isEmpty());
        const auto empty = ProjectCreationTask::prepareScd(fixture.write("empty.scd", "<SCL/>"));
        QVERIFY(!empty.isValid());
        QVERIFY(QDir(parent.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty());
        ImportPageState imports; auto *projects = qobject_cast<ProjectManagementState *>(imports.projects());
        projects->setParentDirectory(QUrl::fromLocalFile(parent.path()));
        for (const auto &mode : projects->modes()) {
            if (!mode.toMap().value("creationRequiresScd").toBool()) continue;
            projects->createProject("blocked", "站", "", "", mode.toMap().value("key").toString(), {});
            QVERIFY(!projects->creating()); QVERIFY(!QFileInfo::exists(parent.filePath("blocked")));
        }
        const auto source = creationScd(fixture);
        projects->prepareScd(QUrl::fromLocalFile(source));projects->clearScd();QTRY_VERIFY(!projects->scdBusy());
        QVERIFY(!projects->scdReady());
        projects->prepareScd(QUrl::fromLocalFile(source));QTRY_VERIFY(!projects->scdBusy());QVERIFY(projects->scdReady());
        projects->prepareScd(QUrl::fromLocalFile(fixture.source.filePath("missing.scd")));QTRY_VERIFY(!projects->scdBusy());
        QVERIFY(!projects->scdReady());QVERIFY(!projects->scdError().isEmpty());
        const auto prepared = ProjectCreationTask::prepareScd(source);
        QVERIFY(!ProjectCreationTask::create(data, prepared.prepared, {}).error.isEmpty());
        QVERIFY(!ProjectCreationTask::create(data, prepared.prepared, {-1}).error.isEmpty());
        QVERIFY(!ProjectCreationTask::create(data, prepared.prepared, {0, 0}).error.isEmpty());
        QVERIFY(!ProjectCreationTask::create(data, prepared.prepared, {99}).error.isEmpty());
        auto optional = data; optional.mode = "master_station_simulation";
        QVERIFY(!ProjectCreationTask::create(optional, prepared.prepared, {}).error.isEmpty());
        QVERIFY(!ProjectCreationTask::create(optional, prepared.prepared, {0, 0}).error.isEmpty());
        QVERIFY(QDir(parent.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty());
        auto a = QtConcurrent::run([=] { return ProjectCreationTask::create(data, prepared.prepared, {0, 1}); });
        auto b = QtConcurrent::run([=] { return ProjectCreationTask::create(data, prepared.prepared, {0, 1}); });
        a.waitForFinished(); b.waitForFinished();
        QVERIFY(a.result().error.isEmpty() != b.result().error.isEmpty());
        const auto bytes = contents(parent.filePath(data.name + "/project.db"));
        QVERIFY(!ProjectCreationTask::create(data, prepared.prepared, {0, 1}).error.isEmpty());
        QCOMPARE(contents(parent.filePath(data.name + "/project.db")), bytes);
        QVERIFY(QDir(parent.path()).entryList({".newproject-*"}, QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty());
    }
    void publishRejectsExternalFilePaths(){
        QTemporaryDir parent;
        auto data = request(parent.path());
        QVERIFY(!ProjectSessionRepository::publishCreated(parent.path(), data).error.isEmpty());
        QTemporaryDir staging(parent.filePath(".newproject-scd-XXXXXX"));
        QVERIFY(staging.isValid());
        auto stagedRequest = data; stagedRequest.parentDirectory = staging.path();
        const auto created = ProjectSessionRepository::create(stagedRequest);
        QVERIFY(created.error.isEmpty());
        const auto connection = QUuid::createUuid().toString();
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE", connection);
            db.setDatabaseName(created.directory + "/project.db"); QVERIFY(db.open());
            ProjectStore store; store.setDatabase(db);
            QVERIFY(store.saveProjectFile(1, "1", "external.scd", "/outside/external.scd") > 0);
        }
        QSqlDatabase::removeDatabase(connection);
        const auto result = ProjectSessionRepository::publishCreated(created.directory, data);
        QVERIFY(!result.error.isEmpty()); QVERIFY(result.directory.isEmpty());
        QVERIFY(!QFileInfo::exists(parent.filePath(data.name)));
        const auto original = ProjectOverviewReader::read(created.directory);
        QVERIFY(original.isValid());
        QCOMPARE(original.files.first().value("file_path").toString(), QString("/outside/external.scd"));
    }
    void previewSelectionAndErrors(){
        QTemporaryDir dir;
        const auto first = ProjectSessionRepository::create(request(dir.path(), "大同"));
        const auto second = ProjectSessionRepository::create(request(dir.path(), "金山卫"));
        QVERIFY(first.error.isEmpty()); QVERIFY(second.error.isEmpty());
        const auto connection = QUuid::createUuid().toString();
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE", connection);
            db.setDatabaseName(first.directory + "/project.db"); QVERIFY(db.open());
            ProjectStore store; store.setDatabase(db);
            QVERIFY(store.saveProjectFile(2, "1", "points.rcd", "/original/points.rcd") > 0);
        }
        QSqlDatabase::removeDatabase(connection);
        const auto bytes = contents(first.directory + "/project.db");
        ImportPageState imports;
        auto *projects = qobject_cast<ProjectManagementState *>(imports.projects());
        projects->selectProject(first.directory);
        QTRY_VERIFY(!projects->previewBusy());
        QVERIFY2(projects->previewError().isEmpty(), qPrintable(projects->previewError()));
        QCOMPARE(projects->details().value("name").toString(), QString("大同"));
        QCOMPARE(projects->details().value("station").toString(), QString("测试变电站"));
        QCOMPARE(projects->details().value("voltage").toString(), QString("220 kV"));
        QVERIFY(!projects->details().value("createdAt").toString().isEmpty());
        const auto files = projects->details().value("files").toList();
        QCOMPARE(files.size(), 4);
        QCOMPARE(files[1].toMap().value("path").toString(), QString("/original/points.rcd"));
        QVERIFY(files[0].toMap().value("path").toString().isEmpty());
        QVERIFY(!imports.hasProject());
        QVERIFY(projects->recentProjects().isEmpty());
        QCOMPARE(contents(first.directory + "/project.db"), bytes);
        projects->selectProject(first.directory);
        projects->selectProject(second.directory);
        QTRY_VERIFY(!projects->previewBusy());
        QCOMPARE(projects->details().value("name").toString(), QString("金山卫"));
        projects->selectProject(dir.filePath("missing"));
        QTRY_VERIFY(!projects->previewBusy());
        QVERIFY(!projects->previewError().isEmpty());
        QVERIFY(projects->details().isEmpty());
        QFile corrupt(dir.filePath("bad"));
        QVERIFY(QDir().mkpath(dir.filePath("damaged")));
        corrupt.setFileName(dir.filePath("damaged/project.db"));
        QVERIFY(corrupt.open(QIODevice::WriteOnly)); corrupt.write("not sqlite"); corrupt.close();
        projects->selectProject(dir.filePath("damaged"));
        QTRY_VERIFY(!projects->previewBusy());
        QVERIFY(!projects->previewError().isEmpty()); QVERIFY(projects->details().isEmpty());
        projects->selectProject(first.directory);
        projects->selectProject({});
        QTRY_VERIFY(!projects->previewBusy());
        QTest::qWait(50);
        QVERIFY(projects->details().isEmpty());
        QVERIFY(projects->selectedPath().isEmpty());
        projects->selectProject(first.directory);
        QTRY_VERIFY(!projects->previewBusy());
        QCOMPARE(projects->details().value("name").toString(), QString("大同"));
    }
    void startupEntryAndFailedOpen(){
        QTemporaryDir dir;
        ImportPageState imports;
        WorkflowState workflow;
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        auto *dialog = window->findChild<QObject *>("dlg_project_manager");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("visible").toBool());
        QVERIFY(!window->property("workspaceReady").toBool());
        const auto screenshot = qEnvironmentVariable("PMG_QML_STARTUP_CAPTURE");
        if (!screenshot.isEmpty()) {
            QTest::qWait(100);
            QVERIFY(window->grabWindow().save(screenshot));
        }
        imports.openProject(QUrl::fromLocalFile(dir.filePath("missing")));
        QTRY_VERIFY(!imports.busy());
        QVERIFY(!imports.error().isEmpty());
        QVERIFY(dialog->property("visible").toBool());
        QVERIFY(!window->property("workspaceReady").toBool());
        QVERIFY(window->isVisible());
        QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        QTRY_VERIFY(!window->isVisible());
        QCOMPARE(warnings.size(), 0);
    }
    void stateLifecycleAndQml(){
        ProjectFixture scdFixture; const auto scd = creationScd(scdFixture);
        QTemporaryDir dir;ImportPageState imports;WorkflowState workflow;auto *projects=qobject_cast<ProjectManagementState*>(imports.projects());QVERIFY(projects);projects->setParentDirectory(QUrl::fromLocalFile(dir.path()));
        projects->prepareScd(QUrl::fromLocalFile(scd));QTRY_VERIFY(!projects->scdBusy());QVERIFY(projects->scdReady());
        projects->createProject("当前工程","测试站","220kV","","station_remote_check",{0, 1});QVERIFY(projects->creating());QVERIFY(imports.busy());imports.closeProject();QVERIFY(projects->creating());
        QTRY_VERIFY(imports.hasProject());QTRY_VERIFY(!projects->busy());QCOMPARE(projects->recentProjects().size(),1);QVERIFY(!imports.busy());const auto original=imports.projectDirectory();
        auto*network=qobject_cast<NetworkPageState*>(imports.network());QTRY_VERIFY(!network->busy());auto*report=qobject_cast<ReportPageState*>(imports.report());report->refresh();QTRY_VERIFY(!report->busy());QVERIFY(report->message().isEmpty());
        imports.openProject(QUrl::fromLocalFile(dir.filePath("missing")));QTRY_VERIFY(!imports.busy());QCOMPARE(imports.projectDirectory(),original);QCOMPARE(projects->recentProjects().size(),1);
        projects->createProject("当前工程","","","","station_remote_check",{});QTRY_VERIFY(!projects->busy());QCOMPARE(imports.projectDirectory(),original);QVERIFY(!projects->message().isEmpty());
        imports.refresh();QTRY_VERIFY(!imports.busy());
        QQmlApplicationEngine engine;QList<QQmlError> warnings;connect(&engine,&QQmlApplicationEngine::warnings,this,[&](const QList<QQmlError>&w){warnings+=w;});engine.setInitialProperties({{"imports",QVariant::fromValue(&imports)},{"workflow",QVariant::fromValue(&workflow)}});engine.load(QUrl("qrc:/qml/workflowshell.qml"));QVERIFY(!engine.rootObjects().isEmpty());auto*window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(window);window->resize(1920,1000);QTest::qWait(100);
        std::function<QObject*(QObject*,const QString&)> find=[&](QObject*o,const QString&name)->QObject*{if(o->objectName()==name)return o;for(auto*c:o->children())if(auto*r=find(c,name))return r;if(auto*i=qobject_cast<QQuickItem*>(o))for(auto*c:i->childItems())if(auto*r=find(c,name))return r;return nullptr;};
        auto*button=find(window,"btn_recent_projects");QVERIFY(button);QVERIFY(QMetaObject::invokeMethod(button,"clicked"));auto*dialog=find(window,"dlg_project_manager");QVERIFY(dialog);QTRY_VERIFY(dialog->property("visible").toBool());QTRY_VERIFY(!projects->busy());
        QTRY_VERIFY(!projects->previewBusy());
        QCOMPARE(projects->details().value("name").toString(), QString("当前工程"));
        QVERIFY(!projects->details().value("path").toString().isEmpty());
        const auto reviewCapture=qEnvironmentVariable("PMG_QML_MANAGER_CAPTURE");
        if(!reviewCapture.isEmpty()) {
            window->resize(1586, 992); QTest::qWait(100);
            QVERIFY(window->grabWindow().save(reviewCapture));
            workflow.setTheme(2); window->resize(820, 600); QTest::qWait(100);
            QVERIFY(window->grabWindow().save(reviewCapture+".compact.png"));
            workflow.setTheme(0); window->resize(1586, 992);
        }
        auto *selectedRow=find(window,"btn_recent_project_0");QVERIFY(selectedRow);
        QVERIFY(QMetaObject::invokeMethod(selectedRow,"clicked"));QTRY_VERIFY(!projects->previewBusy());
        QCOMPARE(imports.projectDirectory(),original);
        auto *openSelected=find(window,"btn_open_selected_project");QVERIFY(openSelected);
        QVERIFY(openSelected->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(openSelected,"clicked"));QTRY_VERIFY(!imports.busy());
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(imports.projectDirectory(),original);
        QVERIFY(QMetaObject::invokeMethod(dialog,"showNew"));workflow.setTheme(2);QTest::qWait(30);workflow.setTheme(0);QTest::qWait(30);
        const auto screenshot=qEnvironmentVariable("PMG_QML_PROJECT_CAPTURE");
        if(!screenshot.isEmpty()) {
            QVERIFY(window->grabWindow().save(screenshot));
            window->resize(820,600);workflow.setTheme(2);QTest::qWait(50);
            QVERIFY(window->grabWindow().save(screenshot+".compact.png"));
            window->resize(1440,900);workflow.setTheme(0);QTest::qWait(50);
        }auto*nameField=find(window,"le_new_project_name");auto*mode=find(window,"grp_new_project_modes");auto*create=find(window,"btn_create_project");QVERIFY(nameField);QVERIFY(mode);QVERIFY(create);
        QVERIFY(!create->property("enabled").toBool());
        auto *confirmMode=find(window,"btn_confirm_project_mode");QVERIFY(confirmMode);
        auto *nextMode=find(window,"rdo_project_mode_1");QVERIFY(nextMode);
        const int initialMode=mode->property("currentIndex").toInt();
        QVERIFY(QMetaObject::invokeMethod(nextMode,"clicked"));
        QTRY_COMPARE(mode->property("currentIndex").toInt(), (initialMode+1)%4);
        QVERIFY(QMetaObject::invokeMethod(confirmMode,"clicked"));
        QCOMPARE(dialog->property("creationStep").toInt(),1);
        QVERIFY(!create->property("enabled").toBool());
        QTRY_VERIFY(!projects->busy());
        projects->prepareScd(QUrl::fromLocalFile(scd));QTRY_VERIFY(!projects->scdBusy());QVERIFY(projects->scdReady());
        QCOMPARE(projects->scdIeds().size(), 2);
        QCOMPARE(nameField->property("text").toString(),QString("大同"));
        QCOMPARE(find(window,"le_new_project_station")->property("text").toString(),QString("大同"));
        QCOMPARE(find(window,"le_new_project_voltage")->property("text").toString(),QString("220kV"));
        auto *iedPicker = find(window, "dlg_new_project_ieds"); QVERIFY(iedPicker);
        QTRY_VERIFY(iedPicker->property("visible").toBool());
        auto *toggleIeds = find(window, "btn_new_project_toggle_ieds"); QVERIFY(toggleIeds);
        QVERIFY(QMetaObject::invokeMethod(toggleIeds, "clicked"));
        auto *confirmIeds = find(window, "btn_confirm_new_project_ieds"); QVERIFY(confirmIeds);
        QVERIFY(!confirmIeds->property("enabled").toBool());
        QVERIFY(create->property("enabled").toBool());
        auto *cancelIeds = find(window, "btn_cancel_new_project_ieds"); QVERIFY(cancelIeds);
        QVERIFY(QMetaObject::invokeMethod(cancelIeds, "clicked"));
        QTRY_VERIFY(!iedPicker->property("visible").toBool());
        QVERIFY(create->property("enabled").toBool());
        auto *chooseIeds = find(window, "btn_choose_project_ieds"); QVERIFY(chooseIeds);
        QVERIFY(QMetaObject::invokeMethod(chooseIeds, "clicked"));
        QTRY_VERIFY(iedPicker->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(toggleIeds, "clicked"));
        QVERIFY(create->property("enabled").toBool());
        auto *secondIed = find(window, "chk_new_project_ied_1"); QVERIFY(secondIed);
        QVERIFY(QMetaObject::invokeMethod(secondIed, "clicked"));
        QVERIFY(QMetaObject::invokeMethod(confirmIeds, "clicked"));
        QTRY_VERIFY(!iedPicker->property("visible").toBool());
        QVERIFY(create->property("enabled").toBool());
        if(!screenshot.isEmpty()) {
            const int previousTheme = workflow.theme();
            workflow.setTheme(1);
            QTest::qWait(50);
            QVERIFY(window->grabWindow().save(screenshot+".form.png"));
            workflow.setTheme(previousTheme);
        }
        QSignalSpy importSuccess(&imports, &ImportPageState::importSucceeded);
        nameField->setProperty("text","界面工程");mode->setProperty("currentIndex",1);QVERIFY(create->property("enabled").toBool());QVERIFY(QMetaObject::invokeMethod(create,"clicked"));QVERIFY(projects->creating());window->close();QVERIFY(window->isVisible());QTRY_COMPARE(imports.projectDirectory(),dir.filePath("界面工程"));QTRY_VERIFY(!projects->busy());QVERIFY(!dialog->property("visible").toBool());QCOMPARE(imports.projectMode(),QString("主站模拟预验收"));
        QTRY_COMPARE(importSuccess.size(), 1);
        QCOMPARE(scalar(imports.projectDirectory() + "/project.db", "SELECT name FROM ied").toString(), QString("IED2"));
        QVERIFY(importSuccess.first().first().toString().contains("SCD 导入成功"));
        auto *successDialog = find(window, "dlg_workflow_message"); QVERIFY(successDialog);
        QTRY_VERIFY(successDialog->property("visible").toBool());
        QCOMPARE(successDialog->property("title").toString(), QString("导入成功"));
        QVERIFY(QMetaObject::invokeMethod(successDialog, "close"));
        for(const auto&w:warnings)qWarning()<<w;QCOMPARE(warnings.size(),0);
        projects->selectProject(original);QTRY_VERIFY(!projects->previewBusy());
        auto *remove=find(window,"btn_remove_recent");QVERIFY(remove);
        QVERIFY(QMetaObject::invokeMethod(remove,"clicked"));QTRY_VERIFY(!projects->busy());QCOMPARE(projects->recentProjects().size(),1);QVERIFY(QFileInfo::exists(original+"/project.db"));imports.closeProject();QVERIFY(!imports.hasProject());
    }
    void selectedProjectPresentation(){
        QTemporaryDir directory(QDir::tempPath() + "/pmg-review-XXXXXX");
        ImportPageState imports;
        WorkflowState workflow;
        auto *projects = qobject_cast<ProjectManagementState *>(imports.projects());
        projects->refresh(); QTRY_VERIFY(!projects->busy());
        const auto previous = projects->recentProjects();
        for (const auto &entry : previous) {
            projects->removeRecent(entry.toMap().value("path").toString()); QTRY_VERIFY(!projects->busy());
        }
        QString selected;
        for (const QString &name : {QString("上海金山凌波变"), QString("上海金山卫"), QString("大同")}) {
            auto data = request(directory.path(), name);
            data.station = name + "变电站"; data.voltage = name == "大同" ? "500 kV" : "35 kV";
            data.mode = "sequence_forwarding";
            const auto created = ProjectSessionRepository::create(data);
            QVERIFY2(created.error.isEmpty(), qPrintable(created.error));
            selected = created.directory;
            projects->remember(selected); QTRY_VERIFY(!projects->busy());
        }
        const auto connection = QUuid::createUuid().toString();
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE", connection);
            db.setDatabaseName(selected + "/project.db"); QVERIFY(db.open());
            ProjectStore store; store.setDatabase(db);
            QVERIFY(store.saveProjectFile(1, "1", "station.scd", selected + "/files/scd/station.scd") > 0);
            QVERIFY(store.saveProjectFile(2, "1", "points.rcd", selected + "/files/rcd/points.rcd") > 0);
            QVERIFY(store.saveProjectFile(4, "1", "主站点表.xlsx", selected + "/files/point/主站点表.xlsx") > 0);
        }
        QSqlDatabase::removeDatabase(connection);
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        QTRY_VERIFY(!projects->busy());
        projects->selectProject(selected); QTRY_VERIFY(!projects->previewBusy());
        QCOMPARE(projects->details().value("name").toString(), QString("大同"));
        QVERIFY(!imports.hasProject());
        window->resize(1586, 992); QTest::qWait(100);
        const auto capture = qEnvironmentVariable("PMG_QML_REVIEW_CAPTURE");
        if (!capture.isEmpty()) QVERIFY(window->grabWindow().save(capture));
        QCOMPARE(warnings.size(), 0);
    }
};
QTEST_MAIN(QmlProjectManagementTest)
#include "qmlprojectmanagementtest.moc"
