#include "logarchive.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <private/qzipwriter_p.h>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <io.h>
#else
#include <sys/stat.h>
#endif

namespace {
// Compare the opened file, rather than its pathname: rotation can replace the
// pathname with a new file of the same or greater length.
QByteArray fileIdentity(const QFile &file)
{
#ifdef Q_OS_WIN
    BY_HANDLE_FILE_INFORMATION info;
    const int descriptor = file.handle();
    if (descriptor < 0) return {};
    const auto handle = reinterpret_cast<HANDLE>(_get_osfhandle(descriptor));
    if (handle == INVALID_HANDLE_VALUE || !GetFileInformationByHandle(handle, &info)) return {};
    return QByteArray::number(quint64(info.dwVolumeSerialNumber)) + ':'
        + QByteArray::number(quint64(info.nFileIndexHigh)) + ':' + QByteArray::number(quint64(info.nFileIndexLow))
        + ':' + QByteArray::number(quint64(info.ftCreationTime.dwHighDateTime))
        + ':' + QByteArray::number(quint64(info.ftCreationTime.dwLowDateTime));
#else
    struct stat info;
    if (fstat(file.handle(), &info) != 0) return {};
    return QByteArray::number(quint64(info.st_dev)) + ':' + QByteArray::number(quint64(info.st_ino));
#endif
}

bool containedFile(const QString &root, const QString &relative)
{
    if (relative.isEmpty() || QDir::isAbsolutePath(relative)
        || QDir::cleanPath(relative) != relative || relative.contains('\\'))
        return false;
    const QStringList parts = relative.split('/');
    if (parts.contains(QStringLiteral("..")))
        return false;
    QString current = root;
    if (QFileInfo(current).isSymLink())
        return false;
    for (const auto &part : parts) {
        current = QDir(current).filePath(part);
        if (QFileInfo(current).isSymLink())
            return false;
    }
    const auto base = QFileInfo(root).canonicalFilePath();
    const QFileInfo file(current);
    return !base.isEmpty() && file.isFile()
        && file.canonicalFilePath().startsWith(base + '/');
}
}

QVector<LogArchive::File> LogArchive::listFiles(
    const QString &globalRoot, const QString &projectRoot, const QDate &from, const QDate &to)
{
    QVector<File> result;
    if (!from.isValid() || !to.isValid() || from > to)
        return result;
    const QRegularExpression pattern(QStringLiteral("^(\\d{8})(?:_[^.]+)?\\.log(?:\\.[12])?$"));
    const QStringList roots{globalRoot, projectRoot};
    for (int i = 0; i < roots.size(); ++i) {
        if (roots[i].isEmpty())
            continue;
        for (const auto &category : {QStringLiteral("system"), QStringLiteral("communication"),
                                     QStringLiteral("performance")}) {
            const QDir directory(QDir(roots[i]).filePath(category));
            for (const auto &info : directory.entryInfoList(QDir::Files | QDir::NoSymLinks, QDir::Name)) {
                const auto match = pattern.match(info.fileName());
                const auto date = QDate::fromString(match.captured(1), QStringLiteral("yyyyMMdd"));
                const QString relative = category + '/' + info.fileName();
                if (!match.hasMatch() || !date.isValid() || date < from || date > to
                    || !containedFile(roots[i], relative))
                    continue;
                QFile source(info.absoluteFilePath());
                const bool opened = source.open(QIODevice::ReadOnly);
                result.append({roots[i], relative,
                    (i == 0 ? QStringLiteral("global/") : QStringLiteral("project/")) + relative,
                    opened ? source.size() : info.size(), opened ? fileIdentity(source) : QByteArray{}});
            }
        }
    }
    return result;
}

LogArchive::Result LogArchive::create(const QVector<File> &files)
{
    if (files.isEmpty())
        return {{}, QStringLiteral("请选择需要导出的日志。")};
    if (files.size() > 512)
        return {{}, QStringLiteral("一次最多导出 512 个日志文件，请缩小日期范围。")};
    qint64 total = 0;
    QSet<QString> names;
    for (const auto &file : files) {
        const QString expectedGlobal = QStringLiteral("global/") + file.relativePath;
        const QString expectedProject = QStringLiteral("project/") + file.relativePath;
        if (file.bytes < 0 || file.bytes > MaxSourceBytes - total)
            return {{}, QStringLiteral("所选日志超过 64 MiB，请缩小日期范围或减少文件。")};
        if (!containedFile(file.root, file.relativePath)
            || (file.archivePath != expectedGlobal && file.archivePath != expectedProject)
            || names.contains(file.archivePath))
            return {{}, QStringLiteral("日志路径无效、重复或文件已被移动，请刷新后重试。")};
        names.insert(file.archivePath);
        total += file.bytes;
    }
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    // Keep the Qt 6 Core private ZIP API confined here.
    QZipWriter zip(&buffer);
    zip.setCompressionPolicy(QZipWriter::AlwaysCompress);
    for (const auto &entry : files) {
        QFile file(QDir(entry.root).filePath(entry.relativePath));
        if (!file.open(QIODevice::ReadOnly))
            return {{}, QStringLiteral("无法读取日志：%1").arg(entry.relativePath)};
        if (entry.identity.isEmpty() || fileIdentity(file) != entry.identity)
            return {{}, QStringLiteral("日志已轮转或被替换，请刷新后重试：%1").arg(entry.relativePath)};
        const auto bytes = file.read(entry.bytes);
        if (bytes.size() != entry.bytes || file.error() != QFileDevice::NoError)
            return {{}, QStringLiteral("日志已轮转或读取失败，请刷新后重试：%1").arg(entry.relativePath)};
        zip.addFile(entry.archivePath, bytes);
        if (zip.status() != QZipWriter::NoError)
            return {{}, QStringLiteral("日志打包失败。")};
    }
    zip.close();
    if (zip.status() != QZipWriter::NoError)
        return {{}, QStringLiteral("日志打包失败。")};
    return {data, {}};
}

bool LogArchive::save(const QByteArray &data, const QString &path, QString *error)
{
    QSaveFile file(path);
    if (data.isEmpty() || !file.open(QIODevice::WriteOnly)
        || file.write(data) != data.size() || !file.commit()) {
        if (error)
            *error = QStringLiteral("日志保存失败：%1").arg(file.errorString());
        return false;
    }
    if (error)
        error->clear();
    return true;
}
