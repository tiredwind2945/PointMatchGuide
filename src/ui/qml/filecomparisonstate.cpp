#include "filecomparisonstate.h"
#include "importpagestate.h"
#include "store/metadata/projectdatabase.h"
#include "store/metadata/projectstore.h"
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
    ProjectDatabase conn(directory, true);
    out.error = conn.error();
    if (!out.error.isEmpty())
        return out;
    ProjectStore store;
    store.setDatabase(conn.database());
    for (const auto& f : store.getProjectFiles(0, &out.error))
        if (f.value("file_type").toInt() == 1 || f.value("file_type").toInt() == 2)
        {
            auto version = f;
            const auto path = f.value("file_path").toString();
            if (QDir::isRelativePath(path))
                version["file_path"] = QDir(directory).filePath(path);
            out.versions.append(version);
        }
    if (!out.error.isEmpty() || a.isEmpty() || b.isEmpty())
        return out;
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
                              : FileDifference::collectRcd(pa, &out.oldRecords, &out.error);
    if (!ok)
        return out;
    if (!(type == 1 ? FileDifference::collectScd(pb, &out.newRecords, &out.error)
                    : FileDifference::collectRcd(pb, &out.newRecords, &out.error)))
        return out;
    out.oldPath = a;
    out.newPath = b;
    out.compared = true;
    FileDifference::computeDiff(out.oldRecords, out.newRecords, &out.differences);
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
                m_snapshot = out;
                populate();
                m_message = out.compared ? QStringLiteral("旧 %1 项，新 %2 项，差异 %3 条。")
                                               .arg(out.oldRecords.size())
                                               .arg(out.newRecords.size())
                                               .arg(out.differences.size())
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
    return m_snapshot.compared && !busy() && !m_imports->busy() && !m_imports->pointMatchBusy()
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
    ++m_generation;
    m_readGeneration = m_generation;
    m_reading = true;
    m_detail.clear();
    const auto path = m_imports->projectDirectory();
    m_reader.setFuture(QtConcurrent::run([path, type, a, b] { return read(path, type, a, b); }));
    emit changed();
}
void FileComparisonState::compare(int type, const QUrl& a, const QUrl& b)
{
    if (busy() || !m_imports->hasProject() || !m_imports->accounts()->check(true))
        return;
    if ((type != 1 && type != 2) || !a.isLocalFile() || !b.isLocalFile())
    {
        m_message = QStringLiteral("请选择本地 SCD 或 RCD 文件。");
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
    TableReport r;
    r.title = QStringLiteral("工程文件版本差异");
    r.metadata = { m_snapshot.oldPath, "SHA-256：" + m_snapshot.oldHash, m_snapshot.newPath,
        "SHA-256：" + m_snapshot.newHash };
    r.headers = { "差异", "对象", "类型", "字段", "旧值", "新值" };
    for (const auto& d : m_snapshot.differences)
        r.rows.append({ d.diffType, d.key, d.kind, d.field, d.oldVal, d.newVal });
    m_exporting = true;
    const auto path = url.toLocalFile();
    m_writer.setFuture(QtConcurrent::run([r, path] { return TableReportWriter::write(r, path); }));
    emit changed();
    emit m_imports->busyChanged();
}
