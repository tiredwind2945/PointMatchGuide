#pragma once
#include "metadatatypes.h"
#include <QVector>
struct RecentProjectSnapshot { QVector<RecentProject> projects; QString error; };
class RecentProjectRepository {
public:
    static RecentProjectSnapshot read(const QString &configPath);
    static RecentProjectSnapshot remember(const QString &configPath,const QString &directory);
    static RecentProjectSnapshot remove(const QString &configPath,const QString &directory);
};
