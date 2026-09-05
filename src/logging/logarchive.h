#pragma once

#include <QByteArray>
#include <QDate>
#include <QStringList>
#include <QVector>

namespace LogArchive {
struct File {
    QString root;
    QString relativePath;
    QString archivePath;
    qint64 bytes = 0;
};
struct Result {
    QByteArray data;
    QString error;
};
constexpr qint64 MaxSourceBytes = 64 * 1024 * 1024;
constexpr qint64 MaxQrBytes = 8 * 1024 * 1024;

// Only known log directories and dated log/rotation files are enumerated.
QVector<File> listFiles(const QString &globalRoot, const QString &projectRoot,
                        const QDate &from, const QDate &to);
// Captures the listed byte prefix of each file; queued/new log entries are not included.
Result create(const QVector<File> &files);
bool save(const QByteArray &data, const QString &path, QString *error);
}
