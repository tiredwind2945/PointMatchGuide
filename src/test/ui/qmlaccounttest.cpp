#include "projectdata/report/staticreportexport.h"
#include "ui/qml/states/accountstate.h"
#include "ui/qml/states/importpagestate.h"
#include "ui/qml/states/mappingpagestate.h"
#include "ui/qml/states/filecomparisonstate.h"
#include "ui/qml/states/filetransferstate.h"
#include "ui/qml/states/preacceptancestate.h"
#include "ui/qml/states/masterstationpointmatchstate.h"
#include "ui/qml/states/sequencemanualstate.h"
#include "ui/qml/states/networkpagestate.h"
#include "ui/qml/states/projectmanagementstate.h"
#include "ui/qml/states/filecontentstate.h"
#include "ui/qml/states/validationpagestate.h"
#include "ui/qml/states/reportpagestate.h"
#include "ui/qml/states/workflowstate.h"
#include "store/metadata/passwordsecurity.h"
#include "test/projectdata/qmlimportfixture.h"
#include "ui/qml/states/masterstationmonitor.h"
#include "ui/qml/states/masterstationcommandstate.h"
#include "store/configuration/channelconfigstore.h"
#include "pointmatch/stationremotecheck/store/backendverificationstore.h"
#include "platform/privilege/privilegedsockettransfer.h"
#include <QTcpServer>
#include <QTcpSocket>
#include <QQuickWindow>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QStandardPaths>
#include <QSignalSpy>
#include <QScopeGuard>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest>

class CommandPeer final : public QObject
{
public:
    QTcpServer server;
    QPointer<QTcpSocket> socket;
    QByteArray buffer;
    QList<QByteArray> commands, frames;
    int sequence = 0;
    CommandPeer()
    {
        connect(&server, &QTcpServer::newConnection, this, [this] {
            socket = server.nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, this, [this] {
                buffer += socket->readAll();
                while (buffer.size() >= 2 && buffer.size() >= quint8(buffer[1])+2) {
                    const auto frame = buffer.left(quint8(buffer[1])+2); buffer.remove(0, frame.size());
                    frames.append(frame);
                    if (frame == QByteArray::fromHex("680413000000")) socket->write(QByteArray::fromHex("680423000000"));
                    else if (frame == QByteArray::fromHex("680443000000")) socket->write(QByteArray::fromHex("680483000000"));
                    else if (frame == QByteArray::fromHex("680407000000")) socket->write(QByteArray::fromHex("68040b000000"));
                    else if (frame.size() > 6 && !(quint8(frame[2]) & 1)) commands.append(frame);
                }
            });
        });
    }
    void acknowledge(QByteArray frame, int cot = 7)
    {
        const int ack = (quint8(frame[2]) | (quint8(frame[3])<<8)) + 2;
        frame[2] = char(sequence*2); frame[3] = char((sequence*2)>>8); ++sequence;
        frame[4] = char(ack); frame[5] = char(ack>>8); frame[8] = char(cot);
        socket->write(frame); socket->flush();
    }
};

class QmlAccountTest final : public QObject {
    Q_OBJECT
    static QString password(){return "Operator12345";}
    static AccountResult run(const QString &path,AccountRequest::Kind kind,const UserInfo &actor={},const QString &name={},const QString &secret={},const QString &role={}){
        AccountRequest r;r.kind=kind;r.actor=actor;r.username=name;r.password=secret;r.newPassword=secret;r.role=role;r.action="TEST_OPERATION";return AccountRepository::run(path,r);
    }
    static bool sql(const QString &path,const QString &statement){
        const auto name=QUuid::createUuid().toString();bool ok=false;
        {auto db=QSqlDatabase::addDatabase("QSQLITE",name);db.setDatabaseName(path);if(db.open()){QSqlQuery q(db);ok=q.exec(statement);}}
        QSqlDatabase::removeDatabase(name);return ok;
    }
private slots:
    void initTestCase(){QQuickStyle::setStyle("Basic");QStandardPaths::setTestModeEnabled(true);QCoreApplication::setApplicationName("QmlAccountTest-"+QUuid::createUuid().toString(QUuid::WithoutBraces));}
#if POINTMATCH_ENABLE_TEST_SECURITY
    void rolesPasswordAndAudit(){
        QTemporaryDir dir;const auto path=dir.filePath("config.db");
        QVERIFY(run(path,AccountRequest::Initialize).error.isEmpty());
        QVERIFY(!run(path,AccountRequest::Login,{},"admin","wrong").error.isEmpty());
        auto admin=run(path,AccountRequest::Login,{},"admin","admin123").user;
        QVERIFY(admin.id>0);QVERIFY(admin.mustChangePassword);
        QVERIFY(!run(path,AccountRequest::Authorize,admin,{},"admin123").error.isEmpty());
        AccountRequest change;change.kind=AccountRequest::ChangePassword;change.actor=admin;change.password="admin123";change.newPassword="short";
        QVERIFY(!AccountRepository::run(path,change).error.isEmpty());
        change.newPassword=password();auto changed=AccountRepository::run(path,change);QVERIFY2(changed.error.isEmpty(),qPrintable(changed.error));admin=changed.user;QVERIFY(!admin.mustChangePassword);
        QVERIFY(run(path,AccountRequest::AddUser,admin,"operator",password(),"操作员").error.isEmpty());
        QVERIFY(run(path,AccountRequest::AddUser,admin,"reader",password(),"只读用户").error.isEmpty());
        QVERIFY(!run(path,AccountRequest::AddUser,admin,"reader",password(),"管理员").error.isEmpty());
        QVERIFY(!run(path,AccountRequest::AddUser,admin,"unknown",password(),"root").error.isEmpty());
        const auto reader=run(path,AccountRequest::Login,{},"reader",password()).user;
        const auto op=run(path,AccountRequest::Login,{},"operator",password()).user;
        QVERIFY(run(path,AccountRequest::Authorize,op,{},password()).error.isEmpty());
        QVERIFY(!run(path,AccountRequest::Authorize,reader,{},password()).error.isEmpty());
        QVERIFY(!run(path,AccountRequest::AddUser,op,"bad",password(),"管理员").error.isEmpty());
        QVERIFY(!run(path,AccountRequest::List,reader).error.isEmpty());
        AccountRequest deletion;deletion.kind=AccountRequest::DeleteUser;deletion.actor=admin;deletion.targetId=admin.id;
        QVERIFY(!AccountRepository::run(path,deletion).error.isEmpty());
        deletion.targetId=9999;QVERIFY(!AccountRepository::run(path,deletion).error.isEmpty());
        const auto audit=run(path,AccountRequest::List,admin).audit;QVERIFY(audit.size()>=12);
        bool deniedManagement=false;
        for(const auto &entry:audit)if(entry.action=="ADD_USER"&&entry.username=="operator"&&entry.target=="bad"&&entry.result=="DENIED_ROLE")deniedManagement=true;
        QVERIFY(deniedManagement);
        for(const auto &a:audit){QVERIFY(!a.details.contains(password()));QVERIFY(!a.details.contains("admin123"));}
        QVERIFY(!sql(path,"DELETE FROM security_audit_log"));QVERIFY(!sql(path,"UPDATE security_audit_log SET result='SUCCESS'"));
        QVERIFY(sql(path,"UPDATE users SET enable=0 WHERE username='operator'"));
        QVERIFY(!run(path,AccountRequest::Authorize,op,{},password()).error.isEmpty());
        QVERIFY(!run(path,AccountRequest::Login,{},"operator",password()).error.isEmpty());
        deletion.targetId=reader.id;QVERIFY(AccountRepository::run(path,deletion).error.isEmpty());
        QVERIFY(!run(path,AccountRequest::Check,reader).error.isEmpty());
        // Authenticated operations fail closed if audit insertion fails.
        QVERIFY(sql(path,"CREATE TRIGGER reject_audit BEFORE INSERT ON security_audit_log BEGIN SELECT RAISE(ABORT,'unavailable'); END"));
        QVERIFY(!run(path,AccountRequest::Authorize,admin,{},password()).error.isEmpty());
        QVERIFY(!run(path,AccountRequest::AddUser,admin,"rolledback",password(),"操作员").error.isEmpty());
        QVERIFY(sql(path,"DROP TRIGGER reject_audit"));
        for(const auto &u:run(path,AccountRequest::List,admin).users)QVERIFY(u.username!="rolledback");
    }
    void stateOneShotAndCancellation(){
        QTemporaryDir dir;AccountState state(nullptr,dir.filePath("config.db"));
        QTRY_VERIFY_WITH_TIMEOUT(!state.busy(),15000);state.initialize();QTRY_VERIFY_WITH_TIMEOUT(!state.busy(),15000);
        state.login("admin","admin123");QTRY_VERIFY_WITH_TIMEOUT(!state.busy(),15000);QVERIFY(state.mustChangePassword());QVERIFY(!state.ready());
        state.changePassword("admin123",password());QTRY_VERIFY_WITH_TIMEOUT(!state.busy(),20000);QVERIFY(state.ready());
        QObject owner;int calls=0;
        std::function<void()> action=[&]{if(state.authorize(&owner,"SEND","测试命令",action))++calls;};
        action();QVERIFY(state.pending());QCOMPARE(calls,0);
        state.confirmOperation("incorrect");QTRY_VERIFY_WITH_TIMEOUT(!state.busy(),15000);QCOMPARE(calls,0);QVERIFY(state.pending());
        state.cancelOperation();QTRY_VERIFY(!state.busy());QVERIFY(!state.pending());state.confirmOperation(password());QCOMPARE(calls,0);
        action();state.confirmOperation(password());QTRY_VERIFY_WITH_TIMEOUT(!state.busy(),15000);QCOMPARE(calls,1);QVERIFY(!state.pending());
        state.confirmOperation(password());QCOMPARE(calls,1);
        action();QVERIFY(state.pending());QCOMPARE(calls,1);
        state.confirmOperation(password());state.invalidate(&owner);QTRY_VERIFY_WITH_TIMEOUT(!state.busy(),15000);QCOMPARE(calls,1);
        auto *temporary=new QObject;QVERIFY(!state.authorize(temporary,"DELETED","对象已销毁",[&]{++calls;}));delete temporary;
        state.confirmOperation(password());QTRY_VERIFY_WITH_TIMEOUT(!state.busy(),15000);QCOMPARE(calls,1);
        state.setLogoutGuard([]{return false;});state.logout();QVERIFY(state.authenticated());
        state.setLogoutGuard([]{return true;});state.logout();QTRY_VERIFY(!state.busy());QVERIFY(!state.authenticated());
    }
    void fileTransferAvailabilityAndAuthorization(){
        QTemporaryDir directory;QVERIFY(directory.isValid());
        const auto previousName=QCoreApplication::applicationName();
        const auto previousPath=qgetenv("PATH");
        auto restore=qScopeGuard([&]{
            QCoreApplication::setApplicationName(previousName);
            if(previousPath.isNull())qunsetenv("PATH");else qputenv("PATH",previousPath);
        });
        QCoreApplication::setApplicationName("QmlAccountTransfer-"+QUuid::createUuid().toString(QUuid::WithoutBraces));
        // A missing client proves the authorized callback reached startup without any network or child process.
        qputenv("PATH",directory.path().toLocal8Bit());
        QVERIFY(QStandardPaths::findExecutable("sftp").isEmpty());
        ImportPageState imports;
        auto *accounts=imports.accounts();
        auto *transfer=qobject_cast<FileTransferState*>(imports.fileTransfer());QVERIFY(transfer);
        const auto target=directory.filePath("download.scd");
        const auto request=[&]{transfer->transfer("host",22,"operator",{},"/source.scd",target,false);};
        accounts->initialize();QTRY_VERIFY_WITH_TIMEOUT(accounts->initialized()&&!accounts->busy(),15000);
        QVERIFY(!transfer->canTransfer());QVERIFY(transfer->unavailableReason().contains("登录"));
        request();QCOMPARE(transfer->message(),transfer->unavailableReason());
        QVERIFY(!accounts->pending());QVERIFY(!transfer->busy());
        accounts->login("admin","admin123");QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(),15000);
        QVERIFY(accounts->mustChangePassword());QVERIFY(!transfer->canTransfer());
        QVERIFY(transfer->unavailableReason().contains("初始密码"));
        accounts->changePassword("admin123",password());QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(),20000);
        QTRY_VERIFY(transfer->canTransfer());QVERIFY(transfer->unavailableReason().isEmpty());
        accounts->addUser("viewer",password(),"只读用户");QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(),15000);
        accounts->logout();QTRY_VERIFY(!accounts->busy());QVERIFY(!accounts->authenticated());
        accounts->login("viewer",password());QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(),15000);
        QVERIFY(accounts->ready());QVERIFY(!transfer->canTransfer());
        QVERIFY(transfer->unavailableReason().contains("权限"));
        request();QCOMPARE(transfer->message(),transfer->unavailableReason());
        QVERIFY(!accounts->pending());QVERIFY(!transfer->busy());QVERIFY(!QFileInfo::exists(target));
        accounts->logout();QTRY_VERIFY(!accounts->busy());
        accounts->login("admin",password());QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(),15000);
        QTRY_VERIFY(transfer->canTransfer());
        request();QVERIFY(accounts->pending());QVERIFY(!transfer->canTransfer());
        QVERIFY(transfer->unavailableReason().contains("授权"));
        QVERIFY(!transfer->busy());QVERIFY(!transfer->failed());
        accounts->confirmOperation("incorrect");QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(),15000);
        QVERIFY(accounts->pending());QVERIFY(!transfer->canTransfer());
        QVERIFY(!transfer->busy());QVERIFY(!transfer->failed());QVERIFY(!QFileInfo::exists(target));
        accounts->cancelOperation();QTRY_VERIFY(!accounts->busy());QVERIFY(!accounts->pending());
        QTRY_VERIFY(transfer->canTransfer());
        accounts->confirmOperation(password());QVERIFY(!transfer->failed());
        request();QVERIFY(accounts->pending());
        accounts->confirmOperation(password());QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(),15000);
        QVERIFY(!accounts->pending());QVERIFY(!transfer->busy());QVERIFY(transfer->failed());
        QCOMPARE(transfer->statusText(),QString("失败"));
        QVERIFY(transfer->message().contains("未找到系统 OpenSSH sftp"));
        QVERIFY(transfer->canTransfer());QVERIFY(!QFileInfo::exists(target));
    }
    void corruptedStoreFailsClosed(){
        QTemporaryDir dir;auto path=dir.filePath("config.db");QFile file(path);QVERIFY(file.open(QIODevice::WriteOnly));file.write("not a database");file.close();
        QVERIFY(!run(path,AccountRequest::Initialize).error.isEmpty());QVERIFY(!run(path,AccountRequest::Login,{},"admin","admin123").error.isEmpty());
        QVERIFY(file.open(QIODevice::ReadOnly));QCOMPARE(file.readAll(),QByteArray("not a database"));
    }
    void qmlAndPageGuards(){
        ImportPageState imports;auto *accounts=imports.accounts();accounts->initialize();QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(),15000);
        WorkflowState workflow;QQmlApplicationEngine engine;QList<QQmlError> warnings;
        connect(&engine,&QQmlApplicationEngine::warnings,&engine,[&](const QList<QQmlError> &items){warnings+=items;});
        engine.setInitialProperties({{"workflow",QVariant::fromValue(&workflow)},{"imports",QVariant::fromValue(&imports)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));QVERIFY(!engine.rootObjects().isEmpty());
        QTRY_VERIFY(engine.rootObjects().first()->findChild<QObject*>("btn_account_login"));
        auto *window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(window);
        auto *projectManager=window->findChild<QObject*>("dlg_project_manager");QVERIFY(projectManager);
        QVERIFY(!projectManager->property("visible").toBool());
        const auto capture=qEnvironmentVariable("PMG_QML_ACCOUNT_CAPTURE");
        if(!capture.isEmpty()){QTest::qWait(100);QVERIFY(window->grabWindow().save(capture));}
        QVERIFY2(warnings.isEmpty(),warnings.isEmpty()?"":qPrintable(warnings.first().toString()));
        ProjectFixture fixture;QVERIFY(fixture.init());
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));QVERIFY(!imports.hasProject());
        accounts->login("admin","admin123");QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(),15000);QVERIFY(accounts->mustChangePassword());
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));QVERIFY(!imports.hasProject());
        accounts->changePassword("admin123",password());QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(),20000);
        QTRY_VERIFY(projectManager->property("visible").toBool());
        QVERIFY(!window->property("workspaceReady").toBool());
        auto *panel=engine.rootObjects().first()->findChild<QObject*>("panel_accounts");QVERIFY(panel);
        QVERIFY(QMetaObject::invokeMethod(panel,"openManagement"));QTRY_VERIFY(!accounts->busy());
        auto *management=engine.rootObjects().first()->findChild<QObject*>("dlg_account_management");QVERIFY(management);QTRY_VERIFY(management->property("visible").toBool());
        QTest::qWait(50);QVERIFY2(warnings.isEmpty(),warnings.isEmpty()?"":qPrintable(warnings.first().toString()));
        if(!capture.isEmpty())QVERIFY(window->grabWindow().save(capture+".management.png"));
        QVERIFY(QMetaObject::invokeMethod(management,"close"));
        accounts->addUser("viewer",password(),"只读用户");QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(),15000);
        accounts->logout();QTRY_VERIFY(!accounts->busy());accounts->login("viewer",password());QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(),15000);QVERIFY(accounts->ready());QVERIFY(!accounts->canOperate());
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));QTRY_VERIFY(imports.hasProject());QTRY_VERIFY(!imports.busy());
        QTRY_VERIFY(!projectManager->property("visible").toBool());
        QVERIFY(window->property("workspaceReady").toBool());
        auto *network=qobject_cast<NetworkPageState*>(imports.network());QTRY_VERIFY(!network->busy());
        const int channelCount=network->channelCount();network->addChannel();QCOMPARE(network->channelCount(),channelCount);
        const auto fields=network->fields();network->setField("asdu",99);QCOMPARE(network->fields(),fields);
        network->connect104();network->startServer();QVERIFY(!network->active104());QVERIFY(!network->activeServer());QVERIFY(!accounts->pending());
        imports.prepareImport(1,QUrl::fromLocalFile("/nonexistent.scd"));QVERIFY(!imports.importing());
        auto *validation=qobject_cast<ValidationPageState*>(imports.validation());validation->start();QVERIFY(!validation->running());
        auto *mapping=qobject_cast<MappingPageState*>(imports.mappings());QTRY_VERIFY(!mapping->busy());QVERIFY(!mapping->editable());mapping->newMapping();mapping->save(1,0,0,"blocked");mapping->confirm(true);QVERIFY(!mapping->writing());
        auto *preAcceptance=qobject_cast<PreAcceptanceState*>(imports.preAcceptance());QVERIFY(!preAcceptance->canStart());preAcceptance->start();preAcceptance->confirm("PASS","blocked");QVERIFY(!preAcceptance->active());
        auto *comparison=qobject_cast<FileComparisonState*>(imports.fileComparison());QVERIFY(!comparison->canExport());comparison->exportReport(QUrl::fromLocalFile(fixture.directory.filePath("blocked.xlsx")));QVERIFY(!QFileInfo::exists(fixture.directory.filePath("blocked.xlsx")));
        QVERIFY(!validation->canExport());validation->exportReport(0,QUrl::fromLocalFile(fixture.directory.filePath("blocked.xlsx")));QVERIFY(!validation->exporting());
        auto *projects=qobject_cast<ProjectManagementState*>(imports.projects());projects->createProject("blocked","","","","station_remote_check",{});QVERIFY(!projects->creating());
        auto *report=qobject_cast<ReportPageState*>(imports.report());QVERIFY(!report->canExport());
        accounts->logout();QVERIFY(accounts->authenticated()); // An open project cannot cross identities.
        imports.closeProject();QVERIFY(!imports.hasProject());
        MasterStationPointMatchStore master;master.setDatabase(fixture.db);master.createTables();
        SequenceForwardingStore sequence;sequence.setDatabase(fixture.db);sequence.createTables();
        for(const QString &mode:{QString("master_station_point_match"),QString("sequence_forwarding")}){
            QSqlQuery q(fixture.db);q.prepare("UPDATE project SET point_match_mode=?");q.addBindValue(mode);QVERIFY(q.exec());
            imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));QTRY_VERIFY(imports.hasProject());QTRY_VERIFY(!imports.pointMatchBusy());
            auto *masterState=qobject_cast<MasterStationPointMatchState*>(imports.masterPointMatch());
            auto *manual=qobject_cast<SequenceManualState*>(imports.sequenceManual());
            masterState->start();manual->start();manual->setOffset(4.5);manual->send(0,1);manual->selectChild(0,0);
            QVERIFY(!masterState->running());QVERIFY(!manual->active());QVERIFY(!accounts->pending());
            QCOMPARE(manual->offset(),0.1);QCOMPARE(fixture.scalar("SELECT count(*) FROM sequence_forwarding_config").toInt(),0);
            QCOMPARE(fixture.scalar("SELECT count(*) FROM sequence_forwarding_run").toInt(),0);
            imports.closeProject();QVERIFY(!imports.hasProject());
        }
        QTRY_VERIFY(projectManager->property("visible").toBool());
        // Closing the project also drains snapshots guarded by the logout contract.
        QTRY_VERIFY(!imports.busy() && !network->busy() && !imports.masterMonitor()->property("loading").toBool());
        accounts->logout();QTRY_VERIFY(!accounts->busy());QVERIFY(!accounts->authenticated());
        QTRY_VERIFY(!projectManager->property("visible").toBool());
        QVERIFY(window->isVisible());
        QVERIFY2(warnings.isEmpty(), warnings.isEmpty()?"":qPrintable(warnings.first().toString()));
    }
    void projectMaintenanceAndFileExportRecheckRoles(){
        QCoreApplication::setApplicationName("QmlAccountMaintenance-"+QUuid::createUuid().toString(QUuid::WithoutBraces));
        ImportPageState imports;
        auto *accounts=imports.accounts();
        accounts->initialize();QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(),15000);
        accounts->login("admin","admin123");QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(),15000);
        accounts->changePassword("admin123",password());QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(),20000);
        QVERIFY(accounts->canOperate());
        QTemporaryDir parent;
        const NewProjectRequest request{parent.path(),"existing","station","220kV","description","station_remote_check"};
        const auto created=ProjectSessionRepository::create(request);
        QVERIFY2(created.error.isEmpty(),qPrintable(created.error));
        imports.openProject(QUrl::fromLocalFile(created.directory));QTRY_VERIFY(!imports.busy());QVERIFY(imports.hasProject());
        int writes=0;
        FileContentState content(&imports,[](const QString &,int){
            FileContentSnapshot snapshot;snapshot.headers={"点号"};
            snapshot.rows.append(FileContentRow{{"1"},"遥信",{}, {}, {}});return snapshot;
        },[&](const TableReport &,const QString &){++writes;return QString();});
        content.openFile(2);QTRY_VERIFY(!content.loading());QVERIFY(content.canExport());
        QVERIFY(sql(accounts->configPath(),"UPDATE users SET role='只读用户' WHERE username='admin'"));
        content.exportReport(QUrl::fromLocalFile(parent.filePath("blocked.xlsx")));
        QVERIFY(!content.exporting());QCOMPARE(writes,0);
        QVERIFY(accounts->check(true));QVERIFY(!accounts->canOperate());
        QVERIFY(!QFileInfo::exists(parent.filePath("blocked.xlsx")));
        imports.closeProject();QVERIFY(!imports.hasProject());
        auto *projects=qobject_cast<ProjectManagementState*>(imports.projects());
        QTRY_VERIFY(!projects->busy());projects->selectProject(created.directory);QTRY_VERIFY(!projects->previewBusy());
        QVERIFY(!projects->canMaintain());projects->prepareEdit();projects->prepareDelete();
        QVERIFY(!projects->mutationPending());QVERIFY(QFileInfo::exists(created.directory));
        QVERIFY(sql(accounts->configPath(),"UPDATE users SET role='管理员' WHERE username='admin'"));
        QVERIFY(accounts->check());QTRY_VERIFY(!projects->busy());QVERIFY(projects->canMaintain());
        projects->prepareEdit();QVERIFY(projects->mutationPending());
        QVERIFY(sql(accounts->configPath(),"UPDATE users SET role='只读用户' WHERE username='admin'"));
        projects->saveEdit("blocked","station","220kV","changed","master_station_simulation");
        QVERIFY(!projects->maintaining());QCOMPARE(ProjectOverviewReader::read(created.directory).name,QString("existing"));
        projects->cancelMaintenance();QVERIFY(!projects->mutationPending());
    }
    void unifiedChannelAuthorization()
    {
        QCoreApplication::setApplicationName("QmlUnifiedChannels-" + QUuid::createUuid().toString(QUuid::WithoutBraces));
        ImportPageState imports; auto *accounts = imports.accounts(); accounts->initialize(); QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(), 15000);
        accounts->login("admin", "admin123"); QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(), 15000);
        accounts->changePassword("admin123", password()); QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(), 20000); QVERIFY(accounts->ready());
        ProjectFixture fixture; QVERIFY(fixture.init()); ChannelConfigStore config; config.setDatabase(fixture.db); config.createTables();
        QSqlQuery query(fixture.db); QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_simulation'"));
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path())); auto *network = qobject_cast<NetworkPageState *>(imports.network());
        QTRY_VERIFY(network->ready() && !network->parametersFrozen());
        CommandPeer peer; QVERIFY(peer.server.listen(QHostAddress::LocalHost, 0));
        network->setField("port104", peer.server.serverPort()); network->setChannel(0, true, "127.0.0.1");
        QSignalSpy started(network, &NetworkPageState::serviceStartupStarted);
        network->establishChannels(); QVERIFY(accounts->pending()); QVERIFY(accounts->operation().contains("建立当前模式通道"));
        QVERIFY(!network->busy()); QVERIFY(!network->startupInProgress()); QCOMPARE(started.size(), 0); QVERIFY(!peer.socket);
        network->setChannel(0, true, "192.0.2.99"); QCOMPARE(network->channels()[0].toMap().value("ip").toString(), QString("127.0.0.1"));
        accounts->confirmOperation("wrong"); QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(), 15000);
        QVERIFY(accounts->pending()); QVERIFY(!network->active104()); QCOMPARE(started.size(), 0);
        accounts->cancelOperation(); QTRY_VERIFY(!accounts->busy());
        network->establishChannels(); QVERIFY(accounts->pending());
        bool lockOnce = true;
        const auto connection = connect(network, &NetworkPageState::changed, accounts, [&] {
            if (lockOnce && network->busy() && network->startupInProgress()) { lockOnce = false; accounts->refreshUsers(); }
        });
        accounts->confirmOperation(password()); QTRY_COMPARE(started.size(), 1);
        QTRY_VERIFY(!network->busy() && !accounts->busy()); QVERIFY(!network->startupInProgress()); QVERIFY(!peer.socket);
        disconnect(connection);
        network->establishChannels(); QVERIFY(accounts->pending()); QCOMPARE(started.size(), 1);
        accounts->confirmOperation(password()); QTRY_VERIFY_WITH_TIMEOUT(network->servicesReady() && !network->startupInProgress(), 15000);
        QVERIFY(!accounts->pending()); QCOMPARE(started.size(), 2); QVERIFY(peer.socket); QVERIFY(network->active104());
        network->finishStopServices(); QTRY_VERIFY(!network->active104());
        accounts->addUser("channel-reader", password(), "只读用户"); QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(), 15000);
        imports.closeProject(); accounts->logout(); QTRY_VERIFY(!accounts->busy());
        accounts->login("channel-reader", password()); QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(), 15000);
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path())); QTRY_VERIFY(network->ready());
        network->establishChannels(); QVERIFY(!network->startupInProgress()); QVERIFY(!network->active104()); QVERIFY(!accounts->pending());
        QCOMPARE(started.size(), 2);
    }
#ifdef Q_OS_LINUX
    void unifiedStartupStopsOnAccountLock_data()
    {
        QTest::addColumn<bool>("duringHelper");
        QTest::newRow("network-preview") << false;
        QTest::newRow("network-helper") << true;
    }
    void unifiedStartupStopsOnAccountLock()
    {
        QFETCH(bool, duringHelper);
        QCoreApplication::setApplicationName("QmlStartupLock-" + QUuid::createUuid().toString(QUuid::WithoutBraces));
        ImportPageState imports; auto *accounts = imports.accounts();
        accounts->initialize(); QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(), 15000);
        accounts->login("admin", "admin123"); QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(), 15000);
        accounts->changePassword("admin123", password()); QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(), 20000);
        QVERIFY(accounts->ready());
        ProjectFixture fixture; QVERIFY(fixture.init()); QVERIFY(fixture.importScd());
        ChannelConfigStore config; config.setDatabase(fixture.db); config.createTables();
        QSqlQuery query(fixture.db); QVERIFY(query.exec("UPDATE project SET point_match_mode='station_remote_check'"));
        QVERIFY(query.exec("UPDATE ied SET ip='192.0.2.'||(id+10)"));
        int helperCalls = 0; QString helperError;
        NetworkPageState network(&imports, [] { return ManagedNetworkRecoverySnapshot{}; },
            [&](QProcess *process, const QString &path) {
                ++helperCalls;
                QFile request(path);
                if (!request.open(QIODevice::ReadOnly)) helperError = request.errorString();
                else {
                    const auto socketPath = QJsonDocument::fromJson(request.readAll()).object().value("socket").toString();
                    if (!PrivilegedSocketTransfer::bindAndSend("127.0.0.1", 0, socketPath, &helperError) && helperError.isEmpty())
                        helperError = "Cannot transfer test listener";
                }
                process->start("sh", {"-c", helperError.isEmpty() ? "sleep 1; printf '{}'" : "exit 1"});
            });
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(network.ready() && !network.parametersFrozen());
        network.setChannel(0, true, "127.0.0.1");
        network.setField("netcard", "eth0"); network.setField("ip", "192.0.2.10");
        network.setField("mask", "255.255.255.0"); network.setField("sync", false);
        network.setReceiver(0, "ip", "192.0.2.21");
        if (network.receivers().size() > 1) network.setReceiver(1, "ip", "203.0.113.30");
        network.establishChannels(); QVERIFY(accounts->pending()); accounts->confirmOperation(password());
        QTRY_VERIFY_WITH_TIMEOUT(!network.preview().isEmpty(), 15000);
        QVERIFY(network.startupInProgress());
        if (duringHelper) { network.confirmNetwork(true); QCOMPARE(helperCalls, 1); QVERIFY(network.busy()); }
        accounts->refreshUsers();
        QVERIFY(!network.startupInProgress()); QVERIFY(network.preview().isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy() && !network.busy() && !network.cancelingStartup(), 15000);
        QVERIFY2(helperError.isEmpty(), qPrintable(helperError));
        QCOMPARE(helperCalls, duringHelper ? 1 : 0);
        QVERIFY(!network.server()); QVERIFY(!network.activeServer()); QVERIFY(!network.active104());
        QCOMPARE(network.startupStatus(), QString("本次建立已取消"));
    }
    void unifiedDirectStartupRevalidatesCarrierAfterAuthorization()
    {
        QCoreApplication::setApplicationName("QmlDirectAuthorization-" + QUuid::createUuid().toString(QUuid::WithoutBraces));
        ImportPageState imports; auto *accounts = imports.accounts(); accounts->initialize(); QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(), 15000);
        accounts->login("admin", "admin123"); QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(), 15000);
        accounts->changePassword("admin123", password()); QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(), 20000); QVERIFY(accounts->ready());
        ProjectFixture fixture; QVERIFY(fixture.init()); QVERIFY(fixture.importScd());
        ChannelConfigStore config; config.setDatabase(fixture.db); config.createTables();
        QSqlQuery query(fixture.db);
        QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_point_match'"));
        QVERIFY(query.exec("UPDATE ied SET ip='192.0.2.'||(id+10)"));
        NetworkInterfaceInfo card; card.name = "eth1"; card.ip = "192.0.2.10"; card.netmask = "255.255.255.0";
        NetworkInterfaceInfo uplink; uplink.name = "eth104"; uplink.ip = "198.51.100.10"; uplink.netmask = "255.255.255.0";
        int reads = 0;
        QJsonObject request;
        NetworkPageState network(&imports, [] { return ManagedNetworkRecoverySnapshot{}; },
            [&](QProcess *process, const QString &path) {
                QFile file(path);
                if (file.open(QIODevice::ReadOnly)) request = QJsonDocument::fromJson(file.readAll()).object();
                process->start("/bin/sh", {"-c", "printf '%s\\n' '{\"event\":\"combinedStage\",\"stage\":\"104\"}'; read reply; exit 1"});
            }, [&] { ++reads; return QVector<NetworkInterfaceInfo>{card, uplink}; });
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(network.ready() && !network.parametersFrozen());
        network.setField("sync", false); network.setField("directLink", true);
        for (const auto &entry : network.devices()) {
            const auto device = entry.toMap();
            const auto id = device.value("id").toString();
            if (device.value("role") == "master") {
                network.setDeviceField(id, "clientCard", uplink.name);
                network.setDeviceField(id, "ip104", "198.51.100.21");
            } else if (device.value("role") == "remote") {
                network.setDeviceField(id, "ip", "192.0.2.21");
                network.setDeviceField(id, "directInterface", card.name);
            }
        }
        QSignalSpy started(&network, &NetworkPageState::serviceStartupStarted);
        QSignalSpy invalid(&network, &NetworkPageState::configurationInvalid);
        reads = 0; network.establishChannels();
        QVERIFY(accounts->pending()); QCOMPARE(reads, 1); QCOMPARE(started.size(), 0);
        card.name = "eth-absent"; accounts->confirmOperation(password());
        QTRY_COMPARE(invalid.size(), 1);
        QCOMPARE(reads, 2);
        QVERIFY(!network.busy()); QCOMPARE(started.size(), 0); QVERIFY(request.isEmpty());
        card.name = "eth1"; reads = 0; network.establishChannels();
        QVERIFY(accounts->pending()); QCOMPARE(reads, 1);
        card.ip.clear(); accounts->confirmOperation(password());
        QTRY_COMPARE(started.size(), 1); QTRY_VERIFY(!network.busy());
        QVERIFY2(request.value("combined").toBool(), qPrintable(network.message()));
        const auto saved = ChannelConfigRepository::read(fixture.directory.path()); QVERIFY(saved.error.isEmpty());
        const auto carrier = QJsonDocument::fromJson(saved.server.receiverNetworkJson.toUtf8()).object().value("directCarrier").toObject();
        QCOMPARE(carrier.value("ip").toString(), network.ieds().first().toMap().value("ip").toString());
    }
#endif

    void authorizedProtocolAndReport(){
        QCoreApplication::setApplicationName("QmlAccountProtocol-"+QUuid::createUuid().toString(QUuid::WithoutBraces));
        ImportPageState imports;auto *accounts=imports.accounts();accounts->initialize();QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(),15000);
        accounts->login("admin","admin123");QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(),15000);
        accounts->changePassword("admin123",password());QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(),20000);QVERIFY(accounts->ready());
        ProjectFixture fixture;QVERIFY(fixture.init());ChannelConfigStore config;config.setDatabase(fixture.db);config.createTables();
        QSqlQuery query(fixture.db);QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_simulation'"));
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));auto *network=qobject_cast<NetworkPageState*>(imports.network());QTRY_VERIFY(network->ready());
        CommandPeer peer;QVERIFY(peer.server.listen(QHostAddress::LocalHost,0));
        network->setField("port104",peer.server.serverPort());network->setField("timeout",10000);
        for(int i=0;i<4;++i)network->setChannel(i,i==0,"127.0.0.1");
        network->connect104();QVERIFY(accounts->pending());QVERIFY(!network->active104());QVERIFY(!peer.socket);
        network->setChannel(0,true,"192.0.2.99");QCOMPARE(network->channels()[0].toMap().value("ip").toString(),QString("127.0.0.1"));
        accounts->confirmOperation("wrong");QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(),15000);QVERIFY(!network->active104());QVERIFY(!peer.socket);
        accounts->cancelOperation();QTRY_VERIFY(!accounts->busy());network->connect104();accounts->confirmOperation(password());
        auto *monitor=qobject_cast<MasterStationMonitor*>(imports.masterMonitor());QTRY_VERIFY_WITH_TIMEOUT(monitor->connected(),15000);
        auto *commands=qobject_cast<MasterStationCommandState*>(monitor->commands());
        commands->requestPreset(false,"7","1",false);commands->confirmPreset(true);QVERIFY(accounts->pending());QCOMPARE(peer.commands.size(),0);
        accounts->cancelOperation();QTRY_VERIFY(!accounts->busy());QCOMPARE(peer.commands.size(),0);
        commands->requestPreset(false,"7","1",false);commands->confirmPreset(true);commands->requestPreset(false,"99","0",false);
        accounts->confirmOperation(password());QTRY_COMPARE_WITH_TIMEOUT(peer.commands.size(),1,15000);
        QCOMPARE(quint8(peer.commands[0][12]),quint8(7));peer.acknowledge(peer.commands.last());QTRY_VERIFY(commands->prepared());
        commands->execute();QVERIFY(accounts->pending());network->disconnect104();QTRY_VERIFY(!commands->connected());QVERIFY(!accounts->pending());
        accounts->confirmOperation(password());QCOMPARE(peer.commands.size(),1);
        QTRY_VERIFY(!network->active104());imports.closeProject();QVERIFY(!imports.hasProject());
        // The same authenticated identity signs the report and both audit rows.
        ProjectFixture reportFixture;QVERIFY(reportFixture.init());QVERIFY(reportFixture.importScd());
        BackendVerificationStore backend;backend.setDatabase(reportFixture.db);backend.createTables();
        const auto preview=EngineeringImportTask::prepare(reportFixture.directory.path(),reportFixture.rcd(),2);
        QVERIFY(preview.isValid());QVERIFY(EngineeringImportTask::commit(preview.prepared,{}, {0,0,0,0}).committed);
        QSqlQuery q(reportFixture.db);QVERIFY(q.exec("UPDATE point_mapping SET check_status='PASS',last_test_time='2026-09-30 10:00:00' WHERE scd_point_id IS NOT NULL"));
        imports.openProject(QUrl::fromLocalFile(reportFixture.directory.path()));QTRY_VERIFY(imports.hasProject());QTRY_VERIFY(!imports.busy());
        auto *report=qobject_cast<ReportPageState*>(imports.report());report->setActive(true);QTRY_VERIFY(report->canExport());
        const auto destination=reportFixture.source.filePath("signed.xlsx");report->exportReport(QUrl::fromLocalFile(destination));QVERIFY(accounts->pending());QVERIFY(!QFileInfo::exists(destination));
        accounts->confirmOperation(password());QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(),15000);QTRY_VERIFY_WITH_TIMEOUT(!report->busy(),15000);
        QCOMPARE(report->exportedPath(),destination);
        QFile manifest(destination+".sha256.json");QVERIFY(manifest.open(QIODevice::ReadOnly));const auto object=QJsonDocument::fromJson(manifest.readAll()).object();QCOMPARE(object.value("signed_by").toString(),QString("admin"));
        auto *validation=qobject_cast<ValidationPageState*>(imports.validation());
        QTRY_VERIFY(validation->canStart());validation->start();QTRY_VERIFY(!validation->running());QVERIFY(validation->canExport());
        const auto staticPath=reportFixture.source.filePath("static.xlsx");
        validation->exportReport(0,QUrl::fromLocalFile(staticPath));QVERIFY(accounts->pending());QVERIFY(!QFileInfo::exists(staticPath));
        accounts->confirmOperation("wrong");QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(),15000);QVERIFY(!QFileInfo::exists(staticPath));
        accounts->confirmOperation(password());QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(),15000);QTRY_VERIFY(!validation->exporting());
        QVERIFY(PointMatchReportExport::verify(staticPath,accounts->configPath()).isEmpty());
        QFile staticManifest(staticPath+".sha256.json");QVERIFY(staticManifest.open(QIODevice::ReadOnly));
        QCOMPARE(QJsonDocument::fromJson(staticManifest.readAll()).object().value("signed_by").toString(),QString("admin"));
        TableReport denied;denied.title="denied";denied.headers={"result"};denied.rows={{"PASS"}};
        QVERIFY(!StaticReportExport::write(denied,reportFixture.source.filePath("unsigned.xlsx"),accounts->configPath()).isEmpty());
        const auto audit=run(accounts->configPath(),AccountRequest::List,accounts->identity()).audit;
        int sealed=0;for(const auto &entry:audit)if(entry.action=="SEAL_REPORT"||entry.action=="SIGN_REPORT"){QCOMPARE(entry.userId,accounts->identity().id);QCOMPARE(entry.username,QString("admin"));++sealed;}QVERIFY(sealed>=2);
        QVERIFY(PointMatchReportExport::verify(destination,accounts->configPath()).isEmpty());
        QVERIFY(!PointMatchReportExport::write({},reportFixture.source.filePath("bypass.xlsx"),accounts->configPath()).error.isEmpty());
        QVERIFY(!QFileInfo::exists(reportFixture.source.filePath("bypass.xlsx")));
    }
#else
    void localModeUnchanged(){
        QTemporaryDir dir;AccountState state(nullptr,dir.filePath("config.db"));
        QVERIFY(!state.enabled());QVERIFY(state.ready());QVERIFY(state.canOperate());QVERIFY(!state.canManageUsers());QCOMPARE(state.username(),QString("本地操作员"));
        QObject owner;QVERIFY(state.authorize(&owner,"TEST","test",[]{}));QVERIFY(!state.pending());QVERIFY(!QFileInfo::exists(state.configPath()));
    }
#endif
};
QTEST_MAIN(QmlAccountTest)
#include "qmlaccounttest.moc"
