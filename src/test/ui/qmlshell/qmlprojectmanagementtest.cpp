#include "store/facade/projectsessionrepository.h"
#include "store/metadata/recentprojectrepository.h"
#include "store/metadata/projectoverviewreader.h"
#include "store/metadata/projectstore.h"
#include "ui/qml/importpagestate.h"
#include "ui/qml/projectmanagementstate.h"
#include "ui/qml/workflowstate.h"
#include "test/projectdata/qmlimportfixture.h"
#include "projectdata/import/projectcreationtask.h"
#include "ui/qml/networkpagestate.h"
#include "ui/qml/reportpagestate.h"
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
#include <QUuid>

class QmlProjectManagementTest final : public QObject {
    Q_OBJECT
    static NewProjectRequest request(const QString&parent,const QString&name="新工程"){
        return {parent,name,"测试变电站","220 kV","工程测试","station_remote_check"};
    }
    static QByteArray contents(const QString &path){QFile f(path);if(!f.open(QIODevice::ReadOnly))return {};return f.readAll();}
    static QString creationScd(ProjectFixture &fixture) {
        auto data = contents(fixture.scd());
        data.replace("<IED name=", "<IED manufacturer=\"Example\" name=");
        data.insert(data.indexOf("<IED"), "<Substation name=\"大同\" desc=\"测试工程说明\"/>");
        return fixture.write("大同220kV.scd", data);
    }
private slots:
    void initTestCase(){QQuickStyle::setStyle("Basic");QStandardPaths::setTestModeEnabled(true);QCoreApplication::setApplicationName("QmlProjectManagementTest-"+QUuid::createUuid().toString(QUuid::WithoutBraces));}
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
    void discardedOpenDoesNotRegister(){
        QTemporaryDir dir;const auto created=ProjectSessionRepository::create(request(dir.path()));QVERIFY(created.error.isEmpty());
        ImportPageState imports;auto*projects=qobject_cast<ProjectManagementState*>(imports.projects());
        imports.openProject(QUrl::fromLocalFile(created.directory));imports.closeProject();QTRY_VERIFY(!imports.busy());QVERIFY(!imports.hasProject());
        projects->refresh();QTRY_VERIFY(!projects->busy());QVERIFY(projects->recentProjects().isEmpty());
    }
    void scdCreation_data(){
        QTest::addColumn<QString>("mode");
        for (const char *mode : {"station_remote_check", "master_station_simulation", "master_station_point_match", "sequence_forwarding"})
            QTest::newRow(mode) << QString(mode);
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
        const auto original = contents(source);
        QVERIFY(QFile::remove(source)); // Creation consumes the selected stable snapshot.
        auto data = request(parent.path(), "SCD工程"); data.mode = mode;
        const auto result = ProjectCreationTask::create(data, prepared.prepared);
        QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
        const auto overview = ProjectOverviewReader::read(result.directory);
        QVERIFY2(overview.isValid(), qPrintable(overview.error));
        QCOMPARE(overview.mode, mode); QCOMPARE(overview.files.size(), 1);
        const auto registered = overview.files.first().value("file_path").toString();
        QVERIFY(registered.startsWith(result.directory + "/files/scd/"));
        QCOMPARE(contents(registered), original);
        QCOMPARE(overview.counts.value(1).value("遥信"), qint64(2));
        QSettings info(result.directory + "/project_info.ini", QSettings::IniFormat);
        QCOMPARE(info.value("Info/manufacturer").toString(), QString("Example"));
        QVERIFY(QDir(parent.path()).entryList({".newproject-*"}, QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty());
    }
    void scdFailuresAndMandatorySelection(){
        ProjectFixture fixture; QTemporaryDir parent;
        QVERIFY(!ProjectCreationTask::prepareScd({}).isValid());
        QVERIFY(!ProjectCreationTask::prepareScd(fixture.source.filePath("missing.scd")).isValid());
        QVERIFY(!ProjectCreationTask::prepareScd(fixture.write("bad.scd", "<SCL>")).isValid());
        QVERIFY(!ProjectCreationTask::prepareScd(fixture.write("wrong.scd", "<other/>")).isValid());
        auto data = request(parent.path());
        QVERIFY(!ProjectCreationTask::create(data, {}).error.isEmpty());
        const auto empty = ProjectCreationTask::prepareScd(fixture.write("empty.scd", "<SCL/>"));
        QVERIFY(empty.isValid());
        QVERIFY(!ProjectCreationTask::create(data, empty.prepared).error.isEmpty());
        QVERIFY(QDir(parent.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty());
        ImportPageState imports; auto *projects = qobject_cast<ProjectManagementState *>(imports.projects());
        projects->setParentDirectory(QUrl::fromLocalFile(parent.path()));
        for (const auto &mode : projects->modes()) {
            projects->createProject("blocked", "站", "", "", mode.toMap().value("key").toString());
            QVERIFY(!projects->creating()); QVERIFY(!QFileInfo::exists(parent.filePath("blocked")));
        }
        const auto source = creationScd(fixture);
        projects->prepareScd(QUrl::fromLocalFile(source));projects->clearScd();QTRY_VERIFY(!projects->scdBusy());
        QVERIFY(!projects->scdReady());
        projects->prepareScd(QUrl::fromLocalFile(source));QTRY_VERIFY(!projects->scdBusy());QVERIFY(projects->scdReady());
        projects->prepareScd(QUrl::fromLocalFile(fixture.source.filePath("missing.scd")));QTRY_VERIFY(!projects->scdBusy());
        QVERIFY(!projects->scdReady());QVERIFY(!projects->scdError().isEmpty());
        const auto prepared = ProjectCreationTask::prepareScd(source);
        auto a = QtConcurrent::run([=] { return ProjectCreationTask::create(data, prepared.prepared); });
        auto b = QtConcurrent::run([=] { return ProjectCreationTask::create(data, prepared.prepared); });
        a.waitForFinished(); b.waitForFinished();
        QVERIFY(a.result().error.isEmpty() != b.result().error.isEmpty());
        const auto bytes = contents(parent.filePath(data.name + "/project.db"));
        QVERIFY(!ProjectCreationTask::create(data, prepared.prepared).error.isEmpty());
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
        projects->createProject("当前工程","测试站","220kV","","station_remote_check");QVERIFY(projects->creating());QVERIFY(imports.busy());imports.closeProject();QVERIFY(projects->creating());
        QTRY_VERIFY(imports.hasProject());QTRY_VERIFY(!projects->busy());QCOMPARE(projects->recentProjects().size(),1);QVERIFY(!imports.busy());const auto original=imports.projectDirectory();
        auto*network=qobject_cast<NetworkPageState*>(imports.network());QTRY_VERIFY(!network->busy());auto*report=qobject_cast<ReportPageState*>(imports.report());report->refresh();QTRY_VERIFY(!report->busy());QVERIFY(report->message().isEmpty());
        imports.openProject(QUrl::fromLocalFile(dir.filePath("missing")));QTRY_VERIFY(!imports.busy());QCOMPARE(imports.projectDirectory(),original);QCOMPARE(projects->recentProjects().size(),1);
        projects->createProject("当前工程","","","","station_remote_check");QTRY_VERIFY(!projects->busy());QCOMPARE(imports.projectDirectory(),original);QVERIFY(!projects->message().isEmpty());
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
        }auto*nameField=find(window,"le_new_project_name");auto*mode=find(window,"swp_new_project_mode");auto*create=find(window,"btn_create_project");QVERIFY(nameField);QVERIFY(mode);QVERIFY(create);
        QVERIFY(!create->property("enabled").toBool());
        auto *confirmMode=find(window,"btn_confirm_project_mode");QVERIFY(confirmMode);
        auto *nextMode=find(window,"btn_mode_next");QVERIFY(nextMode);
        const int initialMode=mode->property("currentIndex").toInt();
        QVERIFY(QMetaObject::invokeMethod(nextMode,"clicked"));
        QTRY_COMPARE(mode->property("currentIndex").toInt(), (initialMode+1)%4);
        QVERIFY(QMetaObject::invokeMethod(confirmMode,"clicked"));
        QCOMPARE(dialog->property("creationStep").toInt(),1);
        QVERIFY(!create->property("enabled").toBool());
        QTRY_VERIFY(!projects->busy());
        projects->prepareScd(QUrl::fromLocalFile(scd));QTRY_VERIFY(!projects->scdBusy());QVERIFY(projects->scdReady());
        QCOMPARE(nameField->property("text").toString(),QString("大同"));
        QCOMPARE(find(window,"le_new_project_station")->property("text").toString(),QString("大同"));
        QCOMPARE(find(window,"le_new_project_voltage")->property("text").toString(),QString("220kV"));
        if(!screenshot.isEmpty()) { QTest::qWait(50); QVERIFY(window->grabWindow().save(screenshot+".form.png")); }
        nameField->setProperty("text","界面工程");mode->setProperty("currentIndex",1);QVERIFY(create->property("enabled").toBool());QVERIFY(QMetaObject::invokeMethod(create,"clicked"));QVERIFY(projects->creating());window->close();QVERIFY(window->isVisible());QTRY_COMPARE(imports.projectDirectory(),dir.filePath("界面工程"));QTRY_VERIFY(!projects->busy());QVERIFY(!dialog->property("visible").toBool());QCOMPARE(imports.projectMode(),QString("主站模拟预验收"));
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
    void cleanupTestCase(){QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)).removeRecursively();}
};
QTEST_MAIN(QmlProjectManagementTest)
#include "qmlprojectmanagementtest.moc"
