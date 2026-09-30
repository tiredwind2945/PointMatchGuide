#include "masterstationdiagnostics.h"
#include "importpagestate.h"
#include "networkpagestate.h"

int MasterStationLogModel::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : int(m_entries.size()); }
QHash<int, QByteArray> MasterStationLogModel::roleNames() const
{
    return {{Qt::UserRole+1, "recordedAt"}, {Qt::UserRole+2, "kind"}, {Qt::UserRole+3, "content"}};
}
QVariant MasterStationLogModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row()<0 || index.row()>=rowCount()) return {};
    const auto &entry = m_entries.at(index.row());
    if (role == Qt::UserRole+1) return entry.time;
    if (role == Qt::UserRole+2) return entry.kind;
    if (role == Qt::UserRole+3) return entry.text;
    return {};
}
void MasterStationLogModel::append(const QString &kind, const QString &text)
{
    if (text.isEmpty()) return;
    if (m_entries.size() == 2000) {
        beginRemoveRows({}, 0, 0); m_entries.pop_front(); ++m_dropped; endRemoveRows();
    }
    const int row = rowCount(); beginInsertRows({}, row, row);
    m_entries.push_back({QDateTime::currentDateTime().toString(Qt::ISODateWithMs), kind,
        text.size() > 4096 ? text.left(4096) + QStringLiteral("…（已截断）") : text});
    endInsertRows();
}
void MasterStationLogModel::clear()
{
    beginResetModel(); m_entries.clear(); m_dropped = 0; endResetModel();
}
void MasterStationLogFilter::filter(const QString &kind, const QString &search)
{
    m_kind = kind; m_search = search.trimmed(); invalidate();
}
bool MasterStationLogFilter::filterAcceptsRow(int row, const QModelIndex &parent) const
{
    const auto index = sourceModel()->index(row, 0, parent);
    return (m_kind.isEmpty() || sourceModel()->data(index, Qt::UserRole+2).toString() == m_kind)
        && sourceModel()->data(index, Qt::UserRole+3).toString().contains(m_search, Qt::CaseInsensitive);
}
MasterStationDiagnostics::MasterStationDiagnostics(ImportPageState *imports, QObject *parent)
    : QObject(parent), m_imports(imports), m_network(qobject_cast<NetworkPageState *>(imports->network()))
{
    m_filter.setSourceModel(&m_model);
    connect(imports, &ImportPageState::projectChanged, this, &MasterStationDiagnostics::synchronize);
    connect(m_network, &NetworkPageState::changed, this, &MasterStationDiagnostics::synchronize);
    connect(m_network, &NetworkPageState::currentFrame, this, [this](const QByteArray &raw, bool sent) {
        if (!supported() || raw.isEmpty()) return;
        m_model.append(sent ? QStringLiteral("TX") : QStringLiteral("RX"), QString::fromLatin1(raw.toHex(' ').toUpper())); emit changed();
    });
    connect(m_network, &NetworkPageState::currentEvent, this, [this](const QString &text) {
        if (!supported()) return;
        m_model.append(QStringLiteral("事件"), text); emit changed();
    });
}
bool MasterStationDiagnostics::supported() const
{
    return m_imports->hasProject() && m_imports->projectModeId() == QStringLiteral("master_station_simulation");
}
void MasterStationDiagnostics::synchronize()
{
    const auto fields = m_network->fields();
    const int channel = fields.value("activeChannel").toInt();
    const QString session = m_imports->projectDirectory() + QLatin1Char('|') + m_imports->projectModeId()
        + QStringLiteral("|%1|%2|%3|%4").arg(channel).arg(m_network->channels().value(channel).toMap().value("ip").toString(),
            fields.value("port104").toString(), fields.value("asdu").toString());
    if (session != m_session) { m_session = session; clear(); }
}
void MasterStationDiagnostics::clear() { m_model.clear(); emit changed(); }
void MasterStationDiagnostics::filter(const QString &kind, const QString &search) { m_filter.filter(kind, search); }
