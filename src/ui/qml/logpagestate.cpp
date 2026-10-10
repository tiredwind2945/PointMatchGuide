#include "logpagestate.h"
#include "logexportstate.h"
#include <QClipboard>
#include <QGuiApplication>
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
LogPageState::LogPageState(QObject *parent) : QObject(parent) { m_filter.setSourceModel(&m_model); }
void LogPageState::attach(PowerComm::Logging::LogManager *logger)
{
    if (m_logger == logger) return;
    if (m_logger) disconnect(m_logger, nullptr, this, nullptr);
    m_logger = logger; m_clearedSequence = 0; m_model.clear(); clearBuffer(); m_selected.clear(); m_pending = 0;
    if (logger) {
        connect(logger, &PowerComm::Logging::LogManager::entriesLogged, this, [this](auto entries) {
            std::stable_sort(entries.begin(), entries.end(), [](const auto &a, const auto &b) { return a.sequence < b.sequence; });
            for (const auto &entry : entries) {
                if (entry.sequence <= m_clearedSequence) continue;
                if (entry.level < 0 || entry.level > 3 || entry.stream < 0 || entry.stream > 2) continue;
                bufferEntry(entry);
                if (m_paused) ++m_pending;
                else if (m_active) {
                    auto record = makeLogRecord(entry.time, entry.level, entry.category, entry.text, entry.stream, entry.truncated);
                    record.id = entry.sequence; m_model.append(std::move(record));
                }
            }
            if (m_active) emit changed();
        });
        connect(logger, &PowerComm::Logging::LogManager::storageStatusChanged, this, &LogPageState::changed);
        connect(logger, &QObject::destroyed, this, [this] { emit changed(); });
    }
    emit selectionChanged(); emit changed();
}
void LogPageState::clearBuffer()
{
    for (int i = 0; i < 3; ++i) { m_entries[i].clear(); m_bytes[i] = 0; m_dropped[i] = 0; }
}
void LogPageState::bufferEntry(const PowerComm::Logging::LogManager::LogEntry &entry)
{
    const auto bytes = [](const auto &value) { return (value.text.size() + value.category.size()) * qint64(sizeof(QChar)) + 512; };
    const int kind = entry.stream;
    const qint64 size = bytes(entry), budget = 16 * 1024 * 1024;
    if (size > budget) { ++m_dropped[kind]; return; }
    auto &queue = m_entries[kind];
    const auto position = std::lower_bound(queue.begin(), queue.end(), entry.sequence,
        [](const auto &value, quint64 sequence) { return value.sequence < sequence; });
    queue.insert(position, entry); m_bytes[kind] += size;
    while (queue.size() > 2000 || m_bytes[kind] > budget) {
        m_bytes[kind] -= bytes(queue.dequeue()); ++m_dropped[kind];
    }
}
void LogPageState::rebuildModel()
{
    QVector<LogRecord> rows;
    for (const auto &queue : m_entries) for (const auto &entry : queue) {
        auto row = makeLogRecord(entry.time, entry.level, entry.category, entry.text, entry.stream, entry.truncated);
        row.id = entry.sequence; rows.append(std::move(row));
    }
    m_model.replaceRecords(std::move(rows), m_dropped);
}
void LogPageState::setActive(bool active)
{
    if (m_active == active) return;
    m_active = active;
    if (active && !m_paused) rebuildModel();
    emit changed();
}
void LogPageState::setKind(int kind)
{
    if (kind < -1 || kind > 2 || m_kind == kind) return;
    m_kind = kind; m_filter.setKind(kind); m_filter.setCriteria(-1, {}, {});
    m_selected.clear(); emit selectionChanged(); emit changed();
}
QVariantList LogPageState::counts() const
{ return {m_model.count(0), m_model.count(1), m_model.count(2), m_model.count(-1)}; }
void LogPageState::setPaused(bool paused)
{
    if (m_paused == paused) return;
    m_paused = paused;
    if (!paused) { if (m_active) rebuildModel(); m_pending = 0; }
    emit changed();
}
void LogPageState::filter(int level, const QString &category, const QString &search,
    const QString &protocol, const QString &channel, const QString &direction, bool anomaliesOnly)
{
    m_filter.setCriteria(level >= 0 && level <= 3 ? level : -1,
        m_kind == 1 ? QString() : category, search, m_kind == 0 || m_kind == 2 ? QString() : protocol,
        m_kind == 1 ? channel : QString(), m_kind == 1 ? direction : QString(), m_kind != 1 && anomaliesOnly);
    emit changed();
}
void LogPageState::selectRow(int row)
{
    if (row < 0 || row >= m_filter.rowCount()) return;
    m_selected = m_model.record(m_filter.mapToSource(m_filter.index(row, 0)).row()).details();
    emit selectionChanged();
}
void LogPageState::clear()
{
    m_clearedSequence = m_logger ? m_logger->lastEntrySequence() : 0;
    m_model.clear(); clearBuffer(); m_pending = 0;
    m_selected.clear(); emit selectionChanged(); emit changed();
}
QVector<LogRecord> LogPageState::visibleRecords() const
{
    QVector<LogRecord> rows;
    for (int i = 0; i < m_filter.rowCount(); ++i) rows.append(m_model.record(m_filter.mapToSource(m_filter.index(i, 0)).row()));
    return rows;
}
QString LogPageState::visibleText() const
{
    QStringList lines;
    for (const auto &row : visibleRecords()) lines.append(row.time.toString(Qt::ISODateWithMs) + '\t'
        + QStringList{"Debug", "Info", "Warning", "Error"}.value(row.level) + '\t'
        + logKindName(row.kind) + '\t' + row.category + '\t' + row.text);
    return lines.join('\n');
}
void LogPageState::copyVisible() const { QGuiApplication::clipboard()->setText(visibleText()); }
void LogPageState::copySelected() const { QGuiApplication::clipboard()->setText(m_selected.value("message").toString()); }
void LogPageState::prepareCsv(LogExportState *state, const QString &criteria) const
{ if (state) state->prepareCsv(visibleRecords(), criteria); }
