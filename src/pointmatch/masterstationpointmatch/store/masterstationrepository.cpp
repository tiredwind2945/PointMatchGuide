#include "masterstationrepository.h"
#include "store/metadata/projectdatabase.h"
#include "store/metadata/projectstore.h"
#include "store/pointdata/pointtablestore.h"
#include "store/pointdata/mappingstore.h"
#include "store/pointdata/iedstore.h"
#include "projectdata/matching/refmatcher.h"
#include "pointmatch/common/core/projectmode.h"
#include <QHash>
#include <QSqlError>
#include <QStringList>
#include <QJsonArray>
#include <QJsonDocument>
#include <QCryptographicHash>
#include <QFile>
#include <QMap>
#include <algorithm>
#include "store/configuration/channelconfigstore.h"
#include "projectdata/matching/gatewaynetworkpolicy.h"
namespace {
QString canonicalMemberReference(const QString &reference)
{
    return RefMatcher::canonicalReference(RefMatcher::normalizeRcdRef(reference));
}
QJsonObject taskPointJson(const MasterStationTaskPoint &p)
{
    return {{"masterPointId",p.masterPointId},{"ioa",double(p.ioa)},{"pointType",p.pointType},
        {"pointName",p.pointName},{"iedName",p.iedName},{"reference",p.reference},
        {"mappingId",p.mappingId},{"childMemberId",p.childMemberId},{"diagnostic",p.diagnostic}};
}
void buildTaskBasis(MasterStationSnapshot &out, const QVariantMap &metadata, const QVector<QVariantMap> &files,
    const QVector<QVariantMap> &ieds, const Iec104Config &config104,
    const Protocol61850Config &config61850)
{
    QJsonArray fileRows, masterRows, rcdRows, scdRows, mappingRows, memberRows, routeRows, iedRows;
    QMap<int,QVariantMap> sortedFiles;
    for (const auto &file : files)
        if (file.value("is_current").toBool() && (file.value("file_type").toInt()==1
            || file.value("file_type").toInt()==2 || file.value("file_type").toInt()==4)) sortedFiles[file.value("id").toInt()]=file;
    for (const auto &file : sortedFiles) {
        QString sha256, actualMd5;
        QFile source(file.value("file_path").toString());
        if (source.open(QIODevice::ReadOnly)) {
            QCryptographicHash shaHash(QCryptographicHash::Sha256), md5Hash(QCryptographicHash::Md5);
            while (!source.atEnd()) {
                const auto bytes=source.read(64 * 1024);
                if(bytes.isEmpty())break;
                shaHash.addData(bytes);md5Hash.addData(bytes);
            }
            if(source.error()==QFileDevice::NoError) {
                sha256=QString::fromLatin1(shaHash.result().toHex());
                actualMd5=QString::fromLatin1(md5Hash.result().toHex());
            }
        }
        const auto registeredMd5=file.value("md5").toString().trimmed();
        fileRows.append(QJsonObject{{"id",file.value("id").toInt()},{"type",file.value("file_type").toInt()},
            {"version",file.value("version").toString()},{"name",file.value("file_name").toString()},
            {"md5",registeredMd5},{"actualMd5",actualMd5},{"sha256",sha256},{"readable",!sha256.isEmpty()},
            {"md5Matches",registeredMd5.isEmpty() || (!actualMd5.isEmpty() && actualMd5.compare(registeredMd5,Qt::CaseInsensitive)==0)}});
    }
    QMap<int,MasterPointRecord> sortedMaster;
    for (const auto &p : out.master) sortedMaster[p.id]=p;
    QHash<quint64,int> sources;
    const auto sourceKey=[](int type,int ioa){return (quint64(quint32(type))<<32)|quint32(normalize104Ioa(type,ioa));};
    for (const auto &p : out.master) ++sources[sourceKey(p.pointType,p.ioa)];
    QHash<int, QVector<MasterStationRoute>> routesByMaster;
    for (const auto &route : out.routes)
        routesByMaster[route.mapping.masterPointId].append(route);
    for (const auto &p : sortedMaster) {
        masterRows.append(QJsonObject{{"id",p.id},{"number",p.masterPointNo},{"name",p.name},
            {"bayId",p.bayId},{"bayName",p.bayName},{"description",p.description},{"type",p.pointType},{"ioa",p.ioa},{"asdu",p.asdu},{"ratio",p.ratio},{"remark",p.remark}});
        MasterStationTaskPoint point;
        point.masterPointId=p.id; point.ioa=quint32(normalize104Ioa(p.pointType,p.ioa));
        point.pointType=p.pointType; point.pointName=p.name;
        const auto routes = routesByMaster.value(p.id);
        if (routes.size()==1) {
            const auto &route=routes.first(); const auto &m=route.mapping;
            point.mappingId=m.id; point.childMemberId=route.childMemberId; point.iedName=m.iedName; point.reference=m.scdReference;
            if (!isMasterStationRouteExecutable(route,config104.asdu)) point.diagnostic=QStringLiteral("映射或所选子信号不满足转发条件。");
        } else point.diagnostic=routes.isEmpty()?QStringLiteral("未建立可执行路由。"):QStringLiteral("主站点关联存在歧义。");
        if (sources.value(sourceKey(p.pointType,p.ioa))>1) point.diagnostic=QStringLiteral("同类型主站 IOA 重复，不能唯一定位。");
        if (p.pointType!=PointType::YX && p.pointType!=PointType::YC) point.diagnostic=QStringLiteral("当前厂站任务仅转发遥信、遥测。");
        out.taskPoints.append(point);
    }
    QMap<int,RcdPointRecord> sortedRcd; for(const auto &p:out.rcd)sortedRcd[p.id]=p;
    for(const auto &p:sortedRcd)rcdRows.append(QJsonObject{{"id",p.id},{"number",p.pointNo},{"type",p.pointType},{"name",p.name},
        {"bayId",p.bayId},{"bayName",p.bayName},{"reference",p.reference},{"negative",p.negative},{"order",p.orderIndex},
        {"members",QJsonArray::fromStringList(p.mergedReferences)},{"errors",QJsonArray::fromStringList(p.mergedErrors)}});
    QMap<int,ScdPointRecord> sortedScd; for(const auto &p:out.scd)sortedScd[p.id]=p;
    for(const auto &p:sortedScd)scdRows.append(QJsonObject{{"id",p.id},{"iedId",p.iedId},{"ied",p.iedName},{"reference",p.reference},{"type",p.pointType},{"fc",p.fc}});
    QMap<int,PointMappingRecord> sortedMappings; for(const auto &p:out.mappings)sortedMappings[p.id]=p;
    for(const auto &p:sortedMappings)mappingRows.append(QJsonObject{{"id",p.id},{"masterId",p.masterPointId},{"rcdId",p.rcdPointId},
        {"bayId",p.bayId},{"bayName",p.bayName},{"baySource",p.baySource},{"masterBayId",p.masterBayId},{"masterBayName",p.masterBayName},{"scdId",p.scdPointId},{"status",p.mappingStatus},{"manual",p.manualConfirmed},{"negative",p.rcdNegative}});
    QMap<int,RcdMergedMemberRecord> sortedMembers; for(const auto &p:out.members)sortedMembers[p.id]=p;
    for(const auto &p:sortedMembers)memberRows.append(QJsonObject{{"id",p.id},{"parentId",p.rcdPointId},{"order",p.sequenceNo},{"reference",p.reference},{"alias",p.alias}});
    QMap<int,QVariantMap> sortedIeds;for(const auto &ied:ieds)sortedIeds[ied.value("id").toInt()]=ied;
    for(const auto &ied:sortedIeds)iedRows.append(QJsonObject::fromVariantMap(ied));
    auto routes=out.routes;
    std::sort(routes.begin(),routes.end(),[](const auto &a,const auto &b){
        if(a.mapping.masterPointId!=b.mapping.masterPointId)return a.mapping.masterPointId<b.mapping.masterPointId;
        if(a.mapping.id!=b.mapping.id)return a.mapping.id<b.mapping.id;
        return a.childMemberId<b.childMemberId;
    });
    for(const auto &route:routes){const auto &m=route.mapping;
        routeRows.append(QJsonObject{{"masterId",m.masterPointId},{"mappingId",m.id},{"rcdId",m.rcdPointId},
            {"scdId",m.scdPointId},{"childId",route.childMemberId},{"reference",m.scdReference},
            {"ied",m.iedName},{"communicationControl",route.communicationControl}});
    }
    QJsonArray bindings;QMap<int,int> sortedBindings;for(auto it=out.childBindings.cbegin();it!=out.childBindings.cend();++it)sortedBindings[it.key()]=it.value();
    for(auto it=sortedBindings.cbegin();it!=sortedBindings.cend();++it)bindings.append(QJsonObject{{"masterId",it.key()},{"memberId",it.value()}});
    QJsonArray channelRows;for(const auto &channel:config104.channels)channelRows.append(QJsonObject{{"ip",channel.remoteIp},{"enabled",channel.enabled}});
    auto selected=config61850.selectedIeds;selected.sort();
    out.basis={{"schema",1},{"project",QJsonObject::fromVariantMap(metadata)},{"files",fileRows},{"master",masterRows},{"rcd",rcdRows},{"scd",scdRows},
        {"mappings",mappingRows},{"members",memberRows},{"childBindings",bindings},{"routes",routeRows},{"ieds",iedRows},
        {"104",QJsonObject{{"remoteIp",config104.remoteIp},{"port",config104.remotePort},{"asdu",config104.asdu},
            {"activeChannel",config104.activeChannel},{"channels",channelRows},{"interface",config104.netcard},
            {"localIp",config104.ip},{"mask",config104.mask},{"gateway",config104.gateway},{"timeout",config104.timeout},{"scoFormat",config104.scoFormat}}},
        {"61850",QJsonObject{{"selectedIeds",QJsonArray::fromStringList(selected)},{"version",config61850.version},{"port",config61850.mmsPort},
            {"dualNetwork",config61850.dualNetworkEnabled},{"netType",config61850.netType},{"interfaceA",config61850.netcard},
            {"ipA",config61850.localIp},{"maskA",config61850.localMask},{"gatewayA",config61850.localGateway},
            {"interfaceB",config61850.netcardB},{"ipB",config61850.localIpB},{"maskB",config61850.localMaskB},{"gatewayB",config61850.localGatewayB},
            {"remoteClient",config61850.remoteDeviceClientIp},{"backendClient",config61850.monitoringBackendClientIp},
            {"remoteInterface",config61850.remoteDeviceInterface},{"backendInterface",config61850.monitoringBackendInterface},
            {"receiverNetwork",config61850.receiverNetworkJson}}}};
    // Preserve the existing zero-offset basis for historical tasks.
    if (config104.receiveIoaOffset != 0) {
        auto channel = out.basis.value("104").toObject();
        channel.insert("receiveIoaOffset", config104.receiveIoaOffset);
        out.basis.insert("104", channel);
    }
    if (config104.commonAddressSize != 2) {
        auto channel = out.basis.value("104").toObject();
        channel.insert("commonAddressSize", config104.commonAddressSize);
        out.basis.insert("104", channel);
    }
}
}
MasterStationSnapshot MasterStationRepository::read(const QString& directory, int runId)
{
    MasterStationSnapshot out;
    ProjectDatabase connection(directory, true);
    out.error = connection.error();
    if (!out.error.isEmpty())
        return out;
    auto db = connection.database();
    if (!db.transaction())
    {
        out.error = db.lastError().text();
        return out;
    }
    ProjectStore project;
    project.setDatabase(db);
    const auto metadata = project.readProjectMetadata(&out.error);
    if (out.error.isEmpty()
        && metadata.value("mode").toString() != QLatin1String(ProjectMode::kMasterStationPointMatch))
        out.error = QStringLiteral("工程不是主厂站对点模式。");
    if (out.error.isEmpty())
        MasterStationPointMatchStore::validateSchema(db, &out.error);
    PointTableStore points;
    points.setDatabase(db);
    MappingStore mappings;
    mappings.setDatabase(db);
    IedStore ieds;
    ieds.setDatabase(db);
    MasterStationPointMatchStore results;
    results.setDatabase(db);
    if (out.error.isEmpty())
        out.master = points.loadAllMasterPoints(&out.error);
    if (out.error.isEmpty())
        out.rcd = points.loadAllRcdPoints(&out.error);
    if (out.error.isEmpty())
        out.members = points.loadRcdMergedMembers(1, &out.error);
    if (out.error.isEmpty())
        out.scd = ieds.loadAllScdPoints(&out.error);
    if (out.error.isEmpty())
        out.mappings = mappings.loadPointMappings(1, &out.error);
    // Shared mappings carry RCD descriptions; this mode reports the names shown in its point table.
    QHash<int, QString> pointNames;
    for (const auto& point : out.rcd)
        pointNames.insert(point.id, point.name);
    for (auto& mapping : out.mappings)
        if (pointNames.contains(mapping.rcdPointId))
            mapping.rcdPointName = pointNames.value(mapping.rcdPointId);
    if (out.error.isEmpty())
        out.childBindings = results.loadChildBindings(1, &out.error);
    QVector<QVariantMap> iedRecords;
    ChannelConfigStore channels;
    channels.setDatabase(db);
    Iec104Config config104;
    Protocol61850Config config61850;
    if (out.error.isEmpty()) iedRecords = ieds.loadIeds(&out.error);
    if (out.error.isEmpty()) config104 = channels.loadIec104Config(1, &out.error);
    if (out.error.isEmpty()) out.receiveIoaOffset = config104.receiveIoaOffset;
    if (out.error.isEmpty()) config61850 = channels.loadProtocol61850Config(1, &out.error);
    if (out.error.isEmpty()) {
        QHash<QString,int> iedNames;
        for (const auto &ied : iedRecords) ++iedNames[ied.value("name").toString()];
        const auto gateRoute = [&](const MasterPointRecord &master, const RcdPointRecord &rcd,
                                   PointMappingRecord mapping = {}) {
            MasterStationRoute route;
            const auto target = gatewayNetworkTarget(rcd.reference);
            if (master.pointType != PointType::YX || rcd.pointType != PointType::YX || rcd.negative != 0
                || !target.isValid() || iedNames.value(target.iedName) != 1
                || (!config61850.selectedIeds.isEmpty() && !config61850.selectedIeds.contains(target.iedName))) return route;
            route.communicationControl = true;
            route.mapping = mapping;
            auto &m = route.mapping;
            m.masterPointId=master.id; m.masterPointNo=master.masterPointNo; m.masterPointName=master.name;
            m.masterPointType=master.pointType; m.masterIoa=master.ioa; m.masterAsdu=master.asdu;
            m.rcdPointId=rcd.id; m.rcdPointNo=rcd.pointNo; m.rcdPointName=rcd.name;
            m.rcdPointType=rcd.pointType; m.rcdNegative=rcd.negative; m.rcdReference=rcd.reference;
            m.scdReference=rcd.reference; m.scdPointId=0; m.scdPointType=PointType::YX; m.iedName=target.iedName;
            // 网关点没有 SCD 叶子，导入形成的主站/RCD 关联因此标为 UNMAPPED；
            // 目标已单独校验时，仅在本模式快照中按通信路由处理。
            if (m.mappingStatus.isEmpty()
                || (m.mappingStatus == QLatin1String("UNMAPPED") && mapping.scdPointId == 0))
                m.mappingStatus="AUTO";
            return route;
        };
        QHash<int, QVector<PointMappingRecord>> byMaster;
        QHash<int, RcdPointRecord> rcdById;
        QHash<int, RcdMergedMemberRecord> membersById;
        QHash<int, QVector<RcdMergedMemberRecord>> membersByRcd;
        QHash<QString, QVector<ScdPointRecord>> scdByReference;
        QHash<quint64, QVector<RcdPointRecord>> compositeOutputs;
        for (const auto &mapping : out.mappings)
            if (mapping.masterPointId > 0)
                byMaster[mapping.masterPointId].append(mapping);
        for (const auto &point : out.rcd) {
            rcdById.insert(point.id, point);
            if (point.pointNo > 0
                && (!point.mergedReferences.isEmpty() || !point.mergedErrors.isEmpty())) {
                const auto source = (static_cast<quint64>(static_cast<quint32>(point.pointType)) << 32)
                    | static_cast<quint32>(normalize104Ioa(point.pointType, point.pointNo));
                compositeOutputs[source].append(point);
            }
        }
        for (const auto &member : out.members) {
            membersById.insert(member.id, member);
            membersByRcd[member.rcdPointId].append(member);
        }
        for (const auto &scd : out.scd)
            scdByReference[canonicalMemberReference(scd.reference)].append(scd);
        for (const auto &member : out.members) {
            auto matches = scdByReference.value(canonicalMemberReference(member.reference));
            if (matches.isEmpty()) {
                const auto alternative = RefMatcher::alternateStateLeafReference(
                    canonicalMemberReference(member.reference));
                if (!alternative.isEmpty())
                    matches = scdByReference.value(canonicalMemberReference(alternative));
            }
            if (matches.size() == 1)
                out.childTargets.insert(member.id, matches.first());
        }
        const auto selectedMember = [&](int masterId, int rcdPointId) {
            const int boundId = out.childBindings.value(masterId);
            if (boundId > 0) {
                const auto bound = membersById.value(boundId);
                return bound.rcdPointId == rcdPointId ? bound : RcdMergedMemberRecord{};
            }
            return membersByRcd.value(rcdPointId).value(0);
        };
        const auto childRoute = [&](const MasterPointRecord &master,
                                    const RcdPointRecord &parent,
                                    const RcdMergedMemberRecord &member,
                                    PointMappingRecord mapping = {}) {
            MasterStationRoute route;
            route.childMemberId = member.id;
            route.mapping = mapping;
            auto &target = route.mapping;
            target.masterPointId = master.id;
            target.masterPointNo = master.masterPointNo;
            target.masterPointName = master.name;
            target.masterPointType = master.pointType;
            target.masterIoa = master.ioa;
            target.masterAsdu = master.asdu;
            target.masterRatio = master.ratio;
            target.rcdPointId = parent.id;
            target.rcdPointNo = parent.pointNo;
            target.rcdPointName = parent.name;
            target.rcdPointType = parent.pointType;
            target.rcdReference = parent.reference;
            target.rcdComposite = true;
            const auto scd = out.childTargets.value(member.id);
            target.scdPointId = scd.id;
            target.scdPointType = scd.pointType;
            target.scdReference = scd.reference;
            target.iedName = scd.iedName;
            return route;
        };
        QHash<quint64, QVector<RcdPointRecord>> rcdByNumber;
        QHash<quint64, int> sourceCounts;
        const auto sourceKey = [](int type, int number) {
            return (quint64(quint32(type)) << 32) | quint32(number);
        };
        for (const auto &rcd : out.rcd)
            rcdByNumber[sourceKey(rcd.pointType, rcd.pointNo)].append(rcd);
        for (const auto &master : out.master)
            ++sourceCounts[sourceKey(master.pointType, normalize104Ioa(master.pointType, master.ioa))];
        for (const auto &master : out.master) {
            const auto ordinary = byMaster.value(master.id);
            if (!ordinary.isEmpty()) {
                if (ordinary.size() == 1) {
                    const auto gate = gateRoute(master, rcdById.value(ordinary.first().rcdPointId), ordinary.first());
                    if (gate.communicationControl) { out.routes.append(gate); continue; }
                }
                if (ordinary.size() == 1 && ordinary.first().rcdComposite) {
                    const auto parent = rcdById.value(ordinary.first().rcdPointId);
                    const auto member = selectedMember(master.id, parent.id);
                    if (parent.id && member.id) {
                        out.routes.append(childRoute(master, parent, member, ordinary.first()));
                        continue;
                    }
                }
                for (const auto &mapping : ordinary)
                    out.routes.append({mapping, 0});
                continue;
            }
            const auto gateCandidates = rcdByNumber.value(sourceKey(master.pointType, master.masterPointNo));
            const int matchingSources = sourceCounts.value(sourceKey(master.pointType,
                normalize104Ioa(master.pointType, master.ioa)));
            if (gateCandidates.size() == 1 && matchingSources == 1) {
                const auto gate = gateRoute(master, gateCandidates.first());
                if (gate.communicationControl) { out.routes.append(gate); continue; }
            }
            const auto source = (static_cast<quint64>(static_cast<quint32>(master.pointType)) << 32)
                | static_cast<quint32>(normalize104Ioa(master.pointType, master.ioa));
            const auto bound = membersById.value(out.childBindings.value(master.id));
            const auto outputParents = compositeOutputs.value(source);
            const auto parent = bound.id ? rcdById.value(bound.rcdPointId)
                : outputParents.size() == 1 ? outputParents.first() : RcdPointRecord{};
            const auto member = selectedMember(master.id, parent.id);
            if (parent.id && member.id) {
                out.routes.append(childRoute(master, parent, member));
                continue;
            }
            if (parent.id && outputParents.size() == 1) {
                MasterStationRoute output;
                output.mapping.masterPointId = master.id;
                output.mapping.masterPointName = master.name;
                output.mapping.masterPointType = master.pointType;
                output.mapping.masterIoa = master.ioa;
                output.mapping.rcdPointId = parent.id;
                output.mapping.rcdPointNo = parent.pointNo;
                output.mapping.rcdPointName = parent.name;
                output.mapping.rcdPointType = parent.pointType;
                output.mapping.rcdReference = parent.reference;
                output.mapping.rcdComposite = true;
                out.routes.append(output);
            }
        }
    }
    if (out.error.isEmpty()) {
        const auto files = project.getProjectFiles(0, &out.error);
        auto basisConfig = config61850;
        const auto receiverConfig = QJsonDocument::fromJson(config61850.receiverNetworkJson.toUtf8()).object();
        if (receiverConfig.value("mode").toString() == QLatin1String("direct")) {
            const auto carrier = receiverConfig.value("directCarrier").toObject();
            const auto leg = carrier.value("leg").toString();
            const auto card = carrier.value("interface").toString();
            const auto ip = carrier.value("ip").toString();
            const auto mask = carrier.value("mask").toString();
            if (config61850.dualNetworkEnabled || leg != config61850.netType
                || (leg != QLatin1String("A") && leg != QLatin1String("B"))
                || card.isEmpty() || ip.isEmpty() || mask.isEmpty()) {
                out.error = QStringLiteral("直连通道缺少有效的承载网卡依据，请重新建立通道。");
            } else if (leg == QLatin1String("B")) {
                basisConfig.netcardB = card; basisConfig.localIpB = ip;
                basisConfig.localMaskB = mask; basisConfig.localGatewayB.clear();
            } else {
                basisConfig.netcard = card; basisConfig.localIp = ip;
                basisConfig.localMask = mask; basisConfig.localGateway.clear();
            }
        }
        if (out.error.isEmpty()) buildTaskBasis(out, metadata, files, iedRecords, config104, basisConfig);
    }
    if (out.error.isEmpty()) out.runs = results.loadRunSummaries(1, &out.error);
    if (out.error.isEmpty()) out.latestRun = runId > 0 ? results.loadRun(runId, &out.error) : results.loadLatestRun(1, &out.error);
    if (out.error.isEmpty() && runId > 0 && !out.latestRun.isValid()) out.error=QStringLiteral("未找到指定主厂站任务。");
    if (out.error.isEmpty() && out.latestRun.isValid()) out.results=results.loadResults(out.latestRun.id,&out.error);
    if (out.error.isEmpty() && out.latestRun.isValid()) out.events=results.loadEvents(out.latestRun.id,&out.error);
    db.rollback();
    return out;
}

QString MasterStationRepository::selectChild(const QString& directory, int masterPointId, int memberId)
{
    ProjectDatabase connection(directory, false);
    if (!connection.error().isEmpty())
        return connection.error();
    auto db = connection.database();
    if (!db.transaction())
        return db.lastError().text();
    MasterStationPointMatchStore store;
    store.setDatabase(db);
    if (!store.selectChild(1, masterPointId, memberId) || !db.commit()) {
        db.rollback();
        return QStringLiteral("保存主站子信号绑定失败，请检查点表和工程数据库。");
    }
    return {};
}
MasterStationWriteResult MasterStationRepository::write(
    const QString& directory, const MasterStationWrite& request)
{
    MasterStationWriteResult out;
    out.runId = request.runId;
    if (request.begin && request.resume) {
        out.error=QStringLiteral("不能同时新建和继验任务。"); out.rejected=true; return out;
    }
    if (request.begin || request.resume) {
        const auto current=read(directory,request.resume?request.runId:0);
        if (!current.error.isEmpty()) {out.error=current.error;out.rejected=out.error==QStringLiteral("未找到指定主厂站任务。");return out;}
        for (const auto &value : current.basis.value("files").toArray()) {
            const auto file=value.toObject();
            if (!file.value("readable").toBool() || file.value("sha256").toString().isEmpty()) {
                out.error=QStringLiteral("任务依据文件无法读取或计算摘要：%1。请恢复文件或重新导入后再开始、继验。").arg(file.value("name").toString());
                out.rejected=true;return out;
            }
            if (!file.value("md5Matches").toBool()) {
                out.error=QStringLiteral("任务依据文件与登记摘要不一致：%1。请重新导入后再开始、继验，不能沿用旧点表数据。").arg(file.value("name").toString());
                out.rejected=true;return out;
            }
        }
        if (request.basis.isEmpty() || request.basis!=current.basis) {
            out.error=QStringLiteral("工程文件、映射、子信号、IED 或通道依据已变化，请刷新后重试。");out.rejected=true;return out;
        }
        if (request.resume && (current.latestRun.basis!=current.basis || current.latestRun.points.isEmpty()
            || !QStringList{"RUNNING","INTERRUPTED","STOPPED","INCOMPLETE","PERSISTENCE_FAILED"}.contains(current.latestRun.state))) {
            out.error=QStringLiteral("任务已完成、缺少冻结点集或工程验收依据已变化，不能继验；请新建任务。");
            out.rejected=true;return out;
        }
        if (request.begin) {
            if(request.taskPoints.isEmpty()){out.error=QStringLiteral("请选择任务点集。");out.rejected=true;return out;}
            QHash<int,MasterStationTaskPoint> available;
            for(const auto &p:current.taskPoints)available[p.masterPointId]=p;
            QSet<int> selected;
            for(const auto &p:request.taskPoints) {
                if(selected.contains(p.masterPointId) || !available.contains(p.masterPointId)
                    || taskPointJson(p)!=taskPointJson(available.value(p.masterPointId))) {
                    out.error=QStringLiteral("任务点集与当前点表或路由不一致，请刷新后重试。");out.rejected=true;return out;
                }
                selected.insert(p.masterPointId);
            }
        }
    }
    ProjectDatabase connection(directory, false);
    out.error = connection.error();
    if (!out.error.isEmpty()) return out;
    auto db = connection.database();
    if (!MasterStationPointMatchStore::validateSchema(db,&out.error)) return out;
    if (!db.transaction()) {out.error=db.lastError().text();return out;}
    MasterStationPointMatchStore store;
    store.setDatabase(db);
    bool ok = true;
    if (request.begin) {
        ok=store.recoverInterruptedRuns(1,request.operatorName);
        if(ok)out.runId=store.beginRun(1,request.basis,request.taskPoints,request.operatorName);
        ok=ok && out.runId>0;
    } else if (request.resume) {
        // Recovery is an explicit write action, never a side effect of reading a task list.
        ok=store.recoverInterruptedRuns(1,request.operatorName);
        if(ok)ok=store.resumeRun(out.runId,request.basis,request.operatorName,&out.error);
    }
    for(const auto &result:request.results)if(ok)ok=store.saveResult(out.runId,1,result);
    for(auto event:request.events)if(ok) {
        if(event.operatorName.isEmpty())event.operatorName=request.operatorName.isEmpty()?QStringLiteral("本地操作员"):request.operatorName;
        if(!event.timestamp.isValid())event.timestamp=QDateTime::currentDateTimeUtc();
        if(!event.sequence)event.sequence=store.loadRunStatus(out.runId).lastSequence;
        ok=store.appendEvent(out.runId,event);
    }
    if(ok && !request.finishState.isEmpty())ok=store.finishRun(out.runId,request.finishState,request.operatorName);
    if(ok)out.status=store.loadRunStatus(out.runId,&out.error);
    if(ok && out.error.isEmpty() && (request.begin || request.resume))out.run=store.loadRun(out.runId,&out.error);
    if(ok && out.error.isEmpty() && (request.begin || request.resume))out.events=store.loadEvents(out.runId,&out.error);
    if(!ok || !out.error.isEmpty() || !db.commit()) {
        db.rollback();
        if(out.error.isEmpty())out.error=QStringLiteral("主厂站任务记录保存失败，请检查工程数据库。");
        out.run={}; out.status={}; out.events.clear();
    }
    return out;
}
