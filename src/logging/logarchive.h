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
    QByteArray identity;
};
struct Result {
    QByteArray data;
    QString error;
};
constexpr qint64 MaxSourceBytes = 64 * 1024 * 1024;

// Only known log directories and dated log/rotation files are enumerated.
QVector<File> listFiles(const QString &globalRoot, const QString &projectRoot,
                        const QDate &from, const QDate &to);
// Verifies the listed opened-file identity, then captures its byte prefix;
// queued/new log entries are not included. A same-name rotation is rejected.
Result create(const QVector<File> &files);
bool save(const QByteArray &data, const QString &path, QString *error);
}
