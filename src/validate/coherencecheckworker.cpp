#include "validate/coherencecheckworker.h"

#include "dbtypes.h"
#include "powerpointenginepro.h"
#include "powerdictmanager.h"
#include "refmatcher.h"

CoherenceCheckWorker::CoherenceCheckWorker(const QVector<CoherenceRow> &rows,
                                           CoherenceCheckScope scope)
    : m_rows(rows)
    , m_scope(scope)
{
}

void CoherenceCheckWorker::process()
{
    // 电力词典与匹配引擎初始化（QtCore 静态资源，工作线程首次调用即可）
    PowerDictManager::instance().loadFromResources();
    PowerPointEnginePro::init();

    emit progressText("正在执行一致性校验...");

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
        const QString rcdName = row.rcdName;
        const QString rcdRef = row.rcdRef;
        const QString scdRef = row.scdRef;

        // 合成点判定：RCD 中的合并计算/虚装置点允许没有真实 SCD 实体，
        // 但仍须继续校验其主站关联。
        const bool synthetic = rcdRef == "NULL" || rcdRef.startsWith("DST")
            || rcdName.contains("复合信号虚装置") || rcdName.contains("合成");

        QStringList errors;
        QStringList notes;   // 通过但附加说明（如引用归一化匹配）

        // 1. RCD 核心点自身完整性
        if (row.rcdPointNo.isEmpty())
            errors << "RCD点号为空";
        if (rcdName.isEmpty())
            errors << "RCD点名为空";
        if (row.rcdType <= 0)
            errors << "RCD类型无效";

        // 2. RCD → SCD 关联；合成点允许没有 SCD 实体。
        if (!synthetic && scdRef.isEmpty())
            errors << "无SCD对应点";

        // 3. 仅在工程已导入主站点表时校验 RCD → 主站关联。
        const bool checkMaster = m_scope == CoherenceCheckScope::RcdToScdToMaster;
        if (checkMaster) {
            if (row.masterPointNo.isEmpty() || masterName.isEmpty())
                errors << "无主站关联";
            if (row.ioa.isEmpty())
                errors << "无对应IOA";
        }

        // 4. 类型一致性严格按 RCD → SCD → 主站顺序检查。
        if (row.rcdType > 0 && row.scdType > 0 && row.rcdType != row.scdType) {
            errors << QString("类型不一致(RCD=%1,SCD=%2)")
                          .arg(pointTypeName(row.rcdType), pointTypeName(row.scdType));
        }
        if (checkMaster && row.rcdType > 0 && row.masterType > 0
            && row.rcdType != row.masterType) {
            errors << QString("类型不一致(RCD=%1,主站=%2)")
                          .arg(pointTypeName(row.rcdType), pointTypeName(row.masterType));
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

        // 6. 最后校验主站名称与 RCD 名称相似度（剥离 "装置名_NULL_" 前缀噪音）
        QString rcdNameForMatch = rcdName;
        const int nullPos = rcdNameForMatch.indexOf("_NULL_");
        if (nullPos >= 0)
            rcdNameForMatch = rcdNameForMatch.mid(nullPos + 6);
        if (checkMaster && !masterName.isEmpty() && !rcdName.isEmpty()) {
            double score = PowerPointEnginePro::match(masterName, rcdNameForMatch);
            if (score < 0.2)
                errors << QString("名称不匹配(%1%)").arg(score * 100, 0, 'f', 0);
        }

        bool nameDifferent = false;
        for (const QString &error : errors) {
            if (error.startsWith(QStringLiteral("名称不匹配"))) {
                nameDifferent = true;
                break;
            }
        }

        if (synthetic && errors.isEmpty()) {
            res.statusText = "◌ 合成点（无SCD实体）";
            res.role = "synthetic";
            res.reason = "合成点";
        } else if (errors.isEmpty()) {
            if (!checkMaster)
                notes.prepend("仅RCD→SCD");
            res.statusText = notes.isEmpty()
                ? "√ 匹配"
                : "√ 匹配（" + notes.join("；") + "）";
            res.role = "pass";
            res.reason = QString();
        } else {
            res.statusText = "× " + errors.join("; ");
            res.role = nameDifferent ? "diff" : "suspect";
            res.reason = errors.join("|");
            res.failBackground = true;
        }
        results.append(res);
    }

    emit progress(total, total);
    emit finished(results);
}
