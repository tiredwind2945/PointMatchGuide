#include "importfilestatus.h"

#include <QStringList>

void ImportFileStatus::begin()
{
    importing = true;
    lastError.clear();
}

void ImportFileStatus::finish(const QString &error)
{
    importing = false;
    lastError = error;
}

QString ImportFileStatus::statusText() const
{
    if (importing)
        return QStringLiteral("导入中…");
    if (!filePath.isEmpty())
        return lastError.isEmpty() ? QStringLiteral("已导入")
                                  : QStringLiteral("已导入（本次失败，保留原文件）");
    return lastError.isEmpty() ? QStringLiteral("未导入") : QStringLiteral("导入失败");
}

QString ImportFileStatus::detailsText() const
{
    if (filePath.isEmpty())
        return QStringLiteral("尚无成功导入的文件");
    qint64 total = 0;
    QStringList counts;
    for (auto it = pointCounts.cbegin(); it != pointCounts.cend(); ++it) {
        total += it.value();
        counts.append(QStringLiteral("%1 %2").arg(it.key()).arg(it.value()));
    }
    return QStringLiteral("文件：%1\n导入时间：%2    共 %3 点%4")
        .arg(fileName, importTime.isEmpty() ? QStringLiteral("未知") : importTime)
        .arg(total)
        .arg(counts.isEmpty() ? QString() : QStringLiteral("（%1）").arg(counts.join(QStringLiteral(" / "))));
}
