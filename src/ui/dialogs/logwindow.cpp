#include "logwindow.h"
#include "logging/logmanager.h"
#include "ui/simuui_helper.h"

#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
#include <QComboBox>
#include <QLineEdit>
#include <QCheckBox>
#include <QPushButton>
#include <QLabel>
#include <QVBoxLayout>
#include <QHBoxLayout>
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

namespace {
const char *kLevelNames[] = {"Debug", "Info", "Warning", "Error"};
}

LogWindow::LogWindow(LogManager *logger, QWidget *parent)
    : QDialog(parent)
    , m_logger(logger)
{
    setWindowTitle("系统日志");
    // QDialog 默认窗口标志（Qt::Dialog）在 X11 下不可缩放且无最大化按钮，
    // 改为独立窗口标志以支持拖拽缩放与最大化
    setWindowFlags(Qt::Window);
    resize(900, 500);
    setMinimumSize(600, 360);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(4);
    m_table->setHorizontalHeaderLabels({"时间", "等级", "模块", "内容"});
    // 前三列按内容自适应，内容列拉伸填充
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_table->setAlternatingRowColors(true);
    m_table->verticalHeader()->setVisible(false);

    m_levelFilter = new QComboBox(this);
    m_levelFilter->addItems({"全部等级", "Error", "Warning", "Info", "Debug"});
    m_moduleFilter = new QComboBox(this);
    m_moduleFilter->addItem("全部模块");
    m_search = new QLineEdit(this);
    m_search->setPlaceholderText("搜索内容关键字…");
    m_autoScroll = new QCheckBox("自动滚动", this);
    m_autoScroll->setChecked(true);

    auto *btnClear = new QPushButton("清空视图", this);
    auto *btnExport = new QPushButton("导出CSV", this);
    auto *btnClose = new QPushButton("关闭", this);

    auto *toolbar = new QHBoxLayout;
    toolbar->addWidget(new QLabel("等级:", this));
    toolbar->addWidget(m_levelFilter);
    toolbar->addWidget(new QLabel("模块:", this));
    toolbar->addWidget(m_moduleFilter);
    toolbar->addWidget(m_search, 1);
    toolbar->addWidget(m_autoScroll);
    toolbar->addWidget(btnClear);
    toolbar->addWidget(btnExport);
    toolbar->addWidget(btnClose);

    auto *root = new QVBoxLayout(this);
    root->addLayout(toolbar);
    root->addWidget(m_table, 1);

    connect(m_levelFilter, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &LogWindow::onFilterChanged);
    connect(m_moduleFilter, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &LogWindow::onFilterChanged);
    connect(m_search, &QLineEdit::textChanged, this, &LogWindow::onFilterChanged);
    connect(btnClear, &QPushButton::clicked, this, [this]() {
        clearTable();
    });
    connect(btnExport, &QPushButton::clicked, this, &LogWindow::onExport);
    connect(btnClose, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_logger, &LogManager::messageLogged, this, &LogWindow::onMessage);

    // 右键菜单：复制选中行 / 复制全部 / 清空视图
    m_table->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_table, &QTableWidget::customContextMenuRequested,
            this, &LogWindow::onCopyContextMenu);

    // 回填创建前的历史日志：messageLogged 信号不会重发，
    // 窗口创建前的消息从 LogManager 的会话缓冲读取（否则弹窗打开时为空）
    const auto history = m_logger->recentMessages();
    for (const auto &e : history) {
        appendRow(e.time, e.level, e.category, e.text);
        addModule(e.category);
    }
    // 回填完成后统一按内容+padding 自适应前三列（Interactive 模式下手动列宽）
    resizeTableColumnsToContents(m_table);
}

void LogWindow::onMessage(const QDateTime &time, int level,
                          const QString &category, const QString &text)
{
    appendRow(time, level, category, text);
    addModule(category);
    if (m_autoScroll->isChecked())
        m_table->scrollToBottom();
}

void LogWindow::appendRow(const QDateTime &time, int level,
                          const QString &category, const QString &text)
{
    // 上限控制：超限时移除最旧一行
    if (m_table->rowCount() >= kMaxRows)
        m_table->removeRow(0);

    const int row = m_table->rowCount();
    m_table->insertRow(row);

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

    m_table->setItem(row, 0, timeItem);
    m_table->setItem(row, 1, levelItem);
    m_table->setItem(row, 2, catItem);
    m_table->setItem(row, 3, textItem);
    m_table->setRowHidden(row, !rowVisible(row));

    // 流式自适应：仅对新内容更宽的列加宽（内容列拉伸，无需处理）
    ensureColumnWidth(0, timeItem->text());
    ensureColumnWidth(1, levelItem->text());
    ensureColumnWidth(2, category);
}

// 列宽自适应（带 padding 补偿）：新文本超出当前列宽时才加宽
void LogWindow::ensureColumnWidth(int col, const QString &text)
{
    QHeaderView *header = m_table->horizontalHeader();
    if (!header || col >= header->count())
        return;
    // 单元格 QSS padding 左右各 9px，加宽时需预留，防内容截断
    const int need = m_table->fontMetrics().horizontalAdvance(text) + 18;
    if (need > header->sectionSize(col))
        m_table->setColumnWidth(col, need);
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
    m_table->setRowCount(0);
    m_modules.clear();
    m_moduleFilter->blockSignals(true);
    m_moduleFilter->clear();
    m_moduleFilter->addItem("全部模块");
    m_moduleFilter->blockSignals(false);
}

void LogWindow::refreshModuleCombo()
{
    const QString current = m_moduleFilter->currentText();
    // 从已登记的模块集合重建下拉（不再遍历全表，避免随行数增长退化为 O(n²)）
    QStringList sorted(m_modules.begin(), m_modules.end());
    sorted.sort();
    m_moduleFilter->blockSignals(true);
    m_moduleFilter->clear();
    m_moduleFilter->addItem("全部模块");
    m_moduleFilter->addItems(sorted);
    const int idx = m_moduleFilter->findText(current);
    m_moduleFilter->setCurrentIndex(idx >= 0 ? idx : 0);
    m_moduleFilter->blockSignals(false);
}

bool LogWindow::rowVisible(int row) const
{
    auto *levelItem = m_table->item(row, 1);
    auto *catItem = m_table->item(row, 2);
    auto *textItem = m_table->item(row, 3);
    if (!levelItem || !catItem || !textItem)
        return true;

    const QString kw = m_search->text().trimmed();
    if (!kw.isEmpty() && !textItem->data(Qt::UserRole).toString().contains(kw, Qt::CaseInsensitive))
        return false;
    const int levelIdx = m_levelFilter->currentIndex();
    if (levelIdx > 0 && levelItem->text() != m_levelFilter->currentText())
        return false;
    const QString mod = m_moduleFilter->currentText();
    if (mod != "全部模块" && catItem->text() != mod)
        return false;
    return true;
}

void LogWindow::onFilterChanged()
{
    for (int r = 0; r < m_table->rowCount(); ++r)
        m_table->setRowHidden(r, !rowVisible(r));
}

void LogWindow::onExport()
{
    if (m_table->rowCount() == 0) {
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
    for (int r = 0; r < m_table->rowCount(); ++r) {
        if (m_table->isRowHidden(r))
            continue;
        QStringList cells;
        for (int c = 0; c < 4; ++c) {
            QString v = m_table->item(r, c) ? m_table->item(r, c)->text() : QString();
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
            QTableWidgetItem *it = m_table->item(r, c);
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
    const auto selected = m_table->selectionModel()->selectedRows();
    for (const auto &idx : selected)
        rows << idx.row();
    if (rows.isEmpty()) {
        const int cur = m_table->currentRow();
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
    for (int r = 0; r < m_table->rowCount(); ++r) {
        if (!m_table->isRowHidden(r))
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
    QAction *selected = menu.exec(m_table->viewport()->mapToGlobal(pos));
    if (selected == actCopySel) {
        onCopySelected();
    } else if (selected == actCopyAll) {
        onCopyAll();
    } else if (selected == actClear) {
        clearTable();
    }
}
