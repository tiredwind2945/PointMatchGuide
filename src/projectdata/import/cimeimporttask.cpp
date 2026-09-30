#include "cimeimporttask.h"
#include "cimeimportworker.h"
#include "store/metadata/projectoverviewreader.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QTemporaryDir>

CimeImportResult CimeImportTask::run(const QString &projectDirectory, const QString &sourceFile)
{
    CimeImportResult result;
    const auto project = ProjectOverviewReader::read(projectDirectory);
    if (!project.isValid()) {
        result.error = project.error;
        return result;
    }
    bool hasScd = false;
    for (const auto &file : project.files)
        hasScd |= file.value(QStringLiteral("file_type")).toInt() == ProjectManager::FT_SCD
            && !file.value(QStringLiteral("file_path")).toString().isEmpty();
    if (!hasScd) {
        result.error = QStringLiteral("请先导入 SCD 文件，再导入 CIME。");
        return result;
    }
    QLockFile lock(QDir(project.directory).filePath(QStringLiteral(".qmlimport.lock")));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(0)) {
        result.error = QStringLiteral("另一个导入任务正在使用此工程，请稍后重试。");
        return result;
    }
    const QFileInfo source(sourceFile);
    if (!source.isFile()) {
        result.error = QStringLiteral("请选择可读取的 CIME 文件。");
        return result;
    }
    const QString base = QDir(project.directory).filePath(QStringLiteral("files/cime"));
    if (!QDir().mkpath(base)) {
        result.error = QStringLiteral("无法创建 CIME 文件目录。");
        return result;
    }
    // Unique directories avoid collisions with Widgets imports and previous versions.
    // Only the worker transaction allocates the database version, after parsing succeeds.
    QTemporaryDir snapshot(base + QStringLiteral("/import-XXXXXX"));
    if (!snapshot.isValid()) {
        result.error = QStringLiteral("无法创建 CIME 文件快照目录。");
        return result;
    }
    ProjectFileRegistration registration;
    registration.fileType = ProjectManager::FT_CIME;
    registration.fileName = source.fileName();
    registration.filePath = snapshot.filePath(source.fileName());
    registration.needsRegistration = true;
    if (!QFile::copy(source.absoluteFilePath(), registration.filePath)) {
        result.error = QStringLiteral("CIME 文件快照创建失败，原数据保持不变。");
        return result;
    }
    QFile copied(registration.filePath);
    QCryptographicHash hash(QCryptographicHash::Md5);
    if (!copied.open(QIODevice::ReadOnly) || !hash.addData(&copied)) {
        result.error = QStringLiteral("无法读取完整 CIME 文件快照。");
        return result;
    }
    registration.fileSize = copied.size();
    registration.md5 = QString::fromLatin1(hash.result().toHex());
    copied.close();

    CimeImportWorker worker(project.directory, 1, registration.filePath, registration);
    QObject::connect(&worker, &CimeImportWorker::finished, &worker,
                     [&result](bool ok, const QString &error, int saved) {
        result.committed = ok;
        result.saved = saved;
        result.error = error;
    });
    worker.process();
    if (result.committed)
        snapshot.setAutoRemove(false);
    else if (result.error.isEmpty())
        result.error = QStringLiteral("CIME 导入未完成，原数据保持不变。");
    return result;
}
