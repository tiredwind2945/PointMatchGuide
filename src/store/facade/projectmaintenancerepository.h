#pragma once

#include "store/metadata/projectoverviewreader.h"
#include <QByteArray>

struct ProjectMaintenanceSnapshot
{
    ProjectImportOverview overview;
    QByteArray iniContents;
    QByteArray databaseHash;
    qint64 databaseSize = 0;
    qint64 databaseModified = 0;
    QString error;
    bool isValid() const { return error.isEmpty() && overview.isValid(); }
};

struct ProjectMetadataEdit
{
    QString name, station, voltage, description, mode;
};

struct ProjectMaintenanceResult
{
    QString error;
    bool directoryRemoved = false;
};

/// Maintains an existing, inactive project; every call owns its SQL connections.
class ProjectMaintenanceRepository
{
public:
    static ProjectMaintenanceSnapshot read(const QString &directory);
    static ProjectMaintenanceResult edit(const ProjectMaintenanceSnapshot &expected,
                                         const ProjectMetadataEdit &edit, const QString &configPath);
    static ProjectMaintenanceResult remove(const ProjectMaintenanceSnapshot &expected,
                                           const QString &configPath);
};
