#include "store/metadata/reacceptancestore.h"
#include "projectdata/report/staticreportexport.h"
#include "filecomparisonstate.h"
#include "importpagestate.h"
#include "store/metadata/projectdatabase.h"
#include "store/metadata/projectstore.h"
#include "store/pointdata/mappingstore.h"
#include "pointmatch/masterstationsimulation/store/preacceptancestore.h"
#include "store/metadata/projectstore.h"
#include <QSet>
#include <QScopeGuard>
#include <QSqlError>
#include <algorithm>
#include <QTemporaryDir>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QCryptographicHash>
#include <QtConcurrentRun>
namespace
{
FileComparisonSnapshot read(const QString& directory, int type, const QString& a, const QString& b)
{
    FileComparisonSnapshot out;
    if (!a.isEmpty() && !b.isEmpty()) {
        QTemporaryDir copy;
        if (!copy.isValid())
        {
            out.error = QStringLiteral("无法创建文件比较副本。");
            return out;
        }
        const auto snapshot = [&](const QString& source, const QString& name, QString& hash)
        {
            const QFileInfo f(source);
            if (!f.isFile() || f.size() > 256 * 1024 * 1024)
            {
                out.error = QStringLiteral("文件不存在或超过 256 MiB：") + source;
                return QString();
            }
            const auto path = copy.filePath(name + "." + f.suffix());
            if (!QFile::copy(source, path))
            {
                out.error = QStringLiteral("文件复制失败：") + source;
                return QString();
            }
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly))
            {
                out.error = file.errorString();
                return QString();
            }
            QCryptographicHash h(QCryptographicHash::Sha256);
            if (!h.addData(&file))
            {
                out.error = QStringLiteral("文件摘要读取失败。");
                return QString();
            }
            hash = h.result().toHex();
            return path;
        };
        const auto pa = snapshot(a, "old", out.oldHash);
        if (!out.error.isEmpty())
            return out;
        const auto pb = snapshot(b, "new", out.newHash);
        if (!out.error.isEmpty())
            return out;
        const bool ok = type == 1 ? FileDifference::collectScd(pa, &out.oldRecords, &out.error)
                                  : type==3?FileDifference::collectMaster(pa, &out.oldRecords, &out.error):FileDifference::collectRcd(pa, &out.oldRecords, &out.error);
        if (!ok)
            return out;
        if (!(type == 1 ? FileDifference::collectScd(pb, &out.newRecords, &out.error)
                        : type==3?FileDifference::collectMaster(pb, &out.newRecords, &out.error):FileDifference::collectRcd(pb, &out.newRecords, &out.error)))
            return out;
        out.oldPath = a;
        out.newPath = b;
        out.compared = true;
        FileDifference::computeDiff(out.oldRecords, out.newRecords, &out.differences);
    }
    ProjectDatabase conn(directory, true);
    out.error = conn.error();
    if (!out.error.isEmpty())
        return out;
    auto db=conn.database();
    if(!db.transaction()){out.error=db.lastError().text();return out;}
    const auto rollback=qScopeGuard([&]{db.rollback();});
    out.retestTasks = ReacceptanceStore::tasks(conn.database(), &out.error);
    if (!out.error.isEmpty()) return out;
    ProjectStore store;
    store.setDatabase(conn.database());
    for (const auto& f : store.getProjectFiles(0, &out.error))
        if (f.value("file_type").toInt() == 1 || f.value("file_type").toInt() == 2 || f.value("file_type").toInt() == 4)
        {
            auto version = f;
            const auto path = f.value("file_path").toString();
            if (QDir::isRelativePath(path))
                version["file_path"] = QDir(directory).filePath(path);
            out.versions.append(version);
        }
    if (!out.error.isEmpty() || !out.compared)
        return out;
    if(!out.differences.isEmpty() || out.oldHash!=out.newHash) {
        // 文件解析视图不能证明所有转发依赖不变；保守覆盖已通过点，避免遗漏隐式关联。
        MappingStore mappings;mappings.setDatabase(conn.database());
        const auto rows=mappings.loadPointMappings(1,&out.error);
        for(const auto& row:rows)if(row.checkStatus=="PASS")out.reacceptance.append(QVariantMap{{"mappingId",row.id},{"pointNo",row.rcdPointNo},{"name",row.rcdPointName},{"reference",row.scdReference},{"reason",QStringLiteral("文件内容变化，需重新验收；保守覆盖当前工程已通过点，历史结论未改写")}});
        if(out.error.isEmpty())for(const auto &value:ReacceptanceStore::capture(conn.database(),&out.error)) {
            const auto point=value.toMap();if(point.value("source")!="station_auto" || !point.value("currentPass").toBool())continue;
            out.reacceptance.append(QVariantMap{{"mappingId",QStringLiteral("站内自动")},{"pointNo",point.value("ioa")},{"name",point.value("name")},{"reference",point.value("reference")},{"reason",QStringLiteral("文件内容变化，站内自动验收点需重验；历史结论未改写")}});
        }
        if(out.error.isEmpty() && conn.database().tables().contains("master_simulation_run")) {
            PreAcceptanceStore acceptance;acceptance.setDatabase(conn.database());
            auto runs=acceptance.runs(false,&out.error);
            std::sort(runs.begin(),runs.end(),[](const auto& a,const auto& b){return a.id>b.id;});
            QSet<QString> seen;
            for(const auto& run:runs){
                const auto confirmations=acceptance.confirmations(run.id,&out.error);if(!out.error.isEmpty())break;
                for(auto it=confirmations.crbegin();it!=confirmations.crend();++it){
                    const QString key=QString("%1:%2").arg(it->type).arg(it->ioa);if(seen.contains(key))continue;seen.insert(key);
                    if(it->status!="PASS")continue;
                    QString name;for(const auto& p:run.points)if(p.pointType==it->type && quint32(p.ioa)==it->ioa){name=p.name;break;}
                    out.reacceptance.append(QVariantMap{{"mappingId",QString("人工批次%1/%2").arg(run.id).arg(key)},{"pointNo",it->ioa},{"name",name},{"reference",QString()},{"reason",QStringLiteral("文件内容变化，人工预验收已通过点需重验；历史确认保持不变")}});
                }
            }
        }
    }
    return out;
}
}
FileComparisonState::FileComparisonState(ImportPageState* imports)
    : QObject(imports)
    , m_imports(imports)
    , m_model(this)
    , m_filter(this)
{
    m_filter.setSourceModel(&m_model);
    connect(imports, &ImportPageState::busyChanged, this, &FileComparisonState::changed);
    connect(imports->accounts(), &AccountState::changed, this, &FileComparisonState::changed);
    connect(imports, &ImportPageState::projectChanged, this,
        [this]
        {
            ++m_generation;
            m_snapshot = { };
            m_detail.clear();
            populate();
            if (!busy())
                reload();
        });
    connect(&m_reader, &QFutureWatcher<FileComparisonSnapshot>::finished, this,
        [this]
        {
            m_reading = false;
            if (m_generation != m_readGeneration)
            {
                reload();
                return;
            }
            const auto out = m_reader.result();
            if (!out.error.isEmpty())
                m_message = out.error;
            else
            {
                if (out.compared)
                {
                    m_snapshot = out;
                    populate();
                }
                else
                {
                    // Refresh the ledger without replacing the frozen file comparison.
                    m_snapshot.versions = out.versions;
                    m_snapshot.retestTasks = out.retestTasks;
                }
                m_message = m_snapshot.compared ? QStringLiteral("旧 %1 项，新 %2 项，差异 %3 条。")
                                               .arg(m_snapshot.oldRecords.size())
                                               .arg(m_snapshot.newRecords.size())
                                               .arg(m_snapshot.differences.size()) + QStringLiteral(" 需重验 %1 点（保守覆盖当前已通过点）。").arg(m_snapshot.reacceptance.size())
                                         : QString();
            }
            emit changed();
        });
    connect(&m_writer, &QFutureWatcher<QString>::finished, this,
        [this]
        {
            m_exporting = false;
            m_message = m_writer.result().isEmpty() ? QStringLiteral("文件差异已导出。") : m_writer.result();
            emit changed();
            emit m_imports->busyChanged();
        });
}
FileComparisonState::~FileComparisonState()
{
    m_reader.waitForFinished();
    m_writer.waitForFinished();
}
bool FileComparisonState::canExport() const
{
    return (m_snapshot.compared || !m_snapshot.retestTasks.isEmpty()) && !busy() && !m_imports->busy() && !m_imports->pointMatchBusy()
        && m_imports->accounts()->canOperate() && !m_imports->accounts()->locked();
}
void FileComparisonState::reload()
{
    if (busy())
        return;
    if (!m_imports->hasProject())
    {
        m_snapshot = { };
        populate();
        emit changed();
        return;
    }
    begin(0, { }, { });
}
void FileComparisonState::begin(int type, const QString& a, const QString& b)
{
    m_imports->accounts()->invalidate(this);
    ++m_generation;
    m_readGeneration = m_generation;
    m_reading = true;
    m_snapshot.retestTasks.clear();
    const auto path = m_imports->projectDirectory();
    m_reader.setFuture(QtConcurrent::run([path, type, a, b] { return read(path, type, a, b); }));
    emit changed();
}
void FileComparisonState::clearComparison()
{
    m_imports->accounts()->invalidate(this);
    auto versions = std::move(m_snapshot.versions);
    m_snapshot = {};
    m_snapshot.versions = std::move(versions);
    m_detail.clear();
    populate();
}
void FileComparisonState::compare(int type, const QUrl& a, const QUrl& b)
{
    if (busy() || !m_imports->hasProject() || !m_imports->accounts()->check(true))
        return;
    clearComparison();
    if ((type != 1 && type != 2 && type != 3) || !a.isLocalFile() || !b.isLocalFile())
    {
        m_message = QStringLiteral("请选择本地 SCD、RCD 或监控信息 XLS/XLSX 点表。");
        emit changed();
        return;
    }
    begin(type, a.toLocalFile(), b.toLocalFile());
}
void FileComparisonState::comparePaths(int type, const QString& a, const QString& b)
{
    const auto local = [](const QString& path)
    { return path.startsWith("file:") ? QUrl(path) : QUrl::fromLocalFile(path); };
    compare(type, local(a), local(b));
}
void FileComparisonState::populate()
{
    QVector<PointMatchTableRow> rows;
    for (int i = 0; i < m_snapshot.differences.size(); ++i)
    {
        const auto& d = m_snapshot.differences[i];
        PointMatchTableRow r;
        r.key = QString::number(i);
        r.cells = { d.diffType, d.key, d.kind, d.field, d.oldVal, d.newVal };
        rows.append(r);
    }
    m_model.load({ "差异", "对象", "类型", "字段", "旧值", "新值" }, std::move(rows));
}
void FileComparisonState::filter(const QString& text)
{
    m_filter.filter(0, text, false);
}
void FileComparisonState::showDetails(int row)
{
    bool ok = false;
    const int index = m_filter.keyAt(row).toInt(&ok);
    if (!ok || index < 0 || index >= m_snapshot.differences.size())
        return;
    const auto key = m_snapshot.differences[index].key;
    m_detail = key + "\n\n旧版本：\n" + FileDifference::recordSummary(m_snapshot.oldRecords.value(key))
        + "\n\n新版本：\n" + FileDifference::recordSummary(m_snapshot.newRecords.value(key));
    emit changed();
}
void FileComparisonState::exportReport(const QUrl& url)
{
    if (!canExport() || !url.isLocalFile() || !m_imports->accounts()->check())
        return;
    if (!m_imports->accounts()->authorize(this, "STATIC_REPORT", "签署版本差异记录", [this,url]{exportReport(url);})) return;
    const auto configPath = m_imports->accounts()->configPath();
    const auto user = m_imports->accounts()->identity();
    TableReport r;
    r.title = m_snapshot.compared ? QStringLiteral("工程文件版本差异") : QStringLiteral("版本重验任务");
    r.metadata = { m_snapshot.oldPath, "SHA-256：" + m_snapshot.oldHash, m_snapshot.newPath,
        "SHA-256：" + m_snapshot.newHash };
    if(!m_snapshot.compared)r.metadata={m_imports->projectName(),QStringLiteral("重验任务快照；原始验收档案保持不变")};
    r.headers = { "差异", "对象", "类型", "字段", "旧值", "新值" };
    for (const auto& d : m_snapshot.differences)
        r.rows.append({ d.diffType, d.key, d.kind, d.field, d.oldVal, d.newVal });
    for(const auto& v:m_snapshot.reacceptance){const auto p=v.toMap();r.rows.append({"需重验",QString("mapping#%1 / 点号 %2").arg(p.value("mappingId").toString()).arg(p.value("pointNo").toInt()),p.value("name").toString(),p.value("reference").toString(),"原结果 PASS",p.value("reason").toString()});}
    for (const auto &value : m_snapshot.retestTasks) {
        const auto p=value.toMap();
        r.rows.append({"重验任务",QString("#%1 / 文件#%2 / %3 v%4").arg(p.value("id").toString(),p.value("fileId").toString(),p.value("fileType").toString(),p.value("version").toString()),
            QString("%1/%2 IOA %3").arg(p.value("source").toString(),p.value("type").toString(),p.value("ioa").toString()),p.value("name").toString(),p.value("status").toString(),QString("证据 #%1 · %2").arg(p.value("evidenceId").toString(),p.value("completedAt").toString())});
    }
    m_exporting = true;
    const auto path = url.toLocalFile();
    m_writer.setFuture(QtConcurrent::run([r, path, configPath, user] { return StaticReportExport::write(r, path, configPath, user); }));
    emit changed();
    emit m_imports->busyChanged();
}
