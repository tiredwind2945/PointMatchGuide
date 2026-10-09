#include "ui/qml/documentationstate.h"

#include <QSignalSpy>
#include <QRegularExpression>
#include <QFile>
#include <QSet>
#include <QXmlStreamReader>
#include <QtTest>

class DocumentationStateTest final : public QObject
{
    Q_OBJECT

private slots:
    void bundledTopicsAndDefaultDocument()
    {
        DocumentationState state;
        QCOMPARE(state.topics().size(), 8);
        QCOMPARE(state.topicId(), QStringLiteral("manual"));
        QCOMPARE(state.title(), QStringLiteral("使用说明"));
        QVERIFY2(state.error().isEmpty(), qPrintable(state.error()));
        QVERIFY(!state.markdown().trimmed().isEmpty());

        QSignalSpy changed(&state, &DocumentationState::documentChanged);
        for (const auto &entry : state.topics()) {
            const auto topic = entry.toMap();
            const QString previous = state.topicId();
            changed.clear();
            QVERIFY(state.openTopic(topic.value(QStringLiteral("id")).toString()));
            QCOMPARE(state.topicId(), topic.value(QStringLiteral("id")).toString());
            QCOMPARE(state.title(), topic.value(QStringLiteral("title")).toString());
            QVERIFY(!state.markdown().trimmed().isEmpty());
            QVERIFY(state.error().isEmpty());
            QCOMPARE(changed.count(), previous == state.topicId() ? 0 : 1);
        }
    }

    void sameTopicIsIdempotentAndClearsError()
    {
        DocumentationState state;
        QVERIFY(state.openTopic(QStringLiteral("manual")));
        const QString contents = state.markdown();
        QSignalSpy changed(&state, &DocumentationState::documentChanged);
        QVERIFY(state.openTopic(QStringLiteral("manual")));
        QCOMPARE(changed.count(), 0);
        QCOMPARE(state.markdown(), contents);

        QVERIFY(!state.openTopic(QStringLiteral("unknown")));
        QVERIFY(!state.error().isEmpty());
        QCOMPARE(changed.count(), 1);
        QVERIFY(state.openTopic(QStringLiteral("manual")));
        QVERIFY(state.error().isEmpty());
        QCOMPARE(state.markdown(), contents);
        QCOMPARE(changed.count(), 2);
    }

    void bundledDocumentLinksStayInOfflineCatalog()
    {
        DocumentationState state;
        const QRegularExpression links(QStringLiteral("(?<!!)\\[[^\\]]+\\]\\(([^)]+)\\)"));
        for (const auto &entry : state.topics()) {
            const QString topic = entry.toMap().value(QStringLiteral("id")).toString();
            QVERIFY(state.openTopic(topic));
            auto matches = links.globalMatch(state.markdown());
            int count = 0;
            while (matches.hasNext()) {
                const QString link = matches.next().captured(1);
                QVERIFY2(state.openLink(link), qPrintable(topic + QStringLiteral(": ") + link));
                QVERIFY(state.error().isEmpty());
                ++count;
            }
            QVERIFY2(count > 0, qPrintable(topic));
        }
    }

    void bundledDiagramsAreReadableSvgResources()
    {
        DocumentationState state;
        const QRegularExpression images(QStringLiteral("!\\[[^\\]]*\\]\\(([^)]+)\\)"));
        QSet<QString> diagrams;
        for (const auto &entry : state.topics()) {
            QVERIFY(state.openTopic(entry.toMap().value(QStringLiteral("id")).toString()));
            auto matches = images.globalMatch(state.markdown());
            while (matches.hasNext()) {
                const QString target = matches.next().captured(1);
                QVERIFY2(target.startsWith(QStringLiteral("diagrams/")), qPrintable(target));
                QFile file(QStringLiteral(":/help/") + target);
                QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(target));
                QXmlStreamReader svg(file.readAll());
                QVERIFY(svg.readNextStartElement());
                QCOMPARE(svg.name(), QStringLiteral("svg"));
                while (!svg.atEnd()) svg.readNext();
                QVERIFY2(!svg.hasError(), qPrintable(target + QStringLiteral(": ") + svg.errorString()));
                diagrams.insert(target);
            }
        }
        QCOMPARE(diagrams.size(), 4);
    }

    void unknownTopicsPreserveDocument_data()
    {
        QTest::addColumn<QString>("id");
        QTest::newRow("empty") << QString();
        QTest::newRow("unknown") << QStringLiteral("missing");
        QTest::newRow("resource") << QStringLiteral(":/help/iec104.md");
        QTest::newRow("traversal") << QStringLiteral("../../etc/passwd");
        QTest::newRow("file-url") << QStringLiteral("file:///etc/passwd");
        QTest::newRow("external") << QStringLiteral("https://example.com/manual");
    }

    void unknownTopicsPreserveDocument()
    {
        QFETCH(QString, id);
        DocumentationState state;
        QVERIFY(state.openTopic(QStringLiteral("iec104")));
        const QString contents = state.markdown();
        const QString title = state.title();
        QSignalSpy changed(&state, &DocumentationState::documentChanged);
        QVERIFY(!state.openTopic(id));
        QCOMPARE(state.topicId(), QStringLiteral("iec104"));
        QCOMPARE(state.title(), title);
        QCOMPARE(state.markdown(), contents);
        QVERIFY(!state.error().isEmpty());
        QCOMPARE(changed.count(), 1);
    }

    void internalLinks_data()
    {
        QTest::addColumn<QString>("link");
        QTest::addColumn<QString>("topic");
        QTest::newRow("manual") << QStringLiteral("使用说明书.md") << QStringLiteral("manual");
        QTest::newRow("station") << QStringLiteral("站内远动校核使用指南.md") << QStringLiteral("station");
        QTest::newRow("mastersimulation") << QStringLiteral("主站模拟预验收使用指南.md") << QStringLiteral("mastersimulation");
        QTest::newRow("masterpointmatch") << QStringLiteral("主厂站自动对点使用指南.md") << QStringLiteral("masterpointmatch");
        QTest::newRow("sequence") << QStringLiteral("顺序手动转发使用指南.md") << QStringLiteral("sequence");
        QTest::newRow("iec104") << QStringLiteral("104字段速查.md") << QStringLiteral("iec104");
        QTest::newRow("iec61850") << QStringLiteral("61850字段速查.md") << QStringLiteral("iec61850");
        QTest::newRow("faq") << QStringLiteral("常见问题.md") << QStringLiteral("faq");
        QTest::newRow("fragment") << QStringLiteral("104字段速查.md#ioa") << QStringLiteral("iec104");
        QTest::newRow("encoded") << QStringLiteral("104%E5%AD%97%E6%AE%B5%E9%80%9F%E6%9F%A5.md") << QStringLiteral("iec104");
        QTest::newRow("help") << QStringLiteral("help:iec61850") << QStringLiteral("iec61850");
        QTest::newRow("help-fragment") << QStringLiteral("help:faq#connection") << QStringLiteral("faq");
    }

    void internalLinks()
    {
        QFETCH(QString, link);
        QFETCH(QString, topic);
        DocumentationState state;
        QVERIFY(!state.openLink(QStringLiteral("invalid")));
        QVERIFY(state.openLink(link));
        QCOMPARE(state.topicId(), topic);
        QVERIFY(state.error().isEmpty());
        QVERIFY(!state.markdown().trimmed().isEmpty());
    }

    void unapprovedLinksPreserveDocument_data()
    {
        QTest::addColumn<QString>("link");
        QTest::newRow("empty") << QString();
        QTest::newRow("unknown-file") << QStringLiteral("other.md");
        QTest::newRow("unknown-help") << QStringLiteral("help:unknown");
        QTest::newRow("external") << QStringLiteral("https://example.com/104字段速查.md");
        QTest::newRow("file-url") << QStringLiteral("file:///etc/passwd");
        QTest::newRow("absolute") << QStringLiteral("/104字段速查.md");
        QTest::newRow("relative-directory") << QStringLiteral("../104字段速查.md");
        QTest::newRow("encoded-traversal") << QStringLiteral("%2E%2E%2F104字段速查.md");
        QTest::newRow("windows") << QStringLiteral("C:\\104字段速查.md");
        QTest::newRow("resource") << QStringLiteral("qrc:/help/iec104.md");
        QTest::newRow("query") << QStringLiteral("104字段速查.md?file=other");
    }

    void unapprovedLinksPreserveDocument()
    {
        QFETCH(QString, link);
        DocumentationState state;
        QVERIFY(state.openTopic(QStringLiteral("faq")));
        const QString contents = state.markdown();
        const QString title = state.title();
        QSignalSpy changed(&state, &DocumentationState::documentChanged);
        QVERIFY(!state.openLink(link));
        QCOMPARE(state.topicId(), QStringLiteral("faq"));
        QCOMPARE(state.title(), title);
        QCOMPARE(state.markdown(), contents);
        QVERIFY(!state.error().isEmpty());
        QCOMPARE(changed.count(), 1);
    }
};

QTEST_GUILESS_MAIN(DocumentationStateTest)
#include "documentationstatetest.moc"
