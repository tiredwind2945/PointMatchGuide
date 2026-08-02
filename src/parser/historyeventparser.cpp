#include "historyeventparser.h"

#include <QFile>
#include <QTextStream>
#include <QStringList>
#include <QMap>
#include <QDebug>

bool HistoryEventParser::isValidFile(const QString &filePath)
{
    HistoryEventParser p;
    QString err;
    return p.parse(filePath, &err);
}

bool HistoryEventParser::parse(const QString &filePath, QString *errorOut)
{
    m_events.clear();
    m_encoding.clear();

    if (!QFile::exists(filePath)) {
        if (errorOut) *errorOut = "文件不存在";
        return false;
    }

    // UTF-8 优先，失败后尝试 GB18030 / GBK（国内后台导出常见 GBK）
    if (tryParse(filePath, "UTF-8", errorOut)) return true;
    if (tryParse(filePath, "GB18030", errorOut)) return true;
    if (tryParse(filePath, "GBK", errorOut)) return true;

    if (errorOut && errorOut->isEmpty())
        *errorOut = "无法识别文件编码或未找到历史事件表头";
    return false;
}

bool HistoryEventParser::tryParse(const QString &filePath, const QString &encoding,
                                  QString *errorOut)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (errorOut) *errorOut = "无法打开文件";
        return false;
    }

    QTextStream in(&file);
    in.setCodec(encoding.toUtf8().constData());

    // 1. 定位表头行：以"序号"开头且包含"发生时间""告警对象"
    int headerRow = -1;
    QStringList headerCols;
    QStringList lines;
    while (!in.atEnd()) {
        QString line = in.readLine();
        lines.append(line);
        const QString trimmed = line.trimmed();
        if (headerRow < 0 && trimmed.startsWith("序号")
            && trimmed.contains("发生时间") && trimmed.contains("告警对象")) {
            headerRow = lines.size() - 1;
            headerCols = trimmed.split(',');
        }
    }
    file.close();

    if (headerRow < 0) {
        if (errorOut) *errorOut = "未找到历史事件表头";
        return false;
    }

    // 2. 建立列名 → 下标映射（容错列顺序/多列）
    QMap<QString, int> colIndex;
    for (int i = 0; i < headerCols.size(); ++i) {
        const QString name = headerCols[i].trimmed();
        if (!name.isEmpty() && !colIndex.contains(name))
            colIndex.insert(name, i);
    }
    const int iTime   = colIndex.value("发生时间", -1);
    const int iSeq    = colIndex.value("序号", -1);
    const int iLevel  = colIndex.value("等级", -1);
    const int iStation= colIndex.value("厂站", -1);
    const int iBay    = colIndex.value("间隔", -1);
    const int iDevice = colIndex.value("装置", -1);
    const int iObject = colIndex.value("告警对象", -1);
    const int iAction = colIndex.value("告警动作", -1);
    if (iTime < 0) {
        if (errorOut) *errorOut = "表头缺少「发生时间」列";
        return false;
    }

    // 3. 逐行解析数据
    const auto cleanField = [](QString s) {
        s = s.trimmed();
        // 导出格式字段尾带 "."（如 "变位."、"2026-03-31 13:38:34.000."）
        if (s.endsWith('.') && s.size() > 1)
            s.chop(1);
        return s;
    };

    int parsed = 0;
    for (int r = headerRow + 1; r < lines.size(); ++r) {
        const QString line = lines[r].trimmed();
        if (line.isEmpty())
            continue;

        const QStringList parts = line.split(',');
        if (parts.size() < headerCols.size())
            continue;   // 字段缺失的行跳过

        const auto at = [&](int idx) -> QString {
            return idx >= 0 && idx < parts.size() ? cleanField(parts[idx]) : QString();
        };

        HistoryEvent ev;
        ev.seq     = at(iSeq).toInt();
        ev.level   = at(iLevel);
        ev.time    = QDateTime::fromString(at(iTime), "yyyy-MM-dd HH:mm:ss.zzz");
        if (!ev.time.isValid())
            ev.time = QDateTime::fromString(at(iTime), "yyyy-MM-dd HH:mm:ss");
        if (!ev.time.isValid())
            continue;   // 时间无法解析视为脏数据
        ev.station = at(iStation);
        ev.bay     = at(iBay);
        ev.device  = at(iDevice);
        ev.object  = at(iObject);
        ev.action  = at(iAction);

        m_events.append(ev);
        parsed++;
    }

    if (parsed > 0) {
        m_encoding = encoding;
        qDebug() << "[HistoryEventParser]" << filePath
                 << "编码:" << encoding << "共" << parsed << "条";
        return true;
    }

    if (errorOut) *errorOut = "未解析到有效事件行";
    return false;
}
