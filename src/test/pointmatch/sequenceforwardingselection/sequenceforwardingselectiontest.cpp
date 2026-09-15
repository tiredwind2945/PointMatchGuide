#include "projectdata/pointtypes.h"
#include "pointmatch/sequenceforwarding/ui/sequenceforwardingcontroller.h"
#include "store/facade/dbmanager.h"
#include "pointmatch/common/core/pointmatchtransport.h"
#include "pointmatch/common/core/projectmode.h"
#include "pointmatch/common/ui/pointmatchstatus.h"
#include "projectdata/import/projectmanager.h"
#include "pointmatch/sequenceforwarding/core/sequenceforwardingengine.h"
#include "projectdata/import/rcdimportworker.h"
#include "ui/widgets/filterheaderview.h"
#include "ui_mainwindow.h"
#include <QFile>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QSignalSpy>
#include <QScopeGuard>
#include <QSizePolicy>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QVBoxLayout>
#include <memory>
#include <utility>

namespace {
constexpr int Select = 0, MasterPointNo = 1, MasterName = 2, Manual = 5, RcdReference = 6,
              Child = 7, Reference = 8, Status = 11, SentValue = 12, Reason = 13,
              FinishedAt = 14;
constexpr int ExecutableRole = Qt::UserRole + 1;

template<typename Widget> Widget *ownedWidget(QWidget &owner)
{
    // Qt 父对象管理这些测试控件；不构造 MainWindow 或任何网络模块。
    return std::make_unique<Widget>(&owner).release();
}

class RecordingTransport final : public PointMatchTransport
{
public:
    bool is104Connected() const override { return false; }
    int commonAddress() const override { return 1; }
    bool is61850ServerRunning() const override { return serverRunning; }
    int clientCount() const override { return reportReceiverReady ? 1 : 0; }
    bool hasRequiredReportReceivers() const override { return reportReceiverReady; }
    bool is61850PointReady(const QString &, int) const override { return pointReady; }
    bool is61850PointChannelReady(const QString &, int) const override
    { return reportReceiverReady && pointReady; }
    bool isAsyncPointReady(const QString &, int) const override { return pointReady; }
    PointMatchReadiness asyncPointReadiness(const QString &, int) const override
    {
        if (!serverRunning)
            return PointMatchReadiness::ServerStopped;
        if (!reportReceiverReady)
            return PointMatchReadiness::ClientDisconnected;
        return pointReady ? PointMatchReadiness::Ready : pointReadinessFailure;
    }
    bool readYXValue(const QString &, bool &value) const override
    {
        value = yxValue;
        return yxReadable;
    }
    bool simulateYX(const QString &, bool, quint8, const QDateTime &) override { return true; }
    bool simulateYC(const QString &, double, quint8, const QDateTime &) override { return true; }
    quint64 requestUpdate(const QString &reference, int pointType, const QVariant &value,
                          const QDateTime &) override
    {
        lastReference = reference;
        lastPointType = pointType;
        updateValues.append(value);
        const quint64 requestId = ++nextRequestId;
        if (completeUpdates) {
            QTimer::singleShot(0, this, [this, requestId] {
                if (completionResult == PointMatchTransport::UpdateResult::Updated
                    && lastPointType == PointType::YX && !updateValues.isEmpty()) {
                    yxValue = updateValues.constLast().toBool();
                }
                emit updateFinished(requestId, completionResult);
            });
        }
        return requestId;
    }
    bool sendRemoteControl(int, bool) override { return true; }
    bool sendSetpoint(int, double) override { return true; }

    QString lastReference;
    int lastPointType = PointType::Unknown;
    QVector<QVariant> updateValues;
    quint64 nextRequestId = 0;
    bool serverRunning = true;
    bool reportReceiverReady = true;
    bool pointReady = true;
    PointMatchReadiness pointReadinessFailure = PointMatchReadiness::IedDisconnected;
    bool yxReadable = true;
    bool yxValue = false;
    bool completeUpdates = false;
    PointMatchTransport::UpdateResult completionResult =
        PointMatchTransport::UpdateResult::Updated;
};

struct Page {
    QWidget owner;
    Ui::MainWindow ui{};
    std::unique_ptr<SequenceForwardingController> controller;
    explicit Page(SequenceForwardingEngine *engine = nullptr,
                  SequenceForwardingController::ManualSessionConfirmation confirmation = {})
    {
#define CONTROL(name, type) ui.name = ownedWidget<type>(owner)
        CONTROL(tbw_sequence_forwarding_yx, QTableWidget);
        CONTROL(tbw_sequence_forwarding_yc, QTableWidget);
        CONTROL(btn_sequence_forwarding_yx_start, QPushButton);
        CONTROL(btn_sequence_forwarding_yx_pause, QPushButton);
        CONTROL(btn_sequence_forwarding_yx_stop, QPushButton);
        CONTROL(btn_sequence_forwarding_yc_start, QPushButton);
        CONTROL(btn_sequence_forwarding_yc_pause, QPushButton);
        CONTROL(btn_sequence_forwarding_yc_stop, QPushButton);
        CONTROL(btn_sequence_forwarding_manual_session, QPushButton);
        CONTROL(chk_sequence_forwarding_yx_failures_only, QCheckBox);
        CONTROL(chk_sequence_forwarding_yc_failures_only, QCheckBox);
        CONTROL(dsb_sequence_forwarding_yc_offset, QDoubleSpinBox);
        CONTROL(spb_sequence_forwarding_interval, QSpinBox);
        CONTROL(spb_sequence_forwarding_retry, QSpinBox);
        CONTROL(spb_sequence_forwarding_yc_interval, QSpinBox);
        CONTROL(spb_sequence_forwarding_yc_retry, QSpinBox);
        CONTROL(rdo_sequence_forwarding_automatic, QRadioButton);
        CONTROL(rdo_sequence_forwarding_manual, QRadioButton);
        CONTROL(lbl_sequence_forwarding_interval, QLabel);
        CONTROL(lbl_sequence_forwarding_retry, QLabel);
        CONTROL(frm_pointmatch_status, QFrame);
        CONTROL(lbl_pointmatch_status_level, QLabel);
        CONTROL(lbl_pointmatch_status_source, QLabel);
        CONTROL(lbl_pointmatch_status_summary, QLabel);
        CONTROL(lbl_pointmatch_status_detail, QLabel);
        CONTROL(lbl_pointmatch_status_time, QLabel);
        CONTROL(lbl_sequence_forwarding_yx_rule, QLabel);
        CONTROL(lbl_sequence_forwarding_yc_interval, QLabel);
        CONTROL(lbl_sequence_forwarding_yc_retry, QLabel);
        CONTROL(lbl_sequence_forwarding_yc_offset, QLabel);
        CONTROL(lbl_sequence_forwarding_yx_total, QLabel);
        CONTROL(lbl_sequence_forwarding_yx_executable, QLabel);
        CONTROL(lbl_sequence_forwarding_yx_unmapped, QLabel);
        CONTROL(lbl_sequence_forwarding_yx_succeeded, QLabel);
        CONTROL(lbl_sequence_forwarding_yx_failed, QLabel);
        CONTROL(lbl_sequence_forwarding_yc_total, QLabel);
        CONTROL(lbl_sequence_forwarding_yc_executable, QLabel);
        CONTROL(lbl_sequence_forwarding_yc_unmapped, QLabel);
        CONTROL(lbl_sequence_forwarding_yc_succeeded, QLabel);
        CONTROL(lbl_sequence_forwarding_yc_failed, QLabel);
#undef CONTROL
        ui.rdo_sequence_forwarding_automatic->setChecked(true);
        SequenceForwardingView view;
#define BIND(name) view.name = ui.name
        BIND(tbw_sequence_forwarding_yx);
        BIND(tbw_sequence_forwarding_yc);
        BIND(btn_sequence_forwarding_yx_start);
        BIND(btn_sequence_forwarding_yx_pause);
        BIND(btn_sequence_forwarding_yx_stop);
        BIND(btn_sequence_forwarding_yc_start);
        BIND(btn_sequence_forwarding_yc_pause);
        BIND(btn_sequence_forwarding_yc_stop);
        BIND(btn_sequence_forwarding_manual_session);
        BIND(chk_sequence_forwarding_yx_failures_only);
        BIND(chk_sequence_forwarding_yc_failures_only);
        BIND(dsb_sequence_forwarding_yc_offset);
        BIND(spb_sequence_forwarding_interval);
        BIND(spb_sequence_forwarding_retry);
        BIND(spb_sequence_forwarding_yc_interval);
        BIND(spb_sequence_forwarding_yc_retry);
        BIND(rdo_sequence_forwarding_automatic);
        BIND(rdo_sequence_forwarding_manual);
        BIND(lbl_sequence_forwarding_interval);
        BIND(lbl_sequence_forwarding_retry);
        view.operationStatus = {
            ui.frm_pointmatch_status, ui.lbl_pointmatch_status_level,
            ui.lbl_pointmatch_status_source, ui.lbl_pointmatch_status_summary,
            ui.lbl_pointmatch_status_detail, ui.lbl_pointmatch_status_time};
        BIND(lbl_sequence_forwarding_yx_rule);
        BIND(lbl_sequence_forwarding_yc_interval);
        BIND(lbl_sequence_forwarding_yc_retry);
        BIND(lbl_sequence_forwarding_yc_offset);
        BIND(lbl_sequence_forwarding_yx_total);
        BIND(lbl_sequence_forwarding_yx_executable);
        BIND(lbl_sequence_forwarding_yx_unmapped);
        BIND(lbl_sequence_forwarding_yx_succeeded);
        BIND(lbl_sequence_forwarding_yx_failed);
        BIND(lbl_sequence_forwarding_yc_total);
        BIND(lbl_sequence_forwarding_yc_executable);
        BIND(lbl_sequence_forwarding_yc_unmapped);
        BIND(lbl_sequence_forwarding_yc_succeeded);
        BIND(lbl_sequence_forwarding_yc_failed);
#undef BIND
        PointMatchStatus::activate(
            view.operationStatus, QLatin1String(ProjectMode::kSequenceForwarding),
            QStringLiteral("顺序转发"), QStringLiteral("等待操作"), QStringLiteral("测试状态栏"));
        controller = std::make_unique<SequenceForwardingController>(
            view, engine, std::move(confirmation));
        controller->init();
        controller->reloadTaskTables();
    }
    QTableWidget *table(int type) const
    {
        return type == PointType::YX ? ui.tbw_sequence_forwarding_yx : ui.tbw_sequence_forwarding_yc;
    }
    void settleInitialLayout()
    {
        // 测量交互前先消费首次建表的布局事件，避免把初始化延迟误算成一次选择。
        QTest::qWait(100);
    }
    void startManualSession()
    {
        ui.rdo_sequence_forwarding_manual->setChecked(true);
        ui.btn_sequence_forwarding_manual_session->click();
        QCOMPARE(ui.btn_sequence_forwarding_manual_session->text(),
                 QStringLiteral("结束转发并生成报告"));
    }
    QString statusText() const
    {
        return PointMatchStatus::fullText(operationStatus());
    }
    PointMatchStatusView operationStatus() const
    {
        return {
            ui.frm_pointmatch_status, ui.lbl_pointmatch_status_level,
            ui.lbl_pointmatch_status_source, ui.lbl_pointmatch_status_summary,
            ui.lbl_pointmatch_status_detail, ui.lbl_pointmatch_status_time};
    }
};

QString reference(int row, int child)
{
    return QStringLiteral("IEDLD/GGIO1$ST$Ind%1$stVal").arg(row * 10 + child);
}

bool seed(int type, int count, int referenceBase = 0)
{
    auto &db = DBManager::instance();
    const int project = db.currentProjectId();
    const int ied = db.saveIED("IED", {}, {}, {}, {});
    if (ied <= 0 || !db.projectDb().transaction())
        return false;
    bool ok = true;
    for (int row = 0; row < count && ok; ++row) {
        const int rcd = db.saveRcdPoint(project, row + 1, row + 1, type,
            QStringLiteral("merged %1").arg(row), {}, {}, QStringLiteral("DST%1").arg(row), 0, true, {});
        // 产品表格以主站点限定可见行；测试数据必须同时建立主站到 RCD 的关联。
        const int master = db.saveMasterPoint(project, row + 1,
            QStringLiteral("master %1").arg(row), {}, type, row + 1, 1);
        int firstScd = 0;
        for (int child = 0; child < 2; ++child) {
            const int scd = db.saveScdPoint(project, ied, "point", {}, type,
                type == PointType::YX ? "ST" : "MX", "LD", "GGIO", "1", "Ind", "stVal",
                reference(row + referenceBase, child), "IED");
            if (child == 0)
                firstScd = scd;
            ok &= scd > 0 && db.saveRcdMergedMember(project, rcd, child + 1,
                                                     reference(row + referenceBase, child), child == 0) > 0;
        }
        ok &= rcd > 0 && master > 0
            && db.savePointMapping(project, firstScd, rcd, master, 0, 1.0, "AUTO") > 0;
        if (row == 0)
            ok &= db.saveRcdMergedMember(project, rcd, 3, "missing", false) > 0;
    }
    if (ok)
        return db.projectDb().commit();
    db.projectDb().rollback();
    return false;
}
}

class SequenceForwardingSelectionTest final : public QObject
{
    Q_OBJECT
private slots:
    void init();
    void cleanup();
    void selectionDoesNotRebuildTable_data();
    void selectionDoesNotRebuildTable();
    void openingPopupWithoutSelection_data();
    void openingPopupWithoutSelection();
    void missingChildAndFailedSave();
    void programmaticIndexChangeDoesNotSave();
    void childSelectionDuringRun_data();
    void childSelectionDuringRun();
    void typeMismatchPreservesFiltersAndManualValue();
    void sharedStatusIgnoresInactiveSource();
    void longSharedStatusDoesNotExpandPage();
    void globalTransferModeAppliesToBothTables();
    void loadedTransferModeRefreshesGuidance();
    void transferModeControlsLockDuringActiveRun();
    void newRunClearsPreviousLocalResults_data();
    void newRunClearsPreviousLocalResults();
    void manualSessionClearsHiddenFilters();
    void manualDisconnectCancelsCurrentDispatch();
    void unavailableDoubleClickKeepsTableInteractive();
    void automaticStartSkipsDisconnectedTargets();
    void resumeBeforeChannelRecoveryShowsReason();
    void completedRunWithFailuresIsClearlyReported();
    void nonSelectableChildUsesPlainCell();
    void referenceColumnsAreHiddenByDefault();
    void masterPointNumberRemovesSavedImportOffset_data();
    void masterPointNumberRemovesSavedImportOffset();
    void doubleClickNeedsStartedManualSession();
    void doubleClickRequiresCommunicationReady_data();
    void doubleClickRequiresCommunicationReady();
    void doubleClickYxUsesInverseValue_data();
    void doubleClickYxUsesInverseValue();
    void unreadableYxDoubleClickIsSilent();
    void failedYxDoubleClickRetriesModelInverse();
    void completionDoesNotOpenDialog();
    void doubleClickYcUsesDefaultAndAdvances();
    void failedDoubleClickYcKeepsCurrentValue();
    void successfulValuesAccumulateAcceptance_data();
    void successfulValuesAccumulateAcceptance();
    void incompleteManualSessionPromptsBeforeReport();
    void childSignalNames_data();
    void childSignalNames();
    void duplicateChildNamesStayDistinct();
    void importedRcdNames();
    void outdatedRcdSchemaIsReported();
    void rcdWriteErrorIsReportedAndRolledBack();
    void fieldProjectSelection();
private:
    std::unique_ptr<QTemporaryDir> m_directory;
};

void SequenceForwardingSelectionTest::init()
{
    m_directory = std::make_unique<QTemporaryDir>();
    QVERIFY(m_directory->isValid());
    const QString fixture = qEnvironmentVariable("PMG_SEQUENCE_PROJECT_COPY");
    if (QByteArray(QTest::currentTestFunction()) == "fieldProjectSelection" && !fixture.isEmpty()
        && qEnvironmentVariableIsEmpty("PMG_SEQUENCE_RCD_SOURCE")) {
        // 只打开一次性副本，不能让 Controller 的保存操作写入用户正在使用的工程。
        QVERIFY(QFile::copy(fixture, m_directory->filePath("project.db")));
    } else {
        QFile file(m_directory->filePath("project.db"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
    }
    QVERIFY(DBManager::instance().openProject(m_directory->path()));
    QVERIFY(DBManager::instance().ensureProject("selection test", {}, "sequence_forwarding") > 0);
}

void SequenceForwardingSelectionTest::cleanup()
{
    DBManager::instance().closeProject();
    m_directory.reset();
}

void SequenceForwardingSelectionTest::selectionDoesNotRebuildTable_data()
{
    QTest::addColumn<int>("type");
    QTest::newRow("YX") << int(PointType::YX);
    QTest::newRow("YC") << int(PointType::YC);
}

void SequenceForwardingSelectionTest::openingPopupWithoutSelection_data()
{
    QTest::addColumn<int>("type");
    QTest::addColumn<bool>("applicationStyle");
    QTest::newRow("YX-default") << int(PointType::YX) << false;
    QTest::newRow("YC-default") << int(PointType::YC) << false;
    QTest::newRow("YX-app-style") << int(PointType::YX) << true;
    QTest::newRow("YC-app-style") << int(PointType::YC) << true;
}

void SequenceForwardingSelectionTest::openingPopupWithoutSelection()
{
    QFETCH(int, type);
    QFETCH(bool, applicationStyle);
    const QString previousStyle = qApp->styleSheet();
    const auto restoreStyle = qScopeGuard([&] { qApp->setStyleSheet(previousStyle); });
    if (applicationStyle) {
        QFile style(QFINDTESTDATA("../../../resources/qss/qss.qss"));
        QVERIFY(style.open(QIODevice::ReadOnly));
        qApp->setStyleSheet(QLatin1String(style.readAll()));
    }
    QVERIFY(seed(type, 1500));
    Page page;
    auto *table = page.table(type);
    // 只展示目标任务表；其余 Controller 必需控件保留但隐藏，不加载整个主程序。
    for (auto *widget : page.owner.findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly))
        widget->hide();
    page.owner.resize(1200, 420);
    table->setGeometry(0, 0, 1200, 420);
    table->show();
    page.owner.show();
    QVERIFY(QTest::qWaitForWindowExposed(&page.owner));
    page.owner.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&page.owner));
    table->scrollToItem(table->item(0, Child));
    QTest::qWait(50);
    auto *combo = qobject_cast<QComboBox *>(table->cellWidget(0, Child));
    QVERIFY(combo && combo->isVisible() && combo->isEnabled());
    QSignalSpy selectionChanges(combo, QOverload<int>::of(&QComboBox::currentIndexChanged));
    QSignalSpy removed(table->model(), &QAbstractItemModel::rowsRemoved);
    QElapsedTimer elapsed;
    elapsed.start();
    qint64 previous = 0, longestGap = 0;
    int heartbeats = 0;
    QTimer heartbeat;
    connect(&heartbeat, &QTimer::timeout, &page.owner, [&] {
        const qint64 now = elapsed.elapsed();
        longestGap = qMax(longestGap, now - previous);
        previous = now;
        ++heartbeats;
    });
    heartbeat.start(20);
    // 单独测展开入口和停留过程，不把合成鼠标点击的焦点切换混入本用例。
    combo->showPopup();
    qInfo() << "popup state: count=" << combo->count() << "enabled=" << combo->isEnabled()
            << "view hidden=" << combo->view()->isHidden()
            << "popup visible=" << combo->view()->window()->isVisible()
            << "active popup=" << QApplication::activePopupWidget();
    // Windows 弹出动画可能先显示过渡窗口；等待真实 popup 可见，但保留心跳计时。
    QTRY_VERIFY(combo->view()->isVisible());
    QTest::qWait(1800);
    longestGap = qMax(longestGap, elapsed.elapsed() - previous);
    combo->hidePopup();
    heartbeat.stop();
    qInfo() << "popup only, type=" << type << "selection changes=" << selectionChanges.count()
            << "removed=" << removed.count() << "heartbeat=" << heartbeats
            << "max UI gap(ms)=" << longestGap;
    QCOMPARE(selectionChanges.count(), 0);
    QCOMPARE(removed.count(), 0);
    QVERIFY(heartbeats > 40);
    QVERIFY2(longestGap < 500, "Opening the popup must not stall the UI for half a second");
}

void SequenceForwardingSelectionTest::selectionDoesNotRebuildTable()
{
    QFETCH(int, type);
    QVERIFY(seed(type, 1500));
    Page page;
    auto *table = page.table(type);
    QCOMPARE(table->rowCount(), 1500);
    auto *combo = qobject_cast<QComboBox *>(table->cellWidget(0, Child));
    QVERIFY(combo && combo->isEnabled());
    const QString untouchedNextValue = table->item(1, Manual)->text();
    table->item(1, Select)->setCheckState(Qt::Unchecked);
    table->item(1, Status)->setText(QStringLiteral("失败"));
    table->item(1, Reason)->setText(QStringLiteral("unrelated result"));
    page.settleInitialLayout();
    QSignalSpy removed(table->model(), &QAbstractItemModel::rowsRemoved);
    QSignalSpy inserted(table->model(), &QAbstractItemModel::rowsInserted);
    QElapsedTimer elapsed;
    elapsed.start();
    // 真实键盘确认事件进入组合框，再走实际 Controller/Store。
    QTest::keyClick(combo, Qt::Key_Down);
    const qint64 handlerElapsed = elapsed.elapsed();
    qint64 eventDelay = -1;
    QTimer::singleShot(0, &page.owner, [&] { eventDelay = elapsed.elapsed(); });
    QTRY_VERIFY(eventDelay >= 0);
    qInfo() << "selection on" << table->rowCount() << "rows: UI turn delay(ms)="
            << eventDelay << "handler(ms)=" << handlerElapsed
            << "removed batches=" << removed.count() << "inserted=" << inserted.count();
    QCOMPARE(table->item(0, Reference)->text(), reference(0, 1));
    QCOMPARE(removed.count(), 0);
    QCOMPARE(inserted.count(), 0);
    QVERIFY(!table->cellWidget(1, Manual));
    QCOMPARE(table->item(1, Manual)->text(), untouchedNextValue);
    QCOMPARE(table->item(1, Select)->checkState(), Qt::Unchecked);
    QCOMPARE(table->item(1, Reason)->text(), QStringLiteral("unrelated result"));
    QVERIFY2(eventDelay < 500, "Changing one child must not occupy a UI turn for half a second");
    QCOMPARE(DBManager::instance().loadRcdPointByPointNo(
        DBManager::instance().currentProjectId(), 1).selectedMergedReference, reference(0, 1));
}

void SequenceForwardingSelectionTest::missingChildAndFailedSave()
{
    QVERIFY(seed(PointType::YX, 3));
    Page page;
    auto *table = page.table(PointType::YX);
    auto *combo = qobject_cast<QComboBox *>(table->cellWidget(0, Child));
    QVERIFY(combo);
    QTest::keyClick(combo, Qt::Key_End);
    QCoreApplication::processEvents();
    QVERIFY(!table->item(0, Select)->data(ExecutableRole).toBool());
    QCOMPARE(table->item(0, Select)->checkState(), Qt::Unchecked);
    QCOMPARE(table->item(0, Reason)->text(),
             QStringLiteral("不可执行：未建立 RCD 到 IEC 61850 点的映射"));
    QVERIFY(table->item(0, Reason)->toolTip().contains(QStringLiteral("UNMAPPED")));
    // 旧实现会销毁编辑器，所以每个阶段都从真实表格重新取控件。
    combo = qobject_cast<QComboBox *>(table->cellWidget(0, Child));
    QTest::keyClick(combo, Qt::Key_Up);
    QCoreApplication::processEvents();
    QVERIFY(table->item(0, Select)->data(ExecutableRole).toBool());
    QCOMPARE(table->item(0, Select)->checkState(), Qt::Unchecked);
    combo = qobject_cast<QComboBox *>(table->cellWidget(0, Child));
    // 注入真实 SQLite 写入错误：UI 必须恢复已持久化选项，不能显示未保存的目标。
    QSqlQuery failure(DBManager::instance().projectDb());
    QVERIFY(failure.exec("CREATE TRIGGER reject_child BEFORE UPDATE ON rcd_merged_member "
                        "BEGIN SELECT RAISE(ABORT, 'test write failure'); END"));
    QTest::keyClick(combo, Qt::Key_Home);
    QCoreApplication::processEvents();
    QCOMPARE(combo->currentIndex(), 1);
    QCOMPARE(table->item(0, Reference)->text(), reference(0, 1));
}

void SequenceForwardingSelectionTest::programmaticIndexChangeDoesNotSave()
{
    QVERIFY(seed(PointType::YX, 3));
    Page page;
    auto *table = page.table(PointType::YX);
    auto *combo = qobject_cast<QComboBox *>(table->cellWidget(0, Child));
    QVERIFY(combo);
    combo->setCurrentIndex(1); // 初始化/模型同步不是用户确认，不应保存或刷新任务。
    QCoreApplication::processEvents();
    QCOMPARE(DBManager::instance().loadRcdPointByPointNo(
        DBManager::instance().currentProjectId(), 1).selectedMergedReference, reference(0, 0));
    QCOMPARE(table->item(0, Reference)->text(), reference(0, 0));
    combo->setCurrentIndex(0);
    QTest::keyClick(combo, Qt::Key_Down);
    QCOMPARE(table->item(0, Reference)->text(), reference(0, 1));
}

void SequenceForwardingSelectionTest::childSelectionDuringRun_data()
{
    QTest::addColumn<int>("type");
    QTest::addColumn<bool>("manual");
    QTest::newRow("manual-yx") << int(PointType::YX) << true;
    QTest::newRow("manual-yc") << int(PointType::YC) << true;
    QTest::newRow("automatic-yx") << int(PointType::YX) << false;
    QTest::newRow("automatic-yc") << int(PointType::YC) << false;
}

void SequenceForwardingSelectionTest::childSelectionDuringRun()
{
    QFETCH(int, type);
    QFETCH(bool, manual);
    QVERIFY(seed(type, 1));
    RecordingTransport transport;
    transport.completeUpdates = true;
    SequenceForwardingEngine engine(&transport);
    Page page(&engine, [](const QString &) { return true; });
    auto *table = page.table(type);
    auto *combo = qobject_cast<QComboBox *>(table->cellWidget(0, Child));
    QVERIFY(combo);
    if (manual) {
        page.startManualSession();
        QVERIFY(combo->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(table, "cellDoubleClicked", Qt::DirectConnection,
                                         Q_ARG(int, 0), Q_ARG(int, MasterName)));
    } else {
        page.ui.rdo_sequence_forwarding_automatic->setChecked(true);
        (type == PointType::YX ? page.ui.btn_sequence_forwarding_yx_start
                              : page.ui.btn_sequence_forwarding_yc_start)->click();
    }
    QVERIFY(engine.isRunning());
    QVERIFY(combo->isEnabled());
    QTest::keyClick(combo, Qt::Key_Down);
    QCOMPARE(table->item(0, Reference)->text(), reference(0, 1));
    QTRY_VERIFY(!engine.isRunning());
    QCOMPARE(transport.lastReference, reference(0, 0)); // 已派发快照不被编辑改写。
    QVERIFY(combo->isEnabled());
    if (manual) {
        QVERIFY(QMetaObject::invokeMethod(table, "cellDoubleClicked", Qt::DirectConnection,
                                         Q_ARG(int, 0), Q_ARG(int, MasterName)));
        QTRY_VERIFY(!engine.isRunning());
        QCOMPARE(transport.lastReference, reference(0, 1));
        const auto run = DBManager::instance().loadLatestSequenceForwardingRun(
            DBManager::instance().currentProjectId());
        const auto results = DBManager::instance().loadSequenceForwardingResults(run.id);
        QCOMPARE(results.size(), 1);
        QCOMPARE(results.first().scdReference, reference(0, 1));
        page.ui.btn_sequence_forwarding_manual_session->click();
    }
}

void SequenceForwardingSelectionTest::typeMismatchPreservesFiltersAndManualValue()
{
    QVERIFY(seed(PointType::YC, 3));
    auto &db = DBManager::instance();
    const int project = db.currentProjectId();
    const auto rcd = db.loadRcdPointByPointNo(project, 1);
    const auto scd = db.loadScdPointByRef(project, reference(0, 0));
    QVERIFY(db.saveScdPoint(project, scd.iedId, "wrong", {}, PointType::YX, "ST",
                            "LD", "GGIO", "1", "Ind", "stVal", "wrong-type", "IED") > 0);
    QVERIFY(db.saveRcdMergedMember(project, rcd.id, 4, "wrong-type", false) > 0);
    Page page;
    auto *table = page.table(PointType::YC);
    page.ui.rdo_sequence_forwarding_manual->setChecked(true);
    auto *child = qobject_cast<QComboBox *>(table->cellWidget(0, Child));
    auto *header = qobject_cast<FilterHeaderView *>(table->horizontalHeader());
    QVERIFY(child && header);
    QVERIFY(!table->cellWidget(0, Manual));
    QCOMPARE(table->item(0, Manual)->text(), QStringLiteral("1.1"));
    QVERIFY(QMetaObject::invokeMethod(header, "filterTextChanged", Qt::DirectConnection,
        Q_ARG(int, Reference), Q_ARG(QString, reference(0, 0))));
    QVERIFY(!table->isRowHidden(0));
    QTest::keyClick(child, Qt::Key_End);
    QCOMPARE(table->item(0, Reason)->text(),
             QStringLiteral("不可执行：RCD 与 IEC 61850 点类型不一致"));
    QVERIFY(table->item(0, Reason)->toolTip().contains(QStringLiteral("TYPE_MISMATCH")));
    QVERIFY(table->isRowHidden(0));
    QCOMPARE(table->item(0, Manual)->text(), QStringLiteral("1.1"));
    QTest::keyClick(child, Qt::Key_Home);
    QVERIFY(!table->isRowHidden(0));
    QVERIFY(table->isRowHidden(1));
    QCOMPARE(table->item(0, Select)->checkState(), Qt::Unchecked);
    QCOMPARE(table->item(0, Manual)->text(), QStringLiteral("1.1"));
}

void SequenceForwardingSelectionTest::sharedStatusIgnoresInactiveSource()
{
    Page page;
    const QString before = page.statusText();
    QVERIFY(!PointMatchStatus::show(
        page.operationStatus(), QLatin1String(ProjectMode::kStationRemoteCheck),
        QStringLiteral("站内远动校核"), PointMatchStatusLevel::Error,
        QStringLiteral("非当前模式消息"), QStringLiteral("不应覆盖顺序转发状态")));
    QCOMPARE(page.statusText(), before);

    QVERIFY(PointMatchStatus::show(
        page.operationStatus(), QLatin1String(ProjectMode::kSequenceForwarding),
        QStringLiteral("顺序转发"), PointMatchStatusLevel::Warning,
        QStringLiteral("当前模式消息"), QStringLiteral("应更新共享底栏")));
    QVERIFY(page.statusText().contains(QStringLiteral("当前模式消息")));
}

void SequenceForwardingSelectionTest::longSharedStatusDoesNotExpandPage()
{
    QWidget page;
    auto *pageLayout = new QVBoxLayout(&page);
    auto *frame = new QFrame(&page);
    auto *statusLayout = new QHBoxLayout(frame);
    auto *level = new QLabel(frame);
    auto *source = new QLabel(frame);
    auto *summary = new QLabel(frame);
    auto *detail = new QLabel(frame);
    auto *time = new QLabel(frame);
    auto *messageLayout = new QVBoxLayout;
    messageLayout->addWidget(summary);
    messageLayout->addWidget(detail);
    statusLayout->addWidget(level);
    statusLayout->addWidget(source);
    statusLayout->addLayout(messageLayout);
    statusLayout->addWidget(time);
    pageLayout->addWidget(frame);

    const PointMatchStatusView view{frame, level, source, summary, detail, time};
    PointMatchStatus::activate(
        view, QLatin1String(ProjectMode::kSequenceForwarding), QStringLiteral("顺序转发 · 遥信"),
        QStringLiteral("等待操作"), QStringLiteral("短详情"));
    pageLayout->activate();
    const int shortMinimumWidth = page.minimumSizeHint().width();

    const QString longDetail = QStringLiteral(
        "目标点不可执行，已自动跳过；请检查目标 IED Client 连接、Reference 和模型状态。")
                                   .repeated(20);
    QVERIFY(PointMatchStatus::show(
        view, QLatin1String(ProjectMode::kSequenceForwarding), QStringLiteral("顺序转发 · 遥信"),
        PointMatchStatusLevel::Warning, QStringLiteral("当前点已自动跳过"), longDetail));
    statusLayout->activate();
    pageLayout->activate();

    QCOMPARE(summary->sizePolicy().horizontalPolicy(), QSizePolicy::Ignored);
    QCOMPARE(detail->sizePolicy().horizontalPolicy(), QSizePolicy::Ignored);
    QVERIFY(page.minimumSizeHint().width() <= shortMinimumWidth + 5);
    QCOMPARE(detail->text(), longDetail);
    QVERIFY(detail->toolTip().contains(longDetail));
}

void SequenceForwardingSelectionTest::globalTransferModeAppliesToBothTables()
{
    QVERIFY(seed(PointType::YX, 1));
    QVERIFY(seed(PointType::YC, 1));
    Page page;

    // 一个全局选择同时控制两张任务表，并持久化为唯一的领域配置。
    page.ui.rdo_sequence_forwarding_automatic->setChecked(true);
    page.ui.rdo_sequence_forwarding_manual->setChecked(true);
    QVERIFY(!page.ui.btn_sequence_forwarding_manual_session->isHidden());
    QCOMPARE(page.ui.btn_sequence_forwarding_manual_session->text(),
             QStringLiteral("开始手动转发"));
    QVERIFY(page.statusText().contains(QStringLiteral("手动转发待开始")));
    QVERIFY(page.statusText().contains(QStringLiteral("双击“主站点名”")));
    QVERIFY(!page.statusText().contains(QStringLiteral("开始自动转发")));
    QVERIFY(!page.table(PointType::YX)->isColumnHidden(Manual));
    QVERIFY(!page.table(PointType::YC)->isColumnHidden(Manual));
    QVERIFY(page.table(PointType::YX)->isColumnHidden(Select));
    QVERIFY(page.table(PointType::YC)->isColumnHidden(Select));
    QVERIFY(page.ui.btn_sequence_forwarding_yx_start->isHidden());
    QVERIFY(page.ui.btn_sequence_forwarding_yc_start->isHidden());
    QVERIFY(!(page.table(PointType::YX)->item(0, Select)->flags()
              & Qt::ItemIsUserCheckable));
    QVERIFY(!(page.table(PointType::YC)->item(0, Select)->flags()
              & Qt::ItemIsUserCheckable));
    QVERIFY(!page.table(PointType::YX)->cellWidget(0, Manual));
    QVERIFY(!page.table(PointType::YC)->cellWidget(0, Manual));
    QCOMPARE(DBManager::instance().loadSequenceForwardingConfig(
                 DBManager::instance().currentProjectId()).transferMode,
             SequenceForwardingTransferMode::Manual);

    page.ui.rdo_sequence_forwarding_automatic->setChecked(true);
    QVERIFY(page.ui.btn_sequence_forwarding_manual_session->isHidden());
    QVERIFY(page.table(PointType::YX)->isColumnHidden(Manual));
    QVERIFY(page.table(PointType::YC)->isColumnHidden(Manual));
    QVERIFY(!page.table(PointType::YX)->isColumnHidden(Select));
    QVERIFY(!page.table(PointType::YC)->isColumnHidden(Select));
    QVERIFY(!page.ui.btn_sequence_forwarding_yx_start->isHidden());
    QVERIFY(!page.ui.btn_sequence_forwarding_yc_start->isHidden());
    QVERIFY(page.table(PointType::YX)->item(0, Select)->flags()
            & Qt::ItemIsUserCheckable);
    QVERIFY(page.table(PointType::YC)->item(0, Select)->flags()
            & Qt::ItemIsUserCheckable);
    QVERIFY(page.statusText().contains(QStringLiteral("自动转发待开始")));
    QVERIFY(page.statusText().contains(QStringLiteral("勾选可执行点")));
    QVERIFY(page.statusText().contains(QStringLiteral("目标 IED Client 连接")));
    QVERIFY(!page.statusText().contains(QStringLiteral("请先切换到手动转发")));
    QCOMPARE(page.table(PointType::YX)->toolTip(),
             page.table(PointType::YC)->toolTip());
    QCOMPARE(DBManager::instance().loadSequenceForwardingConfig(
                 DBManager::instance().currentProjectId()).transferMode,
             SequenceForwardingTransferMode::Automatic);
}

void SequenceForwardingSelectionTest::loadedTransferModeRefreshesGuidance()
{
    QVERIFY(seed(PointType::YX, 1));
    SequenceForwardingConfig config;
    config.transferMode = SequenceForwardingTransferMode::Automatic;
    QVERIFY(DBManager::instance().saveSequenceForwardingConfig(
        DBManager::instance().currentProjectId(), config));
    Page page;
    QVERIFY(page.ui.rdo_sequence_forwarding_automatic->isChecked());
    QVERIFY(page.statusText().contains(QStringLiteral("自动转发待开始")));

    config.transferMode = SequenceForwardingTransferMode::Manual;
    QVERIFY(DBManager::instance().saveSequenceForwardingConfig(
        DBManager::instance().currentProjectId(), config));
    page.controller->reloadTaskTables();

    QVERIFY(page.ui.rdo_sequence_forwarding_manual->isChecked());
    QVERIFY(page.statusText().contains(QStringLiteral("手动转发待开始")));
    QVERIFY(!page.statusText().contains(QStringLiteral("自动转发待开始")));
}

void SequenceForwardingSelectionTest::transferModeControlsLockDuringActiveRun()
{
    QVERIFY(seed(PointType::YX, 1));
    RecordingTransport transport;
    SequenceForwardingEngine engine(&transport);
    Page page(&engine, [](const QString &) { return true; });

    // 自动任务一旦开始，手动方式和手动批次入口都必须立即失效。
    page.ui.rdo_sequence_forwarding_automatic->setChecked(true);
    QVERIFY(page.ui.btn_sequence_forwarding_yx_start->isEnabled());
    page.ui.btn_sequence_forwarding_yx_start->click();
    QVERIFY(engine.isRunning());
    QVERIFY(!page.ui.rdo_sequence_forwarding_manual->isEnabled());
    QVERIFY(!page.ui.rdo_sequence_forwarding_automatic->isEnabled());
    QVERIFY(page.ui.rdo_sequence_forwarding_manual->toolTip().contains(
        QStringLiteral("自动转发任务进行中")));
    QVERIFY(!page.ui.btn_sequence_forwarding_manual_session->isEnabled());

    engine.stop();
    QVERIFY(!engine.isRunning());
    QVERIFY(page.ui.rdo_sequence_forwarding_manual->isEnabled());
    QVERIFY(page.ui.rdo_sequence_forwarding_automatic->isEnabled());

    // 手动批次开始后，自动方式和两个 Tab 的自动开始入口都必须失效。
    page.ui.rdo_sequence_forwarding_manual->setChecked(true);
    page.ui.btn_sequence_forwarding_manual_session->click();
    QCOMPARE(page.ui.btn_sequence_forwarding_manual_session->text(),
             QStringLiteral("结束转发并生成报告"));
    QVERIFY(!page.ui.rdo_sequence_forwarding_manual->isEnabled());
    QVERIFY(!page.ui.rdo_sequence_forwarding_automatic->isEnabled());
    QVERIFY(page.ui.rdo_sequence_forwarding_automatic->toolTip().contains(
        QStringLiteral("手动转发批次进行中")));
    QVERIFY(!page.ui.btn_sequence_forwarding_yx_start->isEnabled());
    QVERIFY(!page.ui.btn_sequence_forwarding_yc_start->isEnabled());

    page.ui.btn_sequence_forwarding_manual_session->click();
    QVERIFY(page.ui.rdo_sequence_forwarding_manual->isEnabled());
    QVERIFY(page.ui.rdo_sequence_forwarding_automatic->isEnabled());
}

void SequenceForwardingSelectionTest::newRunClearsPreviousLocalResults_data()
{
    QTest::addColumn<bool>("manual");
    QTest::newRow("automatic-current-tab") << false;
    QTest::newRow("manual-both-tabs") << true;
}

void SequenceForwardingSelectionTest::newRunClearsPreviousLocalResults()
{
    QFETCH(bool, manual);
    QVERIFY(seed(PointType::YX, 1));
    QVERIFY(seed(PointType::YC, 1, 10));
    RecordingTransport transport;
    SequenceForwardingEngine engine(&transport);
    Page page(&engine, [](const QString &) { return true; });

    for (int pointType : {PointType::YX, PointType::YC}) {
        QTableWidget *table = page.table(pointType);
        table->item(0, Status)->setText(QStringLiteral("历史状态"));
        table->item(0, SentValue)->setText(QStringLiteral("历史发送值"));
        table->item(0, Reason)->setText(QStringLiteral("历史失败原因"));
        table->item(0, FinishedAt)->setText(QStringLiteral("2026-09-04 10:00:00"));
    }

    if (manual) {
        page.startManualSession();
    } else {
        page.ui.rdo_sequence_forwarding_automatic->setChecked(true);
        page.ui.btn_sequence_forwarding_yx_start->click();
        QVERIFY(engine.isRunning());
    }

    const auto verifyCleared = [&page](int pointType) {
        QTableWidget *table = page.table(pointType);
        QCOMPARE(table->item(0, Status)->text(), QStringLiteral("未执行"));
        QCOMPARE(table->item(0, SentValue)->text(), QString());
        QCOMPARE(table->item(0, Reason)->text(), QString());
        QCOMPARE(table->item(0, FinishedAt)->text(), QString());
    };
    verifyCleared(PointType::YX);
    if (manual) {
        verifyCleared(PointType::YC);
    } else {
        QCOMPARE(page.table(PointType::YC)->item(0, Status)->text(),
                 QStringLiteral("历史状态"));
    }
}

void SequenceForwardingSelectionTest::manualSessionClearsHiddenFilters()
{
    QVERIFY(seed(PointType::YX, 2));
    RecordingTransport transport;
    SequenceForwardingEngine engine(&transport);
    Page page(&engine, [](const QString &) { return true; });
    auto *table = page.table(PointType::YX);
    auto *header = qobject_cast<FilterHeaderView *>(table->horizontalHeader());
    QVERIFY(header);

    QVERIFY(QMetaObject::invokeMethod(header, "filterTextChanged", Qt::DirectConnection,
                                     Q_ARG(int, MasterName),
                                     Q_ARG(QString, QStringLiteral("不存在的点名"))));
    page.ui.chk_sequence_forwarding_yx_failures_only->setChecked(true);
    QVERIFY(table->isRowHidden(0));
    QVERIFY(table->isRowHidden(1));

    page.startManualSession();
    QVERIFY(!page.ui.chk_sequence_forwarding_yx_failures_only->isChecked());
    QVERIFY(!table->isRowHidden(0));
    QVERIFY(!table->isRowHidden(1));
    QCOMPARE(header->filterText(MasterName), QString());
    QVERIFY(header->isEnabled());

    // 手动批次快照固定后，表头过滤仍是纯显示操作，必须能继续定位点位。
    QVERIFY(QMetaObject::invokeMethod(header, "filterTextChanged", Qt::DirectConnection,
                                     Q_ARG(int, MasterName),
                                     Q_ARG(QString, QStringLiteral("master 0"))));
    QVERIFY(!table->isRowHidden(0));
    QVERIFY(table->isRowHidden(1));

    page.ui.btn_sequence_forwarding_manual_session->click();
    QCOMPARE(page.ui.btn_sequence_forwarding_manual_session->text(),
             QStringLiteral("开始手动转发"));
}

void SequenceForwardingSelectionTest::manualDisconnectCancelsCurrentDispatch()
{
    QVERIFY(seed(PointType::YX, 1));
    RecordingTransport transport;
    SequenceForwardingEngine engine(&transport);
    Page page(&engine, [](const QString &) { return true; });
    page.startManualSession();
    auto *table = page.table(PointType::YX);

    QVERIFY(QMetaObject::invokeMethod(table, "cellDoubleClicked", Qt::DirectConnection,
                                     Q_ARG(int, 0), Q_ARG(int, MasterName)));
    QVERIFY(engine.isRunning());
    transport.reportReceiverReady = false;
    transport.pointReady = false;
    emit transport.channelStateChanged();

    QTRY_VERIFY(!engine.isRunning());
    QVERIFY(!engine.isPaused());
    QVERIFY(page.ui.btn_sequence_forwarding_manual_session->isEnabled());
    QCOMPARE(page.ui.btn_sequence_forwarding_manual_session->text(),
             QStringLiteral("结束转发并生成报告"));
    QCOMPARE(transport.updateValues.size(), 0);
    QVERIFY(page.statusText().contains(
        QStringLiteral("本次发送已停止")));

    page.ui.btn_sequence_forwarding_manual_session->click();
    QCOMPARE(page.ui.btn_sequence_forwarding_manual_session->text(),
             QStringLiteral("开始手动转发"));
}

void SequenceForwardingSelectionTest::unavailableDoubleClickKeepsTableInteractive()
{
    QVERIFY(seed(PointType::YX, 1));
    auto &db = DBManager::instance();
    QVERIFY(db.saveMasterPoint(db.currentProjectId(), 2, QStringLiteral("无 RCD 的主站点"), {},
                               PointType::YX, 2, 2) > 0);
    RecordingTransport transport;
    transport.completeUpdates = true;
    SequenceForwardingEngine engine(&transport);
    Page page(&engine, [](const QString &) { return true; });
    auto *table = page.table(PointType::YX);
    QCOMPARE(table->rowCount(), 2);

    int executableRow = -1;
    int unavailableRow = -1;
    for (int row = 0; row < table->rowCount(); ++row) {
        if (table->item(row, Select)->data(ExecutableRole).toBool())
            executableRow = row;
        else
            unavailableRow = row;
    }
    QVERIFY(executableRow >= 0);
    QVERIFY(unavailableRow >= 0);
    page.startManualSession();
    QCOMPARE(table->selectionMode(), QAbstractItemView::ExtendedSelection);

    QVERIFY(QMetaObject::invokeMethod(table, "cellDoubleClicked", Qt::DirectConnection,
                                     Q_ARG(int, unavailableRow), Q_ARG(int, MasterName)));
    QVERIFY(!engine.isRunning());
    QCOMPARE(transport.updateValues.size(), 0);
    QVERIFY(page.statusText().contains(
        QStringLiteral("无对应 RCD 点")));
    QCOMPARE(table->selectionMode(), QAbstractItemView::ExtendedSelection);

    // 不可执行行返回后，下一次双击可执行行仍能立即发送。
    QVERIFY(QMetaObject::invokeMethod(table, "cellDoubleClicked", Qt::DirectConnection,
                                     Q_ARG(int, executableRow), Q_ARG(int, MasterName)));
    QTRY_VERIFY(!engine.isRunning());
    QCOMPARE(transport.updateValues.size(), 1);
    page.ui.btn_sequence_forwarding_manual_session->click();
}

void SequenceForwardingSelectionTest::automaticStartSkipsDisconnectedTargets()
{
    QVERIFY(seed(PointType::YX, 2));
    RecordingTransport transport;
    transport.pointReady = false;
    transport.pointReadinessFailure = PointMatchReadiness::IedDisconnected;
    SequenceForwardingEngine engine(&transport);
    Page page(&engine);
    auto *table = page.table(PointType::YX);

    page.ui.rdo_sequence_forwarding_automatic->setChecked(true);
    QVERIFY(page.ui.btn_sequence_forwarding_yx_start->isEnabled());
    page.ui.btn_sequence_forwarding_yx_start->click();

    QTRY_VERIFY(!engine.isRunning());
    QCOMPARE(transport.updateValues.size(), 0);
    QVERIFY(page.ui.rdo_sequence_forwarding_automatic->isEnabled());
    QVERIFY(page.statusText().contains(QStringLiteral("转发完成（含失败点）")));
    QVERIFY(page.statusText().contains(QStringLiteral("失败：2")));
    QVERIFY(page.statusText().contains(QStringLiteral("未阻塞后续点")));
    QCOMPARE(table->item(0, Status)->text(), QStringLiteral("失败"));
    QCOMPARE(table->item(0, Reason)->text(),
             QStringLiteral("执行失败：已自动跳过：目标 IED 未连接"));
}

void SequenceForwardingSelectionTest::resumeBeforeChannelRecoveryShowsReason()
{
    QVERIFY(seed(PointType::YC, 1));
    RecordingTransport transport;
    SequenceForwardingEngine engine(&transport);
    Page page(&engine);

    page.ui.rdo_sequence_forwarding_automatic->setChecked(true);
    page.ui.btn_sequence_forwarding_yc_start->click();
    QVERIFY(engine.isRunning());
    transport.serverRunning = false;
    emit transport.channelStateChanged();
    QVERIFY(engine.isPaused());
    QCOMPARE(page.ui.btn_sequence_forwarding_yc_pause->text(), QStringLiteral("继续"));
    QVERIFY(page.statusText().contains(QStringLiteral("自动转发已暂停")));
    QVERIFY(page.statusText().contains(QStringLiteral("队列第 1/1 项")));
    QVERIFY(page.statusText().contains(QStringLiteral("RCD 点号 1")));
    QVERIFY(page.statusText().contains(QStringLiteral("IEC 61850 Server 未启动")));

    page.ui.btn_sequence_forwarding_yc_pause->click();
    QVERIFY(engine.isPaused());
    QVERIFY(page.statusText().contains(
        QStringLiteral("IEC 61850 Server 未启动")));
    engine.stop();
}

void SequenceForwardingSelectionTest::completedRunWithFailuresIsClearlyReported()
{
    QVERIFY(seed(PointType::YC, 1));
    RecordingTransport transport;
    transport.completeUpdates = true;
    transport.completionResult = PointMatchTransport::UpdateResult::Rejected;
    SequenceForwardingEngine engine(&transport);
    Page page(&engine);
    QSignalSpy reportReady(page.controller.get(),
                           &SequenceForwardingController::reportDataChanged);
    QSignalSpy completion(page.controller.get(),
                          &SequenceForwardingController::automaticRunCompleted);

    page.ui.rdo_sequence_forwarding_automatic->setChecked(true);
    page.ui.btn_sequence_forwarding_yc_start->click();
    QTRY_VERIFY(!engine.isRunning());
    QVERIFY(page.statusText().contains(
        QStringLiteral("转发完成（含失败点）")));
    QVERIFY(page.statusText().contains(QStringLiteral("失败：1")));
    QVERIFY(page.statusText().contains(QStringLiteral("报告已生成")));
    QCOMPARE(reportReady.count(), 1);
    QCOMPARE(completion.count(), 1);
    const QList<QVariant> completionArguments = completion.takeFirst();
    const int runId = completionArguments.at(0).toInt();
    QVERIFY(runId > 0);
    QCOMPARE(completionArguments.at(1).toInt(), PointType::YC);
    QCOMPARE(completionArguments.at(2).toInt(), 1);
    QCOMPARE(completionArguments.at(3).toInt(), 1);
    QCOMPARE(completionArguments.at(4).toInt(), 0);
    QCOMPARE(completionArguments.at(5).toInt(), 1);
    QCOMPARE(reportReady.takeFirst().at(0).toInt(), runId);
    const auto persisted = DBManager::instance().loadLatestSequenceForwardingRun(
        DBManager::instance().currentProjectId());
    QCOMPARE(persisted.id, runId);
    QCOMPARE(persisted.state, QStringLiteral("COMPLETED_WITH_ERRORS"));
}

void SequenceForwardingSelectionTest::nonSelectableChildUsesPlainCell()
{
    QVERIFY(seed(PointType::YX, 1));
    auto &db = DBManager::instance();
    QSqlQuery direct(db.projectDb());
    QVERIFY(direct.exec(QStringLiteral("UPDATE rcd_point SET reference='%1' WHERE point_no=1")
                            .arg(reference(0, 0))));

    {
        Page page;
        auto *table = page.table(PointType::YX);
        QVERIFY(!table->cellWidget(0, Child));
        QCOMPARE(table->item(0, Child)->text(), reference(0, 0));
        QCOMPARE(table->item(0, Child)->data(Qt::UserRole).toString(), reference(0, 0));
        QVERIFY(table->item(0, Child)->toolTip().contains(QStringLiteral("优先使用直连映射")));
    }

    // 原始 RCD Reference 未命中，但只有一个叶子时也没有选择意义。
    QVERIFY(direct.exec("UPDATE rcd_point SET reference='DST0' WHERE point_no=1"));
    QVERIFY(direct.exec("DELETE FROM rcd_merged_member WHERE sequence_no>1"));
    Page page;
    auto *table = page.table(PointType::YX);
    QVERIFY(!table->cellWidget(0, Child));
    QCOMPARE(table->item(0, Child)->text(), reference(0, 0));
    QVERIFY(table->item(0, Child)->toolTip().contains(QStringLiteral("仅有一个子信号")));
}

void SequenceForwardingSelectionTest::referenceColumnsAreHiddenByDefault()
{
    QVERIFY(seed(PointType::YX, 1));
    Page page;
    auto *table = page.table(PointType::YX);
    QVERIFY(qobject_cast<FilterHeaderView *>(table->horizontalHeader()));
    QVERIFY(table->isColumnHidden(RcdReference));
    QVERIFY(table->isColumnHidden(Reference));
}

void SequenceForwardingSelectionTest::masterPointNumberRemovesSavedImportOffset_data()
{
    QTest::addColumn<int>("type");
    QTest::addColumn<int>("offset");
    QTest::newRow("YX") << int(PointType::YX) << 1000;
    QTest::newRow("YC") << int(PointType::YC) << 2000;
}

void SequenceForwardingSelectionTest::masterPointNumberRemovesSavedImportOffset()
{
    QFETCH(int, type);
    QFETCH(int, offset);
    QVERIFY(seed(type, 1));

    auto &db = DBManager::instance();
    constexpr int rawPointNo = 1;
    QSqlQuery storedPoint(db.projectDb());
    storedPoint.prepare(QStringLiteral(
        "UPDATE master_point SET master_point_no=? WHERE project_id=? AND point_type=?"));
    storedPoint.addBindValue(rawPointNo + offset);
    storedPoint.addBindValue(db.currentProjectId());
    storedPoint.addBindValue(type);
    QVERIFY(storedPoint.exec());

    PointTableImportConfig config;
    config.fileType = ProjectManager::FT_POINT;
    config.yxOffset = type == PointType::YX ? offset : 7;
    config.ycOffset = type == PointType::YC ? offset : 9;
    QVERIFY(db.savePointTableImportConfig(db.currentProjectId(), config));

    Page page;
    auto *table = page.table(type);
    QCOMPARE(table->item(0, MasterPointNo)->text(), QString::number(rawPointNo));
    // 页面还原只影响显示，数据库继续保留导入时加过偏移的点号。
    QCOMPARE(db.loadMasterPoints(db.currentProjectId()).constFirst().masterPointNo,
             rawPointNo + offset);
}

void SequenceForwardingSelectionTest::doubleClickNeedsStartedManualSession()
{
    QVERIFY(seed(PointType::YX, 1));
    RecordingTransport transport;
    transport.completeUpdates = true;
    SequenceForwardingEngine engine(&transport);
    Page page(&engine);
    auto *table = page.table(PointType::YX);

    // 自动模式和仅切到手动但尚未开始批次时，双击都必须保持静默且不发送。
    QVERIFY(QMetaObject::invokeMethod(table, "cellDoubleClicked", Qt::DirectConnection,
                                     Q_ARG(int, 0), Q_ARG(int, MasterName)));
    QCOMPARE(transport.updateValues.size(), 0);
    page.ui.rdo_sequence_forwarding_manual->setChecked(true);
    QVERIFY(QMetaObject::invokeMethod(table, "cellDoubleClicked", Qt::DirectConnection,
                                     Q_ARG(int, 0), Q_ARG(int, MasterName)));
    QCOMPARE(transport.updateValues.size(), 0);
    QVERIFY(!QApplication::activeModalWidget());

    page.startManualSession();
    QVERIFY(QMetaObject::invokeMethod(table, "cellDoubleClicked", Qt::DirectConnection,
                                     Q_ARG(int, 0), Q_ARG(int, MasterName)));
    QTRY_COMPARE(transport.updateValues.size(), 1);
}

void SequenceForwardingSelectionTest::doubleClickRequiresCommunicationReady_data()
{
    QTest::addColumn<int>("type");
    QTest::addColumn<bool>("serverRunning");
    QTest::addColumn<bool>("receiverReady");
    QTest::addColumn<bool>("pointReady");
    QTest::addColumn<int>("pointFailure");
    QTest::addColumn<QString>("expectedReason");
    QTest::addColumn<QString>("expectedCode");
    const int iedDisconnected = static_cast<int>(PointMatchReadiness::IedDisconnected);
    const int referenceUnavailable = static_cast<int>(PointMatchReadiness::ReferenceUnavailable);
    const QString serverStopped = QStringLiteral("不可执行：IEC 61850 Server 未启动");
    const QString clientDisconnected = QStringLiteral("不可执行：IEC 61850 Client 未连接");
    const QString iedUnavailable = QStringLiteral("不可执行：目标 IED 未连接");
    const QString pointUnavailable =
        QStringLiteral("不可执行：IEC 61850 点位不存在或 Reference 不可用");
    QTest::newRow("YX-server-stopped")
        << int(PointType::YX) << false << false << false << iedDisconnected << serverStopped
        << QStringLiteral("SERVER_STOPPED");
    QTest::newRow("YC-server-stopped")
        << int(PointType::YC) << false << false << false << iedDisconnected << serverStopped
        << QStringLiteral("SERVER_STOPPED");
    QTest::newRow("YX-client-disconnected")
        << int(PointType::YX) << true << false << false << iedDisconnected << clientDisconnected
        << QStringLiteral("CLIENT_DISCONNECTED");
    QTest::newRow("YC-client-disconnected")
        << int(PointType::YC) << true << false << false << iedDisconnected << clientDisconnected
        << QStringLiteral("CLIENT_DISCONNECTED");
    QTest::newRow("YX-other-ied-connected")
        << int(PointType::YX) << true << true << false << iedDisconnected << iedUnavailable
        << QStringLiteral("IED_DISCONNECTED");
    QTest::newRow("YC-other-ied-connected")
        << int(PointType::YC) << true << true << false << iedDisconnected << iedUnavailable
        << QStringLiteral("IED_DISCONNECTED");
    QTest::newRow("YX-point-unavailable")
        << int(PointType::YX) << true << true << false << referenceUnavailable << pointUnavailable
        << QStringLiteral("REFERENCE_UNAVAILABLE");
    QTest::newRow("YC-point-unavailable")
        << int(PointType::YC) << true << true << false << referenceUnavailable << pointUnavailable
        << QStringLiteral("REFERENCE_UNAVAILABLE");
}

void SequenceForwardingSelectionTest::doubleClickRequiresCommunicationReady()
{
    QFETCH(int, type);
    QFETCH(bool, serverRunning);
    QFETCH(bool, receiverReady);
    QFETCH(bool, pointReady);
    QFETCH(int, pointFailure);
    QFETCH(QString, expectedReason);
    QFETCH(QString, expectedCode);
    QVERIFY(seed(type, 1));
    RecordingTransport transport;
    transport.serverRunning = serverRunning;
    transport.reportReceiverReady = receiverReady;
    transport.pointReady = pointReady;
    transport.pointReadinessFailure = static_cast<PointMatchReadiness>(pointFailure);
    SequenceForwardingEngine engine(&transport);
    Page page(&engine);
    page.startManualSession();
    auto *table = page.table(type);

    QVERIFY(QMetaObject::invokeMethod(table, "cellDoubleClicked", Qt::DirectConnection,
                                     Q_ARG(int, 0), Q_ARG(int, MasterName)));
    QCoreApplication::processEvents();
    QVERIFY(!QApplication::activeModalWidget());
    QCOMPARE(table->item(0, Manual)->text(),
             type == PointType::YC ? QStringLiteral("1.1") : QString());
    QCOMPARE(transport.updateValues.size(), 0);
    QVERIFY(table->toolTip().startsWith(QStringLiteral("无法转发：")));
    QVERIFY(page.statusText().contains(QStringLiteral("无法转发当前点")));
    QCOMPARE(table->item(0, Reason)->text(), expectedReason);
    QVERIFY(table->item(0, Reason)->toolTip().contains(expectedCode));

    // 通信条件恢复后由合并定时器只复查已失败行，不需要再次双击才清除。
    transport.serverRunning = true;
    transport.reportReceiverReady = true;
    transport.pointReady = true;
    emit transport.channelStateChanged();
    QTRY_VERIFY(table->item(0, Reason)->text().isEmpty());

    // 清除临时原因后仍必须能够正常执行，且不能重新写入旧原因。
    transport.completeUpdates = true;
    QVERIFY(QMetaObject::invokeMethod(table, "cellDoubleClicked", Qt::DirectConnection,
                                     Q_ARG(int, 0), Q_ARG(int, MasterName)));
    QTRY_VERIFY(!engine.isRunning());
    QCOMPARE(transport.updateValues.size(), 1);
    QVERIFY(table->item(0, Reason)->text().isEmpty());
}

void SequenceForwardingSelectionTest::doubleClickYxUsesInverseValue_data()
{
    QTest::addColumn<bool>("modelValue");
    QTest::addColumn<bool>("expectedValue");
    QTest::newRow("model-open-to-close") << false << true;
    QTest::newRow("model-close-to-open") << true << false;
}

void SequenceForwardingSelectionTest::doubleClickYxUsesInverseValue()
{
    QFETCH(bool, modelValue);
    QFETCH(bool, expectedValue);
    QVERIFY(seed(PointType::YX, 1));
    RecordingTransport transport;
    transport.yxValue = modelValue;
    SequenceForwardingEngine engine(&transport);
    Page page(&engine);
    page.startManualSession();
    auto *table = page.table(PointType::YX);
    QVERIFY(!table->cellWidget(0, Manual));
    table->clearSelection();
    QSignalSpy selectionChanges(table->selectionModel(),
                                &QItemSelectionModel::selectionChanged);
    QVERIFY(QMetaObject::invokeMethod(table, "cellDoubleClicked", Qt::DirectConnection,
                                     Q_ARG(int, 0), Q_ARG(int, MasterName)));
    QTRY_COMPARE(transport.updateValues.size(), 1);
    QVERIFY(!QApplication::activeModalWidget());
    QCOMPARE(transport.updateValues.first(), QVariant(expectedValue));
    QCOMPARE(table->item(0, Manual)->text(),
             expectedValue ? QStringLiteral("合") : QStringLiteral("分"));
    // 手动双击不能触发表格重新选择或把当前行滚动到页面中央。
    QCOMPARE(selectionChanges.count(), 0);
}

void SequenceForwardingSelectionTest::unreadableYxDoubleClickIsSilent()
{
    QVERIFY(seed(PointType::YX, 1));
    RecordingTransport transport;
    transport.yxReadable = false;
    SequenceForwardingEngine engine(&transport);
    Page page(&engine);
    page.startManualSession();
    auto *table = page.table(PointType::YX);

    bool dialogOpened = false;
    QTimer::singleShot(0, &page.owner, [&] {
        if (QApplication::activeModalWidget()) {
            dialogOpened = true;
            QApplication::activeModalWidget()->close();
        }
    });
    QVERIFY(QMetaObject::invokeMethod(table, "cellDoubleClicked", Qt::DirectConnection,
                                     Q_ARG(int, 0), Q_ARG(int, MasterName)));
    QCoreApplication::processEvents();
    QVERIFY(!dialogOpened);
    QCOMPARE(transport.updateValues.size(), 0);
    QVERIFY(table->item(0, Manual)->text().isEmpty());
    QVERIFY(table->toolTip().contains(QStringLiteral("无法读取当前遥信值")));
    QCOMPARE(table->item(0, Reason)->text(),
             QStringLiteral("不可执行：无法读取当前遥信值"));
    QVERIFY(table->item(0, Reason)->toolTip().contains(QStringLiteral("VALUE_UNREADABLE")));
}

void SequenceForwardingSelectionTest::failedYxDoubleClickRetriesModelInverse()
{
    QVERIFY(seed(PointType::YX, 1));
    RecordingTransport transport;
    transport.yxValue = false;
    transport.completeUpdates = true;
    transport.completionResult = PointMatchTransport::UpdateResult::Rejected;
    SequenceForwardingEngine engine(&transport);
    Page page(&engine);
    page.startManualSession();
    auto *table = page.table(PointType::YX);

    QVERIFY(QMetaObject::invokeMethod(table, "cellDoubleClicked", Qt::DirectConnection,
                                     Q_ARG(int, 0), Q_ARG(int, MasterName)));
    QTRY_VERIFY(!engine.isRunning());
    QCOMPARE(transport.updateValues.size(), 1);
    QCOMPARE(transport.updateValues.at(0), QVariant(true));
    QCOMPARE(table->item(0, Manual)->text(), QStringLiteral("分"));
    QVERIFY(table->item(0, Reason)->text().startsWith(QStringLiteral("执行失败：")));

    // 模型仍为“分”，下一次必须继续尝试发送“合”，不能按失败的计划值反向。
    QVERIFY(QMetaObject::invokeMethod(table, "cellDoubleClicked", Qt::DirectConnection,
                                     Q_ARG(int, 0), Q_ARG(int, MasterName)));
    QTRY_VERIFY(!engine.isRunning());
    QCOMPARE(transport.updateValues.size(), 2);
    QCOMPARE(transport.updateValues.at(1), QVariant(true));
    QCOMPARE(table->item(0, Manual)->text(), QStringLiteral("分"));
}

void SequenceForwardingSelectionTest::completionDoesNotOpenDialog()
{
    QVERIFY(seed(PointType::YX, 1));
    RecordingTransport transport;
    transport.completeUpdates = true;
    SequenceForwardingEngine engine(&transport);
    Page page(&engine);
    QSignalSpy automaticCompletion(page.controller.get(),
                                   &SequenceForwardingController::automaticRunCompleted);
    page.startManualSession();
    bool runFinished = false;
    connect(&engine, &SequenceForwardingEngine::finished, &page.owner,
            [&](int, int, int, int, SequenceForwardingFinishReason) {
        runFinished = true;
    });

    bool completionDialogOpened = false;
    QTimer modalWatcher;
    modalWatcher.setInterval(1);
    connect(&modalWatcher, &QTimer::timeout, &page.owner, [&] {
        QWidget *modal = QApplication::activeModalWidget();
        if (!modal)
            return;
        completionDialogOpened = true;
        modal->close();
    });
    modalWatcher.start();
    QVERIFY(QMetaObject::invokeMethod(page.table(PointType::YX), "cellDoubleClicked",
                                     Qt::DirectConnection, Q_ARG(int, 0),
                                     Q_ARG(int, MasterName)));
    QTRY_VERIFY(runFinished);
    QCoreApplication::processEvents();
    modalWatcher.stop();
    QVERIFY(!completionDialogOpened);
    QCOMPARE(automaticCompletion.count(), 0);
}

void SequenceForwardingSelectionTest::doubleClickYcUsesDefaultAndAdvances()
{
    QVERIFY(seed(PointType::YC, 1));
    RecordingTransport transport;
    transport.completeUpdates = true;
    SequenceForwardingEngine engine(&transport);
    Page page(&engine);
    page.startManualSession();
    auto *table = page.table(PointType::YC);
    QVERIFY(table->item(0, Select)->data(ExecutableRole).toBool());
    QCOMPARE(table->item(0, Manual)->text(), QStringLiteral("1.1"));
    QVERIFY(page.ui.dsb_sequence_forwarding_yc_offset->isVisibleTo(&page.owner));

    // 现有自动偏移量也是手动初始值和步进值，修改后当前表格立即统一重算。
    page.ui.dsb_sequence_forwarding_yc_offset->setValue(0.25);
    QCOMPARE(table->item(0, Manual)->text(), QStringLiteral("1.25"));

    // 首次双击直接发送初始化值，成功结果返回后按共享偏移量准备下一次值。
    QVERIFY(QMetaObject::invokeMethod(table, "cellDoubleClicked", Qt::DirectConnection,
                                     Q_ARG(int, 0), Q_ARG(int, MasterName)));
    QTRY_COMPARE(transport.updateValues.size(), 1);
    QTRY_VERIFY(!engine.isRunning());
    QVERIFY(qAbs(transport.updateValues.at(0).toDouble() - 1.25) < 0.000001);
    QCOMPARE(table->item(0, Manual)->text(), QStringLiteral("1.5"));
    QVERIFY(!QApplication::activeModalWidget());

    // 后续双击发送已经推进的值，并为下一次继续累加。
    QVERIFY(QMetaObject::invokeMethod(table, "cellDoubleClicked", Qt::DirectConnection,
                                     Q_ARG(int, 0), Q_ARG(int, MasterName)));
    QTRY_COMPARE(transport.updateValues.size(), 2);
    QTRY_VERIFY(!engine.isRunning());
    QVERIFY(qAbs(transport.updateValues.at(1).toDouble() - 1.5) < 0.000001);
    QCOMPARE(table->item(0, Manual)->text(), QStringLiteral("1.75"));
}

void SequenceForwardingSelectionTest::failedDoubleClickYcKeepsCurrentValue()
{
    QVERIFY(seed(PointType::YC, 1));
    RecordingTransport transport;
    transport.completeUpdates = true;
    transport.completionResult = PointMatchTransport::UpdateResult::Rejected;
    SequenceForwardingEngine engine(&transport);
    Page page(&engine);
    page.startManualSession();
    auto *table = page.table(PointType::YC);

    QVERIFY(QMetaObject::invokeMethod(table, "cellDoubleClicked", Qt::DirectConnection,
                                     Q_ARG(int, 0), Q_ARG(int, MasterName)));
    QTRY_VERIFY(!engine.isRunning());
    QCOMPARE(transport.updateValues.size(), 1);
    QCOMPARE(table->item(0, Manual)->text(), QStringLiteral("1.1"));
}

void SequenceForwardingSelectionTest::successfulValuesAccumulateAcceptance_data()
{
    QTest::addColumn<int>("type");
    QTest::newRow("YX-needs-off-and-on") << int(PointType::YX);
    QTest::newRow("YC-needs-one-success") << int(PointType::YC);
}

void SequenceForwardingSelectionTest::successfulValuesAccumulateAcceptance()
{
    QFETCH(int, type);
    QVERIFY(seed(type, 1));
    RecordingTransport transport;
    transport.completeUpdates = true;
    transport.yxValue = false; // 第一次遥信双击发送合，第二次发送分。
    SequenceForwardingEngine engine(&transport);
    Page page(&engine, [](const QString &) { return true; });
    auto *table = page.table(type);
    QCOMPARE(table->item(0, Status)->text(), QStringLiteral("可执行"));
    const qint64 readyIcon = table->item(0, Status)->icon().cacheKey();
    QVERIFY(readyIcon != 0);
    page.startManualSession();
    QCOMPARE(table->item(0, Status)->text(), QStringLiteral("未执行"));

    QVERIFY(QMetaObject::invokeMethod(table, "cellDoubleClicked", Qt::DirectConnection,
                                     Q_ARG(int, 0), Q_ARG(int, MasterName)));
    QTRY_VERIFY(!engine.isRunning());
    QCOMPARE(transport.updateValues.size(), 1);
    QCOMPARE(type == PointType::YX
                 ? page.ui.lbl_sequence_forwarding_yx_succeeded->text()
                 : page.ui.lbl_sequence_forwarding_yc_succeeded->text(),
             QStringLiteral("成功：1"));
    if (type == PointType::YX) {
        QCOMPARE(table->item(0, Status)->text(), QStringLiteral("已完成"));
        const qint64 completedIcon = table->item(0, Status)->icon().cacheKey();
        QVERIFY(completedIcon != 0);
        QVERIFY(completedIcon != readyIcon);
        QVERIFY(QMetaObject::invokeMethod(table, "cellDoubleClicked", Qt::DirectConnection,
                                         Q_ARG(int, 0), Q_ARG(int, MasterName)));
        QTRY_VERIFY(!engine.isRunning());
        QCOMPARE(transport.updateValues.size(), 2);
        QCOMPARE(page.ui.lbl_sequence_forwarding_yx_succeeded->text(),
                 QStringLiteral("成功：1"));
    }
    QCOMPARE(table->item(0, Status)->text(), QStringLiteral("已验收"));
    const qint64 acceptedIcon = table->item(0, Status)->icon().cacheKey();
    QVERIFY(acceptedIcon != 0);
    QVERIFY(acceptedIcon != readyIcon);

    // 验收来源是已落库成功 attempt，重载工程任务表后仍应恢复。
    page.ui.btn_sequence_forwarding_manual_session->click();
    QCOMPARE(page.ui.btn_sequence_forwarding_manual_session->text(),
             QStringLiteral("开始手动转发"));
    QCOMPARE(table->item(0, Status)->text(), QStringLiteral("已验收"));

    if (type == PointType::YX) {
        // 新手动批次必须重新覆盖本轮分、合。历史已经验收过，不能导致本轮
        // 第一次成功后直接显示“已验收”。
        page.startManualSession();
        QVERIFY(QMetaObject::invokeMethod(table, "cellDoubleClicked", Qt::DirectConnection,
                                         Q_ARG(int, 0), Q_ARG(int, MasterName)));
        QTRY_VERIFY(!engine.isRunning());
        QCOMPARE(table->item(0, Status)->text(), QStringLiteral("已完成"));
        QVERIFY(QMetaObject::invokeMethod(table, "cellDoubleClicked", Qt::DirectConnection,
                                         Q_ARG(int, 0), Q_ARG(int, MasterName)));
        QTRY_VERIFY(!engine.isRunning());
        QCOMPARE(table->item(0, Status)->text(), QStringLiteral("已验收"));
        page.ui.btn_sequence_forwarding_manual_session->click();
    }

    // 新批次先清空表格中的历史状态；空批次取消后恢复持久化的累计验收状态。
    page.startManualSession();
    QCOMPARE(table->item(0, Status)->text(), QStringLiteral("未执行"));
    page.ui.btn_sequence_forwarding_manual_session->click();
    QCOMPARE(table->item(0, Status)->text(), QStringLiteral("已验收"));
    page.controller->reloadTaskTables();
    QCOMPARE(table->item(0, Status)->text(), QStringLiteral("已验收"));
}

void SequenceForwardingSelectionTest::incompleteManualSessionPromptsBeforeReport()
{
    QVERIFY(seed(PointType::YX, 1));
    // 两类点使用不同 Reference，避免测试数据自身把已有 SCD 点更新成另一类型。
    QVERIFY(seed(PointType::YC, 1, 10));
    RecordingTransport transport;
    transport.completeUpdates = true;
    transport.yxValue = false;
    SequenceForwardingEngine engine(&transport);
    bool warningSeen = false;
    QString warningText;
    Page page(&engine, [&](const QString &detail) {
        warningSeen = true;
        warningText = detail;
        return true;
    });
    page.startManualSession();

    // 同一遥信完成合、分两次发送；遥测尚未发送，整个会话仍只有一份运行记录。
    auto *yxTable = page.table(PointType::YX);
    for (int index = 0; index < 2; ++index) {
        QVERIFY(QMetaObject::invokeMethod(yxTable, "cellDoubleClicked", Qt::DirectConnection,
                                         Q_ARG(int, 0), Q_ARG(int, MasterName)));
        QTRY_VERIFY(!engine.isRunning());
    }

    auto &db = DBManager::instance();
    const auto running = db.loadLatestSequenceForwardingRun(db.currentProjectId());
    QCOMPARE(running.pointType, PointType::Unknown);
    QCOMPARE(db.loadSequenceForwardingResults(running.id).size(), 2);
    QCOMPARE(db.loadSequenceForwardingAttempts(running.id).size(), 2);
    const auto progress = SequenceForwardingPolicy::summarizeManualSession(
        db.loadSequenceForwardingResults(running.id),
        db.loadSequenceForwardingAttempts(running.id));
    QCOMPARE(progress.yc.totalCount, 1);
    QCOMPARE(progress.yc.unattemptedCount, 1);
    QVERIFY(progress.hasCoverageWarning());
    QVERIFY(db.loadSequenceForwardingRuns(db.currentProjectId(), 10).isEmpty());
    QTRY_VERIFY(page.ui.btn_sequence_forwarding_manual_session->isEnabled());

    page.ui.btn_sequence_forwarding_manual_session->click();
    QVERIFY(warningSeen);
    QVERIFY(warningText.contains(QStringLiteral("遥测：0/1，尚未开始")));
    QCOMPARE(page.ui.btn_sequence_forwarding_manual_session->text(),
             QStringLiteral("开始手动转发"));

    const auto runs = db.loadSequenceForwardingRuns(db.currentProjectId(), 10);
    QCOMPARE(runs.size(), 1);
    QCOMPARE(runs.first().pointType, PointType::Unknown);
    QCOMPARE(runs.first().state, QStringLiteral("MANUALLY_ENDED_INCOMPLETE"));
    QCOMPARE(runs.first().totalCount, 2);
    const auto results = db.loadSequenceForwardingResults(runs.first().id);
    const auto attempts = db.loadSequenceForwardingAttempts(runs.first().id);
    QCOMPARE(results.size(), 2);
    QCOMPARE(attempts.size(), 2);
    QCOMPARE(attempts.at(0).attemptNo, 1);
    QCOMPARE(attempts.at(1).attemptNo, 2);
    QCOMPARE(results.at(1).status, QStringLiteral("PENDING"));
}

void SequenceForwardingSelectionTest::childSignalNames_data()
{
    selectionDoesNotRebuildTable_data();
}

void SequenceForwardingSelectionTest::childSignalNames()
{
    QFETCH(int, type);
    QVERIFY(seed(type, 1));
    auto &db = DBManager::instance();
    const int project = db.currentProjectId();
    const auto rcd = db.loadRcdPointByPointNo(project, 1);
    QSqlQuery names(db.projectDb());
    // RCD 参与量描述优先、空白时回退别名，不能读取同一引用的 SCD 描述。
    QVERIFY(names.exec(QStringLiteral("UPDATE scd_point SET name='SCD技术名', description='SCD错误来源'")));
    QVERIFY(names.exec(QStringLiteral("UPDATE rcd_merged_member SET alias='OP1', description=' 开关位置 ' WHERE reference='%1'")
                           .arg(reference(0, 0))));
    QVERIFY(names.exec(QStringLiteral("UPDATE rcd_merged_member SET alias=' 子信号名称 ', description='   ' WHERE reference='%1'")
                           .arg(reference(0, 1))));
    const auto scd = db.loadScdPointByRef(project, reference(0, 0));
    QVERIFY(db.saveScdPoint(project, scd.iedId, "SCD名称", "SCD有描述但RCD没有", type,
        type == PointType::YX ? "ST" : "MX", "LD", "GGIO", "1", "Ind", "stVal",
        reference(0, 3), "IED") > 0);
    QVERIFY(db.saveRcdMergedMember(project, rcd.id, 4, reference(0, 3), false) > 0);

    RecordingTransport transport;
    transport.completeUpdates = true;
    SequenceForwardingEngine engine(&transport);
    Page page(&engine, [](const QString &) { return true; });
    auto *table = page.table(type);
    auto *combo = qobject_cast<QComboBox *>(table->cellWidget(0, Child));
    auto *header = qobject_cast<FilterHeaderView *>(table->horizontalHeader());
    QVERIFY(combo && header);
    QCOMPARE(combo->itemText(0), QStringLiteral("开关位置"));
    QCOMPARE(combo->itemText(1), QStringLiteral("子信号名称"));
    QCOMPARE(combo->itemText(2), QStringLiteral("missing")); // RCD 无名称，不编造名称。
    QCOMPARE(combo->itemText(3), reference(0, 3)); // SCD 有描述仍不能代替 RCD 信息。
    QCOMPARE(table->item(0, Child)->text(), combo->currentText());
    QVERIFY(combo->toolTip().contains(reference(0, 0)));
    QVERIFY(combo->itemData(1, Qt::ToolTipRole).toString().contains(reference(0, 1)));
    QVERIFY(table->item(0, Child)->toolTip().contains(reference(0, 0)));
    const int secondMemberId = db.loadRcdMergedMembers(project).at(1).id;
    QCOMPARE(combo->itemData(1).toInt(), secondMemberId);

    // 按中文名称筛选，切换后仍只更新本行；显示名称不能变成执行 Reference。
    QVERIFY(QMetaObject::invokeMethod(header, "filterTextChanged", Qt::DirectConnection,
        Q_ARG(int, Child), Q_ARG(QString, QStringLiteral("子信号名称"))));
    QVERIFY(table->isRowHidden(0));
    QSignalSpy inserted(table->model(), &QAbstractItemModel::rowsInserted);
    QTest::keyClick(combo, Qt::Key_Down);
    QCOMPARE(table->item(0, Child)->text(), QStringLiteral("子信号名称"));
    QVERIFY(!table->isRowHidden(0));
    QVERIFY(combo->toolTip().contains(reference(0, 1)));
    QCOMPARE(table->item(0, Reference)->text(), reference(0, 1));
    QCOMPARE(db.loadRcdPointByPointNo(project, 1).selectedMergedReference, reference(0, 1));
    QCOMPARE(inserted.count(), 0);

    // 任务快照来自页面共用缓存；切换子信号后必须使用刚选中的执行 Reference。
    page.startManualSession();
    QVERIFY(QMetaObject::invokeMethod(table, "cellDoubleClicked", Qt::DirectConnection,
                                     Q_ARG(int, 0), Q_ARG(int, MasterName)));
    QTRY_VERIFY(!engine.isRunning());
    QCOMPARE(transport.lastReference, reference(0, 1));
    page.ui.btn_sequence_forwarding_manual_session->click();
}

void SequenceForwardingSelectionTest::duplicateChildNamesStayDistinct()
{
    QVERIFY(seed(PointType::YX, 1));
    auto &db = DBManager::instance();
    QSqlQuery names(db.projectDb());
    QVERIFY(names.exec(QStringLiteral("UPDATE rcd_merged_member SET description='保护动作'")));
    // RCD 的 general 叶子要与实际转发采用同一个 stVal 匹配规则。
    const QString alias = QString(reference(0, 1)).replace("$stVal", "$general");
    QVERIFY(names.exec(QStringLiteral("UPDATE rcd_merged_member SET reference='%1' WHERE sequence_no=2")
                           .arg(alias)));
    Page page;
    auto *table = page.table(PointType::YX);
    auto *combo = qobject_cast<QComboBox *>(table->cellWidget(0, Child));
    QVERIFY(combo);
    QVERIFY(combo->itemText(0).startsWith(QStringLiteral("保护动作")));
    QVERIFY(combo->itemText(1).startsWith(QStringLiteral("保护动作")));
    QVERIFY(combo->itemText(0) != combo->itemText(1));
    QVERIFY(combo->itemText(0).contains(reference(0, 0)));
    QVERIFY(combo->itemText(1).contains(alias));
    QTest::keyClick(combo, Qt::Key_Down);
    QCOMPARE(table->item(0, Child)->text(), combo->currentText());
    QCOMPARE(db.loadRcdPointByPointNo(db.currentProjectId(), 1).selectedMergedReference, alias);
    QCOMPARE(table->item(0, Reference)->text(), reference(0, 1));
    QVERIFY(combo->toolTip().contains(alias));
    QVERIFY(combo->toolTip().contains(reference(0, 1)));
}

void SequenceForwardingSelectionTest::importedRcdNames()
{
    auto &db = DBManager::instance();
    const int project = db.currentProjectId();
    const QString yxFirst = reference(0, 0), yxSecond = reference(0, 1);
    const QString ycFirst = QStringLiteral("IEDLD/MMXU1$MX$A$mag$f");
    const QString ycSecond = QStringLiteral("IEDLD/MMXU1$MX$B$mag$f");
    const int ied = db.saveIED("IED", {}, {}, {}, {});
    for (const auto &ref : {yxFirst, yxSecond, ycFirst, ycSecond}) {
        const bool yx = ref.contains("$ST$");
        QVERIFY(db.saveScdPoint(project, ied, "SCD技术名", "SCD描述不能用于子信号名称",
            yx ? PointType::YX : PointType::YC, yx ? "ST" : "MX",
            "LD", "GGIO", "1", "Ind", "stVal", ref, "IED") > 0);
    }
    // 先保存主站参考范围，RCD 导入后的映射重建会按“类型 + 类型内点号”关联。
    QVERIFY(db.saveMasterPoint(project, 11, QStringLiteral("主站遥信"), {},
                               PointType::YX, 11, 1) > 0);
    QVERIFY(db.saveMasterPoint(project, 21, QStringLiteral("主站遥测"), {},
                               PointType::YC, 21, 1) > 0);
    const QString content = QStringLiteral(
        "<!Entity=RCD>\n<合并计算参与量信息>\n@ sn reference des alias\n"
        "# 1 %1 智能终端B事故总信号 OP1\n# 2 %2 智能终端A事故总信号 OP2\n"
        "# 3 %3 A相电流 OP3\n# 4 %4 B相电流 OP4\n</合并计算参与量信息>\n"
        "<合并计算生成量>\n@ sn merge_des data_id alias expression type private\n"
        "# 1 父事故总 DST1 NULL OP1|DST2|OP1 YX NULL\n"
        "# 2 子合成量 DST2 NULL OP2 YX NULL\n"
        "# 3 父合成电流 DTS1 NULL OP3+OP4 YC NULL\n</合并计算生成量>\n"
        "<遥信转发信息>\n@ sn yx_no reference des alias type negative timeTag private\n"
        "# 1 11 DST1 父事故总 NULL SinglePoint Positive true NULL\n</遥信转发信息>\n"
        "<遥测转发信息>\n@ sn yc_no reference des alias type timeTag factor offset threshold private\n"
        "# 1 21 DTS1 父合成电流 NULL FloatValue true 1 0 0 NULL\n</遥测转发信息>\n")
        .arg(yxFirst, yxSecond, ycFirst, ycSecond);
    QFile source(m_directory->filePath("signals.rcd"));
    QVERIFY(source.open(QIODevice::WriteOnly));
    const auto bytes = content.toUtf8();
    QCOMPARE(source.write(bytes), qint64(bytes.size()));
    source.close();
    RcdImportWorker importer(m_directory->path(), project, source.fileName());
    QSignalSpy imported(&importer, &RcdImportWorker::finished);
    importer.process();
    QCOMPARE(imported.count(), 1);
    QVERIFY2(imported.at(0).at(0).toBool(), qPrintable(imported.at(0).at(1).toString()));
    const auto members = db.loadRcdMergedMembers(project);
    QCOMPARE(members.size(), 4);
    QCOMPARE(members.at(0).description, QStringLiteral("智能终端B事故总信号"));
    QCOMPARE(members.at(0).alias, QStringLiteral("OP1"));
    QCOMPARE(members.at(1).description, QStringLiteral("智能终端A事故总信号"));
    QCOMPARE(members.at(2).description, QStringLiteral("A相电流"));
    QCOMPARE(members.at(3).description, QStringLiteral("B相电流"));
    Page page;
    for (const int type : {PointType::YX, PointType::YC}) {
        auto *table = page.table(type);
        QCOMPARE(table->rowCount(), 1);
        auto *combo = qobject_cast<QComboBox *>(table->cellWidget(0, Child));
        QVERIFY(combo && combo->isEnabled());
        QCOMPARE(combo->itemText(0), type == PointType::YX
            ? QStringLiteral("智能终端B事故总信号") : QStringLiteral("A相电流"));
        QTest::keyClick(combo, Qt::Key_Down);
        QCOMPARE(combo->currentText(), type == PointType::YX
            ? QStringLiteral("智能终端A事故总信号") : QStringLiteral("B相电流"));
        QCOMPARE(table->item(0, Child)->text(), combo->currentText());
        QCOMPARE(table->item(0, Reference)->text(), type == PointType::YX ? yxSecond : ycSecond);
        QCOMPARE(db.loadRcdPointByPointNo(project, type == PointType::YX ? 11 : 21).selectedMergedReference,
                 type == PointType::YX ? yxSecond : ycSecond);
    }
    // 关闭重开后仍读到 RCD 名称，证明不是临时把原文件内容塞进控件。
    db.closeProject();
    QVERIFY(db.openProject(m_directory->path()));
    // 与产品打开工程流程一致：打开连接后还需选定工程元数据，恢复 currentProjectId。
    QCOMPARE(db.ensureProject("selection test", {}, "sequence_forwarding"), project);
    QCOMPARE(db.loadRcdMergedMembers(project).at(0).description, members.at(0).description);
    page.controller->reloadTaskTables();
    QCOMPARE(page.table(PointType::YC)->rowCount(), 1);
    QCOMPARE(page.table(PointType::YC)->item(0, Child)->text(), QStringLiteral("B相电流"));
}

void SequenceForwardingSelectionTest::outdatedRcdSchemaIsReported()
{
    auto &db = DBManager::instance();
    QSqlQuery schema(db.projectDb());
    // 构造真实工程中曾出现的旧表：导入只能诊断，不得自动补列。
    QVERIFY(schema.exec("DROP TABLE point_mapping"));
    QVERIFY(schema.exec("DROP TABLE rcd_merged_member"));
    QVERIFY(schema.exec("DROP TABLE rcd_point"));
    QVERIFY(schema.exec(
        "CREATE TABLE rcd_point (id INTEGER PRIMARY KEY AUTOINCREMENT, project_id INTEGER NOT NULL, "
        "order_index INTEGER NOT NULL, point_no INTEGER, point_type INTEGER, name TEXT, "
        "description TEXT, alias TEXT, reference TEXT, negative INTEGER, time_tag INTEGER, "
        "private_info TEXT, remark TEXT)"));
    QVERIFY(schema.exec(
        "CREATE TABLE rcd_merged_member (id INTEGER PRIMARY KEY AUTOINCREMENT, "
        "project_id INTEGER NOT NULL, rcd_point_id INTEGER NOT NULL, sequence_no INTEGER NOT NULL, "
        "reference TEXT NOT NULL, is_selected INTEGER NOT NULL DEFAULT 0)"));
    QVERIFY(schema.exec(QStringLiteral(
        "INSERT INTO rcd_point(project_id, order_index, point_no, point_type, name) "
        "VALUES(%1, 1, 99, %2, 'old')")
        .arg(db.currentProjectId()).arg(PointType::YX)));

    const QString content = QStringLiteral(
        "<!Entity=RCD>\n<遥信转发信息>\n"
        "@ sn yx_no reference des alias type negative timeTag private\n"
        "# 1 1 IEDLD/GGIO1$ST$Ind1$stVal 遥信 NULL SinglePoint Positive true NULL\n"
        "</遥信转发信息>\n");
    QFile source(m_directory->filePath("old-schema.rcd"));
    QVERIFY(source.open(QIODevice::WriteOnly));
    QCOMPARE(source.write(content.toUtf8()), qint64(content.toUtf8().size()));
    source.close();

    RcdImportWorker importer(m_directory->path(), db.currentProjectId(), source.fileName());
    QSignalSpy imported(&importer, &RcdImportWorker::finished);
    importer.process();
    QCOMPARE(imported.count(), 1);
    QVERIFY(!imported.at(0).at(0).toBool());
    const QString error = imported.at(0).at(1).toString();
    QVERIFY(error.contains(QStringLiteral("merged_errors")));
    QVERIFY(error.contains(QStringLiteral("description")));
    QVERIFY(error.contains(QStringLiteral("alias")));
    QVERIFY(error.contains(QStringLiteral("不迁移历史库")));
    QVERIFY(!error.contains(QStringLiteral("顺序重复")));
    QVERIFY(schema.exec("SELECT COUNT(*) FROM rcd_point WHERE point_no=99"));
    QVERIFY(schema.next());
    QCOMPARE(schema.value(0).toInt(), 1); // 结构校验在清库前失败，原数据必须保留。
}

void SequenceForwardingSelectionTest::rcdWriteErrorIsReportedAndRolledBack()
{
    auto &db = DBManager::instance();
    const int project = db.currentProjectId();
    QVERIFY(db.saveRcdPoint(project, 1, 99, PointType::YX,
                            QStringLiteral("旧 RCD 点"), {}, {}, {}, 0, false, {}) > 0);
    QSqlQuery failure(db.projectDb());
    QVERIFY(failure.exec(
        "CREATE TRIGGER reject_rcd_insert BEFORE INSERT ON rcd_point "
        "BEGIN SELECT RAISE(ABORT, 'test rcd write failure'); END"));

    const QString content = QStringLiteral(
        "<!Entity=RCD>\n<遥信转发信息>\n"
        "@ sn yx_no reference des alias type negative timeTag private\n"
        "# 1 1 IEDLD/GGIO1$ST$Ind1$stVal 遥信一 NULL SinglePoint Positive true NULL\n"
        "# 2 2 IEDLD/GGIO1$ST$Ind2$stVal 遥信二 NULL SinglePoint Positive true NULL\n"
        "</遥信转发信息>\n");
    QFile source(m_directory->filePath("write-failure.rcd"));
    QVERIFY(source.open(QIODevice::WriteOnly));
    const QByteArray bytes = content.toUtf8();
    QCOMPARE(source.write(bytes), qint64(bytes.size()));
    source.close();

    RcdImportWorker importer(m_directory->path(), project, source.fileName());
    QSignalSpy imported(&importer, &RcdImportWorker::finished);
    importer.process();
    QCOMPARE(imported.count(), 1);
    QVERIFY(!imported.at(0).at(0).toBool());
    const QString error = imported.at(0).at(1).toString();
    QVERIFY(error.contains(QStringLiteral("保存遥信第 1 条失败")));
    QVERIFY(error.contains(QStringLiteral("test rcd write failure")));
    QVERIFY(!error.contains(QStringLiteral("存在无效或重复的类型内顺序")));
    QVERIFY(failure.exec("SELECT COUNT(*) FROM rcd_point WHERE point_no=99"));
    QVERIFY(failure.next());
    QCOMPARE(failure.value(0).toInt(), 1); // 清库和首条写入与失败一起回滚。
}

void SequenceForwardingSelectionTest::fieldProjectSelection()
{
    const QString rcdSource = qEnvironmentVariable("PMG_SEQUENCE_RCD_SOURCE");
    if (!rcdSource.isEmpty()) {
        // 现场 RCD 只读导入新建的临时工程，验证从参与量解析到下拉展示的真实链路。
        RcdImportWorker importer(m_directory->path(), DBManager::instance().currentProjectId(), rcdSource);
        QSignalSpy imported(&importer, &RcdImportWorker::finished);
        importer.process();
        QCOMPARE(imported.count(), 1);
        QVERIFY2(imported.at(0).at(0).toBool(), qPrintable(imported.at(0).at(1).toString()));
    } else if (qEnvironmentVariableIsEmpty("PMG_SEQUENCE_PROJECT_COPY")) {
        QSKIP("Optional field fixture: set PMG_SEQUENCE_RCD_SOURCE or a current-schema PMG_SEQUENCE_PROJECT_COPY");
    }
    Page page;
    auto *table = page.table(PointType::YX);
    QComboBox *combo = nullptr;
    for (int row = 0; row < table->rowCount(); ++row) {
        auto *candidate = qobject_cast<QComboBox *>(table->cellWidget(row, Child));
        if (candidate && candidate->isEnabled() && candidate->count() > 1) {
            combo = candidate;
            break;
        }
    }
    QVERIFY(combo);
    if (!rcdSource.isEmpty()) {
        const auto members = DBManager::instance().loadRcdMergedMembers(DBManager::instance().currentProjectId());
        int described = 0;
        QHash<int, QString> descriptions;
        for (const auto &member : members) {
            if (member.description.isEmpty())
                continue;
            ++described;
            descriptions.insert(member.id, member.description.simplified());
        }
        QVERIFY(described > 0);
        int displayed = 0;
        for (const int type : {PointType::YX, PointType::YC}) {
            auto *typedTable = page.table(type);
            for (int row = 0; row < typedTable->rowCount(); ++row) {
                auto *editor = qobject_cast<QComboBox *>(typedTable->cellWidget(row, Child));
                if (!editor)
                    continue;
                for (int index = 0; index < editor->count(); ++index) {
                    const QString description = descriptions.value(editor->itemData(index).toInt());
                    if (description.isEmpty())
                        continue;
                    QVERIFY(editor->itemText(index).startsWith(description));
                    ++displayed;
                }
            }
        }
        QCOMPARE(displayed, described);
        qInfo() << "FIELD RCD described/displayed child members=" << described << displayed;
    }
    page.settleInitialLayout();
    QSignalSpy removed(table->model(), &QAbstractItemModel::rowsRemoved);
    QSignalSpy inserted(table->model(), &QAbstractItemModel::rowsInserted);
    QElapsedTimer elapsed;
    elapsed.start();
    QTest::keyClick(combo, combo->currentIndex() + 1 < combo->count() ? Qt::Key_Down : Qt::Key_Up);
    const qint64 handlerElapsed = elapsed.elapsed();
    qint64 eventDelay = -1;
    QTimer::singleShot(0, &page.owner, [&] { eventDelay = elapsed.elapsed(); });
    QTRY_VERIFY(eventDelay >= 0);
    qInfo() << "FIELD COPY rows=" << table->rowCount() << "UI turn delay(ms)=" << eventDelay
            << "handler(ms)=" << handlerElapsed << "removed=" << removed.count()
            << "inserted=" << inserted.count();
    QCOMPARE(removed.count(), 0);
    QCOMPARE(inserted.count(), 0);
    QVERIFY(eventDelay < 500);
}

QTEST_MAIN(SequenceForwardingSelectionTest)
#include "sequenceforwardingselectiontest.moc"
