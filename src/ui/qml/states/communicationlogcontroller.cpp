#include "ui/qml/states/communicationlogcontroller.h"

#include "logging/communication/communicationlogexporter.h"
#include <QSettings>

#include <QClipboard>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QStandardPaths>

#include <algorithm>
#include <chrono>
#include <limits>

namespace {
// 日志设置只保存用户偏好，无需 schema 版本；键名缺省时沿用模型默认保留量。
constexpr auto logSettingsGroup = "communicationlog";
constexpr int minimumRetainedRows = 200;
constexpr int maximumRetainedRows = 20000;

int trimmedRowsFor(int maximumRows)
{
    // 与模型默认值保持一致：保留上限的 90% 作为裁剪目标，避免每追加一条都触发整表重建。
    return qMax(1, maximumRows - maximumRows / 10);
}

QStringList mergedOptions(QStringList first, const QStringList &second)
{
    for (const QString &item : second) {
        if (!first.contains(item))
            first.append(item);
    }
    first.sort(Qt::CaseInsensitive);
    return first;
}

QDateTime normalizedUtc(const QDateTime &value)
{
    return value.isValid() ? value.toUTC() : QDateTime::currentDateTimeUtc();
}

QString displayValue(const QString &value)
{
    return value.isEmpty() ? QStringLiteral("-") : value;
}

QString localTimestampWithOffset(const QDateTime &value)
{
    if (!value.isValid()) return {};
    const auto local = value.toLocalTime();
    return local.toOffsetFromUtc(local.offsetFromUtc()).toString(Qt::ISODateWithMs);
}

template<typename Record>
void fillObservationTime(Record &record)
{
    // UTC 与单调时间可能只提供了一项，分别记录来源，不能用采集端来源标注 GUI 补值。
    const QString providedSource = record.timestampSource.isEmpty()
        ? QStringLiteral("adapter") : record.timestampSource;
    record.timestampSource = record.observedAtUtc.isValid() ? providedSource : QStringLiteral("gui-observation");
    record.observedAtUtc = normalizedUtc(record.observedAtUtc);
    if (record.monotonicOffsetUs < 0) {
        record.monotonicOffsetUs = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        record.monotonicSource = QStringLiteral("gui-observation");
        record.monotonicClock = QStringLiteral("process-steady-clock");
    } else {
        if (record.monotonicSource.isEmpty())
            record.monotonicSource = providedSource;
        if (record.monotonicClock.isEmpty())
            record.monotonicClock = QStringLiteral("adapter-unspecified");
    }
}

QString timeSourceText(const QString &source)
{
    if (source == QStringLiteral("protocol-callback"))
        return CommunicationLogController::tr("协议回调采集");
    if (source == QStringLiteral("gui-observation"))
        return CommunicationLogController::tr("界面接收（受界面调度影响）");
    if (source == QStringLiteral("core-diagnostic"))
        return CommunicationLogController::tr("Core 诊断创建");
    return CommunicationLogController::tr("接入方提供");
}
}

CommunicationLogController::CommunicationLogController(QObject *parent)
    : QObject(parent)
{
    m_flushTimer.setSingleShot(true);
    m_flushTimer.setInterval(100);
    connect(&m_flushTimer, &QTimer::timeout,
            this, &CommunicationLogController::flushPending);
    connect(&m_eventModel, &CommunicationEventModel::countChanged,
            this, &CommunicationLogController::countsChanged);
    connect(&m_eventModel, &CommunicationEventModel::totalCountChanged,
            this, &CommunicationLogController::countsChanged);
    connect(&m_frameModel, &ProtocolFrameModel::countChanged,
            this, &CommunicationLogController::countsChanged);
    connect(&m_frameModel, &ProtocolFrameModel::totalCountChanged,
            this, &CommunicationLogController::countsChanged);
    // 筛选和缓存裁剪会改变上一条可见帧，即使选中帧本身没有变化。
    connect(&m_frameModel, &ProtocolFrameModel::countChanged,
            this, &CommunicationLogController::selectedFrameIntervalChanged);
    connect(this, &CommunicationLogController::selectedFrameChanged,
            this, &CommunicationLogController::selectedFrameIntervalChanged);
    connect(&m_eventModel, &CommunicationEventModel::totalCountChanged, this, [this] {
        // 记录插入后内容不再变化：选中记录仍然存在时，每批刷新无需重新通知详情。
        if (m_selectedEventSequence == 0
            || m_eventModel.recordBySequence(m_selectedEventSequence)) {
            return;
        }
        m_selectedEventSequence = 0;
        emit selectedEventChanged();
    });
    connect(&m_frameModel, &ProtocolFrameModel::totalCountChanged, this, [this] {
        const auto *record = m_frameModel.recordBySequence(m_selectedFrameSequence);
        if (m_selectedFrameSequence == 0 || record)
            return;
        // 只有选中的报文被容量裁剪淘汰时才需要清空选择与字段模型。
        m_selectedFrameSequence = 0;
        m_fieldModel.setFields({});
        emit selectedFrameChanged();
    });
    connect(&m_eventModel, &CommunicationEventModel::selectionChanged,
            this, &CommunicationLogController::selectionChanged);
    connect(&m_frameModel, &ProtocolFrameModel::selectionChanged,
            this, &CommunicationLogController::selectionChanged);
    connect(&m_eventModel, &CommunicationEventModel::optionsChanged,
            this, &CommunicationLogController::optionsChanged);
    connect(&m_frameModel, &ProtocolFrameModel::optionsChanged,
            this, &CommunicationLogController::optionsChanged);
    connect(&m_eventModel, &CommunicationEventModel::discardedCountChanged,
            this, &CommunicationLogController::pendingStateChanged);
    connect(&m_frameModel, &ProtocolFrameModel::discardedCountChanged,
            this, &CommunicationLogController::pendingStateChanged);
    connect(this, &CommunicationLogController::selectedEventChanged,
            this, &CommunicationLogController::updateRelatedFrameFilter);
    connect(this, &CommunicationLogController::selectedEventChanged,
            this, &CommunicationLogController::evidenceChanged);
    connect(this, &CommunicationLogController::countsChanged,
            this, &CommunicationLogController::evidenceChanged);
    connect(this, &CommunicationLogController::pendingStateChanged,
            this, &CommunicationLogController::evidenceChanged);
    connect(&m_exportCoordinator, &CommunicationLogExportCoordinator::exportingChanged,
            this, &CommunicationLogController::exportingChanged);
    connect(&m_exportCoordinator, &CommunicationLogExportCoordinator::finished, this,
            [this](bool success, const QString &failure, const QString &path) {
        if (success) {
            if (m_exportingPrepared)
                discardPreparedExport();
            m_exportFailed = false;
            setErrorMessage({});
            setStatusMessage(tr("已保存日志快照：%1")
                                 .arg(QDir::toNativeSeparators(path)));
        } else {
            m_exportFailed = true;
            setErrorMessage(failure);
            setStatusMessage(tr("日志保存失败；可从导出菜单重试已冻结的记录"));
        }
        m_exportingPrepared = false;
    });
    // 连续录制：写盘失败时保留已写内容并停止写入，通过错误区提示，不影响采集。
    connect(&m_recorder, &CommunicationLogRecorder::failed, this,
            [this](const QString &message) {
        setErrorMessage(message);
        m_recordingTimer.stop();
        emit recordingChanged();
        emit recordingProgress();
    });
    m_recordingTimer.setInterval(1000);
    connect(&m_recordingTimer, &QTimer::timeout, this, [this] {
        if (m_recorder.active())
            emit recordingProgress();
    });
    loadLogSettings();
}

void CommunicationLogController::setFollowSelectedEvent(bool enabled)
{
    setFrameViewScope(enabled ? QStringLiteral("related") : QStringLiteral("all"));
}

void CommunicationLogController::setFrameViewScope(const QString &scope)
{
    if (scope != QStringLiteral("all") && scope != QStringLiteral("related")
        && scope != QStringLiteral("session"))
        return;
    if (m_frameViewScope == scope)
        return;
    const bool wasFollowing = m_followSelectedEvent;
    m_frameViewScope = scope;
    m_followSelectedEvent = scope == QStringLiteral("related");
    // 上下文导航应移除报文侧的隐藏条件，避免把搜索/方向过滤误当作没有证据。
    setFrameSearchText({});
    setFrameDirectionFilter({});
    setFrameLayerFilter({});
    setFrameFunctionFilter({});
    updateRelatedFrameFilter();
    if (wasFollowing != m_followSelectedEvent)
        emit followSelectedEventChanged();
}

void CommunicationLogController::updateRelatedFrameFilter()
{
    const auto *event = m_eventModel.recordBySequence(m_selectedEventSequence);
    const bool scoped = m_frameViewScope != QStringLiteral("all");
    m_frameModel.setAssociationScope(scoped && event ? event->protocol : QString(),
                                    scoped && event ? event->channelId : QString(),
                                    scoped && event ? event->sessionId : QString());
    m_frameCorrelationFilter = m_followSelectedEvent && event ? event->correlationId : QString();
    m_frameModel.setCorrelationFilter(m_frameCorrelationFilter);
    QSet<quint64> sequences;
    if (m_followSelectedEvent && m_frameCorrelationFilter.isEmpty()) {
        if (event)
            sequences = QSet<quint64>(event->relatedFrameIds.cbegin(), event->relatedFrameIds.cend());
        // Assigned record sequences start at one. A missing association must match nothing.
        if (sequences.isEmpty())
            sequences.insert(0);
    }
    // 不完整的会话身份不能退化为跨连接匹配。
    if (scoped && (!event || event->sessionId.isEmpty() || event->channelId.isEmpty()))
        sequences = {0};
    m_frameModel.setSequenceFilter(sequences);
    bool selectionVisible = false;
    for (int row = 0; row < m_frameModel.rowCount(); ++row) {
        if (m_frameModel.recordAt(row)->sequence == m_selectedFrameSequence) {
            selectionVisible = true;
            break;
        }
    }
    if (!selectionVisible)
        clearFrameSelection();
    emit frameFilterChanged();
}

void CommunicationLogController::setProtocolDisplayName(const QString &name)
{
    const QString normalized = name.trimmed().isEmpty()
        ? QStringLiteral("通信监视") : name.trimmed();
    if (m_protocolDisplayName == normalized)
        return;
    m_protocolDisplayName = normalized;
    emit protocolDisplayNameChanged();
}

QStringList CommunicationLogController::channelOptions() const
{
    return mergedOptions(m_eventModel.channelOptions(), m_frameModel.channelOptions());
}

QStringList CommunicationLogController::sessionOptions() const
{
    return mergedOptions(m_eventModel.sessionOptions(m_channelFilter, m_sessionGroupFilter),
                         m_frameModel.sessionOptions(m_channelFilter, m_sessionGroupFilter));
}

QStringList CommunicationLogController::sessionGroupOptions() const
{
    return sessionGroupLabels().keys();
}

QVariantMap CommunicationLogController::sessionGroupLabels() const
{
    QVariantMap labels;
    const auto collect = [&](const auto &records) {
        for (const auto &record : records) {
            if (!m_channelFilter.isEmpty() && record.channelId != m_channelFilter)
                continue;
            const QString group = record.metadata.value(QStringLiteral("sessionGroupId")).toString();
            if (group.isEmpty()) continue;
            const QString label = record.metadata.value(QStringLiteral("sessionGroupLabel")).toString();
            if (!labels.contains(group) || !label.isEmpty())
                labels.insert(group, label.isEmpty() ? group : label);
        }
    };
    collect(m_eventModel.retainedRecords());
    collect(m_frameModel.retainedRecords());
    return labels;
}

void CommunicationLogController::setSessionGroupFilter(const QString &groupId)
{
    if (m_sessionGroupFilter == groupId)
        return;
    m_sessionGroupFilter = groupId;
    m_sessionFilter.clear();
    updateScopeFilters();
    emit scopeFilterChanged();
    emit optionsChanged();
}

QVariantMap CommunicationLogController::sessionLabels() const
{
    auto labels = m_eventModel.sessionLabels(m_channelFilter, m_sessionGroupFilter);
    const auto frames = m_frameModel.sessionLabels(m_channelFilter, m_sessionGroupFilter);
    for (auto it = frames.cbegin(); it != frames.cend(); ++it) {
        if (!labels.contains(it.key()) || it.value().toString() != it.key())
            labels.insert(it.key(), it.value());
    }
    return labels;
}

void CommunicationLogController::setChannelFilter(const QString &channelId)
{
    if (m_channelFilter == channelId)
        return;
    m_channelFilter = channelId;
    if (!m_sessionGroupFilter.isEmpty() && !sessionGroupOptions().contains(m_sessionGroupFilter))
        m_sessionGroupFilter.clear();
    if (!m_sessionFilter.isEmpty() && !sessionOptions().contains(m_sessionFilter))
        m_sessionFilter.clear();
    updateScopeFilters();
    emit scopeFilterChanged();
    emit optionsChanged();
}

void CommunicationLogController::setSessionFilter(const QString &sessionId)
{
    if (m_sessionFilter == sessionId)
        return;
    m_sessionFilter = sessionId;
    updateScopeFilters();
    emit scopeFilterChanged();
}

void CommunicationLogController::setEventSearchText(const QString &text)
{
    if (m_eventSearchText == text)
        return;
    m_eventSearchText = text;
    m_eventModel.setSearchText(text);
    emit eventFilterChanged();
}

void CommunicationLogController::setEventSeverityFilter(const QString &severity)
{
    setEventAnomaliesOnly(false);
    setEventConnectionChangesOnly(false);
    if (m_eventSeverityFilter == severity)
        return;
    m_eventSeverityFilter = severity;
    m_eventModel.setSeverityFilter(severity);
    emit eventFilterChanged();
}

void CommunicationLogController::setEventAnomaliesOnly(bool enabled)
{
    if (m_eventAnomaliesOnly == enabled)
        return;
    m_eventAnomaliesOnly = enabled;
    if (enabled) {
        setEventConnectionChangesOnly(false);
        m_eventSeverityFilter.clear();
        m_eventModel.setSeverityFilter({});
    }
    m_eventModel.setAnomaliesOnly(enabled);
    emit eventFilterChanged();
}

void CommunicationLogController::setEventConnectionChangesOnly(bool enabled)
{
    if (m_eventConnectionChangesOnly == enabled) return;
    m_eventConnectionChangesOnly = enabled;
    if (enabled) {
        setEventAnomaliesOnly(false);
        m_eventSeverityFilter.clear();
        m_eventModel.setSeverityFilter({});
        m_eventCategoryFilter.clear();
        m_eventModel.setCategoryFilter({});
    }
    m_eventModel.setConnectionChangesOnly(enabled);
    emit eventFilterChanged();
}

void CommunicationLogController::setIncludeServiceEvents(bool enabled)
{
    if (m_includeServiceEvents == enabled) return;
    m_includeServiceEvents = enabled;
    m_eventModel.setIncludeServiceEvents(enabled);
    emit eventFilterChanged();
}

void CommunicationLogController::setEventCategoryFilter(const QString &categoryKey)
{
    if (!categoryKey.isEmpty()) setEventConnectionChangesOnly(false);
    if (m_eventCategoryFilter == categoryKey)
        return;
    m_eventCategoryFilter = categoryKey;
    m_eventModel.setCategoryFilter(categoryKey);
    emit eventFilterChanged();
}

void CommunicationLogController::setFrameSearchText(const QString &text)
{
    if (m_frameSearchText == text)
        return;
    m_frameSearchText = text;
    m_frameModel.setSearchText(text);
    emit frameFilterChanged();
}

void CommunicationLogController::setFrameDirectionFilter(const QString &direction)
{
    const QString normalized = direction.trimmed().toUpper();
    if (m_frameDirectionFilter == normalized)
        return;
    m_frameDirectionFilter = normalized;
    m_frameModel.setDirectionFilter(normalized);
    emit frameFilterChanged();
}

void CommunicationLogController::setFrameLayerFilter(const QString &layerKey)
{
    if (m_frameLayerFilter == layerKey)
        return;
    m_frameLayerFilter = layerKey;
    m_frameModel.setLayerFilter(layerKey);
    emit frameFilterChanged();
}

void CommunicationLogController::setFrameFunctionFilter(const QString &functionKey)
{
    if (m_frameFunctionFilter == functionKey)
        return;
    m_frameFunctionFilter = functionKey;
    m_frameModel.setFunctionFilter(functionKey);
    emit frameFilterChanged();
}

void CommunicationLogController::setPaused(bool paused)
{
    if (m_paused == paused)
        return;
    m_paused = paused;
    if (m_paused)
        m_flushTimer.stop();
    else
        scheduleFlush();
    emit pausedChanged();
    setStatusMessage(m_paused ? tr("已暂停显示，通信采集继续")
                              : tr("已恢复显示"));
}

void CommunicationLogController::setPreviewByteLimit(int bytes)
{
    const int previous = m_frameModel.previewByteLimit();
    m_frameModel.setPreviewByteLimit(bytes);
    if (previous != m_frameModel.previewByteLimit())
        emit previewByteLimitChanged();
}

quint64 CommunicationLogController::omittedEventCount() const
{
    return m_queueOmittedEvents + m_eventModel.discardedCount();
}

quint64 CommunicationLogController::omittedFrameCount() const
{
    return m_queueOmittedFrames + m_frameModel.discardedCount();
}

QString CommunicationLogController::selectedEventSummary() const
{
    const auto *record = m_eventModel.recordBySequence(m_selectedEventSequence);
    return record ? record->summary : QString();
}

QString CommunicationLogController::retainedEventTimeRange() const
{
    QDateTime earliest;
    QDateTime latest;
    for (const auto &record : m_eventModel.retainedRecords()) {
        if (!record.observedAtUtc.isValid()) continue;
        if (!earliest.isValid() || record.observedAtUtc < earliest) earliest = record.observedAtUtc;
        if (!latest.isValid() || record.observedAtUtc > latest) latest = record.observedAtUtc;
    }
    if (!earliest.isValid()) return {};
    return tr("%1 至 %2").arg(localTimestampWithOffset(earliest), localTimestampWithOffset(latest));
}

QString CommunicationLogController::selectedEventDetail() const
{
    const auto *record = m_eventModel.recordBySequence(m_selectedEventSequence);
    return record ? record->detail : QString();
}

QString CommunicationLogController::selectedEventCorrelationId() const
{
    const auto *record = m_eventModel.recordBySequence(m_selectedEventSequence);
    return record ? record->correlationId : QString();
}

QString CommunicationLogController::selectedEventContext() const
{
    const auto *record = m_eventModel.recordBySequence(m_selectedEventSequence);
    if (!record)
        return {};
    return tr("协议：%1 · 通道：%2 · 会话：%3\n本地：%4\n对端：%5\n来源：%6")
        .arg(displayValue(record->protocol), displayValue(record->channelId),
             displayValue(record->sessionId), displayValue(record->localEndpoint),
             displayValue(record->remoteEndpoint), displayValue(record->sourceText));
}

QVariantMap CommunicationLogController::selectedEventData() const
{
    const auto *record = m_eventModel.recordBySequence(m_selectedEventSequence);
    if (!record)
        return {};
    return {{QStringLiteral("sequence"), QString::number(record->sequence)},
            {QStringLiteral("remoteEndpoint"), record->remoteEndpoint},
            {QStringLiteral("localEndpoint"), record->localEndpoint},
            {QStringLiteral("timestamp"), record->observedAtUtc.toLocalTime().toString(QStringLiteral("HH:mm:ss.zzz"))},
            {QStringLiteral("fullTimestamp"), localTimestampWithOffset(record->observedAtUtc)},
            {QStringLiteral("timestampSource"), timeSourceText(record->timestampSource)},
            {QStringLiteral("category"), record->categoryLabel},
            {QStringLiteral("summary"), record->summary},
            {QStringLiteral("detail"), record->detail},
            {QStringLiteral("source"), record->sourceText},
            {QStringLiteral("correlationId"), record->correlationId},
            {QStringLiteral("metadata"), record->metadata},
            {QStringLiteral("session"), record->sessionId}};
}

QVariantMap CommunicationLogController::selectedEventEvidence() const
{
    const auto *event = m_eventModel.recordBySequence(m_selectedEventSequence);
    if (!event)
        return {};
    const bool session = !event->sessionId.isEmpty() && !event->channelId.isEmpty();
    int tx = 0, rx = 0, parsed = 0, parseErrors = 0, unparsed = 0;
    int captureRecords = 0;
    QStringList txSamples;
    for (const auto &frame : m_frameModel.retainedRecords()) {
        if (!session || frame.protocol != event->protocol || frame.channelId != event->channelId
            || frame.sessionId != event->sessionId)
            continue;
        const bool related = !event->correlationId.isEmpty()
            ? frame.correlationId == event->correlationId : event->relatedFrameIds.contains(frame.sequence);
        const bool isRx = frame.direction.compare(QStringLiteral("rx"), Qt::CaseInsensitive) == 0;
        if (related) {
            if (isRx) ++rx;
            if (frame.direction.compare(QStringLiteral("tx"), Qt::CaseInsensitive) == 0) {
                ++tx;
                if (txSamples.size() < 3)
                    txSamples.append(QStringLiteral("%1 #%2").arg(frame.layerLabel).arg(frame.sequence));
            }
            if (isRx) {
                if (frame.parseState == QStringLiteral("error") || !frame.parseError.isEmpty()) ++parseErrors;
                else if (frame.parseState == QStringLiteral("parsed")) ++parsed;
                else ++unparsed;
            }
            if (frame.captureLinkType >= 0 && frame.fullDataAvailable
                && frame.originalByteCount == frame.rawBytes.size()) ++captureRecords;
        }
    }
    const bool association = session && (!event->correlationId.isEmpty() || !event->relatedFrameIds.isEmpty());
    const auto valueOrMissing = [](const QVariant &value) {
        const QString text = CommunicationLogText::metadataValueText(value);
        return text.isEmpty() ? tr("未记录") : text;
    };
    const auto field = [](const QString &label, const QString &value) -> QVariant {
        return QVariantMap{{QStringLiteral("label"), label}, {QStringLiteral("value"), value}};
    };
    QVariantList contextFields{
        field(tr("远端"), valueOrMissing(event->remoteEndpoint)),
        field(tr("本地"), valueOrMissing(event->localEndpoint)),
        field(tr("请求参数"), valueOrMissing(event->metadata.value(QStringLiteral("requestParameters")))),
        field(tr("请求状态"), valueOrMissing(event->metadata.value(QStringLiteral("requestState")))),
        field(tr("错误来源"), valueOrMissing(event->metadata.value(QStringLiteral("errorSource"))))};
    for (const auto &entry : {qMakePair(QStringLiteral("failureStage"), tr("失败阶段")),
                              qMakePair(QStringLiteral("sessionGroupLabel"), tr("连接组")),
                              qMakePair(QStringLiteral("connectionAttempt"), tr("连接尝试")),
                              qMakePair(QStringLiteral("operationId"), tr("操作编号")),
                              qMakePair(QStringLiteral("requestId"), tr("请求编号")),
                              qMakePair(QStringLiteral("exchangeId"), tr("协议交换编号")),
                              qMakePair(QStringLiteral("errorDomain"), tr("错误域")),
                              qMakePair(QStringLiteral("errorCode"), tr("错误码")),
                              qMakePair(QStringLiteral("errorContext"), tr("错误上下文")),
                              qMakePair(QStringLiteral("pointCount"), tr("快照点数")),
                              qMakePair(QStringLiteral("elapsedMs"), tr("耗时(ms)"))}) {
        const QVariant value = event->metadata.value(entry.first);
        const QString text = CommunicationLogText::metadataValueText(value);
        if (value.isValid() && !text.isEmpty())
            contextFields.append(field(entry.second, text));
    }
    if (!event->sourceText.isEmpty()) contextFields.append(field(tr("记录来源"), event->sourceText));
    const QString unavailable = session ? tr("未提供明确关联，无法统计") : tr("未记录会话，无法统计关联报文");
    QVariantList diagnosticFields{
        field(tr("发送证据"), !association ? unavailable : tx == 0 ? tr("保留记录中关联 TX 0 条")
            : tr("关联 TX %1 条 · %2%3").arg(tx).arg(txSamples.join(QStringLiteral("、")), tx > 3 ? tr(" 等") : QString())),
        field(tr("接收证据"), !association ? unavailable : tr("关联 RX %1 条（不等同有效应答）").arg(rx)),
        field(tr("解析状态"), !association ? unavailable : rx == 0 ? tr("无关联 RX 可核对")
            : tr("关联 RX：成功 %1 · 失败 %2 · 未提供结果 %3").arg(parsed).arg(parseErrors).arg(unparsed)),
        field(tr("连接状态"), valueOrMissing(event->metadata.value(QStringLiteral("connectionState")))),
        field(tr("证据范围"), tr("仅统计已保留的明确关联记录；%1")
            .arg(captureRecords > 0 ? tr("其中 %1 条具备抓包导出条件").arg(captureRecords) : tr("无关联链路帧证据")))};
    const QString associationNote = event->metadata.value(QStringLiteral("frameAssociationNote")).toString();
    const QString submissionProgress = event->metadata.value(QStringLiteral("submissionProgress")).toString();
    if (!submissionProgress.isEmpty()) diagnosticFields.append(field(tr("协议提交"), submissionProgress));
    if (!associationNote.isEmpty()) diagnosticFields.append(field(tr("关联限制"), associationNote));
    return {{QStringLiteral("sessionAvailable"), session},
            {QStringLiteral("associatedTx"), tx}, {QStringLiteral("associatedRx"), rx},
            {QStringLiteral("parsedRx"), parsed}, {QStringLiteral("parseErrorRx"), parseErrors},
            {QStringLiteral("unparsedRx"), unparsed},
            {QStringLiteral("contextFields"), contextFields}, {QStringLiteral("diagnosticFields"), diagnosticFields},
            {QStringLiteral("retentionLimited"), omittedEventCount() > 0 || omittedFrameCount() > 0},
            {QStringLiteral("pending"), pendingEventCount() + pendingFrameCount()}};
}

QVariantMap CommunicationLogController::selectedFrameData() const
{
    const auto *record = m_frameModel.recordBySequence(m_selectedFrameSequence);
    if (!record)
        return {};
    return {{QStringLiteral("remoteEndpoint"), record->remoteEndpoint},
            {QStringLiteral("localEndpoint"), record->localEndpoint},
            {QStringLiteral("timestamp"), record->observedAtUtc.toLocalTime().toString(QStringLiteral("HH:mm:ss.zzz"))},
            {QStringLiteral("timestampSource"), timeSourceText(record->timestampSource)},
            {QStringLiteral("direction"), record->direction.toLower()},
            {QStringLiteral("function"), record->functionLabel},
            {QStringLiteral("summary"), record->summary},
            {QStringLiteral("byteCount"), record->originalByteCount}};
}

bool CommunicationLogController::selectedEventHasRelatedFrames() const
{
    const auto *record = m_eventModel.recordBySequence(m_selectedEventSequence);
    return record && (!record->correlationId.isEmpty() || !record->relatedFrameIds.isEmpty());
}

QString CommunicationLogController::selectedFrameSummary() const
{
    const auto *record = m_frameModel.recordBySequence(m_selectedFrameSequence);
    return record ? record->summary : QString();
}

QString CommunicationLogController::selectedFrameHex() const
{
    const auto *record = m_frameModel.recordBySequence(m_selectedFrameSequence);
    return record ? CommunicationLogText::frameHexText(record->rawBytes) : QString();
}

QString CommunicationLogController::selectedFrameAscii() const
{
    const auto *record = m_frameModel.recordBySequence(m_selectedFrameSequence);
    return record ? CommunicationLogText::frameAsciiText(record->rawBytes) : QString();
}

QString CommunicationLogController::selectedFrameContext() const
{
    const auto *record = m_frameModel.recordBySequence(m_selectedFrameSequence);
    if (!record)
        return {};
    return tr("协议：%1\n通道：%2\n会话：%3\n本地：%4\n远端：%5\n方向：%6\n原始长度：%7 B\n关联编号：%8")
        .arg(displayValue(record->protocol), displayValue(record->channelId),
             displayValue(record->sessionId), displayValue(record->localEndpoint),
             displayValue(record->remoteEndpoint), displayValue(record->direction))
        .arg(record->originalByteCount)
        .arg(displayValue(record->correlationId));
}

QString CommunicationLogController::selectedFrameCorrelationId() const
{
    const auto *record = m_frameModel.recordBySequence(m_selectedFrameSequence);
    return record ? record->correlationId : QString();
}

QString CommunicationLogController::selectedFrameParseState() const
{
    const auto *record = m_frameModel.recordBySequence(m_selectedFrameSequence);
    return record ? record->parseState : QString();
}

QString CommunicationLogController::selectedFrameParseError() const
{
    const auto *record = m_frameModel.recordBySequence(m_selectedFrameSequence);
    return record ? record->parseError : QString();
}

int CommunicationLogController::selectedFrameByteCount() const
{
    const auto *record = m_frameModel.recordBySequence(m_selectedFrameSequence);
    return record ? record->originalByteCount : 0;
}

int CommunicationLogController::selectedFrameCapturedBytes() const
{
    const auto *record = m_frameModel.recordBySequence(m_selectedFrameSequence);
    return record ? record->rawBytes.size() : 0;
}

bool CommunicationLogController::selectedFrameFullDataAvailable() const
{
    const auto *record = m_frameModel.recordBySequence(m_selectedFrameSequence);
    return record ? record->fullDataAvailable : true;
}

qint64 CommunicationLogController::selectedFrameIntervalUs() const
{
    return m_frameModel.intervalToPreviousVisible(m_selectedFrameSequence);
}

QString CommunicationLogController::selectedFrameIntervalSource() const
{
    const auto *record = m_frameModel.recordBySequence(m_selectedFrameSequence);
    if (!record || selectedFrameIntervalUs() < 0)
        return tr("没有同来源、同时基的上一条可见报文");
    return timeSourceText(record->monotonicSource) + tr("；不是请求响应耗时");
}

bool CommunicationLogController::selectAdjacentAnomaly(bool forward)
{
    const int rows = m_eventModel.rowCount();
    if (rows == 0) {
        setErrorMessage(tr("当前筛选结果没有可定位的事件"));
        return false;
    }
    int start = -1;
    for (int row = 0; row < rows; ++row) {
        const auto *record = m_eventModel.recordAt(row);
        if (record && record->sequence == m_selectedEventSequence) {
            start = row;
            break;
        }
    }
    const auto isAnomaly = [this](int row) {
        const auto *record = m_eventModel.recordAt(row);
        return record && record->isAnomaly();
    };
    for (int step = 1; step <= rows; ++step) {
        // 无选中时：向后从头开始，向前从尾部开始。命中边界即停止，不回绕。
        const int row = forward ? start + step : (start < 0 ? rows - step : start - step);
        if (row < 0 || row >= rows) {
            if (start >= 0)
                break;
            continue;
        }
        if (!isAnomaly(row))
            continue;
        selectEventRow(row);
        emit viewRequested(0);
        emit eventRowRequested(row);
        setErrorMessage({});
        setStatusMessage(tr("已定位到异常：%1")
                             .arg(m_eventModel.recordAt(row)->summary));
        return true;
    }
    bool hasAnomaly = false;
    for (int row = 0; row < rows; ++row)
        hasAnomaly |= isAnomaly(row);
    setErrorMessage({});
    setStatusMessage(!hasAnomaly ? tr("当前筛选结果没有异常事件")
                                : forward ? tr("已到最后一个异常") : tr("已到第一个异常"));
    return false;
}

bool CommunicationLogController::selectLatestAnomaly()
{
    quint64 sequence = 0;
    const auto &records = m_eventModel.retainedRecords();
    for (auto it = records.crbegin(); it != records.crend(); ++it) {
        if (it->isAnomaly()
            && (m_channelFilter.isEmpty() || it->channelId == m_channelFilter)
            && (m_sessionFilter.isEmpty() || it->sessionId == m_sessionFilter)) {
            if (!m_sessionGroupFilter.isEmpty()
                && it->metadata.value(QStringLiteral("sessionGroupId")).toString() != m_sessionGroupFilter)
                continue;
            sequence = it->sequence;
            break;
        }
    }
    setErrorMessage({});
    if (!sequence) {
        QString message = tr("当前通道/会话的已显示缓存中没有异常事件");
        if (!m_pendingEvents.isEmpty())
            message += tr("；还有 %1 条事件待刷新").arg(m_pendingEvents.size());
        setStatusMessage(message);
        return false;
    }
    // 保留用户明确选择的来源范围，只移除可能遮住异常的事件浏览条件。
    setEventSearchText({});
    setEventSeverityFilter({});
    setEventCategoryFilter({});
    m_eventCorrelationFilter.clear();
    m_eventModel.setCorrelationFilter({});
    m_eventModel.setAssociationScope({}, {}, {});
    emit eventFilterChanged();
    for (int row = 0; row < m_eventModel.rowCount(); ++row) {
        const auto *record = m_eventModel.recordAt(row);
        if (record && record->sequence == sequence) {
            const QString summary = record->summary;
            selectEventRow(row);
            emit viewRequested(0);
            emit eventRowRequested(row);
            setStatusMessage(tr("已定位当前通道/会话的最近异常：%1").arg(summary));
            return true;
        }
    }
    return false;
}

bool CommunicationLogController::navigateToSessionEvent(const QString &sessionId, const QString &categoryKey,
                                                         const QString &statisticsSegment)
{
    quint64 sequence = 0;
    const auto &records = m_eventModel.retainedRecords();
    for (auto it = records.crbegin(); it != records.crend(); ++it) {
        if (it->sessionId != sessionId || it->categoryKey != categoryKey) continue;
        if (categoryKey == QLatin1String("report") && (statisticsSegment.isEmpty()
            || it->metadata.value(QStringLiteral("statisticsSegment")).toString() != statisticsSegment)) continue;
        if (sessionId.isEmpty() && it->metadata.value(QStringLiteral("eventScope")).toString() != QLatin1String("service")) continue;
        sequence = it->sequence;
        break;
    }
    if (!sequence) {
        setErrorMessage(categoryKey == QLatin1String("report")
            ? tr("当前统计段没有已显示的相关事件；事件可能尚未刷新、已清空或被淘汰")
            : tr("关联事件不在已显示缓存中；可能尚未刷新、已清空或被淘汰"));
        return false;
    }
    resetFilters();
    setSessionFilter(sessionId);
    for (int row = 0; row < m_eventModel.rowCount(); ++row) {
        const auto *record = m_eventModel.recordAt(row);
        if (!record || record->sequence != sequence) continue;
        selectEventRow(row);
        emit viewRequested(0);
        emit eventRowRequested(row);
        setErrorMessage({});
        return true;
    }
    setErrorMessage(tr("关联事件当前不可见"));
    return false;
}

bool CommunicationLogController::navigateToMmsRejection(const QString &ied, const QString &leg)
{
    if (ied.isEmpty() || leg.isEmpty()) return false;
    quint64 sequence = 0;
    const auto &records = m_eventModel.retainedRecords();
    for (auto it = records.crbegin(); it != records.crend(); ++it) {
        if (it->protocol == QLatin1String("IEC 61850")
            && it->metadata.value(QStringLiteral("eventKind")).toString() == QLatin1String("associationRejected")
            && it->metadata.value(QStringLiteral("ied")).toString() == ied
            && it->metadata.value(QStringLiteral("networkLeg")).toString() == leg) {
            sequence = it->sequence;
            break;
        }
    }
    if (!sequence) {
        setErrorMessage(tr("没有可明确关联此 IED 和网络腿的已显示拒绝事件；事件可能尚未刷新、已清空或被淘汰"));
        return false;
    }
    resetFilters();
    for (int row = 0; row < m_eventModel.rowCount(); ++row) {
        const auto *record = m_eventModel.recordAt(row);
        if (!record || record->sequence != sequence) continue;
        selectEventRow(row);
        emit viewRequested(0);
        emit eventRowRequested(row);
        setErrorMessage({});
        return true;
    }
    setErrorMessage(tr("关联事件当前不可见"));
    return false;
}

bool CommunicationLogController::enqueueEvent(CommunicationEventRecord record)
{
    if (m_offline)
        return false;
    QString error;
    if (!validateEvent(record, &error)) {
        setErrorMessage(error);
        return false;
    }
    if (record.sequence == 0)
        record.sequence = m_nextEventSequence++;
    else
        m_nextEventSequence = qMax(m_nextEventSequence, record.sequence + 1);
    fillObservationTime(record);
    // 录制发生在保留上限和暂停判定之前：这正是长时故障复现时需要的完整时间线。
    m_recorder.appendEvent(record);
    if (m_recorder.failedState())
        emit recordingProgress();
    if (m_pendingEvents.size() >= m_pendingLimit) {
        m_pendingEvents.dequeue();
        ++m_queueOmittedEvents;
    }
    m_pendingEvents.enqueue(std::move(record));
    // 新增数一直累加，直到面板自动跟随到最新记录或用户主动跳到最新后确认计数；
    // 这样“暂停显示”和“向上滚动暂停跟随”都能提示有 N 条新消息。
    ++m_newEventCount;
    emit pendingStateChanged();
    scheduleFlush();
    return true;
}

bool CommunicationLogController::attachCorrelationToLastFrame(
    const QString &correlationId, const QByteArray &frameBytes, const QString &protocol,
    const QString &channelId, const QString &sessionId)
{
    if (correlationId.isEmpty() || frameBytes.isEmpty() || protocol.isEmpty()
        || channelId.isEmpty() || sessionId.isEmpty()) return false;
    // 结构化事件只可回填同协议、通道、会话内的同字节接收帧。
    for (auto it = m_pendingFrames.rbegin(); it != m_pendingFrames.rend(); ++it) {
        if (it->rawBytes == frameBytes && it->direction == QStringLiteral("RX")
            && it->protocol == protocol && it->channelId == channelId && it->sessionId == sessionId) {
            if (!it->correlationId.isEmpty() && it->correlationId != correlationId) return false;
            it->correlationId = correlationId;
            return true;
        }
    }
    // 批量刷新定时器可能已把命令帧落入模型：兜底直接在模型中覆盖。
    const QString previousSelectedCorrelation = selectedFrameCorrelationId();
    const bool attached = m_frameModel.attachCorrelationToFrame(correlationId, frameBytes, protocol, channelId, sessionId);
    if (attached) {
        emit evidenceChanged();
        if (selectedFrameCorrelationId() != previousSelectedCorrelation)
            emit selectedFrameChanged();
    }
    return attached;
}

bool CommunicationLogController::enqueueFrame(ProtocolFrameRecord record)
{
    if (m_offline)
        return false;
    QString error;
    if (!validateFrame(record, &error)) {
        setErrorMessage(error);
        return false;
    }
    if (record.sequence == 0)
        record.sequence = m_nextFrameSequence++;
    else
        m_nextFrameSequence = qMax(m_nextFrameSequence, record.sequence + 1);
    fillObservationTime(record);
    if (record.originalByteCount <= 0)
        record.originalByteCount = record.rawBytes.size();
    m_recorder.appendFrame(record);
    if (m_recorder.failedState())
        emit recordingProgress();
    if (m_pendingFrames.size() >= m_pendingLimit) {
        m_pendingFrames.dequeue();
        ++m_queueOmittedFrames;
    }
    m_pendingFrames.enqueue(std::move(record));
    ++m_newFrameCount;
    emit pendingStateChanged();
    scheduleFlush();
    return true;
}

void CommunicationLogController::setBufferingLimits(int pendingLimit, int batchSize,
                                                     int refreshIntervalMs)
{
    m_pendingLimit = qBound(1, pendingLimit, 100000);
    m_batchSize = qBound(1, batchSize, 10000);
    m_flushTimer.setInterval(qBound(1, refreshIntervalMs, 60000));
    while (m_pendingEvents.size() > m_pendingLimit) {
        m_pendingEvents.dequeue();
        ++m_queueOmittedEvents;
    }
    while (m_pendingFrames.size() > m_pendingLimit) {
        m_pendingFrames.dequeue();
        ++m_queueOmittedFrames;
    }
    emit pendingStateChanged();
}

void CommunicationLogController::selectEventRow(int visibleRow, int selectionMode)
{
    const auto mode = static_cast<CommunicationEventModel::SelectionMode>(
        qBound(0, selectionMode, 2));
    m_eventModel.selectRow(visibleRow, mode);
    const auto *record = m_eventModel.recordAt(visibleRow);
    m_selectedEventSequence = record ? record->sequence : 0;
    emit selectedEventChanged();
}

void CommunicationLogController::selectFrameRow(int visibleRow, int selectionMode)
{
    const auto mode = static_cast<ProtocolFrameModel::SelectionMode>(
        qBound(0, selectionMode, 2));
    m_frameModel.selectRow(visibleRow, mode);
    const auto *record = m_frameModel.recordAt(visibleRow);
    m_selectedFrameSequence = record ? record->sequence : 0;
    m_fieldModel.setFields(record ? record->fields : QVector<ProtocolFieldRecord>{});
    emit selectedFrameChanged();
}

void CommunicationLogController::clearEventSelection()
{
    m_eventModel.clearSelection();
    m_selectedEventSequence = 0;
    emit selectedEventChanged();
}

void CommunicationLogController::clearFrameSelection()
{
    m_frameModel.clearSelection();
    m_selectedFrameSequence = 0;
    m_fieldModel.clear();
    emit selectedFrameChanged();
}

bool CommunicationLogController::copySelectedEvents()
{
    const QString text = CommunicationLogText::combinedEventCopyText(
        m_eventModel.selectedRecords());
    if (text.isEmpty()) {
        setErrorMessage(tr("请先选择要复制的通信事件"));
        return false;
    }
    QGuiApplication::clipboard()->setText(text);
    setStatusMessage(tr("已复制 %1 条通信事件").arg(m_eventModel.selectedCount()));
    setErrorMessage({});
    return true;
}

bool CommunicationLogController::copySelectedFrames()
{
    const QString text = CommunicationLogText::combinedFrameCopyText(
        m_frameModel.selectedRecords());
    if (text.isEmpty()) {
        setErrorMessage(tr("请先选择要复制的报文"));
        return false;
    }
    QGuiApplication::clipboard()->setText(text);
    setStatusMessage(tr("已复制 %1 条报文").arg(m_frameModel.selectedCount()));
    setErrorMessage({});
    return true;
}

bool CommunicationLogController::copySelectedEventDetails()
{
    const auto *record = m_eventModel.recordBySequence(m_selectedEventSequence);
    if (!record) {
        setErrorMessage(tr("请先选择要复制的通信事件"));
        return false;
    }
    QGuiApplication::clipboard()->setText(CommunicationLogText::completeEventCopyText(*record));
    setStatusMessage(tr("已复制完整事件详情"));
    setErrorMessage({});
    return true;
}

void CommunicationLogController::resetProjectHistory()
{
    stopRecording(); clearEvents(); clearFrames(); resetFilters();
    discardSnapshot(); discardPreparedExport(); setPaused(false);
    m_clearedEvents = m_clearedFrames = 0;
    m_previousOmittedEvents = m_previousOmittedFrames = 0;
    m_nextEventSequence = m_nextFrameSequence = 1;
    setErrorMessage({}); setStatusMessage({});
    emit pendingStateChanged();
}

void CommunicationLogController::clearEvents()
{
    m_clearedEvents += quint64(m_eventModel.totalCount() + m_pendingEvents.size());
    m_previousOmittedEvents += omittedEventCount();
    m_pendingEvents.clear();
    m_eventModel.clear();
    m_selectedEventSequence = 0;
    m_newEventCount = 0;
    m_queueOmittedEvents = 0;
    emit selectedEventChanged();
    emit pendingStateChanged();
    setStatusMessage(tr("通信事件已清空"));
}

void CommunicationLogController::clearFrames()
{
    m_clearedFrames += quint64(m_frameModel.totalCount() + m_pendingFrames.size());
    m_previousOmittedFrames += omittedFrameCount();
    m_pendingFrames.clear();
    m_frameModel.clear();
    m_fieldModel.clear();
    m_selectedFrameSequence = 0;
    m_newFrameCount = 0;
    m_queueOmittedFrames = 0;
    emit selectedFrameChanged();
    emit pendingStateChanged();
    setStatusMessage(tr("报文日志已清空"));
}

void CommunicationLogController::resetFilters()
{
    // 统一走各筛选的 setter，避免控制器缓存与模型状态出现两套真相。
    setFollowSelectedEvent(false);
    setChannelFilter({});
    setSessionGroupFilter({});
    setSessionFilter({});
    setEventSearchText({});
    setEventSeverityFilter({});
    setIncludeServiceEvents(false);
    setEventCategoryFilter({});
    setFrameSearchText({});
    setFrameDirectionFilter({});
    setFrameLayerFilter({});
    setFrameFunctionFilter({});
    m_eventCorrelationFilter.clear();
    m_frameCorrelationFilter.clear();
    m_eventModel.setCorrelationFilter({});
    m_eventModel.setAssociationScope({}, {}, {});
    m_frameModel.setCorrelationFilter({});
    m_frameModel.setSequenceFilter({});
    emit eventFilterChanged();
    emit frameFilterChanged();
    // 会话选项按当前通道生成，通道被重置后必须重新求值。
    emit optionsChanged();
    setStatusMessage(tr("筛选条件已重置"));
}

void CommunicationLogController::resetEventFilters()
{
    setChannelFilter({});
    setSessionGroupFilter({});
    setSessionFilter({});
    setEventSearchText({});
    setEventSeverityFilter({});
    setIncludeServiceEvents(false);
    setEventCategoryFilter({});
    m_eventCorrelationFilter.clear();
    m_eventModel.setCorrelationFilter({});
    m_eventModel.setAssociationScope({}, {}, {});
    emit eventFilterChanged();
}

void CommunicationLogController::resetFrameFilters()
{
    setFrameViewScope(QStringLiteral("all"));
    setFrameSearchText({});
    setFrameDirectionFilter({});
    setFrameLayerFilter({});
    setFrameFunctionFilter({});
    m_frameCorrelationFilter.clear();
    m_frameModel.setCorrelationFilter({});
    m_frameModel.setAssociationScope({}, {}, {});
    m_frameModel.setSequenceFilter({});
    emit frameFilterChanged();
}

void CommunicationLogController::showRelatedFrames()
{
    navigateEventFrames(QStringLiteral("related"));
}

void CommunicationLogController::showSessionFrames()
{
    navigateEventFrames(QStringLiteral("session"));
}

bool CommunicationLogController::navigateToRelatedFrames(const QString &protocol,
                                                          const QString &channelId,
                                                          const QString &sessionId,
                                                          const QString &correlationId)
{
    if (protocol.isEmpty() || channelId.isEmpty() || sessionId.isEmpty()
        || correlationId.isEmpty()) {
        setErrorMessage(tr("缺少明确的会话或关联编号，无法定位报文"));
        return false;
    }
    quint64 sequence = 0;
    for (const auto &event : m_eventModel.retainedRecords()) {
        if (event.protocol == protocol && event.channelId == channelId
            && event.sessionId == sessionId && event.correlationId == correlationId) {
            sequence = event.sequence;
            break;
        }
    }
    if (sequence == 0) {
        setErrorMessage(tr("关联事件不在当前日志缓存中，请恢复显示或检查日志省略提示"));
        return false;
    }

    resetFilters();
    setChannelFilter(channelId);
    setSessionFilter(sessionId);
    for (int row = 0; row < m_eventModel.rowCount(); ++row) {
        if (m_eventModel.recordAt(row)->sequence != sequence)
            continue;
        selectEventRow(row);
        emit eventRowRequested(row);
        navigateEventFrames(QStringLiteral("related"));
        return true;
    }
    setErrorMessage(tr("关联事件当前不可见"));
    return false;
}

void CommunicationLogController::navigateEventFrames(const QString &scope)
{
    const auto *event = m_eventModel.recordBySequence(m_selectedEventSequence);
    if (!event || event->sessionId.isEmpty() || event->channelId.isEmpty()) {
        setErrorMessage(tr("请选择具有明确会话身份的事件"));
        return;
    }
    if (scope == QStringLiteral("related") && !selectedEventHasRelatedFrames()) {
        setErrorMessage(tr("当前事件没有关联信息，可查看同会话上下文"));
        return;
    }
    const QDateTime eventTime = event->observedAtUtc;
    // 导航与属性赋值不同：即使范围未改变，也应清理后来添加的过滤并重新定位。
    // 协议、通道及会话由报文模型的 association scope 隔离；不能修改公共范围，
    // 否则没有会话编号的后续上送事件会从事件列表消失。
    setFrameSearchText({});
    setFrameDirectionFilter({});
    setFrameLayerFilter({});
    setFrameFunctionFilter({});
    setFrameViewScope(scope);
    updateRelatedFrameFilter();
    int nearest = -1;
    qint64 distance = std::numeric_limits<qint64>::max();
    for (int row = 0; row < m_frameModel.rowCount(); ++row) {
        const auto *frame = m_frameModel.recordAt(row);
        const qint64 delta = qAbs(eventTime.msecsTo(frame->observedAtUtc));
        if (nearest < 0 || delta < distance) {
            nearest = row;
            distance = delta;
        }
    }
    clearFrameSelection();
    if (nearest >= 0)
        selectFrameRow(nearest);
    setErrorMessage({});
    emit viewRequested(1);
    emit frameRowRequested(nearest);
    setStatusMessage(scope == QStringLiteral("related")
        ? tr("关联报文：%1 条（仅统计已保留记录）").arg(frameCount())
        : tr("同会话上下文：%1 条，按事件时间定位；时间接近不代表请求关联").arg(frameCount()));
}

void CommunicationLogController::showRelatedEvents()
{
    const auto *frame = m_frameModel.recordBySequence(m_selectedFrameSequence);
    if (!frame || frame->correlationId.isEmpty()) {
        setErrorMessage(tr("当前报文没有可定位的关联编号"));
        return;
    }
    if (frame->protocol.isEmpty() || frame->channelId.isEmpty() || frame->sessionId.isEmpty()) {
        setErrorMessage(tr("当前报文缺少明确的会话身份，无法定位关联事件"));
        return;
    }
    const QString protocol = frame->protocol;
    const QString channel = frame->channelId;
    const QString session = frame->sessionId;
    const QString correlation = frame->correlationId;
    // 报文搜索常使用原始字节，目标事件不一定包含这些字节；只保留明确的来源与关联身份。
    resetEventFilters();
    m_eventModel.setAssociationScope(protocol, channel, session);
    m_eventCorrelationFilter = correlation;
    m_eventModel.setCorrelationFilter(correlation);
    emit eventFilterChanged();
    emit viewRequested(0);
    setErrorMessage({});
    setStatusMessage(tr("正在显示关联事件：%1").arg(correlation));
}

void CommunicationLogController::clearCorrelationFilter()
{
    setFollowSelectedEvent(false);
    m_eventCorrelationFilter.clear();
    m_frameCorrelationFilter.clear();
    m_eventModel.setCorrelationFilter({});
    m_eventModel.setAssociationScope({}, {}, {});
    m_frameModel.setCorrelationFilter({});
    m_frameModel.setSequenceFilter({});
    emit eventFilterChanged();
    emit frameFilterChanged();
    setStatusMessage(tr("关联筛选已清除"));
}

void CommunicationLogController::acknowledgePendingCounts(bool events, bool frames)
{
    if ((!events || m_newEventCount == 0) && (!frames || m_newFrameCount == 0))
        return;
    if (events)
        m_newEventCount = 0;
    if (frames)
        m_newFrameCount = 0;
    emit pendingStateChanged();
}

void CommunicationLogController::dismissErrorMessage()
{
    setErrorMessage({});
}

bool CommunicationLogController::exportCurrent(const QString &recordKind,
                                                const QUrl &fileUrl,
                                                const QString &formatName)
{
    return prepareExport(recordKind) && exportPrepared(fileUrl, formatName);
}

QVariantMap CommunicationLogController::exportContext(const QString &scope) const
{
    const QVariantMap filters{
        {QStringLiteral("channel"), m_channelFilter}, {QStringLiteral("session"), m_sessionFilter},
        {QStringLiteral("sessionGroup"), m_sessionGroupFilter},
        {QStringLiteral("eventSearch"), m_eventSearchText}, {QStringLiteral("eventSeverity"), m_eventSeverityFilter},
        {QStringLiteral("eventCategory"), m_eventCategoryFilter}, {QStringLiteral("eventCorrelation"), m_eventCorrelationFilter},
        {QStringLiteral("frameSearch"), m_frameSearchText}, {QStringLiteral("frameDirection"), m_frameDirectionFilter},
        {QStringLiteral("frameLayer"), m_frameLayerFilter}, {QStringLiteral("frameFunction"), m_frameFunctionFilter},
        {QStringLiteral("frameCorrelation"), m_frameCorrelationFilter}, {QStringLiteral("frameViewScope"), m_frameViewScope},
        {QStringLiteral("selectedEventSequence"), QString::number(m_selectedEventSequence)},
        {QStringLiteral("eventModel"), m_eventModel.filterState()},
        {QStringLiteral("frameModel"), m_frameModel.filterState()}};
    const auto counts = [](int retained, int pending, quint64 queueOmitted, quint64 capacityOmitted,
                           quint64 cleared, quint64 previouslyOmitted, quint64 nextSequence) {
        return QVariantMap{
            {QStringLiteral("retained"), retained}, {QStringLiteral("pending"), pending},
            {QStringLiteral("queueOmittedSinceClear"), QString::number(queueOmitted)},
            {QStringLiteral("capacityOmittedSinceClear"), QString::number(capacityOmitted)},
            {QStringLiteral("omittedBeforeClear"), QString::number(previouslyOmitted)},
            {QStringLiteral("cleared"), QString::number(cleared)},
            {QStringLiteral("lastAssignedSequence"), QString::number(nextSequence - 1)}};
    };
    QVariantMap context{
        {QStringLiteral("capturedAtUtc"), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
        {QStringLiteral("protocolDisplayName"), m_protocolDisplayName},
        {QStringLiteral("scope"), scope}, {QStringLiteral("paused"), m_paused},
        {QStringLiteral("filters"), filters},
        {QStringLiteral("completeness"), QStringLiteral("bounded-cache; not a complete network capture")},
        {QStringLiteral("captureBoundary"), QStringLiteral("records delivered to the log controller")},
        {QStringLiteral("events"), counts(eventTotalCount(), pendingEventCount(), m_queueOmittedEvents,
            m_eventModel.discardedCount(), m_clearedEvents, m_previousOmittedEvents, m_nextEventSequence)},
        {QStringLiteral("frames"), counts(frameTotalCount(), pendingFrameCount(), m_queueOmittedFrames,
            m_frameModel.discardedCount(), m_clearedFrames, m_previousOmittedFrames, m_nextFrameSequence)}};
    if (m_offline) {
        context.insert(QStringLiteral("sourceContext"), m_offlineContext);
        context.insert(QStringLiteral("captureBoundary"), QStringLiteral("records loaded from an offline log file"));
        context.insert(QStringLiteral("completeness"), QStringLiteral("offline file; completeness is described by sourceContext"));
        const auto lastSequence = [](const auto &records) {
            quint64 result = 0;
            for (const auto &record : records)
                result = qMax(result, record.sequence);
            return QString::number(result);
        };
        auto events = context.value(QStringLiteral("events")).toMap();
        auto frames = context.value(QStringLiteral("frames")).toMap();
        events.insert(QStringLiteral("lastAssignedSequence"), lastSequence(m_eventModel.retainedRecords()));
        frames.insert(QStringLiteral("lastAssignedSequence"), lastSequence(m_frameModel.retainedRecords()));
        context.insert(QStringLiteral("events"), events);
        context.insert(QStringLiteral("frames"), frames);
    }
    return context;
}

bool CommunicationLogController::prepareExport(const QString &recordKind)
{
    if (exporting()) {
        setErrorMessage(tr("已有导出任务正在进行"));
        return false;
    }
    discardPreparedExport();
    const QString kind = recordKind.toLower();
    const bool events = kind == QStringLiteral("events");
    const bool frames = kind == QStringLiteral("frames");
    if (!events && !frames) {
        setErrorMessage(tr("不支持的记录类型：%1").arg(recordKind));
        return false;
    }
    CommunicationLogSnapshot snapshot;
    snapshot.kind = kind;
    snapshot.context = exportContext(QStringLiteral("filtered-displayed-records"));
    if (events)
        snapshot.events = m_eventModel.visibleRecords();
    else
        snapshot.frames = m_frameModel.visibleRecords();
    if (snapshot.events.isEmpty() && snapshot.frames.isEmpty()) {
        setErrorMessage(tr("当前筛选结果没有可导出的记录；现场快照可包含尚未显示的记录"));
        return false;
    }
    m_preparedExport = std::move(snapshot);
    m_exportFailed = false;
    setErrorMessage({});
    emit preparedExportChanged();
    return true;
}

bool CommunicationLogController::exportPrepared(const QUrl &fileUrl, const QString &formatName)
{
    if (!m_preparedExport) {
        setErrorMessage(tr("没有待保存的日志快照，请重新发起导出"));
        return false;
    }
    CommunicationLogExporter::Format format;
    if (!CommunicationLogExporter::formatFromName(formatName, &format)) {
        setErrorMessage(tr("不支持的导出格式：%1").arg(formatName));
        return false;
    }
    if (!startExport(*m_preparedExport, fileUrl, format))
        return false;
    m_exportingPrepared = true;
    return true;
}

void CommunicationLogController::discardPreparedExport()
{
    if (!m_preparedExport)
        return;
    m_preparedExport.reset();
    emit preparedExportChanged();
}

bool CommunicationLogController::preparedExportPcapExportAvailable() const
{
    return m_preparedExport && m_preparedExport->kind == QStringLiteral("frames")
        && CommunicationLogExporter::validateFrames(m_preparedExport->frames, QStringLiteral("snapshot.pcap"),
            CommunicationLogExporter::Format::Pcap);
}

bool CommunicationLogController::preparedExportCaptureExportAvailable() const
{
    return m_preparedExport && m_preparedExport->kind == QStringLiteral("frames")
        && CommunicationLogExporter::validateFrames(m_preparedExport->frames, QStringLiteral("snapshot.pcapng"),
            CommunicationLogExporter::Format::PcapNg);
}

CommunicationLogSnapshot CommunicationLogController::diagnosticSnapshot() const
{
    CommunicationLogSnapshot snapshot;
    snapshot.kind = QStringLiteral("snapshot");
    snapshot.context = exportContext(QStringLiteral("all-retained-and-pending-records"));
    snapshot.events = m_eventModel.retainedRecords();
    snapshot.frames = m_frameModel.retainedRecords();
    for (const auto &record : m_pendingEvents)
        snapshot.events.append(record);
    for (const auto &record : m_pendingFrames)
        snapshot.frames.append(record);
    return snapshot;
}

bool CommunicationLogController::captureSnapshot()
{
    auto snapshot = diagnosticSnapshot();
    if (snapshot.events.isEmpty() && snapshot.frames.isEmpty()) {
        setErrorMessage(tr("没有可保存的事件或报文"));
        return false;
    }
    m_snapshot = std::move(snapshot);
    m_exportFailed = false;
    setErrorMessage({});
    emit snapshotChanged();
    return true;
}

QString CommunicationLogController::snapshotSummary() const
{
    if (!m_snapshot)
        return {};
    if (m_snapshot->context.contains(QStringLiteral("sourceContext")))
        return tr("已冻结离线日志：事件 %1 条、报文 %2 条，不受当前筛选影响。\n"
                  "原始采集的省略、清空、录制错误和保存范围见“来源与范围”；此快照不能恢复源文件中缺失的数据。")
            .arg(m_snapshot->events.size()).arg(m_snapshot->frames.size());
    const auto eventCounts = m_snapshot->context.value(QStringLiteral("events")).toMap();
    const auto frameCounts = m_snapshot->context.value(QStringLiteral("frames")).toMap();
    const auto omitted = [](const QVariantMap &counts) {
        return counts.value(QStringLiteral("queueOmittedSinceClear")).toULongLong()
            + counts.value(QStringLiteral("capacityOmittedSinceClear")).toULongLong()
            + counts.value(QStringLiteral("omittedBeforeClear")).toULongLong();
    };
    return tr("已冻结 %1\n事件 %2 条、报文 %3 条，包含待刷新记录；不受当前筛选影响。\n"
              "已省略：事件 %4 条、报文 %5 条；已清空：事件 %6 条、报文 %7 条。\n"
              "仅保存当前仍保留的记录，不能恢复已省略或清空的内容。")
        .arg(m_snapshot->context.value(QStringLiteral("capturedAtUtc")).toString())
        .arg(m_snapshot->events.size()).arg(m_snapshot->frames.size())
        .arg(omitted(eventCounts)).arg(omitted(frameCounts))
        .arg(eventCounts.value(QStringLiteral("cleared")).toString(),
             frameCounts.value(QStringLiteral("cleared")).toString());
}

bool CommunicationLogController::exportSnapshot(const QUrl &fileUrl)
{
    if (!m_snapshot) {
        setErrorMessage(tr("请先保存现场快照"));
        return false;
    }
    return startExport(*m_snapshot, fileUrl, CommunicationLogExporter::Format::Json);
}

void CommunicationLogController::discardSnapshot()
{
    if (!m_snapshot)
        return;
    m_snapshot.reset();
    emit snapshotChanged();
}

void CommunicationLogController::replaceOfflineRecords(CommunicationLogSnapshot snapshot)
{
    m_flushTimer.stop();
    m_offline = true;
    m_offlineContext = std::move(snapshot.context);
    m_pendingEvents.clear();
    m_pendingFrames.clear();
    m_eventModel.clear();
    m_frameModel.clear();
    m_fieldModel.clear();
    m_selectedEventSequence = 0;
    m_selectedFrameSequence = 0;
    m_queueOmittedEvents = m_queueOmittedFrames = 0;
    m_newEventCount = m_newFrameCount = 0;
    m_clearedEvents = m_clearedFrames = 0;
    m_previousOmittedEvents = m_previousOmittedFrames = 0;
    m_nextEventSequence = m_nextFrameSequence = 1;
    // 离线数据受 Reader 的输入上限约束；浏览偏好不得再次裁掉已导入的证据。
    m_eventModel.setCapacity(qMax(1, int(snapshot.events.size())), qMax(1, int(snapshot.events.size())));
    m_frameModel.setCapacity(qMax(1, int(snapshot.frames.size())), qMax(1, int(snapshot.frames.size())));
    for (const auto &record : snapshot.events)
        m_nextEventSequence = qMax(m_nextEventSequence,
            record.sequence == std::numeric_limits<quint64>::max() ? record.sequence : record.sequence + 1);
    for (const auto &record : snapshot.frames)
        m_nextFrameSequence = qMax(m_nextFrameSequence,
            record.sequence == std::numeric_limits<quint64>::max() ? record.sequence : record.sequence + 1);
    resetFilters();
    setFrameViewScope(QStringLiteral("all"));
    setPaused(false);
    discardSnapshot();
    discardPreparedExport();
    m_eventModel.appendBatch(std::move(snapshot.events));
    m_frameModel.appendBatch(std::move(snapshot.frames));
    setErrorMessage({});
    setStatusMessage(tr("离线日志：事件 %1 条，报文 %2 条").arg(eventTotalCount()).arg(frameTotalCount()));
    emit offlineChanged();
    emit selectedEventChanged();
    emit selectedFrameChanged();
    emit pendingStateChanged();
    emit countsChanged();
    emit optionsChanged();
}

void CommunicationLogController::loadLogSettings()
{
    QSettings settings;
    settings.beginGroup(QString::fromLatin1(logSettingsGroup));
    QVariantMap values;
    for (const auto &key : settings.childKeys()) values.insert(key, settings.value(key));
    m_retainedEventLimit = qBound(minimumRetainedRows,
        values.value(QStringLiteral("retainedEvents"), m_retainedEventLimit).toInt(),
        maximumRetainedRows);
    m_retainedFrameLimit = qBound(minimumRetainedRows,
        values.value(QStringLiteral("retainedFrames"), m_retainedFrameLimit).toInt(),
        maximumRetainedRows);
    // 分卷阈值只影响文件切分，不做成界面项；收敛范围避免配成 0 或过大。
    m_recordingPartBytes = qBound<qint64>(64 * 1024,
        values.value(QStringLiteral("recordingPartBytes"), m_recordingPartBytes).toLongLong(),
        1024LL * 1024 * 1024);
    const QString directory = values.value(QStringLiteral("exportDirectory")).toString();
    if (!directory.isEmpty())
        m_exportDirectory = QUrl::fromLocalFile(directory);
    applyRetainedLimits();
}

void CommunicationLogController::applyRetainedLimits()
{
    if (m_offline)
        return;
    m_eventModel.setCapacity(m_retainedEventLimit, trimmedRowsFor(m_retainedEventLimit));
    m_frameModel.setCapacity(m_retainedFrameLimit, trimmedRowsFor(m_retainedFrameLimit));
}

void CommunicationLogController::persistLogSettings()
{
    QSettings settings;
    settings.beginGroup(QString::fromLatin1(logSettingsGroup));
    settings.setValue(QStringLiteral("retainedEvents"), m_retainedEventLimit);
    settings.setValue(QStringLiteral("retainedFrames"), m_retainedFrameLimit);
    settings.setValue(QStringLiteral("recordingPartBytes"), m_recordingPartBytes);
    settings.setValue(QStringLiteral("exportDirectory"), m_exportDirectory.toLocalFile());
}

QString CommunicationLogController::recordingBaseDirectory() const
{
    const QString exportPath = m_exportDirectory.toLocalFile();
    if (!exportPath.isEmpty())
        return exportPath;
    const QString appData =
        QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    return QDir(appData).filePath(QStringLiteral("communicationlog/recordings"));
}

QString CommunicationLogController::startRecording()
{
    if (offline())
        return tr("离线日志不能开始连续录制。");
    if (m_recorder.active())
        return tr("已有一段连续录制在进行，请先停止。");
    QString error;
    if (!m_recorder.start(recordingBaseDirectory(), m_protocolDisplayName,
                          m_recordingPartBytes, &error)) {
        setErrorMessage(error);
        emit recordingChanged();
        return error;
    }
    setErrorMessage({});
    setStatusMessage(tr("已开始连续录制：%1")
                         .arg(QDir::toNativeSeparators(m_recorder.directory())));
    m_recordingTimer.start();
    emit recordingChanged();
    emit recordingProgress();
    return {};
}

void CommunicationLogController::stopRecording()
{
    m_recorder.stop();
    m_recordingTimer.stop();
    if (!m_recorder.summary().isEmpty())
        setStatusMessage(m_recorder.summary());
    if (m_recorder.failedState())
        setErrorMessage(m_recorder.errorString());
    emit recordingChanged();
    emit recordingProgress();
}


void CommunicationLogController::setRetainedEventLimit(int limit)
{
    if (m_offline)
        return;
    limit = qBound(minimumRetainedRows, limit, maximumRetainedRows);
    if (limit == m_retainedEventLimit)
        return;
    m_retainedEventLimit = limit;
    // 降低上限时立即裁剪，界面上的“已保留条数”不会等到下一次入队才更新。
    applyRetainedLimits();
    persistLogSettings();
    emit retainedLimitsChanged();
}

void CommunicationLogController::setRetainedFrameLimit(int limit)
{
    if (m_offline)
        return;
    limit = qBound(minimumRetainedRows, limit, maximumRetainedRows);
    if (limit == m_retainedFrameLimit)
        return;
    m_retainedFrameLimit = limit;
    applyRetainedLimits();
    persistLogSettings();
    emit retainedLimitsChanged();
}

void CommunicationLogController::setExportDirectory(const QUrl &directory)
{
    const QString path = directory.isLocalFile()
        ? QDir::cleanPath(directory.toLocalFile()) : QString();
    // 只接受已存在的目录；清空表示回到系统默认位置。
    if (!path.isEmpty() && !QFileInfo(path).isDir())
        return;
    if (path == m_exportDirectory.toLocalFile())
        return;
    m_exportDirectory = path.isEmpty() ? QUrl() : QUrl::fromLocalFile(path);
    persistLogSettings();
    emit exportDirectoryChanged();
}

void CommunicationLogController::rememberExportDirectory(const QString &filePath)
{
    const QString directory = QFileInfo(filePath).absolutePath();
    if (directory.isEmpty() || directory == m_exportDirectory.toLocalFile())
        return;
    m_exportDirectory = QUrl::fromLocalFile(directory);
    persistLogSettings();
    emit exportDirectoryChanged();
}

bool CommunicationLogController::startExport(const CommunicationLogSnapshot &snapshot,
                                             const QUrl &fileUrl,
                                             CommunicationLogExporter::Format format)
{
    if (exporting()) {
        setErrorMessage(tr("已有导出任务正在进行"));
        return false;
    }
    if (!fileUrl.isLocalFile()) {
        setErrorMessage(tr("请选择本地导出文件"));
        return false;
    }
    const QString path = fileUrl.toLocalFile();
    QString error;
    const bool valid = snapshot.kind == QStringLiteral("events")
        ? CommunicationLogExporter::validateEvents(snapshot.events, path, format, &error)
        : snapshot.kind == QStringLiteral("frames") || snapshot.events.isEmpty()
            ? CommunicationLogExporter::validateFrames(snapshot.frames, path, format, &error)
            : CommunicationLogExporter::validateEvents(snapshot.events, path, format, &error);
    if (!valid) {
        setErrorMessage(error);
        return false;
    }
    m_exportFailed = false;
    m_exportingPrepared = false;
    // 记住实际导出位置，下次打开对话框从同一目录开始。
    rememberExportDirectory(path);
    setErrorMessage({});
    setStatusMessage(tr("正在保存已冻结的日志…"));
    m_exportCoordinator.startSnapshotExport(snapshot, path, format);
    return true;
}

void CommunicationLogController::scheduleFlush()
{
    if (!m_paused && !m_flushTimer.isActive()
        && (!m_pendingEvents.isEmpty() || !m_pendingFrames.isEmpty())) {
        m_flushTimer.start();
    }
}

void CommunicationLogController::flushPending()
{
    QVector<CommunicationEventRecord> events;
    QVector<ProtocolFrameRecord> frames;
    events.reserve(qMin(m_batchSize, m_pendingEvents.size()));
    frames.reserve(qMin(m_batchSize, m_pendingFrames.size()));
    for (int i = 0; i < m_batchSize && !m_pendingEvents.isEmpty(); ++i)
        events.append(m_pendingEvents.dequeue());
    for (int i = 0; i < m_batchSize && !m_pendingFrames.isEmpty(); ++i)
        frames.append(m_pendingFrames.dequeue());
    m_eventModel.appendBatch(std::move(events));
    m_frameModel.appendBatch(std::move(frames));
    emit pendingStateChanged();
    if (!m_pendingEvents.isEmpty() || !m_pendingFrames.isEmpty())
        scheduleFlush();
}

void CommunicationLogController::updateScopeFilters()
{
    m_eventModel.setScopeFilter(m_channelFilter, m_sessionFilter, m_sessionGroupFilter);
    m_frameModel.setScopeFilter(m_channelFilter, m_sessionFilter, m_sessionGroupFilter);
}

void CommunicationLogController::setStatusMessage(const QString &message)
{
    if (m_statusMessage == message)
        return;
    m_statusMessage = message;
    emit statusMessageChanged();
}

void CommunicationLogController::setErrorMessage(const QString &message)
{
    const QString displayedMessage = message.isEmpty() && m_recorder.failedState()
        ? m_recorder.errorString() : message;
    if (m_errorMessage == displayedMessage)
        return;
    m_errorMessage = displayedMessage;
    emit errorMessageChanged();
}

bool CommunicationLogController::validateEvent(const CommunicationEventRecord &record,
                                               QString *error) const
{
    if (record.protocol.trimmed().isEmpty())
        *error = tr("通信事件缺少协议标识");
    else if (record.channelId.trimmed().isEmpty())
        *error = tr("通信事件缺少通道标识");
    else if (record.severity.trimmed().isEmpty())
        *error = tr("通信事件缺少严重级别");
    else if (record.categoryKey.trimmed().isEmpty())
        *error = tr("通信事件缺少分类键");
    else if (record.summary.trimmed().isEmpty())
        *error = tr("通信事件摘要为空");
    else
        return true;
    return false;
}

bool CommunicationLogController::validateFrame(const ProtocolFrameRecord &record,
                                               QString *error) const
{
    if (record.protocol.trimmed().isEmpty())
        *error = tr("报文记录缺少协议标识");
    else if (record.channelId.trimmed().isEmpty())
        *error = tr("报文记录缺少通道标识");
    else if (record.direction.compare(QStringLiteral("RX"), Qt::CaseInsensitive) != 0
             && record.direction.compare(QStringLiteral("TX"), Qt::CaseInsensitive) != 0
             && record.direction.compare(QStringLiteral("Unknown"), Qt::CaseInsensitive) != 0)
        *error = tr("报文方向必须是 RX、TX 或 Unknown");
    else if (record.layerKey.trimmed().isEmpty())
        *error = tr("报文记录缺少协议层标识");
    else if (record.functionKey.trimmed().isEmpty())
        *error = tr("报文记录缺少消息类型键");
    else if (record.rawBytes.isEmpty() && record.fullDataAvailable)
        *error = tr("完整原始报文不能为空");
    else
        return true;
    return false;
}
