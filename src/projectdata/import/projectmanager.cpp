#include "projectdata/import/projectmanager.h"
#include "store/facade/dbmanager.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QCryptographicHash>
#include <QDebug>

ProjectManager& ProjectManager::instance()
{
    static ProjectManager inst;
    return inst;
}

QString ProjectManager::projectName() const
{
    return QDir(m_projectDir).dirName();
}

// ============================================================================
// 目录工具
// ============================================================================

QString ProjectManager::getSubDir(const QString &subPath) const
{
    if (m_projectDir.isEmpty())
        return {};
    return QDir(m_projectDir).absoluteFilePath(subPath);
}

QString ProjectManager::ensureSubDir(const QString &subPath)
{
    if (m_projectDir.isEmpty())
        return {};

    QString path = getSubDir(subPath);
    QDir dir(path);
    if (!dir.exists() && !dir.mkpath("."))
        return {};
    return path;
}

QString ProjectManager::createProjectDirs(const QString &parentDir, const QString &projectName)
{
    QString root = QDir(parentDir).absoluteFilePath(projectName);
    QDir rootDir(root);

    if (rootDir.exists()) {
        qWarning() << "Directory already exists:" << root;
        return {};
    }

    if (!rootDir.mkpath(".")) {
        qCritical() << "Failed to create directory:" << root;
        return {};
    }

    QStringList subDirs = {
        "files/scd",
        "files/rcd",
        "files/cime",
        "files/point",
        "files/alarm",
        "report",
        "export",
        "logs",
        "temp",
    };
    for (const auto &sub : subDirs) {
        QDir d(root + "/" + sub);
        if (!d.exists() && !d.mkpath(".")) {
            qCritical() << "Failed to create subdir:" << d.absolutePath();
            QDir(root).removeRecursively();
            return {};
        }
    }

    qDebug() << "Project directories created:" << root;
    return root;
}

// ============================================================================
// 导入文件管理
// ============================================================================

int ProjectManager::importFile(const QString &srcPath, int fileType,
                               QString *outDestPath)
{
    if (outDestPath)
        outDestPath->clear();
    ProjectFileRegistration registration;
    if (!stageFile(srcPath, fileType, &registration))
        return -1;
    int fileId = DBManager::instance().saveProjectFile(
        registration.fileType, registration.version, registration.fileName,
        registration.filePath, registration.fileSize, registration.md5);
    if (fileId < 0) {
        qWarning() << "Failed to save project_file, cleaning up:" << registration.filePath;
        discardStagedFile(registration);
        return -1;
    }
    if (outDestPath)
        *outDestPath = registration.filePath;
    return fileId;
}

bool ProjectManager::stageFile(const QString &srcPath, int fileType,
                               ProjectFileRegistration *registration)
{
    if (registration)
        *registration = {};
    if (!registration || m_projectDir.isEmpty() || fileTypeName(fileType) == QStringLiteral("UNKNOWN"))
        return false;

    const QFileInfo srcInfo(srcPath);
    if (!srcInfo.isFile())
        return false;

    ProjectFileRegistration staged;
    staged.fileType = fileType;
    staged.version = DBManager::instance().getNextFileVersion(fileType);
    staged.fileName = srcInfo.fileName();
    const QString destDir = ensureSubDir(QStringLiteral("files/%1/%2")
        .arg(fileTypeName(fileType).toLower(), staged.version));
    if (destDir.isEmpty())
        return false;

    staged.filePath = QDir(destDir).absoluteFilePath(staged.fileName);
    if (QFileInfo::exists(staged.filePath)) {
        const QString suffix = srcInfo.suffix().isEmpty()
            ? QString() : QStringLiteral(".") + srcInfo.suffix();
        staged.filePath = QDir(destDir).absoluteFilePath(
            srcInfo.completeBaseName() + QStringLiteral("_")
            + QString::number(QDateTime::currentMSecsSinceEpoch()) + suffix);
    }
    if (!QFile::copy(srcPath, staged.filePath)) {
        QDir().rmdir(destDir);
        return false;
    }

    const QFileInfo copiedInfo(staged.filePath);
    staged.fileSize = copiedInfo.size();
    staged.md5 = calculateMd5(staged.filePath);
    staged.needsRegistration = true;
    if (staged.md5.isEmpty()) {
        discardStagedFile(staged);
        return false;
    }
    *registration = staged;
    return true;
}

bool ProjectManager::discardStagedFile(const ProjectFileRegistration &registration)
{
    if (!registration.needsRegistration || registration.filePath.isEmpty())
        return true;
    const QFileInfo info(registration.filePath);
    const bool removed = !info.exists() || QFile::remove(registration.filePath);
    if (removed)
        QDir().rmdir(info.absolutePath());
    return removed;
}

QString ProjectManager::getDestPath(const QString &srcPath, int fileType) const
{
    if (m_projectDir.isEmpty())
        return {};

    QFileInfo srcInfo(srcPath);
    if (!srcInfo.isFile())
        return {};

    // 用 "1" 作为默认版本号（仅预测路径，不写 DB）
    QString typeDir = fileTypeName(fileType).toLower();
    QString dir = getSubDir(QString("files/%1/1").arg(typeDir));
    if (dir.isEmpty())
        return {};

    return QDir(dir).absoluteFilePath(srcInfo.fileName());
}

QString ProjectManager::fileTypeName(int fileType)
{
    switch (fileType) {
        case FT_SCD:   return "SCD";
        case FT_RCD:   return "RCD";
        case FT_CIME:  return "CIME";
        case FT_POINT: return "POINT";
        case FT_ALARM: return "ALARM";
        default:       return "UNKNOWN";
    }
}

// ============================================================================
// 辅助方法
// ============================================================================

QString ProjectManager::calculateMd5(const QString &filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
        return {};

    QCryptographicHash hash(QCryptographicHash::Md5);
    while (!file.atEnd())
        hash.addData(file.read(64 * 1024));

    file.close();
    return hash.result().toHex().toLower();
}
