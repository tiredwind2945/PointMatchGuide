#include "iec104server.h"
#include "iec104connection.h"
#include <QTcpSocket>

Iec104Server::Iec104Server(QObject *parent)
    : QTcpServer(parent)
{
}

void Iec104Server::incomingConnection(qintptr handle)
{
    QTcpSocket *sock = new QTcpSocket(this);
    sock->setSocketDescriptor(handle);

    auto *conn = new Iec104Connection(sock, this);
    connect(conn, &Iec104Connection::disconnected,
            conn, &QObject::deleteLater);
}
