#include "servertrafficbuffer.h"

#include <QElapsedTimer>
#include <QTest>

class Iec61850TrafficBufferTest final : public QObject
{
    Q_OBJECT
private slots:
    void previewCapacityBoundsParsingWork();
    void discoveryFloodRemainsBounded();
};

void Iec61850TrafficBufferTest::previewCapacityBoundsParsingWork()
{
    using PowerComm::Iec61850::Internal::ServerTrafficBuffer;
    ServerTrafficBuffer buffer;
    buffer.setEnabled(true);
    for (int i = 0; i < ServerTrafficBuffer::MaxFrames; ++i)
        QVERIFY(buffer.recordFrame(QByteArray("kept-") + QByteArray::number(i), true));
    QVERIFY(buffer.recordFrame(QByteArrayLiteral("late-frame-must-not-replace-preview"), false));

    const auto snapshot = buffer.take();
    QCOMPARE(snapshot.frames.size(), ServerTrafficBuffer::MaxFrames);
    QCOMPARE(snapshot.omittedPreviews, quint64(1));
    QCOMPARE(snapshot.frames.constFirst().data, QByteArrayLiteral("kept-0"));
    QCOMPARE(snapshot.frames.constLast().data, QByteArrayLiteral("kept-7"));
    QCOMPARE(snapshot.sentFrames, quint64(ServerTrafficBuffer::MaxFrames));
    QCOMPARE(snapshot.receivedFrames, quint64(1));
}

void Iec61850TrafficBufferTest::discoveryFloodRemainsBounded()
{
    using PowerComm::Iec61850::Internal::ServerTrafficBuffer;
    ServerTrafficBuffer buffer;
    buffer.setEnabled(true);
    const QByteArray modelQueryLikeFrame(8192, 'x');
    QElapsedTimer elapsed;
    elapsed.start();
    for (int i = 0; i < 100000; ++i)
        buffer.recordFrame(modelQueryLikeFrame, (i % 2) == 0);
    const qint64 elapsedMs = elapsed.elapsed();
    const auto snapshot = buffer.take();

    QCOMPARE(snapshot.frames.size(), ServerTrafficBuffer::MaxFrames);
    QCOMPARE(snapshot.omittedPreviews, quint64(100000 - ServerTrafficBuffer::MaxFrames));
    QVERIFY2(elapsedMs < 1000,
             qPrintable(QStringLiteral("有界预览处理 10 万帧耗时 %1 ms").arg(elapsedMs)));
}

QTEST_GUILESS_MAIN(Iec61850TrafficBufferTest)
#include "iec61850trafficbuffertest.moc"
