#include "test/projectdata/qmlimportfixture.h"
#include "pointmatch/report/pointmatchreportbuilder.h"
#include "pointmatch/report/pointmatchreportreader.h"
#include "pointmatch/report/pointmatchreportexport.h"
#include "pointmatch/report/pointmatchreportmodel.h"
#include "pointmatch/stationremotecheck/store/backendverificationstore.h"
#include "store/metadata/configstore.h"
#include "ui/qml/states/reportpagestate.h"
#include "ui/qml/states/importpagestate.h"
#include "ui/qml/states/workflowstate.h"
#include "report/reportintegrity.h"
#include <QAbstractItemModelTester>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QQuickItem>
#include <QQmlApplicationEngine>
#include <QQmlExpression>
#include <QStandardPaths>
#include <QLockFile>
#include <QJsonDocument>
#include <QJsonObject>

class QmlReportTest final : public QObject {
    Q_OBJECT
    static ReportData data(){
        ReportData seed;seed.mode="station_remote_check";seed.title=QStringLiteral("站内远动校核验收报告");seed.projectName=QStringLiteral("报告测试工程");seed.generatedTime="2026-09-29 15:00:00";
        QVector<PointMappingRecord> points;
        for(int i=1;i<=3;++i){PointMappingRecord p;p.id=i;p.rcdPointId=i;p.rcdPointNo=i;p.rcdPointType=1;p.rcdPointName=QStringLiteral("测试点 %1").arg(i);p.scdPointId=i;p.scdPointType=1;p.scdReference=QString("IED%1/LD/GGIO$ST$Ind$stVal").arg(i);p.mappingStatus="AUTO";p.checkStatus=i==1?"PASS":i==2?"TIMEOUT":"UNTESTED";if(i<3)p.lastTestTime="2026-09-29 14:30:00";p.testValueSent="合";p.testValueRecv=i==1?"合":"分";p.testReason=i==2?"链路等待超时":"";p.acceptorName="本地操作员";p.channelResults="远动机 2 (198.51.100.22)";p.acceptanceTime=p.lastTestTime;points.append(p);}
        PointMappingRecord unmapped;unmapped.id=4;unmapped.rcdPointNo=4;unmapped.rcdPointType=1;points.append(unmapped);
        BackendVerifyResult b;b.name="后台点";b.ioa=1;b.status="PASS";
        return PointMatchReportBuilder::buildSnapshot(seed,points,{b,b});
    }
    static bool configure(ProjectFixture&f){
        if(!f.init()||!f.importScd())return false;
        BackendVerificationStore backend;backend.setDatabase(f.db);backend.createTables();
        const auto preview=EngineeringImportTask::prepare(f.directory.path(),f.rcd(),2);
        if(!preview.isValid()||!EngineeringImportTask::commit(preview.prepared,{}, {0,0,0,0}).committed)return false;
        QSqlQuery q(f.db);return q.exec("UPDATE point_mapping SET check_status='PASS',last_test_time='2026-09-29 14:30:00',test_value_sent='合',test_value_recv='合',acceptor_name='本地操作员',channel_results='远动机 1' WHERE scd_point_id IS NOT NULL") && q.exec("UPDATE point_mapping SET check_status='TIMEOUT',test_reason='等待远动机回传超时' WHERE id=(SELECT MAX(id) FROM point_mapping WHERE scd_point_id IS NOT NULL)");
    }
private slots:
    void initTestCase(){QQuickStyle::setStyle("Basic");QStandardPaths::setTestModeEnabled(true);QCoreApplication::setApplicationName("QmlReportTest-"+QUuid::createUuid().toString(QUuid::WithoutBraces));}
    void statisticsAndFilters(){
        const auto d=data();QCOMPARE(d.total,3);QCOMPARE(d.executed,2);QCOMPARE(d.pass,1);QCOMPARE(d.fail,1);QCOMPARE(d.unexecuted,1);QCOMPARE(d.rate,50.0);QCOMPARE(d.backendResults.size(),2);QCOMPARE(d.backendPass,2);
        PointMatchReportModel model;QAbstractItemModelTester tester(&model,QAbstractItemModelTester::FailureReportingMode::QtTest);model.setReport(d);QCOMPARE(model.rowCount(),2);
        model.filter(1,"遥信","");QCOMPARE(model.rowCount(),1);QVERIFY(model.details(0).contains("远动机 2"));QVERIFY(model.details(0).contains("链路等待超时"));
        model.filter(2,"","");QCOMPARE(model.rowCount(),1);model.filter(0,"遥控","");QCOMPARE(model.rowCount(),0);model.filter(0,"","测试点 1");QCOMPARE(model.rowCount(),1);
        model.setReport({});QCOMPARE(model.rowCount(),0);QVERIFY(model.details(-1).isEmpty());
    }
    void pausedMasterEventsAreNotFailures(){
        ReportData report;report.mode="master_station_point_match";
        for(const auto& status : {QString("UPDATED"),QString("PAUSED"),QString("SEND_FAILED")}){
            ReportRow row;row.status=status;row.type=QStringLiteral("遥信");report.rows.append(row);
        }
        PointMatchReportModel model;model.setReport(report);QCOMPARE(model.rowCount(),3);
        QCOMPARE(model.data(model.index(1,5)).toString(),QStringLiteral("暂停未转发"));
        model.filter(1,"","");QCOMPARE(model.rowCount(),1);
        QCOMPARE(model.data(model.index(0,5)).toString(),QStringLiteral("异常"));
        model.filter(2,"","");QCOMPARE(model.rowCount(),1);
        model.filter(0,"",QStringLiteral("暂停未转发"));QCOMPARE(model.rowCount(),1);
        model.filter(0,"","");report.mode="station_remote_check";model.setReport(report);
        QCOMPARE(model.data(model.index(1,5)).toString(),QStringLiteral("异常"));
        model.filter(1,"","");QCOMPARE(model.rowCount(),2);
    }
    void snapshotAndFailures(){
        ProjectFixture f;QVERIFY(configure(f));const auto snapshot=PointMatchReportReader::read(f.directory.path());QVERIFY2(snapshot.error.isEmpty(),qPrintable(snapshot.error));QVERIFY(snapshot.data.executed>0);QCOMPARE(snapshot.data.projectName,QString("导入测试"));
        QLockFile lock(f.directory.filePath(".qmlimport.lock"));QVERIFY(lock.tryLock());QVERIFY(!PointMatchReportReader::read(f.directory.path()).error.isEmpty());lock.unlock();
        QSqlQuery q(f.db);QVERIFY(q.exec("UPDATE project SET point_match_mode='sequence_forwarding'"));QVERIFY(!PointMatchReportReader::read(f.directory.path()).error.isEmpty());QVERIFY(q.exec("UPDATE project SET point_match_mode='station_remote_check'"));
        QVERIFY(q.exec("DROP TABLE backend_verify_run"));QVERIFY(!PointMatchReportReader::read(f.directory.path()).error.isEmpty());
        QTemporaryDir missing;QVERIFY(!PointMatchReportReader::read(missing.path()).error.isEmpty());QVERIFY(!QFileInfo::exists(missing.filePath("project.db")));
    }
    void committedSnapshotDoesNotTakeOperationLock(){
        ProjectFixture f;QVERIFY(configure(f));
        const auto before=PointMatchReportReader::read(f.directory.path());QVERIFY(before.error.isEmpty());
        QLockFile lock(f.directory.filePath(".qmlimport.lock"));QVERIFY(lock.tryLock());
        QVERIFY(f.db.transaction());
        QSqlQuery query(f.db);QVERIFY(query.exec("UPDATE point_mapping SET check_status='FAIL',last_test_time='2026-09-29 15:00:00'"));
        const auto during=PointMatchReportReader::readCommitted(f.directory.path());
        QVERIFY2(during.error.isEmpty(),qPrintable(during.error));
        QCOMPARE(during.data.executed,before.data.executed);QCOMPARE(during.data.pass,before.data.pass);QCOMPARE(during.data.fail,before.data.fail);
        QVERIFY(!PointMatchReportReader::read(f.directory.path()).error.isEmpty());
        QVERIFY(f.db.commit());
        const auto after=PointMatchReportReader::readCommitted(f.directory.path());
        QVERIFY(after.error.isEmpty());QCOMPARE(after.data.pass,0);QVERIFY(after.data.fail>before.data.fail);
    }
    void exportsAndTampering_data(){QTest::addColumn<QString>("format");QTest::newRow("excel")<<QString("xlsx");QTest::newRow("pdf")<<QString("pdf");}
    void exportsAndTampering(){
        QFETCH(QString,format);QTemporaryDir dir;const auto path=dir.filePath("report."+format),config=dir.filePath("config.db");
        auto d=data();d.rows[0].name="=SUM(1,2)";
        const auto exported=PointMatchReportExport::write(d,path,config);QVERIFY2(exported.error.isEmpty(),qPrintable(exported.error));QVERIFY(!exported.reportId.isEmpty());QVERIFY(PointMatchReportExport::verify(path,config).isEmpty());
        QVERIFY(!(QFile::permissions(path)&QFile::WriteOwner));
        if(format=="xlsx"){QXlsx::Document book(path);QVERIFY(book.load());QVERIFY(book.selectSheet("逐点验收明细"));QCOMPARE(book.read(2,2).toString(),QString("=SUM(1,2)"));QCOMPARE(book.read(3,1).toString(),QString("TIMEOUT"));QVERIFY(book.selectSheet("后台事件核对"));QCOMPARE(book.read(3,6).toString(),QString("PASS"));}
        else {QFile file(path);QVERIFY(file.open(QIODevice::ReadOnly));QVERIFY(file.read(5).startsWith("%PDF"));const auto copy=qEnvironmentVariable("PMG_QML_REPORT_PDF");if(!copy.isEmpty())QVERIFY(QFile::copy(path,copy));}
        QVERIFY(!PointMatchReportExport::write(d,path,config).error.isEmpty());QVERIFY(PointMatchReportExport::verify(path,config).isEmpty());
        QVERIFY(QFile::setPermissions(path,QFile::ReadOwner|QFile::WriteOwner));QFile changed(path);QVERIFY(changed.open(QIODevice::Append));changed.write("tamper");changed.close();QVERIFY(!PointMatchReportExport::verify(path,config).isEmpty());
        QVERIFY(QFile::setPermissions(path+".sha256.json",QFile::ReadOwner|QFile::WriteOwner));ReportSealResult reseal;QVERIFY(ReportIntegrity::seal(path,exported.reportId,"本地操作员","2026-09-29",&reseal));QVERIFY(ReportIntegrity::verify(path));QVERIFY(!PointMatchReportExport::verify(path,config).isEmpty());
    }
    void failedExportKeepsExisting(){
        QTemporaryDir dir;auto d=data();const auto config=dir.filePath("broken.db");QFile broken(config);QVERIFY(broken.open(QIODevice::WriteOnly));broken.write("not sqlite");broken.close();
        const auto path=dir.filePath("report.xlsx");QVERIFY(!PointMatchReportExport::write(d,path,config).error.isEmpty());QVERIFY(!QFileInfo::exists(path));QVERIFY(!QFileInfo::exists(path+".sha256.json"));
        QVERIFY(!PointMatchReportExport::write({},path,config).error.isEmpty());QVERIFY(!PointMatchReportExport::write(d,dir.filePath("report.csv"),config).error.isEmpty());
        QFile original(path);QVERIFY(original.open(QIODevice::WriteOnly));original.write("keep");original.close();QVERIFY(!PointMatchReportExport::write(d,path,config).error.isEmpty());QVERIFY(original.open(QIODevice::ReadOnly));QCOMPARE(original.readAll(),QByteArray("keep"));
    }
    void auditTransactionRollback(){
        QTemporaryDir dir;const auto config=dir.filePath("config.db");const auto name=QUuid::createUuid().toString();
        {
            auto db=QSqlDatabase::addDatabase("QSQLITE",name);db.setDatabaseName(config);QVERIFY(db.open());
            ConfigStore store;store.setDatabase(db);store.createTables();QSqlQuery q(db);
            QVERIFY(q.exec("CREATE TRIGGER reject_seal BEFORE INSERT ON security_audit_log WHEN NEW.action='SEAL_REPORT' BEGIN SELECT RAISE(ABORT,'injected'); END"));
            const auto path=dir.filePath("rollback.xlsx");const auto result=PointMatchReportExport::write(data(),path,config);
            QVERIFY(!result.error.isEmpty());QVERIFY(!QFileInfo::exists(path));QVERIFY(!QFileInfo::exists(path+".sha256.json"));
            QVERIFY(q.exec("SELECT COUNT(*) FROM security_audit_log"));QVERIFY(q.next());QCOMPARE(q.value(0).toInt(),0);
        }
        QSqlDatabase::removeDatabase(name);
    }
    void qmlAndLifecycle(){
        ProjectFixture f;QVERIFY(configure(f));ImportPageState imports;WorkflowState workflow;imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto*report=qobject_cast<ReportPageState*>(imports.report());QTRY_VERIFY(imports.hasProject());report->refresh();QTRY_VERIFY(report->canExport());workflow.setNavigation(imports.workflowNavigation());workflow.setCurrentPage(4);
        QQmlApplicationEngine engine;QList<QQmlError>warnings;connect(&engine,&QQmlApplicationEngine::warnings,this,[&](const QList<QQmlError>&w){warnings+=w;});engine.setInitialProperties({{"imports",QVariant::fromValue(&imports)},{"workflow",QVariant::fromValue(&workflow)}});engine.load(QUrl("qrc:/qml/workflowshell.qml"));QVERIFY(!engine.rootObjects().isEmpty());auto*window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(window);window->resize(1920,1000);QTest::qWait(100);
        const auto findItem=[](auto &&self,QQuickItem *item,const QString &name)->QQuickItem*{if(item->objectName()==name)return item;for(auto*child:item->childItems())if(auto*found=self(self,child,name))return found;return nullptr;};
        auto *failures=findItem(findItem,window->contentItem(),"btn_report_filter_failures");QVERIFY(failures);QVERIFY(QMetaObject::invokeMethod(failures,"clicked"));QCOMPARE(report->summary().value("visible").toInt(),1);
        const int fullCount = report->summary().value("count").toInt(); QCOMPARE(fullCount, 2);
        for (const auto &format : {QString("excel"), QString("pdf")}) {
            auto *exportButton = findItem(findItem, window->contentItem(), "btn_report_" + format); QVERIFY(exportButton);
            QCOMPARE(exportButton->property("text").toString(), format == "excel" ? QString("导出完整 Excel") : QString("导出完整 PDF"));
            const QString description = QString("导出完整报告，共 %1 条明细；筛选仅影响页面显示。").arg(fullCount);
            for (const auto &property : {QString("ToolTip.text"), QString("Accessible.description")}) {
                QQmlExpression expression(QQmlEngine::contextForObject(exportButton), exportButton, property);
                const auto value = expression.evaluate();
                QVERIFY2(!expression.hasError(), qPrintable(expression.error().toString()));
                QCOMPARE(value.toString(), description);
            }
            auto *dialog = window->findChild<QObject *>("dlg_report_" + format); QVERIFY(dialog);
            QVERIFY(dialog->property("title").toString().startsWith(format == "excel"
                ? QString("导出完整 Excel 验收报告") : QString("导出完整 PDF 验收报告")));
        }
        auto *clear=findItem(findItem,window->contentItem(),"btn_report_clear");QVERIFY(clear);QVERIFY(QMetaObject::invokeMethod(clear,"clicked"));QCOMPARE(report->summary().value("visible").toInt(),2);report->showDetails(0);QVERIFY(report->detail().contains("验收人"));workflow.setTheme(2);QTest::qWait(30);workflow.setTheme(0);QTest::qWait(30);
        const auto capture=qEnvironmentVariable("PMG_QML_REPORT_CAPTURE");
        if(!capture.isEmpty()) {
            QVERIFY(window->grabWindow().save(capture));
            window->resize(820, 600); QTest::qWait(100);
            QVERIFY(window->grabWindow().save(capture + ".narrow.png"));
            window->resize(1920, 1000);
        }
        for(const auto&w:warnings)qWarning()<<w;QCOMPARE(warnings.size(),0);
        QVERIFY(QMetaObject::invokeMethod(failures, "clicked")); QCOMPARE(report->summary().value("visible").toInt(), 1);
        const auto output=f.source.filePath("ui.xlsx");report->exportReport(QUrl::fromLocalFile(output));QVERIFY(report->exporting());imports.closeProject();QVERIFY(imports.hasProject());QTRY_VERIFY(!report->exporting());QVERIFY2(QFileInfo::exists(output),qPrintable(report->message()));
        QXlsx::Document workbook(output); QVERIFY(workbook.load()); QVERIFY(workbook.selectSheet("逐点验收明细"));
        QStringList statuses;
        for (int row = 2; row < fullCount + 2; ++row) statuses.append(workbook.read(row, 1).toString());
        QCOMPARE(statuses.count("PASS"), 1); QCOMPARE(statuses.count("TIMEOUT"), 1);
        QVERIFY(!workbook.read(fullCount + 2, 1).isValid());
        QCOMPARE(report->summary().value("visible").toInt(), 1);
        QVERIFY(PointMatchReportExport::verify(output, imports.accounts()->configPath()).isEmpty());
        report->refresh();imports.closeProject();QTRY_VERIFY(!report->busy());QVERIFY(!report->canExport());QCOMPARE(report->summary().value("count").toInt(),0);
    }
};
QTEST_MAIN(QmlReportTest)
#include "qmlreporttest.moc"
