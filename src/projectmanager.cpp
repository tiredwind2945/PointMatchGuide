#include "projectmanager.h"
#include "dbmanager.h"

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
    if (!dir.exists())
        dir.mkpath(".");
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

int ProjectManager::importFile(const QString &srcPath, int fileType, int projectId,
                               QString *outDestPath)
{
    if (m_projectDir.isEmpty()) {
        qWarning() << "No project directory set.";
        return -1;
    }

    QFileInfo srcInfo(srcPath);
    if (!srcInfo.isFile()) {
        qWarning() << "Source file not found:" << srcPath;
        return -1;
    }

    // 1. 确定下一版本号
    QString version = DBManager::instance().getNextFileVersion(projectId, fileType);

    // 2. 构造目标路径：files/scd/N/filename.ext
    QString typeDir = fileTypeName(fileType).toLower();
    QString destDir = ensureSubDir(QString("files/%1/%2").arg(typeDir, version));
    if (destDir.isEmpty())
        return -1;

    QString destPath = QDir(destDir).absoluteFilePath(srcInfo.fileName());

    // 3. 文件名冲突时加时间戳
    if (QFileInfo::exists(destPath)) {
        QString base = srcInfo.completeBaseName();
        QString ext  = srcInfo.suffix();
        destPath = QDir(destDir).absoluteFilePath(
            base + "_" + QString::number(QDateTime::currentMSecsSinceEpoch()) + "." + ext);
    }

    // 4. 复制文件
    if (!QFile::copy(srcPath, destPath)) {
        qWarning() << "Failed to copy file to:" << destPath;
        return -1;
    }

    // 5. 计算 MD5
    QString md5 = calculateMd5(destPath);

    // 5.5 返回复制后的路径
    if (outDestPath)
        *outDestPath = destPath;

    // 6. 写入 project_file 表
    qint64 fileSize = srcInfo.size();
    int fileId = DBManager::instance().saveProjectFile(
        projectId, fileType, version,
        srcInfo.fileName(), destPath, fileSize, md5);
    if (fileId < 0) {
        qWarning() << "Failed to save project_file, cleaning up:" << destPath;
        QFile::remove(destPath);
        return -1;
    }

    qDebug() << "File imported:" << srcPath
             << "→" << destPath
             << "version:" << version
             << "md5:" << md5;
    return fileId;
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
