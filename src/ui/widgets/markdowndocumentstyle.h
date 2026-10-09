#ifndef MARKDOWNDOCUMENTSTYLE_H
#define MARKDOWNDOCUMENTSTYLE_H

#include <QColor>
#include <QObject>

class QQuickTextDocument;
class QTextDocument;

// Visual formatting for the native Qt Quick Markdown reader; no content ownership.
class MarkdownDocumentStyle : public QObject
{
    Q_OBJECT
public:
    explicit MarkdownDocumentStyle(QObject *parent = nullptr);

    Q_INVOKABLE void apply(QQuickTextDocument *quickDocument, QColor ink,
                           QColor muted, QColor accent, QColor surface,
                           QColor edge, int fontSize = 16, qreal contentWidth = 0);

    static void applyDocument(QTextDocument *document, const QColor &ink,
                              const QColor &muted, const QColor &accent,
                              const QColor &surface, const QColor &edge,
                              int fontSize = 16, qreal contentWidth = 0);
};

#endif // MARKDOWNDOCUMENTSTYLE_H
