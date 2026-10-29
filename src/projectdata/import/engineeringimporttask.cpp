#include "engineeringimporttask.h"
#include "scdwriteworker.h"
#include "rcdimportworker.h"
#include "excelimportworker.h"
#include "masterpointtablepreview.h"
#include "store/metadata/projectoverviewreader.h"
#include "store/pointdata/pointtablestore.h"
#include "projectdata/pointtypes.h"
#include <xlsxdocument.h>
#include "store/configuration/pointtableimportconfigstore.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QScopeGuard>
#include <QRegularExpression>
#include <QSet>
#include <QSqlError>
#include <QTemporaryDir>
#include <QUuid>
#include <atomic>

class PreparedEngineeringImport
{
public:
    QString directory;
    ProjectFileRegistration registration;
    std::unique_ptr<QLockFile> lock;
    std::unique_ptr<QTemporaryDir> snapshot;
    QVector<IEDInfo> ieds;
    ScdVersionInfo scdVersion;
    std::shared_ptr<const RcdPointTableData> rcd;
    std::shared_ptr<const XlsxPointTable> master;
    // 0: preview, 1: committing, 2: consumed/cancelled.
    bool generatedFromRcd = false;
    std::atomic<int> phase{0};

    void release(bool committed)
    {
        if (snapshot) snapshot->setAutoRemove(!committed);
        snapshot.reset();
        lock.reset();
        ieds.clear();
        rcd.reset();
        master.reset();
        phase.store(2);
    }
};

namespace {
QVector<int> readOffsets(const QString &directory, int type, QString *error)
{
    QVector<int> offsets;
    const QString name = QStringLiteral("import-preview-") + QUuid::createUuid().toString();
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
        db.setDatabaseName(QDir(directory).filePath(QStringLiteral("project.db")));
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=1000"));
        if (!db.open()) {
            *error = db.lastError().text();
        } else {
            PointTableImportConfigStore store;
            store.setDatabase(db);
            const auto saved = store.load(1, type);
            offsets = {saved.yxOffset, saved.ycOffset, saved.ykOffset};
            if (type == 2) offsets.append(saved.ytOffset);
        }
    }
    QSqlDatabase::removeDatabase(name);
    return offsets;
}

template <typename Worker>
void runWorker(Worker &worker, EngineeringImportResult &result)
{
    QObject::connect(&worker, &Worker::finished, &worker,
                     [&result](bool ok, const QString &error, int saved) {
        result.committed = ok;
        result.saved = ok ? saved : 0;
        result.error = error;
    });
    worker.process();
}
}

EngineeringImportPreview EngineeringImportTask::prepare(const QString &directory,
                                                        const QString &sourceFile, int type)
{
    EngineeringImportPreview preview;
    preview.fileType = type;
    if (type != 1 && type != 2 && type != 4) {
        preview.error = QStringLiteral("不支持的导入文件类型。");
        return preview;
    }
    const auto project = ProjectOverviewReader::read(directory);
    if (!project.isValid()) { preview.error = project.error; return preview; }
    for (const auto &file : project.files) {
        if (file.value(QStringLiteral("file_type")).toInt() != type) continue;
        preview.replacingCurrent = true;
        preview.previousFileName = file.value(QStringLiteral("file_name")).toString();
        preview.previousVersion = file.value(QStringLiteral("version")).toString();
        for (const auto count : project.counts.value(type)) preview.previousCount += count;
        break;
    }
    if (type != 1 && project.mode != QStringLiteral("master_station_simulation")) {
        bool hasScd = false;
        for (const auto &file : project.files)
            hasScd |= file.value(QStringLiteral("file_type")).toInt() == 1
                && !file.value(QStringLiteral("file_path")).toString().isEmpty();
        if (!hasScd) { preview.error = QStringLiteral("请先导入 SCD 文件。"); return preview; }
    }
    const bool generated = type == 4 && sourceFile.isEmpty();
    QFileInfo source(sourceFile);
    if (!generated && (!source.isFile() || (type == 4 && source.suffix().compare(QStringLiteral("xlsx"), Qt::CaseInsensitive)
                            && source.suffix().compare(QStringLiteral("xls"), Qt::CaseInsensitive)))) {
        preview.error = QStringLiteral("请选择有效文件；主站点表只支持 XLS/XLSX 工作簿。");
        return preview;
    }
    auto prepared = std::make_shared<PreparedEngineeringImport>();
    prepared->directory = project.directory;
    prepared->lock = std::make_unique<QLockFile>(QDir(project.directory).filePath(QStringLiteral(".qmlimport.lock")));
    prepared->lock->setStaleLockTime(0);
    if (!prepared->lock->tryLock(0)) {
        preview.error = QStringLiteral("工程正在导入或等待导入确认，请先完成或取消原任务。");
        return preview;
    }
    QTemporaryDir generatedDirectory;
    if (generated) {
        const auto current = ProjectOverviewReader::read(project.directory);
        if (!current.isValid()) { preview.error = current.error; return preview; }
        QString rcdHash;
        QString rcdVersion;
        bool hasRcd = false;
        for (const auto &file : current.files) {
            const int fileType = file.value(QStringLiteral("file_type")).toInt();
            if (fileType == 4) { preview.error = QStringLiteral("工程已有主站点表，请刷新页面。"); return preview; }
            if (fileType == 2) { hasRcd = true; rcdHash = file.value(QStringLiteral("md5")).toString(); rcdVersion = file.value(QStringLiteral("version")).toString(); }
        }
        if (!hasRcd || !generatedDirectory.isValid()) {
            preview.error = QStringLiteral("请先导入 RCD，且确保临时目录可用。"); return preview;
        }
        QVector<RcdPointRecord> points;
        const QString connection = QStringLiteral("generated-master-") + QUuid::createUuid().toString();
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
            db.setDatabaseName(QDir(project.directory).filePath(QStringLiteral("project.db")));
            db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=1000"));
            if (!db.open()) preview.error = db.lastError().text();
            else { PointTableStore store; store.setDatabase(db); points = store.loadAllRcdPoints(&preview.error); }
        }
        QSqlDatabase::removeDatabase(connection);
        if (!preview.error.isEmpty()) return preview;
        QXlsx::Document book;
        int count = 0;
        for (int pointType : {PointType::YX, PointType::YC}) {
            const QString sheet = pointType == PointType::YX ? QStringLiteral("遥信") : QStringLiteral("遥测");
            if (!book.addSheet(sheet) || !book.write(1, 1, QStringLiteral("点号"))
                || !book.write(1, 2, QStringLiteral("信号描述"))
                || !book.write(1, 3, QStringLiteral("间隔名称"))) {
                preview.error = QStringLiteral("创建主站点表工作表失败。"); return preview;
            }
            QSet<int> numbers;
            int row = 2;
            for (const auto &point : points) {
                if (point.pointType != pointType) continue;
                if (point.pointNo <= 0 || point.pointNo > (pointType == PointType::YC ? 0x3fff : 65535) || point.description.trimmed().isEmpty()
                    || numbers.contains(point.pointNo)) {
                    preview.error = QStringLiteral("RCD %1点号无效、重复或名称为空，请先修正 RCD。点号：%2")
                        .arg(sheet).arg(point.pointNo); return preview;
                }
                numbers.insert(point.pointNo);
                if (!book.write(row, 1, point.pointNo) || !book.write(row, 2, point.description)
                    || (!point.bayName.isEmpty() && !book.write(row, 3, point.bayName))) {
                    preview.error = QStringLiteral("生成主站点表失败。"); return preview;
                }
                ++row; ++count;
            }
        }
        if (!count) { preview.error = QStringLiteral("RCD 中没有可生成的遥信或遥测点。"); return preview; }
        if (!book.addSheet(QStringLiteral("来源说明"))
            || !book.write(1, 1, QStringLiteral("本表根据已导入的 RCD 生成，仅供临时对点，不代表实际主站点表。"))
            || !book.write(2, 1, QStringLiteral("RCD 版本")) || !book.write(2, 2, rcdVersion)
            || !book.write(3, 1, QStringLiteral("RCD MD5")) || !book.write(3, 2, rcdHash)
            || !book.write(4, 1, QStringLiteral("仅包含遥信和遥测；遥测变比默认为 1。"))) {
            preview.error = QStringLiteral("写入生成点表的来源说明失败。"); return preview;
        }
        if (rcdHash.isEmpty()) rcdHash = QStringLiteral("unknown");
        rcdVersion.remove(QRegularExpression(QStringLiteral("[^a-zA-Z0-9._-]")));
        source.setFile(generatedDirectory.filePath(QStringLiteral("RCD生成主站点表-%1-%2.xlsx").arg(rcdVersion, rcdHash)));
        if (!book.saveAs(source.absoluteFilePath())) { preview.error = QStringLiteral("保存生成的主站点表失败。"); return preview; }
        prepared->generatedFromRcd = true;
        preview.generatedFromRcd = true;
    }
    preview.sourceFileName = source.fileName();
    const QString category = type == 1 ? QStringLiteral("scd") : type == 2 ? QStringLiteral("rcd") : QStringLiteral("point");
    const QString base = QDir(project.directory).filePath(QStringLiteral("files/") + category);
    if (!QDir().mkpath(base)) { preview.error = QStringLiteral("无法创建导入文件目录。"); return preview; }
    prepared->snapshot = std::make_unique<QTemporaryDir>(base + QStringLiteral("/import-XXXXXX"));
    if (!prepared->snapshot->isValid()) { preview.error = QStringLiteral("无法创建文件快照目录。"); return preview; }
    auto &registration = prepared->registration;
    registration.fileType = type;
    registration.fileName = source.fileName();
    registration.filePath = prepared->snapshot->filePath(source.fileName());
    registration.needsRegistration = true;
    if (!QFile::copy(source.absoluteFilePath(), registration.filePath)) {
        preview.error = QStringLiteral("文件快照创建失败。"); return preview;
    }
    QFile copy(registration.filePath);
    QCryptographicHash hash(QCryptographicHash::Md5);
    if (!copy.open(QIODevice::ReadOnly) || !hash.addData(&copy)) {
        preview.error = QStringLiteral("文件快照读取失败。"); return preview;
    }
    registration.fileSize = copy.size();
    registration.md5 = QString::fromLatin1(hash.result().toHex());
    copy.close();

    if (type == 1) {
        // The public parser returns value records for this import transaction.
        ScdParser parser;
        const auto parsed = parser.parse(registration.filePath);
        if (!parsed) { preview.error = parsed.error().message; return preview; }
        prepared->ieds = parser.getIED();
        prepared->scdVersion = parser.scdVersionInfo();
        if (prepared->ieds.isEmpty()) { preview.error = QStringLiteral("SCD 中没有可导入的 IED。"); return preview; }
        int errors = 0, warnings = 0;
        QStringList diagnostics;
        for (const auto &item : parser.validate()) {
            if (item.severity == ScdValidationItem::Error) {
                ++errors;
                if (diagnostics.size() < 10) diagnostics.append(item.message);
            } else if (item.severity == ScdValidationItem::Warning) ++warnings;
        }
        preview.recognitionSummary = QStringLiteral("SCD 解析检查：%1 个错误，%2 个警告。导入不表示校验通过。")
            .arg(errors).arg(warnings);
        if (!diagnostics.isEmpty()) preview.recognitionSummary += QLatin1Char('\n') + diagnostics.join(QLatin1Char('\n'));
        if (errors > diagnostics.size()) preview.recognitionSummary += QStringLiteral("\n仅显示前 10 条错误。");
        for (const auto &ied : prepared->ieds) {
            ImportIedSummary row;
            row.name = ied.name;
            row.description = ied.desc;
            row.pointCount = ied.points.size();
            preview.parsedCount += row.pointCount;
            for (const auto &ap : ied.accessPoints) {
                if (!ap.ip.isEmpty()) row.addresses.append(ap.ip);
                if (!ap.ipB.isEmpty()) row.addresses.append(ap.ipB);
            }
            row.addresses.removeDuplicates();
            preview.ieds.append(row);
        }
    } else if (type == 2) {
        const auto parsed = loadRcdPointTablePreview(registration.filePath);
        if (!parsed.isValid()) { preview.error = parsed.error; return preview; }
        prepared->rcd = parsed.pointTable;
        preview.pointTypes = {parsed.yx, parsed.yc, parsed.yk, parsed.yt};
    } else {
        const auto parsed = loadMasterPointTablePreview(registration.filePath);
        if (!parsed.isValid()) { preview.error = parsed.error; return preview; }
        prepared->master = parsed.pointTable;
        preview.pointTypes = {parsed.yx, parsed.yc, parsed.yk};
        preview.recognitionSummary = parsed.recognitionSummary;
    }
    if (type != 1)
        for (const auto &pointType : preview.pointTypes) preview.parsedCount += pointType.pointCount;
    if (generated) {
        preview.offsets = {0, 0, 0};
        preview.recognitionSummary = QStringLiteral("基于已导入 RCD 生成临时点表，仅包含遥信、遥测；点号已包含 RCD 偏移。遥信 IOA 为点号，遥测 IOA 为点号加 0x4000，遥测变比默认为 1。未包含遥控和遥调。该表不能证明实际主站配置一致。\n") + preview.recognitionSummary;
    } else if (type != 1) preview.offsets = readOffsets(project.directory, type, &preview.error);
    if (preview.error.isEmpty()) preview.prepared = prepared;
    return preview;
}

EngineeringImportPreview EngineeringImportTask::prepareGeneratedMaster(const QString &directory)
{
    return prepare(directory, QString(), 4);
}

EngineeringImportResult EngineeringImportTask::commit(
    const std::shared_ptr<PreparedEngineeringImport> &prepared,
    const QVector<int> &indexes, const QVector<int> &offsets)
{
    EngineeringImportResult result;
    int expected = 0;
    if (!prepared || !prepared->phase.compare_exchange_strong(expected, 1)) {
        result.error = QStringLiteral("导入预览已取消或已提交，请重新选择文件。"); return result;
    }
    const auto cleanup = qScopeGuard([&] { prepared->release(result.committed); });
    const auto &registration = prepared->registration;
    if (registration.fileType == 1) {
        if (indexes.isEmpty()) { result.error = QStringLiteral("请至少选择一个 IED。"); return result; }
        QSet<int> selected;
        for (int index : indexes) {
            if (index < 0 || index >= prepared->ieds.size() || selected.contains(index)) {
                result.error = QStringLiteral("IED 选择无效。"); return result;
            }
            selected.insert(index);
        }
        QVector<IEDInfo> ieds;
        for (int index = 0; index < prepared->ieds.size(); ++index)
            if (selected.contains(index)) ieds.append(prepared->ieds.at(index));
        const auto &v = prepared->scdVersion;
        ScdWriteWorker worker(prepared->directory, 1, ieds, registration,
                             v.edition, v.headerVersion, v.headerRevision, v.toolId);
        runWorker(worker, result);
    } else {
        const int required = registration.fileType == 2 ? 4 : 3;
        if (prepared->generatedFromRcd && offsets != QVector<int>{0, 0, 0}) { result.error = QStringLiteral("RCD 生成点表必须使用零偏移。"); return result; }
        if (offsets.size() != required) { result.error = QStringLiteral("点号偏移参数数量不正确。"); return result; }
        if (registration.fileType == 2) {
            RcdImportWorker worker(prepared->directory, 1, registration.filePath,
                                   offsets[0], offsets[1], offsets[2], offsets[3], prepared->rcd, registration);
            runWorker(worker, result);
        } else {
            ExcelImportWorker worker(prepared->directory, 1, registration.filePath,
                                     offsets[0], offsets[1], offsets[2], prepared->master, registration);
            runWorker(worker, result);
        }
    }
    if (!result.committed && result.error.isEmpty()) result.error = QStringLiteral("导入未完成，原数据保持不变。");
    return result;
}

void EngineeringImportTask::discard(const std::shared_ptr<PreparedEngineeringImport> &prepared)
{
    int expected = 0;
    if (prepared && prepared->phase.compare_exchange_strong(expected, 1)) prepared->release(false);
}
