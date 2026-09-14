#include "projectdata/pointtypes.h"
#include "validationcontroller.h"
#include "projectdata/validate/validationoverview.h"

#include "ui/context/projectuicontext.h"
#include "store/facade/dbmanager.h"
#include "ui/pages/validation/mappingmanagerdialog.h"
#include "report/excelreportwriter.h"
#include "integration/powercomm/dataparsers.h"
static_assert(RCD_PARSER_ABI_VERSION == 4, "RcdParser ABI mismatch");
#include "projectdata/matching/powerdictmanager.h"
#include "projectdata/matching/powerpointenginepro.h"
#include "projectdata/validate/validatormanager.h"
#include "logging/logcategories.h"
#include "tools/filediff/filediffdialog.h"
#include "projectdata/matching/refmatcher.h"
#include "ui/helpers/simuuihelper.h"
#include "ui/helpers/asyncutil.h"
#include "ui/widgets/filterheaderview.h"
#include "ui/widgets/numericsorttablewidgetitem.h"
#include "projectdata/validate/coherencecheckworker.h"
#include "projectdata/validate/filevalidationworker.h"

#include <QMessageBox>
#include <QApplication>
#include <QSettings>
#include <QFileDialog>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
#include <QMenu>
#include <QAction>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QCoreApplication>
#include <QDateTime>
#include <QColor>
#include <QComboBox>
#include <QLineEdit>
#include <QCheckBox>
#include <QRadioButton>
#include <QLabel>
#include <QDebug>
#include <QProgressDialog>
#include <QCoreApplication>
#include <QThread>
#include <QStringList>
#include <algorithm>

namespace {
constexpr int COHERENCE_TYPE_COLUMN = 2;
constexpr int COHERENCE_STATUS_COLUMN = 9;

/// 一致性表头只服务校验页面，由页面控制器就近维护。
const QStringList kCoherenceHeaders = {
    QStringLiteral("RCD点号"), QStringLiteral("RCD点名"), QStringLiteral("类型"),
    QStringLiteral("RCD Reference"), QStringLiteral("SCD Reference"),
    QStringLiteral("IED名称"), QStringLiteral("主站点号"), QStringLiteral("主站点名称"),
    QStringLiteral("IOA"), QStringLiteral("校验结果")
};
}

ValidationController::ValidationController(const ValidationView &view,
                                           QWidget *window,
                                           ProjectUiContext *projectContext)
    : m_view(view)
    , m_window(window)
    , m_projectContext(projectContext)
{
    Q_ASSERT(m_projectContext);
    // 跨线程信号参数类型注册（工作线程回传校验结果）
    qRegisterMetaType<ValidateResult>("ValidateResult");
    qRegisterMetaType<CoherenceRowResult>("CoherenceRowResult");
    qRegisterMetaType<QVector<CoherenceRowResult>>("QVector<CoherenceRowResult>");
}
ValidationController::~ValidationController()
{
    // 关闭窗口时先结束线程，再允许其 QObject 父对象析构。
    m_session.invalidate();
    for (const auto &thread : m_threads) if (thread) {
        thread->requestInterruption();
        thread->quit();
    }
    for (const auto &thread : m_threads) if (thread) thread->wait();
}

QString ValidationController::gateText(int errors, int warnings, bool allRowsChecked) const
{
    ValidationGateInput input;
    if (!m_projectContext->scdFile().isEmpty()) input.requiredCategories.insert("SCD");
    if (!m_projectContext->rcdFile().isEmpty()) input.requiredCategories.insert("RCD");
    if (!m_projectContext->excelFile().isEmpty()) input.requiredCategories.insert("PointTable");
    if (!m_projectContext->cimeFile().isEmpty()) input.requiredCategories.insert("CIME");
    input.completedCategories = m_validatedCategories;
    input.running = m_fileValidationRunning || m_coherenceRunning;
    input.coherenceRequired = !m_projectContext->rcdFile().isEmpty();
    input.coherenceComplete = m_coherenceValidated && allRowsChecked;
    input.errors = errors;
    input.warnings = warnings;
    return validationGateText(input);
}

static void setupColumnHideMenu(QTableWidget *table, const QStringList &headers)
{
    auto *header = table->horizontalHeader();
    header->setContextMenuPolicy(Qt::CustomContextMenu);
    QObject::connect(header, &QHeaderView::customContextMenuRequested, table, [table, header, headers](const QPoint &pos) {
        QMenu menu;
        for (int c = 0; c < headers.size(); ++c) {
            QAction *act = menu.addAction(headers[c]);
            act->setCheckable(true);
            act->setChecked(!table->isColumnHidden(c));
            QObject::connect(act, &QAction::toggled, table, [table, c](bool visible) {
                table->setColumnHidden(c, !visible);
            });
        }
        menu.exec(header->mapToGlobal(pos));
    });
}

// 从 SCD 文件名中提取电压等级（如 35kV、110kV、220kV 等）
static QString detectVoltageLevelFromFileName(const QString &filePath)
{
    QFileInfo fi(filePath);
    QString fileName = fi.completeBaseName(); // 不含路径和后缀

    // 按优先级从高到低匹配已知电压等级
    static const QVector<QString> knownLevels = {
        "1000kV", "750kV", "500kV", "330kV", "220kV",
        "110kV", "66kV", "35kV", "20kV", "10kV", "6kV", "3kV"
    };

    for (const QString &level : knownLevels) {
        if (fileName.contains(level, Qt::CaseInsensitive)) {
            return level;
        }
    }

    // 更通用的匹配：任何数字后跟 kV（如 ±800kV 等特殊电压）
    QRegularExpression re(R"((\d+(?:\.\d+)?)\s*kv)", QRegularExpression::CaseInsensitiveOption);
    QRegularExpressionMatch match = re.match(fileName);
    if (match.hasMatch()) {
        return match.captured(0).toUpper(); // 统一转大写
    }

    return QString();
}

void ValidationController::init()
{
    // 大表输入防抖，仅延迟筛选，不延迟校验完成后的统计。
    m_fileFilterTimer.setSingleShot(true);
    m_fileFilterTimer.setInterval(150);
    m_coherenceFilterTimer.setSingleShot(true);
    m_coherenceFilterTimer.setInterval(150);
    connect(&m_fileFilterTimer, &QTimer::timeout, this, &ValidationController::applyFilter);
    connect(&m_coherenceFilterTimer, &QTimer::timeout, this, &ValidationController::applyCoherenceFilter);
    // 总览页面 (tab_vertify)
    connect(m_view.btn_dataverify, &QPushButton::clicked, this, &ValidationController::runAllChecks);

    // 文件校验页 (tab_vertifyfile)
    connect(m_view.btn_vertify_file, &QPushButton::clicked, this, &ValidationController::runFileValidation);
    connect(m_view.btn_export_file, &QPushButton::clicked, this, [=](){
        if (m_view.tbw_fv_problems->rowCount() == 0) {
            QMessageBox::information(m_window, "提示", "暂无校验结果，请先点击「开始校验」。");
            return;
        }
        QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
        QString savePath = QFileDialog::getSaveFileName(m_window, "导出校验报告",
            lastDir + "/校验报告.xlsx", "Excel文件(*.xlsx)");
        if (savePath.isEmpty()) return;
        {
            // 收集统计：按分类+级别
            QMap<QString, QMap<QString, int>> catLevelCnt;
            int totalErr = 0, totalWarn = 0, totalInfo = 0;
            for (int r = 0; r < m_view.tbw_fv_problems->rowCount(); ++r) {
                auto *catItem = m_view.tbw_fv_problems->item(r, 0); // 分类
                auto *lvItem  = m_view.tbw_fv_problems->item(r, 2); // 级别
                if (!catItem || !lvItem) continue;
                QString cat = catItem->text();
                QString lv  = lvItem->text();
                catLevelCnt[cat][lv]++;
                if (lv == "Error")   totalErr++;
                else if (lv == "Warning") totalWarn++;
                else totalInfo++;
            }
            QVariantMap fvStats;
            fvStats["totalError"]   = totalErr;
            fvStats["totalWarning"] = totalWarn;
            fvStats["totalInfo"]    = totalInfo;
            QVariantMap catsMap;
            QStringList allCats = {"SCD", "RCD", "Mapping", "CIME", "PointTable"};
            for (const auto &cat : allCats) {
                QVariantMap cm;
                cm["Error"]   = catLevelCnt.value(cat).value("Error", 0);
                cm["Warning"] = catLevelCnt.value(cat).value("Warning", 0);
                cm["Info"]    = catLevelCnt.value(cat).value("Info", 0);
                catsMap[cat] = cm;
            }
            fvStats["cats"] = catsMap;

            if (!ExcelReportWriter::exportValidationReport(savePath, m_view.tbw_fv_problems, fvStats)) {
                QMessageBox::warning(m_window, "导出失败", "无法保存报告，请检查目标目录权限或文件是否被占用。");
                return;
            }
        }
        QMessageBox::information(m_window, "提示", "校验报告已导出");
        QFileInfo info(savePath);
        QSettings().setValue("LastOpenDir", info.absolutePath());
    });
    // SCD / RCD 文件版本对比
    connect(m_view.btn_file_diff, &QPushButton::clicked, this, [this]() {
        FileDiffDialog dlg(m_window);
        dlg.exec();
    });
    connect(m_view.cmb_filter_type, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &ValidationController::applyFilter);
    connect(m_view.le_filter_file, &QLineEdit::textChanged,
            this, [this] { m_fileFilterTimer.start(); });

    // 一致性校验页 (tab_verifycoherence)
    connect(m_view.btn_verify_coherence, &QPushButton::clicked, this, &ValidationController::runCoherenceCheck);
    connect(m_view.btn_export_coherence, &QPushButton::clicked, this, [=](){
        QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
        QString savePath = QFileDialog::getSaveFileName(m_window, tr("保存校验结果"), lastDir + "/校验结果.xlsx", "Excel文件(*.xlsx)");
        if(!savePath.isEmpty()) {
            // 收集统计数据（与页面口径一致：通过/失败/人工确认/合成点/未检 按类型分类）
            int total[5] = {0}, pass[5] = {0}, fail[5] = {0};
            int manual[5] = {0}, synthetic[5] = {0}, gateway[5] = {0}, unchecked[5] = {0};
            for (int r = 0; r < m_view.tbw_dataverify->rowCount(); ++r) {
                if (m_view.tbw_dataverify->isRowHidden(r)) continue;
                auto *typeItem = m_view.tbw_dataverify->item(r, 2);
                auto *mappingItem = m_view.tbw_dataverify->item(r, 0);
                if (!typeItem) continue;
                int type = typeItem->data(Qt::UserRole).toInt();
                if (type == 0)
                    type = typeItem->data(Qt::UserRole + 1).toInt();
                if (type < PointType::YX || type > PointType::YC)
                    continue;   // 未知类型不计入统计（表内仍保留）
                total[type]++;
                const auto resultIt = mappingItem
                    ? m_coherenceResults.constFind(mappingItem->data(Qt::UserRole).toInt())
                    : m_coherenceResults.cend();
                if (resultIt == m_coherenceResults.cend()) { unchecked[type]++; continue; }
                const auto status = resultIt->role;
                if (status == CoherenceRowResult::Status::Pass) {
                    pass[type]++;
                } else if (status == CoherenceRowResult::Status::Manual) {
                    manual[type]++;
                } else if (status == CoherenceRowResult::Status::Synthetic) {
                    synthetic[type]++;
                } else if (status == CoherenceRowResult::Status::Gateway) {
                    gateway[type]++;
                } else if (status == CoherenceRowResult::Status::Different
                           || status == CoherenceRowResult::Status::Suspect) {
                    fail[type]++;
                } else {
                    unchecked[type]++;
                }
            }
            QVariantMap stats;
            const char *keys[2] = {"yx", "yc"};
            for (int t = PointType::YX; t <= PointType::YC; ++t) {
                const QString k(keys[t - 1]);
                stats[k + "Total"]     = total[t];
                stats[k + "Pass"]      = pass[t];
                stats[k + "Fail"]      = fail[t];
                stats[k + "Manual"]    = manual[t];
                stats[k + "Synthetic"] = synthetic[t];
                stats[k + "Gateway"] = gateway[t];
                stats[k + "Unchecked"] = unchecked[t];
            }
            // 工程名从工程信息文件读取，避免依赖窗口标题字符串
            QSettings projInfo(m_projectContext->projectDir() + "/project_info.ini",
                               QSettings::IniFormat);
            stats["projectName"] = projInfo.value("Info/name").toString();
            stats["scdFile"]   = m_projectContext->scdFile();
            stats["rcdFile"]   = m_projectContext->rcdFile();
            stats["excelFile"] = m_projectContext->excelFile();

            if (!ExcelReportWriter::exportCoherenceReport(savePath, m_view.tbw_dataverify, stats)) {
                QMessageBox::warning(m_window, "导出失败", "无法保存报告，请检查目标目录权限或文件是否被占用。");
                return;
            }
            QMessageBox::information(m_window, "提示", "校验结果导出成功！");
            QFileInfo info(savePath);
            QSettings().setValue("LastOpenDir", info.absolutePath());
        }
    });
    // 点映射人工修正入口
    connect(m_view.btn_mapping_manage, &QPushButton::clicked, this, [this]() {
        if (!DBManager::instance().isProjectOpen()) {
            QMessageBox::information(m_window, "映射管理", "请先打开工程！");
            return;
        }
        MappingManagerDialog dlg(m_window);
        connect(&dlg, &MappingManagerDialog::mappingsChanged, this, [this] {
            resetValidationState();
            refreshDataVerifyTable();
            updateOverviewUI();
        });
        dlg.exec();
    });

    // 点位映射表
    m_view.tbw_dataverify->setColumnCount(kCoherenceHeaders.size());
    m_view.tbw_dataverify->setHorizontalHeaderLabels(kCoherenceHeaders);
    m_view.tbw_dataverify->verticalHeader()->setVisible(true);
    m_view.tbw_dataverify->setAlternatingRowColors(true);
    m_view.tbw_dataverify->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_view.tbw_dataverify->setEditTriggers(QAbstractItemView::NoEditTriggers);
    // 使用统一的双行过滤表头：第二行支持逐列包含过滤，右键菜单负责列显隐。
    auto *coherenceHeader = new FilterHeaderView(Qt::Horizontal, m_view.tbw_dataverify);
    m_view.tbw_dataverify->setHorizontalHeader(coherenceHeader);
    coherenceHeader->setSectionResizeMode(QHeaderView::Interactive);
    coherenceHeader->setStretchLastSection(true);
    // QTableWidget 默认未启用排序；没有排序状态时 FilterHeaderView 不会绘制
    // 当前排序列右下角的升/降序箭头。与两个模拟点表保持一致。
    m_view.tbw_dataverify->setSortingEnabled(true);
    connect(coherenceHeader, &FilterHeaderView::filterTextChanged, this,
            [this](int column, const QString &text) {
        const QString filter = text.trimmed();
        if (filter.isEmpty())
            m_coherenceColumnFilters.remove(column);
        else
            m_coherenceColumnFilters.insert(column, filter);
        m_coherenceFilterTimer.start();
    });

    // 表格体右键菜单：手动标记该点位已匹配（人工确认）
    m_view.tbw_dataverify->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_view.tbw_dataverify, &QTableWidget::customContextMenuRequested,
            this, &ValidationController::onDataVerifyContextMenu);

    // 文件校验表格也加同样的功能
    setupColumnHideMenu(m_view.tbw_fv_problems, {"分类", "数据类型", "等级", "错误码", "对象", "描述"});

    // 过滤：Radio 切换 + 关键字搜索
    connect(m_view.rdo_all_page2, &QRadioButton::toggled, this, [=](bool checked){
        if(checked) applyCoherenceFilter();
    });
    connect(m_view.rdo_yx_page2, &QRadioButton::toggled, this, [=](bool checked){
        if(checked) applyCoherenceFilter();
    });
    connect(m_view.rdo_yc_page2, &QRadioButton::toggled, this, [=](bool checked){
        if(checked) applyCoherenceFilter();
    });
    connect(m_view.le_filter_coherence, &QLineEdit::textChanged, this, [=](const QString &) {
        m_coherenceFilterTimer.start();
    });

    // 双击定位到映射管理
    connect(m_view.tbw_dataverify, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        auto *noItem = m_view.tbw_dataverify->item(row, 0);
        const int mappingId = noItem ? noItem->data(Qt::UserRole).toInt() : 0;
        MappingManagerDialog dlg(m_window);
        connect(&dlg, &MappingManagerDialog::mappingsChanged, this, [this] {
            resetValidationState();
            refreshDataVerifyTable();
            updateOverviewUI();
        });
        if (mappingId > 0)
            dlg.locateMapping(mappingId);
        dlg.exec();
    });
}

void ValidationController::refreshDataVerifyTable(){
    // 填表期间必须暂停排序：否则 setItem 可能即时移动行，导致后续列写入到错误行。
    const bool sortingEnabled = m_view.tbw_dataverify->isSortingEnabled();
    const int sortColumn = m_view.tbw_dataverify->horizontalHeader()->sortIndicatorSection();
    const Qt::SortOrder sortOrder = m_view.tbw_dataverify->horizontalHeader()->sortIndicatorOrder();
    m_view.tbw_dataverify->setSortingEnabled(false);
    m_view.tbw_dataverify->setRowCount(0);

    const bool checkMaster = hasMasterStationTable();
    // 未导入主站点表时不展示无意义的空列；重新导入后自动恢复三源视图。
    for (int column = 6; column <= 8; ++column) {
        m_view.tbw_dataverify->setColumnHidden(column, !checkMaster);
        if (!checkMaster)
            m_coherenceColumnFilters.remove(column);
    }
    // 重建会丢弃仅存于内存表格状态列的本轮校验结果，必须同步失效
    // “已校验”标记；总览按“本轮未校验”口径展示，不回退历史结果。
    m_coherenceValidated = false;

    if (!DBManager::instance().isProjectOpen() || m_projectContext->projectId() <= 0) {
        qDebug() << "No project open.";
        m_view.tbw_dataverify->setSortingEnabled(sortingEnabled);
        return;
    }

    // point_mapping 每行对应一个 RCD 核心点，依次展示其 SCD、主站关联。
    const auto mappings = DBManager::instance().loadPointMappings(m_projectContext->projectId());
    for (const auto &m : mappings) {
        // 一致性校验产品范围仅包含遥信、遥测；遥控、遥调仍保留 RCD 核心映射，
        // 但不进入本页面的校验、统计和报告。
        if (m.rcdPointType != PointType::YX && m.rcdPointType != PointType::YC)
            continue;
        const int row = m_view.tbw_dataverify->rowCount();
        m_view.tbw_dataverify->insertRow(row);
        // RCD 点号格同时携带映射 id 与映射状态，供右键“人工确认”使用。
        auto *noItem = new NumericSortTableWidgetItem(
            m.rcdPointNo > 0 ? QString::number(m.rcdPointNo) : "");
        noItem->setData(Qt::UserRole, m.id);
        noItem->setData(Qt::UserRole + 1, m.mappingStatus);
        noItem->setData(Qt::UserRole + 2, m.manualConfirmed ? 1 : 0);
        noItem->setData(Qt::UserRole + 3, m.rcdPointId);
        m_view.tbw_dataverify->setItem(row, 0, noItem);
        m_view.tbw_dataverify->setItem(row, 1, new QTableWidgetItem(m.rcdPointName));
        auto *typeItem = new QTableWidgetItem(pointTypeName(
            m.rcdPointType != 0 ? m.rcdPointType : m.scdPointType));
        // 携带三侧原始类型，供 RCD→SCD→主站类型一致性检查使用。
        typeItem->setData(Qt::UserRole, m.rcdPointType);
        typeItem->setData(Qt::UserRole + 1, m.scdPointType);
        typeItem->setData(Qt::UserRole + 2, m.masterPointType);
        m_view.tbw_dataverify->setItem(row, 2, typeItem);
        auto *rcdRefItem = new QTableWidgetItem(m.rcdReference);
        rcdRefItem->setToolTip(m.rcdReference);
        m_view.tbw_dataverify->setItem(row, 3, rcdRefItem);
        auto *scdRefItem = new QTableWidgetItem(m.scdReference);
        scdRefItem->setToolTip(m.scdReference);
        m_view.tbw_dataverify->setItem(row, 4, scdRefItem);
        m_view.tbw_dataverify->setItem(row, 5, new QTableWidgetItem(m.iedName));
        m_view.tbw_dataverify->setItem(row, 6, new NumericSortTableWidgetItem(
            m.masterPointNo > 0 ? QString::number(m.masterPointNo) : ""));
        m_view.tbw_dataverify->setItem(row, 7, new QTableWidgetItem(m.masterPointName));
        m_view.tbw_dataverify->setItem(row, 8, new NumericSortTableWidgetItem(
            m.masterIoa > 0 ? QString::number(m.masterIoa) : ""));
    }

    resizeTableColumnsToContents(m_view.tbw_dataverify);
    if (sortingEnabled) {
        m_view.tbw_dataverify->setSortingEnabled(true);
        if (sortColumn >= 0)
            m_view.tbw_dataverify->sortItems(sortColumn, sortOrder);
    }
    // 重建后重应用当前筛选（radio/关键字），避免新表全量显示导致统计口径错乱
    applyCoherenceFilter();
}

bool ValidationController::hasMasterStationTable() const
{
    // 主站点表路径是工程当前是否提供第三方校验数据源的统一 UI 状态。
    return !m_projectContext->excelFile().trimmed().isEmpty();
}

void ValidationController::applyCoherenceFilter()
{
    const QString keyword = m_view.le_filter_coherence->text().trimmed();
    for (int row = 0; row < m_view.tbw_dataverify->rowCount(); ++row) {
        bool show = true;
        const QString type = m_view.tbw_dataverify->item(row, 2)
                             ? m_view.tbw_dataverify->item(row, 2)->text() : QString();
        if (m_view.rdo_yx_page2->isChecked() && type != "遥信") show = false;
        if (m_view.rdo_yc_page2->isChecked() && type != "遥测") show = false;
        if (show && !keyword.isEmpty()) {
            bool kwMatch = false;
            for (int col = 0; col < m_view.tbw_dataverify->columnCount(); ++col) {
                auto *item = m_view.tbw_dataverify->item(row, col);
                if (item && item->text().contains(keyword, Qt::CaseInsensitive)) {
                    kwMatch = true;
                    break;
                }
            }
            if (!kwMatch) show = false;
        }
        // 表头逐列条件与 Radio、全局关键字叠加，统一采用不区分大小写的包含匹配。
        for (auto it = m_coherenceColumnFilters.cbegin();
             show && it != m_coherenceColumnFilters.cend(); ++it) {
            const auto *item = m_view.tbw_dataverify->item(row, it.key());
            show = item && item->text().contains(it.value(), Qt::CaseInsensitive);
        }
        m_view.tbw_dataverify->setRowHidden(row, !show);
    }
    updateCoherenceStats();
}

void ValidationController::runAllChecks()
{
    startAllChecks(true);
}

void ValidationController::startAllChecks(bool showSummary)
{
    // 一键校验只允许一个批次运行，避免重复点击重置正在执行任务的等待状态。
    if (m_fileValidationRunning || m_coherenceRunning || m_showStatsAfter) {
        QMessageBox::information(m_window, "提示", "校验正在进行，请等待当前任务完成。");
        return;
    }
    m_validatedCategories.clear();
    m_lastValidateResult.clear();
    // 异步执行两项校验，全部完成后弹出统计（见 onCheckCompleted）。
    // 先预登记两项，避免任一项提前结束（含校验中途报错返回）时计数提前归零
    m_showStatsAfter = true;
    m_suppressAllChecksSummary = !showSummary;
    m_silentValidationBatch = !showSummary;
    m_pendingChecks = 2;
    m_view.btn_dataverify->setEnabled(false);
    QStringList categories;
    if (m_view.chk_fv_scd->isChecked()) categories << QStringLiteral("SCD");
    if (m_view.chk_fv_rcd->isChecked()) categories << QStringLiteral("RCD");
    if (m_view.chk_fv_cime->isChecked()) categories << QStringLiteral("CIME");
    if (m_view.chk_fv_pointtable->isChecked()) categories << QStringLiteral("PointTable");
    m_batchSnapshot = buildValidationSnapshot(categories);
    m_hasBatchSnapshot = true;
    runFileValidation();
    runCoherenceCheck();
}

void ValidationController::onCheckCompleted()
{
    // 非一键校验模式（直接点单页按钮）不参与统计弹窗
    if (!m_showStatsAfter) return;
    if (--m_pendingChecks > 0) return;

    // 两项校验均已完成 → 一次性刷新明细统计与总览。
    updateCoherenceStats();
    updateOverviewUI();
    if (!m_suppressAllChecksSummary)
        showAllChecksSummary();
    m_showStatsAfter = false;
    m_suppressAllChecksSummary = false;
    m_silentValidationBatch = false;
    m_pendingChecks = 0;
    m_view.btn_dataverify->setEnabled(true);
}

void ValidationController::showAllChecksSummary()
{
    // 统计弹窗（数据已由两个校验线程的完成回调更新完毕）
    int fileErr = 0, fileWarn = 0;
    for (const auto &item : m_lastValidateResult.items) {
        if (item.severity == ValidationSeverity::Error) fileErr++;
        else if (item.severity == ValidationSeverity::Warning) fileWarn++;
    }
    ValidationOverviewStats coherence;
    for (int mappingId : m_coherenceMappingIds) {
        const auto it = m_coherenceResults.constFind(mappingId);
        coherence.addStatus(it == m_coherenceResults.cend()
            ? CoherenceRowResult::Status::Unchecked : it->role);
    }
    QString msg;
    msg += QString("📄 文件校验：%1 条错误，%2 条警告\n").arg(fileErr).arg(fileWarn);
    msg += QString("🔗 一致性校验：%1 匹配，%2 不匹配，%3 合成点，%4 网关监视点")
               .arg(coherence.matched).arg(coherence.unmatched).arg(coherence.synthetic)
               .arg(coherence.gateway);
    qCInfo(PointMatchGuide::Logging::validationCategory,
           "校验完成 文件错误=%d 警告=%d 一致性匹配=%d 不匹配=%d 合成点=%d",
           fileErr, fileWarn, coherence.matched, coherence.unmatched, coherence.synthetic);
    // 校验结论（门槛语义：存在错误时建议先修复）
    const QString gate = gateText(fileErr + coherence.unmatched, fileWarn,
        coherence.total > 0 && coherence.total == coherence.matched + coherence.unmatched
            + coherence.synthetic + coherence.gateway);
    msg += "\n校验结论：" + gate;
    QMessageBox::information(m_window, "校验完成", msg);
}

void ValidationController::updateCoherenceStats()
{
    int total = 0, checkedCount = 0, passCount = 0, failCount = 0;
    int syntheticCount = 0, gatewayCount = 0, manualCount = 0;
    int suspectCount = 0, diffCount = 0;
    int typePass[5] = {0}, typeFail[5] = {0};
    int failNoScd = 0, failNoMaster = 0, failName = 0, failRef = 0, failType = 0;
    int failOther = 0;
    int yxCount = 0, ycCount = 0;

    for (int row = 0; row < m_view.tbw_dataverify->rowCount(); ++row) {
        if (m_view.tbw_dataverify->isRowHidden(row)) continue;
        total++;
        auto *typeItem = m_view.tbw_dataverify->item(row, COHERENCE_TYPE_COLUMN);
        auto *mappingItem = m_view.tbw_dataverify->item(row, 0);
        // 类型以 RCD 为准，缺失时仅为兼容异常行回退到 SCD。
        int type = 0;
        if (typeItem) {
            type = typeItem->data(Qt::UserRole).toInt();
            if (type == 0)
                type = typeItem->data(Qt::UserRole + 1).toInt();
            if (typeItem->text() == "遥信") yxCount++;
            else if (typeItem->text() == "遥测") ycCount++;
        }
        const auto resultIt = mappingItem
            ? m_coherenceResults.constFind(mappingItem->data(Qt::UserRole).toInt())
            : m_coherenceResults.cend();
        if (resultIt == m_coherenceResults.cend())
            continue;
        const auto status = resultIt->role;
        if (status == CoherenceRowResult::Status::Pass) {
            checkedCount++; passCount++;
            if (type >= PointType::YX && type <= PointType::YC) typePass[type]++;
        } else if (status == CoherenceRowResult::Status::Synthetic) {
            syntheticCount++;
        } else if (status == CoherenceRowResult::Status::Gateway) {
            gatewayCount++;
        } else if (status == CoherenceRowResult::Status::Manual) {
            manualCount++;   // 人工确认：不计入自动通过率/失败
        } else if (status == CoherenceRowResult::Status::Different
                   || status == CoherenceRowResult::Status::Suspect) {
            checkedCount++; failCount++;
            if (type >= PointType::YX && type <= PointType::YC) typeFail[type]++;
            if (status == CoherenceRowResult::Status::Different) diffCount++;
            else suspectCount++;
            // 失败原因分布（与状态文本解耦，来自 UserRole+1 的结构化原因）
            const QStringList reasons =
                resultIt->reason.split('|', Qt::SkipEmptyParts);
            for (const QString &r : reasons) {
                if (r.contains("无SCD")) failNoScd++;
                else if (r.contains("无主站")) failNoMaster++;
                else if (r.contains("名称不匹配")) failName++;
                else if (r.contains("引用")) failRef++;
                else if (r.contains("类型不一致")) failType++;
                else failOther++;
            }
        }
    }

    double rate = passCount + failCount > 0
        ? (double)passCount / (passCount + failCount) * 100.0 : 0.0;

    m_coherencePassCount = passCount;
    m_coherenceFailCount = failCount;
    m_coherenceSuspectCount = suspectCount;
    m_coherenceDiffCount = diffCount;

    // 遥信、遥测统一统计：百分比 = 通过/(通过+失败)，括号内 = 通过/已检。
    QStringList typeRates;
    for (int t = PointType::YX; t <= PointType::YC; ++t) {
        const int denom = typePass[t] + typeFail[t];
        const QString rateText = denom > 0
            ? QString("%1%").arg(100.0 * typePass[t] / denom, 0, 'f', 1) : "—";
        // 括号内 = 通过/已检（与百分比口径一致；合成点另行列示）
        typeRates << QString("%1 %2（%3/%4）")
                         .arg(pointTypeName(t), rateText)
                         .arg(typePass[t]).arg(denom);
    }
    if (m_view.lbl_ci_rate_types)
        m_view.lbl_ci_rate_types->setText(typeRates.join("　　"));
    if (m_view.lbl_ci_synthetic)
        m_view.lbl_ci_synthetic->setText(
            QString("合成点：%1；网关监视：%2（不计入通过率）")
                .arg(syntheticCount).arg(gatewayCount));
    if (m_view.lbl_ci_manual)
        m_view.lbl_ci_manual->setText(QString("人工确认：%1").arg(manualCount));
    if (m_view.lbl_ci_breakdown) {
        const QString breakdown = hasMasterStationTable()
            ? QString("失败构成：无SCD %1，无主站 %2，名称 %3，引用 %4，类型 %5，其他 %6")
                  .arg(failNoScd).arg(failNoMaster).arg(failName).arg(failRef)
                  .arg(failType).arg(failOther)
            : QString("失败构成：无SCD %1，引用 %2，类型 %3，其他 %4（仅RCD→SCD）")
                  .arg(failNoScd).arg(failRef).arg(failType).arg(failOther);
        m_view.lbl_ci_breakdown->setText(breakdown);
    }

    m_view.lbl_ci_total->setText(QString("总数：%1（已检 %2）").arg(total).arg(checkedCount));
    m_view.lbl_ci_yx->setText(QString("遥信：%1").arg(yxCount));
    m_view.lbl_ci_yc->setText(QString("遥测：%1").arg(ycCount));
    m_view.lbl_ci_pass->setText(QString("通过：%1").arg(passCount));
    m_view.lbl_ci_fail->setText(QString("失败：%1").arg(failCount));
    // 已校验但全部失败时应显示 0.0%，只有完全未校验才显示占位符。
    m_view.lbl_ci_rate->setText(checkedCount > 0
        ? QString("通过率：%1%").arg(rate, 0, 'f', 1)
        : QStringLiteral("通过率：—"));
}

void ValidationController::runCoherenceCheck()
{
    // 已有校验线程在跑，跳过本次请求（一键校验模式下需同步计数）
    if (m_coherenceRunning) {
        onCheckCompleted();
        return;
    }

    // 新一轮开始后先撤销“已完成”标记，完成回调再置回。
    m_coherenceValidated = false;
    m_coherenceResults.clear();

    // 清空状态列。
    const int statusCol = COHERENCE_STATUS_COLUMN;
    for(int row = 0; row < m_view.tbw_dataverify->rowCount(); ++row) {
        m_view.tbw_dataverify->setItem(row, statusCol, new QTableWidgetItem(""));
        for(int col = 0; col < m_view.tbw_dataverify->columnCount(); ++col) {
            QTableWidgetItem *it = m_view.tbw_dataverify->item(row, col);
            if (it)
                it->setBackground(Qt::white);
        }
    }

    // 每次校验都从数据库重载映射：导入/替换主站点表后，旧表格虽然非空，
    // 但主站列可见性和关联数据都已过期，不能继续沿用上一次双源视图。
    refreshDataVerifyTable();
    if (m_view.tbw_dataverify->rowCount() == 0) {
        updateCoherenceStats();
        QMessageBox::warning(m_window, "提示", "表格为空，请先在「数据导入」页导入文件。");
        onCheckCompleted();
        return;
    }
    if (m_projectContext->projectId() <= 0) {
        updateCoherenceStats();
        QMessageBox::warning(m_window, "错误", "工程未打开");
        onCheckCompleted();
        return;
    }

    if (!m_showStatsAfter || !m_hasBatchSnapshot) {
        m_batchSnapshot = buildValidationSnapshot({});
        m_hasBatchSnapshot = true;
    }
    m_coherenceMappingIds.clear();
    for (const auto &row : m_batchSnapshot.coherence.coherenceRows)
        m_coherenceMappingIds.append(row.mappingId);

    // 名称匹配在工作线程执行（AsyncUtil 统一管理进度框/线程/自动释放）
    m_coherenceRunning = true;
    const auto h = m_silentValidationBatch
        ? AsyncUtil::spawnSilentWorker<CoherenceCheckWorker>(m_window, m_batchSnapshot.coherence)
        : AsyncUtil::spawnWorker<CoherenceCheckWorker>(
              m_window, "正在执行一致性校验...", m_batchSnapshot.coherence);
    const auto ticket = m_session.ticket(m_projectContext->projectDir());
    m_threads.append(h.thread);
    connect(h.thread, &QThread::destroyed, this, [this] {
        m_threads.erase(std::remove_if(m_threads.begin(), m_threads.end(),
                                      [](const auto &thread) { return thread.isNull(); }), m_threads.end());
    });
    connect(h.worker, &CoherenceCheckWorker::finished, this,
            [this, h, ticket](const QVector<CoherenceRowResult> &results) {
        if (!m_session.accepts(ticket, m_projectContext->projectDir())) {
            AsyncUtil::finishWorker(h.progress, h.thread);
            return;
        }
        onCoherenceFinished(results, h.progress, h.thread);
    });
    updateOverviewUI();

    h.thread->start();
}

void ValidationController::onCoherenceFinished(
    const QVector<CoherenceRowResult> &results, QProgressDialog *progress, QThread *thread)
{
    m_coherenceRunning = false;
    m_coherenceValidated = true;
    AsyncUtil::finishWorker(progress, thread);

    const int statusCol = COHERENCE_STATUS_COLUMN;

    // 校验期间用户可能排序；按稳定映射ID定位，写回期间暂停自动重排。
    const bool sortingEnabled = m_view.tbw_dataverify->isSortingEnabled();
    const int sortColumn = m_view.tbw_dataverify->horizontalHeader()->sortIndicatorSection();
    const Qt::SortOrder sortOrder = m_view.tbw_dataverify->horizontalHeader()->sortIndicatorOrder();
    m_view.tbw_dataverify->setSortingEnabled(false);

    QHash<int, int> rowByMappingId;
    for (int row = 0; row < m_view.tbw_dataverify->rowCount(); ++row)
        if (const auto *item = m_view.tbw_dataverify->item(row, 0))
            rowByMappingId.insert(item->data(Qt::UserRole).toInt(), row);
    for (const auto &res : results) {
        m_coherenceResults.insert(res.mappingId, res);
        const int row = rowByMappingId.value(res.mappingId, -1);
        if (row < 0 || row >= m_view.tbw_dataverify->rowCount())
            continue;

        // 状态列写回（颜色/角色/结构化原因与旧同步实现一致）
        auto *stItem = new QTableWidgetItem(res.statusText);
        if (res.role == CoherenceRowResult::Status::Manual) {
            stItem->setForeground(QColor(0, 90, 180));
        } else if (res.role == CoherenceRowResult::Status::Synthetic
                   || res.role == CoherenceRowResult::Status::Gateway) {
            stItem->setForeground(Qt::gray);
        } else if (res.role == CoherenceRowResult::Status::Pass) {
            stItem->setForeground(Qt::darkGreen);
        } else {
            stItem->setForeground(Qt::red);
        }
        stItem->setData(Qt::UserRole, static_cast<int>(res.role));
        stItem->setData(Qt::UserRole + 1, res.reason);
        m_view.tbw_dataverify->setItem(row, statusCol, stItem);

        // 失败行整行浅红背景（普通样式，不做闪烁动画）
        if (res.failBackground) {
            const QColor rowRed(255, 218, 218);
            for (int col = 0; col < m_view.tbw_dataverify->columnCount(); ++col) {
                if (auto *it = m_view.tbw_dataverify->item(row, col))
                    it->setBackground(rowRed);
            }
        }
    }

    if (sortingEnabled) {
        m_view.tbw_dataverify->setSortingEnabled(true);
        if (sortColumn >= 0)
            m_view.tbw_dataverify->sortItems(sortColumn, sortOrder);
    }

    resizeTableColumnsToContents(m_view.tbw_dataverify);
    // 状态列刚刚批量写回，需重新应用表头状态过滤条件并同步可见行统计。
    applyCoherenceFilter();
    // 校验结果不入库，仅刷新最近校验时间供总览追溯
    touchLastCheckTime();
    // 同步刷新总览页（一致性校验结果可能已变化）
    updateOverviewUI();

    onCheckCompleted();
}

void ValidationController::touchLastCheckTime()
{
    // 校验结果不再持久化到数据库；仅在工程 project_info.ini 留存
    // 最近校验时间戳，供总览页跨会话追溯。
    if (m_projectContext->projectId() <= 0)
        return;
    QSettings projInfo(m_projectContext->projectDir() + "/project_info.ini", QSettings::IniFormat);
    projInfo.setValue("Validation/lastCheckTime",
                      QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss"));
}

// ================= 一致性校验：人工确认已匹配 =================

void ValidationController::onDataVerifyContextMenu(const QPoint &pos)
{
    const int row = m_view.tbw_dataverify->rowAt(pos.y());
    if (row < 0)
        return;
    const int col = m_view.tbw_dataverify->columnAt(pos.x());

    auto *noItem = m_view.tbw_dataverify->item(row, 0);
    const int mappingId = noItem ? noItem->data(Qt::UserRole).toInt() : 0;

    const QString name = m_view.tbw_dataverify->item(row, 1)
                         ? m_view.tbw_dataverify->item(row, 1)->text() : QString();
    const bool manualConfirmed = noItem && noItem->data(Qt::UserRole + 2).toInt() != 0;

    // 复制所选单元格内容
    auto *cellItem = m_view.tbw_dataverify->item(row, col);
    const QString cellText = cellItem ? cellItem->text() : QString();

    QMenu menu(m_window);
    QAction *actCopy = menu.addAction("复制");
    actCopy->setEnabled(!cellText.isEmpty());
    menu.addSeparator();
    QAction *actMark = menu.addAction(
        name.isEmpty() ? "手动标记为已匹配（人工确认）"
                       : QString("手动标记为已匹配（人工确认）：%1").arg(name));
    actMark->setEnabled(mappingId > 0);
    QAction *actUnmark = menu.addAction("取消人工确认");
    actUnmark->setEnabled(manualConfirmed);
    QAction *actManage = menu.addAction("在映射管理中编辑…");
    actManage->setEnabled(mappingId > 0);

    QAction *chosen = menu.exec(m_view.tbw_dataverify->viewport()->mapToGlobal(pos));
    if (chosen == actCopy) {
        QApplication::clipboard()->setText(cellText);
    } else if (chosen == actMark) {
        markRowManuallyMatched(row);
    } else if (chosen == actUnmark) {
        clearRowManualMatch(row);
    } else if (chosen == actManage) {
        MappingManagerDialog dlg(m_window);
        connect(&dlg, &MappingManagerDialog::mappingsChanged, this, [this] {
            resetValidationState();
            refreshDataVerifyTable();
            updateOverviewUI();
        });
        dlg.locateMapping(mappingId);
        dlg.exec();
    }
}

void ValidationController::markRowManuallyMatched(int row)
{
    auto *noItem = m_view.tbw_dataverify->item(row, 0);
    if (!noItem)
        return;
    const int mappingId = noItem->data(Qt::UserRole).toInt();
    if (mappingId <= 0)
        return;

    // 确认门槛：人工确认将跳过自动校验规则并计入"人工确认"（不计入自动通过率）
    const QString name = m_view.tbw_dataverify->item(row, 1)
                         ? m_view.tbw_dataverify->item(row, 1)->text() : QString();
    const QString msg = name.isEmpty()
        ? "确认该点位已人工验收匹配？\n将跳过自动校验规则，单独计入\"人工确认\"。"
        : QString("确认该点位已人工验收匹配？\n点位：%1\n将跳过自动校验规则，单独计入\"人工确认\"。")
              .arg(name);
    if (QMessageBox::question(m_window, "人工确认", msg,
                              QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
        return;

    if (!DBManager::instance().setMappingManualConfirmed(
            mappingId, true, DBManager::instance().currentUsername())) {
        QMessageBox::warning(m_window, "手动标记", "写入映射状态失败。");
        return;
    }
    // 同步更新表格行内缓存的标记，否则重跑校验时读到的还是旧值
    if (noItem)
        noItem->setData(Qt::UserRole + 2, 1);
    // 重跑一致性校验：人工确认行按“✓ 人工确认”单列
    resetValidationState();
    runCoherenceCheck();
}

void ValidationController::clearRowManualMatch(int row)
{
    auto *noItem = m_view.tbw_dataverify->item(row, 0);
    if (!noItem)
        return;
    const int mappingId = noItem->data(Qt::UserRole).toInt();
    if (mappingId <= 0)
        return;

    if (!DBManager::instance().setMappingManualConfirmed(
            mappingId, false, DBManager::instance().currentUsername())) {
        QMessageBox::warning(m_window, "取消人工确认", "写入映射状态失败。");
        return;
    }
    if (noItem)
        noItem->setData(Qt::UserRole + 2, 0);
    resetValidationState();
    runCoherenceCheck();
}

QVector<IEDInfo> ValidationController::loadIedList()
{
    QVector<IEDInfo> iedList;
    auto ieds = DBManager::instance().loadIeds();
    if (ieds.isEmpty()) return iedList;

    // 一次性加载所有点，按 ied_id 分组，避免 N+1 查询
    auto allPoints = DBManager::instance().loadAllPoints();
    QMap<int, QVector<QVariantMap>> pointsByIed;
    for (const auto &pt : allPoints)
        pointsByIed[pt["ied_id"].toInt()].append(pt);

    for (const auto &row : qAsConst(ieds)) {
        IEDInfo ied;
        ied.name         = row["name"].toString();
        ied.manufacturer = row["manufacturer"].toString();
        ied.desc         = row["description"].toString();

        AccessPointInfo ap;
        ap.name     = row["access_point"].toString();
        ap.ip       = row["ip"].toString();
        ap.subnet   = row["subnet"].toString();
        ap.gateway  = row["gateway"].toString();
        ap.ipB      = row["ip_b"].toString();
        ap.subnetB  = row["subnet_b"].toString();
        ap.gatewayB = row["gateway_b"].toString();
        if (!ap.name.isEmpty())
            ied.accessPoints.append(ap);

        int iedId = row["id"].toInt();
        const auto pts = pointsByIed.value(iedId);
        for (const auto &pt : pts) {
            Point p;
            p.ldInst    = pt["ld_inst"].toString();
            p.lnClass   = pt["ln_class"].toString();
            p.lnInst    = pt["ln_inst"].toString();
            p.doName    = pt["do_name"].toString();
            p.daName    = pt["da_name"].toString();
            p.fc        = pt["fc"].toString();
            p.reference = pt["reference"].toString();
            p.desc      = pt["description"].toString();
            ied.points.append(p);
        }
        iedList.append(ied);
    }
    return iedList;
}

ValidationDataSnapshot ValidationController::buildValidationSnapshot(const QStringList &categories)
{
    ValidationDataSnapshot snapshot;
    snapshot.projectDir = m_projectContext->projectDir();
    snapshot.categories = categories;
    snapshot.scdFile = m_projectContext->scdFile();
    snapshot.rcdFile = m_projectContext->rcdFile();
    snapshot.cimeFile = m_projectContext->cimeFile();
    snapshot.excelFile = m_projectContext->excelFile();
    snapshot.ieds = loadIedList();
    snapshot.coherence.coherenceScope = hasMasterStationTable()
        ? CoherenceCheckScope::RcdToScdToMaster : CoherenceCheckScope::RcdToScd;

    auto &db = DBManager::instance();
    for (const auto &point : db.loadAllScdPoints())
        snapshot.coherence.scdEntries.append({point.reference, point.fc, point.iedName,
                                              point.ldInst, point.id, !point.daName.isEmpty()});
    for (const auto &ied : db.loadIeds())
        snapshot.coherence.iedNames.insert(ied.value("name").toString());
    QHash<int, RcdPointRecord> rcdPoints;
    for (const auto &point : db.loadAllRcdPoints())
        rcdPoints.insert(point.id, point);
    for (const auto &mapping : db.loadPointMappings(m_projectContext->projectId())) {
        if (mapping.rcdPointType != PointType::YX && mapping.rcdPointType != PointType::YC)
            continue;
        const auto point = rcdPoints.value(mapping.rcdPointId);
        CoherenceRow row;
        row.rowIndex = snapshot.coherence.coherenceRows.size();
        row.mappingId = mapping.id;
        row.manualConfirmed = mapping.manualConfirmed;
        row.rcdPointNo = mapping.rcdPointNo > 0 ? QString::number(mapping.rcdPointNo) : QString();
        row.rcdName = mapping.rcdPointName.trimmed();
        row.type = pointTypeName(mapping.rcdPointType);
        row.rcdRef = mapping.rcdReference.trimmed();
        row.mergedReferences = point.mergedReferences;
        row.mergedErrors = point.mergedErrors;
        row.scdRef = mapping.scdReference.trimmed();
        row.masterPointNo = mapping.masterPointNo > 0 ? QString::number(mapping.masterPointNo) : QString();
        row.masterName = mapping.masterPointName.trimmed();
        row.ioa = mapping.masterIoa > 0 ? QString::number(mapping.masterIoa) : QString();
        row.rcdType = mapping.rcdPointType;
        row.scdType = mapping.scdPointType;
        row.masterType = mapping.masterPointType;
        snapshot.coherence.coherenceRows.append(row);
    }
    return snapshot;
}

void ValidationController::invalidateCoherenceResults()
{
    m_coherenceValidated = false;
    m_coherenceResults.clear();
    m_coherenceMappingIds.clear();
    for (int row = 0; row < m_view.tbw_dataverify->rowCount(); ++row) {
        if (const auto *mappingItem = m_view.tbw_dataverify->item(row, 0))
            m_coherenceMappingIds.append(mappingItem->data(Qt::UserRole).toInt());
        m_view.tbw_dataverify->setItem(row, COHERENCE_STATUS_COLUMN,
                                       new QTableWidgetItem(QString()));
        for (int column = 0; column < m_view.tbw_dataverify->columnCount(); ++column) {
            if (auto *item = m_view.tbw_dataverify->item(row, column))
                item->setBackground(QBrush());
        }
    }
    updateCoherenceStats();
    updateOverviewUI();
}

void ValidationController::resetValidationState()
{
    m_session.invalidate();
    for (const auto &thread : m_threads) if (thread) thread->requestInterruption();
    m_fileValidationRunning = false;
    m_coherenceRunning = false;
    // 工程切换时移除上一工程的表格角色，避免总览从旧行重新统计出残留结果。
    m_view.tbw_dataverify->setRowCount(0);
    m_validatedCategories.clear();
    m_lastValidateResult.clear();
    m_categorizedResults.clear();
    applyFilter(); // 空缓存也必须清空明细与错误/警告标签。
    m_coherencePassCount = 0;
    m_coherenceFailCount = 0;
    m_coherenceSuspectCount = 0;
    m_coherenceDiffCount = 0;
    m_coherenceValidated = false;
    m_coherenceResults.clear();
    m_coherenceMappingIds.clear();
    m_hasBatchSnapshot = false;
    m_pendingChecks = 0;
    m_showStatsAfter = false;
    m_suppressAllChecksSummary = false;
    m_silentValidationBatch = false;
    m_coherenceColumnFilters.clear();
    m_view.le_filter_coherence->clear();
    m_view.rdo_all_page2->setChecked(true);
    if (auto *header = qobject_cast<FilterHeaderView *>(
            m_view.tbw_dataverify->horizontalHeader()))
        header->clearFilters();
    if (m_view.btn_dataverify)
        m_view.btn_dataverify->setEnabled(true);
}

void ValidationController::restoreExistingProjectValidation()
{
    if (m_projectContext->projectId() <= 0)
        return;

    // 复用按钮的完整“一键校验”编排：清理缓存、等待两项任务、
    // 统一刷新总览；仅抑制最终的汇总结果弹窗。
    onFileTypeChanged();

    const bool hasValidationFile = !m_projectContext->scdFile().isEmpty()
        || !m_projectContext->rcdFile().isEmpty()
        || !m_projectContext->cimeFile().isEmpty()
        || !m_projectContext->excelFile().isEmpty();
    if (hasValidationFile && m_view.tbw_dataverify->rowCount() > 0)
        startAllChecks(false);
}

void ValidationController::refreshValidationPage()
{
    // 文件路径与勾选状态始终刷新（不触碰表格内容）。
    onFileTypeChanged();

    // 一致性校验结果只存在于内存表格的状态列：若本轮已出结果，
    // 重建表格会将其清空（通过率变"—"、总览误统计为 0）。
    // 因此仅在尚无本轮结果时才从数据库重建；映射变更场景由
    // 映射管理对话框关闭后的重跑校验或重新打开工程覆盖。
    if (!m_coherenceValidated && !m_coherenceRunning)
        refreshDataVerifyTable();

    // 统计标签与总览依赖当前表格状态，统一在此收口刷新。
    updateCoherenceStats();
    updateOverviewUI();
}

void ValidationController::updateOverviewTop()
{
    // 左上：工程信息
    QSettings projInfo(m_projectContext->projectDir() + "/project_info.ini", QSettings::IniFormat);
    if (m_view.lbl_ov_project_name)
        m_view.lbl_ov_project_name->setText(overviewDisplayValue(projInfo.value("Info/name").toString()));
    if (m_view.lbl_ov_station_name)
        m_view.lbl_ov_station_name->setText(overviewDisplayValue(projInfo.value("Info/stationName").toString()));
    if (m_view.lbl_ov_voltage) {
        const QString storedVoltage = projInfo.value("Info/voltageLevel").toString();
        m_view.lbl_ov_voltage->setText(overviewDisplayValue(
            storedVoltage, detectVoltageLevelFromFileName(m_projectContext->scdFile())));
    }
    if (m_view.lbl_ov_manufacturer) {
        QString mfgr = projInfo.value("Info/manufacturer").toString();
        m_view.lbl_ov_manufacturer->setText(overviewDisplayValue(mfgr));
    }
    if (m_view.lbl_ov_create_time) {
        QString ct = projInfo.value("Info/createTime").toString();
        m_view.lbl_ov_create_time->setText(overviewDisplayValue(ct));
    }

    // 右上：文件状态
    auto setFileStatus = [](QLabel *lbl, const QString &path) {
        if (!lbl) return;
        if (!path.isEmpty() && QFile::exists(path))
            lbl->setText("✅ 已导入");
        else
            lbl->setText("❌ 未导入");
    };
    setFileStatus(m_view.lbl_ov_scd_status, m_projectContext->scdFile());
    setFileStatus(m_view.lbl_ov_rcd_status, m_projectContext->rcdFile());
    setFileStatus(m_view.lbl_ov_point_status, m_projectContext->excelFile());
    setFileStatus(m_view.lbl_ov_cime_status, m_projectContext->cimeFile());

    auto &db = DBManager::instance();
    auto getVer = [&](int fileType) {
        auto files = db.getProjectFiles(fileType);
        for (const auto &f : files)
            if (f["is_current"].toInt() == 1) return f["version"].toString();
        return files.isEmpty() ? QString("—") : files.first()["version"].toString();
    };
    if (m_view.lbl_ov_scd_ver)  m_view.lbl_ov_scd_ver->setText(getVer(1));
    if (m_view.lbl_ov_rcd_ver)  m_view.lbl_ov_rcd_ver->setText(getVer(2));
    // 导入时间：取四类当前文件中最近一次入库时间（无记录显示 —）。
    auto getImportTime = [&](int fileType) {
        auto files = db.getProjectFiles(fileType);
        for (const auto &f : files)
            if (f["is_current"].toInt() == 1)
                return f["create_time"].toString();
        return files.isEmpty() ? QString("—") : files.first()["create_time"].toString();
    };
    QString latestImportTime;
    for (int fileType = 1; fileType <= 4; ++fileType) {
        const QString importTime = getImportTime(fileType);
        if (importTime != QStringLiteral("—") && importTime > latestImportTime)
            latestImportTime = importTime;
    }
    if (m_view.lbl_ov_import_time)
        m_view.lbl_ov_import_time->setText(overviewDisplayValue(latestImportTime));
}

void ValidationController::updateOverviewUI()
{
    // 上半部分：工程信息 + 文件状态
    updateOverviewTop();

    // 下半部分：文件校验结果 + 一致性校验结果。
    // 只统计本轮内存中的实时结果：打开工程后静默重校完成前，
    // 不展示上一轮历史数据，避免新旧结论并存误导。
    int scdErr = 0, scdWarn = 0, scdPass = 0;
    int rcdErr = 0, rcdWarn = 0, rcdPass = 0;
    int ptErr = 0, ptWarn = 0, ptPass = 0;
    int cimeErr = 0, cimeWarn = 0, cimePass = 0;
    for (const auto &item : m_lastValidateResult.items) {
        if (item.category == ValidationCategory::Scd) {
            if (item.severity == ValidationSeverity::Error) scdErr++;
            else if (item.severity == ValidationSeverity::Warning) scdWarn++;
            else scdPass++;
        } else if (item.category == ValidationCategory::Rcd || item.category == ValidationCategory::Mapping) {
            if (item.severity == ValidationSeverity::Error) rcdErr++;
            else if (item.severity == ValidationSeverity::Warning) rcdWarn++;
            else rcdPass++;
        } else if (item.category == ValidationCategory::PointTable) {
            if (item.severity == ValidationSeverity::Error) ptErr++;
            else if (item.severity == ValidationSeverity::Warning) ptWarn++;
            else ptPass++;
        } else if (item.category == ValidationCategory::Cime) {
            if (item.severity == ValidationSeverity::Error) cimeErr++;
            else if (item.severity == ValidationSeverity::Warning) cimeWarn++;
            else cimePass++;
        }
    }
    auto fmtResult = [this](const QString &cat, int pass, int warn, int err) -> QString {
        if (!m_validatedCategories.contains(cat)) return "— 未校验";
        if (err > 0) return QString("❌ %1 条错误").arg(err);
        if (warn > 0) return QString("⚠ %1 条警告").arg(warn);
        return "✅ 通过";
    };

    // 左下：文件校验结果
    if (m_view.lbl_ov_scd_result)   m_view.lbl_ov_scd_result->setText(fmtResult("SCD", scdPass, scdWarn, scdErr));
    if (m_view.lbl_ov_rcd_result)   m_view.lbl_ov_rcd_result->setText(fmtResult("RCD", rcdPass, rcdWarn, rcdErr));
    if (m_view.lbl_ov_point_result) m_view.lbl_ov_point_result->setText(fmtResult("PointTable", ptPass, ptWarn, ptErr));
    if (m_view.lbl_ov_cime_result)  m_view.lbl_ov_cime_result->setText(fmtResult("CIME", cimePass, cimeWarn, cimeErr));
    // 本轮未出结果时显示 0，与“从未校验”状态保持一致；完成后由回调刷新。
    if (m_view.lbl_ov_file_err)
        m_view.lbl_ov_file_err->setText(
            QString::number(scdErr + rcdErr + ptErr + cimeErr));
    if (m_view.lbl_ov_file_warn)
        m_view.lbl_ov_file_warn->setText(
            QString::number(scdWarn + rcdWarn + ptWarn + cimeWarn));

    // 右下：按完整 RCD 核心行统计，不受一致性页 Radio/关键字筛选影响。
    ValidationOverviewStats coherence;
    for (int mappingId : m_coherenceMappingIds) {
        const auto it = m_coherenceResults.constFind(mappingId);
        coherence.addStatus(it == m_coherenceResults.cend()
            ? CoherenceRowResult::Status::Unchecked : it->role);
    }

    // 本轮未校验（含打开工程后台静默重校期间）时不回退历史记录，
    // 统计按 0 展示，校验完成后由线程完成回调刷新。

    if (m_view.lbl_ov_total_points) m_view.lbl_ov_total_points->setText(QString::number(coherence.total));
    if (m_view.lbl_ov_matched)      m_view.lbl_ov_matched->setText(QString::number(coherence.matched));
    if (m_view.lbl_ov_unmatched)    m_view.lbl_ov_unmatched->setText(QString::number(coherence.unmatched));
    if (m_view.lbl_ov_manual)       m_view.lbl_ov_manual->setText(QString::number(coherence.manual));
    if (m_view.lbl_ov_synthetic)
        m_view.lbl_ov_synthetic->setText(QString("%1 / %2").arg(coherence.synthetic).arg(coherence.gateway));
    if (m_view.lbl_ov_name_similar) m_view.lbl_ov_name_similar->setText(QString::number(coherence.similar));
    if (m_view.lbl_ov_name_suspect) m_view.lbl_ov_name_suspect->setText(QString::number(coherence.suspect));
    if (m_view.lbl_ov_name_diff)    m_view.lbl_ov_name_diff->setText(QString::number(coherence.different));

    // 最近一次校验时间（校验完成时写入工程 project_info.ini，跨会话可追溯）
    if (m_view.lbl_ov_check_time) {
        if (m_projectContext->projectId() > 0) {
            QSettings projInfo(m_projectContext->projectDir() + "/project_info.ini",
                               QSettings::IniFormat);
            const QString lastCheck = projInfo.value("Validation/lastCheckTime").toString();
            m_view.lbl_ov_check_time->setText(lastCheck.isEmpty() ? "—" : lastCheck);
        } else {
            m_view.lbl_ov_check_time->setText("—");
        }
    }

    // 校验结论（门槛语义：文件错误或一致性失败 → 不建议进入下一步）。
    // 仅依据本轮实时结果判定，静默重校完成前显示“— 未校验”。
    const int totalErr = scdErr + rcdErr + ptErr + cimeErr;
    const int totalWarn = scdWarn + rcdWarn + ptWarn + cimeWarn;
    const QString gate = gateText(totalErr + coherence.unmatched, totalWarn,
        coherence.total > 0 && coherence.total == coherence.matched + coherence.unmatched
            + coherence.synthetic + coherence.gateway);
    if (m_view.lbl_ov_gate_result) m_view.lbl_ov_gate_result->setText(gate);
}

void ValidationController::onFileTypeChanged()
{
    // 更新所有文件路径显示
    auto setPath = [](QLabel *lbl, const QString &path) {
        if (lbl) lbl->setText(path.isEmpty() ? "—" : path);
    };
    setPath(m_view.lbl_fv_scd_path, m_projectContext->scdFile());
    setPath(m_view.lbl_fv_rcd_path, m_projectContext->rcdFile());
    setPath(m_view.lbl_fv_cime_path, m_projectContext->cimeFile());
    setPath(m_view.lbl_fv_point_path, m_projectContext->excelFile());

    // 未导入的文件取消勾选并禁用
    auto setCheckState = [](QCheckBox *chk, const QString &path) {
        bool ok = !path.isEmpty() && QFile::exists(path);
        chk->setChecked(ok);
        chk->setEnabled(ok);
        if (!ok) chk->setToolTip("文件未导入");
        else     chk->setToolTip(path);
    };
    setCheckState(m_view.chk_fv_scd, m_projectContext->scdFile());
    setCheckState(m_view.chk_fv_rcd, m_projectContext->rcdFile());
    setCheckState(m_view.chk_fv_cime, m_projectContext->cimeFile());
    setCheckState(m_view.chk_fv_pointtable, m_projectContext->excelFile());
}

void ValidationController::runFileValidation()
{
    // 已有校验线程在跑，跳过本次请求（一键校验模式下需同步计数）
    if (m_fileValidationRunning) {
        onCheckCompleted();
        return;
    }

    // 获取选中的文件类型（先于 onFileTypeChanged 保存用户勾选状态）
    bool checkedSCD   = m_view.chk_fv_scd->isChecked();
    bool checkedRCD   = m_view.chk_fv_rcd->isChecked();
    bool checkedCIME  = m_view.chk_fv_cime->isChecked();
    bool checkedPoint = m_view.chk_fv_pointtable->isChecked();

    // 更新文件路径显示（不会改变复选框状态）
    auto setPath = [](QLabel *lbl, const QString &path) {
        if (lbl) lbl->setText(path.isEmpty() ? "—" : path);
    };
    setPath(m_view.lbl_fv_scd_path, m_projectContext->scdFile());
    setPath(m_view.lbl_fv_rcd_path, m_projectContext->rcdFile());
    setPath(m_view.lbl_fv_cime_path, m_projectContext->cimeFile());
    setPath(m_view.lbl_fv_point_path, m_projectContext->excelFile());

    // 收集所有选中的分类（使用用户实际勾选状态）
    struct FileTypeInfo {
        QString category;
        bool checked;
        QString filePath;
    };
    QVector<FileTypeInfo> types = {
        {"SCD",        checkedSCD,   m_projectContext->scdFile()},
        {"RCD",        checkedRCD,   m_projectContext->rcdFile()},
        {"CIME",       checkedCIME,  m_projectContext->cimeFile()},
        {"PointTable", checkedPoint, m_projectContext->excelFile()},
    };

    // 收集所有选中的分类
    QStringList selectedCategories;
    for (const auto &t : types) {
        if (t.checked) {
            if (t.filePath.isEmpty() || !QFile::exists(t.filePath)) {
                QMessageBox::warning(m_window, "提示",
                    QString("文件 \"%1\" 未导入或不存在").arg(t.category));
                onCheckCompleted();
                return;
            }
            selectedCategories.append(t.category);
        }
    }
    if (selectedCategories.isEmpty()) {
        QMessageBox::information(m_window, "提示", "请至少选择一个文件类型");
        onCheckCompleted();
        return;
    }

    if (!m_showStatsAfter || !m_hasBatchSnapshot) {
        m_batchSnapshot = buildValidationSnapshot(selectedCategories);
        m_hasBatchSnapshot = true;
    }

    // 任一输入重校都会使旧跨文件结果失效；同时重算计数，避免反复累加。
    ValidateResult retained;
    for (const auto &item : m_lastValidateResult.items) {
        const bool expiredMapping = item.category == ValidationCategory::Mapping
            && (selectedCategories.contains("SCD") || selectedCategories.contains("RCD"));
        if (!selectedCategories.contains(validationCategoryName(item.category)) && !expiredMapping)
            retained.addItem(item);
    }
    m_lastValidateResult = retained;
    for (const auto &category : selectedCategories) m_validatedCategories.remove(category);
    if (selectedCategories.contains(QStringLiteral("SCD"))
        || selectedCategories.contains(QStringLiteral("RCD")))
        invalidateCoherenceResults();
    // 重校开始即撤销对应明细，避免运行期间导出上一轮已失效的结果。
    m_categorizedResults["_all"] = retained.items;
    applyFilter();

    // SCD 前置判断（工程未打开 / 未解析出 IED）在主线程完成，
    // 避免把 DB 操作带进工作线程；其余重活（解析 + 校核）交给 FileValidationWorker
    QVector<IEDInfo> iedList;
    if (selectedCategories.contains("SCD")) {
        if (!DBManager::instance().isProjectOpen()) {
            m_lastValidateResult.addError(
                "SCD", "SCD900", "工程未打开",
                "SCD 校验需要先打开工程并导入 SCD 文件。",
                QFileInfo(m_projectContext->scdFile()).fileName());
        } else {
            iedList = m_batchSnapshot.ieds;
            if (iedList.isEmpty()) {
                m_lastValidateResult.addError(
                    "SCD", "SCD901", "SCD 未解析出 IED",
                    "数据库中没有 SCD 解析结果，请先在「数据导入」页导入并解析 SCD 文件。",
                    QFileInfo(m_projectContext->scdFile()).fileName());
            }
        }
    }

    // 工作线程解析 + 校验（AsyncUtil 统一管理进度框/线程/自动释放）
    m_fileValidationRunning = true;

    const auto h = m_silentValidationBatch
        ? AsyncUtil::spawnSilentWorker<FileValidationWorker>(m_window, m_batchSnapshot)
        : AsyncUtil::spawnWorker<FileValidationWorker>(m_window, "正在校验文件...",
              m_batchSnapshot);
    const auto ticket = m_session.ticket(m_projectContext->projectDir());
    m_threads.append(h.thread);
    connect(h.worker, &FileValidationWorker::finished, this,
            [this, h, selectedCategories, ticket](const ValidateResult &result) {
        if (!m_session.accepts(ticket, m_projectContext->projectDir())) {
            AsyncUtil::finishWorker(h.progress, h.thread);
            return;
        }
        onFileValidationFinished(result, selectedCategories, h.progress, h.thread);
    });
    updateOverviewUI();

    h.thread->start();
}

void ValidationController::onFileValidationFinished(
    const ValidateResult &result, const QStringList &selectedCategories,
    QProgressDialog *progress, QThread *thread)
{
    m_fileValidationRunning = false;
    AsyncUtil::finishWorker(progress, thread);

    // 合并工作线程结果到缓存
    for (const auto &item : result.items)
        m_lastValidateResult.addItem(item);

    // 记录已校验的分类
    for (const auto &cat : selectedCategories)
        m_validatedCategories.insert(cat);

    // 从缓存结果中筛选所有选中类型的条目
    QVector<ValidateItem> items;
    for (const auto &item : m_lastValidateResult.items) {
        if (selectedCategories.contains(validationCategoryName(item.category))
            || (item.category == ValidationCategory::Mapping && selectedCategories.contains("SCD")
                && selectedCategories.contains("RCD")))
            items.append(item);
    }

    // 更新统计
    int err = 0, warn = 0, info = 0;
    for (const auto &item : items) {
        if (item.severity == ValidationSeverity::Error) err++;
        else if (item.severity == ValidationSeverity::Warning) warn++;
        else info++;
    }
    m_view.lbl_fv_err->setText(QString::number(err));
    m_view.lbl_fv_warn->setText(QString::number(warn));
    m_view.lbl_fv_info->setText(QString::number(info));
    // 校验结果不入库，仅刷新最近校验时间供总览追溯
    touchLastCheckTime();

    // 缓存条目供筛选使用
    m_categorizedResults.clear();
    m_categorizedResults["_all"] = m_lastValidateResult.items;

    // 应用当前筛选条件
    applyFilter();
    // 同步刷新总览页（文件校验结果可能已变化）
    updateOverviewUI();

    onCheckCompleted();
}

void ValidationController::applyFilter()
{
    QVector<ValidateItem> allItems = m_categorizedResults.value("_all");

    // 文件类型筛选
    QString categoryFilter;
    switch (m_view.cmb_filter_type->currentIndex()) {
    case 1: categoryFilter = "SCD"; break;
    case 2: categoryFilter = "RCD"; break;
    case 3: categoryFilter = "CIME"; break;
    case 4: categoryFilter = "PointTable"; break;
    default: break; // "全部"
    }

    // 关键字筛选
    QString keyword = m_view.le_filter_file->text().trimmed();

    // 组合筛选
    QVector<ValidateItem> filtered;
    for (const auto &item : allItems) {
        const QString categoryName = validationCategoryName(item.category);
        if (!categoryFilter.isEmpty() && categoryName != categoryFilter
            && !(categoryFilter == "RCD" && item.category == ValidationCategory::Mapping))
            continue;

        if (!keyword.isEmpty()) {
            bool matched = categoryName.contains(keyword, Qt::CaseInsensitive) ||
                           item.pointType.contains(keyword, Qt::CaseInsensitive) ||
                           validationSeverityName(item.severity).contains(keyword, Qt::CaseInsensitive) ||
                           item.code.contains(keyword, Qt::CaseInsensitive) ||
                           item.objectName.contains(keyword, Qt::CaseInsensitive) ||
                           item.description.contains(keyword, Qt::CaseInsensitive);
            if (!matched) continue;
        }

        filtered.append(item);
    }

    // 更新统计（根据当前筛选结果，Info 一并计入并在表格中展示）
    int fvErr = 0, fvWarn = 0, fvInfo = 0;
    for (const auto &item : filtered) {
        if (item.severity == ValidationSeverity::Error) fvErr++;
        else if (item.severity == ValidationSeverity::Warning) fvWarn++;
        else fvInfo++;
    }
    m_view.lbl_fv_err->setText(QString::number(fvErr));
    m_view.lbl_fv_warn->setText(QString::number(fvWarn));
    m_view.lbl_fv_info->setText(QString::number(fvInfo));

    // 重建表格
    m_view.tbw_fv_problems->setRowCount(0);
    for (const auto &item : filtered) {
        int row = m_view.tbw_fv_problems->rowCount();
        m_view.tbw_fv_problems->insertRow(row);

        m_view.tbw_fv_problems->setItem(row, 0, new QTableWidgetItem(validationCategoryName(item.category)));
        // 数据类型列
        QString pt = item.pointType.isEmpty() ? "—" : item.pointType;
        m_view.tbw_fv_problems->setItem(row, 1, new QTableWidgetItem(pt));
        auto *levelItem = new QTableWidgetItem(validationSeverityName(item.severity));
        levelItem->setForeground(item.severity == ValidationSeverity::Error ? Qt::red
                                : item.severity == ValidationSeverity::Warning ? QColor(255, 165, 0)
                                : Qt::darkGray);
        m_view.tbw_fv_problems->setItem(row, 2, levelItem);
        m_view.tbw_fv_problems->setItem(row, 3, new QTableWidgetItem(item.code));
        m_view.tbw_fv_problems->setItem(row, 4, new QTableWidgetItem(item.objectName));

        // 描述列：点位[点号] + 描述
        QString desc;
        if (item.lineNumber > 0)
            desc = QString("点位[%1] ").arg(item.lineNumber);
        desc += item.description;
        m_view.tbw_fv_problems->setItem(row, 5, new QTableWidgetItem(desc));
    }
    resizeTableColumnsToContents(m_view.tbw_fv_problems);
}
