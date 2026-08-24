#include "filecontentdialog.h"

#include "ui_filecontentdialog.h"
#include "dbmanager.h"
#include "dbtypes.h"
#include "report/excelreportwriter.h"
#include "ui/simuuihelper.h"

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

FileContentDialog::FileContentDialog(FileContentMode mode, QWidget *parent)
    : QDialog(parent)
    , m_mode(mode)
    , ui(std::make_unique<Ui::FileContentDialog>())
{
    const QString title = mode == FileContentMode::Scd ? "SCD文件内容"
        : mode == FileContentMode::Rcd ? "RCD文件内容"
        : mode == FileContentMode::Master ? "主站点表内容" : "CIME文件内容";
    setWindowTitle(title);
    ui->setupUi(this);

    if (mode == FileContentMode::Scd) {
        // SCD：上 IED 列表，下当前 IED 点表（分隔条比例已在 .ui 中声明）
        ui->splitter->setStretchFactor(0, 1);
        ui->splitter->setStretchFactor(1, 3);
        connect(ui->iedTable, &QTableWidget::cellClicked,
                this, &FileContentDialog::onIedRowSelected);
    } else {
        // 非 SCD 模式不需要 IED 列表，隐藏后点表独占剩余空间
        ui->iedTable->hide();
    }

    connect(ui->typeFilter, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &FileContentDialog::onFilterChanged);
    connect(ui->search, &QLineEdit::textChanged, this, &FileContentDialog::onFilterChanged);
    connect(ui->btnExport, &QPushButton::clicked, this, &FileContentDialog::onExport);
    connect(ui->btnClose, &QPushButton::clicked, this, &QDialog::accept);

    // 按模式加载数据
    switch (mode) {
    case FileContentMode::Scd:     loadScd(); break;
    case FileContentMode::Rcd:     loadRcd(); break;
    case FileContentMode::Master:  loadMaster(); break;
    case FileContentMode::Cime:    loadCime(); break;
    }
}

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
    if (ui->iedTable->rowCount() > 0)
        fillScdPoints(ui->iedTable->item(0, 0)->text());
    setSummary(QString("IED %1 个，点 %2 个").arg(m_iedRows.size()).arg(m_scdPoints.size()));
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
    resizeTableColumnsToContents(ui->iedTable);
}

void FileContentDialog::fillScdPoints(const QString &iedName)
{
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
    resizeTableColumnsToContents(ui->table);
    onFilterChanged();   // 切换 IED 后保持类型/关键字过滤生效
}

void FileContentDialog::onIedRowSelected(int row)
{
    if (row < 0 || !ui->iedTable->item(row, 0))
        return;
    fillScdPoints(ui->iedTable->item(row, 0)->text());
    setSummary(QString("IED %1 个，点 %2 个（当前 IED：%3）")
                   .arg(m_iedRows.size()).arg(m_scdPoints.size())
                   .arg(ui->iedTable->item(row, 0)->text()));
}

// ================= RCD =================
void FileContentDialog::loadRcd()
{
    if (!DBManager::instance().isProjectOpen()) {
        setSummary("未打开工程");
        return;
    }
    m_rcdPoints = DBManager::instance().loadAllRcdPoints();
    ui->typeFilter->addItems({"全部类型", "遥信", "遥测"});
    setupTable(ui->table, {"点号", "类型", "名称", "描述", "别名", "Reference", "负序", "带时标"});
    onFilterChanged();
    setSummary(QString("共 %1 个点").arg(m_rcdPoints.size()));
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
    setSummary(QString("共 %1 个点").arg(m_masterPoints.size()));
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
    setSummary(QString("共 %1 条记录").arg(m_cimeRecords.size()));
}

// ================= 过滤 =================
void FileContentDialog::onFilterChanged()
{
    if (!ui->table)
        return;
    const QString typeText = ui->typeFilter->currentText();
    const QString kw = ui->search->text().trimmed();

    const auto rowMatches = [&](const QStringList &cells, int type) -> bool {
        if (typeText != "全部类型" && typeText != "全部" && typeName(type) != typeText)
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
            ui->table->setRowHidden(r, !rowMatches(cells, t ? typeIndex(t->text()) : 0));
        }
        return;
    }

    ui->table->setRowCount(0);
    const auto addRow = [&](const QStringList &cells, int type) {
        if (!rowMatches(cells, type))
            return;
        const int r = ui->table->rowCount();
        ui->table->insertRow(r);
        for (int c = 0; c < cells.size(); ++c) {
            auto *it = new QTableWidgetItem(cells[c]);
            it->setToolTip(cells[c]);
            ui->table->setItem(r, c, it);
        }
    };

    if (m_mode == FileContentMode::Rcd) {
        for (const auto &p : m_rcdPoints)
            addRow({QString::number(p.pointNo), typeName(p.pointType), p.name, p.description,
                    p.alias, p.reference, p.negative ? "是" : "否",
                    p.timeTag ? "是" : "否"}, p.pointType);
    } else if (m_mode == FileContentMode::Master) {
        for (const auto &p : m_masterPoints)
            addRow({QString::number(p.masterPointNo), p.name, typeName(p.pointType),
                    p.ioa > 0 ? QString::number(p.ioa) : "",
                    p.asdu > 0 ? QString::number(p.asdu) : "",
                    QString::number(p.ratio), p.description}, p.pointType);
    } else if (m_mode == FileContentMode::Cime) {
        for (const auto &c : m_cimeRecords)
            addRow({c.mrid, c.cimeType, c.name, c.pathName, c.substationId,
                    c.voltageLevelId, c.bayId,
                    QString::number(c.pMeasure), QString::number(c.qMeasure),
                    QString::number(c.iMeasure)}, 0);
    }
    resizeTableColumnsToContents(ui->table);
}

int FileContentDialog::typeIndex(const QString &typeNameText)
{
    return pointTypeFromName(typeNameText);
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
