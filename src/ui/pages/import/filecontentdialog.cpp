#include "filecontentdialog.h"

#include "ui_filecontentdialog.h"
#include "store/facade/dbmanager.h"
#include "projectdata/pointtypes.h"
#include "report/excelreportwriter.h"
#include "ui/helpers/simuuihelper.h"
#include "integration/powercomm/dataparsers.h"

#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
#include <QLabel>
#include <QComboBox>
#include <QLineEdit>
#include <QPushButton>
#include <QFileDialog>
#include <QFileInfo>
#include <QSettings>
#include <QDir>
#include <QMessageBox>
#include <QSet>
#include <QSignalBlocker>
#include <QtConcurrent/QtConcurrentRun>

FileContentDialog::FileContentDialog(FileContentMode mode, QWidget *parent, const QString &filePath)
    : QDialog(parent)
    , m_mode(mode)
    , m_filePath(filePath)
    , ui(std::make_unique<Ui::FileContentDialog>())
{
    // 四类文件共用查看窗口，启用最小化/最大化并移除标题栏帮助按钮。
    setWindowFlags((windowFlags() | Qt::WindowMinMaxButtonsHint)
                   & ~Qt::WindowContextHelpButtonHint);
    const QString title = mode == FileContentMode::Scd ? "SCD文件内容"
        : mode == FileContentMode::Rcd ? "RCD文件内容"
        : mode == FileContentMode::Master ? "主站点表内容" : "CIME文件内容";
    ui->setupUi(this);
    // setupUi 会设置 .ui 默认标题，文件专用标题须在它之后设置。
    setWindowTitle(filePath.isEmpty() ? title : title + QStringLiteral(" — ") + QFileInfo(filePath).fileName());
    ui->lbl_source_file->setText(filePath.isEmpty() ? tr("当前工程的已解析数据") : tr("来源：%1").arg(filePath));
    ui->grp_rcd_details->setVisible(mode == FileContentMode::Rcd);

    if (mode == FileContentMode::Scd) {
        // SCD：上 IED 列表，下当前 IED 点表（分隔条比例已在 .ui 中声明）
        ui->splitter->setStretchFactor(0, 1);
        ui->splitter->setStretchFactor(1, 3);
        connect(ui->iedTable, &QTableWidget::cellClicked,
                this, &FileContentDialog::onIedRowSelected);
    } else {
        // 非 SCD 模式不需要 IED 列表，隐藏后点表独占剩余空间
        ui->iedTable->hide();
        if (mode == FileContentMode::Rcd) {
            // 首次打开以点表为主，详情占较小区域；后续使用用户保存的分隔比例。
            ui->splitter->setStretchFactor(1, 3);
            ui->splitter->setStretchFactor(2, 1);
            ui->splitter->setSizes({0, 450, 150});
        }
    }

    connect(ui->typeFilter, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &FileContentDialog::onFilterChanged);
    connect(ui->search, &QLineEdit::textChanged, this, &FileContentDialog::onFilterChanged);
    connect(ui->btnExport, &QPushButton::clicked, this, &FileContentDialog::onExport);
    connect(ui->btnClose, &QPushButton::clicked, this, &QDialog::accept);
    connect(ui->table, &QTableWidget::itemSelectionChanged, this, &FileContentDialog::updateRcdDetails);
    connect(this, &QDialog::finished, this, [this]() { saveViewSettings(); });

    // 装载筛选项时不触发半初始化表格的筛选回调。
    {
        const QSignalBlocker filterBlocker(ui->typeFilter);
        switch (mode) {
        case FileContentMode::Scd:     loadScd(); break;
        case FileContentMode::Rcd:     loadRcd(); break;
        case FileContentMode::Master:  loadMaster(); break;
        case FileContentMode::Cime:    loadCime(); break;
        }
    }
    resizeTableColumnsToContents(ui->iedTable);
    resizeTableColumnsToContents(ui->table);
    restoreViewSettings();
    updateSummary();
    if (mode == FileContentMode::Rcd && !filePath.isEmpty()) {
        m_formulaStatus = tr("正在读取源文件中的公式…");
        connect(&m_formulaWatcher, &QFutureWatcherBase::finished, this, [this]() {
            const auto result = m_formulaWatcher.result();
            m_mergedExpressions = result.first;
            m_formulaStatus = result.second;
            updateRcdDetails();
        });
        // 公式仍由唯一的 Core 解析器读取；后台任务只捕获路径，关闭窗口后不访问 UI。
        m_formulaWatcher.setFuture(QtConcurrent::run([filePath]() {
            RcdParser parser;
            const auto status = parser.parse(filePath);
            return qMakePair(status ? parser.mergedExpressions() : QMap<QString, QString>(),
                             status ? QString() : status.error().message);
        }));
    } else if (mode == FileContentMode::Rcd) {
        m_formulaStatus = tr("源文件不可用，无法读取公式；以下子信号来自已导入数据。");
    }
    updateRcdDetails();
}

FileContentDialog::~FileContentDialog() = default;

QString FileContentDialog::typeName(int type)
{
    return pointTypeName(type);
}

void FileContentDialog::setupTable(QTableWidget *table, const QStringList &headers)
{
    table->setColumnCount(headers.size());
    table->setHorizontalHeaderLabels(headers);
    table->horizontalHeader()->setStretchLastSection(true);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setAlternatingRowColors(true);
    table->verticalHeader()->setVisible(false);
}

void FileContentDialog::setSummary(const QString &text)
{
    ui->summary->setText(text);
}

// ================= SCD =================
void FileContentDialog::loadScd()
{
    if (!DBManager::instance().isProjectOpen()) {
        setSummary("未打开工程");
        return;
    }
    m_iedRows = DBManager::instance().loadIeds();
    m_scdPoints = DBManager::instance().loadAllScdPoints();
    ui->typeFilter->addItems({"全部类型", "遥信", "遥测", "遥控", "遥调"});
    fillScdIeds();
    if (ui->iedTable->rowCount() > 0) {
        ui->iedTable->selectRow(0);
        fillScdPoints(ui->iedTable->item(0, 0)->text());
    }
}

void FileContentDialog::fillScdIeds()
{
    setupTable(ui->iedTable, {"IED名称", "厂商", "描述", "AccessPoint", "A网IP", "B网IP"});
    ui->iedTable->setRowCount(0);
    for (const auto &row : m_iedRows) {
        const int r = ui->iedTable->rowCount();
        ui->iedTable->insertRow(r);
        ui->iedTable->setItem(r, 0, new QTableWidgetItem(row["name"].toString()));
        ui->iedTable->setItem(r, 1, new QTableWidgetItem(row["manufacturer"].toString()));
        ui->iedTable->setItem(r, 2, new QTableWidgetItem(row["description"].toString()));
        ui->iedTable->setItem(r, 3, new QTableWidgetItem(row["access_point"].toString()));
        ui->iedTable->setItem(r, 4, new QTableWidgetItem(row["ip"].toString()));
        ui->iedTable->setItem(r, 5, new QTableWidgetItem(row["ip_b"].toString()));
    }
}

void FileContentDialog::fillScdPoints(const QString &iedName)
{
    m_currentIed = iedName;
    setupTable(ui->table, {"类型", "Reference", "FC", "LD", "LN", "DO", "DA", "描述"});
    ui->table->setRowCount(0);
    for (const auto &p : m_scdPoints) {
        if (!iedName.isEmpty() && p.iedName != iedName)
            continue;
        const int r = ui->table->rowCount();
        ui->table->insertRow(r);
        ui->table->setItem(r, 0, new QTableWidgetItem(typeName(p.pointType)));
        auto *ref = new QTableWidgetItem(p.reference);
        ref->setToolTip(p.reference);
        ui->table->setItem(r, 1, ref);
        ui->table->setItem(r, 2, new QTableWidgetItem(p.fc));
        ui->table->setItem(r, 3, new QTableWidgetItem(p.ldInst));
        ui->table->setItem(r, 4, new QTableWidgetItem(p.lnClass));
        ui->table->setItem(r, 5, new QTableWidgetItem(p.doName));
        ui->table->setItem(r, 6, new QTableWidgetItem(p.daName));
        ui->table->setItem(r, 7, new QTableWidgetItem(p.description));
    }
    onFilterChanged();   // 切换 IED 后保持类型/关键字过滤生效
}

void FileContentDialog::onIedRowSelected(int row)
{
    if (row < 0 || !ui->iedTable->item(row, 0))
        return;
    fillScdPoints(ui->iedTable->item(row, 0)->text());
}

// ================= RCD =================
void FileContentDialog::loadRcd()
{
    if (!DBManager::instance().isProjectOpen()) {
        setSummary("未打开工程");
        return;
    }
    m_rcdPoints = DBManager::instance().loadAllRcdPoints();
    ui->typeFilter->addItems({"全部类型", "遥信", "遥测", "遥控", "遥调"});
    setupTable(ui->table, {"点号", "类型", "名称", "描述", "别名", "Reference", "负序", "带时标", "子信号数"});
    onFilterChanged();
}

// ================= 主站点表 =================
void FileContentDialog::loadMaster()
{
    if (!DBManager::instance().isProjectOpen()) {
        setSummary("未打开工程");
        return;
    }
    m_masterPoints = DBManager::instance().loadAllMasterPoints();
    ui->typeFilter->addItems({"全部类型", "遥信", "遥测", "遥控", "遥调"});
    setupTable(ui->table, {"点号", "名称", "类型", "IOA", "ASDU", "变比", "描述"});
    onFilterChanged();
}

// ================= CIME =================
void FileContentDialog::loadCime()
{
    if (!DBManager::instance().isProjectOpen()) {
        setSummary("未打开工程");
        return;
    }
    m_cimeRecords = DBManager::instance().loadCimeRecords();
    ui->typeFilter->addItem("全部类型");
    QSet<QString> types;
    for (const auto &c : m_cimeRecords)
        types.insert(c.cimeType);
    QStringList sorted(types.begin(), types.end());
    sorted.sort();
    ui->typeFilter->addItems(sorted);
    setupTable(ui->table, {"mRID", "类型", "名称", "路径", "厂站", "电压等级", "间隔",
                         "P", "Q", "I"});
    onFilterChanged();
}

// ================= 过滤 =================
void FileContentDialog::onFilterChanged()
{
    if (!ui->table)
        return;
    const QString typeText = ui->typeFilter->currentText();
    const QString kw = ui->search->text().trimmed();

    const auto rowMatches = [&](const QStringList &cells, const QString &type) -> bool {
        if (typeText != "全部类型" && typeText != "全部" && type != typeText)
            return false;
        if (kw.isEmpty())
            return true;
        for (const auto &c : cells)
            if (c.contains(kw, Qt::CaseInsensitive))
                return true;
        return false;
    };

    if (m_mode == FileContentMode::Scd) {
        // SCD 点表已按 IED 加载，这里按类型/关键字过滤行
        for (int r = 0; r < ui->table->rowCount(); ++r) {
            auto *t = ui->table->item(r, 0);
            QStringList cells;
            for (int c = 0; c < ui->table->columnCount(); ++c)
                if (ui->table->item(r, c)) cells << ui->table->item(r, c)->text();
            ui->table->setRowHidden(r, !rowMatches(cells, t ? t->text() : QString()));
        }
        updateSummary();
        return;
    }

    const auto *current = ui->table->item(ui->table->currentRow(), 0);
    const int previousIndex = current ? current->data(Qt::UserRole).toInt() : -1;
    const QSignalBlocker selectionBlocker(ui->table);
    ui->table->setRowCount(0);
    const auto addRow = [&](const QStringList &cells, const QString &type, int dataIndex = -1) {
        if (!rowMatches(cells, type))
            return;
        const int r = ui->table->rowCount();
        ui->table->insertRow(r);
        for (int c = 0; c < cells.size(); ++c) {
            auto *it = new QTableWidgetItem(cells[c]);
            it->setToolTip(cells[c]);
            it->setData(Qt::UserRole, dataIndex);
            ui->table->setItem(r, c, it);
        }
    };

    if (m_mode == FileContentMode::Rcd) {
        for (int index = 0; index < m_rcdPoints.size(); ++index) {
            const auto &p = m_rcdPoints.at(index);
            addRow({QString::number(p.pointNo), typeName(p.pointType), p.name, p.description,
                    p.alias, p.reference, p.negative ? "是" : "否",
                    p.timeTag ? "是" : "否", QString::number(p.mergedReferences.size())}, typeName(p.pointType), index);
        }
    } else if (m_mode == FileContentMode::Master) {
        for (const auto &p : m_masterPoints)
            addRow({QString::number(p.masterPointNo), p.name, typeName(p.pointType),
                    p.ioa > 0 ? QString::number(p.ioa) : "",
                    p.asdu > 0 ? QString::number(p.asdu) : "",
                    QString::number(p.ratio), p.description}, typeName(p.pointType));
    } else if (m_mode == FileContentMode::Cime) {
        for (const auto &c : m_cimeRecords)
            addRow({c.mrid, c.cimeType, c.name, c.pathName, c.substationId,
                    c.voltageLevelId, c.bayId,
                    QString::number(c.pMeasure), QString::number(c.qMeasure),
                    QString::number(c.iMeasure)}, c.cimeType);
    }
    if (m_mode == FileContentMode::Rcd && ui->table->rowCount() > 0) {
        int selectedRow = 0;
        for (int row = 0; row < ui->table->rowCount(); ++row) {
            if (ui->table->item(row, 0)->data(Qt::UserRole).toInt() == previousIndex) {
                selectedRow = row;
                break;
            }
        }
        ui->table->selectRow(selectedRow);
    }
    updateSummary();
    updateRcdDetails();
}

// ================= 导出 =================
void FileContentDialog::onExport()
{
    if (!ui->table || ui->table->rowCount() == 0) {
        QMessageBox::information(this, "导出", "当前没有可导出的数据。");
        return;
    }
    const QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
    const QString savePath = QFileDialog::getSaveFileName(
        this, "导出文件内容", lastDir + "/文件内容.xlsx", "Excel文件(*.xlsx)");
    if (savePath.isEmpty())
        return;
    ExcelReportWriter::exportDataTable(savePath, ui->table);
    QSettings().setValue("LastOpenDir", QFileInfo(savePath).absolutePath());
    QMessageBox::information(this, "导出", "已导出到：\n" + savePath);
}
