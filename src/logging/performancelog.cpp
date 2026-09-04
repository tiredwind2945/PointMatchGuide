#include "performancelog.h"

#include <QJsonDocument>

QString performanceLogEvent(const QString &event, QJsonObject fields)
{
    fields.insert(QStringLiteral("event"), event);
    return QString::fromUtf8(QJsonDocument(fields).toJson(QJsonDocument::Compact));
}
