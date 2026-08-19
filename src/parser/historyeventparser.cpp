#include "historyeventparser.h"

#include <QFile>
#include <QTextStream>
#include <QStringList>
#include <QMap>
#include <QDebug>
#include <QFileInfo>

#include "xlsxdocument.h"
#include "xlsxcellrange.h"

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

    if (QFileInfo(filePath).suffix().compare(QStringLiteral("xlsx"), Qt::CaseInsensitive) == 0)
        return tryParseXlsx(filePath, errorOut);

    // UTF-8 优先，失败后尝试 GB18030 / GBK（国内后台导出常见 GBK）
    if (tryParseText(filePath, "UTF-8", errorOut)) return true;
    if (tryParseText(filePath, "GB18030", errorOut)) return true;
    if (tryParseText(filePath, "GBK", errorOut)) return true;

    if (errorOut && errorOut->isEmpty())
        *errorOut = "无法识别文件编码或未找到历史事件表头";
    return false;
}

bool HistoryEventParser::tryParseText(const QString &filePath, const QString &encoding,
                                      QString *errorOut)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (errorOut) *errorOut = "无法打开文件";
        return false;
    }

    QTextStream in(&file);
    in.setCodec(encoding.toUtf8().constData());

    QVector<QStringList> rows;
    while (!in.atEnd()) {
        rows.append(parseCsvLine(in.readLine()));
    }
    file.close();

    if (!parseRows(rows, errorOut))
        return false;
    m_encoding = encoding;
    return true;
}

bool HistoryEventParser::tryParseXlsx(const QString &filePath, QString *errorOut)
{
    QXlsx::Document workbook(filePath);
    if (!workbook.load()) {
        if (errorOut) *errorOut = QStringLiteral("无法打开 XLSX 文件");
        return false;
    }

    QVector<QStringList> rows;
    const QXlsx::CellRange range = workbook.dimension();
    if (!range.isValid()) {
        if (errorOut) *errorOut = QStringLiteral("XLSX 工作表为空");
        return false;
    }
    for (int row = range.firstRow(); row <= range.lastRow(); ++row) {
        QStringList values;
        for (int column = range.firstColumn(); column <= range.lastColumn(); ++column)
            values.append(workbook.read(row, column).toString());
        rows.append(values);
    }

    if (!parseRows(rows, errorOut))
        return false;
    m_encoding = QStringLiteral("XLSX");
    return true;
}

QStringList HistoryEventParser::parseCsvLine(const QString &line)
{
    QStringList fields;
    QString field;
    bool quoted = false;
    for (int i = 0; i < line.size(); ++i) {
        const QChar ch = line.at(i);
        if (ch == QLatin1Char('"')) {
            if (quoted && i + 1 < line.size() && line.at(i + 1) == QLatin1Char('"')) {
                field.append(QLatin1Char('"'));
                ++i;
            } else {
                quoted = !quoted;
            }
        } else if (ch == QLatin1Char(',') && !quoted) {
            fields.append(field);
            field.clear();
        } else {
            field.append(ch);
        }
    }
    fields.append(field);
    return fields;
}

bool HistoryEventParser::parseRows(const QVector<QStringList> &rows, QString *errorOut)
{
    // 定位表头，不依赖元信息行数和列顺序。
    int headerRow = -1;
    QStringList headerCols;
    for (int row = 0; row < rows.size(); ++row) {
        const QStringList cols = rows.at(row);
        if (cols.contains(QStringLiteral("序号"))
            && cols.contains(QStringLiteral("发生时间"))
            && cols.contains(QStringLiteral("告警对象"))) {
            headerRow = row;
            headerCols = cols;
            break;
        }
    }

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
    for (int r = headerRow + 1; r < rows.size(); ++r) {
        const QStringList parts = rows.at(r);
        if (parts.join(QString()).trimmed().isEmpty())
            continue;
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
        return true;
    }

    if (errorOut) *errorOut = "未解析到有效事件行";
    return false;
}
