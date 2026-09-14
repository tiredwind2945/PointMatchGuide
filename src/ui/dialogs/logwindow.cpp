#include "logwindow.h"
#include "ui_logwindow.h"
#include <powercomm/logging/LogManager.h>
#include "ui/helpers/simuuihelper.h"

#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
#include <QComboBox>
#include <QLineEdit>
#include <QCheckBox>
#include <QPushButton>
#include <QLabel>
#include <QFileDialog>
#include <QFileInfo>
#include <QFile>
#include <QTextStream>
#include <QSettings>
#include <QDir>
#include <QMessageBox>
#include <QColor>
#include <QMenu>
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QShowEvent>
#include <QSignalBlocker>

namespace {
const char *kLevelNames[] = {"Debug", "Info", "Warning", "Error"};
}

LogWindow::LogWindow(PowerComm::Logging::LogManager *logger, QWidget *parent)
    : QDialog(parent)
    , m_logger(logger)
    , ui(std::make_unique<Ui::LogWindow>())
{
    // QDialog 默认窗口标志（Qt::Dialog）在 X11 下不可缩放且无最大化按钮，
    // 改为独立窗口标志以支持拖拽缩放与最大化
    setWindowFlags(Qt::Window);
    ui->setupUi(this);

    // 表格交互策略（列头/列定义已在 .ui 中声明）
    ui->table->horizontalHeader()->setStretchLastSection(true);
    ui->table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    ui->table->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    ui->table->setAlternatingRowColors(true);
    ui->table->verticalHeader()->setVisible(false);

    connect(ui->levelFilter, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &LogWindow::onFilterChanged);
    connect(ui->moduleFilter, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &LogWindow::onFilterChanged);
    connect(ui->search, &QLineEdit::textChanged, this, &LogWindow::onFilterChanged);
    connect(ui->btnClear, &QPushButton::clicked, this, [this]() {
        clearTable();
    });
    connect(ui->btnExport, &QPushButton::clicked, this, &LogWindow::onExport);
    connect(ui->btnClose, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_logger, &PowerComm::Logging::LogManager::messageLogged,
            this, &LogWindow::onMessage);

    // 右键菜单：复制选中行 / 复制全部 / 清空视图
    ui->table->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(ui->table, &QTableWidget::customContextMenuRequested,
            this, &LogWindow::onCopyContextMenu);

    // 首次显示时再回填历史。LogWindow 对象会常驻，关闭后不能继续维护隐藏表格。
}

void LogWindow::onMessage(const QDateTime &time, int level,
                          const QString &category, const QString &text)
{
    if (!isVisible()) {
        m_refreshWhenShown = true;
        return;
    }
    appendRow(time, level, category, text);
    addModule(category);
    if (ui->autoScroll->isChecked())
        ui->table->scrollToBottom();
}

void LogWindow::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    if (m_refreshWhenShown)
        reloadRecentMessages();
}

void LogWindow::reloadRecentMessages()
{
    const auto history = m_logger->recentMessages();
    const QSignalBlocker blocker(ui->table);
    const bool updatesEnabled = ui->table->updatesEnabled();
    ui->table->setUpdatesEnabled(false);
    ui->table->setRowCount(0);
    m_modules.clear();
    for (const auto &entry : history) {
        if (m_viewClearedAt.isValid() && entry.time <= m_viewClearedAt)
            continue;
        appendRow(entry.time, entry.level, entry.category, entry.text);
        if (!entry.category.isEmpty())
            m_modules.insert(entry.category);
    }
    refreshModuleCombo();
    onFilterChanged();
    resizeTableColumnsToContents(ui->table);
    ui->table->setUpdatesEnabled(updatesEnabled);
    if (ui->autoScroll->isChecked())
        ui->table->scrollToBottom();
    m_refreshWhenShown = false;
}

void LogWindow::appendRow(const QDateTime &time, int level,
                          const QString &category, const QString &text)
{
    // 批量淘汰最旧行，避免达到上限后每条消息都触发一次全表前移。
    if (ui->table->rowCount() >= kMaxRows) {
        const bool updatesEnabled = ui->table->updatesEnabled();
        ui->table->setUpdatesEnabled(false);
        for (int i = 0; i < kTrimRows; ++i)
            ui->table->removeRow(0);
        ui->table->setUpdatesEnabled(updatesEnabled);
    }

    const int row = ui->table->rowCount();
    ui->table->insertRow(row);

    auto *timeItem = new QTableWidgetItem(time.toString("HH:mm:ss.zzz"));
    auto *levelItem = new QTableWidgetItem(QString::fromLatin1(kLevelNames[level]));
    switch (level) {
    case 3: levelItem->setForeground(Qt::red); break;
    case 2: levelItem->setForeground(QColor(255, 140, 0)); break;
    default: break;
    }
    auto *catItem = new QTableWidgetItem(category);
    auto *textItem = new QTableWidgetItem(text);
    textItem->setToolTip(text);
    textItem->setData(Qt::UserRole, text);   // 搜索用原始文本

    ui->table->setItem(row, 0, timeItem);
    ui->table->setItem(row, 1, levelItem);
    ui->table->setItem(row, 2, catItem);
    ui->table->setItem(row, 3, textItem);
    ui->table->setRowHidden(row, !rowVisible(row));

    // 流式自适应：仅对新内容更宽的列加宽（内容列拉伸，无需处理）
    ensureColumnWidth(0, timeItem->text());
    ensureColumnWidth(1, levelItem->text());
    ensureColumnWidth(2, category);
}

// 列宽自适应（带 padding 补偿）：新文本超出当前列宽时才加宽
void LogWindow::ensureColumnWidth(int col, const QString &text)
{
    QHeaderView *header = ui->table->horizontalHeader();
    if (!header || col >= header->count())
        return;
    // 单元格 QSS padding 左右各 9px，加宽时需预留，防内容截断
    const int need = ui->table->fontMetrics().horizontalAdvance(text) + 18;
    if (need > header->sectionSize(col))
        ui->table->setColumnWidth(col, need);
}

// 增量登记新分类：只有出现新模块时才重建下拉框
void LogWindow::addModule(const QString &category)
{
    if (category.isEmpty() || m_modules.contains(category))
        return;
    m_modules.insert(category);
    refreshModuleCombo();
}

// 清空视图并复位模块下拉框（清空视图后旧模块不应再出现在筛选项中）
void LogWindow::clearTable()
{
    ui->table->setRowCount(0);
    m_viewClearedAt = QDateTime::currentDateTime();
    m_refreshWhenShown = false;
    m_modules.clear();
    ui->moduleFilter->blockSignals(true);
    ui->moduleFilter->clear();
    ui->moduleFilter->addItem("全部模块");
    ui->moduleFilter->blockSignals(false);
}

void LogWindow::refreshModuleCombo()
{
    const QString current = ui->moduleFilter->currentText();
    // 从已登记的模块集合重建下拉（不再遍历全表，避免随行数增长退化为 O(n²)）
    QStringList sorted(m_modules.begin(), m_modules.end());
    sorted.sort();
    ui->moduleFilter->blockSignals(true);
    ui->moduleFilter->clear();
    ui->moduleFilter->addItem("全部模块");
    ui->moduleFilter->addItems(sorted);
    const int idx = ui->moduleFilter->findText(current);
    ui->moduleFilter->setCurrentIndex(idx >= 0 ? idx : 0);
    ui->moduleFilter->blockSignals(false);
}

bool LogWindow::rowVisible(int row) const
{
    auto *levelItem = ui->table->item(row, 1);
    auto *catItem = ui->table->item(row, 2);
    auto *textItem = ui->table->item(row, 3);
    if (!levelItem || !catItem || !textItem)
        return true;

    const QString kw = ui->search->text().trimmed();
    if (!kw.isEmpty() && !textItem->data(Qt::UserRole).toString().contains(kw, Qt::CaseInsensitive))
        return false;
    const int levelIdx = ui->levelFilter->currentIndex();
    if (levelIdx > 0 && levelItem->text() != ui->levelFilter->currentText())
        return false;
    const QString mod = ui->moduleFilter->currentText();
    if (mod != "全部模块" && catItem->text() != mod)
        return false;
    return true;
}

void LogWindow::onFilterChanged()
{
    for (int r = 0; r < ui->table->rowCount(); ++r)
        ui->table->setRowHidden(r, !rowVisible(r));
}

void LogWindow::onExport()
{
    if (ui->table->rowCount() == 0) {
        QMessageBox::information(this, "导出日志", "当前没有可导出的日志。");
        return;
    }
    const QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
    const QString savePath = QFileDialog::getSaveFileName(
        this, "导出日志", lastDir + "/系统日志.csv", "CSV文件(*.csv)");
    if (savePath.isEmpty())
        return;

    QFile out(savePath);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, "导出日志", "无法写入文件：" + savePath);
        return;
    }
    QTextStream ts(&out);
    ts.setCodec("UTF-8");
    ts << "时间,等级,模块,内容\n";
    for (int r = 0; r < ui->table->rowCount(); ++r) {
        if (ui->table->isRowHidden(r))
            continue;
        QStringList cells;
        for (int c = 0; c < 4; ++c) {
            QString v = ui->table->item(r, c) ? ui->table->item(r, c)->text() : QString();
            v.replace("\"", "\"\"");
            cells << "\"" + v + "\"";
        }
        ts << cells.join(",") << "\n";
    }
    out.close();
    QSettings().setValue("LastOpenDir", QFileInfo(savePath).absolutePath());
    QMessageBox::information(this, "导出日志", "日志已导出到：\n" + savePath);
}

// 将若干行拼成便于粘贴的文本（每行: 时间\t等级\t模块\t内容）
QString LogWindow::rowsToText(const QList<int> &rows) const
{
    QStringList lines;
    for (int r : rows) {
        QStringList cells;
        for (int c = 0; c < 4; ++c) {
            QTableWidgetItem *it = ui->table->item(r, c);
            cells << (it ? it->text() : QString());
        }
        lines << cells.join('\t');
    }
    return lines.join('\n');
}

// 复制当前选中的行（未选中行时退化为复制光标所在行）
void LogWindow::onCopySelected()
{
    QList<int> rows;
    const auto selected = ui->table->selectionModel()->selectedRows();
    for (const auto &idx : selected)
        rows << idx.row();
    if (rows.isEmpty()) {
        const int cur = ui->table->currentRow();
        if (cur >= 0)
            rows << cur;
    }
    if (!rows.isEmpty())
        QApplication::clipboard()->setText(rowsToText(rows));
}

// 复制当前可见（未被过滤隐藏）的全部行
void LogWindow::onCopyAll()
{
    QList<int> rows;
    for (int r = 0; r < ui->table->rowCount(); ++r) {
        if (!ui->table->isRowHidden(r))
            rows << r;
    }
    if (!rows.isEmpty())
        QApplication::clipboard()->setText(rowsToText(rows));
}

// 表格右键菜单入口
void LogWindow::onCopyContextMenu(const QPoint &pos)
{
    QMenu menu(this);
    QAction *actCopySel = menu.addAction("复制选中行");
    QAction *actCopyAll = menu.addAction("复制全部");
    menu.addSeparator();
    QAction *actClear = menu.addAction("清空视图");
    QAction *selected = menu.exec(ui->table->viewport()->mapToGlobal(pos));
    if (selected == actCopySel) {
        onCopySelected();
    } else if (selected == actCopyAll) {
        onCopyAll();
    } else if (selected == actClear) {
        clearTable();
    }
}
