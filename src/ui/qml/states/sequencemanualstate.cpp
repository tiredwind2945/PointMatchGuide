#include "sequencemanualstate.h"
#include "importpagestate.h"
#include "networkpagestate.h"
#include "qmlpointmatchtransport.h"
#include "reportpagestate.h"
#include "pointmatch/sequenceforwarding/core/sequenceforwardingmapping.h"
#include "pointmatch/common/core/projectmode.h"
#include "projectdata/matching/gatewaynetworkpolicy.h"
#include "logging/logcategories.h"
#include <QtConcurrentRun>
#include <QDir>
#include <cmath>
#include <algorithm>
namespace
{
const QStringList headers = { "主站点号", "主站点名", "RCD点号", "RCD点名", "下次发送值", "本地模型状态",
    "已发送值", "子信号", "IED", "映射状态", "问题说明", "61850 Reference", "时间" };
QString mappingStatusText(int pointType, const RcdPointRecord& rcd, const PointMappingRecord& mapping,
    const SequenceForwardingMapping::ScdIndex& scd)
{
    // Association is independent of point order, communication readiness and batch results.
    if (rcd.id <= 0)
        return QStringLiteral("未关联 RCD");
    if (mapping.mappingStatus == QLatin1String("CONFLICT"))
        return QStringLiteral("映射冲突/信息不完整");
    const auto gate = gatewayNetworkTarget(rcd.reference);
    if (gate.isValid())
    {
        if (mapping.id <= 0)
            return QStringLiteral("未建立映射");
        if (pointType != PointType::YX || rcd.pointType != PointType::YX)
            return QStringLiteral("类型不匹配");
        return QStringLiteral("通信控制 → %1 %2网").arg(gate.iedName, gate.networkLeg);
    }
    const bool usesChild = SequenceForwardingMapping::usesMergedChild(rcd, scd);
    if (usesChild && !scd.find(rcd.selectedMergedReference))
        return QStringLiteral("未关联 SCD");
    if (mapping.mappingStatus == QLatin1String("MANUAL")
        && (mapping.id <= 0 || mapping.scdPointId <= 0))
        return QStringLiteral("映射冲突/信息不完整");
    if (mapping.id <= 0 || mapping.scdPointId <= 0)
        return QStringLiteral("未关联 SCD");
    if (mapping.scdReference.isEmpty())
        return QStringLiteral("映射冲突/信息不完整");
    const auto target = scd.find(mapping.scdReference);
    if (!target)
        return QStringLiteral("未关联 SCD");
    if (rcd.pointType != pointType || mapping.scdPointType != pointType
        || target->pointType != pointType)
        return QStringLiteral("类型不匹配");
    return usesChild ? QStringLiteral("合成信号 → 子信号") : QStringLiteral("RCD → SCD 已关联");
}
QString readinessText(PointMatchReadiness r, const SequenceForwardingItem &item)
{
    if (r == PointMatchReadiness::Ready) return {};
    const auto gate = gatewayNetworkTarget(item.scdReference);
    const auto ied = gate.isValid() ? gate.iedName : item.iedName;
    const auto target = ied.isEmpty() ? QString() : QStringLiteral("（%1%2）").arg(ied,
        gate.isValid() && !gate.networkLeg.isEmpty() ? QStringLiteral(" · %1 网").arg(gate.networkLeg) : QString());
    switch (r)
    {
    case PointMatchReadiness::ServerStopped:
        return QStringLiteral("IEC 61850 Server 未启动");
    case PointMatchReadiness::ClientDisconnected:
        return QStringLiteral("当前没有 61850 客户端接入，无法向目标 IED 发送") + target;
    case PointMatchReadiness::IedDisconnected:
        return QStringLiteral("目标 IED 未连接") + target;
    case PointMatchReadiness::ReferenceUnavailable:
        return QStringLiteral("Reference 不可用");
    case PointMatchReadiness::PointStopped:
        return QStringLiteral("目标点位未运行");
    case PointMatchReadiness::TypeMismatch:
        return QStringLiteral("类型不匹配");
    case PointMatchReadiness::Ready:
        return { };
    }
    return { };
}
SequenceForwardingResultRecord record(const SequenceForwardingItem& p, int run, int queue)
{
    SequenceForwardingResultRecord r;
    r.runId = run;
    r.projectId = 1;
    r.queueIndex = queue;
    r.mappingId = p.mappingId;
    r.rcdPointId = p.rcdPointId;
    r.scdPointId = p.scdPointId;
    r.orderIndex = p.orderIndex;
    r.pointNo = p.pointNo;
    r.pointType = p.pointType;
    r.pointName = p.pointName;
    r.rcdReference = p.rcdReference;
    r.scdReference = p.scdReference;
    r.iedName = p.iedName;
    r.status = "PENDING";
    return r;
}
}
SequenceManualState::SequenceManualState(ImportPageState* imports, PointMatchTransport* transport)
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
    m_model.setStatusPresentation(PointMatchTableModel::StatusPresentation::ModelUpdate, 5, 10);
    m_filter.setSourceModel(&m_model);
    m_filter.setSearchColumns({ 1, 3, 7, 8, 11 });
    m_filter.filter(PointType::YX, "", false);
    connect(imports, &ImportPageState::projectChanged, this, &SequenceManualState::reload);
    connect(imports->accounts(), &AccountState::changed, this, &SequenceManualState::changed);
    connect(&m_reader, &QFutureWatcher<SequenceManualSnapshot>::finished, this,
        [this]
        {
            m_loading = false;
            if (m_readGeneration != m_generation)
            {
                reload();
                return;
            }
            m_snapshot = m_reader.result();
            m_message = m_snapshot.error;
            m_ready = m_snapshot.error.isEmpty();
            if (m_ready)
            {
                m_config = m_snapshot.config;
                m_config.transferMode = SequenceForwardingTransferMode::Manual;
                populate();
            }
            emit changed();
        });
    connect(&m_writer, &QFutureWatcher<SequenceManualCompletion>::finished, this,
        &SequenceManualState::completeWrite);
    m_readinessTimer.setSingleShot(true);
    m_readinessTimer.setInterval(100);
    connect(&m_readinessTimer, &QTimer::timeout, this,
        [this]
        {
            for (int id : m_rowsByRcd.keys())
                updateRow(id);
            emit changed();
        });
    connect(m_transport, &PointMatchTransport::channelStateChanged, this,
        [this]
        {
            checkBatchConnections();
            if (!m_readinessTimer.isActive())
                m_readinessTimer.start();
            emit changed();
        });
    connect(&m_engine, &SequenceForwardingEngine::pointBlocked, this,
        [this](int, int, const auto&, auto) { m_engine.stop(); });
    connect(&m_engine, &SequenceForwardingEngine::unsettledUpdateFinished, this,
        [this](quint64 request, PointMatchTransport::UpdateResult result) {
            qCWarning(PointMatchGuide::Logging::pointMatchCategory).noquote()
                << "sequence.late_update" << "request_id=" << request << "result=" << int(result);
            if (!active() && !m_writing) m_lock.reset();
            m_message = QStringLiteral("在途更新终态已返回，原未知记录保留；核对现场后可重新开始。");
            emit changed();
        });
    connect(&m_engine, &SequenceForwardingEngine::attemptRecorded, this,
        [this](auto a)
        {
            a.runId = m_runId;
            a.queueIndex = m_queue.value(a.rcdPointId);
            a.attemptNo += m_attemptNumbers.value(a.rcdPointId);
            m_currentAttempts.append(a);
        });
    connect(&m_engine, &SequenceForwardingEngine::pointFinished, this,
        [this](const auto& r)
        {
            if (r.status == "UNKNOWN") {
                if (m_endState.isEmpty()) m_endState = "INTERRUPTED";
                qCWarning(PointMatchGuide::Logging::pointMatchCategory).noquote()
                    << "sequence.point" << "run_id=" << m_runId << "rcd_id=" << r.item.rcdPointId
                    << "status=" << r.status << "reason=" << r.reason;
            }
            m_currentResult = record(r.item, m_runId, m_queue.value(r.item.rcdPointId));
            m_currentResult.status = r.status;
            m_currentResult.sentValue = r.sentValue;
            m_currentResult.reason = r.reason;
            m_currentResult.finishedAt = r.finishedAt;
        });
    connect(&m_engine, &SequenceForwardingEngine::finished, this,
        [this](int, int, int, int, auto)
        {
            SequenceManualWrite r;
            r.kind = SequenceManualWrite::Save;
            r.runId = m_runId;
            r.result = m_currentResult;
            r.attempts = m_currentAttempts;
            write(r);
        });
}
SequenceManualState::~SequenceManualState()
{
    // Disconnect completion callbacks before synchronously draining the final operation.
    disconnect(&m_engine, nullptr, this, nullptr);
    m_engine.stop();
    m_reader.waitForFinished();
    m_writer.waitForFinished();
    if (m_writer.future().resultCount() > 0 && m_request.kind == SequenceManualWrite::Begin
        && m_writer.result().error.isEmpty())
        m_runId = m_writer.result().runId;
    if (!m_currentAttempts.isEmpty() && m_request.kind != SequenceManualWrite::Save)
    {
        SequenceManualWrite r;
        r.kind = SequenceManualWrite::Save;
        r.runId = m_runId;
        r.result = m_currentResult;
        r.attempts = m_currentAttempts;
        SequenceManualRepository::write(m_imports->projectDirectory(), r);
    }
    if (m_runId)
    {
        SequenceManualWrite r;
        r.kind = SequenceManualWrite::Finish;
        r.runId = m_runId;
        r.finishState = "INTERRUPTED";
        SequenceManualRepository::write(m_imports->projectDirectory(), r);
    }
}
bool SequenceManualState::supported() const
{
    return m_imports->projectModeId() == QLatin1String(ProjectMode::kSequenceForwarding);
}
SequenceForwardingConfig SequenceManualState::executionConfig() const
{
    auto config = m_config;
    config.transferMode = SequenceForwardingTransferMode::Manual;
    config.sendIntervalMs = 0;
    config.retryCount = 0;
    return config;
}
bool SequenceManualState::canStart() const
{
    if (!supported() || !m_ready || busy() || m_imports->busy()
        || qobject_cast<NetworkPageState*>(m_imports->network())->busy()
        || qobject_cast<NetworkPageState*>(m_imports->network())->stoppingServices()
        || !qobject_cast<NetworkPageState*>(m_imports->network())->preview().isEmpty()
        || !m_imports->accounts()->canOperate() || m_imports->accounts()->locked() || !m_transport->is61850ServerRunning()
        || qobject_cast<ReportPageState*>(m_imports->report())->exporting())
        return false;
    for (const auto& r : m_model.rows())
        if (r.status != "UNAVAILABLE" && m_rowsByRcd.contains(r.key.section(':', 1).toInt()))
            return true;
    return false;
}
bool SequenceManualState::hasData() const
{
    if (!supported() || !m_ready) return false;
    for (auto it = m_rowsByRcd.cbegin(); it != m_rowsByRcd.cend(); ++it) {
        const auto point = m_points.value(it.key());
        if (SequenceForwardingPolicy::executabilityCode(point.pointType, point, effective(point.id)).isEmpty())
            return true;
    }
    return false;
}
QString SequenceManualState::startHint() const
{
    if (!supported()) return QStringLiteral("请先打开有效的顺序转发工程。");
    if (m_loading) return QStringLiteral("正在加载点表…");
    if (!m_ready) return QStringLiteral("请先导入点表并检查关联。");
    if (!m_imports->accounts()->canOperate()) return QStringLiteral("当前账号没有操作权限。");
    if (m_imports->accounts()->locked()) return QStringLiteral("正在处理账号授权，请等待完成。");
    if (m_engine.hasUnsettledUpdate()) return QStringLiteral("上轮 61850 更新结果尚未返回，请等待协议收尾并核对现场状态。");
    if (busy() || m_imports->busy() || qobject_cast<ReportPageState*>(m_imports->report())->exporting())
        return QStringLiteral("请先结束当前任务并完成记录保存。");
    const auto* network = qobject_cast<NetworkPageState*>(m_imports->network());
    if (network->stoppingServices()) return QStringLiteral("正在停止通信服务，请等待结束后重新建立通道。");
    if (network->busy() || !network->preview().isEmpty()) return QStringLiteral("请先完成当前通道操作或网络方案确认。");
    if (!m_transport->is61850ServerRunning())
        return QStringLiteral("通信未就绪：61850 服务未启动。请在“通道建立”页面启动服务。");
    if (!canStart()) return QStringLiteral("没有可执行的点位，请检查 RCD、主站点表及映射。");
    if (!m_transport->hasRequiredReportReceivers())
        return QStringLiteral("61850 接收方尚未接入；可先开始手动批次，发送时检查目标连接。");
    return QStringLiteral("开始遥信、遥测共用的手动批次，再双击主站点名逐点发送。");
}

QString SequenceManualState::counts() const
{
    const auto updates = updateCounts();
    return QStringLiteral("%1总点数 %2 点 · 本批次模型更新 成功 %3 点 · 失败 %4 点")
        .arg(m_pointType == PointType::YX ? QStringLiteral("遥信") : QStringLiteral("遥测"))
        .arg(pointCount())
        .arg(updates.first)
        .arg(updates.second);
}
int SequenceManualState::pointCount() const
{
    return std::count_if(m_snapshot.master.cbegin(), m_snapshot.master.cend(),
        [this](const auto& point) { return point.pointType == m_pointType; });
}
QPair<int, int> SequenceManualState::updateCounts() const
{
    if (m_displayCleared)
        return { 0, 0 };
    // Attempts append only after their audit transaction succeeds. Coverage and report
    // terminal states must not replace the latest acknowledged model update.
    QSet<int> currentTargets;
    for (const auto& result : m_results)
        if (result.scdReference == item(result.rcdPointId).scdReference)
            currentTargets.insert(result.rcdPointId);
    QHash<int, bool> latest;
    for (const auto& attempt : m_attempts)
        if (currentTargets.contains(attempt.rcdPointId)
            && m_points.value(attempt.rcdPointId).pointType == m_pointType)
            latest.insert(attempt.rcdPointId, attempt.success);
    for (const auto& result : m_results)
        if (result.status == QLatin1String("UNKNOWN"))
            latest.remove(result.rcdPointId);
    QPair<int, int> counts { 0, 0 };
    for (bool success : latest)
        success ? ++counts.first : ++counts.second;
    return counts;
}
int SequenceManualState::succeededCount() const
{
    return updateCounts().first;
}
int SequenceManualState::failedCount() const
{
    return updateCounts().second;
}
int SequenceManualState::exceptionCount() const
{
    return std::count_if(m_model.rows().cbegin(), m_model.rows().cend(),
        [this](const auto& row)
        { return row.type == m_pointType && PointMatchTableFilter::isException(row); });
}
PointMappingRecord SequenceManualState::effective(int id) const
{
    return SequenceForwardingMapping::effectiveMapping(
        m_points.value(id), m_mappings.value(id), m_scdIndex);
}
SequenceForwardingItem SequenceManualState::item(int id) const
{
    const auto p = m_points.value(id);
    const auto m = effective(id);
    const auto gate = gatewayNetworkTarget(p.reference);
    SequenceForwardingItem i;
    i.rcdPointId = id;
    i.mappingId = SequenceForwardingMapping::usesMergedChild(p, m_scdIndex) ? 0 : m.id;
    i.scdPointId = gate.isValid() ? 0 : m.scdPointId;
    i.orderIndex = p.orderIndex;
    i.pointNo = p.pointNo;
    i.pointType = p.pointType;
    i.pointName = p.name;
    i.rcdReference = p.reference;
    i.scdReference = gate.isValid() ? p.reference : m.scdReference;
    i.iedName = gate.isValid() ? gate.iedName : m.iedName;
    return i;
}
void SequenceManualState::populate()
{
    m_scdIndex = SequenceForwardingMapping::ScdIndex(m_snapshot.scd);
    m_points.clear();
    m_mappings.clear();
    m_rowsByRcd.clear();
    m_values.clear();
    m_blocked.clear();
    for (const auto& p : m_snapshot.points)
    {
        m_points.insert(p.id, p);
        if (p.pointType == PointType::YC)
        {
            double v;
            if (SequenceForwardingPolicy::initialManualYcValue(p.pointNo, offset(), v))
                m_values[p.id] = v;
        }
    }
    for (const auto& m : m_snapshot.mappings)
    {
        if (m_mappings.contains(m.rcdPointId))
        {
            auto conflict = m_mappings.value(m.rcdPointId);
            conflict.mappingStatus = "CONFLICT";
            m_mappings[m.rcdPointId] = conflict;
        }
        else
            m_mappings.insert(m.rcdPointId, m);
    }
    QHash<int, MasterPointRecord> master;
    for (const auto& p : m_snapshot.master)
        master.insert(p.id, p);
    QHash<int, QVariantList> childChoices;
    QHash<int, int> selectedChoices;
    for (const auto& member : m_snapshot.members)
    {
        auto& choices = childChoices[member.rcdPointId];
        choices.append(QVariantMap { { "text",
                                        !member.description.trimmed().isEmpty() ? member.description
                                            : !member.alias.trimmed().isEmpty() ? member.alias
                                                                                : member.reference },
            { "id", member.id }, { "reference", member.reference } });
        if (member.selected)
            selectedChoices.insert(member.rcdPointId, choices.size() - 1);
    }
    QVector<PointMatchTableRow> rows;
    for (int type : { PointType::YX, PointType::YC })
        for (const auto& spec : SequenceForwardingPolicy::buildTaskRows(
                 type, m_snapshot.points, m_snapshot.master, m_snapshot.mappings))
        {
            const auto p = m_points.value(spec.rcdPointId);
            const auto mp = master.value(spec.masterPointId);
            const auto m = effective(p.id);
            const auto code = p.id ? SequenceForwardingPolicy::executabilityCode(type, p, m)
                                   : QString("RCD_POINT_MISSING");
            PointMatchTableRow row;
            row.key = QString::number(spec.masterPointId) + ":" + QString::number(p.id);
            row.type = type;
            row.status = code.isEmpty() ? "PENDING" : "UNAVAILABLE";
            row.availability = code.isEmpty() ? "READY" : "BLOCKED";
            row.availabilityReason = SequenceForwardingPolicy::executabilityReason(code);
            row.choiceEnabled = p.id && !m_scdIndex.find(p.reference);
            row.choices = childChoices.value(p.id);
            row.choice = selectedChoices.value(p.id, -1);
            row.cells = {
                QString::number(qint64(mp.masterPointNo)
                    - (type == PointType::YX ? m_snapshot.offsets.yxOffset : m_snapshot.offsets.ycOffset)),
                mp.name, p.id ? QString::number(p.pointNo) : QStringLiteral("—"), p.name, "",
                code.isEmpty() ? QStringLiteral("可执行") : QStringLiteral("不可执行"), "",
                row.choice >= 0 ? row.choices[row.choice].toMap().value("text").toString()
                    : row.choices.isEmpty() ? QStringLiteral("无子信号") : QStringLiteral("未选择"),
                m.iedName, mappingStatusText(type, p, m, m_scdIndex),
                SequenceForwardingPolicy::executabilityReason(code), m.scdReference, ""
            };
            rows.append(row);
            if (p.id)
                m_rowsByRcd[p.id].append(row.key);
        }
    m_model.load(headers, rows);
    if (m_protocol)
    {
        QVector<PointMappingRecord> refs;
        for (auto it = m_points.cbegin(); it != m_points.cend(); ++it)
            refs.append(effective(it.key()));
        m_protocol->setPoints(refs);
    }
    for (auto it = m_rowsByRcd.cbegin(); it != m_rowsByRcd.cend(); ++it)
        updateRow(it.key());
}
void SequenceManualState::updateRow(int id)
{
    const auto p = m_points.value(id);
    const auto m = effective(id);
    const auto code = SequenceForwardingPolicy::executabilityCode(p.pointType, p, m);
    const auto current = item(id);
    for (const auto& key : m_rowsByRcd.value(id))
    {
        auto row = m_model.row(key);
        row.availability = code.isEmpty() ? "READY" : "BLOCKED";
        row.availabilityReason = SequenceForwardingPolicy::executabilityReason(code);
        row.cells[8] = current.iedName;
        row.cells[9] = mappingStatusText(row.type, p, m, m_scdIndex);
        row.cells[11] = current.scdReference;
        row.cells[4] = p.pointType == PointType::YC
            ? SequenceForwardingPolicy::formatYcValue(m_values.value(id).toDouble())
            : m_values.contains(id)
            ? m_values.value(id).toBool() ? QStringLiteral("合") : QStringLiteral("分")
            : QStringLiteral("双击后读取反值");
        if (!code.isEmpty())
        {
            row.status = "UNAVAILABLE";
            row.cells[5] = QStringLiteral("不可执行");
            row.cells[10] = SequenceForwardingPolicy::executabilityReason(code);
        }
        else
        {
            if (row.status == "UNAVAILABLE")
            {
                row.status = "PENDING";
                row.cells[5] = QStringLiteral("可执行");
                row.cells[10].clear();
            }
            const auto progress = active() ? m_batchAcceptance.value(id)
                : m_snapshot.acceptance.value(id).value(current.scdReference);
            if (!m_displayCleared && progress.isAccepted(p.pointType) && row.status != "FAILED" && row.status != "PARTIAL"
                && row.status != "UNKNOWN")
            {
                row.status = "ACCEPTED";
                row.cells[5] = QStringLiteral("已验收（本地值覆盖）");
            }
            if (m_blocked.contains(id))
            {
                const auto readiness = m_engine.pointReadiness(current.scdReference, p.pointType);
                row.cells[10] = readinessText(readiness, current);
                if (readiness == PointMatchReadiness::Ready)
                    m_blocked.remove(id);
            }
            const auto readiness = m_engine.pointReadiness(current.scdReference, p.pointType);
            // Global connection failures stay in the page status; mark a point
            // when its own target is unavailable or a send exposed the blocker.
            if (readiness != PointMatchReadiness::Ready
                && (m_blocked.contains(id) || (m_transport->is61850ServerRunning()
                    && m_transport->hasRequiredReportReceivers())))
            {
                row.availability = "WAITING";
                row.availabilityReason = readinessText(readiness, current);
            }
        }
        row.choice = -1;
        for (int c = 0; c < row.choices.size(); ++c)
            if (row.choices[c].toMap().value("reference").toString() == p.selectedMergedReference)
            {
                row.choice = c;
                row.cells[7] = row.choices[c].toMap().value("text").toString();
            }
        m_model.apply(row);
    }
}
void SequenceManualState::reload()
{
    if (active() || sending())
        return;
    m_displayCleared = false;
    ++m_generation;
    m_ready = false;
    m_imports->accounts()->invalidate(this);
    if (m_loading)
        return;
    m_snapshot = { };
    m_scdIndex = { };
    m_model.load(headers, { });
    m_results.clear();
    m_attempts.clear();
    m_queue.clear();
    if (!supported())
    {
        emit changed();
        return;
    }
    m_loading = true;
    m_readGeneration = m_generation;
    const auto path = m_imports->projectDirectory();
    m_reader.setFuture(QtConcurrent::run([path] { return SequenceManualRepository::read(path); }));
    emit changed();
}
void SequenceManualState::write(SequenceManualWrite r)
{
    Q_ASSERT(!m_writing);
    m_request = std::move(r);
    m_writing = true;
    const auto path = m_imports->projectDirectory();
    const auto copy = m_request;
    m_writer.setFuture(
        QtConcurrent::run([path, copy] { return SequenceManualRepository::write(path, copy); }));
    emit changed();
}
void SequenceManualState::completeWrite()
{
    m_writing = false;
    const auto out = m_writer.result();
    const auto request = m_request;
    if (!out.error.isEmpty())
    {
        m_message = out.error;
        if (request.kind == SequenceManualWrite::Finish)
        {
            emit changed();
            return;
        }
        if (request.kind == SequenceManualWrite::Begin)
        {
            m_lock.reset();
        }
        else if (active())
        {
            m_endState = "PERSISTENCE_FAILED";
            closeRun(m_endState);
            return;
        }
    }
    else
        switch (request.kind)
        {
        case SequenceManualWrite::Begin:
            m_runId = out.runId;
            m_displayCleared = false;
            m_results.clear();
            m_attempts.clear();
            m_queue.clear();
            m_attemptNumbers.clear();
            m_batchAcceptance.clear();
            for (int n = 0; n < request.items.size(); ++n)
            {
                const auto& i = request.items[n];
                m_queue[i.rcdPointId] = n + 1;
                m_results.append(record(i, m_runId, n + 1));
            }
            for (const auto& r : m_model.rows())
            {
                auto row = r;
                if (row.status != "UNAVAILABLE")
                {
                    row.status = "PENDING";
                    row.cells[5] = QStringLiteral("本批次待转发");
                    row.cells[6].clear();
                    row.cells[10].clear();
                    row.cells[12].clear();
                    m_model.apply(row);
                }
            }
            m_message = QStringLiteral("手动批次已开始，双击主站点名单点发送。");
            break;
        case SequenceManualWrite::Mark:
            if (m_endState.isEmpty())
            {
                dispatch();
                return;
            }
            break;
        case SequenceManualWrite::Save:
        {
            const auto& r = request.result;
            for (auto& existing : m_results)
                if (existing.rcdPointId == r.rcdPointId)
                    existing = r;
            for (const auto& a : request.attempts)
            {
                m_attempts.append(a);
                m_attemptNumbers[a.rcdPointId] = qMax(m_attemptNumbers.value(a.rcdPointId), a.attemptNo);
                if (a.success)
                {
                    m_batchAcceptance[a.rcdPointId].recordSuccessfulAttempt(a.action, a.value);
                    m_snapshot.acceptance[a.rcdPointId][r.scdReference].recordSuccessfulAttempt(a.action, a.value);
                }
            }
            if (r.status == "COMPLETED" && r.pointType == PointType::YC)
            {
                double next;
                if (SequenceForwardingPolicy::nextManualYcValue(
                        m_currentItem.testValue.toDouble(), offset(), next))
                    m_values[r.rcdPointId] = next;
            }
            for (const auto& key : m_rowsByRcd.value(r.rcdPointId))
            {
                auto row = m_model.row(key);
                row.status = r.status;
                row.cells[5] = SequenceForwardingPolicy::resultStatusText(r.status);
                row.cells[6] = r.sentValue;
                row.cells[10] = r.reason;
                row.cells[12] = r.finishedAt.toString("yyyy-MM-dd HH:mm:ss.zzz");
                m_model.apply(row);
            }
            updateRow(r.rcdPointId);
            m_message = QStringLiteral("%1：%2 %3")
                            .arg(r.pointName, SequenceForwardingPolicy::resultStatusText(r.status), r.reason);
            m_currentAttempts.clear();
            break;
        }
        case SequenceManualWrite::Config:
            m_config = request.config;
            for (const auto& p : m_points)
                if (p.pointType == PointType::YC)
                {
                    double v;
                    if (SequenceForwardingPolicy::initialManualYcValue(p.pointNo, offset(), v))
                        m_values[p.id] = v;
                    updateRow(p.id);
                }
            break;
        case SequenceManualWrite::Select:
        {
            auto p = m_points.value(request.rcdPointId);
            const auto previousReference = item(p.id).scdReference;
            for (const auto& m : m_snapshot.members)
                if (m.id == request.memberId)
                    p.selectedMergedReference = m.reference;
            m_points[p.id] = p;
            if (item(p.id).scdReference != previousReference)
            {
                // A displayed update belongs to its original target; keep it in the
                // historical run, but do not present it as the new child's result.
                for (const auto& key : m_rowsByRcd.value(p.id))
                {
                    auto row = m_model.row(key);
                    row.status = "PENDING";
                    row.cells[5] = QStringLiteral("可执行");
                    row.cells[6].clear();
                    row.cells[10].clear();
                    row.cells[12].clear();
                    m_model.apply(row);
                }
                m_values.remove(p.id);
                if (p.pointType == PointType::YC)
                {
                    double value;
                    if (SequenceForwardingPolicy::initialManualYcValue(p.pointNo, offset(), value))
                        m_values[p.id] = value;
                }
            }
            if (m_protocol)
            {
                QVector<PointMappingRecord> refs;
                for (auto it = m_points.cbegin(); it != m_points.cend(); ++it)
                    refs.append(effective(it.key()));
                m_protocol->setPoints(refs);
            }
            updateRow(p.id);
            break;
        }
        case SequenceManualWrite::Finish:
            m_results = out.results;
            for (const auto& r : m_results)
                for (const auto& key : m_rowsByRcd.value(r.rcdPointId))
                {
                    auto row = m_model.row(key);
                    row.status = r.status;
                    row.cells[5] = SequenceForwardingPolicy::resultStatusText(r.status);
                    row.cells[6] = r.sentValue;
                    row.cells[10] = r.reason;
                    row.cells[12] = r.finishedAt.toString("yyyy-MM-dd HH:mm:ss.zzz");
                    m_model.apply(row);
                }
            m_runId = 0;
            m_endState.clear();
            if (!m_engine.hasUnsettledUpdate()) m_lock.reset();
            m_confirmation.clear();
            for (auto it = m_rowsByRcd.cbegin(); it != m_rowsByRcd.cend(); ++it)
                updateRow(it.key());
            m_message = m_engine.hasUnsettledUpdate()
                ? QStringLiteral("手动批次已中断，在途更新结果未知；请核对现场并等待协议收尾。")
                : request.finishState == "PERSISTENCE_FAILED"
                ? QStringLiteral(
                      "记录保存失败，批次已停止；未可靠保存的在途结果标记为未知，请核对实际模型状态。")
                : request.finishState == "INTERRUPTED" ? (m_interruptReason.isEmpty()
                    ? QStringLiteral("手动批次已中断，记录已保存。")
                    : m_interruptReason + QStringLiteral(" 记录已保存。"))
                                                       : QStringLiteral("手动批次已结束，记录已保存。");
            emit resultsSaved();
            break;
        }
    if (!m_endState.isEmpty() && active() && !sending())
    {
        closeRun(m_endState);
        return;
    }
    if ((request.kind == SequenceManualWrite::Select || request.kind == SequenceManualWrite::Config)
        && !active())
        m_lock.reset();
    if (m_stopServices && (!busy() || (m_engine.hasUnsettledUpdate() && !active() && !m_writing)))
    {
        m_stopServices = false;
        qobject_cast<NetworkPageState*>(m_imports->network())->finishStopServices();
    }
    emit changed();
}
void SequenceManualState::start()
{
    if (!canStart()) {
        m_message = startHint();
        emit changed();
        return;
    }
    if (!m_imports->accounts()->authorize(this, "START_SEQUENCE_FORWARDING",
            QStringLiteral("开始遥信/遥测手动转发批次"), [this] { start(); }))
        return;
    if (!std::isfinite(offset()))
    {
        m_message = QStringLiteral("遥测偏移量无效。");
        emit changed();
        return;
    }
    m_lock = std::make_unique<QLockFile>(QDir(m_imports->projectDirectory()).filePath(".qmlimport.lock"));
    m_lock->setStaleLockTime(0);
    if (!m_lock->tryLock(0))
    {
        m_lock.reset();
        m_message = QStringLiteral("工程正在执行其他任务。");
        emit changed();
        return;
    }
    SequenceManualWrite r;
    r.kind = SequenceManualWrite::Begin;
    r.config = m_config;
    r.operatorName = m_imports->accounts()->identity().username;
    if (r.operatorName.isEmpty())
        r.operatorName = QStringLiteral("本地操作员");
    QSet<int> included;
    for (const auto& row : m_model.rows())
    {
        const int id = row.key.section(':', 1).toInt();
        if (id && row.status != "UNAVAILABLE" && !included.contains(id))
        {
            r.items.append(item(id));
            included.insert(id);
        }
    }
    std::sort(r.items.begin(), r.items.end(),
        [](const auto& a, const auto& b)
        {
            return a.pointType != b.pointType  ? a.pointType < b.pointType
                : a.orderIndex != b.orderIndex ? a.orderIndex < b.orderIndex
                                               : a.rcdPointId < b.rcdPointId;
        });
    for (int type : { PointType::YX, PointType::YC })
    {
        QVector<SequenceForwardingItem> items;
        for (const auto& i : r.items)
            if (i.pointType == type)
                items.append(i);
        if (!items.isEmpty() && !SequenceForwardingPolicy::isOrderValid(items))
        {
            m_lock.reset();
            m_message = QStringLiteral("RCD 同类型顺序无效。");
            emit changed();
            return;
        }
    }
    m_confirmation.clear();
    m_endState.clear();
    m_interruptReason.clear();
    m_connectionItems = r.items;
    m_observedIeds.clear();
    m_observedSessions.clear();
    m_observedReceiver = m_transport->hasRequiredReportReceivers();
    for (const auto &point : m_connectionItems)
        if (!point.isGatewayNetworkAction() && !point.iedName.isEmpty()
            && m_transport->is61850PointChannelReady(point.scdReference, point.pointType))
            m_observedIeds.insert(point.iedName, {point.scdReference, point.pointType});
    QSet<QString> participatingIeds;
    for (const auto &point : m_connectionItems)
        if (!point.iedName.isEmpty()) participatingIeds.insert(point.iedName);
    for (const auto &value : m_transport->mmsSessionSnapshot()) {
        const auto session = value.toMap();
        const auto id = session.value("id").toString(), ied = session.value("ied").toString();
        if (!id.isEmpty() && participatingIeds.contains(ied))
            m_observedSessions.insert(id, {ied, session.value("leg").toString()});
    }
    write(r);
}
void SequenceManualState::send(int row, int column)
{
    if (column != 1 || !active() || sending() || !m_confirmation.isEmpty() || !m_endState.isEmpty()
        || !m_imports->accounts()->check())
        return;
    const auto presentation = m_model.row(m_filter.keyAt(row));
    const int id = presentation.key.section(':', 1).toInt();
    if (!m_queue.contains(id))
    {
        m_message = QStringLiteral("此点不可转发：") + presentation.cells.value(10);
        emit changed();
        return;
    }
    m_currentItem = item(id);
    const auto readiness = m_engine.pointReadiness(m_currentItem.scdReference, m_currentItem.pointType);
    if (readiness != PointMatchReadiness::Ready)
    {
        m_blocked.insert(id);
        updateRow(id);
        m_message = QStringLiteral("%1 · RCD %2 · %3：%4")
                        .arg(presentation.cells.value(1))
                        .arg(m_currentItem.pointNo)
                        .arg(m_currentItem.scdReference, readinessText(readiness, m_currentItem));
        emit changed();
        return;
    }
    if (m_currentItem.pointType == PointType::YX)
    {
        bool current;
        if (!m_engine.readCurrentYxValue(m_currentItem.scdReference, current))
        {
            m_message = QStringLiteral("读取实时遥信值失败，未发送。");
            emit changed();
            return;
        }
        m_currentItem.initialValue = current;
        m_currentItem.testValue = !current;
        m_values[id] = !current;
    }
    else
    {
        double value;
        if (!SequenceForwardingPolicy::manualYcValue(m_values.value(id), value))
        {
            m_message = QStringLiteral("下次遥测值无效，未发送。");
            emit changed();
            return;
        }
        m_currentItem.testValue = value;
    }
    if (!m_engine.canStart({ m_currentItem }, executionConfig()))
    {
        const auto reason = readinessText(m_engine.pointReadiness(m_currentItem.scdReference, m_currentItem.pointType), m_currentItem);
        m_message = reason.isEmpty() ? QStringLiteral("单点前置条件不满足，未发送。") : reason + QStringLiteral("，未发送。");
        emit changed();
        return;
    }
    m_currentAttempts.clear();
    m_currentResult = record(m_currentItem, m_runId, m_queue.value(id));
    SequenceManualWrite r;
    r.kind = SequenceManualWrite::Mark;
    r.runId = m_runId;
    r.queueIndex = m_queue.value(id);
    write(r);
}
void SequenceManualState::dispatch()
{
    if (!m_engine.start({ m_currentItem }, executionConfig()))
    {
        m_currentResult.status = "FAILED";
        const auto reason = readinessText(m_engine.pointReadiness(m_currentItem.scdReference, m_currentItem.pointType), m_currentItem);
        m_currentResult.reason = reason.isEmpty() ? QStringLiteral("派发前通信状态变化，未提交写入") : reason + QStringLiteral("，未发送。");
        m_currentResult.finishedAt = QDateTime::currentDateTime();
        SequenceManualWrite r;
        r.kind = SequenceManualWrite::Save;
        r.runId = m_runId;
        r.result = m_currentResult;
        write(r);
    }
    else
    {
        for (const auto& key : m_rowsByRcd.value(m_currentItem.rcdPointId))
        {
            auto row = m_model.row(key);
            row.status = "IN_PROGRESS";
            row.cells[5] = QStringLiteral("发送中");
            m_model.apply(row);
        }
        emit changed();
    }
}
void SequenceManualState::selectChild(int row, int choice)
{
    if (active())
    {
        m_message = QStringLiteral("当前手动批次已冻结子信号，请结束批次后再修改。");
        emit changed();
        return;
    }
    if (!m_ready || m_loading || m_imports->busy()
        || qobject_cast<ReportPageState*>(m_imports->report())->exporting() || sending()
        || !m_confirmation.isEmpty() || !m_imports->accounts()->check())
        return;
    const auto p = m_model.row(m_filter.keyAt(row));
    if (!p.choiceEnabled || choice < 0 || choice >= p.choices.size() || choice == p.choice)
        return;
    const int id = p.key.section(':', 1).toInt();
    SequenceManualWrite r;
    r.kind = SequenceManualWrite::Select;
    r.rcdPointId = id;
    r.memberId = p.choices[choice].toMap().value("id").toInt();
    m_lock = std::make_unique<QLockFile>(QDir(m_imports->projectDirectory()).filePath(".qmlimport.lock"));
    m_lock->setStaleLockTime(0);
    if (!m_lock->tryLock(0))
    {
        m_lock.reset();
        m_message = QStringLiteral("工程正在执行其他任务。");
        emit changed();
        return;
    }
    write(r);
}
void SequenceManualState::setOffset(double value)
{
    if (!m_ready || busy() || m_imports->busy() || !m_imports->accounts()->check() || !std::isfinite(value)
        || std::abs(value) > 1e30)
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
    SequenceManualWrite r;
    r.kind = SequenceManualWrite::Config;
    r.config = m_config;
    r.config.ycValueOffset = value;
    write(r);
}
void SequenceManualState::finish(bool confirmed)
{
    if (!active() || sending() || !m_imports->accounts()->check())
        return;
    if (!m_endState.isEmpty())
    {
        closeRun(m_endState);
        return;
    }
    const auto progress = SequenceForwardingPolicy::summarizeManualSession(m_results, m_attempts);
    if (!confirmed && (!progress.hasAnyAttempt() || progress.hasCoverageWarning()))
    {
        m_confirmation
            = QStringLiteral("遥信未转发 %1 点，遥测未转发 %2 点，遥信仅覆盖分/合一种状态 %3 点。%4")
                  .arg(progress.yx.unattemptedCount)
                  .arg(progress.yc.unattemptedCount)
                  .arg(progress.yx.singleStateCount)
                  .arg(progress.hasAnyAttempt()
                          ? QStringLiteral("仍然结束将生成未完成报告。")
                          : QStringLiteral("本批次无尝试记录，结束后取消空批次，不生成报告。"));
        emit changed();
        return;
    }
    if (confirmed && m_confirmation.isEmpty())
        return;
    const auto summary = SequenceForwardingPolicy::summarizeResults({ }, m_results);
    closeRun(progress.hasCoverageWarning() ? "MANUALLY_ENDED_INCOMPLETE"
            : summary.failedCount          ? "COMPLETED_WITH_ERRORS"
                                           : "COMPLETED");
}
void SequenceManualState::cancelConfirmation()
{
    m_confirmation.clear();
    emit changed();
}
void SequenceManualState::closeRun(const QString& state)
{
    if (!active() || sending())
        return;
    SequenceManualWrite r;
    r.kind = SequenceManualWrite::Finish;
    r.runId = m_runId;
    r.finishState = state;
    write(r);
}
void SequenceManualState::interrupt(const QString& state)
{
    m_imports->accounts()->invalidate(this);
    m_confirmation.clear();
    m_endState = state;
    if (m_engine.isRunning())
        m_engine.stop();
    else if (active() && !m_writing)
        closeRun(state);
}
bool SequenceManualState::expectedIedDisconnection(const QString& ied, const QString& leg) const
{
    for (const auto &point : m_connectionItems) {
        const auto target = gatewayNetworkTarget(point.rcdReference);
        if (!target.isValid() || target.iedName != ied || (!leg.isEmpty() && target.networkLeg != leg)) continue;
        bool disabled = false;
        if (m_transport->readYXValue(point.scdReference, disabled) && disabled) return true;
        if (m_engine.isUpdateInFlight() && m_currentItem.rcdPointId == point.rcdPointId
            && m_currentItem.testValue.toBool()) return true;
    }
    return false;
}
void SequenceManualState::checkBatchConnections()
{
    if ((!active() && !(m_writing && m_request.kind == SequenceManualWrite::Begin)) || !m_endState.isEmpty())
        return;
    bool plannedLoss = false;
    if (!m_transport->is61850ServerRunning()) {
        m_message = m_interruptReason = QStringLiteral("61850 服务已停止，本批次中断。");
        qCWarning(PointMatchGuide::Logging::pointMatchCategory).noquote() << "sequence.interrupted" << "run_id=" << m_runId << m_interruptReason;
        interrupt("INTERRUPTED");
        return;
    }
    for (auto it = m_observedIeds.begin(); it != m_observedIeds.end();) {
        if (m_transport->is61850PointChannelReady(it.value().first, it.value().second)) { ++it; continue; }
        if (expectedIedDisconnection(it.key())) { plannedLoss = true; it = m_observedIeds.erase(it); continue; }
        m_message = m_interruptReason = QStringLiteral("参与批次的 IED %1 已断开，本批次中断。").arg(it.key());
        qCWarning(PointMatchGuide::Logging::pointMatchCategory).noquote() << "sequence.interrupted" << "run_id=" << m_runId << m_interruptReason;
        interrupt("INTERRUPTED");
        return;
    }
    QSet<QString> participatingIeds;
    for (const auto &point : m_connectionItems)
        if (!point.iedName.isEmpty()) participatingIeds.insert(point.iedName);
    QHash<QString, QPair<QString, QString>> onlineSessions;
    for (const auto &value : m_transport->mmsSessionSnapshot()) {
        const auto session = value.toMap();
        const auto id = session.value("id").toString(), ied = session.value("ied").toString();
        if (!id.isEmpty() && participatingIeds.contains(ied))
            onlineSessions.insert(id, {ied, session.value("leg").toString()});
    }
    for (auto it = m_observedSessions.begin(); it != m_observedSessions.end();) {
        if (onlineSessions.value(it.key()) == it.value()) { ++it; continue; }
        if (expectedIedDisconnection(it.value().first, it.value().second)) {
            plannedLoss = true; it = m_observedSessions.erase(it); continue;
        }
        m_message = m_interruptReason = QStringLiteral("IED %1 的 %2 网接入会话已断开，本批次中断。")
            .arg(it.value().first, it.value().second.isEmpty() ? QStringLiteral("未知") : it.value().second);
        qCWarning(PointMatchGuide::Logging::pointMatchCategory).noquote() << "sequence.interrupted" << "run_id=" << m_runId << m_interruptReason;
        interrupt("INTERRUPTED");
        return;
    }
    for (auto it = onlineSessions.cbegin(); it != onlineSessions.cend(); ++it)
        m_observedSessions.insert(it.key(), it.value());
    const bool receiver = m_transport->hasRequiredReportReceivers();
    if (m_observedReceiver && !receiver && !plannedLoss) {
        m_message = m_interruptReason = QStringLiteral("61850 接收方已断开，本批次中断。");
        qCWarning(PointMatchGuide::Logging::pointMatchCategory).noquote() << "sequence.interrupted" << "run_id=" << m_runId << m_interruptReason;
        interrupt("INTERRUPTED");
        return;
    }
    m_observedReceiver = receiver;
    for (const auto &point : m_connectionItems)
        if (!point.isGatewayNetworkAction() && !point.iedName.isEmpty()
            && m_transport->is61850PointChannelReady(point.scdReference, point.pointType))
            m_observedIeds.insert(point.iedName, {point.scdReference, point.pointType});
}
void SequenceManualState::stopServices()
{
    m_stopServices = true;
    interrupt("INTERRUPTED");
    if (!executing() || (m_engine.hasUnsettledUpdate() && !active() && !m_writing))
    {
        m_stopServices = false;
        m_endState.clear();
        qobject_cast<NetworkPageState*>(m_imports->network())->finishStopServices();
    }
}
void SequenceManualState::clearDisplay()
{
    if (!supported() || !m_ready || busy() || !m_imports->accounts()->check())
        return;
    // Hide the presentation without discarding the evidence used by reports or
    // the next manual send. A reload or a new batch restores normal projection.
    m_displayCleared = true;
    m_failuresOnly = false;
    m_filter.filter(m_pointType, m_filterSearch, false);
    m_blocked.clear();
    for (const auto& existing : m_model.rows())
    {
        auto row = existing;
        if (row.status != "UNAVAILABLE")
        {
            row.status = "PENDING";
            row.cells[5] = QStringLiteral("可执行");
            row.cells[10].clear();
        }
        row.cells[6].clear();
        row.cells[12].clear();
        m_model.apply(row);
    }
    m_message = QStringLiteral("显示已清空，历史记录和报告保留。");
    emit changed();
}
void SequenceManualState::filter(int type, const QString& search, bool failuresOnly)
{
    if (type == PointType::YX || type == PointType::YC)
    {
        const bool changedFilter = m_pointType != type || m_failuresOnly != failuresOnly;
        m_pointType = type;
        m_filterSearch = search;
        m_failuresOnly = failuresOnly;
        m_filter.filter(type, search, failuresOnly);
        if (changedFilter)
            emit changed();
    }
}
