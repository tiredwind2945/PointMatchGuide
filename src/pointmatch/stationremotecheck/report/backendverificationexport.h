#pragma once
#include "pointmatch/stationremotecheck/core/backendverificationtypes.h"
#include <QVector>
class BackendVerificationExport
{
public:
    static QString write(const QString &path, const QVector<BackendVerifyResult> &results);
    static QString write(const QString &path, const BackendVerificationSnapshot &snapshot);
};
