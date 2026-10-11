#include "logexportstate.h"
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QtConcurrentRun>

LogExportState::LogExportState(QObject *parent, const QString &globalRoot) : QObject(parent),
    m_globalRoot(globalRoot.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/logs" : globalRoot)
{
    connect(&m_listing, &QFutureWatcher<QVector<LogArchive::File>>::finished, this, [this] {
        m_files = m_listing.result(); m_selected.clear();
        for (int i = 0; i < m_files.size(); ++i)
            m_selected.insert(i);
        m_busy = false;
        m_message = QStringLiteral("找到 %1 个日志文件，已全部选中。").arg(m_files.size());
        emit changed();
    });
    connect(&m_saving, &QFutureWatcher<QString>::finished, this, [this] {
        const QString error = m_saving.result(); m_busy = false;
        m_message = error.isEmpty() ? QStringLiteral("日志已保存：%1").arg(m_destination) : error;
        emit changed();
    });
}
LogExportState::~LogExportState() { m_listing.waitForFinished(); m_saving.waitForFinished(); }
QVariantList LogExportState::files() const
{
    QVariantList rows;
    for (int i = 0; i < m_files.size(); ++i)
        rows.append(QVariantMap{{"path", m_files[i].archivePath}, {"bytes", m_files[i].bytes}, {"selected", m_selected.contains(i)},
            {"typeName", m_files[i].relativePath.startsWith("system/") ? QStringLiteral("系统")
                : m_files[i].relativePath.startsWith("communication/") ? QStringLiteral("报文") : QStringLiteral("性能")}});
    return rows;
}
qint64 LogExportState::selectedBytes() const
{
    qint64 total = 0;
    for (int index : m_selected) total += m_files[index].bytes;
    return total;
}
void LogExportState::invalidate()
{
    if (m_busy) return;
    m_files.clear(); m_selected.clear(); m_scope.clear();
    m_message = QStringLiteral("日期或目录范围已修改，请刷新日志列表。"); emit changed();
}
void LogExportState::refresh(const QString &projectDirectory, const QString &fromText, const QString &toText,
    bool includeGlobal, bool includeProject)
{
    if (m_busy) return;
    m_files.clear(); m_selected.clear(); m_scope.clear();
    const QDate from = QDate::fromString(fromText, Qt::ISODate), to = QDate::fromString(toText, Qt::ISODate);
    if (!from.isValid() || !to.isValid() || from.toString(Qt::ISODate) != fromText || to.toString(Qt::ISODate) != toText || from > to) {
        m_message = QStringLiteral("请输入 YYYY-MM-DD 日期，且开始日期不能晚于结束日期。"); emit changed(); return;
    }
    const QString projectRoot = !includeProject || projectDirectory.isEmpty() ? QString() : QDir(projectDirectory).filePath("logs");
    const QString global = includeGlobal ? m_globalRoot : QString();
    if (global.isEmpty() && projectRoot.isEmpty()) {
        m_message = QStringLiteral("请选择全局日志或当前工程日志。"); emit changed(); return;
    }
    m_scope = fromText + " — " + toText + (global.isEmpty() ? QString() : QStringLiteral(" · 全局日志"))
        + (projectRoot.isEmpty() ? QString() : QStringLiteral(" · 工程：") + projectDirectory);
    m_busy = true; m_message = QStringLiteral("正在读取日志列表…"); emit changed();
    m_listing.setFuture(QtConcurrent::run([global, projectRoot, from, to] { return LogArchive::listFiles(global, projectRoot, from, to); }));
}
void LogExportState::select(int index, bool selected)
{
    if (m_busy || index < 0 || index >= m_files.size()) return;
    if (selected) m_selected.insert(index); else m_selected.remove(index);
    emit changed();
}
void LogExportState::toggleAll()
{
    if (m_busy) return;
    if (m_selected.size() == m_files.size()) m_selected.clear();
    else for (int i = 0; i < m_files.size(); ++i) m_selected.insert(i);
    emit changed();
}
void LogExportState::save(const QUrl &destination)
{
    if (m_busy) return;
    if (m_selected.isEmpty()) { m_message = QStringLiteral("请选择需要导出的日志。"); emit changed(); return; }
    if (!destination.isLocalFile() || QFileInfo(destination.toLocalFile()).suffix().compare("zip", Qt::CaseInsensitive)) {
        m_message = QStringLiteral("请选择本地 ZIP 文件保存位置。"); emit changed(); return;
    }
    if (m_selected.size() > 512 || selectedBytes() > LogArchive::MaxSourceBytes) {
        m_message = QStringLiteral("一次最多导出 512 个文件、64 MiB 原始内容，请缩小选择范围。"); emit changed(); return;
    }
    QVector<LogArchive::File> selected;
    for (int i = 0; i < m_files.size(); ++i) if (m_selected.contains(i)) selected.append(m_files[i]);
    m_destination = destination.toLocalFile();
    const QString path = m_destination;
    m_busy = true; m_message = QStringLiteral("正在打包并保存日志…"); emit changed();
    m_saving.setFuture(QtConcurrent::run([selected, path] {
        auto result = LogArchive::create(selected);
        if (result.error.isEmpty()) LogArchive::save(result.data, path, &result.error);
        return result.error;
    }));
}

void LogExportState::prepareCsv(const QVector<LogRecord> &rows, const QString &criteria)
{
    if (m_busy) return;
    m_csvRows = rows; m_csvScope = criteria;
    m_message = QStringLiteral("已冻结 %1 条筛选记录；后续日志及筛选变化不会改变本次 CSV。").arg(rows.size());
    emit changed();
}
QVariantList LogExportState::csvPreview() const
{
    QVariantList rows;
    for (int i = 0; i < qMin(5, int(m_csvRows.size())); ++i) rows.append(m_csvRows[i].details());
    return rows;
}
void LogExportState::saveCsv(const QUrl &destination)
{
    if (m_busy) return;
    if (m_csvRows.isEmpty()) { m_message = QStringLiteral("当前筛选没有可导出的记录。"); emit changed(); return; }
    if (!destination.isLocalFile() || QFileInfo(destination.toLocalFile()).suffix().compare("csv", Qt::CaseInsensitive)) {
        m_message = QStringLiteral("请选择本地 CSV 文件保存位置。"); emit changed(); return;
    }
    const auto rows = m_csvRows;
    m_destination = destination.toLocalFile(); const auto path = m_destination;
    m_busy = true; m_message = QStringLiteral("正在保存筛选记录…"); emit changed();
    m_saving.setFuture(QtConcurrent::run([rows, path] {
        QString error;
        LogArchive::save(logRecordsCsv(rows), path, &error);
        return error;
    }));
}
