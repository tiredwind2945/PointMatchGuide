#include "projectdata/import/pendingfileimport.h"

#include "store/facade/dbmanager.h"
#include "projectdata/import/projectmanager.h"
#include <QFile>
#include <QFileInfo>
#include <QDebug>

PendingFileImport::~PendingFileImport()
{
    rollback();
}

bool PendingFileImport::begin(const QString &sourcePath, int fileType)
{
    rollback();
    m_fileType = fileType;
    m_previousId = 0;
    m_filePath.clear();
    auto &db = DBManager::instance();
    for (const auto &file : db.getProjectFiles(fileType)) {
        if (file.value("is_current").toInt() == 1) {
            m_previousId = file.value("id").toInt();
            const QString current = file.value("file_path").toString();
            // 工程内当前文件再次解析时复用已有版本，不复制或删除它。
            if (QFileInfo(current).isFile()
                && QFileInfo(current).absoluteFilePath() == QFileInfo(sourcePath).absoluteFilePath()) {
                m_filePath = current;
                return true;
            }
            break;
        }
    }
    const int id = ProjectManager::instance().importFile(sourcePath, fileType, &m_filePath);
    m_pending = id > 0 && !m_filePath.isEmpty();
    if (!m_pending) {
        // 登记失败也恢复 current，防止底层在插入失败前已清除旧标记。
        db.setProjectFileCurrent(fileType, m_previousId);
        m_filePath.clear();
    }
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
    auto &db = DBManager::instance();
    // 仅删除本对象成功登记的精确副本路径，绝不触及用户选择的源文件。
    if (db.deleteProjectFile(m_fileType, m_filePath)) {
        if (!QFile::remove(m_filePath))
            qWarning() << "Cannot remove rejected import copy:" << m_filePath;
    }
    db.setProjectFileCurrent(m_fileType, m_previousId);
    m_pending = false;
}
