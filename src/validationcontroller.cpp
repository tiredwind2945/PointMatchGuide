#include "validationcontroller.h"

#include "mainwindow.h"
#include "ui_mainwindow.h"
#include "dbmanager.h"
#include "mappingmanagerdialog.h"
#include "xlsxparser.h"
#include "rcdparser.h"
#include "cimeparser.h"
#include "powerdictmanager.h"
#include "powerpointenginepro.h"
#include "include/constexpr_string.h"
#include "validate/validator_manager.h"
#include "logging/logcategories.h"
#include "filediffdialog.h"
#include "refmatcher.h"

#include <QMessageBox>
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
#include <QTimer>
#include <QProgressDialog>
#include <QCoreApplication>

ValidationController::ValidationController(Ui::MainWindow *ui, MainWindow *window)
    : ui(ui)
    , m_window(window)
{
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
    // 总览页面 (tab_vertify)
    connect(ui->btn_dataverify, &QPushButton::clicked, this, &ValidationController::runAllChecks);

    // 文件校验页 (tab_vertifyfile)
    connect(ui->btn_vertify_file, &QPushButton::clicked, this, &ValidationController::runFileValidation);
    connect(ui->btn_export_file, &QPushButton::clicked, this, [=](){
        if (ui->tbw_fv_problems->rowCount() == 0) {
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
            for (int r = 0; r < ui->tbw_fv_problems->rowCount(); ++r) {
                auto *catItem = ui->tbw_fv_problems->item(r, 0); // 分类
                auto *lvItem  = ui->tbw_fv_problems->item(r, 2); // 级别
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
            QStringList allCats = {"SCD", "RCD", "CIME", "PointTable"};
            for (const auto &cat : allCats) {
                QVariantMap cm;
                cm["Error"]   = catLevelCnt.value(cat).value("Error", 0);
                cm["Warning"] = catLevelCnt.value(cat).value("Warning", 0);
                cm["Info"]    = catLevelCnt.value(cat).value("Info", 0);
                catsMap[cat] = cm;
            }
            fvStats["cats"] = catsMap;

            XlsxParser::exportValidationReport(savePath, ui->tbw_fv_problems, fvStats);
        }
        QMessageBox::information(m_window, "提示", "校验报告已导出");
        QFileInfo info(savePath);
        QSettings().setValue("LastOpenDir", info.absolutePath());
    });
    // SCD / RCD 文件版本对比
    connect(ui->btn_file_diff, &QPushButton::clicked, this, [this]() {
        FileDiffDialog dlg(m_window);
        dlg.exec();
    });
    connect(ui->cmb_filter_type, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &ValidationController::applyFilter);
    connect(ui->le_filter_file, &QLineEdit::textChanged,
            this, &ValidationController::applyFilter);

    // 一致性校验页 (tab_verifycoherence)
    connect(ui->btn_verify_coherence, &QPushButton::clicked, this, &ValidationController::runCoherenceCheck);
    connect(ui->btn_export_coherence, &QPushButton::clicked, this, [=](){
        QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
        QString savePath = QFileDialog::getSaveFileName(m_window, tr("保存校验结果"), lastDir + "/校验结果.xlsx", "Excel文件(*.xlsx)");
        if(!savePath.isEmpty()) {
            // 收集统计数据（与页面口径一致：通过/失败/人工确认/合成点/未检 按类型分类）
            int total[5] = {0}, pass[5] = {0}, fail[5] = {0};
            int manual[5] = {0}, synthetic[5] = {0}, unchecked[5] = {0};
            for (int r = 0; r < ui->tbw_dataverify->rowCount(); ++r) {
                if (ui->tbw_dataverify->isRowHidden(r)) continue;
                auto *typeItem = ui->tbw_dataverify->item(r, 2);
                auto *stItem   = ui->tbw_dataverify->item(r, 8);
                if (!typeItem) continue;
                int type = typeItem->data(Qt::UserRole).toInt();
                if (type == 0)
                    type = typeItem->data(Qt::UserRole + 1).toInt();
                if (type < 1 || type > 4)
                    continue;   // 未知类型不计入统计（表内仍保留）
                total[type]++;
                if (!stItem) { unchecked[type]++; continue; }
                const QString role = stItem->data(Qt::UserRole).toString();
                if (role == "pass") {
                    pass[type]++;
                } else if (role == "manual") {
                    manual[type]++;
                } else if (role == "synthetic") {
                    synthetic[type]++;
                } else if (role == "diff" || role == "suspect") {
                    fail[type]++;
                } else {
                    unchecked[type]++;
                }
            }
            QVariantMap stats;
            const char *keys[2] = {"yx", "yc"};
            for (int t = 1; t <= 2; ++t) {
                const QString k(keys[t - 1]);
                stats[k + "Total"]     = total[t];
                stats[k + "Pass"]      = pass[t];
                stats[k + "Fail"]      = fail[t];
                stats[k + "Manual"]    = manual[t];
                stats[k + "Synthetic"] = synthetic[t];
                stats[k + "Unchecked"] = unchecked[t];
            }
            // 工程名从工程信息文件读取，避免依赖窗口标题字符串
            QSettings projInfo(m_window->projectDir() + "/project_info.ini",
                               QSettings::IniFormat);
            stats["projectName"] = projInfo.value("Info/name").toString();
            stats["scdFile"]   = m_window->scdFile();
            stats["rcdFile"]   = m_window->rcdFile();
            stats["excelFile"] = m_window->excelFile();

            XlsxParser::exportCoherenceReport(savePath, ui->tbw_dataverify, stats);
            QMessageBox::information(m_window, "提示", "校验结果导出成功！");
            QFileInfo info(savePath);
            QSettings().setValue("LastOpenDir", info.absolutePath());
        }
    });
    // 点映射人工修正入口
    connect(ui->btn_mapping_manage, &QPushButton::clicked, this, [this]() {
        if (!DBManager::instance().isProjectOpen()) {
            QMessageBox::information(m_window, "映射管理", "请先打开工程！");
            return;
        }
        MappingManagerDialog dlg(m_window);
        dlg.exec();
    });

    // 点位映射表
    ui->tbw_dataverify->setColumnCount(WISCOM::VAR::LBL_TABLEHEADERS_COHERENCE.size());
    ui->tbw_dataverify->setHorizontalHeaderLabels(WISCOM::VAR::LBL_TABLEHEADERS_COHERENCE);
    ui->tbw_dataverify->verticalHeader()->setVisible(true);
    ui->tbw_dataverify->setAlternatingRowColors(true);
    ui->tbw_dataverify->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->tbw_dataverify->setEditTriggers(QAbstractItemView::DoubleClicked);
    ui->tbw_dataverify->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    ui->tbw_dataverify->horizontalHeader()->setStretchLastSection(true);
    ui->tbw_dataverify->setEditTriggers(QAbstractItemView::NoEditTriggers);
    // 右键表头：选择显示/隐藏列
    setupColumnHideMenu(ui->tbw_dataverify, WISCOM::VAR::LBL_TABLEHEADERS_COHERENCE);

    // 表格体右键菜单：手动标记该点位已匹配（人工确认）
    ui->tbw_dataverify->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(ui->tbw_dataverify, &QTableWidget::customContextMenuRequested,
            this, &ValidationController::onDataVerifyContextMenu);

    // 文件校验表格也加同样的功能
    setupColumnHideMenu(ui->tbw_fv_problems, {"分类", "数据类型", "等级", "错误码", "对象", "描述"});

    // 过滤：Radio 切换 + 关键字搜索
    connect(ui->rdo_all_page2, &QRadioButton::toggled, this, [=](bool checked){
        if(checked) applyCoherenceFilter();
    });
    connect(ui->rdo_yx_page2, &QRadioButton::toggled, this, [=](bool checked){
        if(checked) applyCoherenceFilter();
    });
    connect(ui->rdo_yc_page2, &QRadioButton::toggled, this, [=](bool checked){
        if(checked) applyCoherenceFilter();
    });
    connect(ui->rdo_yk_page2, &QRadioButton::toggled, this, [=](bool checked){
        if(checked) applyCoherenceFilter();
    });
    connect(ui->rdo_yt_page2, &QRadioButton::toggled, this, [=](bool checked){
        if(checked) applyCoherenceFilter();
    });
    connect(ui->le_filter_coherence, &QLineEdit::textChanged, this, [=](const QString &) {
        applyCoherenceFilter();
    });

    // 单击（延迟）显示 Reference 详情；双击定位到映射管理，避免两个弹窗同时弹出
    connect(ui->tbw_dataverify, &QTableWidget::cellClicked, this, [this](int row, int) {
        m_detailRow = row;
        QTimer::singleShot(250, this, [this]() {
            if (m_detailRow >= 0) {
                const int r = m_detailRow;
                m_detailRow = -1;
                showReferenceDetail(r);
            }
        });
    });
    connect(ui->tbw_dataverify, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        m_detailRow = -1;   // 取消单击延迟详情
        auto *noItem = ui->tbw_dataverify->item(row, 0);
        const int mappingId = noItem ? noItem->data(Qt::UserRole).toInt() : 0;
        MappingManagerDialog dlg(m_window);
        if (mappingId > 0)
            dlg.locateMapping(mappingId);
        dlg.exec();
    });
}

void ValidationController::showReferenceDetail(int row)
{
    auto *refItem = ui->tbw_dataverify->item(row, 5);
    if (!refItem)
        return;
    const QString ref = refItem->text().trimmed();
    if (ref.isEmpty())
        return;

    QString iedName, ldInst, lnClass, fc, doName, daName;
    const int slash1 = ref.indexOf('/');
    if (slash1 > 0) {
        iedName = ref.left(slash1);
        QString rest = ref.mid(slash1 + 1);
        const int slash2 = rest.indexOf('/');
        const int dollar = rest.indexOf('$');
        if (slash2 > 0 && (dollar < 0 || slash2 < dollar)) {
            ldInst = rest.left(slash2);
            rest = rest.mid(slash2 + 1);
        } else if (dollar > 0) {
            ldInst = rest.left(dollar);
            rest = rest.mid(dollar);
        }
        QStringList parts = rest.split('$', Qt::SkipEmptyParts);
        if (parts.size() >= 1) {
            static const QStringList fcKeys = {"ST","MX","CO","SP","SG","SE","RP","BR","LG"};
            if (lnClass.isEmpty() && !fcKeys.contains(parts[0])) {
                lnClass = parts[0];
                parts.removeFirst();
            }
            if (parts.size() >= 1) fc = parts[0];
            if (parts.size() >= 2) doName = parts[1];
            if (parts.size() >= 3) daName = parts[2];
        }
    }

    QString detail;
    detail += QString("Reference:\n%1\n\n").arg(ref);
    if (!iedName.isEmpty()) detail += QString("IED:\n%1\n\n").arg(iedName);
    if (!ldInst.isEmpty())  detail += QString("LDevice:\n%1\n\n").arg(ldInst);
    if (!lnClass.isEmpty()) detail += QString("LN:\n%1\n\n").arg(lnClass);
    if (!fc.isEmpty())      detail += QString("FC:\n%1\n\n").arg(fc);
    if (!doName.isEmpty())  detail += QString("DO:\n%1\n\n").arg(doName);
    if (!daName.isEmpty())  detail += QString("DA:\n%1").arg(daName);
    QMessageBox::information(m_window, "点位详情", detail);
}

void ValidationController::refreshDataVerifyTable(){
    ui->tbw_dataverify->setRowCount(0);

    if (!DBManager::instance().isProjectOpen() || m_window->projectId() <= 0) {
        qDebug() << "No project open.";
        return;
    }

    auto typeToString = [](int type) -> QString {
        switch (type) {
            case 1: return "遥信";
            case 2: return "遥测";
            case 3: return "遥控";
            case 4: return "遥调";
            default: return QString("未知(%1)").arg(type);
        }
    };

    // 直接以 point_mapping（自动对点实际执行的映射）为基准构建表格，
    // 保证静态校验看到的就是对点闭环会跑的关联，不再重复匹配原始表
    const auto mappings = DBManager::instance().loadPointMappings(m_window->projectId());
    for (const auto &m : mappings) {
        const int row = ui->tbw_dataverify->rowCount();
        ui->tbw_dataverify->insertRow(row);
        // 主站点号格同时携带映射 id 与映射状态，供右键“人工确认”使用
        auto *noItem = new QTableWidgetItem(
            m.masterPointNo > 0 ? QString::number(m.masterPointNo) : "");
        noItem->setData(Qt::UserRole, m.id);
        noItem->setData(Qt::UserRole + 1, m.mappingStatus);
        noItem->setData(Qt::UserRole + 2, m.manualConfirmed ? 1 : 0);
        ui->tbw_dataverify->setItem(row, 0, noItem);
        ui->tbw_dataverify->setItem(row, 1, new QTableWidgetItem(m.masterPointName));
        auto *typeItem = new QTableWidgetItem(typeToString(
            m.masterPointType != 0 ? m.masterPointType : m.scdPointType));
        // 携带两侧原始类型，供"类型一致性"检查使用
        typeItem->setData(Qt::UserRole, m.masterPointType);
        typeItem->setData(Qt::UserRole + 1, m.scdPointType);
        ui->tbw_dataverify->setItem(row, 2, typeItem);
        ui->tbw_dataverify->setItem(row, 3, new QTableWidgetItem(
            m.masterIoa > 0 ? QString::number(m.masterIoa) : ""));
        ui->tbw_dataverify->setItem(row, 4, new QTableWidgetItem(m.rcdPointName));
        auto *rcdRefItem = new QTableWidgetItem(m.rcdReference);
        rcdRefItem->setToolTip(m.rcdReference);
        ui->tbw_dataverify->setItem(row, 5, rcdRefItem);
        auto *scdRefItem = new QTableWidgetItem(m.scdReference);
        scdRefItem->setToolTip(m.scdReference);
        ui->tbw_dataverify->setItem(row, 6, scdRefItem);
        ui->tbw_dataverify->setItem(row, 7, new QTableWidgetItem(m.iedName));
    }

    ui->tbw_dataverify->resizeColumnsToContents();
    // 重建后重应用当前筛选（radio/关键字），避免新表全量显示导致统计口径错乱
    applyCoherenceFilter();
}

void ValidationController::applyCoherenceFilter()
{
    const QString keyword = ui->le_filter_coherence->text().trimmed();
    for (int row = 0; row < ui->tbw_dataverify->rowCount(); ++row) {
        bool show = true;
        const QString type = ui->tbw_dataverify->item(row, 2)
                             ? ui->tbw_dataverify->item(row, 2)->text() : QString();
        if (ui->rdo_yx_page2->isChecked() && type != "遥信") show = false;
        if (ui->rdo_yc_page2->isChecked() && type != "遥测") show = false;
        if (ui->rdo_yk_page2->isChecked() && type != "遥控") show = false;
        if (ui->rdo_yt_page2->isChecked() && type != "遥调") show = false;
        if (show && !keyword.isEmpty()) {
            bool kwMatch = false;
            for (int col = 0; col < ui->tbw_dataverify->columnCount(); ++col) {
                auto *item = ui->tbw_dataverify->item(row, col);
                if (item && item->text().contains(keyword, Qt::CaseInsensitive)) {
                    kwMatch = true;
                    break;
                }
            }
            if (!kwMatch) show = false;
        }
        ui->tbw_dataverify->setRowHidden(row, !show);
    }
    updateCoherenceStats();
}

void ValidationController::runAllChecks(){
    m_validatedCategories.clear();
    m_lastValidateResult.clear();
    // 触发文件校验页的校验（点 btn_vertify_file 的 click）
    ui->btn_vertify_file->click();
    // 触发一致性校验页的校验（点 btn_verify_coherence 的 click）
    ui->btn_verify_coherence->click();
    // 刷新校验总览页 UI（数据已由上述两个按钮的 slot 更新完毕）
    updateOverviewUI();

    // 统计弹窗
    int fileErr = 0, fileWarn = 0;
    for (const auto &item : m_lastValidateResult.items) {
        if (item.level == "Error")   fileErr++;
        else if (item.level == "Warning") fileWarn++;
    }
    int cohPass = 0, cohFail = 0;
    if (ui->tbw_dataverify->columnCount() > 8) {
        for (int r = 0; r < ui->tbw_dataverify->rowCount(); ++r) {
            if (ui->tbw_dataverify->isRowHidden(r)) continue;
            auto *si = ui->tbw_dataverify->item(r, 8);
            if (!si) continue;
            const QString role = si->data(Qt::UserRole).toString();
            if (role == "pass") cohPass++;
            else if (role == "diff" || role == "suspect") cohFail++;
        }
    }
    QString msg;
    msg += QString("📄 文件校验：%1 条错误，%2 条警告\n").arg(fileErr).arg(fileWarn);
    msg += QString("🔗 一致性校验：%1 匹配，%2 不匹配")
               .arg(cohPass).arg(cohFail);
    qCInfo(logValidate, "校验完成 文件错误=%d 警告=%d 一致性匹配=%d 不匹配=%d",
           fileErr, fileWarn, cohPass, cohFail);
    // 校验结论（门槛语义：存在错误时建议先修复）
    QString gate = "— 未校验";
    if (!m_validatedCategories.isEmpty() || cohPass > 0 || cohFail > 0) {
        if (fileErr > 0 || cohFail > 0)
            gate = "❌ 存在错误，建议修复后再进行模拟/对点";
        else if (fileWarn > 0)
            gate = "⚠ 存在警告，建议确认";
        else
            gate = "✅ 可进入下一步";
    }
    msg += "\n校验结论：" + gate;
    QMessageBox::information(m_window, "校验完成", msg);
}

void ValidationController::updateCoherenceStats()
{
    int total = 0, checkedCount = 0, passCount = 0, failCount = 0;
    int syntheticCount = 0, manualCount = 0;
    int suspectCount = 0, diffCount = 0;
    int typePass[5] = {0}, typeFail[5] = {0};
    int failNoScd = 0, failName = 0, failRef = 0, failType = 0, failOther = 0;
    int yxCount = 0, ycCount = 0;

    for (int row = 0; row < ui->tbw_dataverify->rowCount(); ++row) {
        if (ui->tbw_dataverify->isRowHidden(row)) continue;
        total++;
        auto *typeItem = ui->tbw_dataverify->item(row, 2);
        auto *statusItem = ui->tbw_dataverify->item(row, 8);
        // 类型：优先主站类型，其次 SCD 类型（1遥信 2遥测 3遥控 4遥调）
        int type = 0;
        if (typeItem) {
            type = typeItem->data(Qt::UserRole).toInt();
            if (type == 0)
                type = typeItem->data(Qt::UserRole + 1).toInt();
            if (typeItem->text() == "遥信") yxCount++;
            else if (typeItem->text() == "遥测") ycCount++;
        }
        if (!statusItem)
            continue;
        const QString role = statusItem->data(Qt::UserRole).toString();
        if (role == "pass") {
            checkedCount++; passCount++;
            if (type >= 1 && type <= 4) typePass[type]++;
        } else if (role == "synthetic") {
            syntheticCount++;
        } else if (role == "manual") {
            manualCount++;   // 人工确认：不计入自动通过率/失败
        } else if (role == "diff" || role == "suspect") {
            checkedCount++; failCount++;
            if (type >= 1 && type <= 4) typeFail[type]++;
            if (role == "diff") diffCount++;
            else suspectCount++;
            // 失败原因分布（与状态文本解耦，来自 UserRole+1 的结构化原因）
            const QStringList reasons =
                statusItem->data(Qt::UserRole + 1).toString().split('|', Qt::SkipEmptyParts);
            for (const QString &r : reasons) {
                if (r.contains("无SCD")) failNoScd++;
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

    // 分类型通过率（仅遥信/遥测）：百分比 = 通过/(通过+失败)，括号内 = 通过/已检
    const QStringList typeNames = {"", "遥信", "遥测"};
    QStringList typeRates;
    for (int t = 1; t <= 2; ++t) {
        const int denom = typePass[t] + typeFail[t];
        const QString rateText = denom > 0
            ? QString("%1%").arg(100.0 * typePass[t] / denom, 0, 'f', 1) : "—";
        // 括号内 = 通过/已检（与百分比口径一致；合成点另行列示）
        typeRates << QString("%1 %2（%3/%4）")
                         .arg(typeNames[t], rateText)
                         .arg(typePass[t]).arg(denom);
    }
    if (ui->lbl_ci_rate_types)
        ui->lbl_ci_rate_types->setText(typeRates.join("　　"));
    if (ui->lbl_ci_synthetic)
        ui->lbl_ci_synthetic->setText(
            QString("合成点：%1（不计入通过率）").arg(syntheticCount));
    if (ui->lbl_ci_manual)
        ui->lbl_ci_manual->setText(QString("人工确认：%1").arg(manualCount));
    if (ui->lbl_ci_breakdown)
        ui->lbl_ci_breakdown->setText(
            QString("失败构成：无SCD %1，名称 %2，引用 %3，类型 %4，其他 %5")
                .arg(failNoScd).arg(failName).arg(failRef).arg(failType).arg(failOther));

    ui->lbl_ci_total->setText(QString("总数：%1（已检 %2）").arg(total).arg(checkedCount));
    ui->lbl_ci_yx->setText(QString("遥信：%1").arg(yxCount));
    ui->lbl_ci_yc->setText(QString("遥测：%1").arg(ycCount));
    ui->lbl_ci_pass->setText(QString("通过：%1").arg(passCount));
    ui->lbl_ci_fail->setText(QString("失败：%1").arg(failCount));
    ui->lbl_ci_rate->setText(rate > 0 ? QString("通过率：%1%").arg(rate, 0, 'f', 1) : "通过率：—");
}

void ValidationController::runCoherenceCheck()
{
    // 清空状态列 (Col 8)
    int statusCol = 8;
    for(int row = 0; row < ui->tbw_dataverify->rowCount(); ++row) {
        ui->tbw_dataverify->setItem(row, statusCol, new QTableWidgetItem(""));
        for(int col = 0; col < ui->tbw_dataverify->columnCount(); ++col) {
            QTableWidgetItem *it = ui->tbw_dataverify->item(row, col);
            if (it)
                it->setBackground(Qt::white);
        }
    }

    // 若表格为空，尝试刷新
    if (ui->tbw_dataverify->rowCount() == 0) {
        refreshDataVerifyTable();
    }
    if (ui->tbw_dataverify->rowCount() == 0) {
        updateCoherenceStats();
        QMessageBox::warning(m_window, "提示", "表格为空，请先在「数据导入」页导入文件。");
        return;
    }

    // 电力词典已打入 Qt 资源（:/dict），随程序打包，不依赖运行目录
    PowerDictManager::instance().loadFromResources();
    PowerPointEnginePro::init();

    int passCount = 0, failCount = 0, syntheticCount = 0, manualCount = 0;

    // 大数据量校验进度反馈（点表上万行时名称匹配较耗时，避免界面无响应）
    QProgressDialog progress(QStringLiteral("正在执行一致性校验..."), QString(),
                             0, ui->tbw_dataverify->rowCount(), m_window);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(300);
    progress.setValue(0);

    if (m_window->projectId() <= 0) {
        updateCoherenceStats();
        QMessageBox::warning(m_window, "错误", "工程未打开");
        return;
    }

    for (int row = 0; row < ui->tbw_dataverify->rowCount(); ++row) {
        if (row % 50 == 0) {
            progress.setValue(row);
            QCoreApplication::processEvents();
        }
        // 列布局: 0=主站点号  1=主站点名称  2=类型  3=IOA  4=RCD点名
        //          5=RCD Reference  6=SCD Reference  7=IED名称  8=校验结果
        // 本页"人工确认"过的映射（manual_confirmed）直接判定为已确认，跳过自动规则；
        // 与映射管理里的 MANUAL 状态解耦：人工修正过的映射仍走自动校验
        auto *noItem = ui->tbw_dataverify->item(row, 0);
        const bool manualConfirmed = noItem
            && noItem->data(Qt::UserRole + 2).toInt() != 0;
        if (manualConfirmed) {
            auto *stItem = new QTableWidgetItem("✓ 人工确认");
            stItem->setForeground(QColor(0, 90, 180));
            stItem->setData(Qt::UserRole, "manual");
            stItem->setData(Qt::UserRole + 1, "人工确认");
            ui->tbw_dataverify->setItem(row, statusCol, stItem);
            manualCount++;
            continue;
        }
        auto cellText = [&](int col) -> QString {
            auto *it = ui->tbw_dataverify->item(row, col);
            return it ? it->text().trimmed() : QString();
        };
        auto typeName = [](int t) -> QString {
            switch (t) {
            case 1: return "遥信";
            case 2: return "遥测";
            case 3: return "遥控";
            case 4: return "遥调";
            default: return QString("未知(%1)").arg(t);
            }
        };

        QString masterName = cellText(1);  // 主站点名称
        const QString type = cellText(2);  // 类型（遥控/遥调为主站↔SCD 直连）
        QString rcdName    = cellText(4);  // RCD点名
        const QString rcdRef = cellText(5); // RCD Reference
        QString scdRef     = cellText(6);  // SCD Reference

        // 合成点判定：RCD 中的合并计算/虚装置点没有真实 SCD 实体，
        // 单列提示、不计入通过率（DST/NULL 引用或"复合信号虚装置"描述）
        const bool synthetic = (type == "遥信" || type == "遥测")
            && (rcdRef.isEmpty() || rcdRef == "NULL" || rcdRef.startsWith("DST")
                || rcdName.contains("复合信号虚装置") || rcdName.contains("合成"));

        QStringList errors;
        QStringList notes;   // 通过但附加说明（如引用归一化匹配）

        // 1. 检查是否有主站关联
        if (masterName.isEmpty()) {
            errors << "无主站关联";
        }
        // 2. 检查是否有 SCD 关联
        if (scdRef.isEmpty()) {
            errors << "无SCD对应点";
        }
        // 3. 遥信/遥测要求 RCD 关联（遥控/遥调为直连映射，不要求 RCD）
        if (type != "遥控" && type != "遥调" && rcdName.isEmpty()) {
            errors << "无RCD对应点";
        }
        // 4. 是否有关联 IOA
        if (cellText(3).isEmpty()) {
            errors << "无对应IOA";
        }

        // 5. 类型一致性：主站定义类型 vs SCD 关联点类型
        if (auto *typeItem = ui->tbw_dataverify->item(row, 2)) {
            const int masterType = typeItem->data(Qt::UserRole).toInt();
            const int scdType = typeItem->data(Qt::UserRole + 1).toInt();
            if (masterType > 0 && scdType > 0 && masterType != scdType) {
                errors << QString("类型不一致(主站=%1,SCD=%2)")
                              .arg(typeName(masterType), typeName(scdType));
            }
        }

        // 6. 引用关联强度：RCD Reference 与 SCD Reference 的匹配方式
        // 注意：SCD 与 RCD 的 reference 结构天然不同（$ 展开/点号、粒度差异），
        // 精确/归一化/前缀三种都算合法关联——只对"三种都不匹配"判失败。
        if (!rcdRef.isEmpty() && !scdRef.isEmpty()) {
            if (rcdRef == scdRef) {
                // 精确匹配
            } else if (RefMatcher::normalizeRcdRef(rcdRef) == scdRef) {
                notes << "引用归一化匹配";
            } else {
                const QString prefix = RefMatcher::extractLikePrefix(rcdRef);
                if (!prefix.isEmpty() && scdRef.startsWith(prefix))
                    notes << "引用近似匹配";   // 结构不同构时的正常匹配，仅提示
                else
                    errors << "引用不匹配";
            }
        }

        // 7. 主站名称与 RCD 名称相似度
        // RCD 描述常带装置前缀（"装置名_NULL_信号名"），先剥离前缀再比，
        // 否则前缀噪音会显著拉低相似度
        QString rcdNameForMatch = rcdName;
        const int nullPos = rcdNameForMatch.indexOf("_NULL_");
        if (nullPos >= 0)
            rcdNameForMatch = rcdNameForMatch.mid(nullPos + 6);
        if (!masterName.isEmpty() && !rcdName.isEmpty()) {
            double score = PowerPointEnginePro::match(masterName, rcdNameForMatch);
            if (score < 0.2) {
                errors << QString("名称不匹配(%1%)").arg(score * 100, 0, 'f', 0);
            }
        }

        // 结构化结果存 UserRole：pass / diff（名称不匹配）/ suspect（其他缺项），
        // UserRole+1 存失败原因（| 分隔），供"失败构成"统计使用
        if (synthetic) {
            auto *stItem = new QTableWidgetItem("◌ 合成点（无SCD实体）");
            stItem->setForeground(Qt::gray);
            stItem->setData(Qt::UserRole, "synthetic");
            stItem->setData(Qt::UserRole + 1, "合成点");
            ui->tbw_dataverify->setItem(row, statusCol, stItem);
            syntheticCount++;
            continue;
        }
        if (errors.isEmpty()) {
            auto *stItem = new QTableWidgetItem(
                notes.isEmpty() ? "√ 匹配" : "√ 匹配（" + notes.join("；") + "）");
            stItem->setForeground(Qt::darkGreen);
            stItem->setData(Qt::UserRole, "pass");
            stItem->setData(Qt::UserRole + 1, QString());
            ui->tbw_dataverify->setItem(row, statusCol, stItem);
            passCount++;
        } else {
            auto *stItem = new QTableWidgetItem("× " + errors.join("; "));
            stItem->setForeground(Qt::red);
            stItem->setData(Qt::UserRole,
                errors.contains("名称不匹配") ? "diff" : "suspect");
            stItem->setData(Qt::UserRole + 1, errors.join("|"));
            ui->tbw_dataverify->setItem(row, statusCol, stItem);
            // 失败行整行浅红背景（普通样式，不做闪烁动画）
            const QColor rowRed(255, 218, 218);
            for (int col = 0; col < ui->tbw_dataverify->columnCount(); ++col) {
                if (auto *it = ui->tbw_dataverify->item(row, col))
                    it->setBackground(rowRed);
            }
            failCount++;
        }
    }

    progress.setValue(ui->tbw_dataverify->rowCount());
    ui->tbw_dataverify->resizeColumnsToContents();
    updateCoherenceStats();
    // 一致性校验结果入库（供总览追溯最近校验时间）
    if (m_window->projectId() > 0) {
        int totalRows = 0;
        for (int r = 0; r < ui->tbw_dataverify->rowCount(); ++r)
            if (!ui->tbw_dataverify->isRowHidden(r)) totalRows++;
        ValidationRecord rec;
        rec.checkType = "coherence";
        rec.errCount = failCount;
        rec.warnCount = 0;
        rec.infoCount = 0;
        rec.totalCount = totalRows;
        rec.passCount = passCount;
        rec.failCount = failCount;
        rec.rate = (passCount + failCount) > 0
            ? 100.0 * passCount / (passCount + failCount) : 0.0;
        DBManager::instance().saveValidationRecord(m_window->projectId(), rec);
    }
    // 同步刷新总览页（一致性校验结果可能已变化）
    updateOverviewUI();
}

// ================= 一致性校验：人工确认已匹配 =================

void ValidationController::onDataVerifyContextMenu(const QPoint &pos)
{
    const int row = ui->tbw_dataverify->rowAt(pos.y());
    if (row < 0)
        return;

    auto *noItem = ui->tbw_dataverify->item(row, 0);
    const int mappingId = noItem ? noItem->data(Qt::UserRole).toInt() : 0;
    if (mappingId <= 0) {
        QMessageBox::information(m_window, "手动标记", "该行没有可标记的映射记录。");
        return;
    }

    const QString name = ui->tbw_dataverify->item(row, 1)
                         ? ui->tbw_dataverify->item(row, 1)->text() : QString();
    const bool manualConfirmed = noItem->data(Qt::UserRole + 2).toInt() != 0;

    QMenu menu(m_window);
    QAction *actMark = menu.addAction(
        name.isEmpty() ? "手动标记为已匹配（人工确认）"
                       : QString("手动标记为已匹配（人工确认）：%1").arg(name));
    QAction *actUnmark = menu.addAction("取消人工确认");
    actUnmark->setEnabled(manualConfirmed);
    QAction *actManage = menu.addAction("在映射管理中编辑…");

    QAction *chosen = menu.exec(ui->tbw_dataverify->viewport()->mapToGlobal(pos));
    if (chosen == actMark) {
        markRowManuallyMatched(row);
    } else if (chosen == actUnmark) {
        clearRowManualMatch(row);
    } else if (chosen == actManage) {
        MappingManagerDialog dlg(m_window);
        dlg.locateMapping(mappingId);
        dlg.exec();
    }
}

void ValidationController::markRowManuallyMatched(int row)
{
    auto *noItem = ui->tbw_dataverify->item(row, 0);
    if (!noItem)
        return;
    const int mappingId = noItem->data(Qt::UserRole).toInt();
    if (mappingId <= 0)
        return;

    // 确认门槛：人工确认将跳过自动校验规则并计入"人工确认"（不计入自动通过率）
    const QString name = ui->tbw_dataverify->item(row, 1)
                         ? ui->tbw_dataverify->item(row, 1)->text() : QString();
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
    runCoherenceCheck();
}

void ValidationController::clearRowManualMatch(int row)
{
    auto *noItem = ui->tbw_dataverify->item(row, 0);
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

void ValidationController::resetValidationState()
{
    m_validatedCategories.clear();
    m_lastValidateResult.clear();
    m_categorizedResults.clear();
    m_coherencePassCount = 0;
    m_coherenceFailCount = 0;
    m_coherenceSuspectCount = 0;
    m_coherenceDiffCount = 0;
}

void ValidationController::updateOverviewTop()
{
    // 左上：工程信息
    QSettings projInfo(m_window->projectDir() + "/project_info.ini", QSettings::IniFormat);
    if (ui->ov_project_name)  ui->ov_project_name->setText(projInfo.value("Info/name").toString());
    if (ui->ov_station_name)  ui->ov_station_name->setText(projInfo.value("Info/stationName").toString());
    if (ui->ov_voltage)       ui->ov_voltage->setText(detectVoltageLevelFromFileName(m_window->scdFile()));
    if (ui->ov_manufacturer) {
        QString mfgr = projInfo.value("Info/manufacturer").toString();
        ui->ov_manufacturer->setText(mfgr.isEmpty() ? "—" : mfgr);
    }
    if (ui->ov_create_time) {
        QString ct = projInfo.value("Info/createTime").toString();
        ui->ov_create_time->setText(ct.isEmpty() ? "—" : ct);
    }

    // 右上：文件状态
    auto setFileStatus = [](QLabel *lbl, const QString &path) {
        if (!lbl) return;
        if (!path.isEmpty() && QFile::exists(path))
            lbl->setText("✅ 已导入");
        else
            lbl->setText("❌ 未导入");
    };
    setFileStatus(ui->ov_scd_status, m_window->scdFile());
    setFileStatus(ui->ov_rcd_status, m_window->rcdFile());
    setFileStatus(ui->ov_point_status, m_window->excelFile());

    auto &db = DBManager::instance();
    auto getVer = [&](int fileType) {
        auto files = db.getProjectFiles(fileType);
        for (const auto &f : files)
            if (f["is_current"].toInt() == 1) return f["version"].toString();
        return files.isEmpty() ? QString("—") : files.first()["version"].toString();
    };
    if (ui->ov_scd_ver)  ui->ov_scd_ver->setText(getVer(1));
    if (ui->ov_rcd_ver)  ui->ov_rcd_ver->setText(getVer(2));
    // 导入时间：取当前版本文件的入库时间（无记录显示 —）
    auto getImportTime = [&](int fileType) {
        auto files = db.getProjectFiles(fileType);
        for (const auto &f : files)
            if (f["is_current"].toInt() == 1)
                return f["create_time"].toString();
        return files.isEmpty() ? QString("—") : files.first()["create_time"].toString();
    };
    if (ui->ov_import_time) ui->ov_import_time->setText(getImportTime(1));
}

void ValidationController::updateOverviewUI()
{
    // 上半部分：工程信息 + 文件状态
    updateOverviewTop();

    // 下半部分：文件校验结果 + 一致性校验结果
    int scdErr = 0, scdWarn = 0, scdPass = 0;
    int rcdErr = 0, rcdWarn = 0, rcdPass = 0;
    int ptErr = 0, ptWarn = 0, ptPass = 0;
    int cimeErr = 0, cimeWarn = 0, cimePass = 0;
    for (const auto &item : m_lastValidateResult.items) {
        if (item.category == "SCD") {
            if (item.level == "Error") scdErr++;
            else if (item.level == "Warning") scdWarn++;
            else scdPass++;
        } else if (item.category == "RCD") {
            if (item.level == "Error") rcdErr++;
            else if (item.level == "Warning") rcdWarn++;
            else rcdPass++;
        } else if (item.category == "PointTable") {
            if (item.level == "Error") ptErr++;
            else if (item.level == "Warning") ptWarn++;
            else ptPass++;
        } else if (item.category == "CIME") {
            if (item.level == "Error") cimeErr++;
            else if (item.level == "Warning") cimeWarn++;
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
    if (ui->ov_scd_result)   ui->ov_scd_result->setText(fmtResult("SCD", scdPass, scdWarn, scdErr));
    if (ui->ov_rcd_result)   ui->ov_rcd_result->setText(fmtResult("RCD", rcdPass, rcdWarn, rcdErr));
    if (ui->ov_point_result) ui->ov_point_result->setText(fmtResult("PointTable", ptPass, ptWarn, ptErr));
    if (ui->ov_cime_result)  ui->ov_cime_result->setText(fmtResult("CIME", cimePass, cimeWarn, cimeErr));
    if (ui->ov_file_err)     ui->ov_file_err->setText(
        QString::number(scdErr + rcdErr + ptErr + cimeErr));
    if (ui->ov_file_warn)    ui->ov_file_warn->setText(
        QString::number(scdWarn + rcdWarn + ptWarn + cimeWarn));

    // 右下：一致性校验结果（由 updateCoherenceStats() 缓存，与一致性校验页同步）
    int realPass = m_coherencePassCount;
    int realFail = m_coherenceFailCount;
    int suspectCnt = m_coherenceSuspectCount;
    int diffCnt = m_coherenceDiffCount;
    int totalPoints = 0;
    for (int r = 0; r < ui->tbw_dataverify->rowCount(); ++r) {
        if (!ui->tbw_dataverify->isRowHidden(r)) totalPoints++;
    }

    if (ui->ov_total_points) ui->ov_total_points->setText(QString::number(totalPoints));
    if (ui->ov_matched)     ui->ov_matched->setText(QString::number(realPass));
    if (ui->ov_unmatched)   ui->ov_unmatched->setText(QString::number(realFail));
    // 名称相似 = 已通过名称匹配校验的点位数（pass 要求名称相似度 ≥ 0.2）
    if (ui->ov_name_similar)  ui->ov_name_similar->setText(QString::number(realPass));
    if (ui->ov_name_suspect)  ui->ov_name_suspect->setText(QString::number(suspectCnt));
    if (ui->ov_name_diff)     ui->ov_name_diff->setText(QString::number(diffCnt));

    // 最近一次校验时间（从 validation_record 读取，可追溯）
    if (ui->ov_check_time) {
        if (m_window->projectId() > 0) {
            const ValidationRecord last =
                DBManager::instance().loadLastValidationRecord(m_window->projectId());
            ui->ov_check_time->setText(last.id > 0 ? last.createdAt : "—");
        } else {
            ui->ov_check_time->setText("—");
        }
    }

    // 校验结论（门槛语义：文件错误或一致性失败 → 不建议进入下一步）
    const int totalErr = scdErr + rcdErr + ptErr + cimeErr;
    const int totalWarn = scdWarn + rcdWarn + ptWarn + cimeWarn;
    QString gate = "— 未校验";
    if (!m_validatedCategories.isEmpty() || m_coherencePassCount > 0
        || m_coherenceFailCount > 0) {
        if (totalErr > 0 || m_coherenceFailCount > 0)
            gate = "❌ 存在错误，建议修复后再进行模拟/对点";
        else if (totalWarn > 0)
            gate = "⚠ 存在警告，建议确认";
        else
            gate = "✅ 可进入下一步";
    }
    if (ui->ov_gate_result) ui->ov_gate_result->setText(gate);
}

void ValidationController::onFileTypeChanged()
{
    // 更新所有文件路径显示
    auto setPath = [](QLabel *lbl, const QString &path) {
        if (lbl) lbl->setText(path.isEmpty() ? "—" : path);
    };
    setPath(ui->lbl_fv_scd_path, m_window->scdFile());
    setPath(ui->lbl_fv_rcd_path, m_window->rcdFile());
    setPath(ui->lbl_fv_cime_path, m_window->cimeFile());
    setPath(ui->lbl_fv_point_path, m_window->excelFile());

    // 未导入的文件取消勾选并禁用
    auto setCheckState = [](QCheckBox *chk, const QString &path) {
        bool ok = !path.isEmpty() && QFile::exists(path);
        chk->setChecked(ok);
        chk->setEnabled(ok);
        if (!ok) chk->setToolTip("文件未导入");
        else     chk->setToolTip(path);
    };
    setCheckState(ui->chk_fv_scd, m_window->scdFile());
    setCheckState(ui->chk_fv_rcd, m_window->rcdFile());
    setCheckState(ui->chk_fv_cime, m_window->cimeFile());
    setCheckState(ui->chk_fv_pointtable, m_window->excelFile());
}

void ValidationController::runFileValidation()
{
    // 获取选中的文件类型（先于 onFileTypeChanged 保存用户勾选状态）
    bool checkedSCD   = ui->chk_fv_scd->isChecked();
    bool checkedRCD   = ui->chk_fv_rcd->isChecked();
    bool checkedCIME  = ui->chk_fv_cime->isChecked();
    bool checkedPoint = ui->chk_fv_pointtable->isChecked();

    // 更新文件路径显示（不会改变复选框状态）
    auto setPath = [](QLabel *lbl, const QString &path) {
        if (lbl) lbl->setText(path.isEmpty() ? "—" : path);
    };
    setPath(ui->lbl_fv_scd_path, m_window->scdFile());
    setPath(ui->lbl_fv_rcd_path, m_window->rcdFile());
    setPath(ui->lbl_fv_cime_path, m_window->cimeFile());
    setPath(ui->lbl_fv_point_path, m_window->excelFile());

    // 收集所有选中的分类（使用用户实际勾选状态）
    struct FileTypeInfo {
        QString category;
        bool checked;
        QString filePath;
    };
    QVector<FileTypeInfo> types = {
        {"SCD",        checkedSCD,   m_window->scdFile()},
        {"RCD",        checkedRCD,   m_window->rcdFile()},
        {"CIME",       checkedCIME,  m_window->cimeFile()},
        {"PointTable", checkedPoint, m_window->excelFile()},
    };

    // 收集所有选中的分类
    QStringList selectedCategories;
    for (const auto &t : types) {
        if (t.checked) {
            if (t.filePath.isEmpty() || !QFile::exists(t.filePath)) {
                QMessageBox::warning(m_window, "提示",
                    QString("文件 \"%1\" 未导入或不存在").arg(t.category));
                return;
            }
            selectedCategories.append(t.category);
        }
    }
    if (selectedCategories.isEmpty()) {
        QMessageBox::information(m_window, "提示", "请至少选择一个文件类型");
        return;
    }

    // 移除缓存中选中分类的旧结果，重新校验
    for (int i = m_lastValidateResult.items.size() - 1; i >= 0; --i) {
        if (selectedCategories.contains(m_lastValidateResult.items[i].category))
            m_lastValidateResult.items.removeAt(i);
    }

    ValidatorManager vm;

    // SCD 校验（工程未打开或未解析出 IED 时给出明确错误，避免"假通过"）
    if (selectedCategories.contains("SCD")) {
        if (!DBManager::instance().isProjectOpen()) {
            m_lastValidateResult.addError(
                "SCD", "SCD900", "工程未打开",
                "SCD 校验需要先打开工程并导入 SCD 文件。",
                QFileInfo(m_window->scdFile()).fileName());
        } else {
            QVector<IEDInfo> iedList = loadIedList();
            if (iedList.isEmpty()) {
                m_lastValidateResult.addError(
                    "SCD", "SCD901", "SCD 未解析出 IED",
                    "数据库中没有 SCD 解析结果，请先在「数据导入」页导入并解析 SCD 文件。",
                    QFileInfo(m_window->scdFile()).fileName());
            } else {
                vm.validateScd(iedList, m_lastValidateResult);
            }
        }
    }

    // RCD 校验
    if (selectedCategories.contains("RCD")) {
        RcdParser rcdParser;
        if (rcdParser.parse(m_window->rcdFile())) {
            vm.validateRcd(rcdParser, m_lastValidateResult);

            // 如果同时选了 SCD，还做一致性校核
            if (selectedCategories.contains("SCD") && DBManager::instance().isProjectOpen()) {
                QVector<IEDInfo> iedList = loadIedList();
                if (!iedList.isEmpty())
                    vm.validateMapping(iedList, rcdParser, m_lastValidateResult);
            }
        } else {
            // 解析失败必须给出明确错误，避免"选了 RCD 却没有任何结果"
            m_lastValidateResult.addError(
                "RCD", "RCD000", "RCD文件解析失败",
                "文件格式不正确或内容为空，请检查RCD文件后重试。",
                QFileInfo(m_window->rcdFile()).fileName());
        }
    }

    // CIME 校验
    if (selectedCategories.contains("CIME")) {
        CIMEParser cimeParser;
        QString err;
        if (cimeParser.parseFile(m_window->cimeFile(), &err)) {
            vm.validateCime(cimeParser, m_lastValidateResult);
        } else {
            m_lastValidateResult.addError(
                "CIME", "CIME000", "CIME文件解析失败",
                err.isEmpty() ? "文件格式不正确或内容为空，请检查CIME文件后重试。" : err,
                QFileInfo(m_window->cimeFile()).fileName());
        }
    }

    // 主站点表校验
    if (selectedCategories.contains("PointTable")) {
        vm.validatePointTable(m_window->excelFile(), m_lastValidateResult);
    }

    // 记录已校验的分类
    for (const auto &cat : selectedCategories)
        m_validatedCategories.insert(cat);

    // 从缓存结果中筛选所有选中类型的条目
    QVector<ValidateItem> items;
    for (const auto &item : m_lastValidateResult.items) {
        if (selectedCategories.contains(item.category))
            items.append(item);
    }

    // 更新统计
    int err = 0, warn = 0, info = 0;
    for (const auto &item : items) {
        if (item.level == "Error") err++;
        else if (item.level == "Warning") warn++;
        else info++;
    }
    ui->lbl_fv_err->setText(QString::number(err));
    ui->lbl_fv_warn->setText(QString::number(warn));
    ui->lbl_fv_info->setText(QString::number(info));
    // 文件校验结果入库（供总览追溯最近校验时间）
    if (m_window->projectId() > 0) {
        ValidationRecord rec;
        rec.checkType = "file";
        rec.errCount = err;
        rec.warnCount = warn;
        rec.infoCount = info;
        rec.totalCount = items.size();
        rec.passCount = info;   // Info 级为"检查通过"类提示，计入通过数
        rec.failCount = err;
        rec.rate = items.isEmpty() ? 0.0 : 100.0 * info / items.size();
        DBManager::instance().saveValidationRecord(m_window->projectId(), rec);
    }

    // 缓存条目供筛选使用
    m_categorizedResults.clear();
    m_categorizedResults["_all"] = items;

    // 应用当前筛选条件
    applyFilter();
    // 同步刷新总览页（文件校验结果可能已变化）
    updateOverviewUI();
}

void ValidationController::applyFilter()
{
    QVector<ValidateItem> allItems = m_categorizedResults.value("_all");
    if (allItems.isEmpty()) return;

    // 文件类型筛选
    QString categoryFilter;
    switch (ui->cmb_filter_type->currentIndex()) {
    case 1: categoryFilter = "SCD"; break;
    case 2: categoryFilter = "RCD"; break;
    case 3: categoryFilter = "CIME"; break;
    case 4: categoryFilter = "PointTable"; break;
    default: break; // "全部"
    }

    // 关键字筛选
    QString keyword = ui->le_filter_file->text().trimmed();

    // 组合筛选
    QVector<ValidateItem> filtered;
    for (const auto &item : allItems) {
        if (!categoryFilter.isEmpty() && item.category != categoryFilter)
            continue;

        if (!keyword.isEmpty()) {
            bool matched = item.category.contains(keyword, Qt::CaseInsensitive) ||
                           item.pointType.contains(keyword, Qt::CaseInsensitive) ||
                           item.level.contains(keyword, Qt::CaseInsensitive) ||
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
        if (item.level == "Error")      fvErr++;
        else if (item.level == "Warning") fvWarn++;
        else fvInfo++;
    }
    ui->lbl_fv_err->setText(QString::number(fvErr));
    ui->lbl_fv_warn->setText(QString::number(fvWarn));
    ui->lbl_fv_info->setText(QString::number(fvInfo));

    // 重建表格
    ui->tbw_fv_problems->setRowCount(0);
    for (const auto &item : filtered) {
        int row = ui->tbw_fv_problems->rowCount();
        ui->tbw_fv_problems->insertRow(row);

        ui->tbw_fv_problems->setItem(row, 0, new QTableWidgetItem(item.category));
        // 数据类型列
        QString pt = item.pointType.isEmpty() ? "—" : item.pointType;
        ui->tbw_fv_problems->setItem(row, 1, new QTableWidgetItem(pt));
        auto *levelItem = new QTableWidgetItem(item.level);
        levelItem->setForeground(item.level == "Error" ? Qt::red
                                : item.level == "Warning" ? QColor(255, 165, 0)
                                : Qt::darkGray);
        ui->tbw_fv_problems->setItem(row, 2, levelItem);
        ui->tbw_fv_problems->setItem(row, 3, new QTableWidgetItem(item.code));
        ui->tbw_fv_problems->setItem(row, 4, new QTableWidgetItem(item.objectName));

        // 描述列：点位[点号] + 描述
        QString desc;
        if (item.lineNumber > 0)
            desc = QString("点位[%1] ").arg(item.lineNumber);
        desc += item.description;
        ui->tbw_fv_problems->setItem(row, 5, new QTableWidgetItem(desc));
    }
    ui->tbw_fv_problems->resizeColumnsToContents();
}
