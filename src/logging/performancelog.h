#pragma once

#include <QJsonObject>
#include <QString>

/// 构造一行紧凑 JSON 性能事件；时间、等级和分类由 LogManager 统一补充。
QString performanceLogEvent(const QString &event, QJsonObject fields = {});
