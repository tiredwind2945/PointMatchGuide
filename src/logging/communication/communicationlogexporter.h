#pragma once

#include "logging/communication/communicationlogrecords.h"

#include <QCoreApplication>
#include <QString>
#include <QVector>

class CommunicationLogExporter final
{
    Q_DECLARE_TR_FUNCTIONS(CommunicationLogExporter)

public:
    enum class Format {
        Text,
        Json,
        Pcap,
        PcapNg
    };

    // 校验与写盘分离，便于把耗时的写盘放到后台线程：
    // validate* 产生已本地化的用户可见文案，应在 GUI 线程调用；
    // write* 只做编码与写盘，错误为系统返回文本（可能为空），不依赖翻译器状态。
    static bool validateEvents(const QVector<CommunicationEventRecord> &records,
                               const QString &path, Format format,
                               QString *errorMessage = nullptr);
    static bool validateFrames(const QVector<ProtocolFrameRecord> &records,
                               const QString &path, Format format,
                               QString *errorMessage = nullptr);
    static bool writeEvents(const QVector<CommunicationEventRecord> &records,
                            const QString &path, Format format,
                            QString *errorMessage = nullptr);
    static bool writeFrames(const QVector<ProtocolFrameRecord> &records,
                            const QString &path, Format format,
                            QString *errorMessage = nullptr);
    static bool writeSnapshot(const CommunicationLogSnapshot &snapshot, const QString &path,
                              Format format, QString *errorMessage = nullptr);
    // 同步导出：校验 + 写盘，供测试与不需要后台执行的调用方使用。
    static bool exportEvents(const QVector<CommunicationEventRecord> &records,
                             const QString &path, Format format,
                             QString *errorMessage = nullptr);
    static bool exportFrames(const QVector<ProtocolFrameRecord> &records,
                             const QString &path, Format format,
                             QString *errorMessage = nullptr);
    static bool formatFromName(const QString &name, Format *format);
};
