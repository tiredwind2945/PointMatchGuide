#include "filecontentdialog.h"

#include "dbmanager.h"
#include "dbtypes.h"
#include "parser/xlsxparser.h"
#include "include/simuui_helper.h"

#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
#include <QLabel>
#include <QComboBox>
#include <QLineEdit>
#include <QPushButton>
#include <QSplitter>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFileDialog>
#include <QFileInfo>
#include <QSettings>
#include <QDir>
#include <QMessageBox>
#include <QSet>

FileContentDialog::FileContentDialog(FileContentMode mode, QWidget *parent)
    : QDialog(parent)
    , m_mode(mode)
{
    const QString title = mode == FileContentMode::Scd ? "SCD文件内容"
        : mode == FileContentMode::Rcd ? "RCD文件内容"
        : mode == FileContentMode::Master ? "主站点表内容" : "CIME文件内容";
    setWindowTitle(title);
    resize(1000, 620);

    // 顶部工具条：类型过滤 + 关键字搜索 + 统计 + 导出/关闭
    m_typeFilter = new QComboBox(this);
    m_search = new QLineEdit(this);
    m_search->setPlaceholderText("搜索关键字…");
    m_summary = new QLabel(this);
    auto *btnExport = new QPushButton("导出Excel", this);
    auto *btnClose = new QPushButton("关闭", this);

    auto *toolbar = new QHBoxLayout;
    toolbar->addWidget(m_typeFilter);
    toolbar->addWidget(m_search, 1);
    toolbar->addWidget(m_summary);
    toolbar->addWidget(btnExport);
    toolbar->addWidget(btnClose);

    auto *root = new QVBoxLayout(this);
    root->addLayout(toolbar);

    if (mode == FileContentMode::Scd) {
        // SCD：上 IED 列表，下当前 IED 点表
        m_iedTable = new QTableWidget(this);
        m_table = new QTableWidget(this);
        m_splitter = new QSplitter(Qt::Vertical, this);
        m_splitter->addWidget(m_iedTable);
        m_splitter->addWidget(m_table);
        m_splitter->setStretchFactor(0, 1);
        m_splitter->setStretchFactor(1, 3);
        root->addWidget(m_splitter, 1);
        connect(m_iedTable, &QTableWidget::cellClicked,
                this, &FileContentDialog::onIedRowSelected);
    } else {
        m_table = new QTableWidget(this);
        root->addWidget(m_table, 1);
    }

    connect(m_typeFilter, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &FileContentDialog::onFilterChanged);
    connect(m_search, &QLineEdit::textChanged, this, &FileContentDialog::onFilterChanged);
    connect(btnExport, &QPushButton::clicked, this, &FileContentDialog::onExport);
    connect(btnClose, &QPushButton::clicked, this, &QDialog::accept);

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
    switch (type) {
    case 1: return "遥信";
    case 2: return "遥测";
    case 3: return "遥控";
    case 4: return "遥调";
    default: return QString("未知(%1)").arg(type);
    }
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
    m_summary->setText(text);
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
    m_typeFilter->addItems({"全部类型", "遥信", "遥测", "遥控", "遥调"});
    fillScdIeds();
    if (m_iedTable->rowCount() > 0)
        fillScdPoints(m_iedTable->item(0, 0)->text());
    setSummary(QString("IED %1 个，点 %2 个").arg(m_iedRows.size()).arg(m_scdPoints.size()));
}

void FileContentDialog::fillScdIeds()
{
    setupTable(m_iedTable, {"IED名称", "厂商", "描述", "AccessPoint", "A网IP", "B网IP"});
    m_iedTable->setRowCount(0);
    for (const auto &row : m_iedRows) {
        const int r = m_iedTable->rowCount();
        m_iedTable->insertRow(r);
        m_iedTable->setItem(r, 0, new QTableWidgetItem(row["name"].toString()));
        m_iedTable->setItem(r, 1, new QTableWidgetItem(row["manufacturer"].toString()));
        m_iedTable->setItem(r, 2, new QTableWidgetItem(row["description"].toString()));
        m_iedTable->setItem(r, 3, new QTableWidgetItem(row["access_point"].toString()));
        m_iedTable->setItem(r, 4, new QTableWidgetItem(row["ip"].toString()));
        m_iedTable->setItem(r, 5, new QTableWidgetItem(row["ip_b"].toString()));
    }
    resizeTableColumnsToContents(m_iedTable);
}

void FileContentDialog::fillScdPoints(const QString &iedName)
{
    setupTable(m_table, {"类型", "Reference", "FC", "LD", "LN", "DO", "DA", "描述"});
    m_table->setRowCount(0);
    for (const auto &p : m_scdPoints) {
        if (!iedName.isEmpty() && p.iedName != iedName)
            continue;
        const int r = m_table->rowCount();
        m_table->insertRow(r);
        m_table->setItem(r, 0, new QTableWidgetItem(typeName(p.pointType)));
        auto *ref = new QTableWidgetItem(p.reference);
        ref->setToolTip(p.reference);
        m_table->setItem(r, 1, ref);
        m_table->setItem(r, 2, new QTableWidgetItem(p.fc));
        m_table->setItem(r, 3, new QTableWidgetItem(p.ldInst));
        m_table->setItem(r, 4, new QTableWidgetItem(p.lnClass));
        m_table->setItem(r, 5, new QTableWidgetItem(p.doName));
        m_table->setItem(r, 6, new QTableWidgetItem(p.daName));
        m_table->setItem(r, 7, new QTableWidgetItem(p.description));
    }
    resizeTableColumnsToContents(m_table);
    onFilterChanged();   // 切换 IED 后保持类型/关键字过滤生效
}

void FileContentDialog::onIedRowSelected(int row)
{
    if (row < 0 || !m_iedTable->item(row, 0))
        return;
    fillScdPoints(m_iedTable->item(row, 0)->text());
    setSummary(QString("IED %1 个，点 %2 个（当前 IED：%3）")
                   .arg(m_iedRows.size()).arg(m_scdPoints.size())
                   .arg(m_iedTable->item(row, 0)->text()));
}

// ================= RCD =================
void FileContentDialog::loadRcd()
{
    if (!DBManager::instance().isProjectOpen()) {
        setSummary("未打开工程");
        return;
    }
    m_rcdPoints = DBManager::instance().loadAllRcdPoints();
    m_typeFilter->addItems({"全部类型", "遥信", "遥测"});
    setupTable(m_table, {"点号", "类型", "名称", "描述", "别名", "Reference", "负序", "带时标"});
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
    m_typeFilter->addItems({"全部类型", "遥信", "遥测", "遥控", "遥调"});
    setupTable(m_table, {"点号", "名称", "类型", "IOA", "ASDU", "变比", "描述"});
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
    m_typeFilter->addItem("全部类型");
    QSet<QString> types;
    for (const auto &c : m_cimeRecords)
        types.insert(c.cimeType);
    QStringList sorted(types.begin(), types.end());
    sorted.sort();
    m_typeFilter->addItems(sorted);
    setupTable(m_table, {"mRID", "类型", "名称", "路径", "厂站", "电压等级", "间隔",
                         "P", "Q", "I"});
    onFilterChanged();
    setSummary(QString("共 %1 条记录").arg(m_cimeRecords.size()));
}

// ================= 过滤 =================
void FileContentDialog::onFilterChanged()
{
    if (!m_table)
        return;
    const QString typeText = m_typeFilter->currentText();
    const QString kw = m_search->text().trimmed();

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
        for (int r = 0; r < m_table->rowCount(); ++r) {
            auto *t = m_table->item(r, 0);
            QStringList cells;
            for (int c = 0; c < m_table->columnCount(); ++c)
                if (m_table->item(r, c)) cells << m_table->item(r, c)->text();
            m_table->setRowHidden(r, !rowMatches(cells, t ? typeIndex(t->text()) : 0));
        }
        return;
    }

    m_table->setRowCount(0);
    const auto addRow = [&](const QStringList &cells, int type) {
        if (!rowMatches(cells, type))
            return;
        const int r = m_table->rowCount();
        m_table->insertRow(r);
        for (int c = 0; c < cells.size(); ++c) {
            auto *it = new QTableWidgetItem(cells[c]);
            it->setToolTip(cells[c]);
            m_table->setItem(r, c, it);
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
    resizeTableColumnsToContents(m_table);
}

int FileContentDialog::typeIndex(const QString &typeNameText)
{
    if (typeNameText == "遥信") return 1;
    if (typeNameText == "遥测") return 2;
    if (typeNameText == "遥控") return 3;
    if (typeNameText == "遥调") return 4;
    return 0;
}

// ================= 导出 =================
void FileContentDialog::onExport()
{
    if (!m_table || m_table->rowCount() == 0) {
        QMessageBox::information(this, "导出", "当前没有可导出的数据。");
        return;
    }
    const QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
    const QString savePath = QFileDialog::getSaveFileName(
        this, "导出文件内容", lastDir + "/文件内容.xlsx", "Excel文件(*.xlsx)");
    if (savePath.isEmpty())
        return;
    XlsxParser::exportDataTable(savePath, m_table);
    QSettings().setValue("LastOpenDir", QFileInfo(savePath).absolutePath());
    QMessageBox::information(this, "导出", "已导出到：\n" + savePath);
}
