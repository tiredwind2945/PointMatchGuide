#pragma once

#include <QString>
#include <QVector>
#include <QDateTime>

/// 监控后台导出的历史事件（告警记录）单条
struct HistoryEvent
{
    int seq = 0;           // 序号
    QString level;         // 等级：事故/变位/告知/异常
    QDateTime time;        // 发生时间
    QString station;       // 厂站
    QString bay;           // 间隔
    QString device;        // 装置
    QString object;        // 告警对象
    QString action;        // 告警动作（如 "SOE 合"）
};

/// 监控后台历史事件（CSV/TXT/XLSX）解析器
///
/// 兼容 testfile/historyevent.csv 格式：UTF-8/GB18030/GBK 自动识别；
/// 跳过文件头元信息（保存时间/检索条件/分隔线），按表头列名定位
/// 序号/等级/发生时间/厂站/间隔/装置/告警对象/告警动作。
class HistoryEventParser
{
public:
    HistoryEventParser() = default;

    /// 文件是否包含可识别的历史事件表头
    static bool isValidFile(const QString &filePath);

    /// 解析文件；成功返回 true，失败返回 false 并通过 errorOut 说明原因
    bool parse(const QString &filePath, QString *errorOut = nullptr);

    /// 解析结果（按文件顺序）
    const QVector<HistoryEvent> &events() const { return m_events; }

    /// 实际使用的编码（UTF-8 / GB18030 / GBK）
    QString encoding() const { return m_encoding; }

private:
    bool tryParseText(const QString &filePath, const QString &encoding, QString *errorOut);
    bool tryParseXlsx(const QString &filePath, QString *errorOut);
    bool parseRows(const QVector<QStringList> &rows, QString *errorOut);
    static QStringList parseCsvLine(const QString &line);

    QVector<HistoryEvent> m_events;
    QString m_encoding;
};
