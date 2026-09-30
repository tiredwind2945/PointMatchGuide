#pragma once
#include "pointmatch/common/core/pointmatchtransport.h"
#include "store/pointdata/pointdatarecords.h"
#include <powercomm/iec61850/iec61850server.h>
#include <QHash>
#include "simulation/models/simu61850model.h"
class NetworkPageState;
class QmlPointMatchTransport final : public PointMatchTransport
{
    Q_OBJECT
public:
    explicit QmlPointMatchTransport(NetworkPageState *network, QObject *parent = nullptr);
    void setPoints(const QVector<PointMappingRecord> &points);
    bool is104Connected() const override;
    int commonAddress() const override;
    bool is61850ServerRunning() const override;
    int clientCount() const override;
    bool hasRequiredReportReceivers() const override;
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
    Simu61850Model m_references;
    void bindServer();
    NetworkPageState *m_network;
    QHash<QString, PointMappingRecord> m_points;
    QHash<quint64, PowerComm::Iec61850::AssociationInfo> m_sessions;
};
