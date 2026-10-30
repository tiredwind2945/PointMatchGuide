#include "ui/qml/models/communicationlogmodels.h"
#include "logging/communication/communicationlogcopytext.h"

#include <QRegularExpression>

#include <algorithm>

namespace {
QString timestampText(const QDateTime &utc)
{
    if (!utc.isValid())
        return QStringLiteral("--:--:--.---");
    return utc.toLocalTime().toString(QStringLiteral("HH:mm:ss.zzz"));
}

bool contains(const QString &value, const QString &needle)
{
    return value.contains(needle, Qt::CaseInsensitive);
}

bool metadataContains(const QVariantMap &metadata, const QString &needle)
{
    // 显式遍历容器，避免深层上下文递归耗尽调用栈，也不为每条事件生成整份 JSON。
    QList<QVariant> pending{metadata};
    while (!pending.isEmpty()) {
        const QVariant value = pending.takeLast();
        switch (value.metaType().id()) {
        case QMetaType::QVariantMap: {
            const auto map = value.toMap();
            for (auto it = map.cbegin(); it != map.cend(); ++it) {
                if (contains(it.key(), needle)) return true;
                pending.append(it.value());
            }
            break;
        }
        case QMetaType::QVariantHash: {
            const auto hash = value.toHash();
            for (auto it = hash.cbegin(); it != hash.cend(); ++it) {
                if (contains(it.key(), needle)) return true;
                pending.append(it.value());
            }
            break;
        }
        case QMetaType::QVariantList:
            pending.append(value.toList());
            break;
        case QMetaType::QStringList:
            for (const auto &text : value.toStringList())
                if (contains(text, needle)) return true;
            break;
        default:
            if (contains(CommunicationLogText::metadataValueText(value), needle)) return true;
            break;
        }
    }
    return false;
}

template<typename Record, typename Key, typename Label>
QVariantMap optionLabels(const QVector<Record> &records, Key key, Label label)
{
    QVariantMap result;
    for (const auto &record : records) {
        const QString id = key(record);
        if (!id.isEmpty())
            result.insert(id, label(record).isEmpty() ? id : label(record));
    }
    return result;
}

template<typename Record>
QVariantMap sessionLabelsFor(const QVector<Record> &records, const QString &channel, const QString &groupId)
{
    QVariantMap result;
    for (const auto &record : records) {
        if (record.sessionId.isEmpty() || (!channel.isEmpty() && channel != record.channelId))
            continue;
        if (!groupId.isEmpty() && record.metadata.value(QStringLiteral("sessionGroupId")).toString() != groupId)
            continue;
        const QString label = record.remoteEndpoint.isEmpty()
            ? record.sessionId : record.remoteEndpoint + QStringLiteral(" · ") + record.sessionId;
        const QString provided = record.metadata.value(QStringLiteral("sessionLabel")).toString();
        // Events may omit endpoints; don't replace a useful frame endpoint with a bare ID.
        if (!result.contains(record.sessionId) || !record.remoteEndpoint.isEmpty())
            result.insert(record.sessionId, provided.isEmpty() ? label : provided);
    }
    return result;
}

template<typename Record, typename Value>
QStringList distinctOptions(const QVector<Record> &records, Value value)
{
    QSet<QString> seen;
    QStringList options;
    for (const Record &record : records) {
        const QString item = value(record).trimmed();
        if (!item.isEmpty() && !seen.contains(item)) {
            seen.insert(item);
            options.append(item);
        }
    }
    options.sort(Qt::CaseInsensitive);
    return options;
}

bool isHexDigit(QChar character)
{
    const char digit = character.toLower().toLatin1();
    return (digit >= '0' && digit <= '9') || (digit >= 'a' && digit <= 'f');
}

int hexDigitValue(QChar character)
{
    const char digit = character.toLower().toLatin1();
    return digit >= '0' && digit <= '9' ? digit - '0' : digit - 'a' + 10;
}

// 只有纯十六进制搜索文本才可能命中原始字节，其他文本不必生成十六进制副本。
bool isHexSearchText(const QString &text)
{
    for (const QChar &character : text) {
        if (!isHexDigit(character))
            return false;
    }
    return !text.isEmpty();
}

// 直接在字节上比对半字节，避免为每条报文生成完整十六进制字符串。
bool hexContains(const QByteArray &bytes, const QString &hexText)
{
    const int digits = hexText.size();
    if (digits == 0)
        return true;
    const int nibbleCount = bytes.size() * 2;
    if (digits > nibbleCount)
        return false;
    const auto nibbleAt = [&bytes](int index) {
        const uchar value = uchar(bytes.at(index / 2));
        return index % 2 == 0 ? int(value >> 4) : int(value & 0x0f);
    };
    for (int start = 0; start + digits <= nibbleCount; ++start) {
        int offset = 0;
        while (offset < digits && nibbleAt(start + offset) == hexDigitValue(hexText.at(offset)))
            ++offset;
        if (offset == digits)
            return true;
    }
    return false;
}

// 抓包导出要求完整原始帧与有效链路类型同时具备。
bool captureCapable(const ProtocolFrameRecord &record)
{
    return record.fullDataAvailable && !record.rawBytes.isEmpty()
        && record.captureLinkType >= 0 && record.captureLinkType <= 0xffff;
}

// 同一会话/分类/功能在补充展示字段后需要刷新标签，因此把两者组合成键值。
QString composedOptionKey(const QString &id, const QString &detail)
{
    return id.isEmpty() || detail.isEmpty() ? QString() : id + QLatin1Char('\n') + detail;
}
}

CommunicationEventModel::CommunicationEventModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

QVariantMap CommunicationEventModel::categoryLabels() const
{
    return optionLabels(m_records, [](const auto &r) { return r.categoryKey; },
                        [](const auto &r) { return r.categoryLabel; });
}

QVariantMap CommunicationEventModel::sessionLabels(const QString &channelId, const QString &groupId) const
{
    return sessionLabelsFor(m_records, channelId, groupId);
}

QVariantMap ProtocolFrameModel::layerLabels() const
{
    return optionLabels(m_records, [](const auto &r) { return r.layerKey; },
                        [](const auto &r) { return r.layerLabel; });
}

QVariantMap ProtocolFrameModel::functionLabels() const
{
    return optionLabels(m_records, [](const auto &r) { return r.functionKey; },
                        [](const auto &r) { return r.functionLabel; });
}

QVariantMap ProtocolFrameModel::sessionLabels(const QString &channelId, const QString &groupId) const
{
    return sessionLabelsFor(m_records, channelId, groupId);
}

int CommunicationEventModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_visibleRows.size();
}

QVariant CommunicationEventModel::data(const QModelIndex &index, int role) const
{
    const CommunicationEventRecord *record = recordAt(index.row());
    if (!record || index.column() != 0)
        return {};
    switch (role) {
    case SequenceRole: return QVariant::fromValue(record->sequence);
    case TimestampTextRole: return timestampText(record->observedAtUtc);
    case MonotonicOffsetRole: return record->monotonicOffsetUs;
    case ProtocolRole: return record->protocol;
    case ChannelIdRole: return record->channelId;
    case SessionIdRole: return record->sessionId;
    case LocalEndpointRole: return record->localEndpoint;
    case RemoteEndpointRole: return record->remoteEndpoint;
    case SeverityRole: return record->severity;
    case CategoryKeyRole: return record->categoryKey;
    case CategoryLabelRole: return record->categoryLabel;
    case SummaryRole: return record->summary;
    case DetailRole: return record->detail;
    case SourceTextRole: return record->sourceText;
    case CorrelationIdRole: return record->correlationId;
    case HasRelatedFramesRole: return !record->relatedFrameIds.isEmpty()
        || !record->correlationId.isEmpty();
    case SelectedRole: return m_selectedSequences.contains(record->sequence);
    default: return {};
    }
}

QHash<int, QByteArray> CommunicationEventModel::roleNames() const
{
    return {{SequenceRole, "sequence"}, {TimestampTextRole, "timestampText"},
            {MonotonicOffsetRole, "monotonicOffsetUs"}, {ProtocolRole, "protocol"},
            {ChannelIdRole, "channelId"}, {SessionIdRole, "sessionId"},
            {LocalEndpointRole, "localEndpoint"}, {RemoteEndpointRole, "remoteEndpoint"},
            {SeverityRole, "severity"}, {CategoryKeyRole, "categoryKey"},
            {CategoryLabelRole, "categoryLabel"}, {SummaryRole, "summary"},
            {DetailRole, "detail"}, {SourceTextRole, "sourceText"},
            {CorrelationIdRole, "correlationId"},
            {HasRelatedFramesRole, "hasRelatedFrames"}, {SelectedRole, "selected"}};
}

bool CommunicationEventModel::noteOptionKeys(const CommunicationEventRecord &record)
{
    bool changed = false;
    const QStringList keys = {record.channelId,
                              record.sessionId,
                              composedOptionKey(QStringLiteral("session-group"), record.metadata.value(QStringLiteral("sessionGroupId")).toString()),
                              composedOptionKey(record.metadata.value(QStringLiteral("sessionGroupId")).toString(),
                                                record.metadata.value(QStringLiteral("sessionGroupLabel")).toString()),
                              composedOptionKey(record.sessionId, record.metadata.value(QStringLiteral("sessionLabel")).toString()),
                              composedOptionKey(record.sessionId, record.remoteEndpoint),
                              record.severity,
                              record.categoryKey,
                              composedOptionKey(record.categoryKey, record.categoryLabel)};
    for (const QString &key : keys) {
        if (!key.isEmpty() && !m_optionKeys.contains(key)) {
            m_optionKeys.insert(key);
            changed = true;
        }
    }
    return changed;
}

void CommunicationEventModel::appendBatch(QVector<CommunicationEventRecord> records)
{
    if (records.isEmpty())
        return;
    const int firstNewRow = m_records.size();
    bool optionsWereExtended = false;
    for (const CommunicationEventRecord &record : records)
        optionsWereExtended |= noteOptionKeys(record);
    m_records += std::move(records);

    bool selectionWasDiscarded = false;
    if (m_records.size() > m_maximumRows) {
        // 头部裁剪会移动全部可见行下标，只能整体重建。
        const int discard = m_records.size() - m_trimmedRows;
        for (int i = 0; i < discard; ++i)
            selectionWasDiscarded |= m_selectedSequences.remove(m_records.at(i).sequence);
        m_records.erase(m_records.begin(), m_records.begin() + discard);
        m_discardedCount += quint64(discard);
        // 裁剪可能移除某个键值的最后一条记录：重建键值集合，避免选项陈旧或集合无限增长。
        m_optionKeys.clear();
        for (const CommunicationEventRecord &record : m_records)
            noteOptionKeys(record);
        optionsWereExtended = true;
        emit discardedCountChanged();
        rebuildVisible();
    } else {
        // 只追加不裁剪时逐行增量插入，避免整表 reset 打断委托、滚动锚点和键盘当前项。
        QVector<int> addedRows;
        addedRows.reserve(m_records.size() - firstNewRow);
        for (int row = firstNewRow; row < m_records.size(); ++row) {
            if (matches(m_records.at(row)))
                addedRows.append(row);
        }
        if (!addedRows.isEmpty()) {
            const int firstVisibleRow = m_visibleRows.size();
            beginInsertRows(QModelIndex(), firstVisibleRow, firstVisibleRow + addedRows.size() - 1);
            m_visibleRows += addedRows;
            endInsertRows();
            emit countChanged();
        }
    }
    emit totalCountChanged();
    if (selectionWasDiscarded)
        emit selectionChanged();
    if (optionsWereExtended)
        emit optionsChanged();
}

void CommunicationEventModel::clear()
{
    if (m_records.isEmpty() && m_discardedCount == 0)
        return;
    beginResetModel();
    m_records.clear();
    m_visibleRows.clear();
    m_selectedSequences.clear();
    m_selectionAnchor = -1;
    m_discardedCount = 0;
    m_optionKeys.clear();
    endResetModel();
    emit countChanged();
    emit totalCountChanged();
    emit selectionChanged();
    emit discardedCountChanged();
    emit optionsChanged();
}

void CommunicationEventModel::setCapacity(int maximumRows, int trimmedRows)
{
    maximumRows = qMax(1, maximumRows);
    trimmedRows = qBound(1, trimmedRows, maximumRows);
    m_maximumRows = maximumRows;
    m_trimmedRows = trimmedRows;
    if (m_records.size() > m_maximumRows) {
        const int discard = m_records.size() - m_trimmedRows;
        bool selectionWasDiscarded = false;
        for (int i = 0; i < discard; ++i)
            selectionWasDiscarded |= m_selectedSequences.remove(m_records.at(i).sequence);
        m_records.erase(m_records.begin(), m_records.begin() + discard);
        m_discardedCount += quint64(discard);
        m_optionKeys.clear();
        for (const CommunicationEventRecord &record : m_records)
            noteOptionKeys(record);
        emit discardedCountChanged();
        emit totalCountChanged();
        rebuildVisible();
        if (selectionWasDiscarded)
            emit selectionChanged();
        emit optionsChanged();
    }
}

void CommunicationEventModel::setScopeFilter(const QString &channelId,
                                             const QString &sessionId, const QString &groupId)
{
    if (m_channelFilter == channelId && m_sessionFilter == sessionId && m_sessionGroupFilter == groupId)
        return;
    m_channelFilter = channelId;
    m_sessionFilter = sessionId;
    m_sessionGroupFilter = groupId;
    rebuildVisible();
}

void CommunicationEventModel::setAssociationScope(const QString &protocol, const QString &channel,
                                                  const QString &session)
{
    if (m_associationProtocol == protocol && m_associationChannel == channel
        && m_associationSession == session)
        return;
    m_associationProtocol = protocol;
    m_associationChannel = channel;
    m_associationSession = session;
    rebuildVisible();
}

void CommunicationEventModel::setSearchText(const QString &text)
{
    const QString normalized = text.trimmed();
    if (m_searchText == normalized)
        return;
    m_searchText = normalized;
    rebuildVisible();
}

void CommunicationEventModel::setSeverityFilter(const QString &severity)
{
    if (m_severityFilter == severity)
        return;
    m_severityFilter = severity;
    rebuildVisible();
}

void CommunicationEventModel::setAnomaliesOnly(bool enabled)
{
    if (m_anomaliesOnly == enabled)
        return;
    m_anomaliesOnly = enabled;
    rebuildVisible();
}

void CommunicationEventModel::setConnectionChangesOnly(bool enabled)
{
    if (m_connectionChangesOnly == enabled) return;
    m_connectionChangesOnly = enabled;
    rebuildVisible();
}

void CommunicationEventModel::setIncludeServiceEvents(bool enabled)
{
    if (m_includeServiceEvents == enabled) return;
    m_includeServiceEvents = enabled;
    rebuildVisible();
}

void CommunicationEventModel::setCategoryFilter(const QString &categoryKey)
{
    if (m_categoryFilter == categoryKey)
        return;
    m_categoryFilter = categoryKey;
    rebuildVisible();
}

void CommunicationEventModel::setCorrelationFilter(const QString &correlationId)
{
    if (m_correlationFilter == correlationId)
        return;
    m_correlationFilter = correlationId;
    rebuildVisible();
}

void CommunicationEventModel::selectRow(int visibleRow, SelectionMode mode)
{
    const CommunicationEventRecord *record = recordAt(visibleRow);
    if (!record)
        return;
    if (mode == ReplaceSelection) {
        m_selectedSequences = {record->sequence};
        m_selectionAnchor = visibleRow;
    } else if (mode == ToggleSelection) {
        if (m_selectedSequences.contains(record->sequence))
            m_selectedSequences.remove(record->sequence);
        else
            m_selectedSequences.insert(record->sequence);
        m_selectionAnchor = visibleRow;
    } else {
        // 锚点可能来自筛选或裁剪之前的可见行，必须夹到当前可见范围内再取值。
        const int anchor = qBound(0, m_selectionAnchor < 0 ? visibleRow : m_selectionAnchor,
                                  m_visibleRows.size() - 1);
        m_selectedSequences.clear();
        for (int row = qMin(anchor, visibleRow); row <= qMax(anchor, visibleRow); ++row) {
            if (const CommunicationEventRecord *selected = recordAt(row))
                m_selectedSequences.insert(selected->sequence);
        }
    }
    notifySelectionChanged();
}

void CommunicationEventModel::clearSelection()
{
    if (m_selectedSequences.isEmpty())
        return;
    m_selectedSequences.clear();
    m_selectionAnchor = -1;
    notifySelectionChanged();
}

const CommunicationEventRecord *CommunicationEventModel::recordAt(int visibleRow) const
{
    if (visibleRow < 0 || visibleRow >= m_visibleRows.size())
        return nullptr;
    return &m_records.at(m_visibleRows.at(visibleRow));
}

const CommunicationEventRecord *CommunicationEventModel::recordBySequence(
    quint64 sequence) const
{
    const auto found = std::find_if(m_records.cbegin(), m_records.cend(),
                                    [sequence](const auto &record) {
        return record.sequence == sequence;
    });
    return found == m_records.cend() ? nullptr : &*found;
}

QVector<CommunicationEventRecord> CommunicationEventModel::visibleRecords() const
{
    QVector<CommunicationEventRecord> result;
    result.reserve(m_visibleRows.size());
    for (int row : m_visibleRows)
        result.append(m_records.at(row));
    return result;
}

QVector<CommunicationEventRecord> CommunicationEventModel::selectedRecords() const
{
    QVector<CommunicationEventRecord> result;
    for (const CommunicationEventRecord &record : m_records) {
        if (m_selectedSequences.contains(record.sequence))
            result.append(record);
    }
    return result;
}

QStringList CommunicationEventModel::channelOptions() const
{
    return distinctOptions(m_records, [](const auto &record) { return record.channelId; });
}

QStringList CommunicationEventModel::sessionOptions(const QString &channelId, const QString &groupId) const
{
    QVector<CommunicationEventRecord> scoped;
    for (const auto &record : m_records) {
        if ((channelId.isEmpty() || record.channelId == channelId)
            && (groupId.isEmpty() || record.metadata.value(QStringLiteral("sessionGroupId")).toString() == groupId))
            scoped.append(record);
    }
    return distinctOptions(scoped, [](const auto &record) { return record.sessionId; });
}

QStringList CommunicationEventModel::severityOptions() const
{
    return distinctOptions(m_records, [](const auto &record) { return record.severity; });
}

QStringList CommunicationEventModel::categoryOptions() const
{
    return distinctOptions(m_records, [](const auto &record) { return record.categoryKey; });
}

QVariantMap CommunicationEventModel::filterState() const
{
    return {{QStringLiteral("channel"), m_channelFilter}, {QStringLiteral("session"), m_sessionFilter},
            {QStringLiteral("sessionGroup"), m_sessionGroupFilter},
            {QStringLiteral("associationProtocol"), m_associationProtocol},
            {QStringLiteral("associationChannel"), m_associationChannel},
            {QStringLiteral("associationSession"), m_associationSession},
            {QStringLiteral("search"), m_searchText}, {QStringLiteral("severity"), m_severityFilter},
            {QStringLiteral("anomaliesOnly"), m_anomaliesOnly},
            {QStringLiteral("connectionChangesOnly"), m_connectionChangesOnly},
            {QStringLiteral("includeServiceEvents"), m_includeServiceEvents},
            {QStringLiteral("category"), m_categoryFilter}, {QStringLiteral("correlation"), m_correlationFilter}};
}

bool CommunicationEventModel::matches(const CommunicationEventRecord &record) const
{
    if (!m_associationProtocol.isEmpty() && record.protocol != m_associationProtocol)
        return false;
    if (!m_associationChannel.isEmpty() && record.channelId != m_associationChannel)
        return false;
    if (!m_associationSession.isEmpty() && record.sessionId != m_associationSession)
        return false;
    const bool serviceContext = m_includeServiceEvents
        && record.protocol == QStringLiteral("IEC 61850")
        && record.metadata.value(QStringLiteral("eventScope")).toString() == QStringLiteral("service");
    if (!serviceContext) {
        if (!m_channelFilter.isEmpty() && record.channelId != m_channelFilter)
            return false;
        if (!m_sessionFilter.isEmpty() && record.sessionId != m_sessionFilter)
            return false;
        if (!m_sessionGroupFilter.isEmpty()
            && record.metadata.value(QStringLiteral("sessionGroupId")).toString() != m_sessionGroupFilter)
            return false;
    }
    if (!m_severityFilter.isEmpty()
        && record.severity.compare(m_severityFilter, Qt::CaseInsensitive) != 0)
        return false;
    if (m_anomaliesOnly && !record.isAnomaly())
        return false;
    const QString eventKind = record.metadata.value(QStringLiteral("eventKind")).toString();
    if (m_connectionChangesOnly && !serviceContext && eventKind != QStringLiteral("associationConnected")
        && eventKind != QStringLiteral("associationDisconnected")
        && eventKind != QStringLiteral("associationRejected")
        && eventKind != QStringLiteral("localAbortRequested")
        && eventKind != QStringLiteral("disconnectIndication")
        && eventKind != QStringLiteral("rejectionsOmitted")
        && eventKind != QStringLiteral("disconnectIndicationsOmitted"))
        return false;
    if (!m_categoryFilter.isEmpty() && record.categoryKey != m_categoryFilter)
        return false;
    if (!m_correlationFilter.isEmpty() && record.correlationId != m_correlationFilter)
        return false;
    if (m_searchText.isEmpty())
        return true;
    return contains(timestampText(record.observedAtUtc), m_searchText)
        || contains(record.protocol, m_searchText)
        || contains(record.channelId, m_searchText)
        || contains(record.sessionId, m_searchText)
        || contains(record.localEndpoint, m_searchText)
        || contains(record.remoteEndpoint, m_searchText)
        || contains(record.categoryLabel, m_searchText)
        || contains(record.summary, m_searchText)
        || contains(record.detail, m_searchText)
        || contains(record.sourceText, m_searchText)
        || contains(record.correlationId, m_searchText)
        || metadataContains(record.metadata, m_searchText);
}

void CommunicationEventModel::rebuildVisible()
{
    beginResetModel();
    // 可见行整体重排后，旧的键盘/范围选择锚点不再对应同一行。
    m_selectionAnchor = -1;
    m_visibleRows.clear();
    for (int row = 0; row < m_records.size(); ++row) {
        if (matches(m_records.at(row)))
            m_visibleRows.append(row);
    }
    endResetModel();
    emit countChanged();
}

void CommunicationEventModel::notifySelectionChanged()
{
    if (!m_visibleRows.isEmpty())
        emit dataChanged(index(0), index(m_visibleRows.size() - 1), {SelectedRole});
    emit selectionChanged();
}

ProtocolFrameModel::ProtocolFrameModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int ProtocolFrameModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_visibleRows.size();
}

QVariant ProtocolFrameModel::data(const QModelIndex &index, int role) const
{
    const ProtocolFrameRecord *record = recordAt(index.row());
    if (!record || index.column() != 0)
        return {};
    switch (role) {
    case SequenceRole: return QVariant::fromValue(record->sequence);
    case TimestampTextRole: return timestampText(record->observedAtUtc);
    case MonotonicOffsetRole: return record->monotonicOffsetUs;
    case ProtocolRole: return record->protocol;
    case ChannelIdRole: return record->channelId;
    case SessionIdRole: return record->sessionId;
    case LocalEndpointRole: return record->localEndpoint;
    case RemoteEndpointRole: return record->remoteEndpoint;
    case DirectionRole: return record->direction;
    case LayerKeyRole: return record->layerKey;
    case LayerLabelRole: return record->layerLabel;
    case FunctionKeyRole: return record->functionKey;
    case FunctionLabelRole: return record->functionLabel;
    case SummaryRole: return record->summary;
    case OriginalByteCountRole: return record->originalByteCount;
    case PreviewHexRole: return previewHex(*record);
    case PreviewTruncatedRole:
        return m_previewByteLimit <= 0
            ? !record->rawBytes.isEmpty()
            : record->originalByteCount > qMin(m_previewByteLimit, record->rawBytes.size());
    case FullDataAvailableRole: return record->fullDataAvailable;
    case CorrelationIdRole: return record->correlationId;
    case ParseStateRole: return record->parseState;
    case ParseErrorRole: return record->parseError;
    case SelectedRole: return m_selectedSequences.contains(record->sequence);
    default: return {};
    }
}

QHash<int, QByteArray> ProtocolFrameModel::roleNames() const
{
    return {{SequenceRole, "sequence"}, {TimestampTextRole, "timestampText"},
            {MonotonicOffsetRole, "monotonicOffsetUs"}, {ProtocolRole, "protocol"},
            {ChannelIdRole, "channelId"}, {SessionIdRole, "sessionId"},
            {LocalEndpointRole, "localEndpoint"}, {RemoteEndpointRole, "remoteEndpoint"},
            {DirectionRole, "direction"}, {LayerKeyRole, "layerKey"},
            {LayerLabelRole, "layerLabel"}, {FunctionKeyRole, "functionKey"},
            {FunctionLabelRole, "functionLabel"}, {SummaryRole, "summary"},
            {OriginalByteCountRole, "originalByteCount"}, {PreviewHexRole, "previewHex"},
            {PreviewTruncatedRole, "previewTruncated"},
            {FullDataAvailableRole, "fullDataAvailable"},
            {CorrelationIdRole, "correlationId"}, {ParseStateRole, "parseState"},
            {ParseErrorRole, "parseError"}, {SelectedRole, "selected"}};
}

bool ProtocolFrameModel::noteOptionKeys(const ProtocolFrameRecord &record)
{
    bool changed = false;
    const QStringList keys = {record.channelId,
                              record.sessionId,
                              composedOptionKey(QStringLiteral("session-group"), record.metadata.value(QStringLiteral("sessionGroupId")).toString()),
                              composedOptionKey(record.metadata.value(QStringLiteral("sessionGroupId")).toString(),
                                                record.metadata.value(QStringLiteral("sessionGroupLabel")).toString()),
                              composedOptionKey(record.sessionId, record.metadata.value(QStringLiteral("sessionLabel")).toString()),
                              composedOptionKey(record.sessionId, record.remoteEndpoint),
                              record.direction,
                              record.layerKey,
                              composedOptionKey(record.layerKey, record.layerLabel),
                              record.functionKey,
                              composedOptionKey(record.functionKey, record.functionLabel)};
    for (const QString &key : keys) {
        if (!key.isEmpty() && !m_optionKeys.contains(key)) {
            m_optionKeys.insert(key);
            changed = true;
        }
    }
    return changed;
}

void ProtocolFrameModel::appendBatch(QVector<ProtocolFrameRecord> records)
{
    if (records.isEmpty())
        return;
    const int firstNewRow = m_records.size();
    bool optionsWereExtended = false;
    for (const ProtocolFrameRecord &record : records)
        optionsWereExtended |= noteOptionKeys(record);
    m_records += std::move(records);

    bool selectionWasDiscarded = false;
    if (m_records.size() > m_maximumRows) {
        // 头部裁剪会移动全部可见行下标，只能整体重建。
        const int discard = m_records.size() - m_trimmedRows;
        for (int i = 0; i < discard; ++i)
            selectionWasDiscarded |= m_selectedSequences.remove(m_records.at(i).sequence);
        m_records.erase(m_records.begin(), m_records.begin() + discard);
        m_discardedCount += quint64(discard);
        // 裁剪可能移除某个键值的最后一条记录：重建键值集合，避免选项陈旧或集合无限增长。
        m_optionKeys.clear();
        for (const ProtocolFrameRecord &record : m_records)
            noteOptionKeys(record);
        optionsWereExtended = true;
        emit discardedCountChanged();
        rebuildVisible();
    } else {
        // 只追加不裁剪时逐行增量插入，避免整表 reset 打断委托、滚动锚点和键盘当前项。
        QVector<int> addedRows;
        addedRows.reserve(m_records.size() - firstNewRow);
        for (int row = firstNewRow; row < m_records.size(); ++row) {
            if (matches(m_records.at(row)))
                addedRows.append(row);
        }
        if (!addedRows.isEmpty()) {
            const int firstVisibleRow = m_visibleRows.size();
            beginInsertRows(QModelIndex(), firstVisibleRow, firstVisibleRow + addedRows.size() - 1);
            m_visibleRows += addedRows;
            for (int row : addedRows)
                noteVisibleCapture(m_records.at(row));
            endInsertRows();
            emit countChanged();
        }
    }
    emit totalCountChanged();
    if (selectionWasDiscarded)
        emit selectionChanged();
    if (optionsWereExtended)
        emit optionsChanged();
}

void ProtocolFrameModel::clear()
{
    if (m_records.isEmpty() && m_discardedCount == 0)
        return;
    beginResetModel();
    m_records.clear();
    m_visibleRows.clear();
    m_selectedSequences.clear();
    m_selectionAnchor = -1;
    m_discardedCount = 0;
    m_optionKeys.clear();
    m_visibleCaptureCapable = 0;
    m_visibleLinkType = NoLinkType;
    endResetModel();
    emit countChanged();
    emit totalCountChanged();
    emit selectionChanged();
    emit discardedCountChanged();
    emit optionsChanged();
}

void ProtocolFrameModel::noteVisibleCapture(const ProtocolFrameRecord &record)
{
    if (!captureCapable(record))
        return;
    ++m_visibleCaptureCapable;
    if (m_visibleLinkType == NoLinkType)
        m_visibleLinkType = record.captureLinkType;
    else if (m_visibleLinkType != record.captureLinkType)
        m_visibleLinkType = MixedLinkType;
}

bool ProtocolFrameModel::captureExportAvailable() const
{
    return !m_visibleRows.isEmpty() && m_visibleCaptureCapable == m_visibleRows.size();
}

bool ProtocolFrameModel::pcapExportAvailable() const
{
    return captureExportAvailable() && m_visibleLinkType >= 0;
}

void ProtocolFrameModel::setCapacity(int maximumRows, int trimmedRows)
{
    maximumRows = qMax(1, maximumRows);
    trimmedRows = qBound(1, trimmedRows, maximumRows);
    m_maximumRows = maximumRows;
    m_trimmedRows = trimmedRows;
    if (m_records.size() > m_maximumRows) {
        const int discard = m_records.size() - m_trimmedRows;
        bool selectionWasDiscarded = false;
        for (int i = 0; i < discard; ++i)
            selectionWasDiscarded |= m_selectedSequences.remove(m_records.at(i).sequence);
        m_records.erase(m_records.begin(), m_records.begin() + discard);
        m_discardedCount += quint64(discard);
        m_optionKeys.clear();
        for (const ProtocolFrameRecord &record : m_records)
            noteOptionKeys(record);
        emit discardedCountChanged();
        rebuildVisible();
        emit totalCountChanged();
        if (selectionWasDiscarded)
            emit selectionChanged();
        emit optionsChanged();
    }
}

void ProtocolFrameModel::setPreviewByteLimit(int bytes)
{
    bytes = qBound(0, bytes, 1024 * 1024);
    if (m_previewByteLimit == bytes)
        return;
    m_previewByteLimit = bytes;
    if (!m_visibleRows.isEmpty()) {
        emit dataChanged(index(0), index(m_visibleRows.size() - 1),
                         {PreviewHexRole, PreviewTruncatedRole});
    }
    emit previewByteLimitChanged();
}

void ProtocolFrameModel::setAssociationScope(const QString &protocol, const QString &channel,
                                              const QString &session)
{
    if (m_associationProtocol == protocol && m_associationChannel == channel
        && m_associationSession == session)
        return;
    m_associationProtocol = protocol;
    m_associationChannel = channel;
    m_associationSession = session;
    rebuildVisible();
}

void ProtocolFrameModel::setScopeFilter(const QString &channelId, const QString &sessionId, const QString &groupId)
{
    if (m_channelFilter == channelId && m_sessionFilter == sessionId && m_sessionGroupFilter == groupId)
        return;
    m_channelFilter = channelId;
    m_sessionFilter = sessionId;
    m_sessionGroupFilter = groupId;
    rebuildVisible();
}

void ProtocolFrameModel::setSearchText(const QString &text)
{
    QString normalized = text.trimmed();
    if (normalized.contains(QRegularExpression(QStringLiteral("^[0-9A-Fa-f\\s]+$"))))
        normalized.remove(QRegularExpression(QStringLiteral("\\s+")));
    if (m_searchText == normalized)
        return;
    m_searchText = normalized;
    rebuildVisible();
}

void ProtocolFrameModel::setDirectionFilter(const QString &direction)
{
    if (m_directionFilter == direction)
        return;
    m_directionFilter = direction;
    rebuildVisible();
}

void ProtocolFrameModel::setLayerFilter(const QString &layerKey)
{
    if (m_layerFilter == layerKey)
        return;
    m_layerFilter = layerKey;
    rebuildVisible();
}

void ProtocolFrameModel::setFunctionFilter(const QString &functionKey)
{
    if (m_functionFilter == functionKey)
        return;
    m_functionFilter = functionKey;
    rebuildVisible();
}

void ProtocolFrameModel::setCorrelationFilter(const QString &correlationId)
{
    if (m_correlationFilter == correlationId)
        return;
    m_correlationFilter = correlationId;
    rebuildVisible();
}

void ProtocolFrameModel::setSequenceFilter(const QSet<quint64> &sequences)
{
    if (m_sequenceFilter == sequences)
        return;
    m_sequenceFilter = sequences;
    rebuildVisible();
}

void ProtocolFrameModel::selectRow(int visibleRow, SelectionMode mode)
{
    const ProtocolFrameRecord *record = recordAt(visibleRow);
    if (!record)
        return;
    if (mode == ReplaceSelection) {
        m_selectedSequences = {record->sequence};
        m_selectionAnchor = visibleRow;
    } else if (mode == ToggleSelection) {
        if (m_selectedSequences.contains(record->sequence))
            m_selectedSequences.remove(record->sequence);
        else
            m_selectedSequences.insert(record->sequence);
        m_selectionAnchor = visibleRow;
    } else {
        // 锚点可能来自筛选或裁剪之前的可见行，必须夹到当前可见范围内再取值。
        const int anchor = qBound(0, m_selectionAnchor < 0 ? visibleRow : m_selectionAnchor,
                                  m_visibleRows.size() - 1);
        m_selectedSequences.clear();
        for (int row = qMin(anchor, visibleRow); row <= qMax(anchor, visibleRow); ++row) {
            if (const ProtocolFrameRecord *selected = recordAt(row))
                m_selectedSequences.insert(selected->sequence);
        }
    }
    notifySelectionChanged();
}

void ProtocolFrameModel::clearSelection()
{
    if (m_selectedSequences.isEmpty())
        return;
    m_selectedSequences.clear();
    m_selectionAnchor = -1;
    notifySelectionChanged();
}

const ProtocolFrameRecord *ProtocolFrameModel::recordAt(int visibleRow) const
{
    if (visibleRow < 0 || visibleRow >= m_visibleRows.size())
        return nullptr;
    return &m_records.at(m_visibleRows.at(visibleRow));
}

const ProtocolFrameRecord *ProtocolFrameModel::recordBySequence(quint64 sequence) const
{
    const auto found = std::find_if(m_records.cbegin(), m_records.cend(),
                                    [sequence](const auto &record) {
        return record.sequence == sequence;
    });
    return found == m_records.cend() ? nullptr : &*found;
}

qint64 ProtocolFrameModel::intervalToPreviousVisible(quint64 sequence) const
{
    int visibleRow = -1;
    for (int row = 0; row < m_visibleRows.size(); ++row) {
        if (m_records.at(m_visibleRows.at(row)).sequence == sequence) {
            visibleRow = row;
            break;
        }
    }
    if (visibleRow <= 0)
        return -1;
    const auto &currentRecord = m_records.at(m_visibleRows.at(visibleRow));
    const auto &previousRecord = m_records.at(m_visibleRows.at(visibleRow - 1));
    if (currentRecord.monotonicClock.isEmpty()
        || currentRecord.monotonicClock == QStringLiteral("adapter-unspecified")
        || currentRecord.monotonicSource.isEmpty()
        || currentRecord.monotonicClock != previousRecord.monotonicClock
        || currentRecord.monotonicSource != previousRecord.monotonicSource)
        return -1;
    const qint64 current = currentRecord.monotonicOffsetUs;
    const qint64 previous = previousRecord.monotonicOffsetUs;
    return current >= previous && previous >= 0 ? current - previous : -1;
}

QVector<ProtocolFrameRecord> ProtocolFrameModel::visibleRecords() const
{
    QVector<ProtocolFrameRecord> result;
    result.reserve(m_visibleRows.size());
    for (int row : m_visibleRows)
        result.append(m_records.at(row));
    return result;
}

bool ProtocolFrameModel::attachCorrelationToFrame(const QString &correlationId,
                                                  const QByteArray &frameBytes, const QString &protocol,
                                                  const QString &channelId, const QString &sessionId)
{
    if (correlationId.isEmpty() || frameBytes.isEmpty() || protocol.isEmpty()
        || channelId.isEmpty() || sessionId.isEmpty()) return false;
    for (int row = m_records.size() - 1; row >= 0; --row) {
        const auto &record = m_records.at(row);
        if (record.rawBytes != frameBytes || record.direction != QStringLiteral("RX")
            || record.protocol != protocol || record.channelId != channelId || record.sessionId != sessionId)
            continue;
        // 调用方提供结构化事件的原始字节与会话身份，不跨会话匹配相同内容。
        if (!record.correlationId.isEmpty() && record.correlationId != correlationId) return false;
        const int visibleRow = m_visibleRows.indexOf(row);
        m_records[row].correlationId = correlationId;
        if ((visibleRow >= 0) != matches(m_records.at(row)))
            rebuildVisible();
        else if (visibleRow >= 0)
            emit dataChanged(index(visibleRow), index(visibleRow), {CorrelationIdRole});
        return true;
    }
    return false;
}

QVector<ProtocolFrameRecord> ProtocolFrameModel::selectedRecords() const
{
    QVector<ProtocolFrameRecord> result;
    for (const ProtocolFrameRecord &record : m_records) {
        if (m_selectedSequences.contains(record.sequence))
            result.append(record);
    }
    return result;
}

QStringList ProtocolFrameModel::channelOptions() const
{
    return distinctOptions(m_records, [](const auto &record) { return record.channelId; });
}

QStringList ProtocolFrameModel::sessionOptions(const QString &channelId, const QString &groupId) const
{
    QVector<ProtocolFrameRecord> scoped;
    for (const auto &record : m_records) {
        if ((channelId.isEmpty() || record.channelId == channelId)
            && (groupId.isEmpty() || record.metadata.value(QStringLiteral("sessionGroupId")).toString() == groupId))
            scoped.append(record);
    }
    return distinctOptions(scoped, [](const auto &record) { return record.sessionId; });
}

QStringList ProtocolFrameModel::directionOptions() const
{
    return distinctOptions(m_records, [](const auto &record) { return record.direction; });
}

QStringList ProtocolFrameModel::layerOptions() const
{
    return distinctOptions(m_records, [](const auto &record) { return record.layerKey; });
}

QStringList ProtocolFrameModel::functionOptions() const
{
    return distinctOptions(m_records, [](const auto &record) { return record.functionKey; });
}

QVariantMap ProtocolFrameModel::filterState() const
{
    QStringList sequences;
    auto ordered = m_sequenceFilter.values();
    std::sort(ordered.begin(), ordered.end());
    for (quint64 sequence : ordered)
        sequences.append(QString::number(sequence));
    return {{QStringLiteral("channel"), m_channelFilter}, {QStringLiteral("session"), m_sessionFilter},
            {QStringLiteral("sessionGroup"), m_sessionGroupFilter},
            {QStringLiteral("associationProtocol"), m_associationProtocol},
            {QStringLiteral("associationChannel"), m_associationChannel},
            {QStringLiteral("associationSession"), m_associationSession},
            {QStringLiteral("search"), m_searchText}, {QStringLiteral("direction"), m_directionFilter},
            {QStringLiteral("layer"), m_layerFilter}, {QStringLiteral("function"), m_functionFilter},
            {QStringLiteral("correlation"), m_correlationFilter}, {QStringLiteral("sequences"), sequences}};
}

bool ProtocolFrameModel::matches(const ProtocolFrameRecord &record) const
{
    if (!m_associationProtocol.isEmpty() && record.protocol != m_associationProtocol)
        return false;
    if (!m_associationChannel.isEmpty() && record.channelId != m_associationChannel)
        return false;
    if (!m_associationSession.isEmpty() && record.sessionId != m_associationSession)
        return false;
    if (!m_channelFilter.isEmpty() && record.channelId != m_channelFilter)
        return false;
    if (!m_sessionFilter.isEmpty() && record.sessionId != m_sessionFilter)
        return false;
    if (!m_sessionGroupFilter.isEmpty()
        && record.metadata.value(QStringLiteral("sessionGroupId")).toString() != m_sessionGroupFilter)
        return false;
    if (!m_directionFilter.isEmpty()
        && record.direction.compare(m_directionFilter, Qt::CaseInsensitive) != 0)
        return false;
    if (!m_layerFilter.isEmpty() && record.layerKey != m_layerFilter)
        return false;
    if (!m_functionFilter.isEmpty() && record.functionKey != m_functionFilter)
        return false;
    if (!m_correlationFilter.isEmpty() && record.correlationId != m_correlationFilter)
        return false;
    if (!m_sequenceFilter.isEmpty() && !m_sequenceFilter.contains(record.sequence))
        return false;
    if (m_searchText.isEmpty())
        return true;
    // 非十六进制搜索文本不可能命中原始字节，无需为此生成十六进制副本。
    const bool hexMatch = isHexSearchText(m_searchText)
        && hexContains(record.rawBytes, m_searchText);
    const bool fieldMatch = std::any_of(record.fields.cbegin(), record.fields.cend(), [this](const auto &field) {
        return contains(field.name, m_searchText) || contains(field.value, m_searchText)
            || contains(field.name + QLatin1Char('=') + field.value, m_searchText)
            || contains(field.description, m_searchText);
    });
    return contains(timestampText(record.observedAtUtc), m_searchText)
        || contains(record.protocol, m_searchText)
        || contains(record.channelId, m_searchText)
        || contains(record.sessionId, m_searchText)
        || contains(record.localEndpoint, m_searchText)
        || contains(record.remoteEndpoint, m_searchText)
        || contains(record.direction, m_searchText)
        || contains(record.layerKey, m_searchText)
        || contains(record.layerLabel, m_searchText)
        || contains(record.functionKey, m_searchText)
        || contains(record.functionLabel, m_searchText)
        || contains(record.summary, m_searchText)
        || contains(record.correlationId, m_searchText)
        || hexMatch || fieldMatch;
}

void ProtocolFrameModel::rebuildVisible()
{
    beginResetModel();
    // 可见行整体重排后，旧的键盘/范围选择锚点不再对应同一行。
    m_selectionAnchor = -1;
    m_visibleRows.clear();
    m_visibleCaptureCapable = 0;
    m_visibleLinkType = NoLinkType;
    for (int row = 0; row < m_records.size(); ++row) {
        if (!matches(m_records.at(row)))
            continue;
        m_visibleRows.append(row);
        noteVisibleCapture(m_records.at(row));
    }
    endResetModel();
    emit countChanged();
}

void ProtocolFrameModel::notifySelectionChanged()
{
    if (!m_visibleRows.isEmpty())
        emit dataChanged(index(0), index(m_visibleRows.size() - 1), {SelectedRole});
    emit selectionChanged();
}

QString ProtocolFrameModel::previewHex(const ProtocolFrameRecord &record) const
{
    if (m_previewByteLimit <= 0)
        return {};
    return QString::fromLatin1(record.rawBytes.left(m_previewByteLimit).toHex(' ').toUpper());
}

ProtocolFieldModel::ProtocolFieldModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int ProtocolFieldModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_fields.size();
}

QVariant ProtocolFieldModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_fields.size())
        return {};
    const ProtocolFieldRecord &field = m_fields.at(index.row());
    switch (role) {
    case NameRole: return field.name;
    case ValueRole: return field.value;
    case DescriptionRole: return field.description;
    case DepthRole: return field.depth;
    case ByteOffsetRole: return field.byteOffset;
    case ByteLengthRole: return field.byteLength;
    case ValidRole: return field.valid;
    default: return {};
    }
}

QHash<int, QByteArray> ProtocolFieldModel::roleNames() const
{
    return {{NameRole, "name"}, {ValueRole, "value"},
            {DescriptionRole, "description"}, {DepthRole, "depth"},
            {ByteOffsetRole, "byteOffset"}, {ByteLengthRole, "byteLength"},
            {ValidRole, "valid"}};
}

void ProtocolFieldModel::setFields(QVector<ProtocolFieldRecord> fields)
{
    beginResetModel();
    m_fields = std::move(fields);
    endResetModel();
    emit countChanged();
}

void ProtocolFieldModel::clear()
{
    setFields({});
}
