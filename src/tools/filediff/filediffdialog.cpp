#include "filediffdialog.h"

#include "ui_filediffdialog.h"
#include "store/facade/dbmanager.h"
#include "integration/powercomm/dataparsers.h"
static_assert(RCD_PARSER_ABI_VERSION == 4, "RcdParser ABI mismatch");
#include "report/excelreportwriter.h"
#include "ui/helpers/simuuihelper.h"

#include <QComboBox>
#include <QLineEdit>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
#include <QFormLayout>
#include <QCheckBox>
#include <QSpinBox>
#include <QDialogButtonBox>
#include <QUrl>
#include <QFileDialog>
#include <QFileInfo>
#include <QFile>
#include <QSettings>
#include <QDir>
#include <QDateTime>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QApplication>
#include <QGuiApplication>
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

/// 关闭前自动复位输入法的对话框基类（避免中文输入法在窗口销毁时崩溃）
class ImeSafeDialog : public QDialog
{
public:
    using QDialog::QDialog;

protected:
    void done(int result) override
    {
        QGuiApplication::inputMethod()->reset();
        QDialog::done(result);
    }
};
} // namespace

FileDiffDialog::FileDiffDialog(QWidget *parent)
    : QDialog(parent)
    , ui(std::make_unique<Ui::FileDiffDialog>())
{
    // 允许最大化，便于查看大点表差异
    setWindowFlags(windowFlags() | Qt::WindowMaximizeButtonHint);
    ui->setupUi(this);

    // 表格交互策略（列头/列定义已在 .ui 中声明）
    ui->table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    ui->table->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->table->setAlternatingRowColors(true);
    ui->table->verticalHeader()->setVisible(false);
    ui->table->horizontalHeader()->setStretchLastSection(true);

    ui->sideTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    ui->sideTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->sideTable->setAlternatingRowColors(true);
    ui->sideTable->verticalHeader()->setVisible(false);
    ui->sideTable->horizontalHeader()->setStretchLastSection(true);

    ui->detailTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    ui->detailTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->detailTable->verticalHeader()->setVisible(false);
    ui->detailTable->horizontalHeader()->setStretchLastSection(true);

    // 上（对比表格）下（差异明细）用可拖动的分隔条，便于调整查看区域
    ui->splitter->setStretchFactor(0, 1);
    ui->splitter->setStretchFactor(1, 0);
    ui->splitter->setSizes({700, 160});

    connect(ui->mode, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &FileDiffDialog::onModeChanged);
    connect(ui->btnBrowse1, &QPushButton::clicked, this, [this]() { onBrowse(1); });
    connect(ui->btnBrowse2, &QPushButton::clicked, this, [this]() { onBrowse(2); });
    connect(ui->version1, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int i) { onVersionPicked(1, i); });
    connect(ui->version2, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int i) { onVersionPicked(2, i); });
    connect(ui->btnCompare, &QPushButton::clicked, this, &FileDiffDialog::onCompare);
    connect(ui->btnExport, &QPushButton::clicked, this, &FileDiffDialog::onExport);
    connect(ui->btnFtp, &QPushButton::clicked, this, &FileDiffDialog::onFetchRemoteRcd);
    connect(ui->btnClose, &QPushButton::clicked, this, &QDialog::accept);
    connect(ui->table, &QTableWidget::cellClicked,
            this, &FileDiffDialog::onDiffTableRowClicked);
    connect(ui->sideTable, &QTableWidget::cellClicked,
            this, &FileDiffDialog::onSideTableRowClicked);
    connect(ui->diffOnly, &QCheckBox::toggled,
            this, &FileDiffDialog::onDiffOnlyToggled);

    onModeChanged(0);
}

void FileDiffDialog::done(int result)
{
    // 修复 Windows 中文输入法兼容问题：百度/搜狗等输入法在对话框关闭、
    // 输入框随窗口销毁时，若仍持有输入上下文/组合状态，会崩溃并拖垮进程。
    // 在窗口销毁前复位输入法，丢弃未提交的输入状态。
    QGuiApplication::inputMethod()->reset();
    QDialog::done(result);
}

void FileDiffDialog::onModeChanged(int index)
{
    refreshVersionCombo(ui->version1, index == 0 ? kFileTypeScd : kFileTypeRcd);
    refreshVersionCombo(ui->version2, index == 0 ? kFileTypeScd : kFileTypeRcd);
    // 预填当前版本文件作为基准
    ui->path1->clear();
    if (ui->version1->count() > 0)
        onVersionPicked(1, 0);
    ui->path2->clear();
    ui->table->setRowCount(0);
    ui->sideTable->setRowCount(0);
    ui->detailTable->setRowCount(0);
    m_oldMap.clear();
    m_newMap.clear();
    m_rows.clear();
    ui->summary->clear();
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
    QLineEdit *path = which == 1 ? ui->path1 : ui->path2;
    QComboBox *combo = which == 1 ? ui->version1 : ui->version2;
    if (versionIndex < 0 || versionIndex >= combo->count())
        return;
    const QString p = combo->itemData(versionIndex).toString();
    if (!p.isEmpty())
        path->setText(p);
}

void FileDiffDialog::onBrowse(int which)
{
    QLineEdit *path = which == 1 ? ui->path1 : ui->path2;
    const QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
    const QString filter = ui->mode->currentIndex() == 0 ? "SCD文件(*.scd *.xml);;所有文件(*.*)"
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
    const QString p1 = ui->path1->text().trimmed();
    const QString p2 = ui->path2->text().trimmed();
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
    const bool ok1 = ui->mode->currentIndex() == 0
        ? collectScd(p1, &oldMap, &err) : collectRcd(p1, &oldMap, &err);
    const bool ok2 = ok1 && (ui->mode->currentIndex() == 0
        ? collectScd(p2, &newMap, &err) : collectRcd(p2, &newMap, &err));
    QApplication::restoreOverrideCursor();
    if (!ok1 || !ok2) {
        QMessageBox::warning(this, "文件对比", err);
        return;
    }

    m_oldMap = oldMap;
    m_newMap = newMap;
    m_rows.clear();
    computeDiff(oldMap, newMap, &m_rows);
    rebuildTables();
}

void FileDiffDialog::rebuildTables()
{
    ui->table->setRowCount(0);
    fillDiffList();
    fillSideBySide();
    ui->detailTable->setRowCount(0);

    int added = 0, removed = 0, modified = 0;
    for (const auto &r : m_rows) {
        if (r.diffType == "新增") added++;
        else if (r.diffType == "删除") removed++;
        else modified++;
    }
    ui->summary->setText(QString("旧 %1 项，新 %2 项：新增 %3，删除 %4，修改 %5")
                           .arg(m_oldMap.size()).arg(m_newMap.size())
                           .arg(added).arg(removed).arg(modified));
}

void FileDiffDialog::fillDiffList()
{
    ui->table->setRowCount(0);
    for (const auto &r : m_rows) {
        const int row = ui->table->rowCount();
        ui->table->insertRow(row);
        auto *typeItem = new QTableWidgetItem(r.diffType);
        typeItem->setForeground(diffColor(r.diffType));
        // DMA 风格：修改行标黄、新增标绿、删除标红
        QColor bg;
        if (r.diffType == "新增") bg = QColor(225, 250, 225);
        else if (r.diffType == "删除") bg = QColor(255, 228, 228);
        else bg = QColor(255, 250, 205);
        typeItem->setBackground(bg);
        ui->table->setItem(row, 0, typeItem);
        auto *keyItem = new QTableWidgetItem(r.key);
        keyItem->setBackground(bg);
        ui->table->setItem(row, 1, keyItem);
        ui->table->setItem(row, 2, new QTableWidgetItem(r.kind));
        ui->table->setItem(row, 3, new QTableWidgetItem(r.field));
        auto *oldItem = new QTableWidgetItem(r.oldVal);
        auto *newItem = new QTableWidgetItem(r.newVal);
        oldItem->setBackground(bg);
        newItem->setBackground(bg);
        ui->table->setItem(row, 4, oldItem);
        ui->table->setItem(row, 5, newItem);
    }
    resizeTableColumnsToContents(ui->table);
}

void FileDiffDialog::fillSideBySide()
{
    ui->sideTable->setRowCount(0);
    // 键并集：仅存在于一边的行自动补齐（另一边留空）
    QStringList keys;
    for (auto it = m_oldMap.constBegin(); it != m_oldMap.constEnd(); ++it)
        keys << it.key();
    for (auto it = m_newMap.constBegin(); it != m_newMap.constEnd(); ++it)
        if (!m_oldMap.contains(it.key()))
            keys << it.key();
    keys.sort();

    for (const QString &key : qAsConst(keys)) {
        const bool inOld = m_oldMap.contains(key);
        const bool inNew = m_newMap.contains(key);
        QString status = "一致";
        if (!inOld) status = "新增";
        else if (!inNew) status = "删除";
        else if (m_oldMap.value(key) != m_newMap.value(key)) status = "修改";

        const int row = ui->sideTable->rowCount();
        ui->sideTable->insertRow(row);

        QColor bg;
        QColor fg = Qt::gray;
        if (status == "新增") { bg = QColor(225, 250, 225); fg = QColor(0, 120, 0); }
        else if (status == "删除") { bg = QColor(255, 228, 228); fg = QColor(190, 0, 0); }
        else if (status == "修改") { bg = QColor(255, 250, 205); fg = QColor(180, 120, 0); }

        auto *statusItem = new QTableWidgetItem(status);
        statusItem->setForeground(fg);
        statusItem->setBackground(bg);
        auto *keyItem = new QTableWidgetItem(key);
        keyItem->setBackground(bg);
        keyItem->setData(Qt::UserRole, key);
        ui->sideTable->setItem(row, 0, statusItem);
        ui->sideTable->setItem(row, 1, keyItem);
        ui->sideTable->setItem(row, 2,
            new QTableWidgetItem(inOld ? m_oldMap.value(key).value("类型")
                                       : m_newMap.value(key).value("类型")));
        auto *oldItem = new QTableWidgetItem(inOld ? recordSummary(m_oldMap.value(key)) : QString());
        auto *newItem = new QTableWidgetItem(inNew ? recordSummary(m_newMap.value(key)) : QString());
        oldItem->setBackground(bg);
        newItem->setBackground(bg);
        ui->sideTable->setItem(row, 3, oldItem);
        ui->sideTable->setItem(row, 4, newItem);
    }
    resizeTableColumnsToContents(ui->sideTable);
    applySideFilter();
}

void FileDiffDialog::applySideFilter()
{
    for (int row = 0; row < ui->sideTable->rowCount(); ++row) {
        auto *it = ui->sideTable->item(row, 0);
        const bool show = !ui->diffOnly->isChecked()
                          || (it && it->text() != "一致");
        ui->sideTable->setRowHidden(row, !show);
    }
}

void FileDiffDialog::onDiffTableRowClicked(int row, int)
{
    auto *keyItem = ui->table->item(row, 1);
    if (keyItem)
        showDetailFor(keyItem->text());
}

void FileDiffDialog::onSideTableRowClicked(int row, int)
{
    auto *keyItem = ui->sideTable->item(row, 1);
    if (keyItem)
        showDetailFor(keyItem->data(Qt::UserRole).toString());
}

void FileDiffDialog::onDiffOnlyToggled(bool)
{
    applySideFilter();
}

void FileDiffDialog::showDetailFor(const QString &key)
{
    ui->detailTable->setRowCount(0);
    if (key.isEmpty())
        return;
    const auto oldIt = m_oldMap.constFind(key);
    const auto newIt = m_newMap.constFind(key);
    if (oldIt == m_oldMap.constEnd() && newIt == m_newMap.constEnd())
        return;

    // 拷贝一份记录再遍历，避免对临时对象取 begin/end
    const QMap<QString, QString> oldRec = oldIt != m_oldMap.constEnd() ? oldIt.value() : QMap<QString, QString>();
    const QMap<QString, QString> newRec = newIt != m_newMap.constEnd() ? newIt.value() : QMap<QString, QString>();
    QStringList fields;
    for (auto f = oldRec.constBegin(); f != oldRec.constEnd(); ++f)
        fields << f.key();
    for (auto f = newRec.constBegin(); f != newRec.constEnd(); ++f)
        if (!fields.contains(f.key()))
            fields << f.key();

    for (const QString &field : qAsConst(fields)) {
        if (field == "类型")
            continue;
        const QString oldVal = oldRec.value(field);
        const QString newVal = newRec.value(field);
        const int row = ui->detailTable->rowCount();
        ui->detailTable->insertRow(row);
        ui->detailTable->setItem(row, 0, new QTableWidgetItem(field));
        ui->detailTable->setItem(row, 1, new QTableWidgetItem(oldVal));
        ui->detailTable->setItem(row, 2, new QTableWidgetItem(newVal));
        if (oldVal != newVal) {
            for (int c = 0; c < 3; ++c)
                ui->detailTable->item(row, c)->setBackground(QColor(255, 250, 205));
        }
    }
    resizeTableColumnsToContents(ui->detailTable);
}

void FileDiffDialog::onExport()
{
    if (ui->table->rowCount() == 0) {
        QMessageBox::information(this, "导出对比结果", "当前没有对比结果。");
        return;
    }
    const QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
    const QString savePath = QFileDialog::getSaveFileName(
        this, "导出对比结果", lastDir + "/文件对比结果.xlsx", "Excel文件(*.xlsx)");
    if (savePath.isEmpty())
        return;
    ExcelReportWriter::exportDataTable(savePath, ui->table);
    QSettings().setValue("LastOpenDir", QFileInfo(savePath).absolutePath());
    QMessageBox::information(this, "导出对比结果", "已导出到：\n" + savePath);
}

// ================= 获取远端 RCD（FTP）=================

void FileDiffDialog::onFetchRemoteRcd()
{
    if (ui->mode->currentIndex() != 1) {
        QMessageBox::information(this, "获取远端RCD",
            "请先在顶部切换到「RCD文件对比」模式。");
        return;
    }

    FtpSettings ftp;
    if (!askFtpSettings(&ftp))
        return;

    const QString dest = QStandardPaths::writableLocation(QStandardPaths::TempLocation)
                         + "/remote_rcd_" + QDateTime::currentDateTime().toString("yyyyMMddHHmmss")
                         + ".rcd";
    QString err;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool ok = downloadViaFtp(ftp, dest, &err);
    QApplication::restoreOverrideCursor();
    if (!ok) {
        QFile::remove(dest);
        QMessageBox::warning(this, "获取远端RCD", "下载失败：\n" + err);
        return;
    }

    ui->path2->setText(dest);
    QMessageBox::information(this, "获取远端RCD",
        QString("已从 %1 下载 RCD 到临时文件：\n%2\n\n点击「开始对比」即可与基准文件比对。")
            .arg(ftp.host, dest));
}

bool FileDiffDialog::askFtpSettings(FtpSettings *out) const
{
    ImeSafeDialog dlg(const_cast<FileDiffDialog *>(this));
    dlg.setWindowTitle("获取远端RCD（FTP）");
    auto *form = new QFormLayout(&dlg);

    auto *hostEdit = new QLineEdit(&dlg);
    auto *portSpin = new QSpinBox(&dlg);
    portSpin->setRange(1, 65535);
    portSpin->setValue(21);
    auto *userEdit = new QLineEdit(&dlg);
    auto *passEdit = new QLineEdit(&dlg);
    passEdit->setEchoMode(QLineEdit::Password);
    auto *pathEdit = new QLineEdit(&dlg);
    pathEdit->setPlaceholderText("远端 RCD 文件路径，如 /config/RCD.rcD");

    form->addRow("FTP服务器:", hostEdit);
    form->addRow("端口:", portSpin);
    form->addRow("用户名:", userEdit);
    form->addRow("密码:", passEdit);
    form->addRow("远端文件路径:", pathEdit);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    // 记忆上次输入
    QSettings s;
    hostEdit->setText(s.value("FtpHost").toString());
    portSpin->setValue(s.value("FtpPort", 21).toInt());
    userEdit->setText(s.value("FtpUser").toString());
    pathEdit->setText(s.value("FtpRemotePath").toString());

    if (dlg.exec() != QDialog::Accepted)
        return false;
    if (hostEdit->text().trimmed().isEmpty() || pathEdit->text().trimmed().isEmpty()) {
        QMessageBox::warning(const_cast<FileDiffDialog *>(this), "获取远端RCD",
            "FTP 服务器与远端文件路径不能为空！");
        return false;
    }

    out->host = hostEdit->text().trimmed();
    out->port = static_cast<quint16>(portSpin->value());
    out->user = userEdit->text().trimmed();
    out->password = passEdit->text();
    out->remotePath = pathEdit->text().trimmed();

    s.setValue("FtpHost", out->host);
    s.setValue("FtpPort", out->port);
    s.setValue("FtpUser", out->user);
    s.setValue("FtpRemotePath", out->remotePath);
    return true;
}

bool FileDiffDialog::downloadViaFtp(const FtpSettings &ftp, const QString &destPath,
                                    QString *err) const
{
    // 用系统 curl 下载（Windows 10+ 与主流 Linux 发行版均自带），避免引入 Qt FTP 依赖
    QUrl url;
    url.setScheme("ftp");
    url.setHost(ftp.host);
    url.setPort(ftp.port);
    url.setPath(ftp.remotePath.startsWith('/') ? ftp.remotePath : "/" + ftp.remotePath);
    if (!ftp.user.isEmpty())
        url.setUserName(ftp.user);
    if (!ftp.password.isEmpty())
        url.setPassword(ftp.password);

    QProcess proc;
    proc.start("curl", {"-sS", "--connect-timeout", "10", "-o", destPath, url.toString()});
    if (!proc.waitForStarted(5000)) {
        if (err) *err = "无法启动 curl，请确认系统已安装 curl";
        return false;
    }
    if (!proc.waitForFinished(60000)) {
        proc.kill();
        if (err) *err = "FTP 下载超时";
        return false;
    }
    if (proc.exitCode() != 0) {
        if (err) *err = QString::fromUtf8(proc.readAllStandardError()).trimmed();
        return false;
    }
    return QFile::exists(destPath) && QFileInfo(destPath).size() > 0;
}
