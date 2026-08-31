#pragma once

#include <QMap>
#include <QString>

/// 导入卡片的展示快照。开始、失败或取消不会覆盖上一次成功的文件信息。
struct ImportFileStatus
{
    QString filePath;
    QString fileName;
    QString importTime;
    QMap<QString, qint64> pointCounts;
    bool importing = false;
    QString lastError;

    void begin();
    void finish(const QString &error = QString());
    QString statusText() const;
    QString detailsText() const;
};
