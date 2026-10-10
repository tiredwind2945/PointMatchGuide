#include "logrecord.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

QString logKindName(int kind)
{ return QStringList{QStringLiteral("系统"), QStringLiteral("报文"), QStringLiteral("性能")}.value(kind); }
LogRecord makeLogRecord(const QDateTime &time, int level, const QString &category,
                        const QString &text, int kind, bool truncated)
{
    LogRecord row;
    row.time = time; row.level = level; row.category = category; row.text = text;
    row.kind = kind; row.truncated = truncated;
    if (kind == 1) {
        const QString suffix = category.section('.', -1);
        row.protocol = suffix == "104" ? QStringLiteral("IEC 104") : suffix == "mms" ? QStringLiteral("MMS")
            : suffix == "ntp" ? QStringLiteral("NTP") : suffix.toUpper();
        static const QRegularExpression direction(QStringLiteral("\\b(TX|RX)\\b"), QRegularExpression::CaseInsensitiveOption);
        const auto match = direction.match(text);
        if (match.hasMatch()) row.direction = match.captured(1).toUpper();
        // Existing producers print HEX at the end (sometimes surrounded by QDebug quotes).
        // Keep the prefix as the supplied endpoint/source, without guessing a channel number.
        QString value = text.trimmed();
        if (value.endsWith('"')) value.chop(1);
        int cursor = value.size(), hexStart = cursor, count = 0;
        const auto isHex = [](QChar ch) {
            return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F');
        };
        while (cursor > 0) {
            while (cursor > 0 && value[cursor - 1].isSpace()) --cursor;
            const int end = cursor;
            while (cursor > 0 && !value[cursor - 1].isSpace()) --cursor;
            const int start = cursor + (cursor < end && value[cursor] == '"' ? 1 : 0);
            if (end - start != 2 || !isHex(value[start]) || !isHex(value[start + 1])) break;
            hexStart = start; ++count;
        }
        if (count > 0) {
            row.hex = value.mid(hexStart).simplified().toUpper(); row.bytes = count;
            QString prefix = value.left(hexStart).trimmed();
            prefix.remove(direction); prefix.remove('"'); row.channel = prefix.simplified();
            static const QRegularExpression endpoint(QStringLiteral("\\bendpoint=([^\\s]+)"));
            const auto supplied = endpoint.match(prefix);
            if (supplied.hasMatch()) row.channel = supplied.captured(1);
            if (truncated) row.bytes = -1;
        }
    } else if (kind == 2) {
        const auto document = QJsonDocument::fromJson(text.toUtf8());
        if (document.isObject()) {
            const auto fields = document.object();
            row.event = fields.value("event").toString();
            for (auto it = fields.begin(); it != fields.end(); ++it) {
                if (it.key() == "event" || it.value().isObject() || it.value().isArray() || it.value().isNull()) continue;
                QString label = it.key(), value = it.value().toVariant().toString();
                if (it.value().isDouble()) {
                    if (it.key() == "cpu_percent" || it.key() == "process_cpu_percent") { label = QStringLiteral("CPU"); value += '%'; }
                    else if (it.key() == "resident_bytes") { label = QStringLiteral("常驻内存"); value = QString::number(it.value().toDouble() / 1048576, 'f', 1) + " MiB"; }
                    else if (it.key() == "event_loop_lag_ms") { label = QStringLiteral("主线程延迟"); value += " ms"; }
                    else if (it.key() == "uptime_ms") { label = QStringLiteral("运行时长"); value += " ms"; }
                    else if (it.key().endsWith("_ms")) value += " ms";
                }
                row.metrics.append(QVariantMap{{"name", it.key().left(120)}, {"label", label.left(120)}, {"value", value.left(256)}});
                if (row.metrics.size() == 24) break;
            }
        }
    }
    return row;
}
QVariantMap LogRecord::details() const
{
    return {{"recordId", QString::number(id)}, {"recordedAt", time.toString(Qt::ISODateWithMs)},
        {"severity", level}, {"kind", kind}, {"typeName", logKindName(kind)}, {"category", category},
        {"message", text}, {"protocol", protocol}, {"channel", channel}, {"direction", direction},
        {"byteCount", bytes}, {"hex", hex}, {"eventName", event}, {"metrics", metrics}, {"truncated", truncated}};
}
qint64 LogRecord::memoryBytes() const
{
    qint64 bytes = (text.size() + category.size() + hex.size() + channel.size() + event.size()) * qint64(sizeof(QChar))
        + 512 + metrics.size() * 256;
    for (const auto &metric : metrics) {
        const auto fields = metric.toMap();
        for (const auto &value : fields) bytes += value.toString().size() * qint64(sizeof(QChar));
    }
    return bytes;
}
QByteArray logRecordsCsv(const QVector<LogRecord> &rows)
{
    QByteArray result("\xEF\xBB\xBF");
    result += "时间,级别,类型,模块/来源,协议,通道/端点,方向,字节数,完整内容,界面内容截断\r\n";
    const auto cell = [](QString value) {
        // Spreadsheet formula detection can ignore leading whitespace.
        const QString trimmed = value.trimmed();
        if (!trimmed.isEmpty() && QStringLiteral("=+-@").contains(trimmed.front())) value.prepend('\'');
        value.replace('"', "\"\"");
        return '"' + value.toUtf8() + '"';
    };
    for (const auto &row : rows) {
        const QStringList values{row.time.toString(Qt::ISODateWithMs),
            QStringList{"Debug", "Info", "Warning", "Error"}.value(row.level), logKindName(row.kind),
            row.category, row.protocol, row.channel, row.direction,
            row.bytes < 0 ? QString() : QString::number(row.bytes), row.text,
            row.truncated ? QStringLiteral("是；完整记录见落盘文件") : QStringLiteral("否")};
        QList<QByteArray> encoded;
        for (const auto &value : values) encoded.append(cell(value));
        result += encoded.join(',') + "\r\n";
    }
    return result;
}
