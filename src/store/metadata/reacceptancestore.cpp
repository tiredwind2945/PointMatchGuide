#include "reacceptancestore.h"
#include "projectdata/pointtypes.h"
#include <QSqlQuery>
#include <QSqlError>
#include <QMap>
#include <QJsonDocument>
#include <QJsonArray>

namespace {
bool exec(QSqlQuery &q, QString *error) {
    if(q.exec())return true;
    if(error)*error=q.lastError().text();
    return false;
}
QString key(const QVariantMap &p) {return p.value("source").toString()+":"+p.value("type").toString()+":"+p.value("ioa").toString();}
}
bool ReacceptanceStore::createTables(QSqlDatabase db, QString *error)
{
    QSqlQuery q(db);
    const QStringList statements{
        R"SQL(CREATE TABLE IF NOT EXISTS reacceptance_task (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    file_id INTEGER NOT NULL REFERENCES project_file(id),
    source TEXT NOT NULL CHECK(source IN ('mapping','manual','station_auto')),
    point_type INTEGER NOT NULL CHECK(point_type BETWEEN 1 AND 4),
    ioa INTEGER NOT NULL CHECK(ioa BETWEEN 1 AND 16777215),
    point_name TEXT NOT NULL,
    reference TEXT NOT NULL,
    basis TEXT NOT NULL,
    min_run_id INTEGER NOT NULL,
    min_evidence_id INTEGER NOT NULL,
    status TEXT NOT NULL DEFAULT 'PENDING' CHECK(status IN ('PENDING','PASS','FAIL','SUPERSEDED')),
    evidence_id INTEGER NOT NULL DEFAULT 0,
    created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,
    completed_at TEXT NOT NULL DEFAULT '',
    UNIQUE(file_id,source,point_type,ioa)
))SQL",
        "CREATE INDEX IF NOT EXISTS idx_reacceptance_source_point ON reacceptance_task(source,point_type,ioa,status)",
        R"SQL(CREATE TRIGGER IF NOT EXISTS reacceptance_basis_immutable
BEFORE UPDATE OF file_id,source,point_type,ioa,point_name,reference,basis,min_run_id,min_evidence_id,created_at ON reacceptance_task
BEGIN SELECT RAISE(ABORT,'reacceptance basis is immutable'); END)SQL",
        R"SQL(CREATE TRIGGER IF NOT EXISTS reacceptance_no_delete
BEFORE DELETE ON reacceptance_task
BEGIN SELECT RAISE(ABORT,'reacceptance tasks cannot be deleted'); END)SQL",
        R"SQL(CREATE TABLE IF NOT EXISTS station_auto_acceptance (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    run_id INTEGER NOT NULL REFERENCES backend_verify_run(id),
    check_id INTEGER NOT NULL REFERENCES backend_check_revision(id),
    point_type INTEGER NOT NULL,
    ioa INTEGER NOT NULL,
    point_name TEXT NOT NULL,
    reference TEXT NOT NULL,
    status TEXT NOT NULL CHECK(status IN ('PASS','FAIL')),
    basis TEXT NOT NULL,
    UNIQUE(check_id,point_type,ioa)
))SQL",
        "CREATE INDEX IF NOT EXISTS idx_station_auto_acceptance_point ON station_auto_acceptance(basis,point_type,ioa,id)",
        R"SQL(CREATE TRIGGER IF NOT EXISTS station_auto_acceptance_no_update BEFORE UPDATE ON station_auto_acceptance
BEGIN SELECT RAISE(ABORT,'station auto acceptance is append-only'); END)SQL",
        R"SQL(CREATE TRIGGER IF NOT EXISTS station_auto_acceptance_no_delete BEFORE DELETE ON station_auto_acceptance
BEGIN SELECT RAISE(ABORT,'station auto acceptance is append-only'); END)SQL"
    };
    for(const auto &statement:statements){q.prepare(statement);if(!exec(q,error))return false;}
    return true;
}
QString ReacceptanceStore::basis(QSqlDatabase db, QString *error)
{
    QSqlQuery q(db);q.prepare("SELECT id FROM project_file WHERE is_current=1 AND file_type IN (1,2,4) ORDER BY file_type,id");
    if(!exec(q,error))return {};
    QJsonArray ids;while(q.next())ids.append(q.value(0).toInt());
    return QString::fromUtf8(QJsonDocument(ids).toJson(QJsonDocument::Compact));
}
QVariantList ReacceptanceStore::capture(QSqlDatabase db, QString *error)
{
    if(error)error->clear();
    QMap<QString,QVariantMap> points;
    QSqlQuery q(db);
    q.prepare("SELECT r.point_type,r.point_no,r.description,r.reference FROM point_mapping m JOIN rcd_point r ON r.id=m.rcd_point_id WHERE m.check_status='PASS'");
    if(!exec(q,error))return {};
    while(q.next()){
        QVariantMap p{{"source","mapping"},{"type",q.value(0)},{"ioa",normalize104Ioa(q.value(0).toInt(),q.value(1).toInt())},{"name",q.value(2).toString()},{"reference",q.value(3).toString()}};
        points[key(p)]=p;
    }
    if(db.tables().contains("master_simulation_confirmation")){
        q.prepare("SELECT c.point_type,c.ioa FROM master_simulation_confirmation c WHERE c.status='PASS' AND c.id=(SELECT MAX(x.id) FROM master_simulation_confirmation x WHERE x.point_type=c.point_type AND x.ioa=c.ioa)");
        if(!exec(q,error))return {};
        while(q.next()){
            QVariantMap p{{"source","manual"},{"type",q.value(0)},{"ioa",q.value(1)},{"name",QStringLiteral("人工预验收点 %1").arg(q.value(1).toInt())},{"reference",QString()}};
            points[key(p)]=p;
        }
    }
    if(db.tables().contains("station_auto_acceptance") && db.tables().contains("backend_verify_run")) {
        const auto currentBasis=basis(db,error);if(error && !error->isEmpty())return {};
        q.prepare("SELECT a.point_type,a.ioa,a.point_name,a.reference FROM station_auto_acceptance a JOIN backend_verify_run r ON r.id=a.run_id WHERE a.status='PASS' AND a.basis=? AND r.state='VERIFIED' AND r.current_check_id=a.check_id AND a.id=(SELECT MAX(b.id) FROM station_auto_acceptance b JOIN backend_verify_run s ON s.id=b.run_id WHERE b.point_type=a.point_type AND b.ioa=a.ioa AND b.basis=a.basis AND s.state='VERIFIED' AND s.current_check_id=b.check_id)");
        q.addBindValue(currentBasis);if(!exec(q,error))return {};
        while(q.next()) { QVariantMap p{{"source","station_auto"},{"type",q.value(0)},{"ioa",q.value(1)},{"name",q.value(2)},{"reference",q.value(3)},{"currentPass",true}};points[key(p)]=p; }
    }
    q.prepare("SELECT source,point_type,ioa,point_name,reference FROM reacceptance_task WHERE status IN ('PENDING','FAIL') ORDER BY id");
    if(!exec(q,error))return {};
    while(q.next()){
        QVariantMap p{{"source",q.value(0)},{"type",q.value(1)},{"ioa",q.value(2)},{"name",q.value(3)},{"reference",q.value(4)}};
        p["currentPass"]=points.value(key(p)).value("currentPass");
        points[key(p)]=p;
    }
    QVariantList out;for(const auto &p:points)out.append(p);return out;
}
bool ReacceptanceStore::create(QSqlDatabase db,int fileType,const QVariantList &points,QString *error)
{
    if(points.isEmpty())return true;
    const auto frozen=basis(db,error);if(frozen.isEmpty())return false;
    QSqlQuery q(db);q.prepare("SELECT id FROM project_file WHERE file_type=? AND is_current=1");q.addBindValue(fileType);
    if(!exec(q,error)||!q.next()){if(error && error->isEmpty())*error=QStringLiteral("重验任务缺少当前文件版本。");return false;}
    const int fileId=q.value(0).toInt();int runId=0, autoRunId=0;
    if(db.tables().contains("master_simulation_run")){
        q.prepare("SELECT COALESCE(MAX(id),0) FROM master_simulation_run");if(!exec(q,error)||!q.next())return false;runId=q.value(0).toInt();
    }
    if(db.tables().contains("backend_verify_run")) {
        q.prepare("SELECT COALESCE(MAX(id),0) FROM backend_verify_run");if(!exec(q,error)||!q.next())return false;autoRunId=q.value(0).toInt();
    }
    for(const auto &value:points){const auto p=value.toMap();
        q.prepare("UPDATE reacceptance_task SET status='SUPERSEDED' WHERE source=? AND point_type=? AND ioa=? AND status IN ('PENDING','FAIL') AND file_id<>?");
        q.addBindValue(p.value("source"));q.addBindValue(p.value("type"));q.addBindValue(p.value("ioa"));q.addBindValue(fileId);if(!exec(q,error))return false;
        q.prepare(p.value("source")=="mapping" ? "SELECT COALESCE(MAX(id),0) FROM point_acceptance_record" : p.value("source")=="station_auto" ? "SELECT COALESCE(MAX(id),0) FROM station_auto_acceptance" : "SELECT COALESCE(MAX(id),0) FROM master_simulation_confirmation");
        if(!exec(q,error)||!q.next())return false;const auto evidenceFloor=q.value(0).toLongLong();
        q.prepare("INSERT INTO reacceptance_task(file_id,source,point_type,ioa,point_name,reference,basis,min_run_id,min_evidence_id) VALUES(?,?,?,?,?,?,?,?,?)");
        q.addBindValue(fileId);q.addBindValue(p.value("source"));q.addBindValue(p.value("type"));q.addBindValue(p.value("ioa"));q.addBindValue(p.value("name").toString().isEmpty()?QStringLiteral(""):p.value("name").toString());q.addBindValue(p.value("reference").toString().isEmpty()?QStringLiteral(""):p.value("reference").toString());q.addBindValue(frozen);q.addBindValue(p.value("source")=="station_auto"?autoRunId:runId);q.addBindValue(evidenceFloor);
        if(!exec(q,error))return false;
    }
    return true;
}
bool ReacceptanceStore::record(QSqlDatabase db,const QString &source,int type,int ioa,const QString &status,qint64 evidenceId,int runId)
{
    // Result Store tests may use a minimal database without engineering metadata.
    if(!db.tables().contains("reacceptance_task"))return true;
    QString error;const auto frozen=basis(db,&error);if(!error.isEmpty())return false;
    QSqlQuery q(db);
    q.prepare("UPDATE reacceptance_task SET status=?,evidence_id=?,completed_at=CURRENT_TIMESTAMP WHERE source=? AND point_type=? AND ioa=? AND basis=? AND status IN ('PENDING','FAIL','PASS') AND (?='mapping' OR min_run_id<?) AND min_evidence_id<?");
    q.addBindValue(status=="PASS"?"PASS":status=="UNTESTED"?"PENDING":"FAIL");q.addBindValue(evidenceId);
    q.addBindValue(source);q.addBindValue(type);q.addBindValue(ioa);q.addBindValue(frozen);q.addBindValue(source);q.addBindValue(runId);q.addBindValue(evidenceId);
    return exec(q,nullptr);
}
bool ReacceptanceStore::recordMapping(QSqlDatabase db,qint64 id)
{
    if(!db.tables().contains("reacceptance_task"))return true;
    QSqlQuery q(db);q.prepare("SELECT point_type,rcd_point_no,status FROM point_acceptance_record WHERE id=?");q.addBindValue(id);
    if(!exec(q,nullptr)||!q.next())return false;
    return record(db,"mapping",q.value(0).toInt(),normalize104Ioa(q.value(0).toInt(),q.value(1).toInt()),q.value(2).toString(),id,0);
}
bool ReacceptanceStore::recordManual(QSqlDatabase db,qint64 id,int runId,int type,int ioa,const QString &status)
{return record(db,"manual",type,ioa,status,id,runId);}
bool ReacceptanceStore::recordStationAuto(QSqlDatabase db,int runId,int checkId,int type,int ioa,
    const QString &name,const QString &reference,const QString &status,const QString &frozenBasis)
{
    if(!db.tables().contains("reacceptance_task"))return true;
    QString error;const auto current=basis(db,&error);
    if(!error.isEmpty())return false;
    if(frozenBasis.isEmpty() || frozenBasis!=current)return true;
    QSqlQuery q(db);q.prepare("INSERT INTO station_auto_acceptance(run_id,check_id,point_type,ioa,point_name,reference,status,basis) VALUES(?,?,?,?,?,?,?,?)");
    q.addBindValue(runId);q.addBindValue(checkId);q.addBindValue(type);q.addBindValue(ioa);q.addBindValue(name.isNull()?QStringLiteral(""):name);q.addBindValue(reference.isNull()?QStringLiteral(""):reference);q.addBindValue(status);q.addBindValue(frozenBasis);
    return exec(q,nullptr) && record(db,"station_auto",type,ioa,status,q.lastInsertId().toLongLong(),runId);
}
bool ReacceptanceStore::invalidateStationAuto(QSqlDatabase db,int runId,int checkId)
{
    if(!db.tables().contains("reacceptance_task") || checkId<=0)return true;
    QSqlQuery q(db);q.prepare("UPDATE reacceptance_task SET status='PENDING',evidence_id=0,completed_at='' WHERE source='station_auto' AND status IN ('PASS','FAIL') AND evidence_id IN (SELECT id FROM station_auto_acceptance WHERE run_id=? AND check_id=?)");
    q.addBindValue(runId);q.addBindValue(checkId);return exec(q,nullptr);
}
QVariantList ReacceptanceStore::tasks(QSqlDatabase db,QString *error)
{
    QVariantList result;QSqlQuery q(db);
    q.prepare("SELECT t.id,t.file_id,t.source,t.point_type,t.ioa,t.point_name,t.reference,t.status,t.evidence_id,t.created_at,t.completed_at,f.file_type,f.version FROM reacceptance_task t JOIN project_file f ON f.id=t.file_id WHERE t.status<>'SUPERSEDED' ORDER BY t.id DESC");
    if(!exec(q,error))return {};
    while(q.next())result.append(QVariantMap{{"id",q.value(0)},{"fileId",q.value(1)},{"source",q.value(2)},{"type",q.value(3)},{"ioa",q.value(4)},{"name",q.value(5)},{"reference",q.value(6)},{"status",q.value(7)},{"evidenceId",q.value(8)},{"createdAt",q.value(9)},{"completedAt",q.value(10)},{"fileType",q.value(11)},{"version",q.value(12)}});
    return result;
}
QStringList ReacceptanceStore::reportNotes(QSqlDatabase db,QString *error)
{
    const auto rows=tasks(db,error);if(rows.isEmpty())return {};
    int pending=0;for(const auto &v:rows)if(v.toMap().value("status")!="PASS")++pending;
    QStringList notes{QStringLiteral("版本重验：未完成 %1 项；历史 PASS 不代表新版本重验完成。").arg(pending)};
    for(const auto &v:rows){const auto p=v.toMap();notes.append(QStringLiteral("重验 #%1 · 文件 #%2 · %3/%4 · IOA %5 · %6 · %7 · 证据 #%8")
        .arg(p.value("id").toString(),p.value("fileId").toString(),p.value("source").toString(),p.value("type").toString(),p.value("ioa").toString(),p.value("name").toString(),p.value("status").toString(),p.value("evidenceId").toString()));}
    return notes;
}
