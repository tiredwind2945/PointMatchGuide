#include "pointmatchreportreader.h"
#include "pointmatchreportbuilder.h"
#include "pointmatch/common/core/projectmode.h"
#include "store/metadata/projectstore.h"
#include "store/pointdata/mappingstore.h"
#include "pointmatch/stationremotecheck/store/backendverificationstore.h"
#include <QDir>
#include <QFileInfo>
#include <QLockFile>
#include <QSettings>
#include <QSqlError>
#include <QUuid>

PointMatchReportSnapshot PointMatchReportReader::read(const QString &directory)
{
    PointMatchReportSnapshot out; out.directory=directory;
    if(!QFileInfo(QDir(directory).filePath("project.db")).isFile()) {out.error=QStringLiteral("请先打开工程。");return out;}
    QLockFile lock(QDir(directory).filePath(".qmlimport.lock"));lock.setStaleLockTime(0);
    if(!lock.tryLock(0)){out.error=QStringLiteral("工程正在执行任务，请结束后刷新报告。");return out;}
    const auto name="qml-report-"+QUuid::createUuid().toString();
    {
        auto db=QSqlDatabase::addDatabase("QSQLITE",name);
        db.setDatabaseName(QDir(directory).filePath("project.db"));
        db.setConnectOptions("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=1000");
        if(!db.open()||!db.transaction())out.error=db.lastError().text();
        else {
            ProjectStore project;project.setDatabase(db);const auto metadata=project.readProjectMetadata(&out.error);
            ReportData data;data.mode=metadata.value("mode").toString();data.projectName=metadata.value("name").toString();
            if(out.error.isEmpty()&&data.mode!=QLatin1String(ProjectMode::kStationRemoteCheck))out.error=QStringLiteral("此模式的 QML 报告尚未接入，请使用原工作台。");
            MappingStore mappings;mappings.setDatabase(db);
            const auto points=out.error.isEmpty()?mappings.loadPointMappings(1,&out.error):QVector<PointMappingRecord>{};
            BackendVerificationStore backend;backend.setDatabase(db);
            const int run=out.error.isEmpty()?backend.latestRunId(1,&out.error):-1;
            QVector<BackendVerifyResult> results;
            if(out.error.isEmpty()&&run>0){const auto state=backend.runState(run,&out.error);if(out.error.isEmpty()&&state=="VERIFIED")results=backend.loadResults(run,&out.error);}
            if(out.error.isEmpty()){
                QSettings info(QDir(directory).filePath("project_info.ini"),QSettings::IniFormat);
                data.station=info.value("Info/stationName").toString();data.manufacturer=info.value("Info/manufacturer").toString();data.createTime=info.value("Info/createTime").toString();
                data.title=QStringLiteral("站内远动校核验收报告");data.generatedTime=QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss");
                out.data=PointMatchReportBuilder::buildSnapshot(data,points,results);
            }
            db.rollback();
        }
    }
    QSqlDatabase::removeDatabase(name);return out;
}
