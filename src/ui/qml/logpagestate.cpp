#include "logpagestate.h"
#include <QClipboard>
#include <QGuiApplication>

int LogListModel::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : int(m_rows.size()); }
QVariant LogListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= rowCount()) return {};
    const auto &row = m_rows.at(index.row());
    switch (role) {
    case Time: return row.time.toString(Qt::ISODateWithMs);
    case Level: return row.level;
    case Category: return row.category;
    case Message: return row.text;
    default: return {};
    }
}
QHash<int, QByteArray> LogListModel::roleNames() const
{ return {{Time,"recordedAt"}, {Level,"severity"}, {Category,"category"}, {Message,"message"}}; }
void LogListModel::append(const QDateTime &time, int level, const QString &category, const QString &message)
{
    if (level < 0 || level > 3) return;
    if (m_rows.size() == 2000) {
        beginRemoveRows({}, 0, 0); m_rows.pop_front(); ++m_dropped; endRemoveRows();
    }
    const int row = rowCount(); beginInsertRows({}, row, row);
    m_rows.push_back({time, level, category.left(256), message.left(4096)
        + (message.size() > 4096 ? QStringLiteral(" …（界面截断，详见日志）") : QString())});
    endInsertRows();
}
void LogListModel::clear()
{ beginResetModel(); m_rows.clear(); m_dropped = 0; endResetModel(); }
void LogViewFilter::setCriteria(int level, const QString &category, const QString &search)
{
    m_level = level; m_category = category.trimmed(); m_search = search.trimmed(); invalidate();
}
bool LogViewFilter::filterAcceptsRow(int row, const QModelIndex &parent) const
{
    const auto index = sourceModel()->index(row, 0, parent);
    return (m_level < 0 || index.data(LogListModel::Level).toInt() == m_level)
        && index.data(LogListModel::Category).toString().contains(m_category, Qt::CaseInsensitive)
        && index.data(LogListModel::Message).toString().contains(m_search, Qt::CaseInsensitive);
}
LogPageState::LogPageState(QObject *parent) : QObject(parent)
{ m_filter.setSourceModel(&m_model); }
void LogPageState::attach(PowerComm::Logging::LogManager *logger)
{
    if (m_logger == logger) return;
    if (m_logger) disconnect(m_logger, nullptr, this, nullptr);
    m_logger = logger; m_clearedAt = {}; m_model.clear();
    if (logger) {
        // Subscribe before startup messages. Replaying recentMessages here would duplicate
        // entries that are still queued for LogManager's batched UI notification.
        connect(logger, &PowerComm::Logging::LogManager::messageLogged, this,
                [this](const QDateTime &time, int level, const QString &category, const QString &message) {
            if (m_clearedAt.isValid() && time <= m_clearedAt) return;
            m_model.append(time, level, category, message); emit changed();
        });
        connect(logger, &QObject::destroyed, this, [this] { emit changed(); });
    }
    emit changed();
}
void LogPageState::filter(int level, const QString &category, const QString &search)
{ m_filter.setCriteria(level >= 0 && level <= 3 ? level : -1, category, search); emit changed(); }
void LogPageState::clear() { m_clearedAt = QDateTime::currentDateTime(); m_model.clear(); emit changed(); }
QString LogPageState::visibleText() const
{
    QStringList lines;
    const QStringList levels{QStringLiteral("Debug"), QStringLiteral("Info"), QStringLiteral("Warning"), QStringLiteral("Error")};
    for (int row = 0; row < m_filter.rowCount(); ++row) {
        const auto index = m_filter.index(row, 0);
        lines.append(index.data(LogListModel::Time).toString() + '\t'
            + levels.value(index.data(LogListModel::Level).toInt()) + '\t'
            + index.data(LogListModel::Category).toString() + '\t' + index.data(LogListModel::Message).toString());
    }
    return lines.join('\n');
}
void LogPageState::copyVisible() const { QGuiApplication::clipboard()->setText(visibleText()); }
