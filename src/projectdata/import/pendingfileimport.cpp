#include "projectdata/import/pendingfileimport.h"

#include "store/facade/dbmanager.h"
#include "projectdata/import/projectmanager.h"
#include <QFileInfo>
#include <QDebug>

PendingFileImport::~PendingFileImport()
{
    rollback();
}

bool PendingFileImport::begin(const QString &sourcePath, int fileType)
{
    rollback();
    m_filePath.clear();
    m_registration = {};
    auto &db = DBManager::instance();
    for (const auto &file : db.getProjectFiles(fileType)) {
        if (file.value("is_current").toInt() == 1) {
            const QString current = file.value("file_path").toString();
            // 工程内当前文件再次解析时复用已有版本，不复制或删除它。
            const Qt::CaseSensitivity pathCase =
#ifdef Q_OS_WIN
                Qt::CaseInsensitive;
#else
                Qt::CaseSensitive;
#endif
            if (QFileInfo(current).isFile()
                && QFileInfo(current).absoluteFilePath().compare(
                       QFileInfo(sourcePath).absoluteFilePath(), pathCase) == 0) {
                m_filePath = current;
                m_registration.fileType = fileType;
                m_registration.version = file.value("version").toString();
                m_registration.fileName = file.value("file_name").toString();
                m_registration.filePath = current;
                m_registration.fileSize = file.value("file_size").toLongLong();
                m_registration.md5 = file.value("md5").toString();
                return true;
            }
            break;
        }
    }
    m_pending = ProjectManager::instance().stageFile(sourcePath, fileType, &m_registration);
    m_filePath = m_pending ? m_registration.filePath : QString();
    return m_pending;
}

void PendingFileImport::commit()
{
    m_pending = false;
}

void PendingFileImport::rollback()
{
    if (!m_pending)
        return;
    if (!ProjectManager::discardStagedFile(m_registration))
        qWarning() << "Cannot remove rejected import copy:" << m_filePath;
    m_pending = false;
}
