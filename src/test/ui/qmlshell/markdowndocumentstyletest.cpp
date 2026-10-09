#include "ui/widgets/markdowndocumentstyle.h"

#include <QDir>
#include <QImage>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickTextDocument>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextList>
#include <QTextTable>
#include <QtTest>

namespace {
const QColor ink("#203047"), muted("#63738a"), accent("#2765bf"),
    surface("#ffffff"), edge("#d6dfe9");

void style(QTextDocument &document, int fontSize = 16, qreal width = 0)
{
    MarkdownDocumentStyle::applyDocument(&document, ink, muted, accent,
                                          surface, edge, fontSize, width);
}

QTextCharFormat textFormat(QTextDocument &document, const QString &text)
{
    auto cursor = document.find(text);
    if (cursor.isNull())
        return {};
    cursor.setPosition(cursor.selectionStart());
    cursor.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
    return cursor.charFormat();
}

QTextTable *firstTable(QTextDocument &document)
{
    for (auto *frame : document.rootFrame()->childFrames())
        if (auto *table = qobject_cast<QTextTable *>(frame))
            return table;
    return nullptr;
}

QTextImageFormat imageFormat(QTextDocument &document)
{
    for (auto block = document.begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            if (it.fragment().charFormat().isImageFormat())
                return it.fragment().charFormat().toImageFormat();
        }
    }
    return {};
}
} // namespace

class MarkdownDocumentStyleTest : public QObject
{
    Q_OBJECT
private slots:
    void qmlRegistration()
    {
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData("import PointMatch.Document 1.0\nMarkdownDocumentStyle {}",
                          QUrl("inline:documentstyle"));
        QTRY_VERIFY_WITH_TIMEOUT(component.status() != QQmlComponent::Loading, 3000);
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        QVERIFY(qobject_cast<MarkdownDocumentStyle *>(object.get()));
    }

    void emptyAndNullDocuments()
    {
        MarkdownDocumentStyle helper;
        helper.apply(nullptr, ink, muted, accent, surface, edge);
        MarkdownDocumentStyle::applyDocument(nullptr, ink, muted, accent, surface, edge);
        QTextDocument document;
        const auto original = document.toPlainText();
        style(document);
        QCOMPARE(document.toPlainText(), original);
        QCOMPARE(document.defaultFont().pixelSize(), 16);
        QVERIFY(document.isEmpty());
    }

    void nativeQuickMarkdownPreservesWeights()
    {
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(R"(
            import QtQuick
            import QtQuick.Controls.Basic as C
            C.TextArea {
                width: 600
                font.family: "Noto Sans CJK SC"
                font.pixelSize: 16
                font.weight: Font.Normal
                textFormat: TextEdit.MarkdownText
                readOnly: true
                wrapMode: TextEdit.Wrap
            }
        )", QUrl("inline:nativequickmarkdown"));
        QTRY_VERIFY_WITH_TIMEOUT(component.status() != QQmlComponent::Loading, 3000);
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        object->setProperty("text", QStringLiteral(
            "# 标题\n\n> **状态：** 现行操作指南\\\n"
            "> **范围：** 使用方法\\\n> **日期：** 2026-10-09\n\n"
            "普通正文 **明确加粗** *斜体* `代码` [链接](guide.md)\n\n"
            "## 章节\n\n另一段普通正文，保留正常字重。"));
        auto *quickDocument = object->property("textDocument").value<QQuickTextDocument *>();
        QVERIFY(quickDocument);
        auto *document = quickDocument->textDocument();
        QVERIFY(document);
        QCOMPARE(textFormat(*document, "普通正文").fontWeight(), QFont::Normal);
        MarkdownDocumentStyle helper;
        helper.apply(quickDocument, ink, muted, accent, surface, edge, 16, 600);
        QCoreApplication::processEvents();
        QCOMPARE(textFormat(*document, "普通正文").fontWeight(), QFont::Normal);
        QCOMPARE(textFormat(*document, "明确加粗").fontWeight(), QFont::Bold);
        QVERIFY(textFormat(*document, "斜体").fontItalic());
        QCOMPARE(textFormat(*document, "链接").anchorHref(), QString("guide.md"));
    }

    void nativeTopicChangesKeepVisibleText()
    {
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(R"(
            import QtQuick
            import QtQuick.Controls.Basic as C
            C.ApplicationWindow {
                width: 760; height: 720; visible: true
                color: "white"
                Flickable {
                    objectName: "viewport"
                    width: 500; height: 570; clip: true
                    contentWidth: width; contentHeight: body.height
                    C.TextArea {
                        id: body; objectName: "body"
                        width: 500; height: implicitHeight; padding: 18
                        font.pixelSize: 22; font.weight: Font.Normal
                        color: Qt.rgba(32 / 255, 48 / 255, 71 / 255, 1); background: null
                        textFormat: TextEdit.MarkdownText
                        readOnly: true; wrapMode: TextEdit.Wrap
                    }
                }
            }
        )", QUrl("inline:nativemarkdownviewport"));
        QTRY_VERIFY_WITH_TIMEOUT(component.status() != QQmlComponent::Loading, 3000);
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(object.get());
        auto *body = object->findChild<QQuickItem *>(QStringLiteral("body"));
        auto *viewport = object->findChild<QQuickItem *>(QStringLiteral("viewport"));
        QVERIFY(window && body && viewport);
        auto *quickDocument = body->property("textDocument").value<QQuickTextDocument *>();
        QVERIFY(quickDocument);
        MarkdownDocumentStyle helper;
        const auto hasVisibleText = [&](const QString &text, const QString &captureName) {
            const auto cursor = quickDocument->textDocument()->find(text);
            if (cursor.isNull())
                return false;
            QRectF location;
            if (!QMetaObject::invokeMethod(body, "positionToRectangle", Q_RETURN_ARG(QRectF, location),
                                           Q_ARG(int, cursor.selectionStart())))
                return false;
            location.setWidth(body->width() - location.x() - body->property("rightPadding").toReal());
            const auto image = window->grabWindow();
            if (image.isNull())
                return false;
            const auto captureDirectory = qEnvironmentVariable("PMG_DOC_SCREENSHOT_DIR");
            if (!captureDirectory.isEmpty()) {
                QDir().mkpath(captureDirectory);
                image.save(QDir(captureDirectory).filePath(captureName + ".png"));
            }
            const qreal scale = image.width() / qreal(window->width());
            const auto mapped = body->mapRectToScene(location);
            const QRect region = QRectF(mapped.x() * scale, mapped.y() * scale,
                                        mapped.width() * scale, mapped.height() * scale)
                                     .toAlignedRect().intersected(image.rect());
            int foregroundPixels = 0;
            const auto background = window->color();
            for (int y = region.top(); y <= region.bottom(); ++y) {
                for (int x = region.left(); x <= region.right(); ++x) {
                    const auto pixel = image.pixelColor(x, y);
                    if (qAbs(pixel.red() - background.red())
                        + qAbs(pixel.green() - background.green())
                        + qAbs(pixel.blue() - background.blue()) > 90)
                        ++foregroundPixels;
                }
            }
            // Check that the paragraph is painted, without depending on exact
            // glyph shapes, font metrics, colors, or pixel-perfect typography.
            return foregroundPixels > 40;
        };
        QString longArticle = QStringLiteral("# Long guide\n\n");
        for (int index = 0; index < 140; ++index)
            longArticle += QStringLiteral("Repeated explanatory paragraph for the long guide. ").repeated(3)
                + QStringLiteral("\n\n");
        longArticle += QStringLiteral("## End section\n\nFinal note.");
        QVERIFY(longArticle.size() > 10000);
        QVERIFY(body->setProperty("text", longArticle));
        helper.apply(quickDocument, ink, muted, accent, surface, edge, 22, 464);
        QTest::qWait(30);
        QVERIFY(hasVisibleText(QStringLiteral("Long guide"), QStringLiteral("native_long_before_scroll")));
        const auto endHeading = quickDocument->textDocument()->find(QStringLiteral("End section"));
        QVERIFY(!endHeading.isNull());
        QRectF location;
        QVERIFY(QMetaObject::invokeMethod(body, "positionToRectangle", Q_RETURN_ARG(QRectF, location),
                                           Q_ARG(int, endHeading.selectionStart())));
        QVERIFY(viewport->setProperty("contentY", location.y() - 24));
        QTRY_VERIFY(viewport->property("contentY").toReal() > 0);
        window->grabWindow();

        QString shortArticle = QStringLiteral("# Field reference\n\n"
            "Current short text with **emphasis** and [link](next.md).\n\n"
            "## Protocol roles\n\nExplanatory text before the table.\n\n"
            "| Field | Meaning |\n| --- | --- |\n| IOA | Address |\n| CA | Common address |\n\n");
        for (int index = 0; index < 15; ++index)
            shortArticle += QStringLiteral("Another explanatory paragraph after the protocol table.\n\n");
        QVERIFY(shortArticle.size() < 10000);
        for (int pass = 0; pass < 3; ++pass) {
            if (pass > 0) {
                QVERIFY(body->setProperty("text", longArticle));
                helper.apply(quickDocument, ink, muted, accent, surface, edge, 22, 464);
                QVERIFY(viewport->setProperty("contentY", viewport->property("contentHeight").toReal()
                                               - viewport->height()));
                QTest::qWait(30);
                QVERIFY(!window->grabWindow().isNull());
            }
            QVERIFY(body->setProperty("text", shortArticle));
            helper.apply(quickDocument, ink, muted, accent, surface, edge, 22, 464);
            QVERIFY(body->setProperty("cursorPosition", 0));
            QVERIFY(viewport->setProperty("contentY", 0));
            QTest::qWait(30);
            QVERIFY(!quickDocument->textDocument()->toPlainText().contains(QStringLiteral("Repeated")));
            QVERIFY(quickDocument->textDocument()->toPlainText().startsWith(
                shortArticle.section(QLatin1Char('\n'), 0, 0).mid(2)));
            QCOMPARE(viewport->property("contentY").toReal(), 0.0);
            QVERIFY2(hasVisibleText(QStringLiteral("Field reference"), QStringLiteral("native_short_return")),
                     "The short article title disappeared after replacing a scrolled long article");
            QVERIFY(hasVisibleText(QStringLiteral("Current short text"), QStringLiteral("native_short_body")));
            QVERIFY(hasVisibleText(QStringLiteral("Explanatory text before the table."), QStringLiteral("native_before_table")));

            QVERIFY(viewport->setProperty("contentY", viewport->property("contentHeight").toReal()
                                           - viewport->height()));
            QTest::qWait(30);
            QVERIFY(!window->grabWindow().isNull());
            QVERIFY(viewport->setProperty("contentY", 0));
            helper.apply(quickDocument, ink, muted, accent, surface, edge, 14, 464);
            QTest::qWait(30);
            QVERIFY(hasVisibleText(QStringLiteral("Field reference"), QStringLiteral("native_font_change")));

            window->setColor(QColor("#192638"));
            helper.apply(quickDocument, QColor("#e4ecf8"), QColor("#aab7ca"),
                         QColor("#7ab0ff"), QColor("#192638"), QColor("#35475d"), 22, 464);
            QTest::qWait(30);
            QVERIFY(hasVisibleText(QStringLiteral("Field reference"), QStringLiteral("native_theme_change")));
            window->setColor(surface);
        }
    }

    void semanticsAndTypography()
    {
        QTextDocument document;
        document.setMarkdown(QStringLiteral(
            "# Title\n\n## Section\n\n### Detail\n\n"
            "Normal **strong** *emphasis* `inline` [link](guide.md)\n\n"
            "- First\n- Second\n\n> Quoted note\n\n"
            "```text\ncommand --option\nsecond line\n```\n"));
        const QString content = document.toPlainText();
        const auto strongWeight = textFormat(document, "strong").fontWeight();
        const auto emphasisItalic = textFormat(document, "emphasis").fontItalic();
        QList<int> headingLevels;
        QList<QTextListFormat> listFormats;
        for (auto block = document.begin(); block.isValid(); block = block.next()) {
            headingLevels.append(block.blockFormat().headingLevel());
            if (block.textList())
                listFormats.append(block.textList()->format());
        }

        style(document);
        QCOMPARE(document.toPlainText(), content);
        QCOMPARE(document.defaultFont().weight(), QFont::Normal);
        QCOMPARE(textFormat(document, "Normal").fontWeight(), QFont::Normal);
        QCOMPARE(textFormat(document, "strong").fontWeight(), strongWeight);
        QCOMPARE(textFormat(document, "emphasis").fontItalic(), emphasisItalic);
        QVERIFY(textFormat(document, "inline").fontFixedPitch());
        QCOMPARE(textFormat(document, "link").anchorHref(), QString("guide.md"));
        QVERIFY(textFormat(document, "link").isAnchor());
        QCOMPARE(textFormat(document, "link").foreground().color(), accent);
        QVERIFY(textFormat(document, "Title").font().pixelSize()
                > textFormat(document, "Section").font().pixelSize());
        QVERIFY(textFormat(document, "Section").font().pixelSize()
                > textFormat(document, "Detail").font().pixelSize());
        QVERIFY(textFormat(document, "Detail").font().pixelSize()
                > textFormat(document, "Normal").font().pixelSize());
        QVERIFY(textFormat(document, "command").fontFixedPitch());
        QCOMPARE(textFormat(document, "Quoted note").foreground().color(), muted);
        int blockIndex = 0, listIndex = 0;
        for (auto block = document.begin(); block.isValid(); block = block.next()) {
            QCOMPARE(block.blockFormat().headingLevel(), headingLevels.at(blockIndex++));
            if (block.textList())
                QCOMPARE(block.textList()->format(), listFormats.at(listIndex++));
            if (block.text() == QStringLiteral("Normal strong emphasis inline link")) {
                QCOMPARE(block.blockFormat().lineHeightType(), int(QTextBlockFormat::FixedHeight));
                QVERIFY(block.blockFormat().lineHeight() >= 24);
                QVERIFY(block.blockFormat().lineHeight() <= 30);
            }
            if (block.text().startsWith(QStringLiteral("command")))
                QVERIFY(!block.blockFormat().nonBreakableLines());
        }
        QCOMPARE(listIndex, listFormats.size());
    }

    void tablesRetainStructure()
    {
        QTextDocument document;
        document.setMarkdown(QStringLiteral(
            "| Code | Description |\n| --- | --- |\n"
            "| A | **Detailed** explanation with [reference](next.md) |\n"
            "| B | Another explanation |\n"));
        auto *table = firstTable(document);
        QVERIFY(table);
        const auto content = document.toPlainText();
        const int headers = table->format().headerRowCount();
        style(document);
        QCOMPARE(document.toPlainText(), content);
        QCOMPARE(table->rows(), 3);
        QCOMPARE(table->columns(), 2);
        QCOMPARE(table->format().headerRowCount(), headers);
        QCOMPARE(table->format().width().type(), QTextLength::PercentageLength);
        QCOMPARE(table->format().width().rawValue(), 100.0);
        QVERIFY(table->format().cellPadding() >= 8);
        QCOMPARE(table->format().borderBrush().color(), edge);
        QVERIFY(table->cellAt(0, 0).format().background().color() != surface);
        QCOMPARE(textFormat(document, "reference").anchorHref(), QString("next.md"));

        QTextDocument merged;
        QTextCursor cursor(&merged);
        auto *complexTable = cursor.insertTable(3, 3);
        complexTable->mergeCells(0, 0, 1, 2);
        complexTable->cellAt(0, 0).firstCursorPosition().insertText("Merged header");
        const auto mergedContent = merged.toPlainText();
        style(merged);
        QCOMPARE(merged.toPlainText(), mergedContent);
        QCOMPARE(complexTable->cellAt(0, 0).columnSpan(), 2);
        QCOMPARE(complexTable->rows(), 3);
        QCOMPARE(complexTable->columns(), 3);
    }

    void themeFontAndIdempotence_data()
    {
        QTest::addColumn<int>("requestedSize");
        QTest::addColumn<int>("expectedSize");
        QTest::newRow("below-range") << 8 << 14;
        QTest::newRow("default") << 16 << 16;
        QTest::newRow("large") << 20 << 20;
        QTest::newRow("above-range") << 30 << 22;
    }

    void themeFontAndIdempotence()
    {
        QFETCH(int, requestedSize);
        QFETCH(int, expectedSize);
        QTextDocument document;
        document.setMarkdown(QStringLiteral("# Heading\n\nBody **bold** `code`\n\n"
            "| Column | Detail |\n| --- | --- |\n| X | Value |\n"));
        style(document, requestedSize);
        QCOMPARE(document.defaultFont().pixelSize(), expectedSize);
        const auto formatted = document.toHtml();
        style(document, requestedSize);
        QCOMPARE(document.toHtml(), formatted);

        MarkdownDocumentStyle::applyDocument(&document, QColor("#e4ecf8"),
            QColor("#aab7ca"), QColor("#7ab0ff"), QColor("#192638"),
            QColor("#35475d"), 16);
        QCOMPARE(textFormat(document, "Body").foreground().color(), QColor("#e4ecf8"));
        QCOMPARE(document.defaultFont().pixelSize(), 16);
        style(document, requestedSize);
        QCOMPARE(document.toHtml(), formatted);
    }

    void imageObjectsFitAndRestore()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QImage image(520, 300, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        QVERIFY(image.save(directory.filePath("diagram.png")));
        QTextDocument document;
        document.setBaseUrl(QUrl::fromLocalFile(directory.path() + '/'));
        document.setMarkdown(QStringLiteral("Before\n\n![diagram](diagram.png)\n\nAfter"));
        const auto content = document.toPlainText();
        style(document, 16, 260);
        QCOMPARE(document.toPlainText(), content);
        QCOMPARE(imageFormat(document).name(), QString("diagram.png"));
        QCOMPARE(imageFormat(document).width(), 260.0);
        QCOMPARE(imageFormat(document).height(), 150.0);
        style(document, 16, 260);
        QCOMPARE(imageFormat(document).width(), 260.0);
        style(document, 16, 200);
        QCOMPARE(imageFormat(document).width(), 200.0);
        style(document, 16, 800);
        QCOMPARE(imageFormat(document).width(), 520.0);
        QCOMPARE(imageFormat(document).height(), 300.0);
        QCOMPARE(document.toPlainText(), content);
    }
};

QTEST_MAIN(MarkdownDocumentStyleTest)
#include "markdowndocumentstyletest.moc"
