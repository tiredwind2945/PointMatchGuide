#include "masterstationpointmatchstate.h"
#include "importpagestate.h"
#include "networkpagestate.h"
#include "qmlpointmatchtransport.h"
#include "reportpagestate.h"
#include "pointmatch/common/core/projectmode.h"
#include "pointmatch/masterstationpointmatch/core/masterstationmappingpolicy.h"
#include "logging/logcategories.h"
#include <QtConcurrentRun>
#include <QDir>
#include <QEventLoop>
#include <QSet>
namespace
{
QString key(int type, quint32 ioa)
{
    return QString::number(type) + ":" + QString::number(ioa);
}
QString statusText(const QString& status)
{
    if (status == "UPDATED")
        return QStringLiteral("模型已更新");
    if (status == "PAUSED")
        return QStringLiteral("暂停未转发");
    if (status == "OUT_OF_SCOPE")
        return QStringLiteral("任务范围外");
    if (status == "CANCELLED")
        return QStringLiteral("取消未转发");
    if (status == "UNKNOWN")
        return QStringLiteral("结果未知");
    return status;
}
QString qualityText(int pointType, quint8 quality)
{
    QStringList flags;
    if (quality & 0x80) flags.append(QStringLiteral("无效"));
    if (quality & 0x40) flags.append(QStringLiteral("非当前值"));
    if (quality & 0x20) flags.append(QStringLiteral("取代"));
    if (quality & 0x10) flags.append(QStringLiteral("封锁"));
    if (pointType == PointType::YC && (quality & 0x01))
        flags.append(QStringLiteral("溢出"));
    const quint8 known = pointType == PointType::YC ? 0xF1 : 0xF0;
    if (quality & ~known) flags.append(QStringLiteral("其他标志"));
    return flags.isEmpty() ? QStringLiteral("正常") : flags.join(QStringLiteral("、"));
}
QString tableValueText(int pointType, const QString& value)
{
    if (pointType == PointType::YX) {
        if (value == QLatin1String("0")) return QStringLiteral("分");
        if (value == QLatin1String("1")) return QStringLiteral("合");
    }
    return value;
}
QString communicationDescription(const QString& reference, const QString& reason)
{
    const auto target = gatewayNetworkTarget(reference);
    if (!target.isValid()) return reason;
    const auto description = QStringLiteral("通信控制：%1 %2网；合位中断，分位恢复")
                                 .arg(target.iedName, target.networkLeg);
    return reason.isEmpty() ? description : description + QStringLiteral("；") + reason;
}
const QStringList headers = { "主站点号", "主站点名", "RCD点号", "RCD点名",
    "合成点子信号", "接收值", "转换值", "RCD Reference", "SCD 61850 Reference",
    "104品质", "状态", "说明", "时间" };
constexpr int receivedColumn = 5;
constexpr int convertedColumn = 6;
constexpr int scdReferenceColumn = 8;
constexpr int qualityColumn = 9;
constexpr int statusColumn = 10;
constexpr int reasonColumn = 11;
constexpr int timeColumn = 12;
}
MasterStationPointMatchState::MasterStationPointMatchState(
    ImportPageState* imports, PointMatchTransport* transport)
    : QObject(imports)
    , m_imports(imports)
    , m_transport(transport
              ? transport
              : new QmlPointMatchTransport(qobject_cast<NetworkPageState*>(imports->network()), this))
    , m_protocol(qobject_cast<QmlPointMatchTransport*>(m_transport))
    , m_engine(m_transport)
    , m_model(this)
    , m_filter(this)
{
    m_model.setStatusPresentation(PointMatchTableModel::StatusPresentation::ModelUpdate, statusColumn, reasonColumn);
    m_filter.setSourceModel(&m_model);
    connect(&m_model, &PointMatchTableModel::bayOptionsChanged, this, &MasterStationPointMatchState::bayOptionsChanged);
    m_filter.setSearchColumns({1, 3, 4, 7, 8});
    connect(imports, &ImportPageState::projectChanged, this, &MasterStationPointMatchState::reload);
    connect(qobject_cast<NetworkPageState*>(imports->network()), &NetworkPageState::configurationSaved,
        this, &MasterStationPointMatchState::reload);
    connect(imports->accounts(), &AccountState::changed, this, &MasterStationPointMatchState::changed);
    connect(m_transport, &PointMatchTransport::channelStateChanged, this,
        [this]
        {
            if (m_104Interrupted && m_transport->is104Connected() && !m_persistenceFailed)
                m_message = QStringLiteral("104 已恢复，上一轮任务已中断；请与主站确认后重新开始。");
            if (!m_transport->is104Connected() || !m_transport->is61850ServerRunning()
                || (!m_transport->hasRequiredReportReceivers()
                    && !m_engine.canStartWithoutReceivers()))
                m_imports->accounts()->invalidate(this);
            // Connectivity changes availability, not the routes or row structure.
            if (m_ready && !busy() && m_projectedCommonAddress != m_transport->commonAddress())
            {
                const auto previous = m_model.rows();
                m_engine.setRoutes(m_snapshot.routes, m_snapshot.master);
                populate();
                for (const auto& row : previous)
                    if (row.status != "PENDING" && row.status != "UNMAPPED") {
                        auto restored = row;
                        const auto current = m_model.row(row.key);
                        restored.availability = current.availability;
                        restored.availabilityReason = current.availabilityReason;
                        m_model.apply(restored);
                    }
            } else {
                refreshReadiness();
            }
            emit changed();
        });
    connect(&m_reader, &QFutureWatcher<MasterStationSnapshot>::finished, this,
        [this]
        {
            m_loading = false;
            if (m_readGeneration != m_generation)
            {
                reload();
                return;
            }
            m_snapshot = m_reader.result();
            const bool resuming = m_resumeRequested > 0;
            m_resumeRequested = 0;
            m_ready = m_snapshot.error.isEmpty();
            m_message = m_snapshot.error;
            if (!m_ready) {
                m_lock.reset();
                m_snapshot = {};
                activateTask({});
                m_rowsByAddress.clear();
                m_sourceRowByMasterId.clear();
                m_model.load(headers, {});
                if (m_protocol)
                    m_protocol->setPoints({});
                m_engine.setRoutes({}, {});
                emit changed();
                return;
            }
            if (m_protocol) {
                QVector<PointMappingRecord> targets;
                targets.reserve(m_snapshot.routes.size());
                for (const auto &route : m_snapshot.routes)
                    targets.append(route.mapping);
                m_protocol->setPoints(targets);
            }
            m_engine.setIoaOffset(m_snapshot.receiveIoaOffset);
            m_engine.setRoutes(m_snapshot.routes, m_snapshot.master);
            activateTask(m_snapshot.latestRun);
            if (m_task.isValid())
                m_engine.setTaskScope(m_taskPointIds);
            else
                m_engine.clearTaskScope();
            populate();
            m_received = 0;
            m_receivedPointIds.clear();
            for (const auto& r : m_snapshot.results)
                if (apply(r))
                    countResult(r);
            if (resuming)
                beginTaskWrite(true);
            emit changed();
        });
    connect(&m_bindingWriter, &QFutureWatcher<QString>::finished, this,
        [this]
        {
            m_bindingWriting = false;
            m_lock.reset();
            const auto error = m_bindingWriter.result();
            if (!error.isEmpty()) {
                m_message = error;
                emit changed();
            } else {
                reload();
            }
        });
    connect(&m_writer, &QFutureWatcher<MasterStationWriteResult>::finished, this,
        [this]
        {
            m_writing = false;
            const auto r = m_writer.result();
            if (!r.error.isEmpty())
            {
                m_persistenceFailed = !r.rejected;
                m_starting = false;
                m_stopping = true;
                m_finishState = "PERSISTENCE_FAILED";
                // The write transaction rolled back. Retain its records and lock until retry succeeds.
                m_pending = m_request.results + m_pending;
                m_pendingEvents = m_request.events + m_pendingEvents;
                m_engine.stop();
                if (!m_runId)
                {
                    activateTask(m_taskBeforeStart);
                    m_model.load(headers, std::move(m_rowsBeforeStart));
                    m_received = m_receivedBeforeStart;
                    m_receivedPointIds = m_receivedPointIdsBeforeStart;
                    m_stopping = false;
                    m_lock.reset();
                }
                m_message = r.error + (r.rejected ? QStringLiteral(" 原任务未执行，请核对依据或建立新任务。") : m_runId
                    ? QStringLiteral(" 已停止派发；请修复数据库后重试保存。")
                    : QStringLiteral(" 尚未开始派发；请修复数据库后重新开始。"));
            }
            else if (m_starting)
            {
                m_runId = r.runId;
                if (m_request.begin)
                    m_snapshot.results.clear();
                activateTask(r.run);
                updateTaskRun(r.run);
                m_engine.setTaskScope(m_taskPointIds);
                m_starting = false;
                m_rowsBeforeStart.clear();
                if (m_stopping)
                    flush();
                else
                {
                    QString error;
                    if (!m_engine.start(&error, r.run.lastSequence))
                    {
                        m_message = error;
                        m_stopping = true;
                        m_finishState = "INTERRUPTED";
                        flush();
                    }
                }
            }
            else if (m_stopping && !running() && m_pending.isEmpty() && m_pendingEvents.isEmpty() && m_finishState.isEmpty()
                && !m_request.finishState.isEmpty())
            {
                updateTaskStatus(r.status);
                m_runId = 0;
                m_stopping = false;
                m_persistenceFailed = false;
                if (!m_engine.hasUnsettledUpdate()) m_lock.reset();
                m_message = m_engine.hasUnsettledUpdate()
                    ? QStringLiteral("本轮已中断，在途更新结果未知；请核对现场并等待协议收尾。")
                    : m_request.finishState == "PERSISTENCE_FAILED"
                    ? QStringLiteral("记录已重试保存，批次因持久化故障停止。")
                    : m_104Interrupted
                        ? (m_transport->is104Connected() ? QStringLiteral("104 已恢复，上一轮任务已中断；请与主站确认后重新开始。")
                           : QStringLiteral("104 已断开，上一轮任务已中断；请恢复通信后与主站确认再重新开始。"))
                    : r.status.state == "COMPLETED"
                        ? QStringLiteral("任务全部点本地更新完成，记录已保存；主站验收结论仍需外部核对。")
                        : QStringLiteral("任务已结束，尚有未完成点；可确认现场状态后按原任务继验。");
                emit resultsSaved();
            }
            else {
                updateTaskStatus(r.status);
                for (const auto& result : m_request.results) {
                    m_snapshot.results.append(result);
                    if (m_taskPointIds.contains(result.masterPointId) && result.status != "OUT_OF_SCOPE")
                        m_savedTaskResults[result.masterPointId] = result;
                }
                flush();
            }
            if (m_stopServices && (!busy() || (m_engine.hasUnsettledUpdate() && !m_runId && !m_writing)))
            {
                m_stopServices = false;
                qobject_cast<NetworkPageState*>(m_imports->network())->finishStopServices();
            }
            emit changed();
        });
    connect(&m_engine, &MasterStationPointMatchEngine::pointReceived,
        this, &MasterStationPointMatchState::pointReceived);
    connect(&m_engine, &MasterStationPointMatchEngine::pointProcessed, this,
        [this](const auto& r)
        {
            if (r.status == "UNKNOWN")
                qCWarning(PointMatchGuide::Logging::pointMatchCategory).noquote()
                    << "master.auto_point" << "run_id=" << m_runId << "ioa=" << r.ioa
                    << "status=" << r.status << "reason=" << r.reason;
            apply(r);
            countResult(r);
            if (m_taskPointIds.contains(r.masterPointId) && r.status != "OUT_OF_SCOPE")
                m_latestTaskResults[r.masterPointId] = r;
            m_pending.append(r);
            if (m_pending.size() > 4096 && !m_stopping && !m_persistenceFailed)
            {
                m_message = QStringLiteral("记录写入积压，已停止转发。");
                m_stopping = true;
                m_finishState = "INTERRUPTED";
                m_engine.stop(MasterStationPointMatchEngine::FinishReason::QueueOverflow);
            }
            flush();
            emit changed();
        });
    connect(&m_engine, &MasterStationPointMatchEngine::stateChanged, this,
        [this](const QString& state)
        {
            if (!m_persistenceFailed)
                m_message = state;
            emit changed();
        });
    connect(&m_engine, &MasterStationPointMatchEngine::unsettledUpdateFinished, this,
        [this](quint64 request, PointMatchTransport::UpdateResult result) {
            qCWarning(PointMatchGuide::Logging::pointMatchCategory).noquote()
                << "master.auto_late_update" << "request_id=" << request << "result=" << int(result);
            if (!m_runId && !m_writing) m_lock.reset();
            m_message = QStringLiteral("在途更新终态已返回，原未知记录保留；核对现场后可重新开始。");
            emit changed();
        });
    connect(&m_engine, &MasterStationPointMatchEngine::finished, this,
        [this](MasterStationPointMatchEngine::FinishReason reason)
        {
            if (reason == MasterStationPointMatchEngine::FinishReason::ChannelInterrupted && !m_transport->is104Connected())
                m_104Interrupted = true;
            m_stopping = true;
            if (m_finishState != "PERSISTENCE_FAILED")
                m_finishState = reason == MasterStationPointMatchEngine::FinishReason::UserStopped && !m_engine.hasUnsettledUpdate()
                    ? taskFinishState() : "INTERRUPTED";
            flush();
            emit changed();
        });
}
MasterStationPointMatchState::~MasterStationPointMatchState()
{
    disconnect(this, nullptr, nullptr, nullptr);
    disconnect(m_imports, nullptr, this, nullptr);
    disconnect(m_transport, nullptr, this, nullptr);
    disconnect(&m_writer, nullptr, this, nullptr);
    disconnect(&m_reader, nullptr, this, nullptr);
    disconnect(&m_bindingWriter, nullptr, this, nullptr);
    disconnect(&m_engine, nullptr, this, nullptr);
    QEventLoop settlement;
    connect(&m_engine, &MasterStationPointMatchEngine::pointProcessed, &settlement,
        [this](const auto& result) { m_pending.append(result); });
    connect(&m_engine, &MasterStationPointMatchEngine::finished, &settlement, &QEventLoop::quit);
    m_engine.stop(MasterStationPointMatchEngine::FinishReason::ChannelInterrupted);
    if (running())
        settlement.exec();
    m_reader.waitForFinished();
    m_writer.waitForFinished();
    m_bindingWriter.waitForFinished();
    if (m_writer.future().resultCount() > 0)
    {
        const auto out = m_writer.result();
        if (m_starting && out.error.isEmpty())
            m_runId = out.runId;
        if (m_writing && !out.error.isEmpty())
            m_pending = m_request.results + m_pending;
        if (m_writing && !out.error.isEmpty())
            m_pendingEvents = m_request.events + m_pendingEvents;
    }
    if (m_runId)
    {
        MasterStationWrite r;
        r.runId = m_runId;
        r.results = m_pending;
        r.events = m_pendingEvents;
        r.operatorName = taskOperator();
        r.finishState = "INTERRUPTED";
        MasterStationRepository::write(m_imports->projectDirectory(), r);
    }
}
bool MasterStationPointMatchState::supported() const
{
    return m_imports->projectModeId() == QLatin1String(ProjectMode::kMasterStationPointMatch);
}
bool MasterStationPointMatchState::canStart() const
{
    return startBlockReason().isEmpty();
}
QString MasterStationPointMatchState::startBlockReason(bool forResume) const
{
    if (m_loading) return QStringLiteral("正在加载点表…");
    if (!supported() || !m_ready) return QStringLiteral("请先打开有效的主厂站自动对点工程。");
    if (!m_imports->accounts()->canOperate()) return QStringLiteral("当前账号没有操作权限。");
    if (m_imports->accounts()->locked()) return QStringLiteral("正在处理账号授权，请等待完成。");
    if (m_engine.hasUnsettledUpdate()) return QStringLiteral("上轮 61850 更新结果尚未返回，请等待协议收尾并核对现场状态。");
    const auto* network = qobject_cast<NetworkPageState*>(m_imports->network());
    if (network->stoppingServices())
        return QStringLiteral("正在停止通信服务，请等待结束后重新建立通道。");
    if (busy() || m_imports->busy()
        || qobject_cast<ReportPageState*>(m_imports->report())->exporting())
        return QStringLiteral("请先结束当前任务并完成记录保存。");
    if (!forResume) {
        const auto points = selectedTaskPoints();
        bool executable = false;
        for (const auto& point : points)
            executable |= point.diagnostic.isEmpty();
        if (points.isEmpty() || !executable)
            return QStringLiteral("任务范围没有可转发点，请调整任务类型或 IOA 区间。 ");
    }
    if (m_engine.validMappingCount() == 0)
        return QStringLiteral("没有可转发的点位，请检查 SCD、RCD、主站点表及映射。");
    QStringList missing;
    if (!m_transport->is104Connected()) missing.append(QStringLiteral("104 通道未连接"));
    if (!m_transport->is61850ServerRunning()) missing.append(QStringLiteral("61850 服务未启动"));
    else if (!m_transport->hasRequiredReportReceivers()
        && !canStartWithDisabledCommunication(forResume)) {
        const auto issue = m_protocol ? network->masterReceiverIssue() : QString();
        missing.append(issue.isEmpty() ? QStringLiteral("61850 接收方未接入") : issue);
    }
    return missing.isEmpty() ? QString()
        : QStringLiteral("通信未就绪：%1。请在“通道建立”页面完成连接。").arg(missing.join(QStringLiteral("；")));
}
QString MasterStationPointMatchState::startHint() const
{
    const auto reason = startBlockReason();
    return reason.isEmpty() ? QStringLiteral("通信就绪 · 可开始接收并转发主站点值") : reason;
}
QString MasterStationPointMatchState::counts() const
{
    return QStringLiteral("已收到点数 %1/%2 · 点值接收 %3 次")
        .arg(m_receivedPointIds.size())
        .arg(m_task.isValid() ? m_taskPointIds.size() : m_snapshot.master.size())
        .arg(m_received);
}
int MasterStationPointMatchState::exceptionCount() const
{
    int count = 0;
    for (const auto& row : m_model.rows())
        if ((!m_filterType || row.type == m_filterType) && PointMatchTableFilter::isException(row))
            ++count;
    return count;
}
void MasterStationPointMatchState::reload()
{
    if (m_runId || m_writing || running())
        return;
    ++m_generation;
    m_104Interrupted = false;
    m_ready = false;
    m_received = 0;
    m_receivedPointIds.clear();
    m_imports->accounts()->invalidate(this);
    if (m_loading)
        return;
    m_snapshot = { };
    m_filter.setBay(0);
    activateTask({});
    m_model.load(headers, { });
    if (!supported())
    {
        emit changed();
        return;
    }
    m_loading = true;
    m_readGeneration = m_generation;
    const auto path = m_imports->projectDirectory();
    m_reader.setFuture(QtConcurrent::run([path] { return MasterStationRepository::read(path); }));
    emit changed();
}
void MasterStationPointMatchState::populate()
{
    const int commonAddress = m_transport->commonAddress();
    m_projectedCommonAddress = commonAddress;
    QVector<PointMatchTableRow> rows;
    m_rowsByAddress.clear();
    m_sourceRowByMasterId.clear();
    QHash<QString, int> executableCounts;
    QHash<QString, int> sourceCounts;
    QHash<int, QVector<MasterStationRoute>> routes;
    QHash<int, RcdPointRecord> rcdById;
    QHash<QString, QVector<RcdPointRecord>> rcdByPointNumber;
    QSet<int> linkedRcdIds;
    QHash<int, RcdMergedMemberRecord> membersById;
    QHash<int, QVariantList> childChoices;
    QHash<int, QHash<int, int>> childChoiceIndexes;
    for (const auto& rcd : m_snapshot.rcd) {
        rcdById.insert(rcd.id, rcd);
        rcdByPointNumber[key(rcd.pointType, rcd.pointNo)].append(rcd);
    }
    for (const auto& member : m_snapshot.members)
        membersById.insert(member.id, member);
    for (const auto& member : m_snapshot.members) {
        const auto scd = m_snapshot.childTargets.value(member.id);
        const auto name = !scd.description.trimmed().isEmpty() ? scd.description.trimmed()
            : !scd.name.trimmed().isEmpty() ? scd.name.trimmed()
            : QStringLiteral("未命名子信号");
        const auto label = scd.id
            ? QStringLiteral("%1 [%2]").arg(name, scd.reference)
            : QStringLiteral("未匹配 SCD [%1]").arg(member.reference);
        auto &choices = childChoices[member.rcdPointId];
        childChoiceIndexes[member.rcdPointId].insert(member.id, choices.size());
        choices.append(QVariantMap{{"text", label}, {"id", member.id}});
    }
    for (const auto& master : m_snapshot.master)
        ++sourceCounts[key(master.pointType, normalize104Ioa(master.pointType, master.ioa))];
    for (const auto& route : m_snapshot.routes) {
        const auto& m = route.mapping;
        routes[m.masterPointId].append(route);
        if (m.rcdPointId > 0)
            linkedRcdIds.insert(m.rcdPointId);
        if (isMasterStationRouteExecutable(route, commonAddress))
            ++executableCounts[key(m.masterPointType,
                normalize104Ioa(m.masterPointType, m.masterIoa))];
    }
    for (const auto& p : m_snapshot.master) {
        const auto candidates = routes.value(p.id);
        const auto route = candidates.value(0);
        const auto& m = route.mapping;
        const auto ioa = normalize104Ioa(p.pointType, p.ioa);
        const auto address = key(p.pointType, ioa);
        RcdPointRecord displayRcd = rcdById.value(m.rcdPointId);
        if (!displayRcd.id) {
            const auto matches = rcdByPointNumber.value(key(p.pointType, p.masterPointNo));
            if (matches.size() == 1 && !linkedRcdIds.contains(matches.first().id))
                displayRcd = matches.first();
        }
        const bool ambiguous = candidates.size() > 1 || executableCounts.value(address) > 1
            || sourceCounts.value(address) > 1;
        const bool executable = !ambiguous && candidates.size() == 1
            && isMasterStationRouteExecutable(route, commonAddress);
        bool compositeOutput = false;
        for (const auto& candidate : candidates)
            compositeOutput |= !candidate.isChild() && candidate.mapping.rcdComposite;
        QString reason;
        if (sourceCounts.value(address) > 1)
            reason = QStringLiteral("主站点表中同类型 IOA 重复");
        else if (candidates.size() > 1)
            reason = QStringLiteral("同一主站点存在多个映射");
        else if (ambiguous)
            reason = QStringLiteral("同一 IOA 存在多个可执行映射");
        else if (!isMasterStationIoaValid(p.pointType, p.ioa))
            reason = QStringLiteral("主站 IOA 超出 IEC 104 有效范围");
        else if (compositeOutput)
            reason = QStringLiteral("合成点未找到可用子信号");
        else if (candidates.isEmpty())
            reason = displayRcd.id && childChoices.contains(displayRcd.id)
                ? QStringLiteral("请选择该 RCD 的子信号以建立转发映射")
                : displayRcd.id ? QStringLiteral("仅按点号找到 RCD；未建立转发映射")
                                   : QStringLiteral("未找到同点号 RCD，也未绑定子信号");
        else if (!m.scdPointId && !route.communicationControl)
            reason = route.isChild() ? QStringLiteral("子信号 Reference 未唯一匹配 SCD 点")
                                     : QStringLiteral("缺少 SCD 关联");
        else if (route.isChild() && m.scdPointType != p.pointType)
            reason = QStringLiteral("子信号 SCD 点类型与主站点类型不一致");
        else if (!route.isChild() && m.rcdPointType == PointType::YX
            && m.rcdNegative != 0 && m.rcdNegative != 1)
            reason = QStringLiteral("RCD 负极性配置无效");
        else if (!executable)
            reason = QStringLiteral("类型、公共地址或映射状态无效");
        PointMatchTableRow row;
        row.bayId = p.bayId; row.bayName = p.bayName;
        row.key = QString::number(p.id);
        m_rowsByAddress[address].append(row.key);
        row.type = p.pointType;
        row.status = executable ? "PENDING" : "UNMAPPED";
        row.availability = executable ? "READY" : "BLOCKED";
        row.availabilityReason = reason;
        const int boundId = m_snapshot.childBindings.value(p.id);
        const int selectedId = boundId > 0 ? boundId : route.childMemberId;
        row.choices = childChoices.value(displayRcd.id);
        if (!row.choices.isEmpty()) {
            const bool needsBinding = candidates.isEmpty();
            if (needsBinding)
                row.choices.prepend(QVariantMap{{"text", QStringLiteral("未绑定")}, {"id", 0}});
            const int memberIndex = childChoiceIndexes.value(displayRcd.id).value(selectedId, -1);
            row.choice = memberIndex >= 0 ? memberIndex + (needsBinding ? 1 : 0)
                : needsBinding && boundId == 0 ? 0 : -1;
            if (boundId > 0 && row.choice < 0) {
                const auto selected = membersById.value(boundId);
                row.choice = row.choices.size();
                row.choices.append(QVariantMap{{"text", QStringLiteral("失效绑定 [%1]")
                    .arg(selected.reference)}, {"id", boundId}});
            }
        }
        if ((p.pointType != PointType::YX && p.pointType != PointType::YC)
            || (!candidates.isEmpty() && !route.isChild() && !m.rcdComposite)) {
            row.choices.clear();
            row.choice = -1;
        }
        row.choiceEnabled = !row.choices.isEmpty() && !ambiguous
            && (candidates.isEmpty() || (candidates.size() == 1
                && (route.isChild() || m.rcdComposite)));
        const auto selectedText = row.choice >= 0
            ? row.choices[row.choice].toMap().value("text").toString()
            : row.choices.isEmpty() ? QStringLiteral("无子信号") : QStringLiteral("未选择");
        row.cells = { QString::number(p.masterPointNo), p.name,
            displayRcd.id ? QString::number(displayRcd.pointNo) : QStringLiteral("—"),
            displayRcd.id ? displayRcd.name : QStringLiteral("未关联"), selectedText,
            "", "", displayRcd.id ? displayRcd.reference : m.rcdReference, m.scdReference,
            "", executable ? QStringLiteral("待接收") : QStringLiteral("不可转发"),
            communicationDescription(displayRcd.id ? displayRcd.reference : m.rcdReference, reason), "" };
        m_sourceRowByMasterId.insert(p.id, rows.size());
        rows.append(row);
    }
    m_model.load(headers, rows);
    refreshReadiness();
}
void MasterStationPointMatchState::refreshReadiness()
{
    const bool checkTargets = m_transport->is61850ServerRunning() && m_transport->hasRequiredReportReceivers();
    QHash<int, MasterStationRoute> routes;
    if (checkTargets) {
        for (const auto& route : m_snapshot.routes)
            routes.insert(route.mapping.masterPointId, route);
    }
    for (const auto& existing : m_model.rows()) {
        if (existing.availability == "BLOCKED"
            || (!checkTargets && existing.availability == "READY" && existing.availabilityReason.isEmpty())) continue;
        auto row = existing;
        row.availability = "READY";
        row.availabilityReason.clear();
        if (checkTargets
            && m_transport->asyncPointReadiness(routes.value(row.key.toInt()).mapping.scdReference, row.type) != PointMatchReadiness::Ready) {
            row.availability = "WAITING";
            row.availabilityReason = QStringLiteral("目标 IED 未接入或 Reference 暂不可用。");
        }
        if (row.availability != existing.availability || row.availabilityReason != existing.availabilityReason)
            m_model.apply(row);
    }
}
bool MasterStationPointMatchState::apply(const MasterStationPointMatchResult& r)
{
    const auto address = key(r.pointType, r.ioa);
    const auto addressRows = m_rowsByAddress.value(address);
    const auto keys = r.masterPointId > 0 ? QStringList{QString::number(r.masterPointId)}
                                          : addressRows;
    bool applied = false;
    for (const auto& rowKey : keys)
    {
        auto row = m_model.row(rowKey);
        if (row.key.isEmpty() || !addressRows.contains(rowKey))
            continue;
        row.status = r.status;
        row.cells[receivedColumn] = tableValueText(r.pointType, r.receivedValue);
        row.cells[convertedColumn] = tableValueText(r.pointType, r.convertedValue);
        if (!r.reference.isEmpty())
            row.cells[scdReferenceColumn] = r.reference;
        row.cells[qualityColumn] = qualityText(r.pointType, r.quality);
        row.cells[statusColumn] = statusText(r.status);
        row.cells[reasonColumn] = communicationDescription(row.cells.value(7), r.reason);
        row.cells[timeColumn] = r.timestamp.toString("yyyy-MM-dd HH:mm:ss.zzz");
        m_model.apply(row);
        applied = true;
    }
    return applied;
}
void MasterStationPointMatchState::countResult(const MasterStationPointMatchResult& r)
{
    if (!r.retryOfSequence)
        ++m_received;
    if (r.status != "OUT_OF_SCOPE" && m_sourceRowByMasterId.contains(r.masterPointId)
        && (!m_task.isValid() || m_taskPointIds.contains(r.masterPointId)))
        m_receivedPointIds.insert(r.masterPointId);
}
void MasterStationPointMatchState::start()
{
    if (!canStart())
        return;
    if (!m_imports->accounts()->authorize(this, "START_MASTER_STATION_ACCEPTANCE",
            QStringLiteral("开始主厂站 104 接收转 61850"), [this] { start(); }))
        return;
    m_lock = std::make_unique<QLockFile>(QDir(m_imports->projectDirectory()).filePath(".qmlimport.lock"));
    m_lock->setStaleLockTime(0);
    if (!m_lock->tryLock(0))
    {
        m_lock.reset();
        m_message = QStringLiteral("工程正在执行其他任务。");
        emit changed();
        return;
    }
    m_104Interrupted = false;
    beginTaskWrite(false);
}
void MasterStationPointMatchState::flush()
{
    if (m_writing || !m_runId)
        return;
    if (m_persistenceFailed)
        return;
    if (m_pending.isEmpty() && m_pendingEvents.isEmpty() && (m_finishState.isEmpty() || running()))
        return;
    MasterStationWrite r;
    r.runId = m_runId;
    r.operatorName = taskOperator();
    r.events = std::move(m_pendingEvents);
    m_pendingEvents.clear();
    r.results = std::move(m_pending);
    m_pending.clear();
    if (m_stopping && !running())
    {
        r.finishState = m_finishState;
        m_finishState.clear();
    }
    m_request = r;
    m_writing = true;
    const auto path = m_imports->projectDirectory();
    m_writer.setFuture(QtConcurrent::run([path, r] { return MasterStationRepository::write(path, r); }));
}
void MasterStationPointMatchState::pause()
{
    if (stopping() || !m_imports->accounts()->check())
        return;
    if (!running())
        return;
    if (paused()) {
        m_engine.resume();
        recordTaskEvent("CONTINUE", QStringLiteral("恢复接收新样本，历史暂停样本需显式单点重发。"));
    } else {
        m_engine.pause();
        recordTaskEvent("PAUSE");
    }
}
void MasterStationPointMatchState::stop()
{
    m_imports->accounts()->invalidate(this);
    if (!executing() || (m_engine.hasUnsettledUpdate() && !m_runId && !m_writing))
        return;
    m_persistenceFailed = false;
    m_stopping = true;
    if (m_finishState.isEmpty())
        m_finishState = taskFinishState();
    m_engine.stop(m_stopServices ? MasterStationPointMatchEngine::FinishReason::ChannelInterrupted
                                : MasterStationPointMatchEngine::FinishReason::UserStopped);
    flush();
    emit changed();
}
void MasterStationPointMatchState::stopServices()
{
    m_stopServices = true;
    if (m_finishState != "PERSISTENCE_FAILED")
        m_finishState = "INTERRUPTED";
    stop();
    if (!executing() || (m_engine.hasUnsettledUpdate() && !m_runId && !m_writing))
    {
        m_stopServices = false;
        m_finishState.clear();
        qobject_cast<NetworkPageState*>(m_imports->network())->finishStopServices();
    }
}
void MasterStationPointMatchState::clear()
{
    if (busy() || !m_imports->accounts()->check())
        return;
    populate();
    m_received = 0;
    m_receivedPointIds.clear();
    emit changed();
}
void MasterStationPointMatchState::filter(int type, const QString& s, bool f)
{
    const bool changedFilter = m_filterType != type || m_failuresOnly != f;
    m_filterType = type;
    m_failuresOnly = f;
    m_filter.filter(type, s, f);
    if (changedFilter)
        emit changed();
}
void MasterStationPointMatchState::setBayFilter(int id)
{
    if(m_imports->accounts()->locked())return;
    bool valid=false;for(const auto &option:bayOptions())valid|=option.toMap().value("id").toInt()==id;
    if(!valid)return;m_filter.setBay(id);emit changed();
}
int MasterStationPointMatchState::visibleRowForPoint(int masterPointId) const
{
    const auto sourceRow = m_sourceRowByMasterId.value(masterPointId, -1);
    if (sourceRow < 0)
        return -1;
    return m_filter.mapFromSource(m_model.index(sourceRow, 0)).row();
}
void MasterStationPointMatchState::selectChild(int row, int choice)
{
    if (!m_ready || busy() || m_imports->busy()
        || qobject_cast<ReportPageState*>(m_imports->report())->exporting()
        || !m_imports->accounts()->check())
        return;
    const auto item = m_model.row(m_filter.keyAt(row));
    if (!item.choiceEnabled || choice < 0 || choice >= item.choices.size() || choice == item.choice)
        return;
    const int masterPointId = item.key.toInt();
    const int memberId = item.choices[choice].toMap().value("id").toInt();
    if (masterPointId <= 0 || memberId < 0)
        return;
    m_lock = std::make_unique<QLockFile>(QDir(m_imports->projectDirectory()).filePath(".qmlimport.lock"));
    m_lock->setStaleLockTime(0);
    if (!m_lock->tryLock(0)) {
        m_lock.reset();
        m_message = QStringLiteral("工程正在执行其他任务。");
        emit changed();
        return;
    }
    m_bindingWriting = true;
    const auto directory = m_imports->projectDirectory();
    m_bindingWriter.setFuture(QtConcurrent::run([directory, masterPointId, memberId] {
        return MasterStationRepository::selectChild(directory, masterPointId, memberId);
    }));
    emit changed();
}
