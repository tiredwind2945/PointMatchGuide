#include "projectdata/pointtypes.h"
#include "stationremotecheckengine.h"
#include "logging/logcategories.h"

#include "pointmatch/common/core/pointmatchtransport.h"
#include "pointmatch/common/core/pointmatchselection.h"
#include "stationremotecheckpolicy.h"

#include "pointmatch/common/core/ptmverifier.h"
#include <QPointer>

namespace {
QString numericText(double value)
{
    const auto fixed = QString::number(value, 'f', 2);
    return fixed.toDouble() == value ? fixed : QString::number(value, 'g', 17);
}
}

StationRemoteCheckEngine::StationRemoteCheckEngine(PointMatchTransport *transport,
                                   std::shared_ptr<StationRemoteCheckData> data, QObject *parent)
    : QObject(parent)
    , m_data(std::move(data))
    , m_transport(transport)
{
    m_timeoutTimer.setSingleShot(true);
    m_intervalTimer.setTimerType(Qt::PreciseTimer);
    m_intervalTimer.setSingleShot(true);
    connect(&m_timeoutTimer, &QTimer::timeout, this, &StationRemoteCheckEngine::onTimeout);
    connect(&m_intervalTimer, &QTimer::timeout, this, &StationRemoteCheckEngine::startNext);
    connect(&m_saver, &QFutureWatcher<bool>::finished, this, [this] {
        if (m_saving) completeSave(m_saver.result());
    });

    if (m_transport) {
        connect(m_transport, &PointMatchTransport::yxReceived,
                this, &StationRemoteCheckEngine::on104YxReceived);
        connect(m_transport, &PointMatchTransport::ycReceived,
                this, &StationRemoteCheckEngine::on104YcReceived);
        connect(m_transport, &PointMatchTransport::mmsWriteReceived,
                this, &StationRemoteCheckEngine::onMmsWriteReceived);
        connect(m_transport, &PointMatchTransport::channelStateChanged,
                this, &StationRemoteCheckEngine::onChannelStateChanged);
    }
}

StationRemoteCheckEngine::~StationRemoteCheckEngine()
{
    stop();
    waitForPendingSave();
}

void StationRemoteCheckEngine::waitForPendingSave()
{
    if (!m_saving) return;
    m_saver.waitForFinished();
    completeSave(m_saver.result());
}

bool StationRemoteCheckEngine::isLinkReady() const
{
    return m_transport && m_transport->is104Connected()
        && m_transport->is61850ServerRunning()
        && m_transport->hasRequiredReportReceivers();
}

// ================= 执行调度 =================

void StationRemoteCheckEngine::start(int projectId, const QString &scope, int typeFilter,
                             double testValue)
{
    if (m_running) return;
    buildTasks(projectId, scope, typeFilter);
    if (m_tasks.isEmpty()) {
        emit finished(0, 0, 0, PtmFinishReason::Completed);
        return;
    }

    m_cfg = m_data->config(projectId);
    m_testValue = testValue;
    m_running = true;
    m_stopRequested = false;
    m_paused = false;
    m_index = 0;
    m_pass = m_fail = 0;
    qCInfo(PointMatchGuide::Logging::pointMatchCategory,
           "开始对点 点数=%d 范围=%s 类型=%d 测试值=%f",
           int(m_tasks.size()), qUtf8Printable(scope), typeFilter, testValue);
    startNext();
}

void StationRemoteCheckEngine::startSelected(int projectId, const QVector<int> &mappingIds,
                                     double testValue)
{
    if (m_running) return;

    m_tasks.clear();
    const auto mappings = selectPointMappings(
        m_data->mappings(projectId), mappingIds);
    for (const auto &m : mappings) {
        PtmTask task;
        if (buildTaskFromMapping(m, task))
            m_tasks.append(task);
    }
    if (m_tasks.isEmpty()) {
        emit finished(0, 0, 0, PtmFinishReason::Completed);
        return;
    }

    m_cfg = m_data->config(projectId);
    m_testValue = testValue;
    m_running = true;
    m_stopRequested = false;
    m_paused = false;
    m_index = 0;
    m_pass = m_fail = 0;
    qCInfo(PointMatchGuide::Logging::pointMatchCategory,
           "开始选中点对点 点数=%d 测试值=%f",
           int(m_tasks.size()), testValue);
    startNext();
}

bool StationRemoteCheckEngine::retest(int projectId, int mappingId, double testValue)
{
    if (m_running) return false;
    const auto mappings = m_data->mappings(projectId);
    for (const auto &m : mappings) {
        if (m.id != mappingId) continue;
        PtmTask t;
        if (!buildTaskFromMapping(m, t)) return false;
        m_cfg = m_data->config(projectId);
        m_testValue = testValue;
        m_tasks = { t };
        m_running = true;
        m_stopRequested = false;
        m_paused = false;
        m_index = 0;
        m_pass = m_fail = 0;
        startNext();
        return true;
    }
    return false;
}

void StationRemoteCheckEngine::buildTasks(int projectId, const QString &scope, int typeFilter)
{
    m_tasks.clear();
    const auto mappings = m_data->mappings(projectId);

    for (const auto &m : mappings) {
        if (!StationRemoteCheckPolicy::matchesScope(m, scope)) continue;
        if (scope == "UNTESTED" && m.checkStatus != "UNTESTED") continue;
        if (scope == "FAILED"
            && m.checkStatus != "FAIL" && m.checkStatus != "TIMEOUT") continue;

        const int type = StationRemoteCheckPolicy::pointType(m);
        if (typeFilter != 0 && type != typeFilter) continue;

        PtmTask t;
        if (buildTaskFromMapping(m, t))
            m_tasks.append(t);
    }
}

bool StationRemoteCheckEngine::buildTaskFromMapping(const PointMappingRecord &m, PtmTask &t) const
{
    if (!StationRemoteCheckPolicy::hasRcdScdMapping(m)) return false;
    const int type = StationRemoteCheckPolicy::pointType(m);

    t.mappingId  = m.id;
    t.pointType  = type;
    t.name       = m.rcdPointName;
    t.iedName    = m.iedName;
    t.scdRef     = m.scdReference;
    t.rcdIoa     = StationRemoteCheckPolicy::protocolIoa(m);
    t.ratio      = m.masterRatio > 0 ? m.masterRatio : 1.0;
    return true;
}

void StationRemoteCheckEngine::stop(PtmFinishReason reason)
{
    if (!m_running) return;
    m_timeoutTimer.stop();
    m_intervalTimer.stop();
    if (m_saving) {
        if (!m_stopRequested) m_stopReason = reason;
        m_stopRequested = true;
        return;
    }
    m_running = false;
    m_paused = false;
    qCInfo(PointMatchGuide::Logging::pointMatchCategory,
           "对点停止 原因=%d 总=%d 通过=%d 失败=%d",
           static_cast<int>(reason), m_total, m_pass, m_fail);
    emit finished(m_total, m_pass, m_fail, reason);
}

void StationRemoteCheckEngine::pause()
{
    if (m_running && !m_paused && !m_stopRequested) {
        m_paused = true;
        m_timeoutTimer.stop();
        m_intervalTimer.stop();
    }
}

void StationRemoteCheckEngine::resume()
{
    if (!m_paused) return;
    m_paused = false;
    if (m_saving || m_stopRequested) return;
    if (m_running && m_waitingNext) {
        m_intervalTimer.start(qMax(0, m_cfg.sendIntervalMs));
        return;
    }
    // 下行命令（遥控/遥调）继续时不重发，避免对现场设备重复执行；
    // 但必须恢复等待计时，否则暂停一次后任务将永久停留在当前点。
    if (m_running && !m_received && isDownlink()) {
        m_timeoutTimer.start(qMax(1, m_cfg.timeoutMs));
        return;
    }
    if (m_running && !m_received) {
        // 重发一个变化值（YX 交替反向、YC/YT 步进+1），
        // 避免对端对"相同值"不重复上送导致等待卡死
        sendCurrent();
    }
}

bool StationRemoteCheckEngine::serverRunning() const
{
    return m_transport && m_transport->is61850ServerRunning();
}

int StationRemoteCheckEngine::serverClientCount() const
{
    return m_transport && m_transport->hasRequiredReportReceivers() ? 1 : 0;
}

void StationRemoteCheckEngine::startNext()
{
    if (m_saving || m_paused || m_stopRequested) return;
    if (!m_running || m_index >= m_tasks.size()) {
        m_running = false;
        qCInfo(PointMatchGuide::Logging::pointMatchCategory,
               "对点完成 总=%d 通过=%d 失败=%d", m_total, m_pass, m_fail);
        emit finished(m_total, m_pass, m_fail, PtmFinishReason::Completed);
        return;
    }

    m_waitingNext = false;
    m_current = m_tasks[m_index];
    m_total = m_tasks.size();
    m_attempt = 0;
    m_received = false;
    emit pointStarted(m_index + 1, m_total, m_current.name);
    sendCurrent();
}

void StationRemoteCheckEngine::sendCurrent()
{
    m_attempt++;
    m_sentAt = QDateTime::currentDateTime();

    if (m_current.pointType == PointType::YX) {
        // 遥信：交替置合/分，保证每次都有变位事件
        const bool on = (m_attempt % 2 == 1);
        m_sentText = on ? "合" : "分";
        if (!m_transport->simulateYX(m_current.scdRef, on, 0, m_sentAt)) {
            finishCurrent("FAIL", m_sentText, QString(), 0.0,
                          "61850点不可用或模拟遥信失败");
            return;
        }
    } else if (m_current.pointType == PointType::YC) {
        // 遥测（上行）：发送主站期望的一次值 E，装置按变比反算二次值 E/ratio
        const double primary = m_testValue + (m_attempt - 1);
        m_sentValue = primary;
        m_sentText = numericText(primary);
        if (!m_transport->simulateYC(m_current.scdRef, primary / m_current.ratio,
                                     0, m_sentAt)) {
            finishCurrent("FAIL", m_sentText, QString(), 0.0,
                          "61850点不可用或模拟遥测失败");
            return;
        }
    } else if (m_current.pointType == PointType::YK) {
        // 遥控（下行）：交替控合/控分，预置→执行
        const bool close = (m_attempt % 2 == 1);
        m_sentText = close ? "控合" : "控分";
        if (!m_transport->sendRemoteControl(m_current.rcdIoa, close)) {
            // 104 未连接：直接判失败并记录原因，避免静默等待超时
            finishCurrent("FAIL", m_sentText, QString(), 0.0, "104未连接或命令发送失败");
            return;
        }
    } else {
        // 遥调（下行）：预置→执行设定值
        const double v = m_testValue + (m_attempt - 1);
        m_sentValue = v;
        m_sentText = numericText(v);
        if (!m_transport->sendSetpoint(m_current.rcdIoa, v)) {
            // 104 未连接：直接判失败并记录原因，避免静默等待超时
            finishCurrent("FAIL", m_sentText, QString(), 0.0, "104未连接或命令发送失败");
            return;
        }
    }

    if (!m_received && !m_saving && !m_stopRequested) m_timeoutTimer.start(m_cfg.timeoutMs);
}

// ================= 接收与判定 =================

void StationRemoteCheckEngine::on104YxReceived(quint32 ioa, bool value, quint8 quality,
                                       const QDateTime &ts)
{
    if (!m_running || m_paused || m_received) return;
    // IEC 104 不同类型可使用相同 IOA，必须同时匹配点类型与地址。
    if (m_current.pointType != PointType::YX) return;
    if (static_cast<int>(ioa) != m_current.rcdIoa) return;   // 忽略其他 RCD 点位

    // 只有与当前正式任务类型和地址均一致的遥信才进入后台验证，排除背景点和总召点。
    emit acceptedMasterYx(ioa, value, quality, ts, QDateTime::currentDateTime());

    m_received = true;
    m_timeoutTimer.stop();

    const QString recvText = value ? "合" : "分";
    const bool ok = PtmVerifier::verifyYX(m_sentText == "合", value, quality,
                                          m_cfg.requireQualityGood);
    if (ok && !timeOk(ts)) {
        finishCurrent("FAIL", m_sentText, recvText, 0.0, "时标超差");
    } else if (ok) {
        finishCurrent("PASS", m_sentText, recvText, 0.0, QString());
    } else if (m_attempt <= m_cfg.retryCount) {
        m_received = false;
        sendCurrent();   // 值/品质不满足 → 重试
    } else {
        finishCurrent("FAIL", m_sentText, recvText, 0.0, "值不一致或品质无效");
    }
}

void StationRemoteCheckEngine::on104YcReceived(quint32 ioa, float value, quint8 quality,
                                       const QDateTime &ts)
{
    if (!m_running || m_paused || m_received) return;
    // IEC 104 不同类型可使用相同 IOA，避免遥测事件结束遥信任务。
    if (m_current.pointType != PointType::YC) return;
    if (static_cast<int>(ioa) != m_current.rcdIoa) return;

    m_received = true;
    m_timeoutTimer.stop();

    double err = 0.0;
    const double sent = m_sentValue;
    const bool ok = PtmVerifier::verifyYC(sent, value, m_cfg.ycErrorThresholdPct,
                                          quality, m_cfg.requireQualityGood, &err);
    if (ok && !timeOk(ts)) {
        finishCurrent("FAIL", m_sentText, numericText(value), err, "时标超差");
    } else if (ok) {
        finishCurrent("PASS", m_sentText, numericText(value), err, QString());
    } else if (m_attempt <= m_cfg.retryCount) {
        m_received = false;
        sendCurrent();
    } else {
        finishCurrent("FAIL", m_sentText, numericText(value), err,
                      "值超差或品质无效");
    }
}

void StationRemoteCheckEngine::onMmsWriteReceived(const QString &ref, const QVariant &value)
{
    if (!m_running || m_paused || m_received) return;
    // MMS 写回只用于验证下行遥控/遥调，上行点的同名写事件不得参与判定。
    if (!isDownlink()) return;
    if (ref != m_current.scdRef) return;   // 忽略其他点

    m_received = true;
    m_timeoutTimer.stop();

    if (m_current.pointType == PointType::YK) {
        // 遥控：比对控合/控分（下行无品质语义）
        const bool sent = (m_sentText == "控合");
        const bool recv = value.toBool();
        const QString recvText = recv ? "控合" : "控分";
        if (sent == recv) {
            finishCurrent("PASS", m_sentText, recvText, 0.0, QString());
        } else {
            // 下行命令不重试：避免对现场设备重复执行遥控/遥调
            finishCurrent("FAIL", m_sentText, recvText, 0.0, "控合/控分不一致");
        }
    } else {
        // 遥调：比对设定值误差
        double err = 0.0;
        const double sent = m_sentValue;
        const double recv = value.toDouble();
        // 遥调下发一次值，装置应收二次值 = 一次/变比
        const double expect = sent / m_current.ratio;
        const bool ok = PtmVerifier::verifyYC(expect, recv, m_cfg.ycErrorThresholdPct,
                                              0, false, &err);
        if (ok) {
            finishCurrent("PASS", m_sentText, QString::number(recv, 'f', 2), err, QString());
        } else {
            // 下行命令不重试：避免对现场设备重复执行遥控/遥调
            finishCurrent("FAIL", m_sentText, QString::number(recv, 'f', 2), err,
                          "设定值超差");
        }
    }
}

void StationRemoteCheckEngine::onTimeout()
{
    if (!m_running || m_paused || m_received) return;
    // 下行命令（遥控/遥调）超时不重试：重发"选择+执行"可能对现场设备重复执行
    if (!isDownlink() && m_attempt <= m_cfg.retryCount) {
        sendCurrent();
    } else {
        finishCurrent("TIMEOUT", m_sentText, QString(), 0.0, "等待接收超时");
    }
}

void StationRemoteCheckEngine::finishCurrent(const QString &status, const QString &sent,
                                     const QString &recv, double error, const QString &reason)
{
    PtmResult r;
    r.mappingId = m_current.mappingId;
    r.name = m_current.name;
    r.ioa = m_current.rcdIoa;
    r.ref = m_current.scdRef;
    r.status = status;
    r.sent = sent;
    r.recv = recv;
    r.error = error;
    r.reason = reason;

    m_timeoutTimer.stop();
    m_received = true;
    m_pendingResult = r;
    m_saving = true;
    const auto future = saveResult(r);
    if (future.isFinished()) completeSave(future.result());
    else m_saver.setFuture(future);
}

void StationRemoteCheckEngine::completeSave(bool saved)
{
    m_saving = false;
    auto r = m_pendingResult;
    // Publish only after the actual write has settled, including on stop/disconnect.
    if (!saved) {
        r.status = "FAIL";
        r.reason = r.reason.isEmpty()
            ? QStringLiteral("结果保存失败")
            : r.reason + QStringLiteral("；结果保存失败");
    }
    if (r.status == "PASS") m_pass++; else m_fail++;
    m_index++;
    // 相邻点按工程参数节流，避免远动与后台事件粘连；重试仍立即执行。
    m_waitingNext = true;
    QPointer<StationRemoteCheckEngine> guard(this);
    emit pointFinished(r);
    if (!guard || !m_running) return;
    if (m_stopRequested) stop(m_stopReason);
    else if (!m_paused) m_intervalTimer.start(qMax(0, m_cfg.sendIntervalMs));
}

QFuture<bool> StationRemoteCheckEngine::saveResult(const PtmResult &r)
{
    PointAcceptanceMetadata metadata;
    const QString sentTime = m_sentAt.toString(Qt::ISODateWithMs);
    if (m_current.pointType == PointType::YX) {
        if (r.sent == QLatin1String("合"))
            metadata.actionTime = sentTime;
        else if (r.sent == QLatin1String("分"))
            metadata.resetTime = sentTime;
    }
    metadata.acceptanceTime = QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
    metadata.channelResults = QStringLiteral("IEC104 IOA=%1；接收值=%2；结果=%3")
        .arg(r.ioa).arg(r.recv, r.status);
    return m_data->saveAsync(r, metadata);
}

void StationRemoteCheckEngine::onChannelStateChanged()
{
    // 仅运行中的任务响应断链；建链阶段的状态变化不属于任务异常。
    if (m_running && (!isLinkReady() || serverClientCount() == 0))
        stop(PtmFinishReason::ChannelDisconnected);
}

bool StationRemoteCheckEngine::timeOk(const QDateTime &ts) const
{
    if (!ts.isValid())
        return true;   // 帧内无时标：不判失败
    return qAbs(m_sentAt.msecsTo(ts)) <= m_cfg.timeToleranceSec * 1000;
}
