// Qt Widgets 主要业务界面测试：覆盖映射表模型/筛选代理及工程模式选择。
// 使用公开行为和 objectName 定位控件，可在 offscreen 平台无窗口运行。
#include "projectdata/pointtypes.h"
#include "pointmatch/common/core/projectmode.h"
#include "ui/models/mappingfilterproxy.h"
#include "ui/models/mappingmodel.h"
#include "ui/dialogs/projecteditdialog.h"
#include "pointmatch/common/ui/projectmodedialog.h"
#include "ui/widgets/modeslideshow/modeslideshow.h"

#include <QColor>
#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QSignalSpy>
#include <QLineEdit>
#include <QtTest>

class UiBusinessTest : public QObject
{
    Q_OBJECT

private slots:
    void mappingModelDisplaysBusinessFields();
    void mappingProxyFiltersByTypeAndText();
    void projectModeDialogSwitchesBusinessMode();
    void projectModeDialogAcceptsAndRejects();
    void projectEditDialogAppliesCreationMode();
    void projectEditDialogLoadsAndSubmitsBusinessFields();
};

namespace {

PointMappingRecord mapping(int id, const QString &status, int masterType, int scdType,
                           const QString &masterName, const QString &ied,
                           const QString &reference)
{
    PointMappingRecord value;
    value.id = id;
    value.mappingStatus = status;
    value.masterPointNo = 100 + id;
    value.masterPointName = masterName;
    value.masterPointType = masterType;
    value.rcdPointNo = 200 + id;
    value.rcdPointName = masterName + QStringLiteral(" RCD");
    value.rcdPointType = masterType != PointType::Unknown ? masterType : scdType;
    value.scdPointType = scdType;
    value.scdReference = reference;
    value.iedName = ied;
    value.similarity = 0.91;
    value.notes = QStringLiteral("备注%1").arg(id);
    return value;
}

QVector<PointMappingRecord> sampleMappings()
{
    return {
        mapping(1, QStringLiteral("AUTO"), PointType::YX, PointType::YX,
                QStringLiteral("1号断路器位置"), QStringLiteral("IED_A"),
                QStringLiteral("IED_A/LD0/XCBR1.Pos.stVal")),
        // RCD 类型作为映射管理筛选基准。
        mapping(2, QStringLiteral("MANUAL"), PointType::Unknown, PointType::YC,
                QStringLiteral("A相电流"), QStringLiteral("IED_B"),
                QStringLiteral("IED_B/LD0/MMXU1.A.phsA.cVal.mag.f")),
        mapping(3, QStringLiteral("UNMAPPED"), PointType::YK, PointType::YK,
                QStringLiteral("2号断路器遥控"), QStringLiteral("IED_C"),
                QStringLiteral("IED_C/LD0/CSWI1.Pos.Oper"))};
}

} // namespace

void UiBusinessTest::mappingModelDisplaysBusinessFields()
{
    MappingModel model;
    QSignalSpy resetSpy(&model, &QAbstractItemModel::modelReset);
    model.setMappings(sampleMappings());

    QCOMPARE(resetSpy.count(), 1);
    QCOMPARE(model.rowCount(), 3);
    QCOMPARE(model.columnCount(), int(MappingModel::ColCount));
    QCOMPARE(model.headerData(MappingModel::ColMasterName, Qt::Horizontal).toString(),
             QStringLiteral("主站名称"));
    QCOMPARE(model.data(model.index(0, MappingModel::ColStatus), Qt::UserRole).toInt(), 1);
    QCOMPARE(model.data(model.index(0, MappingModel::ColMasterName)).toString(),
             QStringLiteral("1号断路器位置"));
    QCOMPARE(model.data(model.index(0, MappingModel::ColSimilarity)).toString(),
             QStringLiteral("0.91"));
    QCOMPARE(model.data(model.index(0, MappingModel::ColStatus), Qt::ForegroundRole)
                 .value<QColor>(), QColor(Qt::darkGreen));
    QCOMPARE(model.data(model.index(1, MappingModel::ColStatus), Qt::ForegroundRole)
                 .value<QColor>(), QColor(Qt::blue));
    QCOMPARE(model.rowByMappingId(2), 1);
    QCOMPARE(model.rowByMappingId(999), -1);
    QVERIFY(model.recordAt(-1) == nullptr);
    QVERIFY(model.recordAt(3) == nullptr);
    QVERIFY(!(model.flags(model.index(0, 0)) & Qt::ItemIsEditable));
}

void UiBusinessTest::mappingProxyFiltersByTypeAndText()
{
    MappingModel model;
    model.setMappings(sampleMappings());
    MappingFilterProxy proxy;
    proxy.setSourceModel(&model);

    QCOMPARE(proxy.rowCount(), 3);
    proxy.setTypeFilter(PointType::YC);
    QCOMPARE(proxy.rowCount(), 1);
    QCOMPARE(proxy.data(proxy.index(0, MappingModel::ColMasterName)).toString(),
             QStringLiteral("A相电流"));

    proxy.setTypeFilter(PointType::Unknown);
    proxy.setSearchText(QStringLiteral("ied_c"));
    QCOMPARE(proxy.rowCount(), 1);
    QCOMPARE(proxy.data(proxy.index(0, MappingModel::ColStatus)).toString(),
             QStringLiteral("UNMAPPED"));

    proxy.setSearchText(QStringLiteral("断路器"));
    QCOMPARE(proxy.rowCount(), 2);
    proxy.setTypeFilter(PointType::YX);
    QCOMPARE(proxy.rowCount(), 1);
    QCOMPARE(proxy.data(proxy.index(0, MappingModel::ColMasterName)).toString(),
             QStringLiteral("1号断路器位置"));

    proxy.setSearchText(QStringLiteral("不存在"));
    QCOMPARE(proxy.rowCount(), 0);
}

void UiBusinessTest::projectModeDialogSwitchesBusinessMode()
{
    ProjectModeDialog dialog;
    auto *carousel = dialog.findChild<ModeSlideShow *>(QStringLiteral("slide_mode"));
    QVERIFY(carousel != nullptr);
    QCOMPARE(carousel->modeCount(), 4);

    // 默认选中第一项（站内远动校核）
    QCOMPARE(dialog.mode(), QString::fromLatin1(ProjectMode::kStationRemoteCheck));

    // 切换到第二项（主站模拟预验收）
    carousel->setCurrentIndex(1);
    QCOMPARE(dialog.mode(), QString::fromLatin1(ProjectMode::kMasterStationSimulation));

    // 切换到第三项（主厂站自动对点）
    carousel->setCurrentIndex(2);
    QCOMPARE(dialog.mode(), QString::fromLatin1(ProjectMode::kMasterStationPointMatch));

    // 第四项为顺序转发模式
    carousel->setCurrentIndex(3);
    QCOMPARE(dialog.mode(), QString::fromLatin1(ProjectMode::kSequenceForwarding));
}

void UiBusinessTest::projectModeDialogAcceptsAndRejects()
{
    ProjectModeDialog acceptDialog;
    auto *okButton = acceptDialog.findChild<QPushButton *>(QStringLiteral("btn_ok"));
    QVERIFY(okButton != nullptr);
    QSignalSpy acceptedSpy(&acceptDialog, &QDialog::accepted);
    acceptDialog.show();
    QTRY_VERIFY(acceptDialog.isVisible());
    QTest::mouseClick(okButton, Qt::LeftButton);
    QCOMPARE(acceptedSpy.count(), 1);
    QCOMPARE(acceptDialog.result(), int(QDialog::Accepted));

    ProjectModeDialog rejectDialog;
    auto *cancelButton = rejectDialog.findChild<QPushButton *>(QStringLiteral("btn_cancel"));
    QVERIFY(cancelButton != nullptr);
    QSignalSpy rejectedSpy(&rejectDialog, &QDialog::rejected);
    rejectDialog.show();
    QTRY_VERIFY(rejectDialog.isVisible());
    QTest::mouseClick(cancelButton, Qt::LeftButton);
    QCOMPARE(rejectedSpy.count(), 1);
    QCOMPARE(rejectDialog.result(), int(QDialog::Rejected));
}

void UiBusinessTest::projectEditDialogAppliesCreationMode()
{
    ProjectEditDialog masterDialog;
    masterDialog.setCreationMode(QString::fromLatin1(ProjectMode::kMasterStationSimulation));

    auto *masterMode = masterDialog.findChild<QComboBox *>(QStringLiteral("cmbMode"));
    auto *masterScdPath = masterDialog.findChild<QLineEdit *>(QStringLiteral("scdPathEdit"));
    auto *masterBrowse = masterDialog.findChild<QPushButton *>(QStringLiteral("btnBrowseSCD"));
    QVERIFY(masterMode != nullptr);
    QVERIFY(masterScdPath != nullptr);
    QVERIFY(masterBrowse != nullptr);
    QCOMPARE(masterDialog.mode(), QString::fromLatin1(ProjectMode::kMasterStationSimulation));
    QVERIFY(!masterMode->isEnabled());
    QVERIFY(masterScdPath->isHidden());
    QVERIFY(masterBrowse->isHidden());
    QVERIFY(masterDialog.scdFilePath().isEmpty());

    ProjectEditDialog stationDialog;
    stationDialog.setCreationMode(QString::fromLatin1(ProjectMode::kStationRemoteCheck));
    auto *stationScdPath = stationDialog.findChild<QLineEdit *>(QStringLiteral("scdPathEdit"));
    auto *stationBrowse = stationDialog.findChild<QPushButton *>(QStringLiteral("btnBrowseSCD"));
    QVERIFY(stationScdPath != nullptr);
    QVERIFY(stationBrowse != nullptr);
    QCOMPARE(stationDialog.mode(), QString::fromLatin1(ProjectMode::kStationRemoteCheck));
    QVERIFY(!stationScdPath->isHidden());
    QVERIFY(!stationBrowse->isHidden());

    ProjectEditDialog sequenceDialog;
    sequenceDialog.setCreationMode(QString::fromLatin1(ProjectMode::kSequenceForwarding));
    auto *sequenceScdPath = sequenceDialog.findChild<QLineEdit *>(QStringLiteral("scdPathEdit"));
    auto *sequenceBrowse = sequenceDialog.findChild<QPushButton *>(QStringLiteral("btnBrowseSCD"));
    QVERIFY(sequenceScdPath != nullptr);
    QVERIFY(sequenceBrowse != nullptr);
    QCOMPARE(sequenceDialog.mode(), QString::fromLatin1(ProjectMode::kSequenceForwarding));
    QVERIFY(!sequenceScdPath->isHidden());
    QVERIFY(!sequenceBrowse->isHidden());
}

void UiBusinessTest::projectEditDialogLoadsAndSubmitsBusinessFields()
{
    ProjectEditDialog dialog;
    dialog.setEditMode(QStringLiteral("测试工程"), QStringLiteral("测试站"),
                       QStringLiteral("110kV"), QStringLiteral("工程说明"),
                       QString::fromLatin1(ProjectMode::kMasterStationPointMatch));

    QCOMPARE(dialog.windowTitle(), QStringLiteral("编辑工程"));
    QCOMPARE(dialog.projectName(), QStringLiteral("测试工程"));
    QCOMPARE(dialog.stationName(), QStringLiteral("测试站"));
    QCOMPARE(dialog.voltageLevel(), QStringLiteral("110kV"));
    QCOMPARE(dialog.description(), QStringLiteral("工程说明"));
    QCOMPARE(dialog.mode(), QString::fromLatin1(ProjectMode::kMasterStationPointMatch));

    auto *scdPath = dialog.findChild<QLineEdit *>(QStringLiteral("scdPathEdit"));
    auto *browse = dialog.findChild<QPushButton *>(QStringLiteral("btnBrowseSCD"));
    auto *ok = dialog.findChild<QPushButton *>(QStringLiteral("btnOk"));
    QVERIFY(scdPath != nullptr);
    QVERIFY(browse != nullptr);
    QVERIFY(ok != nullptr);
    QVERIFY(!scdPath->isEnabled());
    QVERIFY(!browse->isEnabled());

    QSignalSpy acceptedSpy(&dialog, &QDialog::accepted);
    dialog.show();
    QTRY_VERIFY(dialog.isVisible());
    QTest::mouseClick(ok, Qt::LeftButton);
    QCOMPARE(acceptedSpy.count(), 1);
    QCOMPARE(dialog.result(), int(QDialog::Accepted));
}

QTEST_MAIN(UiBusinessTest)
#include "uibusinesstest.moc"
