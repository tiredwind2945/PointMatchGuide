#include "validationtask.h"
#include "store/metadata/projectstore.h"
#include "store/pointdata/iedstore.h"
#include "store/pointdata/mappingstore.h"
#include "store/pointdata/pointtablestore.h"
#include <QDir>
#include <QFileInfo>
#include <QLockFile>
#include <QSqlError>
#include <QUuid>

namespace {
void readSnapshot(QSqlDatabase &db, ValidationBatch &batch)
{
    auto &s = batch.snapshot;
    ProjectStore projects; projects.setDatabase(db);
    const auto metadata=projects.readProjectMetadata(&batch.error);s.mode=metadata.value("mode").toString();
    if (!batch.error.isEmpty()) return;
    const auto files = projects.getProjectFiles(0, &batch.error);
    if (!batch.error.isEmpty()) return;
    QSet<int> types;
    for (const auto &f : files) {
        if (f.value("is_current").toInt() != 1) continue;
        const int type = f.value("file_type").toInt();
        if (type < 1 || type > 4) continue;
        if(s.mode=="master_station_simulation" && type!=2 && type!=4)continue;
        if (types.contains(type)) { batch.error = QStringLiteral("存在多个当前文件版本，请修复工程后重试。"); return; }
        types.insert(type);
        QString path = f.value("file_path").toString();
        if (QDir::isRelativePath(path)) path = QDir(s.projectDir).filePath(path);
        if (type == 1) { s.scdFile = path; s.categories << "SCD"; }
        if (type == 2) { s.rcdFile = path; s.categories << "RCD"; }
        if (type == 3) { s.cimeFile = path; s.categories << "CIME"; }
        if (type == 4) { s.excelFile = path; s.categories << "PointTable"; }
        if (!QFileInfo(path).isFile()) {
            batch.error = QStringLiteral("已导入文件不存在：%1。请重新导入后校验。").arg(path); return;
        }
    }
    if (s.categories.isEmpty()) { batch.error = QStringLiteral("请先导入工程文件。"); return; }
    if(s.mode=="master_station_simulation"){
        if(!s.categories.contains("PointTable"))s.categories<<"PointTable";
        s.coherence.coherenceScope=CoherenceCheckScope::MasterToRcd;
        if(!types.contains(2))return;
        PointTableStore points;points.setDatabase(db);MappingStore maps;maps.setDatabase(db);
        const auto master=points.loadAllMasterPoints(&batch.error);if(!batch.error.isEmpty())return;
        const auto rcd=points.loadAllRcdPoints(&batch.error);if(!batch.error.isEmpty())return;
        const auto links=maps.loadPointMappings(1,&batch.error);if(!batch.error.isEmpty())return;
        QSet<int> used;
        for(const auto &m:master){
            CoherenceRow row;row.rowIndex=s.coherence.coherenceRows.size();row.masterPointNo=QString::number(m.masterPointNo);row.masterName=m.name;row.masterType=m.pointType;row.type=pointTypeName(m.pointType);row.ioa=QString::number(normalize104Ioa(m.pointType,m.ioa));
            QVector<RcdPointRecord> candidates;PointMappingRecord confirmed;
            for(const auto &link:links)if(link.masterPointId==m.id&&link.manualConfirmed){if(confirmed.id){batch.error=QStringLiteral("主站点存在多个人工确认映射。");return;}confirmed=link;}
            for(const auto &r:rcd)if(confirmed.id?r.id==confirmed.rcdPointId:(r.pointType==m.pointType && normalize104Ioa(r.pointType,r.pointNo)==normalize104Ioa(m.pointType,m.ioa)))candidates.append(r);
            if(!confirmed.id && candidates.isEmpty()){
                QVector<RcdPointRecord> otherTypes;
                for(const auto &r:rcd)if(normalize104Ioa(r.pointType,r.pointNo)==normalize104Ioa(m.pointType,m.ioa))otherTypes.append(r);
                if(otherTypes.size()==1)candidates=otherTypes;
                else if(otherTypes.size()>1)row.mergedErrors.append(QStringLiteral("同 IOA 存在其他类型的 RCD 点，请人工指定关联"));
            }
            if(candidates.size()>1){batch.error=QStringLiteral("主站 IOA %1 无法唯一对应 RCD。").arg(row.ioa);return;}
            if(candidates.size()==1){const auto &r=candidates.first();used.insert(r.id);row.rcdPointNo=QString::number(r.pointNo);row.rcdIoa=QString::number(normalize104Ioa(r.pointType,r.pointNo));row.rcdName=r.description;row.rcdType=r.pointType;row.rcdRef=r.reference;
                for(const auto &link:links)if(link.rcdPointId==r.id&&link.masterPointId==m.id){row.mappingId=link.id;row.manualConfirmed=link.manualConfirmed;break;}}
            s.coherence.coherenceRows.append(row);
        }
        for(const auto &r:rcd)if(!used.contains(r.id))s.rcdExtraPoints.append(pointTypeName(r.pointType)+" "+QString::number(r.pointNo)+" · "+r.description);
        return;
    }
    IedStore ieds; ieds.setDatabase(db);
    const auto devices = ieds.loadIeds(&batch.error);
    if (!batch.error.isEmpty()) return;
    const auto points = ieds.loadAllScdPoints(&batch.error);
    if (!batch.error.isEmpty()) return;
    QHash<int, QVector<Point>> grouped;
    for (const auto &p : points) {
        Point point;
        point.ldInst = p.ldInst; point.lnClass = p.lnClass; point.lnInst = p.lnInst;
        point.doName = p.doName; point.daName = p.daName; point.fc = p.fc;
        point.reference = p.reference; point.desc = p.description;
        grouped[p.iedId].append(point);
        s.coherence.scdEntries.append({p.reference, p.fc, p.iedName, p.ldInst, p.id, !p.daName.isEmpty()});
    }
    for (const auto &d : devices) {
        IEDInfo ied;
        ied.name = d.value("name").toString(); ied.desc = d.value("description").toString();
        ied.manufacturer = d.value("manufacturer").toString();
        AccessPointInfo ap;
        ap.name = d.value("access_point").toString(); ap.ip = d.value("ip").toString();
        ap.subnet = d.value("subnet").toString(); ap.gateway = d.value("gateway").toString();
        ap.ipB = d.value("ip_b").toString(); ap.subnetB = d.value("subnet_b").toString();
        ap.gatewayB = d.value("gateway_b").toString();
        if (!ap.name.isEmpty()) ied.accessPoints.append(ap);
        ied.points = grouped.value(d.value("id").toInt());
        s.ieds.append(ied); s.coherence.iedNames.insert(ied.name);
    }
    if (!types.contains(2)) return;
    PointTableStore table; table.setDatabase(db);
    const auto rcd = table.loadAllRcdPoints(&batch.error);
    if (!batch.error.isEmpty()) return;
    MappingStore mappings; mappings.setDatabase(db);
    const auto links = mappings.loadPointMappings(1, &batch.error);
    if (!batch.error.isEmpty()) return;
    QHash<int, QVector<PointMappingRecord>> byRcd;
    for (const auto &link : links) byRcd[link.rcdPointId].append(link);
    s.coherence.coherenceScope = types.contains(4) ? CoherenceCheckScope::RcdToScdToMaster : CoherenceCheckScope::RcdToScd;
    // RCD is the authoritative collection, including points whose mapping row is absent.
    for (const auto &p : rcd) {
        if (p.pointType != PointType::YX && p.pointType != PointType::YC) continue;
        const auto candidates = byRcd.value(p.id);
        if (candidates.size() > 1) {
            batch.error = QStringLiteral("RCD 点 %1 存在多条映射，请核对关联后重新校验。").arg(p.pointNo);
            return;
        }
        const auto link = candidates.isEmpty() ? PointMappingRecord{} : candidates.first();
        CoherenceRow row;
        row.rowIndex = s.coherence.coherenceRows.size(); row.mappingId = link.id;
        row.manualConfirmed = link.manualConfirmed;
        row.rcdPointNo = QString::number(p.pointNo); row.rcdName = p.description.trimmed();
        row.type = pointTypeName(p.pointType); row.rcdRef = p.reference.trimmed();
        row.rcdType = p.pointType; row.mergedReferences = p.mergedReferences; row.mergedErrors = p.mergedErrors;
        row.scdRef = link.scdReference.trimmed(); row.scdType = link.scdPointType;
        row.masterPointNo = link.masterPointNo > 0 ? QString::number(link.masterPointNo) : QString();
        row.masterName = link.masterPointName.trimmed(); row.masterType = link.masterPointType;
        row.ioa = link.masterIoa > 0 ? QString::number(link.masterIoa) : QString();
        s.coherence.coherenceRows.append(row);
    }
}
}

ValidationBatch ValidationTask::run(const QString &directory,
                                   const std::function<void(const QString &)> &progress)
{
    ValidationBatch batch;
    batch.snapshot.projectDir = QFileInfo(directory).canonicalFilePath();
    if (directory.isEmpty() || !QFileInfo(QDir(directory).filePath("project.db")).isFile()) {
        batch.error = QStringLiteral("请先打开有效工程。"); return batch;
    }
    QLockFile lock(QDir(batch.snapshot.projectDir).filePath(".qmlimport.lock"));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(0)) { batch.error = QStringLiteral("工程正在导入或校验，请完成当前操作后重试。"); return batch; }
    if (progress) progress(QStringLiteral("正在读取工程校验快照…"));
    const QString name = "qml-validation-" + QUuid::createUuid().toString();
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", name);
        db.setDatabaseName(QDir(batch.snapshot.projectDir).filePath("project.db"));
        db.setConnectOptions("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=1000");
        if (!db.open() || !db.transaction()) batch.error = db.lastError().text();
        else { readSnapshot(db, batch); db.rollback(); }
        db.close();
    }
    QSqlDatabase::removeDatabase(name);
    if (!batch.error.isEmpty()) return batch;
    FileValidationWorker fileWorker(batch.snapshot);
    QObject::connect(&fileWorker, &FileValidationWorker::progressText, &fileWorker,
                     [&](const QString &text) { if (progress) progress(text); });
    QObject::connect(&fileWorker, &FileValidationWorker::finished, &fileWorker,
                     [&](const ValidateResult &result) { batch.files = result; });
    fileWorker.process();
    for(const auto &p:batch.snapshot.rcdExtraPoints)batch.files.addWarning("RCD","RCD902","RCD 多余点","此点不在主站点表基准集合中。",p);
    if (batch.snapshot.categories.contains("SCD") && batch.snapshot.ieds.isEmpty())
        batch.files.addError("SCD", "SCD901", "未解析出 IED", "数据库中没有 SCD 解析结果，请重新导入 SCD。");
    if (batch.snapshot.categories.contains("RCD")) {
        CoherenceCheckWorker coherenceWorker(batch.snapshot.coherence);
        QObject::connect(&coherenceWorker, &CoherenceCheckWorker::progressText, &coherenceWorker,
                         [&](const QString &text) { if (progress) progress(text); });
        QObject::connect(&coherenceWorker, &CoherenceCheckWorker::finished, &coherenceWorker,
                         [&](const QVector<CoherenceRowResult> &rows) { batch.coherence = rows; });
        coherenceWorker.process();
    }
    batch.completed = batch.coherence.size() == batch.snapshot.coherence.coherenceRows.size();
    if (!batch.completed) batch.error = QStringLiteral("校验中断，请重新执行。");
    return batch;
}
