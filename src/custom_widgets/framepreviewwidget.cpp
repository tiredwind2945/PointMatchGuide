#include "custom_widgets/framepreviewwidget.h"
#include "custom_widgets/framepreviewbuffer.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QMenu>
#include <QMessageBox>
#include <QStandardPaths>

FramePreviewWidget::FramePreviewWidget(QWidget *parent)
    : QListWidget(parent), m_buffer(std::make_unique<FramePreviewBuffer>(this))
{
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setContextMenuPolicy(Qt::CustomContextMenu);
    connect(this, &QListWidget::customContextMenuRequested,
            this, &FramePreviewWidget::showContextMenu);
}

FramePreviewWidget::~FramePreviewWidget() = default;

void FramePreviewWidget::configure(const QStringList &functionFilters,
                                   const QString &fileNamePrefix)
{
    m_functionFilters = functionFilters;
    m_functionFilters.removeDuplicates();
    m_fileNamePrefix = fileNamePrefix.trimmed().isEmpty()
        ? QStringLiteral("协议报文") : fileNamePrefix.trimmed();
}

void FramePreviewWidget::enqueueFrame(const QByteArray &raw, bool sent, int originalBytes,
                                      const QDateTime &observedAt, const QString &function)
{
    m_buffer->enqueue(raw, sent, originalBytes, observedAt, function);
}

void FramePreviewWidget::discardPending()
{
    m_buffer->discardPending();
}

void FramePreviewWidget::showContextMenu(const QPoint &pos)
{
    if (QListWidgetItem *clicked = itemAt(pos); clicked && !clicked->isSelected()) {
        clearSelection();
        clicked->setSelected(true);
    }

    QMenu menu(this);
    QAction *copy = menu.addAction(QStringLiteral("复制"));
    QMenu *filterMenu = menu.addMenu(QStringLiteral("筛选报文"));
    auto *filterGroup = new QActionGroup(filterMenu);
    filterGroup->setExclusive(true);
    QAction *showAll = filterMenu->addAction(QStringLiteral("全部报文"));
    showAll->setCheckable(true);
    filterGroup->addAction(showAll);
    const QString activeFilter = m_buffer->functionFilter();
    showAll->setChecked(activeFilter.isEmpty());

    QList<QAction *> functionActions;
    for (const QString &function : m_functionFilters) {
        QAction *action = filterMenu->addAction(function);
        action->setCheckable(true);
        action->setData(function);
        action->setChecked(activeFilter == function);
        filterGroup->addAction(action);
        functionActions.append(action);
    }

    QAction *exportVisible = menu.addAction(QStringLiteral("导出当前显示报文"));
    menu.addSeparator();
    QAction *clearFrames = menu.addAction(QStringLiteral("清空"));
    copy->setEnabled(!selectedItems().isEmpty());
    exportVisible->setEnabled(m_buffer->visibleFrameCount() > 0);

    QAction *selected = menu.exec(viewport()->mapToGlobal(pos));
    if (selected == showAll) {
        m_buffer->setFunctionFilter(QString());
    } else if (functionActions.contains(selected)) {
        m_buffer->setFunctionFilter(selected->data().toString());
    } else if (selected == copy) {
        QStringList lines;
        for (const QListWidgetItem *item : selectedItems())
            lines.append(item->text());
        QApplication::clipboard()->setText(lines.join(QLatin1Char('\n')));
    } else if (selected == clearFrames) {
        m_buffer->discardPending();
        clear();
    } else if (selected == exportVisible) {
        exportVisibleFrames();
    }
}

void FramePreviewWidget::exportVisibleFrames()
{
    QString directory = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (directory.isEmpty())
        directory = QDir::homePath();
    const QString suggested = QDir(directory).filePath(
        QStringLiteral("%1_%2.txt")
            .arg(m_fileNamePrefix,
                 QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss"))));
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("导出当前显示报文"), suggested,
        QStringLiteral("文本文件 (*.txt);;所有文件 (*)"));
    if (path.isEmpty())
        return;

    QString error;
    if (!m_buffer->exportCurrentFrames(path, &error)) {
        QMessageBox::warning(this, QStringLiteral("导出报文"),
                             QStringLiteral("导出失败：%1").arg(error));
        return;
    }
    QMessageBox::information(this, QStringLiteral("导出报文"),
                             QStringLiteral("已导出 %1 条报文。\n%2")
                                 .arg(m_buffer->visibleFrameCount())
                                 .arg(QDir::toNativeSeparators(path)));
}
