#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVector>

// Reads only bundled help resources; it is independent of the active project.
class DocumentationState final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList topics READ topics CONSTANT)
    Q_PROPERTY(QString topicId READ topicId NOTIFY documentChanged)
    Q_PROPERTY(QString title READ title NOTIFY documentChanged)
    Q_PROPERTY(QString markdown READ markdown NOTIFY documentChanged)
    Q_PROPERTY(QString error READ error NOTIFY documentChanged)

public:
    explicit DocumentationState(QObject *parent = nullptr);
    QVariantList topics() const;
    QString topicId() const { return m_topicId; }
    QString title() const { return m_title; }
    QString markdown() const { return m_markdown; }
    QString error() const { return m_error; }
    Q_INVOKABLE bool openTopic(const QString &id);
    Q_INVOKABLE bool openLink(const QString &link);
    Q_INVOKABLE QVariantList search(const QString &query) const;
    Q_INVOKABLE bool openAt(const QString &topicId, int position, int length);
    Q_INVOKABLE bool openSection(const QString &topicId, const QString &heading);

signals:
    void documentChanged();
    void navigationRequested(int position, int length);

private:
    struct DocumentBlock
    {
        QString text;
        QString section;
        int position = 0;
        int headingLevel = 0;
    };
    struct Document
    {
        QString id;
        QString title;
        QString markdown;
        QString error;
        QVector<DocumentBlock> blocks;
        int textLength = 0;
    };

    void loadDocuments();
    const Document *documentForTopic(const QString &id) const;
    bool reject(const QString &error);
    QVector<Document> m_documents;
    QString m_topicId;
    QString m_title;
    QString m_markdown;
    QString m_error;
};
