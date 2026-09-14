#pragma once

#include <QDialog>
#include <QDateTime>
#include <QSet>
#include <memory>

#include "ui_logwindow.h"

namespace PowerComm::Logging { class LogManager; }
class QShowEvent;

/// 系统日志窗口（UI 层，订阅 LogManager::messageLogged 展示）
///
/// 四列（时间/等级/模块/内容），支持等级+模块过滤、关键字搜索、
/// 自动滚动、清空视图与导出 CSV；窗口只展示，不负责落盘。
class LogWindow : public QDialog
{
    Q_OBJECT
public:
    explicit LogWindow(PowerComm::Logging::LogManager *logger,
                       QWidget *parent = nullptr);

protected:
    void showEvent(QShowEvent *event) override;

private slots:
    void onMessage(const QDateTime &time, int level,
                   const QString &category, const QString &text);
    void onFilterChanged();
    void onExport();
    void onCopySelected();
    void onCopyAll();
    void onCopyContextMenu(const QPoint &pos);

private:
    void appendRow(const QDateTime &time, int level,
                   const QString &category, const QString &text);
    /// 隐藏期间不维护 QTableWidget；再次显示时从 LogManager 有界会话缓存重建。
    void reloadRecentMessages();
    /// 流式插入时仅当新内容超过当前列宽才加宽（避免每消息全表 resize 的 O(n) 开销），
    /// 宽度按单元格 QSS padding 补偿（左右各 9px）
    void ensureColumnWidth(int col, const QString &text);
    /// 增量登记新分类：仅当出现新模块时才重建下拉框（避免每消息 O(行数) 刷新）
    void addModule(const QString &category);
    /// 清空视图并复位模块下拉框
    void clearTable();
    void refreshModuleCombo();
    bool rowVisible(int row) const;
    QString rowsToText(const QList<int> &rows) const;

    PowerComm::Logging::LogManager *m_logger;

    /// 由 .ui 生成的界面成员（结构/布局见 ui/dialogs/logwindow.ui）
    std::unique_ptr<Ui::LogWindow> ui;

    QSet<QString> m_modules;   // 已出现的分类
    bool m_refreshWhenShown = true;
    QDateTime m_viewClearedAt;
    static constexpr int kMaxRows = 5000;
    static constexpr int kTrimRows = 500;
};
