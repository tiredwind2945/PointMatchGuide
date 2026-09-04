#include "projectdata/import/cimeimportworker.h"

#include "integration/powercomm/dataparsers.h"
#include "store/metadata/projectstore.h"
#include "store/pointdata/pointtablestore.h"

#include <QCryptographicHash>
#include <QFile>
#include <QScopeGuard>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>

CimeImportWorker::CimeImportWorker(const QString &projectDir, int projectId,
                                   const QString &filePath,
                                   const ProjectFileRegistration &fileRegistration)
    : m_projectDir(projectDir)
    , m_projectId(projectId)
    , m_filePath(filePath)
    , m_fileRegistration(fileRegistration)
{
    m_connName = QStringLiteral("cime_worker_%1").arg(
        QString::number(reinterpret_cast<quintptr>(this), 16));
}

bool CimeImportWorker::openConnection(QSqlDatabase &db, QString *error) const
{
    db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connName);
    db.setDatabaseName(m_projectDir + QStringLiteral("/project.db"));
    if (db.open())
        return true;
    if (error)
        *error = QStringLiteral("无法打开工程数据库：%1").arg(db.lastError().text());
    return false;
}

void CimeImportWorker::closeConnection()
{
    QSqlDatabase::removeDatabase(m_connName);
}

void CimeImportWorker::process()
{
    emit progressText(QStringLiteral("正在解析 CIME 文件..."));
    CIMEParser parser;
    const auto parseResult = parser.parseFile(m_filePath);
    if (!parseResult) {
        emit finished(false, parseResult.error().message, 0);
        return;
    }

    QString md5 = m_fileRegistration.md5;
    if (md5.isEmpty()) {
        QFile file(m_filePath);
        if (!file.open(QIODevice::ReadOnly)) {
            emit finished(false, QStringLiteral("无法读取 CIME 文件：%1").arg(file.errorString()), 0);
            return;
        }
        QCryptographicHash hash(QCryptographicHash::Md5);
        if (!hash.addData(&file)) {
            emit finished(false, QStringLiteral("无法读取完整 CIME 文件。"), 0);
            return;
        }
        md5 = QString::fromLatin1(hash.result().toHex());
    }

    QVector<CimeRecord> records;
    for (const auto &sub : parser.substations()) {
        const auto append = [&](const QList<FesPoint> &points, const QString &type) {
            for (const auto &point : points) {
                CimeRecord record;
                record.cimeType = type;
                record.mrid = point.mRID;
                record.name = point.name;
                record.pathName = sub.pathName;
                record.substationId = sub.mRID;
                record.fileMd5 = md5;
                records.append(record);
            }
        };
        append(sub.yxPoints, QStringLiteral("YX"));
        append(sub.ycPoints, QStringLiteral("YC"));
    }
    if (records.isEmpty()) {
        emit finished(false, QStringLiteral("未解析到有效的 CIME 遥信/遥测记录，原数据保持不变。"), 0);
        return;
    }

    QString error;
    bool ok = false;
    {
        const auto cleanup = qScopeGuard([this]() { closeConnection(); });
        QSqlDatabase conn;
        if (!openConnection(conn, &error)) {
            emit finished(false, error, 0);
            return;
        }
        PointTableStore pointStore;
        pointStore.setDatabase(conn);
        ProjectStore projectStore;
        projectStore.setDatabase(conn);

        if (!conn.transaction()) {
            error = conn.lastError().text();
        } else {
            QSqlQuery clear(conn);
            bool writeOk = clear.exec(QStringLiteral("DELETE FROM cime_records"));
            if (!writeOk)
                error = clear.lastError().text();
            int done = 0;
            for (const auto &record : records) {
                if (!writeOk)
                    break;
                writeOk = pointStore.saveCimeRecord(
                    record.cimeType, record.mrid, record.name, record.pathName,
                    record.substationId, record.voltageLevelId, record.bayId,
                    record.fileMd5) > 0;
                if (!writeOk)
                    error = QStringLiteral("保存 CIME 记录失败。");
                ++done;
                if ((done % 200) == 0 || done == records.size())
                    emit progress(done, records.size());
            }
            if (writeOk && m_fileRegistration.needsRegistration) {
                writeOk = projectStore.saveProjectFileInTransaction(
                    m_fileRegistration.fileType, m_fileRegistration.version,
                    m_fileRegistration.fileName, m_fileRegistration.filePath,
                    m_fileRegistration.fileSize, m_fileRegistration.md5) > 0;
                if (!writeOk)
                    error = QStringLiteral("登记 CIME 文件版本失败。");
            }
            ok = writeOk && conn.commit();
            if (!ok) {
                if (writeOk)
                    error = conn.lastError().text();
                conn.rollback();
            }
        }
        conn.close();
    }
    emit finished(ok, ok ? QString() : QStringLiteral("CIME 写库失败，原数据保持不变：%1").arg(error),
                  ok ? records.size() : 0);
}
