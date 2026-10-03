#include "filecontentstate.h"
#include "importpagestate.h"
#include "projectdata/import/filecontenttask.h"
#include <QtConcurrentRun>

int FileContentModel::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : m_visible.size(); }
QVariant FileContentModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_visible.size()) return {};
    const auto &row = m_rows.at(m_visible.at(index.row()));
    if (role == Qt::UserRole + 1) return row.cells;
    if (role == Qt::UserRole + 2) return row.details;
    return {};
}
QHash<int, QByteArray> FileContentModel::roleNames() const { return {{Qt::UserRole + 1,"cells"},{Qt::UserRole + 2,"details"}}; }
QVector<QStringList> FileContentModel::visibleRows() const
{
    QVector<QStringList> result;
    result.reserve(m_visible.size());
    for (const int row : m_visible) result.append(m_rows.at(row).cells);
    return result;
}
void FileContentModel::replace(QVector<FileContentRow> rows)
{
    beginResetModel(); m_rows = std::move(rows); m_visible.clear();
    for (int i = 0; i < m_rows.size(); ++i) m_visible.append(i);
    endResetModel(); emit countChanged();
}
void FileContentModel::filter(const QString &keyword, const QString &type, const QString &ied)
{
    const QString key = keyword.trimmed();
    beginResetModel(); m_visible.clear();
    for (int i = 0; i < m_rows.size(); ++i) {
        const auto &row = m_rows.at(i);
        if ((!type.isEmpty() && row.type != type) || (!ied.isEmpty() && row.ied != ied)) continue;
        bool matches = key.isEmpty() || row.details.contains(key, Qt::CaseInsensitive);
        for (const auto &cell : row.cells) matches = matches || cell.contains(key, Qt::CaseInsensitive);
        if (matches) m_visible.append(i);
    }
    endResetModel(); emit countChanged();
}
FileContentState::FileContentState(ImportPageState *imports, Reader reader, Writer writer)
    : QObject(imports), m_imports(imports), m_reader(std::move(reader)), m_write(std::move(writer))
{
    if (!m_reader) m_reader = FileContentTask::read;
    if (!m_write) m_write = TableReportWriter::write;
    connect(imports, &ImportPageState::projectChanged, this, &FileContentState::clear);
    connect(&m_watcher, &QFutureWatcher<FileContentSnapshot>::finished, this, [this] {
        m_active = false;
        auto result = m_watcher.future().takeResult();
        if (m_readGeneration != m_generation) { if (m_loading) startRead(); return; }
        m_snapshot = std::move(result);
        m_total = m_snapshot.rows.size();
        m_model.replace(std::move(m_snapshot.rows));
        filter(m_keyword, m_typeIndex, m_iedIndex);
        m_loading = false;
        emit changed();
    });
    connect(&m_writer, &QFutureWatcher<QString>::finished, this, [this] {
        m_exporting = false;
        const auto error = m_writer.result();
        if (m_exportGeneration == m_generation)
            m_exportMessage = error.isEmpty() ? QStringLiteral("当前筛选点表已导出。") : QStringLiteral("导出失败：") + error;
        emit changed();
    });
    connect(&m_model, &FileContentModel::countChanged, this, &FileContentState::exportAvailabilityChanged);
    connect(this, &FileContentState::changed, this, &FileContentState::exportAvailabilityChanged);
    connect(imports, &ImportPageState::busyChanged, this, &FileContentState::exportAvailabilityChanged);
}
FileContentState::~FileContentState() { m_watcher.waitForFinished(); m_writer.waitForFinished(); }
void FileContentState::clear()
{
    ++m_generation; m_loading = false; m_total = 0; m_snapshot = {}; m_exportMessage.clear();
    m_typeIndex = 0; m_iedIndex = 0;
    m_keyword.clear(); m_typeFilter.clear(); m_iedFilter.clear(); m_model.replace({}); emit changed();
}
void FileContentState::openFile(int fileType)
{
    if (m_exporting) return;
    clear();
    if (!m_imports->hasProject() || m_imports->busy() || !m_imports->accounts()->ready() || fileType < 1 || fileType > 4) {
        m_snapshot.error = QStringLiteral("请先打开工程，并等待当前操作完成。"); emit changed(); return;
    }
    m_fileType = fileType; m_directory = m_imports->projectDirectory(); m_loading = true; emit changed();
    if (!m_active) startRead();
}
void FileContentState::startRead()
{
    m_active = true; m_readGeneration = m_generation;
    const auto directory = m_directory; const int type = m_fileType; const auto reader = m_reader;
    m_watcher.setFuture(QtConcurrent::run([reader,directory,type] { return reader(directory,type); }));
}
void FileContentState::filter(const QString &keyword, int typeIndex, int iedIndex)
{
    m_keyword = keyword.trimmed();
    m_typeIndex = typeIndex; m_iedIndex = iedIndex;
    m_typeFilter = typeIndex > 0 ? m_snapshot.types.value(typeIndex - 1) : QString();
    m_iedFilter = iedIndex > 0 ? m_snapshot.ieds.value(iedIndex - 1) : QString();
    m_model.filter(m_keyword, m_typeFilter, m_iedFilter);
}
QVariantList FileContentState::iedMetadata() const
{
    QVariantList result;
    for (const auto &ied : m_snapshot.iedMetadata) result.append(ied);
    return result;
}
bool FileContentState::canExport() const
{
    return !busy() && m_snapshot.error.isEmpty() && m_model.rowCount() > 0
        && m_imports->hasProject() && !m_imports->busy() && !m_imports->pointMatchBusy()
        && m_imports->accounts()->canOperate() && !m_imports->accounts()->locked();
}
void FileContentState::exportReport(const QUrl &destination)
{
    if (!canExport() || !m_imports->accounts()->check()) return;
    if (!destination.isLocalFile()) {
        m_exportMessage = QStringLiteral("请选择本地 .xlsx 导出路径。"); emit changed(); return;
    }
    TableReport report;
    report.title = QStringLiteral("文件点位 · 当前筛选点表");
    report.headers = m_snapshot.headers;
    report.rows = m_model.visibleRows();
    report.metadata = {QStringLiteral("工程：") + m_imports->projectName(),
        QStringLiteral("当前文件：") + m_snapshot.file.value("file_name").toString(),
        QStringLiteral("登记版本：") + m_snapshot.file.value("version").toString(),
        QStringLiteral("筛选：类型 %1；IED %2；关键字 %3；符合 %4 / 总计 %5")
            .arg(m_typeFilter.isEmpty() ? QStringLiteral("全部") : m_typeFilter,
                 m_iedFilter.isEmpty() ? QStringLiteral("全部") : m_iedFilter,
                 m_keyword.isEmpty() ? QStringLiteral("无") : m_keyword)
            .arg(report.rows.size()).arg(m_total)};
    if (!m_snapshot.expressionStatus.isEmpty()) report.metadata.append(m_snapshot.expressionStatus);
    const auto path = destination.toLocalFile(); const auto writer = m_write;
    m_exporting = true; m_exportGeneration = m_generation;
    m_exportMessage = QStringLiteral("正在导出已冻结的筛选点表…"); emit changed();
    m_writer.setFuture(QtConcurrent::run([writer,report,path] { return writer(report,path); }));
}
