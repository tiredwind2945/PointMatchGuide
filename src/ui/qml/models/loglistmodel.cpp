#include "loglistmodel.h"
#include <algorithm>

int LogListModel::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : m_rows.size(); }

QVariant LogListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= rowCount()) return {};
    const auto &row = m_rows.at(index.row());
    switch (role) {
    case Time: return row.time.toString("HH:mm:ss.zzz");
    case Level: return row.level;
    case Category: return row.category;
    case Message: return row.text;
    case RecordId: return QString::number(row.id);
    case Kind: return row.kind;
    case Protocol: return row.protocol;
    case Channel: return row.channel;
    case Direction: return row.direction;
    case ByteCount: return row.bytes;
    case Event: return row.event;
    case Summary: {
        if (row.kind != 2 || row.event.isEmpty()) return row.text.left(512).simplified();
        QStringList parts{row.event.left(128)};
        for (int i = 0; i < qMin(3, int(row.metrics.size())); ++i) {
            const auto metric = row.metrics[i].toMap();
            parts.append(metric.value("label").toString() + '=' + metric.value("value").toString());
        }
        return parts.join(" · ");
    }
    default: return {};
    }
}

QHash<int, QByteArray> LogListModel::roleNames() const
{
    return {{Time,"recordedAt"}, {Level,"severity"}, {Category,"category"}, {Message,"message"},
        {RecordId,"recordId"}, {Kind,"kind"}, {Protocol,"protocol"}, {Channel,"channel"},
        {Direction,"direction"}, {ByteCount,"byteCount"}, {Event,"eventName"}, {Summary,"summary"}};
}

void LogListModel::append(const QDateTime &time, int level, const QString &category, const QString &message)
{ append(makeLogRecord(time, level, category, message)); }

void LogListModel::append(LogRecord row)
{
    if (row.level < 0 || row.level > 3 || row.kind < 0 || row.kind > 2) return;
    constexpr qint64 budget = 16 * 1024 * 1024;
    const int kind = row.kind;
    const auto bytes = row.memoryBytes();
    if (bytes > budget) { ++m_dropped[kind]; return; }
    if (!row.id) row.id = ++m_nextId;
    else m_nextId = qMax(m_nextId, row.id);
    const auto position = std::lower_bound(m_rows.begin(), m_rows.end(), row, [](const auto &a, const auto &b) {
        return a.id > b.id;
    });
    const int index = int(position - m_rows.begin());
    beginInsertRows({}, index, index); m_rows.insert(index, std::move(row)); m_bytes[kind] += bytes; endInsertRows();
    while (count(kind) > 2000 || m_bytes[kind] > budget) {
        int old = m_rows.size() - 1;
        while (old >= 0 && m_rows[old].kind != kind) --old;
        if (old < 0) break;
        beginRemoveRows({}, old, old);
        m_bytes[kind] -= m_rows[old].memoryBytes(); m_rows.removeAt(old); ++m_dropped[kind];
        endRemoveRows();
    }
}

void LogListModel::replace(const LogListModel &other)
{
    beginResetModel(); m_rows = other.m_rows; m_nextId = other.m_nextId;
    for (int i = 0; i < 3; ++i) { m_bytes[i] = other.m_bytes[i]; m_dropped[i] = other.m_dropped[i]; }
    endResetModel();
}

void LogListModel::replaceRecords(QVector<LogRecord> rows, const int dropped[3])
{
    std::stable_sort(rows.begin(), rows.end(), [](const auto &a, const auto &b) { return a.id > b.id; });
    beginResetModel(); m_rows.clear();
    int counts[3] = {};
    for (int i = 0; i < 3; ++i) { m_bytes[i] = 0; m_dropped[i] = dropped[i]; }
    for (auto &row : rows) {
        const int kind = row.kind;
        const qint64 bytes = row.memoryBytes();
        if (counts[kind] >= 2000 || m_bytes[kind] + bytes > 16 * 1024 * 1024) { ++m_dropped[kind]; continue; }
        ++counts[kind]; m_bytes[kind] += bytes; m_nextId = qMax(m_nextId, row.id);
        m_rows.append(std::move(row));
    }
    endResetModel();
}

void LogListModel::clear()
{
    beginResetModel(); m_rows.clear();
    for (int i = 0; i < 3; ++i) { m_bytes[i] = 0; m_dropped[i] = 0; }
    endResetModel();
}

int LogListModel::count(int kind) const
{ return kind < 0 ? m_rows.size() : std::count_if(m_rows.begin(), m_rows.end(), [kind](const auto &r) { return r.kind == kind; }); }

int LogListModel::anomalies(int kind) const
{ return std::count_if(m_rows.begin(), m_rows.end(), [kind](const auto &r) { return (kind < 0 || r.kind == kind) && r.level >= 2; }); }

int LogListModel::dropped(int kind) const
{ return kind < 0 ? m_dropped[0] + m_dropped[1] + m_dropped[2] : m_dropped[kind]; }

void LogViewFilter::setKind(int kind) { m_kind = kind; invalidate(); }

void LogViewFilter::setCriteria(int level, const QString &category, const QString &search,
    const QString &protocol, const QString &channel, const QString &direction, bool anomaliesOnly)
{
    m_level = level; m_category = category.trimmed(); m_search = search.trimmed();
    m_protocol = protocol; m_channel = channel.trimmed(); m_direction = direction;
    m_anomaliesOnly = anomaliesOnly; invalidate();
}

bool LogViewFilter::filterAcceptsRow(int row, const QModelIndex &parent) const
{
    const auto index = sourceModel()->index(row, 0, parent);
    return (m_kind < 0 || index.data(LogListModel::Kind).toInt() == m_kind)
        && (m_level < 0 || index.data(LogListModel::Level).toInt() == m_level)
        && (!m_anomaliesOnly || index.data(LogListModel::Level).toInt() >= 2)
        && index.data(LogListModel::Category).toString().contains(m_category, Qt::CaseInsensitive)
        && (m_protocol.isEmpty() || index.data(LogListModel::Protocol).toString() == m_protocol)
        && index.data(LogListModel::Channel).toString().contains(m_channel, Qt::CaseInsensitive)
        && (m_direction.isEmpty() || index.data(LogListModel::Direction).toString() == m_direction)
        && (index.data(LogListModel::Message).toString().contains(m_search, Qt::CaseInsensitive)
            || index.data(LogListModel::Category).toString().contains(m_search, Qt::CaseInsensitive));
}
