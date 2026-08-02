#include "filediffdialog.h"

#include "dbmanager.h"
#include "parser/scdparser.h"
#include "parser/rcdparser.h"
#include "parser/xlsxparser.h"

#include <QComboBox>
#include <QLineEdit>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QFileDialog>
#include <QFileInfo>
#include <QSettings>
#include <QDir>
#include <QApplication>
#include <QMessageBox>

namespace {
constexpr int kFileTypeScd = 1;   // project_file 表：1 SCD / 2 RCD
constexpr int kFileTypeRcd = 2;

QColor diffColor(const QString &type)
{
    if (type == "新增") return Qt::darkGreen;
    if (type == "删除") return Qt::red;
    return QColor(255, 140, 0);   // 修改
}
} // namespace

FileDiffDialog::FileDiffDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle("SCD / RCD 文件对比");
    resize(980, 560);

    m_mode = new QComboBox(this);
    m_mode->addItems({"SCD文件对比", "RCD文件对比"});

    m_version1 = new QComboBox(this);
    m_version2 = new QComboBox(this);
    m_path1 = new QLineEdit(this);
    m_path2 = new QLineEdit(this);
    m_path1->setReadOnly(true);
    m_path2->setReadOnly(true);
    m_path1->setPlaceholderText("选择对比文件（旧/基准）…");
    m_path2->setPlaceholderText("选择对比文件（新/待查）…");
    auto *btnBrowse1 = new QPushButton("浏览…", this);
    auto *btnBrowse2 = new QPushButton("浏览…", this);

    auto fileRow = [this](QComboBox *ver, QLineEdit *path, QPushButton *btn) {
        auto *row = new QHBoxLayout;
        row->addWidget(new QLabel("版本:", this));
        row->addWidget(ver);
        row->addWidget(path, 1);
        row->addWidget(btn);
        return row;
    };

    auto *btnCompare = new QPushButton("开始对比", this);
    auto *btnExport = new QPushButton("导出Excel", this);
    auto *btnClose = new QPushButton("关闭", this);
    m_summary = new QLabel(this);

    auto *btnRow = new QHBoxLayout;
    btnRow->addWidget(btnCompare);
    btnRow->addWidget(btnExport);
    btnRow->addWidget(m_summary, 1);
    btnRow->addWidget(btnClose);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(6);
    m_table->setHorizontalHeaderLabels(
        {"差异类型", "对象(点号/Reference/IED)", "类型", "字段", "旧值", "新值"});
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setAlternatingRowColors(true);
    m_table->verticalHeader()->setVisible(false);

    auto *root = new QVBoxLayout(this);
    {
        auto *top = new QHBoxLayout;
        top->addWidget(new QLabel("对比类型:", this));
        top->addWidget(m_mode);
        top->addStretch(1);
        root->addLayout(top);
    }
    root->addLayout(fileRow(m_version1, m_path1, btnBrowse1));
    root->addLayout(fileRow(m_version2, m_path2, btnBrowse2));
    root->addLayout(btnRow);
    root->addWidget(m_table, 1);

    connect(m_mode, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &FileDiffDialog::onModeChanged);
    connect(btnBrowse1, &QPushButton::clicked, this, [this]() { onBrowse(1); });
    connect(btnBrowse2, &QPushButton::clicked, this, [this]() { onBrowse(2); });
    connect(m_version1, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int i) { onVersionPicked(1, i); });
    connect(m_version2, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int i) { onVersionPicked(2, i); });
    connect(btnCompare, &QPushButton::clicked, this, &FileDiffDialog::onCompare);
    connect(btnExport, &QPushButton::clicked, this, &FileDiffDialog::onExport);
    connect(btnClose, &QPushButton::clicked, this, &QDialog::accept);

    onModeChanged(0);
}

void FileDiffDialog::onModeChanged(int index)
{
    refreshVersionCombo(m_version1, index == 0 ? kFileTypeScd : kFileTypeRcd);
    refreshVersionCombo(m_version2, index == 0 ? kFileTypeScd : kFileTypeRcd);
    // 预填当前版本文件作为基准
    m_path1->clear();
    if (m_version1->count() > 0)
        onVersionPicked(1, 0);
    m_path2->clear();
    m_table->setRowCount(0);
    m_summary->clear();
}

void FileDiffDialog::refreshVersionCombo(QComboBox *combo, int fileType)
{
    combo->blockSignals(true);
    combo->clear();
    if (DBManager::instance().isProjectOpen()) {
        const auto files = DBManager::instance().getProjectFiles(fileType);
        for (const auto &f : files) {
            const QString label = QString("版本%1 (%2)")
                .arg(f["version"].toString(), f["create_time"].toString());
            combo->addItem(label, f["file_path"].toString());
        }
    }
    combo->addItem("（手动选择…）", QString());
    combo->blockSignals(false);
}

void FileDiffDialog::onVersionPicked(int which, int versionIndex)
{
    QLineEdit *path = which == 1 ? m_path1 : m_path2;
    QComboBox *combo = which == 1 ? m_version1 : m_version2;
    if (versionIndex < 0 || versionIndex >= combo->count())
        return;
    const QString p = combo->itemData(versionIndex).toString();
    if (!p.isEmpty())
        path->setText(p);
}

void FileDiffDialog::onBrowse(int which)
{
    QLineEdit *path = which == 1 ? m_path1 : m_path2;
    const QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
    const QString filter = m_mode->currentIndex() == 0 ? "SCD文件(*.scd *.xml);;所有文件(*.*)"
                                                       : "RCD文件(*.rcd *.txt *.xml);;所有文件(*.*)";
    const QString file = QFileDialog::getOpenFileName(this, "选择对比文件", lastDir, filter);
    if (file.isEmpty())
        return;
    path->setText(file);
    QSettings().setValue("LastOpenDir", QFileInfo(file).absolutePath());
}

bool FileDiffDialog::collectScd(const QString &path, RecordMap *map, QString *err) const
{
    ScdParser parser;
    if (!parser.parse(path)) {
        if (err) *err = "SCD解析失败：" + path;
        return false;
    }
    const auto ieds = parser.getIED();
    for (const auto &ied : ieds) {
        // IED 级记录（对象=IED名，字段=点数量）
        {
            QMap<QString, QString> rec;
            rec["类型"] = "IED";
            rec["IED"] = ied.name;
            rec["厂商"] = ied.manufacturer;
            rec["点数量"] = QString::number(ied.points.size());
            map->insert(ied.name, rec);
        }
        for (const auto &p : ied.points) {
            QMap<QString, QString> rec;
            rec["类型"] = "点";
            rec["IED"] = p.iedName;
            rec["FC"] = p.fc;
            rec["LD"] = p.ldInst;
            rec["LN"] = p.lnClass + p.lnInst;
            rec["DO"] = p.doName;
            rec["DA"] = p.daName;
            rec["描述"] = p.desc;
            rec["CDC"] = p.cdc;
            map->insert(p.reference, rec);
        }
    }
    return true;
}

bool FileDiffDialog::collectRcd(const QString &path, RecordMap *map, QString *err) const
{
    RcdParser parser;
    if (!parser.parse(path)) {
        if (err) *err = "RCD解析失败：" + path;
        return false;
    }
    const auto addRec = [map](const QString &key, const QString &kind,
                              const QMap<QString, QString> &fields) {
        QMap<QString, QString> rec = fields;
        rec["类型"] = kind;
        map->insert(key, rec);
    };
    for (const auto &yx : parser.yxList()) {
        addRec(QString("YX#%1").arg(yx.yxNo), "遥信",
               {{"点号", QString::number(yx.yxNo)},
                {"描述", yx.des}, {"别名", yx.alias}, {"Reference", yx.reference},
                {"负序", yx.negative}, {"带时标", yx.timeTag ? "是" : "否"}});
    }
    for (const auto &yc : parser.ycList()) {
        addRec(QString("YC#%1").arg(yc.ycNo), "遥测",
               {{"点号", QString::number(yc.ycNo)},
                {"描述", yc.des}, {"别名", yc.alias}, {"Reference", yc.reference},
                {"系数", QString::number(yc.factor)}, {"基准值", QString::number(yc.offset)},
                {"带时标", yc.timeTag ? "是" : "否"}});
    }
    return true;
}

QString FileDiffDialog::recordSummary(const QMap<QString, QString> &fields)
{
    QStringList parts;
    for (auto it = fields.constBegin(); it != fields.constEnd(); ++it)
        if (it.key() != "类型" && !it.value().isEmpty())
            parts << it.key() + "=" + it.value();
    return parts.join(" ");
}

void FileDiffDialog::computeDiff(const RecordMap &oldMap, const RecordMap &newMap,
                                 QVector<DiffRow> *rows) const
{
    // 新增 / 删除
    for (auto it = newMap.constBegin(); it != newMap.constEnd(); ++it)
        if (!oldMap.contains(it.key()))
            rows->append({"新增", it.key(), it.value().value("类型"),
                          QString(), QString(), recordSummary(it.value())});
    for (auto it = oldMap.constBegin(); it != oldMap.constEnd(); ++it)
        if (!newMap.contains(it.key()))
            rows->append({"删除", it.key(), it.value().value("类型"),
                          QString(), recordSummary(it.value()), QString()});
    // 修改：逐字段差异
    for (auto it = oldMap.constBegin(); it != oldMap.constEnd(); ++it) {
        const auto newIt = newMap.constFind(it.key());
        if (newIt == newMap.constEnd())
            continue;
        const auto &oldRec = it.value();
        const auto &newRec = newIt.value();
        const QStringList keys = oldRec.keys();
        for (const QString &field : keys) {
            // IED 级记录的 "IED" 字段本身是键的一部分，跳过；点记录保留（可发现跨 IED 移动）
            if (field == "类型" || (field == "IED" && oldRec.value("类型") == "IED"))
                continue;
            if (oldRec.value(field) != newRec.value(field))
                rows->append({"修改", it.key(), oldRec.value("类型"), field,
                              oldRec.value(field), newRec.value(field)});
        }
    }
}

void FileDiffDialog::onCompare()
{
    const QString p1 = m_path1->text().trimmed();
    const QString p2 = m_path2->text().trimmed();
    if (p1.isEmpty() || p2.isEmpty()) {
        QMessageBox::warning(this, "文件对比", "请先选择两个对比文件！");
        return;
    }
    if (p1 == p2) {
        QMessageBox::information(this, "文件对比", "两个文件相同，无需对比。");
        return;
    }

    QApplication::setOverrideCursor(Qt::WaitCursor);
    RecordMap oldMap, newMap;
    QString err;
    const bool ok1 = m_mode->currentIndex() == 0
        ? collectScd(p1, &oldMap, &err) : collectRcd(p1, &oldMap, &err);
    const bool ok2 = ok1 && (m_mode->currentIndex() == 0
        ? collectScd(p2, &newMap, &err) : collectRcd(p2, &newMap, &err));
    QApplication::restoreOverrideCursor();
    if (!ok1 || !ok2) {
        QMessageBox::warning(this, "文件对比", err);
        return;
    }

    QVector<DiffRow> rows;
    computeDiff(oldMap, newMap, &rows);

    m_table->setRowCount(0);
    int added = 0, removed = 0, modified = 0;
    for (const auto &r : rows) {
        if (r.diffType == "新增") added++;
        else if (r.diffType == "删除") removed++;
        else modified++;
        const int row = m_table->rowCount();
        m_table->insertRow(row);
        auto *typeItem = new QTableWidgetItem(r.diffType);
        typeItem->setForeground(diffColor(r.diffType));
        m_table->setItem(row, 0, typeItem);
        m_table->setItem(row, 1, new QTableWidgetItem(r.key));
        m_table->setItem(row, 2, new QTableWidgetItem(r.kind));
        m_table->setItem(row, 3, new QTableWidgetItem(r.field));
        m_table->setItem(row, 4, new QTableWidgetItem(r.oldVal));
        m_table->setItem(row, 5, new QTableWidgetItem(r.newVal));
    }
    m_table->resizeColumnsToContents();
    m_summary->setText(QString("旧 %1 项，新 %2 项：新增 %3，删除 %4，修改 %5")
                           .arg(oldMap.size()).arg(newMap.size())
                           .arg(added).arg(removed).arg(modified));
}

void FileDiffDialog::onExport()
{
    if (m_table->rowCount() == 0) {
        QMessageBox::information(this, "导出对比结果", "当前没有对比结果。");
        return;
    }
    const QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
    const QString savePath = QFileDialog::getSaveFileName(
        this, "导出对比结果", lastDir + "/文件对比结果.xlsx", "Excel文件(*.xlsx)");
    if (savePath.isEmpty())
        return;
    XlsxParser::exportDataTable(savePath, m_table);
    QSettings().setValue("LastOpenDir", QFileInfo(savePath).absolutePath());
    QMessageBox::information(this, "导出对比结果", "已导出到：\n" + savePath);
}
