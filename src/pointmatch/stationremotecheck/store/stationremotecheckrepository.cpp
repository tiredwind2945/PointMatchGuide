#include "projectdata/matching/gatewaynetworkpolicy.h"
#include "stationremotecheckrepository.h"
#include "projectdata/matching/refmatcher.h"
#include "store/metadata/projectstore.h"
#include "store/pointdata/pointtablestore.h"
#include "store/pointdata/mappingstore.h"
#include "store/pointdata/iedstore.h"
#include "store/configuration/pointmatchconfigstore.h"
#include <QDir>
#include <QFileInfo>
#include <QSqlError>
#include <QUuid>
#include <QHash>
#include <QUrl>
#include <cmath>

StationRemoteCheckSnapshot StationRemoteCheckRepository::read(const QString &directory)
{
    StationRemoteCheckSnapshot s; s.directory = directory;
    if (!QFileInfo(QDir(directory).filePath("project.db")).isFile()) { s.error = QStringLiteral("请先打开工程。"); return s; }
    const QString name = "qml-simulation-read-" + QUuid::createUuid().toString();
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", name);
        db.setDatabaseName(QDir(directory).filePath("project.db"));
        db.setConnectOptions("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=1000");
        if (!db.open() || !db.transaction()) s.error = db.lastError().text();
        else {
            ProjectStore project; project.setDatabase(db); project.readProjectMetadata(&s.error);
            if(s.error.isEmpty()) for(const auto& file:project.getProjectFiles(0,&s.error))
                if(file.value("is_current").toBool()) s.files.append(file);
            MappingStore mapping; mapping.setDatabase(db);
            const auto links = s.error.isEmpty() ? mapping.loadPointMappings(1, &s.error) : QVector<PointMappingRecord>{};
            PointTableStore points; points.setDatabase(db);
            const auto rcd = s.error.isEmpty() ? points.loadAllRcdPoints(&s.error) : QVector<RcdPointRecord>{};
            const auto master = s.error.isEmpty() ? points.loadAllMasterPoints(&s.error) : QVector<MasterPointRecord>{};
            QVariantMap expressions;
            if(s.error.isEmpty()){const auto saved=points.loadRcdExpressions(1,&s.error);for(auto it=saved.cbegin();it!=saved.cend();++it)expressions[it.key()]=it.value();}
            const auto members=s.error.isEmpty()?points.loadRcdMergedMembers(1,&s.error):QVector<RcdMergedMemberRecord>{};
            IedStore ieds;ieds.setDatabase(db);const auto scd=s.error.isEmpty()?ieds.loadAllScdPoints(&s.error):QVector<ScdPointRecord>{};
            QVector<RefMatcher::Entry> entries;QHash<int,ScdPointRecord> byId;
            for(const auto& p:scd){entries.append({p.reference,p.fc,p.iedName,p.ldInst,p.id});byId[p.id]=p;}
            const RefMatcher::Index index(entries);
            PointMatchConfigStore config; config.setDatabase(db);
            if (s.error.isEmpty()) s.parameters = config.load(1, &s.error);
            QHash<int, PointMappingRecord> byRcd;
            for (const auto &m : links) {
                if (!m.rcdPointId) continue;
                if (byRcd.contains(m.rcdPointId)) { s.error = QStringLiteral("存在重复 RCD 映射，请先修复关联。"); break; }
                byRcd.insert(m.rcdPointId, m);
            }
            for (const auto &p : rcd) {
                auto row = byRcd.value(p.id);
                row.rcdPointId = p.id; row.rcdPointNo = p.pointNo; row.rcdPointType = p.pointType;
                row.rcdPointName = p.description.isEmpty() ? p.name : p.description; row.rcdReference = p.reference;
                row.rcdNegative = p.negative; row.rcdComposite = !p.mergedReferences.isEmpty() || !p.mergedErrors.isEmpty();
                if (p.bayId > 0) {
                    row.bayId = p.bayId; row.bayName = p.bayName; row.baySource = "RCD_EXPLICIT";
                }
                s.rows.append(row);
                if(row.id>0 && p.pointType==1 && p.negative==0 && p.mergedReferences.isEmpty() && p.mergedErrors.isEmpty() && gatewayNetworkTarget(p.reference).isValid())
                    s.communicationMappingIds.insert(row.id);
                if(p.pointType==1 && (p.negative==0 || p.negative==1) && p.mergedReferences.isEmpty() && p.mergedErrors.isEmpty()
                    && RefMatcher::signalKind(p.reference)==RefMatcher::SignalKind::Standard)
                {
                    s.ordinaryYxMappingIds.insert(row.id);
                    if(p.negative==1)s.invertedYxMappingIds.insert(row.id);
                }
                if(p.pointType==1 && (!p.mergedReferences.isEmpty() || !p.mergedErrors.isEmpty())) {
                    QVariantList inputs;QString problem=p.mergedErrors.join(QStringLiteral("；"));
                    if(p.negative!=0 && p.negative!=1)problem=QStringLiteral("合成输出极性无效。");
                    for(const auto& m:members)if(m.rcdPointId==p.id) {
                        const auto match=index.match(m.reference);
                        if(!match.complete() || RefMatcher::signalKind(m.reference)!=RefMatcher::SignalKind::Standard) {problem=QStringLiteral("子信号没有唯一完整 SCD 映射：%1").arg(m.reference);continue;}
                        const auto child=byId.value(match.candidates[0].id);
                        if(child.pointType!=1 || child.fc!="ST") {problem=QStringLiteral("当前仅支持布尔遥信参与量：%1").arg(m.reference);continue;}
                        inputs.append(QVariantMap{{"alias",m.alias},{"reference",child.reference},{"scdId",child.id},{"ied",child.iedName}});
                        PointMappingRecord protocol;protocol.scdPointId=child.id;protocol.scdReference=child.reference;protocol.scdPointType=1;protocol.iedName=child.iedName;s.protocolPoints.append(protocol);
                    }
                    s.composites[row.id]={{"root",p.reference},{"expressions",expressions},{"inputs",inputs},{"error",problem}};
                    if(p.negative==1)s.composites[row.id]["inverted"]=true;
                }
            }
            QHash<int, QVector<PointMappingRecord>> byMaster;
            for (const auto &row : s.rows) if (row.masterPointId > 0) byMaster[row.masterPointId].append(row);
            QHash<int, QVector<PointMappingRecord>> compositesByIoa;
            for (const auto &row : s.rows) if (row.rcdPointType == PointType::YX && row.rcdComposite)
                compositesByIoa[row.rcdPointNo].append(row);
            for (const auto &p : master) {
                if (p.pointType != PointType::YX) continue;
                const auto associated = byMaster.value(p.id);
                auto row = associated.size() == 1 ? associated.first() : PointMappingRecord{};
                row.checkStatus = "UNTESTED"; row.testReason.clear();
                row.testValueSent.clear(); row.testValueRecv.clear(); row.lastTestTime.clear();
                row.masterPointId = p.id; row.masterPointNo = p.masterPointNo;
                row.masterPointName = p.name; row.masterPointType = p.pointType;
                row.masterIoa = p.ioa; row.masterAsdu = p.asdu;
                row.masterBayId = p.bayId; row.masterBayName = p.bayName;
                if (associated.size() != 1) row.testReason = associated.isEmpty()
                    ? QStringLiteral("主站点未关联唯一的 RCD/SCD 信号。") : QStringLiteral("主站点存在多个关联，须先修复映射。");
                // Synthetic outputs may have no direct SCD mapping. Resolve their
                // unique RCD parent by output IOA, retaining the master row identity.
                if (associated.isEmpty() && compositesByIoa.value(p.ioa).size() == 1) {
                    const auto parent = compositesByIoa.value(p.ioa).first();
                    row.rcdPointId = parent.rcdPointId; row.rcdPointNo = parent.rcdPointNo;
                    row.rcdPointName = parent.rcdPointName; row.rcdPointType = parent.rcdPointType;
                    row.rcdReference = parent.rcdReference; row.rcdNegative = parent.rcdNegative;
                    row.rcdComposite = true; row.id = parent.id;
                    row.bayId = parent.bayId; row.bayName = parent.bayName; row.baySource = parent.baySource;
                    row.testReason.clear();
                }
                else if (associated.isEmpty() && compositesByIoa.value(p.ioa).size() > 1)
                    row.testReason = QStringLiteral("主站 IOA 对应多个合成 RCD 输出，须先修复关联。");
                if (row.rcdComposite && associated.size() <= 1) {
                    QVariantList choices; int selected = 0;
                    for (const auto &member : members) if (member.rcdPointId == row.rcdPointId) {
                        auto match = index.match(member.reference);
                        if (!match.complete() && match.kind != RefMatcher::MatchKind::Ambiguous) {
                            const auto alternate = RefMatcher::alternateStateLeafReference(member.reference);
                            if (!alternate.isEmpty()) match = index.match(alternate);
                        }
                        const auto target = match.complete() ? byId.value(match.candidates.first().id) : ScdPointRecord{};
                        QString issue;
                        if (!target.id) issue = QStringLiteral("子信号 Reference 未唯一匹配 SCD 点。");
                        else if (target.pointType != PointType::YX || target.fc != "ST")
                            issue = QStringLiteral("所选子信号不是布尔遥信。");
                        // Keep every valid choice in the live transport index so a
                        // selection change also works for compatible leaf references.
                        if (issue.isEmpty()) {
                            PointMappingRecord protocol;
                            protocol.scdPointId = target.id; protocol.scdReference = target.reference;
                            protocol.scdPointType = target.pointType; protocol.iedName = target.iedName;
                            s.protocolPoints.append(protocol);
                        }
                        const auto name = !target.description.isEmpty() ? target.description
                            : !target.name.isEmpty() ? target.name : member.description;
                        choices.append(QVariantMap{{"id", member.id}, {"text", QStringLiteral("%1 [%2]")
                            .arg(name.isEmpty() ? QStringLiteral("子信号") : name, member.reference)},
                            {"name", name}, {"reference", member.reference}, {"scdId", target.id},
                            {"scdReference", target.reference}, {"scdType", target.pointType},
                            {"ied", target.iedName}, {"error", issue}});
                        if (member.selected) selected = choices.size() - 1;
                    }
                    s.childChoices[p.id] = choices;
                    const auto child = choices.value(selected).toMap();
                    s.selectedChildren[p.id] = child.value("id").toInt();
                    row.scdPointId = child.value("scdId").toInt(); row.scdPointType = child.value("scdType").toInt();
                    row.scdReference = child.value("scdReference").toString(); row.iedName = child.value("ied").toString();
                    row.testReason = choices.isEmpty() ? QStringLiteral("合成点没有子信号。") : child.value("error").toString();
                    if (row.scdPointId > 0) s.protocolPoints.append(row);
                }
                s.masterRows.append(row);
            }
            s.protocolPoints+=s.rows;
            const auto &c = s.parameters;
            if (s.error.isEmpty() && (c.timeoutMs < 1 || c.timeoutMs > 600000 || c.retryCount < 0 || c.retryCount > 100
                || c.sendIntervalMs < 0 || c.sendIntervalMs > 600000 || c.timeToleranceSec < 0
                || !std::isfinite(c.ycErrorThresholdPct) || c.ycErrorThresholdPct < 0))
                s.error = QStringLiteral("工程对点参数无效，请修复配置。");
            db.rollback();
        }
    }
    QSqlDatabase::removeDatabase(name);
    if (!s.error.isEmpty()) s.rows.clear();
    return s;
}
StationRemoteCheckRepository::StationRemoteCheckRepository(StationRemoteCheckSnapshot snapshot) : m_snapshot(std::move(snapshot)) {}
QVector<PointMappingRecord> StationRemoteCheckRepository::mappings(int) const { return m_snapshot.rows; }
PointMatchConfig StationRemoteCheckRepository::config(int) const { return m_snapshot.parameters; }
bool StationRemoteCheckRepository::save(const PtmResult &r, const PointAcceptanceMetadata &metadata)
{
    const QString name = "qml-simulation-save-" + QUuid::createUuid().toString();
    bool ok = false;
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", name);
        auto url=QUrl::fromLocalFile(QDir(m_snapshot.directory).filePath("project.db")); url.setQuery("mode=rw");
        db.setDatabaseName(url.toString(QUrl::FullyEncoded));
        db.setConnectOptions("QSQLITE_OPEN_URI;QSQLITE_BUSY_TIMEOUT=1000");
        if (db.open()) {
            MappingStore store; store.setDatabase(db);
            auto completed=metadata;
            completed.acceptorName=m_snapshot.operatorName;
            if(!m_snapshot.channelDescription.isEmpty()) completed.channelResults.prepend(m_snapshot.channelDescription+QStringLiteral("；"));
            ok = store.updateMappingTestResult(r.mappingId, r.status, r.sent, r.recv, r.error, r.reason, completed);
        }
    }
    QSqlDatabase::removeDatabase(name);
    return ok;
}
