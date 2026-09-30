#include "filecontentstate.h"
#include "importpagestate.h"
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
FileContentState::FileContentState(ImportPageState *imports) : QObject(imports), m_imports(imports)
{
    connect(imports, &ImportPageState::projectChanged, this, &FileContentState::clear);
    connect(&m_watcher, &QFutureWatcher<FileContentSnapshot>::finished, this, [this] {
        m_active = false;
        auto result = m_watcher.future().takeResult();
        if (m_readGeneration != m_generation) { if (m_loading) startRead(); return; }
        m_loading = false;
        m_snapshot = std::move(result);
        m_total = m_snapshot.rows.size();
        m_model.replace(std::move(m_snapshot.rows));
        emit changed();
    });
}
FileContentState::~FileContentState() { m_watcher.waitForFinished(); }
void FileContentState::clear()
{
    ++m_generation; m_loading = false; m_total = 0; m_snapshot = {}; m_model.replace({}); emit changed();
}
void FileContentState::openFile(int fileType)
{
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
    const auto directory = m_directory; const int type = m_fileType;
    m_watcher.setFuture(QtConcurrent::run([directory,type] { return FileContentReader::read(directory,type); }));
}
void FileContentState::filter(const QString &keyword, int typeIndex, int iedIndex)
{
    m_model.filter(keyword, typeIndex > 0 ? m_snapshot.types.value(typeIndex - 1) : QString(),
                   iedIndex > 0 ? m_snapshot.ieds.value(iedIndex - 1) : QString());
}
