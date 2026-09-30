#pragma once

#include <QMap>
#include <QString>
#include <QVariantMap>
#include <QVector>

struct ProjectImportOverview
{
    QString directory;
    QString name;
    QString mode;
    QVariantMap metadata;
    QVector<QVariantMap> files;
    QMap<int, QMap<QString, qint64>> counts;
    QString error;
    bool isValid() const { return error.isEmpty() && !directory.isEmpty(); }
};

/// 一次性只读快照；连接仅在调用线程中创建和销毁，不改变活动工程单例。
class ProjectOverviewReader
{
public:
    static ProjectImportOverview read(const QString &directory);
};
