#pragma once
#include <QString>
#include <QRegularExpression>
#include <QStringList>
#include <QMap>


class PointNameMatcher
{
public:

    struct PointFeature
    {
        QString station;      // 站名
        QString voltage;      // 电压等级
        QString lineNo;       // 线路号
        QString deviceNo;     // 设备编号（最重要）
        QString deviceType;   // 开关/刀闸/地刀
        QString attr;         // 合位/分位/电流等
    };

    static int matchScore(const QString &a, const QString &b)
    {
        PointFeature p1 = parseFeature(a);
        PointFeature p2 = parseFeature(b);

        int score = 0;

        // ===== 1. 设备编号（核心权重 35%）=====
        if (!p1.deviceNo.isEmpty() &&
            p1.deviceNo == p2.deviceNo)
            score += 35;
        else
            score -= 10;  // 编号不同强降级

        // ===== 2. 设备类型（20%）=====
        if (!p1.deviceType.isEmpty() &&
            p1.deviceType == p2.deviceType)
            score += 20;

        // ===== 3. 属性（20%）=====
        if (!p1.attr.isEmpty() &&
            p1.attr == p2.attr)
            score += 20;

        // ===== 4. 电压等级（10%）=====
        if (!p1.voltage.isEmpty() &&
            p1.voltage == p2.voltage)
            score += 10;

        // ===== 5. 间隔/线路号（10%）=====
        if (!p1.lineNo.isEmpty() &&
            p1.lineNo == p2.lineNo)
            score += 10;

        // ===== 6. 站名（5%）=====
        if (!p1.station.isEmpty() &&
            !p2.station.isEmpty() &&
            p1.station == p2.station)
            score += 5;

        if (score < 0) score = 0;
        if (score > 100) score = 100;

        return score;
    }

    static bool isSamePoint(const QString &a, const QString &b)
    {
        return matchScore(a, b) >= 80;
    }

private:

    static QMap<QString, QString> buildTypeMap()
    {
        QMap<QString, QString> map;

        map["断路器"] = "开关";
        map["开关"] = "开关";

        map["刀闸"] = "刀闸";
        map["隔离开关"] = "刀闸";

        map["地刀"] = "地刀";
        map["接地刀闸"] = "地刀";

        return map;
    }

    static QString normalize(QString s)
    {
        s = s.toLower();
        s.replace("kv", "kV");
        s.replace("#", "");
        s.replace("号", "");
        s.remove(QRegularExpression("[\\s\\-_/]"));
        return s;
    }

    static PointFeature parseFeature(QString name)
    {
        static QMap<QString, QString> typeMap = buildTypeMap();

        PointFeature f;
        name = normalize(name);

        // ===== 电压等级 =====
        QRegularExpression reVoltage("(\\d+kv)");
        auto mv = reVoltage.match(name);
        if (mv.hasMatch())
            f.voltage = mv.captured(1);

        // ===== 提取数字 =====
        QRegularExpression reNum("(\\d+)");
        auto it = reNum.globalMatch(name);
        QStringList nums;
        while (it.hasNext())
            nums << it.next().captured(1);

        if (nums.size() >= 1)
            f.lineNo = nums.first();

        if (nums.size() >= 2)
            f.deviceNo = nums.last();

        // ===== 设备类型 =====
        for (auto iter = typeMap.begin(); iter != typeMap.end(); ++iter)
        {
            if (name.contains(iter.key()))
            {
                f.deviceType = iter.value();
                break;
            }
        }

        // ===== 属性识别 =====
        QStringList attrs = {
            "合位","分位","位置","状态",
            "电流","电压","功率","有功","无功"
        };

        for (auto &a : attrs)
        {
            if (name.contains(a))
            {
                f.attr = a;
                break;
            }
        }

        // ===== 粗略站名提取 =====
        QString tmp = name;
        tmp.remove(QRegularExpression("\\d+"));
        tmp.remove("kv");
        tmp.remove(f.deviceType);
        tmp.remove(f.attr);
        tmp.remove("线");
        tmp.remove("开关");
        tmp.remove("刀闸");
        tmp.remove("地刀");

        f.station = tmp.trimmed();

        return f;
    }
};