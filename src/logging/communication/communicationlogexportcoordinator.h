#pragma once

#include "logging/communication/communicationlogexporter.h"
#include "logging/communication/communicationlogrecords.h"

#include <QFutureWatcher>
#include <QObject>
#include <QString>
#include <QVector>

// 导出协调器：把编码与写盘放到后台线程，控制器只负责快照、校验和结果展示。
// 校验需要已本地化的用户文案，必须在 GUI 线程完成；这里只接收通过校验的快照。
class CommunicationLogExportCoordinator final : public QObject
{
    Q_OBJECT

public:
    explicit CommunicationLogExportCoordinator(QObject *parent = nullptr);
    ~CommunicationLogExportCoordinator() override;

    bool exporting() const { return m_exporting; }

    // 启动后台导出；记录快照按值进入任务，调用方之后可以继续修改模型。
    void startEventExport(QVector<CommunicationEventRecord> records,
                          const QString &path, CommunicationLogExporter::Format format);
    void startFrameExport(QVector<ProtocolFrameRecord> records,
                          const QString &path, CommunicationLogExporter::Format format);
    void startSnapshotExport(CommunicationLogSnapshot snapshot, const QString &path,
                             CommunicationLogExporter::Format format);

signals:
    void exportingChanged();
    // 成功时 failure 为空；path 原样返回，供上层生成“已导出到 …”的状态消息。
    void finished(bool success, const QString &failure, const QString &path);

private:
    void setExporting(bool exporting);

    QFutureWatcher<QString> m_watcher; // 结果为空字符串表示导出成功
    QString m_path;
    bool m_exporting = false;
};
