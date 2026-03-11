#pragma once
#include <QTcpServer>

class Iec104Server : public QTcpServer
{
    Q_OBJECT
public:
    explicit Iec104Server(QObject *parent = nullptr);

protected:
    void incomingConnection(qintptr handle) override;
};
