#include "filedifference.h"
#include "integration/powercomm/dataparsers.h"
#include "projectdata/import/masterpointtablepreview.h"
#include <QSet>
#include <algorithm>
bool FileDifference::collectScd(const QString& path, RecordMap* map, QString* err)
{
    ScdParser parser;
    if (!parser.parse(path))
    {
        if (err)
            *err = "SCD解析失败：" + path;
        return false;
    }
    const auto ieds = parser.getIED();
    for (const auto& ied : ieds)
    {
        // IED 级记录（对象=IED名，字段=点数量）
        {
            QMap<QString, QString> rec;
            rec["类型"] = "IED";
            rec["IED"] = ied.name;
            rec["厂商"] = ied.manufacturer;
            rec["描述"] = ied.desc;
            for(const auto& ap:ied.accessPoints){const auto prefix="接入点 "+ap.name+" ";rec[prefix+"A网IP"]=ap.ip;rec[prefix+"A网掩码"]=ap.subnet;rec[prefix+"A网网关"]=ap.gateway;rec[prefix+"B网IP"]=ap.ipB;rec[prefix+"B网掩码"]=ap.subnetB;rec[prefix+"B网网关"]=ap.gatewayB;}
            rec["点数量"] = QString::number(ied.points.size());
            map->insert(ied.name, rec);
        }
        for (const auto& p : ied.points)
        {
            QMap<QString, QString> rec;
            rec["类型"] = "点";
            rec["IED"] = p.iedName;
            rec["FC"] = p.fc;
            rec["LD"] = p.ldInst;
            rec["LN"] = p.lnClass + p.lnInst;
            rec["DO"] = p.doName;
            rec["DA"] = p.daName;
            rec["描述"] = p.desc;
            rec["CDC"] = p.cdc;
            map->insert(p.reference, rec);
        }
    }
    return true;
}

bool FileDifference::collectRcd(const QString& path, RecordMap* map, QString* err)
{
    RcdParser parser;
    if (!parser.parse(path))
    {
        if (err)
            *err = "RCD解析失败：" + path;
        return false;
    }
    const auto addRec = [map](const QString& key, const QString& kind, const QMap<QString, QString>& fields)
    {
        QMap<QString, QString> rec = fields;
        rec["类型"] = kind;
        map->insert(key, rec);
    };
    for (const auto& yx : parser.yxList())
    {
        addRec(QString("YX#%1").arg(yx.yxNo), "遥信",
            { { "顺序", QString::number(yx.sn) }, { "数据类型", yx.type }, { "私有信息", yx.priv }, { "点号", QString::number(yx.yxNo) }, { "描述", yx.des }, { "别名", yx.alias },
                { "Reference", yx.reference }, { "负序", yx.negative },
                { "带时标", yx.timeTag ? "是" : "否" } });
    }
    for (const auto& yc : parser.ycList())
    {
        addRec(QString("YC#%1").arg(yc.ycNo), "遥测",
            { { "顺序", QString::number(yc.sn) }, { "数据类型", yc.type }, { "死区", QString::number(yc.threshold,'g',17) }, { "私有信息", yc.priv }, { "点号", QString::number(yc.ycNo) }, { "描述", yc.des }, { "别名", yc.alias },
                { "Reference", yc.reference }, { "系数", QString::number(yc.factor, 'g', 17) },
                { "基准值", QString::number(yc.offset, 'g', 17) }, { "带时标", yc.timeTag ? "是" : "否" } });
    }
    for(const auto& p:parser.ykList())addRec(QString("YK#%1").arg(p.ykNo),"遥控",
        {{"点号",QString::number(p.ykNo)},{"顺序",QString::number(p.sn)},{"Reference",p.reference},{"描述",p.des},{"数据类型",p.type},{"超时",QString::number(p.overtime)},{"控制模式",p.controlMode},{"闭锁点",p.associatedLockPoint},{"闭锁状态",p.associatedLockState},{"私有信息",p.priv}});
    for(const auto& p:parser.ytList())addRec(QString("YT#%1").arg(p.ytNo),"遥调",
        {{"点号",QString::number(p.ytNo)},{"顺序",QString::number(p.sn)},{"Reference",p.reference},{"描述",p.des},{"数据类型",p.type},{"超时",QString::number(p.overtime)},{"控制模式",p.controlMode},{"关联点",p.associatedPoint},{"系数",QString::number(p.factor,'g',17)},{"基准值",QString::number(p.offset,'g',17)},{"私有信息",p.priv}});
    const auto formulas=parser.mergedExpressions();
    for(auto it=formulas.cbegin();it!=formulas.cend();++it)addRec("公式#"+it.key(),"合成公式",{{"公式",it.value()}});
    return true;
}

bool FileDifference::collectMaster(const QString& path,RecordMap* map,QString* error)
{
    const auto preview=loadMasterPointTablePreview(path);
    if(!preview.isValid()){if(error)*error=preview.error;return false;}
    const auto& t=*preview.pointTable;
    for(const auto& info:{t.yxInfo,t.ycInfo,t.ykInfo,t.ytInfo})if(info.skippedRowCount() || info.duplicatePointNoRowCount){if(error)*error=QStringLiteral("点表包含无效、空描述或重复点号，拒绝不完整版本比较。");return false;}
    const auto add=[map](const QList<XlsxPoint>& points,const QString& prefix,const QString& kind){
        for(const auto& p:points)(*map)[prefix+"#"+QString::number(p.id)]={{"类型",kind},{"点号",QString::number(p.id)},{"起始地址",QString::number(p.startIoa)},{"描述",p.signalName},{"间隔",p.bayName},{"设备",p.device},{"分类",p.category},{"变比",QString::number(p.ratio,'g',17)},{"单位",p.unit}};
    };
    add(t.yxPoints,"YX","遥信");add(t.ycPoints,"YC","遥测");add(t.ykPoints,"YK","遥控");add(t.ytPoints,"YT","遥调");return true;
}

QString FileDifference::recordSummary(const QMap<QString, QString>& fields)
{
    QStringList parts;
    for (auto it = fields.constBegin(); it != fields.constEnd(); ++it)
        if (it.key() != "类型" && !it.value().isEmpty())
            parts << it.key() + "=" + it.value();
    return parts.join(" ");
}

void FileDifference::computeDiff(const RecordMap& oldMap, const RecordMap& newMap, QVector<DiffRow>* rows)
{
    // 新增 / 删除
    for (auto it = newMap.constBegin(); it != newMap.constEnd(); ++it)
        if (!oldMap.contains(it.key()))
            rows->append({ "新增", it.key(), it.value().value("类型"), QString(), QString(),
                recordSummary(it.value()) });
    for (auto it = oldMap.constBegin(); it != oldMap.constEnd(); ++it)
        if (!newMap.contains(it.key()))
            rows->append({ "删除", it.key(), it.value().value("类型"), QString(), recordSummary(it.value()),
                QString() });
    // 修改：逐字段差异
    for (auto it = oldMap.constBegin(); it != oldMap.constEnd(); ++it)
    {
        const auto newIt = newMap.constFind(it.key());
        if (newIt == newMap.constEnd())
            continue;
        const auto& oldRec = it.value();
        const auto& newRec = newIt.value();
        QSet<QString> keys;for(const auto& k:oldRec.keys())keys.insert(k);for(const auto& k:newRec.keys())keys.insert(k);
        auto sortedKeys=keys.values();std::sort(sortedKeys.begin(),sortedKeys.end());
        for (const QString& field : sortedKeys)
        {
            // IED 级记录的 "IED" 字段本身是键的一部分，跳过；点记录保留（可发现跨 IED 移动）
            if (field == "类型" || (field == "IED" && oldRec.value("类型") == "IED"))
                continue;
            if (oldRec.value(field) != newRec.value(field))
                rows->append({ "修改", it.key(), oldRec.value("类型"), field, oldRec.value(field),
                    newRec.value(field) });
        }
    }
}
