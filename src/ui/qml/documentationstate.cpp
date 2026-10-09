#include "documentationstate.h"

#include <QFile>
#include <QVariantMap>

namespace {
struct Topic
{
    QString id;
    QString title;
    QString resource;
    QString filename;
};

const Topic helpTopics[] = {
    {QStringLiteral("manual"), QStringLiteral("使用说明"),
     QStringLiteral(":/help/manual.md"), QStringLiteral("使用说明书.md")},
    {QStringLiteral("station"), QStringLiteral("站内远动校核详解"),
     QStringLiteral(":/help/station.md"), QStringLiteral("站内远动校核使用指南.md")},
    {QStringLiteral("mastersimulation"), QStringLiteral("主站模拟预验收详解"),
     QStringLiteral(":/help/mastersimulation.md"), QStringLiteral("主站模拟预验收使用指南.md")},
    {QStringLiteral("masterpointmatch"), QStringLiteral("主厂站自动对点详解"),
     QStringLiteral(":/help/masterpointmatch.md"), QStringLiteral("主厂站自动对点使用指南.md")},
    {QStringLiteral("sequence"), QStringLiteral("顺序手动转发详解"),
     QStringLiteral(":/help/sequence.md"), QStringLiteral("顺序手动转发使用指南.md")},
    {QStringLiteral("iec104"), QStringLiteral("IEC 104 字段速查"),
     QStringLiteral(":/help/iec104.md"), QStringLiteral("104字段速查.md")},
    {QStringLiteral("iec61850"), QStringLiteral("IEC 61850 MMS 字段速查"),
     QStringLiteral(":/help/iec61850.md"), QStringLiteral("61850字段速查.md")},
    {QStringLiteral("faq"), QStringLiteral("常见问题"),
     QStringLiteral(":/help/faq.md"), QStringLiteral("常见问题.md")}
};
}

DocumentationState::DocumentationState(QObject *parent) : QObject(parent)
{
    openTopic(QStringLiteral("manual"));
}

QVariantList DocumentationState::topics() const
{
    QVariantList result;
    for (const auto &topic : helpTopics)
        result.append(QVariantMap{{QStringLiteral("id"), topic.id},
                                  {QStringLiteral("title"), topic.title}});
    return result;
}

bool DocumentationState::reject(const QString &error)
{
    if (m_error != error) {
        m_error = error;
        emit documentChanged();
    }
    return false;
}

bool DocumentationState::openTopic(const QString &id)
{
    for (const auto &topic : helpTopics) {
        if (topic.id != id)
            continue;
        if (m_topicId == id && !m_markdown.isEmpty()) {
            if (!m_error.isEmpty()) {
                m_error.clear();
                emit documentChanged();
            }
            return true;
        }

        QFile file(topic.resource);
        if (!file.open(QIODevice::ReadOnly))
            return reject(QStringLiteral("无法读取离线文档“%1”。").arg(topic.title));
        const auto contents = file.readAll();
        if (file.error() != QFileDevice::NoError || contents.trimmed().isEmpty())
            return reject(QStringLiteral("离线文档“%1”为空或读取失败。").arg(topic.title));

        m_topicId = topic.id;
        m_title = topic.title;
        m_markdown = QString::fromUtf8(contents);
        m_error.clear();
        emit documentChanged();
        return true;
    }
    return reject(QStringLiteral("未找到该离线文档，请从目录选择。"));
}

bool DocumentationState::openLink(const QString &link)
{
    // Match complete approved targets, never resolve a user-supplied path.
    // Markdown readers may percent-encode Chinese filenames in link signals.
    const QString target = QString::fromUtf8(QByteArray::fromPercentEncoding(
        link.section(QLatin1Char('#'), 0, 0).toUtf8()));
    for (const auto &topic : helpTopics) {
        if (target == topic.filename || target == QStringLiteral("help:") + topic.id)
            return openTopic(topic.id);
    }
    return reject(QStringLiteral("此链接不属于内置离线文档，请从目录选择。"));
}
