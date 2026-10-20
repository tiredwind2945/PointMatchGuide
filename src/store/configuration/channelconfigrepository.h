#pragma once
#include "configurationtypes.h"
#include <QVariantMap>

struct ChannelConfigSnapshot
{
    Iec104Config client;
    Protocol61850Config server;
    QVector<QVariantMap> ieds;
    QString directory, error;
    bool serverConfigured = false;
};
class ChannelConfigRepository
{
public:
    static ChannelConfigSnapshot read(const QString &directory);
    // Save exactly one section; current SCD path is always read from project_file.
    static QString save(const QString &directory, const Iec104Config &client,
                        const Protocol61850Config &server, bool serverSection);
};
