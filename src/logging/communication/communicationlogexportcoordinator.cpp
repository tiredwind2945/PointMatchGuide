#include "logging/communication/communicationlogexportcoordinator.h"

#include <QtConcurrentRun>

CommunicationLogExportCoordinator::CommunicationLogExportCoordinator(QObject *parent)
    : QObject(parent)
{
    connect(&m_watcher, &QFutureWatcher<QString>::finished, this, [this] {
        const QString failure = m_watcher.result();
        setExporting(false);
        emit finished(failure.isEmpty(), failure, m_path);
    });
}

CommunicationLogExportCoordinator::~CommunicationLogExportCoordinator() { m_watcher.waitForFinished(); }

void CommunicationLogExportCoordinator::startEventExport(
    QVector<CommunicationEventRecord> records, const QString &path,
    CommunicationLogExporter::Format format)
{
    m_path = path;
    setExporting(true);
    m_watcher.setFuture(QtConcurrent::run(
        [records = std::move(records), path, format] {
            QString failure;
            CommunicationLogExporter::writeEvents(records, path, format, &failure);
            return failure;
        }));
}

void CommunicationLogExportCoordinator::startFrameExport(
    QVector<ProtocolFrameRecord> records, const QString &path,
    CommunicationLogExporter::Format format)
{
    m_path = path;
    setExporting(true);
    m_watcher.setFuture(QtConcurrent::run(
        [records = std::move(records), path, format] {
            QString failure;
            CommunicationLogExporter::writeFrames(records, path, format, &failure);
            return failure;
        }));
}

void CommunicationLogExportCoordinator::setExporting(bool exporting)
{
    if (m_exporting == exporting)
        return;
    m_exporting = exporting;
    emit exportingChanged();
}

void CommunicationLogExportCoordinator::startSnapshotExport(
    CommunicationLogSnapshot snapshot, const QString &path, CommunicationLogExporter::Format format)
{
    m_path = path;
    setExporting(true);
    m_watcher.setFuture(QtConcurrent::run(
        [snapshot = std::move(snapshot), path, format] {
            QString failure;
            CommunicationLogExporter::writeSnapshot(snapshot, path, format, &failure);
            return failure;
        }));
}
