#include "masterstationdiagnostics.h"
#include "importpagestate.h"
#include "networkpagestate.h"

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
        + QStringLiteral("|%1|%2|%3|%4|%5").arg(channel).arg(m_network->channels().value(channel).toMap().value("ip").toString(),
            fields.value("port104").toString(), fields.value("asdu").toString(), fields.value("commonAddressSize").toString());
    if (session != m_session) { m_session = session; clear(); }
}
void MasterStationDiagnostics::clear() { m_model.clear(); emit changed(); }
void MasterStationDiagnostics::filter(const QString &kind, const QString &search) { m_filter.filter(kind, search); }
