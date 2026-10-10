#include "documentationstate.h"

#include <QFile>
#include <QTextBlock>
#include <QTextDocument>
#include <QUrl>
#include <QVariantMap>

#include <iterator>
#include <utility>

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
    loadDocuments();
    openTopic(QStringLiteral("manual"));
}

void DocumentationState::loadDocuments()
{
    m_documents.reserve(static_cast<int>(std::size(helpTopics)));
    for (const auto &topic : helpTopics) {
        Document entry;
        entry.id = topic.id;
        entry.title = topic.title;
        QFile file(topic.resource);
        if (!file.open(QIODevice::ReadOnly)) {
            entry.error = QStringLiteral("无法读取离线文档“%1”。").arg(topic.title);
        } else {
            const QByteArray contents = file.readAll();
            if (file.error() != QFileDevice::NoError || contents.trimmed().isEmpty()) {
                entry.error = QStringLiteral("离线文档“%1”为空或读取失败。").arg(topic.title);
            } else {
                entry.markdown = QString::fromUtf8(contents);
                QTextDocument document;
                document.setBaseUrl(QUrl(QStringLiteral("qrc:/help/")));
                document.setMarkdown(entry.markdown);
                entry.textLength = document.characterCount() - 1;
                QString section;
                for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
                    const int level = block.blockFormat().headingLevel();
                    if (level >= 1 && level <= 3)
                        section = block.text();
                    entry.blocks.append({block.text(), section, block.position(), level});
                }
            }
        }
        m_documents.append(std::move(entry));
    }
}

const DocumentationState::Document *DocumentationState::documentForTopic(const QString &id) const
{
    for (const auto &document : m_documents) {
        if (document.id == id)
            return &document;
    }
    return nullptr;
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
    const Document *document = documentForTopic(id);
    if (!document)
        return reject(QStringLiteral("未找到该离线文档，请从目录选择。"));
    if (!document->error.isEmpty())
        return reject(document->error);
    if (m_topicId == id && !m_markdown.isEmpty()) {
        if (!m_error.isEmpty()) {
            m_error.clear();
            emit documentChanged();
        }
        return true;
    }

    m_topicId = document->id;
    m_title = document->title;
    m_markdown = document->markdown;
    m_error.clear();
    emit documentChanged();
    return true;
}

QVariantList DocumentationState::search(const QString &query) const
{
    const QString needle = query.trimmed();
    if (needle.isEmpty())
        return {};

    QVariantList result;
    // Keep titles and section headings ahead of body matches, then preserve the
    // catalog and paragraph order so repeated searches have stable results.
    for (int priority = 0; priority <= 2; ++priority) {
        for (const auto &document : m_documents) {
            for (const auto &block : document.blocks) {
                const int blockPriority = block.headingLevel == 1 ? 0
                    : block.headingLevel >= 2 && block.headingLevel <= 3 ? 1 : 2;
                if (blockPriority != priority)
                    continue;
                const int match = block.text.indexOf(needle, 0, Qt::CaseInsensitive);
                if (match < 0)
                    continue;

                const qsizetype snippetStart = qMax<qsizetype>(0, match - 40);
                const qsizetype snippetLength = qMax<qsizetype>(120, needle.length() + 80);
                QString snippet = block.text.mid(snippetStart, snippetLength).trimmed();
                if (snippetStart > 0)
                    snippet.prepend(QChar(0x2026));
                if (snippetStart + snippetLength < block.text.length())
                    snippet.append(QChar(0x2026));
                result.append(QVariantMap{{QStringLiteral("topicId"), document.id},
                                          {QStringLiteral("topicTitle"), document.title},
                                          {QStringLiteral("section"), block.section},
                                          {QStringLiteral("snippet"), snippet},
                                          {QStringLiteral("position"), block.position + match},
                                          {QStringLiteral("length"), static_cast<int>(needle.length())}});
                if (result.size() == 100)
                    return result;
            }
        }
    }
    return result;
}

bool DocumentationState::openAt(const QString &topicId, int position, int length)
{
    const Document *document = documentForTopic(topicId);
    if (!document)
        return reject(QStringLiteral("未找到该离线文档，请从目录选择。"));
    if (!document->error.isEmpty())
        return reject(document->error);
    // Subtraction avoids overflow when QML or another caller supplies a large range.
    if (position < 0 || length < 0 || position > document->textLength
        || length > document->textLength - position)
        return reject(QStringLiteral("离线文档“%1”的定位范围无效，请重新查找。").arg(document->title));
    if (!openTopic(topicId))
        return false;
    emit navigationRequested(position, length);
    return true;
}

bool DocumentationState::openSection(const QString &topicId, const QString &heading)
{
    const Document *document = documentForTopic(topicId);
    if (!document)
        return reject(QStringLiteral("未找到该离线文档，请从目录选择。"));
    if (!document->error.isEmpty())
        return reject(document->error);
    for (const auto &block : document->blocks) {
        if (block.headingLevel >= 1 && block.headingLevel <= 3 && block.text == heading)
            return openAt(topicId, block.position, block.text.length());
    }
    return reject(QStringLiteral("离线文档“%1”中未找到章节“%2”。").arg(document->title, heading));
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
