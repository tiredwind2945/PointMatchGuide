#include "ui/qml/states/documentationstate.h"

#include <QSignalSpy>
#include <QRegularExpression>
#include <QFile>
#include <QImageReader>
#include <QSet>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QXmlStreamReader>
#include <QtTest>

#include <limits>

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

    void bundledIllustrationsAreReadableResources()
    {
        DocumentationState state;
        const QRegularExpression images(QStringLiteral("!\\[[^\\]]*\\]\\(([^)]+)\\)"));
        QSet<QString> diagrams;
        QSet<QString> screenshots;
        for (const auto &entry : state.topics()) {
            QVERIFY(state.openTopic(entry.toMap().value(QStringLiteral("id")).toString()));
            auto matches = images.globalMatch(state.markdown());
            while (matches.hasNext()) {
                const QString target = matches.next().captured(1);
                QFile file(QStringLiteral(":/help/") + target);
                QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(target));
                if (target.startsWith(QStringLiteral("diagrams/"))) {
                    QXmlStreamReader svg(file.readAll());
                    QVERIFY(svg.readNextStartElement());
                    QCOMPARE(svg.name(), QStringLiteral("svg"));
                    while (!svg.atEnd()) svg.readNext();
                    QVERIFY2(!svg.hasError(), qPrintable(target + QStringLiteral(": ") + svg.errorString()));
                    diagrams.insert(target);
                } else {
                    QVERIFY2(target.startsWith(QStringLiteral("screenshots/")), qPrintable(target));
                    QImageReader reader(&file);
                    QCOMPARE(reader.format(), QByteArray("png"));
                    QVERIFY2(reader.size().isValid(), qPrintable(target));
                    QVERIFY2(!reader.read().isNull(), qPrintable(target + QStringLiteral(": ") + reader.errorString()));
                    screenshots.insert(target);
                }
            }
        }
        const QSet<QString> expectedDiagrams{
            QStringLiteral("diagrams/stationflow.svg"),
            QStringLiteral("diagrams/mastersimulationflow.svg"),
            QStringLiteral("diagrams/masterpointmatchflow.svg"),
            QStringLiteral("diagrams/sequenceflow.svg")};
        QCOMPARE(diagrams, expectedDiagrams);
        const QSet<QString> expectedScreenshots{
            QStringLiteral("screenshots/projectmanager.png"),
            QStringLiteral("screenshots/projectmode.png"),
            QStringLiteral("screenshots/projectcreation.png"),
            QStringLiteral("screenshots/iedselection.png"),
            QStringLiteral("screenshots/dataimport.png"),
            QStringLiteral("screenshots/pointtable.png"),
            QStringLiteral("screenshots/validation.png"),
            QStringLiteral("screenshots/coherence.png"),
            QStringLiteral("screenshots/network.png"),
            QStringLiteral("screenshots/dualnetwork.png"),
            QStringLiteral("screenshots/simulation.png"),
            QStringLiteral("screenshots/report.png"),
            QStringLiteral("screenshots/helpcenter.png"),
            QStringLiteral("screenshots/logs.png")};
        QCOMPARE(screenshots, expectedScreenshots);
    }

    void searchFindsVisibleTextAcrossAllTopics()
    {
        DocumentationState state;
        const QString original = state.markdown();
        QSignalSpy changed(&state, &DocumentationState::documentChanged);
        const QVariantList results = state.search(QStringLiteral("IEC"));
        QVERIFY(!results.isEmpty());
        QCOMPARE(state.topicId(), QStringLiteral("manual"));
        QCOMPARE(state.markdown(), original);
        QCOMPARE(changed.count(), 0);

        QSet<QString> matchedTopics;
        QSet<QString> matchedBlocks;
        int previousPriority = -1;
        int previousTopicIndex = -1;
        int previousPosition = -1;
        for (const auto &entry : results) {
            const auto result = entry.toMap();
            const QString topic = result.value(QStringLiteral("topicId")).toString();
            QVERIFY(state.openTopic(topic));
            QCOMPARE(result.value(QStringLiteral("topicTitle")).toString(), state.title());
            const int position = result.value(QStringLiteral("position")).toInt();
            const int length = result.value(QStringLiteral("length")).toInt();
            QCOMPARE(length, 3);

            QTextDocument document;
            document.setMarkdown(state.markdown());
            QTextCursor cursor(&document);
            cursor.setPosition(position);
            const QTextBlock block = cursor.block();
            QCOMPARE(position, block.position() + block.text().indexOf(QStringLiteral("IEC"), 0, Qt::CaseInsensitive));
            cursor.setPosition(position + length, QTextCursor::KeepAnchor);
            QCOMPARE(cursor.selectedText().compare(QStringLiteral("IEC"), Qt::CaseInsensitive), 0);
            QVERIFY(result.value(QStringLiteral("snippet")).toString().contains(QStringLiteral("IEC"), Qt::CaseInsensitive));
            QVERIFY(!result.value(QStringLiteral("section")).toString().isEmpty());

            const QString blockKey = topic + QLatin1Char(':') + QString::number(block.position());
            QVERIFY(!matchedBlocks.contains(blockKey));
            matchedBlocks.insert(blockKey);
            matchedTopics.insert(topic);

            const int level = block.blockFormat().headingLevel();
            const int priority = level == 1 ? 0 : level >= 2 && level <= 3 ? 1 : 2;
            int topicIndex = 0;
            const QVariantList topics = state.topics();
            while (topics.at(topicIndex).toMap().value(QStringLiteral("id")).toString() != topic)
                ++topicIndex;
            QVERIFY(priority >= previousPriority);
            if (priority == previousPriority) {
                QVERIFY(topicIndex >= previousTopicIndex);
                if (topicIndex == previousTopicIndex)
                    QVERIFY(position > previousPosition);
            }
            previousPriority = priority;
            previousTopicIndex = topicIndex;
            previousPosition = position;
        }
        QCOMPARE(matchedTopics.size(), 8);
        QCOMPARE(results, state.search(QStringLiteral("IEC")));
    }

    void searchEmptyAndUnknownText_data()
    {
        QTest::addColumn<QString>("query");
        QTest::newRow("empty") << QString();
        QTest::newRow("spaces") << QStringLiteral(" \t\n ");
        QTest::newRow("no-match") << QStringLiteral("不存在的搜索短语123456789");
        QTest::newRow("image-url") << QStringLiteral("diagrams/stationflow.svg");
        QTest::newRow("link-url") << QStringLiteral("104字段速查.md");
    }

    void searchEmptyAndUnknownText()
    {
        QFETCH(QString, query);
        DocumentationState state;
        QVERIFY(state.openTopic(QStringLiteral("faq")));
        const QString markdown = state.markdown();
        QSignalSpy changed(&state, &DocumentationState::documentChanged);
        QVERIFY(state.search(query).isEmpty());
        QCOMPARE(state.topicId(), QStringLiteral("faq"));
        QCOMPARE(state.markdown(), markdown);
        QVERIFY(state.error().isEmpty());
        QCOMPARE(changed.count(), 0);
    }

    void searchChineseCaseAndTablePositions()
    {
        DocumentationState state;
        QVERIFY(!state.search(QStringLiteral("保存失败")).isEmpty());
        QCOMPARE(state.search(QStringLiteral("rCd")), state.search(QStringLiteral(" RCD ")));
        const auto mixedScriptResults = state.search(QStringLiteral("iec 104 字段速查"));
        QVERIFY(!mixedScriptResults.isEmpty());
        QCOMPARE(mixedScriptResults, state.search(QStringLiteral("IEC 104 字段速查")));
        QCOMPARE(mixedScriptResults.first().toMap().value(QStringLiteral("topicId")).toString(), QStringLiteral("iec104"));
        const auto results = state.search(QStringLiteral("m_me_tf_1"));
        QCOMPARE(results.size(), 1);
        const auto result = results.first().toMap();
        QCOMPARE(result.value(QStringLiteral("topicId")).toString(), QStringLiteral("iec104"));
        QCOMPARE(result.value(QStringLiteral("section")).toString(), QStringLiteral("3. 常见类型标识 TI"));
        QVERIFY(state.openTopic(QStringLiteral("iec104")));
        QTextDocument document;
        document.setMarkdown(state.markdown());
        QTextCursor cursor(&document);
        cursor.setPosition(result.value(QStringLiteral("position")).toInt());
        QVERIFY(cursor.currentTable());
        cursor.setPosition(cursor.position() + result.value(QStringLiteral("length")).toInt(), QTextCursor::KeepAnchor);
        QCOMPARE(cursor.selectedText(), QStringLiteral("M_ME_TF_1"));
    }

    void searchResultLimit()
    {
        DocumentationState state;
        int matchingParagraphs = 0;
        for (const auto &entry : state.topics()) {
            QVERIFY(state.openTopic(entry.toMap().value(QStringLiteral("id")).toString()));
            QTextDocument document;
            document.setMarkdown(state.markdown());
            for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
                if (block.text().contains(QStringLiteral("的")))
                    ++matchingParagraphs;
            }
        }
        QVERIFY(matchingParagraphs > 100);
        QCOMPARE(state.search(QStringLiteral("的")).size(), 100);
    }

    void openSearchResultAndSameTopicNavigation()
    {
        DocumentationState state;
        const auto results = state.search(QStringLiteral("M_ME_TF_1"));
        QVERIFY(!results.isEmpty());
        const auto result = results.first().toMap();
        const QString topic = result.value(QStringLiteral("topicId")).toString();
        const int position = result.value(QStringLiteral("position")).toInt();
        const int length = result.value(QStringLiteral("length")).toInt();
        QSignalSpy navigation(&state, &DocumentationState::navigationRequested);
        QSignalSpy changed(&state, &DocumentationState::documentChanged);
        QVERIFY(state.openAt(topic, position, length));
        QCOMPARE(state.topicId(), topic);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(navigation.count(), 1);
        QCOMPARE(navigation.at(0), QVariantList({position, length}));
        QVERIFY(state.openAt(topic, position, length));
        QCOMPARE(changed.count(), 1);
        QCOMPARE(navigation.count(), 2);

        QTextDocument document;
        document.setMarkdown(state.markdown());
        const int endPosition = document.characterCount() - 1;
        QVERIFY(state.openAt(topic, endPosition, 0));
        QCOMPARE(navigation.last(), QVariantList({endPosition, 0}));
    }

    void invalidNavigationPreservesCurrentDocument_data()
    {
        QTest::addColumn<QString>("topic");
        QTest::addColumn<int>("position");
        QTest::addColumn<int>("length");
        QTest::newRow("unknown-topic") << QStringLiteral("unknown") << 0 << 1;
        QTest::newRow("resource-path") << QStringLiteral(":/help/iec104.md") << 0 << 1;
        QTest::newRow("external") << QStringLiteral("https://example.com/manual") << 0 << 1;
        QTest::newRow("negative-position") << QStringLiteral("iec104") << -1 << 1;
        QTest::newRow("negative-length") << QStringLiteral("iec104") << 0 << -1;
        QTest::newRow("position-overflow") << QStringLiteral("iec104") << std::numeric_limits<int>::max() << 1;
        QTest::newRow("length-overflow") << QStringLiteral("iec104") << 1 << std::numeric_limits<int>::max();
    }

    void invalidNavigationPreservesCurrentDocument()
    {
        QFETCH(QString, topic);
        QFETCH(int, position);
        QFETCH(int, length);
        DocumentationState state;
        const QString markdown = state.markdown();
        const QString title = state.title();
        QSignalSpy navigation(&state, &DocumentationState::navigationRequested);
        QVERIFY(!state.openAt(topic, position, length));
        QCOMPARE(state.topicId(), QStringLiteral("manual"));
        QCOMPARE(state.title(), title);
        QCOMPARE(state.markdown(), markdown);
        QVERIFY(!state.error().isEmpty());
        QCOMPARE(navigation.count(), 0);
    }

    void selectionPastDocumentEndIsRejected()
    {
        DocumentationState state;
        QVERIFY(state.openTopic(QStringLiteral("iec104")));
        QTextDocument document;
        document.setMarkdown(state.markdown());
        const int end = document.characterCount() - 1;
        QVERIFY(state.openTopic(QStringLiteral("manual")));
        QSignalSpy navigation(&state, &DocumentationState::navigationRequested);
        QVERIFY(!state.openAt(QStringLiteral("iec104"), end, 1));
        QCOMPARE(state.topicId(), QStringLiteral("manual"));
        QCOMPARE(navigation.count(), 0);
    }

    void exactHeadingNavigation_data()
    {
        QTest::addColumn<QString>("topic");
        QTest::addColumn<QString>("heading");
        QTest::addColumn<int>("level");
        QTest::newRow("title") << QStringLiteral("iec104") << QStringLiteral("IEC 104 字段速查") << 1;
        QTest::newRow("section") << QStringLiteral("iec104") << QStringLiteral("1. 通道配置与地址") << 2;
        QTest::newRow("subsection") << QStringLiteral("station") << QStringLiteral("3.1 IEC 104") << 3;
    }

    void exactHeadingNavigation()
    {
        QFETCH(QString, topic);
        QFETCH(QString, heading);
        QFETCH(int, level);
        DocumentationState state;
        QSignalSpy navigation(&state, &DocumentationState::navigationRequested);
        QVERIFY(state.openSection(topic, heading));
        QCOMPARE(state.topicId(), topic);
        QCOMPARE(navigation.count(), 1);
        const int position = navigation.first().at(0).toInt();
        const int length = navigation.first().at(1).toInt();
        QCOMPARE(length, heading.length());
        QTextDocument document;
        document.setMarkdown(state.markdown());
        QTextCursor cursor(&document);
        cursor.setPosition(position);
        QCOMPARE(cursor.block().blockFormat().headingLevel(), level);
        cursor.setPosition(position + length, QTextCursor::KeepAnchor);
        QCOMPARE(cursor.selectedText(), heading);

        QSignalSpy changed(&state, &DocumentationState::documentChanged);
        QVERIFY(state.openSection(topic, heading));
        QCOMPARE(navigation.count(), 2);
        QCOMPARE(changed.count(), 0);
    }

    void invalidHeadingPreservesCurrentDocument_data()
    {
        QTest::addColumn<QString>("topic");
        QTest::addColumn<QString>("heading");
        QTest::newRow("unknown-topic") << QStringLiteral("unknown") << QStringLiteral("IEC 104 字段速查");
        QTest::newRow("missing") << QStringLiteral("iec104") << QStringLiteral("不存在的章节");
        QTest::newRow("empty") << QStringLiteral("iec104") << QString();
        QTest::newRow("not-heading") << QStringLiteral("iec104") << QStringLiteral("IOA");
        QTest::newRow("not-exact") << QStringLiteral("iec104") << QStringLiteral("1. 通道配置与地址 ");
    }

    void invalidHeadingPreservesCurrentDocument()
    {
        QFETCH(QString, topic);
        QFETCH(QString, heading);
        DocumentationState state;
        const QString markdown = state.markdown();
        QSignalSpy navigation(&state, &DocumentationState::navigationRequested);
        QVERIFY(!state.openSection(topic, heading));
        QCOMPARE(state.topicId(), QStringLiteral("manual"));
        QCOMPARE(state.markdown(), markdown);
        QVERIFY(!state.error().isEmpty());
        QCOMPARE(navigation.count(), 0);
        QVERIFY(state.openSection(QStringLiteral("manual"), QStringLiteral("PointMatchGuide 使用说明书")));
        QVERIFY(state.error().isEmpty());
        QCOMPARE(navigation.count(), 1);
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
        QTest::newRow("drive-prefix") << QStringLiteral("C:\\104字段速查.md");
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

QTEST_MAIN(DocumentationStateTest)
#include "documentationstatetest.moc"
