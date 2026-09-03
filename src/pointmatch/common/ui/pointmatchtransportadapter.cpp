#include "pointmatchtransportadapter.h"

#include "simulation/ui/simu104controller.h"
#include "simulation/ui/simu61850controller.h"

PointMatchTransportAdapter::PointMatchTransportAdapter(
    Simu104Controller *simu104, Simu61850Controller *simu61850, QObject *parent)
    : PointMatchTransport(parent), m_simu104(simu104), m_simu61850(simu61850)
{
    if (m_simu104) {
        connect(m_simu104, &Simu104Controller::yxReceived,
                this, &PointMatchTransport::yxReceived);
        connect(m_simu104, &Simu104Controller::ycReceived,
                this, &PointMatchTransport::ycReceived);
        connect(m_simu104, &Simu104Controller::initializationComplete,
                this, &PointMatchTransport::initializationComplete);
        connect(m_simu104, &Simu104Controller::clientStateChanged,
                this, [this]() { emit channelStateChanged(); });
    }
    if (m_simu61850) {
        connect(m_simu61850, &Simu61850Controller::updateFinished,
                this, &PointMatchTransport::updateFinished);
        connect(m_simu61850, &Simu61850Controller::updateDelayed,
                this, &PointMatchTransport::updateDelayed);
        connect(m_simu61850, &Simu61850Controller::mmsWriteReceived,
                this, &PointMatchTransport::mmsWriteReceived);
        connect(m_simu61850, &Simu61850Controller::serverStateChanged,
                this, [this]() { emit channelStateChanged(); });
        connect(m_simu61850, &Simu61850Controller::clientCountChanged,
                this, [this]() { emit channelStateChanged(); });
        connect(m_simu61850, &Simu61850Controller::reportReadinessChanged,
                this, [this]() { emit channelStateChanged(); });
    }
}

bool PointMatchTransportAdapter::is104Connected() const
{ return m_simu104 && m_simu104->isClientConnected(); }
int PointMatchTransportAdapter::commonAddress() const
{ return m_simu104 ? m_simu104->asduAddress() : 0; }
bool PointMatchTransportAdapter::is61850ServerRunning() const
{ return m_simu61850 && m_simu61850->isServerRunning(); }
int PointMatchTransportAdapter::clientCount() const
{ return m_simu61850 ? m_simu61850->clientCount() : 0; }
bool PointMatchTransportAdapter::hasRequiredReportReceivers() const
{ return m_simu61850 && m_simu61850->hasRequiredReportReceivers(); }
bool PointMatchTransportAdapter::is61850PointReady(const QString &reference, int pointType) const
{ return m_simu61850 && m_simu61850->isPointReady(reference, pointType); }
bool PointMatchTransportAdapter::is61850PointChannelReady(const QString &reference,
                                                          int pointType) const
{ return m_simu61850 && m_simu61850->isPointChannelReady(reference, pointType); }
bool PointMatchTransportAdapter::readYXValue(const QString &reference, bool &value) const
{ return m_simu61850 && m_simu61850->readYXValue(reference, value); }

bool PointMatchTransportAdapter::isAsyncPointReady(const QString &reference, int pointType) const
{ return m_simu61850 && m_simu61850->isPointReady(reference, pointType, false); }
PointMatchReadiness PointMatchTransportAdapter::asyncPointReadiness(
    const QString &reference, int pointType) const
{
    return m_simu61850
        ? m_simu61850->pointReadiness(reference, pointType, false)
        : PointMatchReadiness::ServerStopped;
}
quint64 PointMatchTransportAdapter::requestUpdate(const QString &reference, int pointType,
                                                  const QVariant &value, const QDateTime &timestamp)
{ return m_simu61850 ? m_simu61850->requestUpdate(reference, pointType, value, timestamp) : 0; }
void PointMatchTransportAdapter::cancelUpdate(quint64 requestId)
{ if (m_simu61850) m_simu61850->cancelUpdate(requestId); }
bool PointMatchTransportAdapter::simulateYX(const QString &reference, bool value, quint8 quality,
                                            const QDateTime &timestamp)
{ return m_simu61850 && m_simu61850->simulateYX(reference, value, quality, timestamp); }
bool PointMatchTransportAdapter::simulateYC(const QString &reference, double value, quint8 quality,
                                            const QDateTime &timestamp)
{ return m_simu61850 && m_simu61850->simulateYC(reference, value, quality, timestamp); }
bool PointMatchTransportAdapter::sendRemoteControl(int ioa, bool close)
{ return m_simu104 && m_simu104->sendRemoteControl(ioa, close); }
bool PointMatchTransportAdapter::sendSetpoint(int ioa, double value)
{ return m_simu104 && m_simu104->sendSetpoint(ioa, value); }
