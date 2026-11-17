#include "stationautorepository.h"
#include "stationcapturewritelock.h"
#include "backendverificationstore.h"
#include "store/metadata/projectdatabase.h"
#include <QJsonDocument>
#include <QSqlError>
#include <QSqlQuery>
#include <QLockFile>
#include <QDir>
#include "store/configuration/pointmatchconfigstore.h"
#include "store/pointdata/pointtablestore.h"
#include "stationremotecheckrepository.h"

QString StationAutoRepository::begin(const QString &directory, const BackendVerificationContext &context, int &runId)
{
    ProjectDatabase connection(directory, false);
    if (!connection.error().isEmpty()) return connection.error();
    auto db = connection.database();
    QSqlQuery begin(db);if(!begin.exec("BEGIN IMMEDIATE"))return begin.lastError().text();
    BackendVerificationStore store; store.setDatabase(db);
    QString error;
    if (!BackendVerificationStore::validateSchema(db, &error)) { db.rollback(); return error; }
    const int id = context.basis.value("backendCheckKind").toString()=="SOE"
        ? store.beginSoeRun(1, context) : store.beginRun(1, context);
    if (id <= 0) { db.rollback(); return QStringLiteral("自动校核任务创建失败，未发送数据。"); }
    if (!db.commit()) return db.lastError().text();
    runId = id; return {};
}
QString StationAutoRepository::resultJson(const StationAutoYxResult &result)
{
    return QString::fromUtf8(QJsonDocument(QJsonObject{{"masterId", result.masterId}, {"status", result.status},
        {"sent", result.sent}, {"received", result.received}, {"reason", result.reason},
        {"stage",result.stage},{"startedAt",result.startedAt.toUTC().toString(Qt::ISODateWithMs)},
        {"finishedAt",result.finishedAt.toUTC().toString(Qt::ISODateWithMs)}}).toJson(QJsonDocument::Compact));
}
QString StationAutoRepository::saveInterval(const QString &directory,int intervalMs)
{
    if(intervalMs<10 || intervalMs>300000)return QStringLiteral("发送间隔须为 10～300000 ms。");
    QLockFile lock(QDir(directory).filePath(".qmlimport.lock"));lock.setStaleLockTime(0);
    if(!lock.tryLock(0))return QStringLiteral("工程正在执行其他任务，发送间隔未保存。");
    ProjectDatabase connection(directory,false);
    if(!connection.error().isEmpty())return connection.error();
    auto db=connection.database();QSqlQuery begin(db);
    if(!begin.exec("BEGIN IMMEDIATE"))return begin.lastError().text();
    PointMatchConfigStore store;store.setDatabase(db);QString error;
    auto config=store.load(1,&error);
    if(!error.isEmpty()){db.rollback();return error;}
    config.sendIntervalMs=intervalMs;
    if(!store.save(1,config)){db.rollback();return QStringLiteral("发送间隔保存失败，原参数已保留。");}
    if(!db.commit())return db.lastError().text();
    return {};
}
QString StationAutoRepository::selectChild(const QString &directory, int masterId, int memberId)
{
    QLockFile lock(QDir(directory).filePath(".qmlimport.lock")); lock.setStaleLockTime(0);
    if (!lock.tryLock(0)) return QStringLiteral("工程正在执行其他任务，子信号未修改。");
    const auto snapshot = StationRemoteCheckRepository::read(directory);
    if (!snapshot.error.isEmpty()) return snapshot.error;
    int rcdId = 0; bool found = false;
    for (const auto &point : snapshot.masterRows) if (point.masterPointId == masterId) rcdId = point.rcdPointId;
    for (const auto &value : snapshot.childChoices.value(masterId))
        found |= value.toMap().value("id").toInt() == memberId;
    if (!rcdId || !found || memberId <= 0) return QStringLiteral("子信号不属于此主站点，请刷新后重试。");
    ProjectDatabase connection(directory, false);
    if (!connection.error().isEmpty()) return connection.error();
    PointTableStore points; points.setDatabase(connection.database());
    return points.selectRcdMergedMember(1, rcdId, memberId) ? QString()
        : QStringLiteral("子信号保存失败，原选择已保留。");
}
QString StationAutoRepository::saveResults(const QString &directory, int runId,
    const QVector<StationAutoYxResult> &results, const QString &actor)
{
    QMutexLocker lock(&stationCaptureWriteMutex());
    ProjectDatabase connection(directory, false);
    if (!connection.error().isEmpty()) return connection.error();
    auto db = connection.database();
    QSqlQuery begin(db);
    if(!begin.exec(QStringLiteral("PRAGMA busy_timeout=%1").arg(stationCaptureBusyTimeoutMs)))
        return QStringLiteral("自动遥信点结果保存失败：%1").arg(begin.lastError().text());
    if(!begin.exec("BEGIN IMMEDIATE"))
        return QStringLiteral("自动遥信点结果保存失败：%1").arg(begin.lastError().text());
    BackendVerificationStore store; store.setDatabase(db);
    QVector<QString> json;json.reserve(results.size());
    for(const auto &result:results)json.append(resultJson(result));
    QString error;
    if(!store.appendAutomaticResults(runId,json,actor,&error)){
        db.rollback();return QStringLiteral("自动遥信点结果保存失败，待写结果已保留：%1").arg(error);
    }
    if (!db.commit()) return QStringLiteral("自动遥信点结果提交失败：%1").arg(db.lastError().text());
    return {};
}
