#include "masterstationpointmatchstate.h"
#include "importpagestate.h"
#include "reportpagestate.h"

#include <QDir>
#include <QtConcurrentRun>

namespace {
bool resumable(const MasterStationPointMatchRunSummary& run)
{
    return run.isValid() && run.pointCount > 0 && run.hasFrozenBasis
        && QStringList{"RUNNING", "INTERRUPTED", "STOPPED", "INCOMPLETE", "PERSISTENCE_FAILED"}.contains(run.state);
}
QSet<int> pointIds(const QVector<MasterStationTaskPoint>& points)
{
    QSet<int> ids;
    for (const auto& point : points)
        ids.insert(point.masterPointId);
    return ids;
}
}

QString MasterStationPointMatchState::taskOperator() const
{
    const auto name = m_imports->accounts()->identity().username;
    return name.isEmpty() ? QStringLiteral("本地操作员") : name;
}

void MasterStationPointMatchState::configureTask(int type, int firstIoa, int lastIoa)
{
    if (busy() || !m_imports->accounts()->check())
        return;
    if ((type != 0 && type != PointType::YX && type != PointType::YC)
        || firstIoa < 0 || lastIoa < 0 || firstIoa > 0xFFFFFF || lastIoa > 0xFFFFFF
        || ((firstIoa == 0) != (lastIoa == 0)) || firstIoa > lastIoa) {
        m_message = QStringLiteral("任务范围须为遥信/遥测及有效的 104 IOA 区间；两个边界均为 0 表示全范围。");
        emit changed();
        return;
    }
    m_imports->accounts()->invalidate(this);
    m_taskType = type;
    m_firstIoa = firstIoa;
    m_lastIoa = lastIoa;
    emit changed();
}

QVector<MasterStationTaskPoint> MasterStationPointMatchState::selectedTaskPoints() const
{
    QVector<MasterStationTaskPoint> points;
    for (const auto& point : m_snapshot.taskPoints) {
        if (point.pointType != PointType::YX && point.pointType != PointType::YC)
            continue;
        if (m_taskType && point.pointType != m_taskType)
            continue;
        if (m_firstIoa && (point.ioa < quint32(m_firstIoa) || point.ioa > quint32(m_lastIoa)))
            continue;
        points.append(point);
    }
    return points;
}

QVariantList MasterStationPointMatchState::resumableRuns() const
{
    QVariantList runs;
    for (const auto& run : m_snapshot.runs) {
        if (resumable(run))
            runs.append(QVariantMap{{"id", run.id}, {"title", QStringLiteral("任务 %1 · %2 · %3")
                .arg(run.id).arg(run.startedAt.toLocalTime().toString("yyyy-MM-dd HH:mm:ss"), run.state)}});
    }
    return runs;
}

bool MasterStationPointMatchState::canStartWithDisabledCommunication(bool forResume) const
{
    if (!forResume)
        return m_engine.canStartWithoutReceivers(pointIds(selectedTaskPoints()));
    for (const auto& run : m_snapshot.runs)
        if (resumable(run) && m_engine.canStartWithoutReceivers(run.communicationPointIds))
            return true;
    return false;
}

bool MasterStationPointMatchState::canResumeTask(int runId) const
{
    if (!canResume())
        return false;
    for (const auto& run : m_snapshot.runs)
        if (run.id == runId && resumable(run))
            return m_transport->hasRequiredReportReceivers()
                || m_engine.canStartWithoutReceivers(run.communicationPointIds);
    return false;
}

QString MasterStationPointMatchState::taskSummary() const
{
    if (!m_task.isValid())
        return QStringLiteral("新任务范围 %1 个点；搜索与异常筛选只影响显示。").arg(selectedTaskPoints().size());
    int updated = 0;
    for (int id : m_taskPointIds)
        updated += m_latestTaskResults.value(id).status == QLatin1String("UPDATED");
    return QStringLiteral("任务 %1 · %2 · 原操作员 %3 · 本地更新 %4/%5 · 未完成 %6")
        .arg(m_task.id).arg(m_task.taskId, m_task.operatorName)
        .arg(updated).arg(m_taskPointIds.size()).arg(m_taskPointIds.size() - updated);
}

void MasterStationPointMatchState::activateTask(const MasterStationPointMatchRunRecord& run)
{
    m_task = run;
    m_taskPointIds.clear();
    for (const auto& point : run.points)
        m_taskPointIds.insert(point.masterPointId);
    m_latestTaskResults.clear();
    m_savedTaskResults.clear();
    for (const auto& result : m_snapshot.results) {
        if (!m_taskPointIds.contains(result.masterPointId) || result.status == QLatin1String("OUT_OF_SCOPE"))
            continue;
        m_latestTaskResults[result.masterPointId] = result;
        m_savedTaskResults[result.masterPointId] = result;
    }
}

void MasterStationPointMatchState::updateTaskRun(const MasterStationPointMatchRunRecord& run)
{
    if (!run.isValid())
        return;
    m_task = run;
    m_snapshot.latestRun = run;
    const auto summary = summarizeMasterStationRun(run);
    bool found = false;
    for (auto& previous : m_snapshot.runs)
        if (previous.id == run.id) {
            previous = summary;
            found = true;
        }
    if (!found)
        m_snapshot.runs.prepend(summary);
}

void MasterStationPointMatchState::updateTaskStatus(const MasterStationPointMatchRunStatus& status)
{
    if (!status.isValid()) return;
    if (m_task.id == status.id)
        static_cast<MasterStationPointMatchRunStatus &>(m_task) = status;
    if (m_snapshot.latestRun.id == status.id)
        static_cast<MasterStationPointMatchRunStatus &>(m_snapshot.latestRun) = status;
    for (auto& summary : m_snapshot.runs)
        if (summary.id == status.id)
            static_cast<MasterStationPointMatchRunStatus &>(summary) = status;
}

QString MasterStationPointMatchState::taskFinishState() const
{
    if (m_taskPointIds.isEmpty())
        return QStringLiteral("INCOMPLETE");
    for (int id : m_taskPointIds)
        if (m_latestTaskResults.value(id).status != QLatin1String("UPDATED"))
            return QStringLiteral("INCOMPLETE");
    return QStringLiteral("COMPLETED");
}

void MasterStationPointMatchState::beginTaskWrite(bool resume)
{
    m_rowsBeforeStart = m_model.rows();
    m_taskBeforeStart = m_task;
    m_receivedBeforeStart = m_received;
    m_receivedPointIdsBeforeStart = m_receivedPointIds;
    if (!resume) {
        populate();
        m_received = 0;
        m_receivedPointIds.clear();
    }
    m_stopping = false;
    m_persistenceFailed = false;
    m_finishState.clear();
    m_pending.clear();
    m_pendingEvents.clear();
    m_starting = true;
    m_writing = true;
    MasterStationWrite request;
    request.begin = !resume;
    request.resume = resume;
    request.runId = resume ? m_snapshot.latestRun.id : 0;
    request.basis = m_snapshot.basis;
    request.operatorName = taskOperator();
    request.taskPoints = resume ? m_snapshot.latestRun.points : selectedTaskPoints();
    m_request = request;
    const auto path = m_imports->projectDirectory();
    m_writer.setFuture(QtConcurrent::run([path, request] {
        return MasterStationRepository::write(path, request);
    }));
    emit changed();
}

void MasterStationPointMatchState::resumeTask(int runId)
{
    if (!canResumeTask(runId) || runId <= 0)
        return;
    bool found = false;
    for (const auto& run : m_snapshot.runs)
        found |= run.id == runId && resumable(run);
    if (!found)
        return;
    if (!m_imports->accounts()->authorize(this, "RESUME_MASTER_STATION_ACCEPTANCE",
            QStringLiteral("确认现场状态后继验主厂站任务 %1").arg(runId), [this, runId] { resumeTask(runId); }))
        return;
    m_lock = std::make_unique<QLockFile>(QDir(m_imports->projectDirectory()).filePath(".qmlimport.lock"));
    m_lock->setStaleLockTime(0);
    if (!m_lock->tryLock(0)) {
        m_lock.reset();
        m_message = QStringLiteral("工程正在执行其他任务。");
        emit changed();
        return;
    }
    m_resumeRequested = runId;
    m_loading = true;
    m_readGeneration = m_generation;
    const auto path = m_imports->projectDirectory();
    m_reader.setFuture(QtConcurrent::run([path, runId] {
        return MasterStationRepository::read(path, runId);
    }));
    emit changed();
}

void MasterStationPointMatchState::recordTaskEvent(const QString& action, const QString& reason)
{
    MasterStationTaskEvent event;
    event.action = action;
    event.operatorName = taskOperator();
    event.timestamp = QDateTime::currentDateTimeUtc();
    event.reason = reason;
    m_pendingEvents.append(event);
    flush();
}

bool MasterStationPointMatchState::canRetryPoint(int row) const
{
    return canRetryMasterPoint(masterPointIdAtRow(row));
}

int MasterStationPointMatchState::masterPointIdAtRow(int row) const
{
    return m_filter.keyAt(row).toInt();
}

bool MasterStationPointMatchState::canRetryMasterPoint(int id) const
{
    if (!running() || paused() || stopping() || m_writing || !m_pending.isEmpty()
        || m_persistenceFailed || !m_imports->accounts()->canOperate())
        return false;
    const auto result = m_savedTaskResults.value(id);
    return m_taskPointIds.contains(id) && result.sequence
        && (result.status == QLatin1String("PAUSED") || result.status == QLatin1String("CANCELLED")
            || result.status == QLatin1String("SEND_FAILED") || result.status == QLatin1String("TIMEOUT"));
}

void MasterStationPointMatchState::retryPoint(int row)
{
    retryMasterPoint(masterPointIdAtRow(row));
}

void MasterStationPointMatchState::retryMasterPoint(int id)
{
    if (!canRetryMasterPoint(id))
        return;
    // Freeze the reliable sample and point identity before asynchronous password verification.
    const auto sample = m_savedTaskResults.value(id);
    retrySavedPoint(id, sample.sequence);
}

void MasterStationPointMatchState::retrySavedPoint(int id, quint64 sequence)
{
    const auto sample = m_savedTaskResults.value(id);
    if (!running() || paused() || stopping() || m_writing || !m_pending.isEmpty()
        || m_persistenceFailed || !m_taskPointIds.contains(id) || sample.sequence != sequence)
        return;
    if (!m_imports->accounts()->authorize(this, "RETRY_MASTER_STATION_POINT",
            QStringLiteral("重发主厂站点 %1，原记录 %2").arg(sample.ioa).arg(sample.sequence),
            [this, id, sequence] { retrySavedPoint(id, sequence); }))
        return;
    QString error;
    if (!m_engine.retryResult(sample, &error))
        m_message = error;
    else
        recordTaskEvent(QStringLiteral("RETRY"), QStringLiteral("显式重发 IOA %1，原记录序号 %2")
            .arg(sample.ioa).arg(sample.sequence));
    emit changed();
}
