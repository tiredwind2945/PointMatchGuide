#pragma once

#include "ui/qml/states/importpagestate.h"
#include "ui/qml/states/networkpagestate.h"
#include <QFile>
#include <QJsonDocument>
#include <QNetworkInterface>

namespace NetworkTestFixture {
inline QString localAddress()
{
    for (const auto &address : QNetworkInterface::allAddresses()) {
        if (address.protocol() != QAbstractSocket::IPv4Protocol || address.isLoopback()) continue;
        const auto text = address.toString();
        if (Iec61850NetworkValidation::validate({"test104", text, "255.255.255.255", {}}).isEmpty()) return text;
    }
    return {};
}

inline ImportPageState::NetworkFactory factory(QList<QJsonObject> *requests = nullptr)
{
    const auto ip = localAddress();
    return [ip, requests](ImportPageState *imports) {
        NetworkInterfaceInfo client; client.name = "test104"; client.ip = ip; client.netmask = "255.255.255.255";
        NetworkInterfaceInfo server; server.name = "test61850"; server.ip = "192.0.2.10"; server.netmask = "255.255.255.0";
        return new NetworkPageState(imports, [] { return ManagedNetworkRecoverySnapshot{}; },
            [requests](QProcess *process, const QString &path) {
                QFile file(path);
                const auto request = file.open(QIODevice::ReadOnly)
                    ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject{};
                if (requests) requests->append(request);
                if (request.value("combined").toBool())
                    process->start("/bin/sh", {"-c", "printf '%s\\n' '{\"event\":\"combinedStage\",\"stage\":\"104\"}'; read reply; exit 1"});
                else process->start(request.value("static104Batch").isArray() ? "/bin/true" : "/bin/false", {});
            }, [client, server] { return QVector<NetworkInterfaceInfo>{client, server}; });
    };
}

inline void selectSeparateCards(NetworkPageState *network)
{
    if (network->channel104Supported()) network->setField("clientCard", "test104");
    if (network->serverSupported()) network->setField("netcard", network->channel104Supported() ? "test104" : "test61850");
}
}
