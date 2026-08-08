#include "parser/coherencecheckworker.h"

#include <QColor>

#include "powerpointenginepro.h"
#include "powerdictmanager.h"
#include "refmatcher.h"

CoherenceCheckWorker::CoherenceCheckWorker(const QVector<CoherenceRow> &rows)
    : m_rows(rows)
{
}

void CoherenceCheckWorker::process()
{
    // 电力词典与匹配引擎初始化（QtCore 静态资源，工作线程首次调用即可）
    PowerDictManager::instance().loadFromResources();
    PowerPointEnginePro::init();

    const auto typeName = [](int t) -> QString {
        switch (t) {
        case 1: return "遥信";
        case 2: return "遥测";
        case 3: return "遥控";
        case 4: return "遥调";
        default: return QString("未知(%1)").arg(t);
        }
    };

    QVector<CoherenceRowResult> results;
    results.reserve(m_rows.size());

    const int total = m_rows.size();
    for (int i = 0; i < total; ++i) {
        // 每 50 行回报一次进度
        if (i % 50 == 0)
            emit progress(i, total);

        const CoherenceRow &row = m_rows.at(i);
        CoherenceRowResult res;
        res.rowIndex = row.rowIndex;

        // 人工确认过的映射直接判定，跳过自动规则（与映射管理 MANUAL 解耦）
        if (row.manualConfirmed) {
            res.statusText = "✓ 人工确认";
            res.role = "manual";
            res.reason = "人工确认";
            results.append(res);
            continue;
        }

        const QString masterName = row.masterName;
        const QString type = row.type;
        const QString rcdName = row.rcdName;
        const QString rcdRef = row.rcdRef;
        const QString scdRef = row.scdRef;

        // 合成点判定：RCD 中的合并计算/虚装置点没有真实 SCD 实体
        const bool synthetic = (type == "遥信" || type == "遥测")
            && (rcdRef.isEmpty() || rcdRef == "NULL" || rcdRef.startsWith("DST")
                || rcdName.contains("复合信号虚装置") || rcdName.contains("合成"));

        QStringList errors;
        QStringList notes;   // 通过但附加说明（如引用归一化匹配）

        // 1. 主站关联
        if (masterName.isEmpty())
            errors << "无主站关联";
        // 2. SCD 关联
        if (scdRef.isEmpty())
            errors << "无SCD对应点";
        // 3. 遥信/遥测要求 RCD 关联（遥控/遥调为直连映射，不要求 RCD）
        if (type != "遥控" && type != "遥调" && rcdName.isEmpty())
            errors << "无RCD对应点";
        // 4. IOA
        if (row.ioa.isEmpty())
            errors << "无对应IOA";

        // 5. 类型一致性：主站定义类型 vs SCD 关联点类型
        if (row.masterType > 0 && row.scdType > 0 && row.masterType != row.scdType) {
            errors << QString("类型不一致(主站=%1,SCD=%2)")
                          .arg(typeName(row.masterType), typeName(row.scdType));
        }

        // 6. 引用关联强度：精确 / 归一化 / 前缀三种都算合法关联
        if (!rcdRef.isEmpty() && !scdRef.isEmpty()) {
            if (rcdRef == scdRef) {
                // 精确匹配
            } else if (RefMatcher::normalizeRcdRef(rcdRef) == scdRef) {
                notes << "引用归一化匹配";
            } else {
                const QString prefix = RefMatcher::extractLikePrefix(rcdRef);
                if (!prefix.isEmpty() && scdRef.startsWith(prefix))
                    notes << "引用近似匹配";
                else
                    errors << "引用不匹配";
            }
        }

        // 7. 主站名称与 RCD 名称相似度（剥离 "装置名_NULL_" 前缀噪音）
        QString rcdNameForMatch = rcdName;
        const int nullPos = rcdNameForMatch.indexOf("_NULL_");
        if (nullPos >= 0)
            rcdNameForMatch = rcdNameForMatch.mid(nullPos + 6);
        if (!masterName.isEmpty() && !rcdName.isEmpty()) {
            double score = PowerPointEnginePro::match(masterName, rcdNameForMatch);
            if (score < 0.2)
                errors << QString("名称不匹配(%1%)").arg(score * 100, 0, 'f', 0);
        }

        if (synthetic) {
            res.statusText = "◌ 合成点（无SCD实体）";
            res.role = "synthetic";
            res.reason = "合成点";
        } else if (errors.isEmpty()) {
            res.statusText = notes.isEmpty()
                ? "√ 匹配"
                : "√ 匹配（" + notes.join("；") + "）";
            res.role = "pass";
            res.reason = QString();
        } else {
            res.statusText = "× " + errors.join("; ");
            res.role = errors.contains("名称不匹配") ? "diff" : "suspect";
            res.reason = errors.join("|");
            res.failBackground = true;
        }
        results.append(res);
    }

    emit progress(total, total);
    emit finished(results);
}
