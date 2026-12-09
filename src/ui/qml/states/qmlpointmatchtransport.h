#pragma once
#include "pointmatch/common/core/pointmatchtransport.h"
#include "store/pointdata/pointdatarecords.h"
#include <powercomm/iec61850/iec61850server.h>
#include <QHash>
#include "simulation/mmsreferenceindex.h"
class NetworkPageState;
class QmlPointMatchTransport final : public PointMatchTransport
{
    Q_OBJECT
public:
    explicit QmlPointMatchTransport(NetworkPageState *network, QObject *parent = nullptr);
    bool isAsyncPointReady(const QString &, int) const override;
    PointMatchReadiness asyncPointReadiness(const QString &, int) const override;
    quint64 requestUpdate(const QString &, int, const QVariant &, const QDateTime &,
                          quint8 quality = 0) override;
    void cancelUpdate(quint64) override;
    quint64 requestInterrogation(int channel) override;
    void releaseInterrogation(int channel, quint64 id) override;
    void setPoints(const QVector<PointMappingRecord> &points);
    bool is104Connected() const override;
    bool hasChannelSamples() const override { return true; }
    QVariantList acceptanceChannels() const override;
    int commonAddress() const override;
    bool is61850ServerRunning() const override;
    int clientCount() const override;
    bool hasRequiredReportReceivers() const override;
    QString masterReceiverIssue() const override;
    QVariantList mmsSessionSnapshot() const override;
    QVariantList stationReceiverSnapshot() const override;
    QString stationReceiverIssue(const QVariantList &) const override;
    bool is61850PointReady(const QString &, int) const override;
    bool is61850PointChannelReady(const QString &, int) const override;
    bool readYXValue(const QString &, bool &) const override;
    bool simulateYX(const QString &, bool, quint8, const QDateTime &) override;
    bool simulateYC(const QString &, double, quint8, const QDateTime &) override;
    bool sendRemoteControl(int, bool) override;
    bool sendSetpoint(int, double) override;
private slots:
    void onMmsWrite(const QString &reference, const QVariant &value);
private:
    MmsReferenceIndex m_references;
    void bindServer();
    const QHash<quint64, PowerComm::Iec61850::AssociationInfo> &reportSessions() const;
    NetworkPageState *m_network;
    QHash<QString, PointMappingRecord> m_points;
    QHash<quint64,QPair<QString,QVariant>> m_pending;
    QHash<QString,bool> m_gatewayValues;
    QHash<int,quint64> m_interrogations;
    QHash<quint64, PowerComm::Iec61850::AssociationInfo> m_sessions;
};
