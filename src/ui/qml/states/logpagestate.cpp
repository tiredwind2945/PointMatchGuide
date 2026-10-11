#include "logpagestate.h"
#include "logexportstate.h"
#include <QClipboard>
#include <QGuiApplication>
#include <algorithm>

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
