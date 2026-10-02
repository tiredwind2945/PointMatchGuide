#include "filedifference.h"
#include "integration/powercomm/dataparsers.h"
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
            { { "点号", QString::number(yx.yxNo) }, { "描述", yx.des }, { "别名", yx.alias },
                { "Reference", yx.reference }, { "负序", yx.negative },
                { "带时标", yx.timeTag ? "是" : "否" } });
    }
    for (const auto& yc : parser.ycList())
    {
        addRec(QString("YC#%1").arg(yc.ycNo), "遥测",
            { { "点号", QString::number(yc.ycNo) }, { "描述", yc.des }, { "别名", yc.alias },
                { "Reference", yc.reference }, { "系数", QString::number(yc.factor) },
                { "基准值", QString::number(yc.offset) }, { "带时标", yc.timeTag ? "是" : "否" } });
    }
    return true;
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
        const QStringList keys = oldRec.keys();
        for (const QString& field : keys)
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
