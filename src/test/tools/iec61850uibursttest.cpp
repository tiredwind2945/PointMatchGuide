#include "ui/widgets/framepreviewbuffer.h"
#include "simulation/models/simu61850model.h"
#include "simulation/models/simu61850filterproxy.h"
#include "simulation/core/iec61850gisummary.h"
#include "simulation/core/simu61850pointbuilder.h"
#include "simulation/core/simucommunicationeventpolicy.h"
#include "ui/widgets/communicationeventwidget.h"

#include <QElapsedTimer>
#include <QFile>
#include <QListWidget>
#include <QPushButton>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <memory>

class Iec61850UiBurstTest final : public QObject
{
    Q_OBJECT
private slots:
    void previewBurstYieldsToUi();
    void hiddenPreviewDefersRendering();
    void previewBoundsAndLifecycle();
    void filtersAndExportsVisibleFrames();
    void communicationEventsAreTimestampedAndBounded();
    void associationStateIsImmediateAndLocal();
    void associationForegroundChangesDoNotRefilterProxy();
    void generalInterrogationBurstIsAggregated();
    void p6ReferenceLookupIsIndexed();
    void reloadAndEmptyModel();
    void doiDescriptionsUseFullDomain();
};

void Iec61850UiBurstTest::previewBurstYieldsToUi()
{
    QListWidget view;
    view.show();
    QPushButton button;
    FramePreviewBuffer preview(&view);
    QSignalSpy batches(&preview, &FramePreviewBuffer::batchDisplayed);
    QSignalSpy clicks(&button, &QPushButton::clicked);
    QElapsedTimer elapsed;
    elapsed.start();
    // 模型目录读取可产生大量非 GI 报文；可见页也必须分批让出事件循环。
    for (int i = 0; i < 10000; ++i)
        preview.enqueue(QByteArray::number(i), i % 2 == 0);
    QCOMPARE(view.count(), 0);
    QCOMPARE(preview.pendingFrameCount(), FramePreviewBuffer::MaxPendingFrames);
    QTimer::singleShot(0, &button, &QPushButton::click);
    QTRY_COMPARE(clicks.count(), 1);
    QTimer heartbeat;
    heartbeat.setInterval(10);
    connect(&heartbeat, &QTimer::timeout, &button, &QPushButton::click);
    heartbeat.start();
    QTRY_COMPARE(preview.pendingFrameCount(), 0);
    heartbeat.stop();
    QVERIFY(clicks.count() > batches.count()); // 刷新期间仍持续处理界面事件，而非只在首批前响应。
    QCOMPARE(batches.count(), (FramePreviewBuffer::MaxPendingFrames
                              + FramePreviewBuffer::FramesPerBatch - 1)
                                 / FramePreviewBuffer::FramesPerBatch);
    QCOMPARE(batches.first().at(1).toULongLong(), quint64(9500));
    for (const auto &batch : batches)
        QVERIFY(batch.at(0).toInt() <= FramePreviewBuffer::FramesPerBatch);
    QVERIFY(view.count() <= SimuCommunicationEventPolicy::kMaxRawFrameRows);
    QVERIFY(view.item(view.count() - 1)->text().contains(QStringLiteral("39 39 39 39")));
    qInfo() << "10000 preview frames drained in" << elapsed.elapsed()
            << "ms; UI click delivered; batches:" << batches.count();
}

void Iec61850UiBurstTest::hiddenPreviewDefersRendering()
{
    QListWidget view;
    FramePreviewBuffer preview(&view);
    QSignalSpy batches(&preview, &FramePreviewBuffer::batchDisplayed);
    for (int i = 0; i < FramePreviewBuffer::MaxPendingFrames + 20; ++i)
        preview.enqueue(QByteArray::number(i), true);

    QTest::qWait(FramePreviewBuffer::RefreshIntervalMs + 30);
    QCOMPARE(view.count(), 0);
    QCOMPARE(preview.pendingFrameCount(), FramePreviewBuffer::MaxPendingFrames);
    QCOMPARE(batches.count(), 0);

    view.show();
    QTRY_COMPARE(preview.pendingFrameCount(), 0);
    QVERIFY(!batches.isEmpty());
    QCOMPARE(batches.first().at(1).toULongLong(), quint64(20));
}

void Iec61850UiBurstTest::previewBoundsAndLifecycle()
{
    QListWidget view;
    view.show();
    FramePreviewBuffer preview(&view);
    QSignalSpy batches(&preview, &FramePreviewBuffer::batchDisplayed);
    preview.enqueue({}, true);
    QCOMPARE(preview.pendingFrameCount(), 0);
    // 单帧尺寸也有界；待显示队列不能保留完整的大 QByteArray。
    preview.enqueue(QByteArray(1024 * 1024, '\x5a'), true);
    preview.enqueue(QByteArray::fromHex("0102"), false);
    QTRY_COMPARE(preview.pendingFrameCount(), 0);
    QCOMPARE(view.count(), 2);
    QVERIFY(view.item(0)->text().contains(QStringLiteral("1048576")));
    QVERIFY(view.item(0)->text().size() < FramePreviewBuffer::MaxPreviewBytes * 3 + 150);
    QVERIFY(view.item(1)->text().contains(QStringLiteral("RX  01 02")));
    QVERIFY(view.item(0)->foreground() != view.item(1)->foreground());
    // 生产线程已裁剪的帧仍需保留原长度和到达时间，不能伪装成完整的短报文。
    const QDateTime observed(QDate(2026, 8, 31), QTime(12, 34, 56, 123));
    preview.enqueue(QByteArray::fromHex("aabb"), true, 65536, observed,
                    QStringLiteral("总召"));
    QTRY_COMPARE(preview.pendingFrameCount(), 0);
    QVERIFY(view.item(2)->text().contains(QStringLiteral("65536")));
    QVERIFY(view.item(2)->text().startsWith(QStringLiteral("总召：[12:34:56.123]")));
    const int previousBatches = batches.count();
    preview.enqueue("old service", true);
    preview.discardPending();
    QTest::qWait(FramePreviewBuffer::RefreshIntervalMs + 30);
    QCOMPARE(batches.count(), previousBatches);
    preview.enqueue("new service", true);
    QTRY_COMPARE(batches.count(), previousBatches + 1);

    auto destroyedView = std::make_unique<QListWidget>();
    destroyedView->show();
    FramePreviewBuffer orphan(destroyedView.get());
    orphan.enqueue("frame", true);
    destroyedView.reset();
    QTRY_COMPARE(orphan.pendingFrameCount(), 0);
    orphan.enqueue("ignored", false);
    QCOMPARE(orphan.pendingFrameCount(), 0);
}

void Iec61850UiBurstTest::filtersAndExportsVisibleFrames()
{
    QListWidget view;
    view.show();
    FramePreviewBuffer preview(&view);
    preview.enqueue(QByteArray::fromHex("0102"), true, 0,
                    QDateTime(QDate(2026, 9, 1), QTime(12, 0, 0, 1)),
                    QStringLiteral("总召"));
    preview.enqueue(QByteArray::fromHex("aabb"), true, 0,
                    QDateTime(QDate(2026, 9, 1), QTime(12, 0, 0, 2)),
                    QStringLiteral("变位"));
    QTRY_COMPARE(preview.pendingFrameCount(), 0);
    QCOMPARE(preview.visibleFrameCount(), 2);

    preview.setFunctionFilter(QStringLiteral("总召"));
    QCOMPARE(preview.functionFilter(), QStringLiteral("总召"));
    QCOMPARE(preview.visibleFrameCount(), 1);
    QVERIFY(!view.item(0)->isHidden());
    QVERIFY(view.item(1)->isHidden());
    // 当前筛选持续作用于新到报文，不能只过滤菜单打开前已有的行。
    preview.enqueue(QByteArray::fromHex("ccdd"), false, 0,
                    QDateTime(QDate(2026, 9, 1), QTime(12, 0, 0, 3)),
                    QStringLiteral("变位"));
    QTRY_COMPARE(preview.pendingFrameCount(), 0);
    QCOMPARE(preview.visibleFrameCount(), 1);
    QVERIFY(view.item(2)->isHidden());

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("筛选报文.txt"));
    QString error;
    QVERIFY2(preview.exportCurrentFrames(path, &error), qPrintable(error));

    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QString exported = QString::fromUtf8(file.readAll());
    exported.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    QCOMPARE(exported, QStringLiteral("总召：[12:00:00.001] TX  01 02\n"));
    preview.setFunctionFilter(QString());
    QCOMPARE(preview.visibleFrameCount(), 3);
    QVERIFY(!preview.exportCurrentFrames(QString(), &error));
    QVERIFY(!error.isEmpty());
}

void Iec61850UiBurstTest::communicationEventsAreTimestampedAndBounded()
{
    CommunicationEventWidget events;
    const QDateTime observed(QDate(2026, 9, 1), QTime(8, 9, 10));
    events.appendEvent(QStringLiteral("连接建立"), observed);
    QCOMPARE(events.item(0)->text(), QStringLiteral("[08:09:10] 连接建立"));

    events.setUpdatesEnabled(false);
    for (int i = 0; i < CommunicationEventWidget::MaxRows; ++i)
        events.appendEvent(QString::number(i), observed);
    events.setUpdatesEnabled(true);
    QCOMPARE(events.count(), CommunicationEventWidget::TrimmedRows);
    QVERIFY(events.item(events.count() - 1)->text().endsWith(
        QString::number(CommunicationEventWidget::MaxRows - 1)));
}

namespace {
QVector<IEDInfo> makeIeds(int count, int pointsPerIed)
{
    QVector<IEDInfo> ieds;
    for (int i = 0; i < count; ++i) {
        IEDInfo ied;
        ied.name = QStringLiteral("IED%1").arg(i, 3, 10, QLatin1Char('0'));
        for (int p = 0; p < pointsPerIed; ++p) {
            Point point;
            point.fc = QStringLiteral("ST");
            point.reference = ied.name + QStringLiteral("LD/GGIO1$ST$Ind%1$stVal").arg(p);
            ied.points.append(point);
        }
        ieds.append(ied);
    }
    return ieds;
}

class CountingSimu61850FilterProxy final : public Simu61850FilterProxy
{
public:
    using Simu61850FilterProxy::Simu61850FilterProxy;

    int evaluationCount() const { return m_evaluationCount; }
    void resetEvaluationCount() { m_evaluationCount = 0; }

protected:
    bool filterAcceptsRow(int sourceRow,
                          const QModelIndex &sourceParent) const override
    {
        ++m_evaluationCount;
        return Simu61850FilterProxy::filterAcceptsRow(sourceRow, sourceParent);
    }

private:
    mutable int m_evaluationCount = 0;
};
}

void Iec61850UiBurstTest::associationStateIsImmediateAndLocal()
{
    Simu61850Model model;
    const auto ieds = makeIeds(100, 1000);
    model.loadPoints(buildSimu61850Points(ieds));
    // 与 Controller 的 populateIedTree / 服务未启动阶段一致，先建立离线基线。
    model.setIedRunningStates(false, {});
    QSignalSpy changes(&model, &QAbstractItemModel::dataChanged);
    QSignalSpy writes(&model, &Simu61850Model::pointChanged);
    QElapsedTimer elapsed;
    elapsed.start();
    // 两台远动机各连接 100 个 IED；第二条 Association 不应重复刷新点表。
    for (const auto &ied : ieds) {
        model.setIedRunningState(ied.name, true);
        model.setIedRunningState(ied.name, true);
    }
    QCOMPARE(changes.count(), 100);
    QCOMPARE(writes.count(), 0); // 接入只改状态，不能误触发数据转发。
    QVERIFY(model.pointAt(0).running);
    QVERIFY(model.pointAt(99999).running);
    for (const auto &change : changes) {
        const auto first = qvariant_cast<QModelIndex>(change.at(0));
        const auto last = qvariant_cast<QModelIndex>(change.at(1));
        QCOMPARE(last.row() - first.row() + 1, 1000);
        QCOMPARE(qvariant_cast<QVector<int>>(change.at(2)), QVector<int>{Qt::ForegroundRole});
    }
    model.setIedRunningState(ieds.at(1).name, false);
    QVERIFY(!model.pointAt(1000).running); // 不等待界面刷新定时器，即时影响点操作准入。
    QVERIFY(model.pointAt(0).running);
    QVERIFY(model.pointAt(2000).running);
    const int previousChanges = changes.count();
    model.setIedRunningState(QStringLiteral("missing"), true);
    QCOMPARE(changes.count(), previousChanges);
    qInfo() << "200 associations / 100000 points updated in" << elapsed.elapsed() << "ms";
    model.setIedRunningStates(false, {});
    for (const auto &point : model.points())
        QVERIFY(!point.running);
}

void Iec61850UiBurstTest::associationForegroundChangesDoNotRefilterProxy()
{
    Simu61850Model model;
    const auto ieds = makeIeds(170, 100);
    model.loadPoints(buildSimu61850Points(ieds));
    model.setIedRunningStates(false, {});

    CountingSimu61850FilterProxy proxy;
    proxy.setSourceModel(&model);
    QCOMPARE(proxy.rowCount(), 17000);
    // 连接只改变 ForegroundRole。代理不得因此对 1.7 万行反复执行过滤，
    // 否则 170 个 IED 同时建连会在 GUI 线程形成平方级工作量。
    QVERIFY(!proxy.dynamicSortFilter());
    proxy.resetEvaluationCount();
    for (const auto &ied : ieds)
        model.setIedRunningState(ied.name, true);
    QCOMPARE(proxy.evaluationCount(), 0);
    QCOMPARE(proxy.rowCount(), 17000);
}

void Iec61850UiBurstTest::generalInterrogationBurstIsAggregated()
{
    Iec61850GiSummaryAccumulator accumulator;
    // 仓库内 176 IED 样本包含 1478 个 ReportControl，模拟一次全量总召。
    for (int rcb = 0; rcb < 1478; ++rcb) {
        accumulator.recordStarted(64);
        accumulator.recordFinished(2, 64, 10 + (rcb % 7));
    }
    const Iec61850GiSummary summary = accumulator.take();
    QCOMPARE(summary.startedReports, quint64(1478));
    QCOMPARE(summary.completedReports, quint64(1478));
    QCOMPARE(summary.startedItems, quint64(1478 * 64));
    QCOMPARE(summary.completedItems, quint64(1478 * 64));
    QCOMPARE(summary.segments, quint64(1478 * 2));
    QCOMPARE(summary.maximumElapsedMs, qint64(16));
    QVERIFY(accumulator.take().isEmpty());
}

void Iec61850UiBurstTest::p6ReferenceLookupIsIndexed()
{
    Simu61850Model model;
    model.loadPoints(buildSimu61850Points(makeIeds(100, 1000)));
    const QString target = QStringLiteral("IED099LD/GGIO1$ST$Ind999$stVal");
    const int expectedRow = model.findRowByRef(target);
    QVERIFY(expectedRow >= 0);
    QCOMPARE(model.findRowByP6Ref(target), expectedRow);
    const QString strippedTarget = target.mid(QStringLiteral("IED099").size());
    const int firstAmbiguousRow = model.findRowByIedRef(
        QStringLiteral("IED000"), QStringLiteral("IED000") + strippedTarget);
    // 不含 IED 的旧兼容引用存在歧义时，保持原线性查找的“排序后首行”语义。
    QCOMPARE(model.findRowByP6Ref(strippedTarget), firstAmbiguousRow);
    QCOMPARE(model.findRowByIedRef(QStringLiteral("IED099"), target), expectedRow);

    // 持续 MMS Write 不能为每个事件扫描 10 万行。宽松上限只用于区分哈希索引
    // 与原来的 O(N) 全表查找，不约束不同构建机的微小时间差。
    QElapsedTimer elapsed;
    elapsed.start();
    for (int i = 0; i < 50000; ++i)
        QCOMPARE(model.findRowByP6Ref(target), expectedRow);
    QVERIFY2(elapsed.elapsed() < 3000, qPrintable(
        QStringLiteral("50000 indexed P6 lookups took %1 ms").arg(elapsed.elapsed())));

    QVector<Simu61850Point> compatibilityPoints;
    Simu61850Point control;
    control.iedName = QStringLiteral("IED1");
    control.reference = QStringLiteral("IED1LD/CSWI1$CO$Pos$");
    compatibilityPoints.append(control);
    Simu61850Point measured;
    measured.iedName = QStringLiteral("IED1");
    measured.reference = QStringLiteral("IED1LD/MMXU1$MX$A$stVal");
    compatibilityPoints.append(measured);
    model.loadPoints(compatibilityPoints);
    QVERIFY(model.findRowByP6Ref(QStringLiteral("IED1LD/CSWI1$CO$Pos$Oper")) >= 0);
    QVERIFY(model.findRowByP6Ref(QStringLiteral("IED1LD/MMXU1$MX$A$cVal$mag$f")) >= 0);

    QVector<Simu61850Point> normalizedPoints;
    Simu61850Point normalizedFirst;
    normalizedFirst.reference = QStringLiteral("IED1LD/GGIO1$ST$Ind$q$stVal");
    normalizedPoints.append(normalizedFirst);
    Simu61850Point exactLater;
    exactLater.reference = QStringLiteral("IED1LD/GGIO1$ST$Ind.q$stVal");
    normalizedPoints.append(exactLater);
    model.loadPoints(normalizedPoints);
    // 点号/$ 两种兼容写法同时存在时，继续保持旧线性查找的首行语义。
    QCOMPARE(model.findRowByP6Ref(exactLater.reference), 0);
}

void Iec61850UiBurstTest::reloadAndEmptyModel()
{
    Simu61850Model model;
    model.setIedRunningState(QString(), true);
    model.loadPoints(buildSimu61850Points(makeIeds(2, 1)));
    model.setIedRunningStates(false, {});
    model.setIedRunningState(QStringLiteral("IED000"), true);
    // 重载新增同 IED 的点后，断开必须同时更新旧点和新点。
    model.loadPoints(buildSimu61850Points(makeIeds(2, 2)));
    model.setIedRunningState(QStringLiteral("IED000"), false);
    QVERIFY(!model.pointAt(0).running);
    QVERIFY(!model.pointAt(1).running);
    model.setIedRunningState(QStringLiteral("IED000"), true);
    QVERIFY(model.pointAt(0).running);
    QVERIFY(model.pointAt(1).running);
    QVERIFY(!model.pointAt(2).running);
    model.clear();
    model.setIedRunningState(QStringLiteral("IED000"), true);
    QCOMPARE(model.pointCount(), 0);
    model.loadPoints(buildSimu61850Points(makeIeds(1, 1)));
    model.setIedRunningStates(false, {});
    QVERIFY(!model.pointAt(0).running);
}

void Iec61850UiBurstTest::doiDescriptionsUseFullDomain()
{
    Simu61850Model model;
    model.loadPoints(buildSimu61850Points(makeIeds(3, 1)));
    // 同一 LD/LN/DO 分属不同设备；未知域及旧短键不能覆盖其他设备。
    const QMap<QString, QString> descriptions{
        {"IED000LD/GGIO1.Ind0", "Alpha"}, {"IED001LD/GGIO1.Ind0", "Beta"},
        {"LD/GGIO1.Ind0", "ambiguous"}};
    model.applyDoiDescs(descriptions);
    QCOMPARE(model.pointAt(0).desc, QString("Alpha"));
    QCOMPARE(model.pointAt(1).desc, QString("Beta"));
    QVERIFY(model.pointAt(2).desc.isEmpty());
    QSignalSpy changes(&model, &QAbstractItemModel::dataChanged);
    model.applyDoiDescs(descriptions);
    QCOMPARE(changes.size(), 0); // 重复应用不产生无意义刷新。
}

QTEST_MAIN(Iec61850UiBurstTest)
#include "iec61850uibursttest.moc"
