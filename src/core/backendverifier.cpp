#include "backendverifier.h"

#include "powerpointenginepro.h"
#include "powerdictmanager.h"
#include "stationremotecheckpolicy.h"

QVector<BackendVerifyResult> BackendVerifier::verify(
    const QVector<HistoryEvent> &events,
    const QVector<PointMappingRecord> &mappings,
    double nameThreshold, int timeWindowSec)
{
    // 名称匹配依赖电力词典（幂等）
    PowerDictManager::instance().loadFromResources();
    PowerPointEnginePro::init();

    QVector<BackendVerifyResult> results;
    for (const auto &m : mappings) {
        // 只比对已测过的映射（有测试时间和发送值）
        if (m.checkStatus == "UNTESTED" || m.lastTestTime.isEmpty())
            continue;

        BackendVerifyResult r;
        r.mappingId = m.id;
        r.name = m.rcdPointName;
        r.ioa = StationRemoteCheckPolicy::protocolIoa(m);
        r.sent = m.testValueSent;
        r.sentTime = QDateTime::fromString(m.lastTestTime, "yyyy-MM-dd HH:mm:ss");
        // SQLite CURRENT_TIMESTAMP 为 UTC，后台事件为本地时间：
        // 解析后按 UTC 解释，QDateTime 跨时区比较会自动换算
        if (r.sentTime.isValid())
            r.sentTime.setTimeSpec(Qt::UTC);
        r.status = "NOT_FOUND";
        r.note = "后台无对应记录，请人工确认";

        // 发送值为合/分（遥信/遥控）时，要求后台动作包含该值
        QString expected;
        if (r.sent.contains("控合")) expected = "合";
        else if (r.sent.contains("控分")) expected = "分";
        else if (r.sent.contains("合")) expected = "合";
        else if (r.sent.contains("分")) expected = "分";

        double bestScore = 0.0;
        bool found = false;
        bool actionOk = expected.isEmpty();   // 数值类无法比对动作，视为一致
        for (const auto &e : events) {
            // 时间窗过滤（发送时间无效时不限窗）
            if (r.sentTime.isValid()
                && qAbs(r.sentTime.msecsTo(e.time)) > timeWindowSec * 1000)
                continue;
            // 名称相似度匹配（≥阈值才计入）
            const double sc = PowerPointEnginePro::match(r.name, e.object);
            if (sc >= nameThreshold) {
                found = true;
                if (!expected.isEmpty() && e.action.contains(expected))
                    actionOk = true;
                if (sc > bestScore) {
                    bestScore = sc;
                    r.backendTime = e.time;
                    r.backendObject = e.object;
                    r.backendAction = e.action;
                }
            }
        }

        if (!found) {
            r.status = "NOT_FOUND";
            r.note = "后台无对应记录，请人工确认";
        } else if (!actionOk) {
            r.status = "SUSPECT";
            r.note = QString("后台动作(%1)与发送值(%2)不一致").arg(r.backendAction, r.sent);
        } else {
            r.status = "PASS";
            r.note.clear();
        }
        results.append(r);
    }
    return results;
}
