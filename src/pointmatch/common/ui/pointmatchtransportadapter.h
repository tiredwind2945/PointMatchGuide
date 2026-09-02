#pragma once

#include "pointmatch/common/core/pointmatchtransport.h"

class Simu104Controller;
class Simu61850Controller;

/// 将页面控制器提供的协议能力适配为业务层通信端口。
class PointMatchTransportAdapter final : public PointMatchTransport
{
    Q_OBJECT
public:
    PointMatchTransportAdapter(Simu104Controller *simu104,
                               Simu61850Controller *simu61850,
                               QObject *parent = nullptr);

    bool is104Connected() const override;
    int commonAddress() const override;
    bool is61850ServerRunning() const override;
    int clientCount() const override;
    bool hasRequiredReportReceivers() const override;
    bool is61850PointReady(const QString &reference, int pointType) const override;
    bool is61850PointChannelReady(const QString &reference, int pointType) const override;
    bool isAsyncPointReady(const QString &reference, int pointType) const override;
    PointMatchReadiness asyncPointReadiness(const QString &reference,
                                            int pointType) const override;
    quint64 requestUpdate(const QString &reference, int pointType, const QVariant &value,
                          const QDateTime &timestamp) override;
    void cancelUpdate(quint64 requestId) override;
    bool readYXValue(const QString &reference, bool &value) const override;
    bool simulateYX(const QString &reference, bool value, quint8 quality,
                    const QDateTime &timestamp) override;
    bool simulateYC(const QString &reference, double value, quint8 quality,
                    const QDateTime &timestamp) override;
    bool sendRemoteControl(int ioa, bool close) override;
    bool sendSetpoint(int ioa, double value) override;

private:
    Simu104Controller *m_simu104 = nullptr;
    Simu61850Controller *m_simu61850 = nullptr;
};
