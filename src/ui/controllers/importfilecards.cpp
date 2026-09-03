#include "importcontroller.h"

#include "ui/context/projectuicontext.h"
#include "ui/pages/import/importpagewidget.h"

#include "store/facade/dbmanager.h"
#include <QDateTime>
#include <QFileInfo>

void ImportController::updateFileStatus(int fileType, bool importing, const QString &error)
{
    auto &status = m_fileStatuses[fileType];
    if (importing) status.begin();
    else status.finish(error);
    refreshFileCards();
}

void ImportController::refreshFileCards(bool resetAttempts)
{
    if (resetAttempts) m_fileStatuses.clear();
    const QString paths[] = {QString(), m_projectContext->scdFile(),
                             m_projectContext->rcdFile(), m_projectContext->cimeFile(),
                             m_projectContext->excelFile()};
    auto &db = DBManager::instance();
    bool busy = false;
    for (const auto &status : qAsConst(m_fileStatuses)) busy |= status.importing;
    for (int type = 1; type <= 4; ++type) {
        auto &status = m_fileStatuses[type];
        // 正在替换时继续展示旧快照，不把尚未完成的新版本误标为成功。
        if (!status.importing) {
            status.filePath = paths[type];
            status.fileName = QFileInfo(paths[type]).fileName();
            status.importTime.clear();
            status.pointCounts.clear();
            if (db.isProjectOpen() && !status.filePath.isEmpty()) {
                for (const auto &file : db.getProjectFiles(type)) {
                    if (file.value("file_path").toString() != status.filePath) continue;
                    status.fileName = file.value("file_name").toString();
                    // SQLite CURRENT_TIMESTAMP 保存 UTC；界面以用户本地时间展示。
                    auto time = QDateTime::fromString(file.value("create_time").toString(),
                                                     QStringLiteral("yyyy-MM-dd HH:mm:ss"));
                    time.setTimeSpec(Qt::UTC);
                    status.importTime = time.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
                    break;
                }
                status.pointCounts = db.importedPointCounts(type);
            }
        }
        m_view.page_data_import->setFileStatus(type, status, db.isProjectOpen(), busy);
    }
}
