#pragma once
#include <QTcpServer>

class Simu104Model;

/// IEC 104 服务端（接收主站模拟连接）
class Iec104Server : public QTcpServer
{
    Q_OBJECT
public:
    explicit Iec104Server(QObject *parent = nullptr);

    /// 设置点表模型，连接建立后传给 Iec104Connection
    void setPointModel(Simu104Model *model);

protected:
    void incomingConnection(qintptr handle) override;

private:
    Simu104Model *m_pointModel = nullptr;
};
