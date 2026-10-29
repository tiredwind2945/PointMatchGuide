#include "projectdata/validate/coherencecheckworker.h"

#include "projectdata/pointtypes.h"
#include "projectdata/matching/powerpointenginepro.h"
#include "projectdata/matching/powerdictmanager.h"
#include "projectdata/matching/refmatcher.h"
#include "signalreferencecheck.h"
#include <QRegularExpression>
#include <QThread>

namespace {
bool isGatewayDeviceIdentifier(const QString &reference, const QString &name)
{
    const QString ied = RefMatcher::gatewayIed(reference);
    if (ied.isEmpty()) return false;
    const QRegularExpression pattern(QStringLiteral("^%1-[0-9]+$")
                                         .arg(QRegularExpression::escape(ied)));
    return pattern.match(name.trimmed()).hasMatch();
}
}

CoherenceCheckWorker::CoherenceCheckWorker(const CoherenceSnapshot &snapshot)
    : m_rows(snapshot.coherenceRows)
    , m_scope(snapshot.coherenceScope)
    , m_scdPoints(snapshot.scdEntries)
    , m_iedNames(snapshot.iedNames)
{
}

CoherenceCheckWorker::CoherenceCheckWorker(const QVector<CoherenceRow> &rows,
                                           CoherenceCheckScope scope,
                                           const QVector<RefMatcher::Entry> &scdPoints,
                                           const QSet<QString> &iedNames)
    : m_rows(rows), m_scope(scope), m_scdPoints(scdPoints), m_iedNames(iedNames)
{
}

void CoherenceCheckWorker::process()
{
    if (QThread::currentThread()->isInterruptionRequested()) {
        emit finished({});
        return;
    }
    // 电力词典初始化（QtCore 静态资源，工作线程首次调用即可）
    PowerDictManager::instance().loadFromResources();

    if(m_scope==CoherenceCheckScope::MasterToRcd){
        QVector<CoherenceRowResult> results;
        for(const auto &row:m_rows){
            if(QThread::currentThread()->isInterruptionRequested()){emit finished({});return;}
            CoherenceRowResult r;r.rowIndex=row.rowIndex;r.mappingId=row.mappingId;QStringList errors=row.mergedErrors;
            if(row.masterName.trimmed().isEmpty())errors<<"主站点名为空";
            if(!row.rcdPointNo.isEmpty() && row.rcdName.trimmed().isEmpty())errors<<"RCD 点名为空";
            if(row.rcdPointNo.isEmpty())errors<<"RCD 缺失";
            else{if(row.rcdType!=row.masterType)errors<<"类型不一致";if(row.ioa!=row.rcdIoa&&!row.manualConfirmed)errors<<"IOA 不一致";}
            if(!errors.isEmpty()){r.role=CoherenceRowResult::Status::Different;r.statusText="不一致";r.reason=errors.join('|');r.failBackground=true;}
            else if(row.manualConfirmed){r.role=CoherenceRowResult::Status::Manual;r.statusText="人工确认";r.reason="人工确认的主站与 RCD 关联";}
            else if(row.rcdName.trimmed()==row.masterName.trimmed()){r.role=CoherenceRowResult::Status::Pass;r.statusText="一致";}
            else{const double score=PowerPointEnginePro::match(row.masterName,row.rcdName);r.role=score<0.2?CoherenceRowResult::Status::Different:CoherenceRowResult::Status::Suspect;r.statusText=score<0.2?"名称不一致":"名称相似待确认";r.reason=QString("名称相似度 %1%").arg(score*100,0,'f',0);r.failBackground=score<0.2;}
            results.append(r);
        }emit finished(results);return;
    }
    emit progressText("正在执行一致性校验...");
    // 构造器在主线程运行；大点集索引放到 process 中建立，避免阻塞界面。
    const RefMatcher::Index index(m_scdPoints, m_iedNames);

    QVector<CoherenceRowResult> results;
    results.reserve(m_rows.size());

    const int total = m_rows.size();
    for (int i = 0; i < total; ++i) {
        if (QThread::currentThread()->isInterruptionRequested()) break;
        // 每 50 行回报一次进度
        if (i % 50 == 0)
            emit progress(i, total);

        const CoherenceRow &row = m_rows.at(i);
        CoherenceRowResult res;
        res.rowIndex = row.rowIndex;
        res.mappingId = row.mappingId;

        // 人工确认过的映射直接判定，跳过自动规则（与映射管理 MANUAL 解耦）
        if (row.manualConfirmed) {
            res.statusText = "✓ 人工确认";
            res.role = CoherenceRowResult::Status::Manual;
            res.reason = "人工确认";
            results.append(res);
            continue;
        }

        const QString masterName = row.masterName;
        const QString rcdName = row.rcdName;
        const QString rcdRef = row.rcdRef;
        const QString scdRef = row.scdRef;

        const auto referenceCheck = checkSignalReference(
            index, rcdRef, row.rcdType, row.mergedReferences, row.mergedErrors);
        const bool synthetic = referenceCheck.kind == RefMatcher::SignalKind::Synthetic;
        const bool gateway = referenceCheck.kind == RefMatcher::SignalKind::Gateway;
        const bool gatewayIdentifier = gateway && isGatewayDeviceIdentifier(rcdRef, rcdName);

        QStringList errors;
        QStringList notes;   // 通过但附加说明（如引用归一化匹配）
        for (const auto &item : referenceCheck.issues)
            errors << item.description;

        // 1. RCD 核心点自身完整性
        if (row.rcdPointNo.isEmpty())
            errors << "RCD点号为空";
        if (rcdName.isEmpty())
            errors << "RCD点名为空";
        if (row.rcdType <= 0)
            errors << "RCD类型无效";

        // 2. 普通点还需检查数据库选中的关联；特殊点验证子信号/IED，不要求父点实体。
        if (!synthetic && !gateway && scdRef.isEmpty())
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
        if (!synthetic && !gateway && row.rcdType > 0
            && row.scdType > 0 && row.rcdType != row.scdType) {
            errors << QString("类型不一致(RCD=%1,SCD=%2)")
                          .arg(pointTypeName(row.rcdType), pointTypeName(row.scdType));
        }
        if (checkMaster && row.rcdType > 0 && row.masterType > 0
            && row.rcdType != row.masterType) {
            errors << QString("类型不一致(RCD=%1,主站=%2)")
                          .arg(pointTypeName(row.rcdType), pointTypeName(row.masterType));
        }

        // 唯一候选不等于已建立关联；旧映射或人工选择的不同叶子不能被自动放行。
        if (!synthetic && !gateway && !scdRef.isEmpty()
            && !referenceCheck.matchedReference.isEmpty()) {
            if (RefMatcher::canonicalReference(scdRef)
                != RefMatcher::canonicalReference(referenceCheck.matchedReference))
                errors << "引用不匹配";
            else if (RefMatcher::canonicalReference(rcdRef) != RefMatcher::canonicalReference(scdRef))
                notes << "对象引用匹配唯一状态值";
            else if (rcdRef != scdRef)
                notes << "引用归一化匹配";
        }

        // 6. 最后校验主站名称与 RCD 名称相似度（剥离 "装置名_NULL_" 前缀噪音）
        QString rcdNameForMatch = rcdName;
        const int nullPos = rcdNameForMatch.indexOf("_NULL_");
        if (nullPos >= 0)
            rcdNameForMatch = rcdNameForMatch.mid(nullPos + 6);
        if (checkMaster && !gatewayIdentifier && !masterName.isEmpty() && !rcdName.isEmpty()) {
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
            res.statusText = "◌ 合成点（子信号引用已验证）";
            res.role = CoherenceRowResult::Status::Synthetic;
            res.reason = "合成点子信号引用已验证；未计算合成公式";
        } else if (gateway && errors.isEmpty()) {
            res.statusText = "◌ 网关监视（目标IED已验证）";
            res.role = CoherenceRowResult::Status::Gateway;
            res.reason = gatewayIdentifier && checkMaster
                ? "网关内部告警；目标IED已验证，RCD为设备标识，未校验主站名称及实时状态"
                : "网关内部告警；目标IED已验证，未验证实时状态";
        } else if (errors.isEmpty()) {
            if (!checkMaster)
                notes.prepend("仅RCD→SCD");
            res.statusText = notes.isEmpty()
                ? "√ 匹配"
                : "√ 匹配（" + notes.join("；") + "）";
            res.role = CoherenceRowResult::Status::Pass;
            res.reason = QString();
        } else {
            res.statusText = "× " + errors.join("; ");
            res.role = nameDifferent ? CoherenceRowResult::Status::Different
                                     : CoherenceRowResult::Status::Suspect;
            res.reason = errors.join("|");
            res.failBackground = true;
        }
        results.append(res);
    }

    emit progress(total, total);
    emit finished(results);
}
