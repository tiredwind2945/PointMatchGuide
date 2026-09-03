#include "rcdimportworker.h"

#include "store/pointdata/mappingstore.h"
#include "projectdata/mapping/mappingrebuild.h"
#include "store/pointdata/pointtablestore.h"
#include "store/pointdata/iedstore.h"
#include "projectdata/pointtypes.h"
#include "integration/powercomm/dataparsers.h"
static_assert(RCD_PARSER_ABI_VERSION == 4, "RcdParser ABI mismatch");

#include <QSqlDatabase>
#include <QSqlError>
#include <QDebug>
#include <QStringList>
#include <QScopeGuard>

RcdImportWorker::RcdImportWorker(const QString &projectDir, int projectId,
                                 const QString &filePath)
    : m_projectDir(projectDir)
    , m_projectId(projectId)
    , m_filePath(filePath)
{
    // 每个实例使用唯一连接名：重复导入时旧连接已移除，避免 addDatabase 命名冲突
    m_connName = QStringLiteral("rcd_worker_%1").arg(
        QString::number(reinterpret_cast<quintptr>(this), 16));
}

bool RcdImportWorker::openConnection(QSqlDatabase &db, QString *error) const
{
    db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connName);
    db.setDatabaseName(m_projectDir + QStringLiteral("/project.db"));
    if (!db.open()) {
        if (error)
            *error = QStringLiteral("无法打开工程数据库：%1").arg(db.lastError().text());
        return false;
    }
    return true;
}

void RcdImportWorker::closeConnection()
{
    QSqlDatabase::removeDatabase(m_connName);
}

void RcdImportWorker::process()
{
    // 1. 解析（工作线程中执行，不阻塞主线程事件循环）
    emit progressText(QStringLiteral("正在解析 RCD 文件..."));
    RcdParser rcdParser;
    const auto parseStatus = rcdParser.parse(m_filePath);
    if (!parseStatus) {
        // 将公共解析器提供的上下文反馈给用户，便于直接定位格式错误。
        const auto &parseError = parseStatus.error();
        QString message = QStringLiteral("RCD 文件解析失败，数据未入库：%1")
                              .arg(parseError.message);
        const int line = parseError.context.value(QStringLiteral("line")).toInt();
        const QString field = parseError.context.value(QStringLiteral("field")).toString();
        const QString value = parseError.context.value(QStringLiteral("value")).toString();
        QStringList details;
        if (line > 0)
            details << QStringLiteral("第 %1 行").arg(line);
        if (!field.isEmpty())
            details << QStringLiteral("字段 %1").arg(field);
        if (!value.isEmpty())
            details << QStringLiteral("值 %1").arg(value);
        if (!details.isEmpty())
            message += QStringLiteral("（%1）").arg(details.join(QStringLiteral("，")));
        emit finished(false, message, 0);
        return;
    }

    const auto yxList = rcdParser.yxList();
    const auto ycList = rcdParser.ycList();
    const auto ykList = rcdParser.ykList();
    const auto ytList = rcdParser.ytList();
    const int totalPoints = yxList.size() + ycList.size() + ykList.size() + ytList.size();
    if (totalPoints <= 0) {
        emit finished(false, QStringLiteral("未从文件中解析到有效的遥信/遥测/遥控/遥调数据。"), 0);
        return;
    }

    bool ok = false;
    QString error;
    int saved = 0;
    {
        // 在所有数据库/Store 句柄析构后移除连接，包含打开/开启事务失败路径。
        const auto connectionCleanup = qScopeGuard([this]() { closeConnection(); });
        QSqlDatabase conn;
        if (!openConnection(conn, &error)) {
            emit finished(false, error, 0);
            return;
        }
        PointTableStore ptStore;
        ptStore.setDatabase(conn);
        MappingStore mapStore;
        mapStore.setDatabase(conn);
        IedStore iedStore;
        iedStore.setDatabase(conn);

        // 导入依赖当前表结构；项目明确不迁移历史库，因此在清理旧数据前
        // 给出精确字段诊断，避免把结构错误误报成顺序重复。
        if (!ptStore.validateRcdSchema(&error)) {
            error.prepend(QStringLiteral("RCD 数据写库失败："));
            conn.close();
            emit finished(false, error, 0);
            return;
        }

        // 2. 写库：清空旧 RCD 数据 + 批量插入（显式事务，避免逐条提交导致卡顿）
        emit progressText(QStringLiteral("正在保存 RCD 点表（共 %1 点）...").arg(totalPoints));
        if (!conn.transaction()) {
            error = conn.lastError().text();
            conn.close();
            emit finished(false, error, 0);
            return;
        }
        int tick = 0;
        bool writeOk = true;
        QString writeError;
        if (!mapStore.deletePointMappings(m_projectId, &writeError)
            || !ptStore.deleteRcdPoints(m_projectId, &writeError)) {
            writeOk = false;
        }
        const auto saveMergedMembers = [&](int rcdPointId,
                                           const QVector<PowerComm::Data::RcdMergedSignal> &members) {
            for (int index = 0; index < members.size() && writeOk; ++index) {
                const auto &member = members.at(index);
                // 第一个按公式顺序展开的子信号是顺序转发表的默认选择。
                // 叶子描述与引用一同落库，不能改用 SCD 或父合成量的描述。
                QString storeError;
                if (ptStore.saveRcdMergedMember(m_projectId, rcdPointId, index + 1,
                        member.reference, index == 0, member.description, member.alias,
                        &storeError) < 0) {
                    writeOk = false;
                    writeError = QStringLiteral("保存合并成员第 %1 条失败（Reference=%2）：%3")
                                     .arg(index + 1).arg(member.reference, storeError);
                }
            }
        };
        for (int index = 0; index < yxList.size() && writeOk; ++index) {
            const auto &yx = yxList.at(index);
            QString storeError;
            const int rcdPointId = ptStore.saveRcdPoint(
                m_projectId, index + 1, yx.yxNo, PointType::YX, yx.des, yx.des, yx.alias,
                yx.reference, yx.negative.toInt(), yx.timeTag, yx.priv,
                rcdParser.mergedErrors(yx.reference), &storeError);
            if (rcdPointId < 0) {
                writeOk = false;
                writeError = QStringLiteral("保存遥信第 %1 条失败（点号=%2）：%3")
                                 .arg(index + 1).arg(yx.yxNo).arg(storeError);
            } else {
                saveMergedMembers(rcdPointId, yx.mergedSignals);
            }
            if ((++tick % 200) == 0 || tick == totalPoints)
                emit progress(tick, totalPoints);
        }
        for (int index = 0; index < ycList.size() && writeOk; ++index) {
            const auto &yc = ycList.at(index);
            QString storeError;
            const int rcdPointId = ptStore.saveRcdPoint(
                m_projectId, index + 1, yc.ycNo, PointType::YC, yc.des, yc.des, yc.alias,
                yc.reference, 0, yc.timeTag, yc.priv,
                rcdParser.mergedErrors(yc.reference), &storeError);
            if (rcdPointId < 0) {
                writeOk = false;
                writeError = QStringLiteral("保存遥测第 %1 条失败（点号=%2）：%3")
                                 .arg(index + 1).arg(yc.ycNo).arg(storeError);
            } else {
                saveMergedMembers(rcdPointId, yc.mergedSignals);
            }
            if ((++tick % 200) == 0 || tick == totalPoints)
                emit progress(tick, totalPoints);
        }
        for (int index = 0; index < ykList.size() && writeOk; ++index) {
            const auto &yk = ykList.at(index);
            QString storeError;
            if (ptStore.saveRcdPoint(m_projectId, index + 1, yk.ykNo, PointType::YK,
                                     yk.des, yk.des, QString(),
                                     yk.reference, 0, false, yk.priv, {}, &storeError) < 0) {
                writeOk = false;
                writeError = QStringLiteral("保存遥控第 %1 条失败（点号=%2）：%3")
                                 .arg(index + 1).arg(yk.ykNo).arg(storeError);
            }
            if ((++tick % 200) == 0 || tick == totalPoints)
                emit progress(tick, totalPoints);
        }
        for (int index = 0; index < ytList.size() && writeOk; ++index) {
            const auto &yt = ytList.at(index);
            QString storeError;
            if (ptStore.saveRcdPoint(m_projectId, index + 1, yt.ytNo, PointType::YT,
                                     yt.des, yt.des, QString(),
                                     yt.reference, 0, false, yt.priv, {}, &storeError) < 0) {
                writeOk = false;
                writeError = QStringLiteral("保存遥调第 %1 条失败（点号=%2）：%3")
                                 .arg(index + 1).arg(yt.ytNo).arg(storeError);
            }
            if ((++tick % 200) == 0 || tick == totalPoints)
                emit progress(tick, totalPoints);
        }
        // 提交必须成功：清库与写库在同一事务，提交失败则回滚，旧数据不丢失
        // （与 ScdWriteWorker 的原子化写库保证一致）
        bool commitOk = false;
        if (writeOk) {
            commitOk = conn.commit();
            if (!commitOk)
                writeError = QStringLiteral("提交导入事务失败：%1").arg(conn.lastError().text());
        }
        if (commitOk) {
            saved = totalPoints;

            // 3. 重建映射（名称匹配等重活也在工作线程执行）
            const auto progressCb = [this](int done, int total) {
                if (total > 0) emit progress(done, total);
            };
            MappingRebuild::rebuild(conn, mapStore, iedStore, ptStore, m_projectId,
                                    MappingRebuild::RcdToScd | MappingRebuild::MasterToRcd,
                                    progressCb,
                                    [this](const QString &text) { emit progressText(text); });
        } else {
            conn.rollback();
            if (writeError.isEmpty())
                writeError = QStringLiteral("未知数据库错误");
            error = QStringLiteral("RCD 数据写库失败：%1").arg(writeError);
        }

        // 收尾：先关闭连接，句柄随作用域销毁后统一移除，避免 removeDatabase 告警
        conn.close();
        ok = commitOk;
    }
    emit progressText(ok ? QStringLiteral("导入完成") : QStringLiteral("写库失败"));
    emit finished(ok, error, saved);
}
