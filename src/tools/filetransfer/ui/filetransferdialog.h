#pragma once

#include "tools/filetransfer/core/remotefileinfo.h"
#include "tools/filetransfer/ui/filetransfercontroller.h"

#include <QDialog>
#include <QElapsedTimer>
#include <QTreeWidgetItem>
#include <memory>

namespace Ui { class FileTransferDialog; }

/// 文件传输工具对话框。
/// 负责 UI 交互与展示；用例编排委托给 FileTransferController。
class FileTransferDialog : public QDialog
{
    Q_OBJECT

public:
    explicit FileTransferDialog(QWidget *parent = nullptr);
    ~FileTransferDialog() override;

private slots:
    // 连接管理
    void onProtocolChanged(int index);
    void onConnectClicked();
    void onDisconnectClicked();
    void onBrowseLocalPath();
    void onOpenLocalDir();
    void onToggleAdvanced();

    // 文件浏览
    void onRefreshDir();
    void onGoToPath();
    void onTreeItemExpanded(QTreeWidgetItem *item);
    void onTreeItemDoubleClicked(QTreeWidgetItem *item, int column);
    void onTreeContextMenu(const QPoint &pos);

    // 文件操作
    void onDownloadClicked();
    void onStopClicked();

    // 控制器信号
    void onControllerStateChanged(FileTransfer::State state);
    void onFileListReceived(const QString &path,
                            const QList<FileTransfer::RemoteFileInfo> &files);
    void onTransferProgress(qint64 current, qint64 total);
    void onTransferFinished(bool success, const QString &message);
    void onProtocolLog(const QString &direction, const QString &message);
    void onRawFrame(bool isTx, const QByteArray &data);
    void onRecordAdded(const FileTransfer::TransferRecord &record);
    void onButtonStateChanged();

    // 日志
    void onClearLog();

private:
    void setupConnections();
    void updateButtonStates(const FileTransfer::ButtonFlags &flags);
    void updateFileTree(const QString &path, const QList<FileTransfer::RemoteFileInfo> &files);
    void showFileSelectionInfo(const QString &name, const QString &path,
                               bool isDir, qint64 size, const QDateTime &time);
    void appendProtocolLog(const QString &direction, const QString &text);
    void appendRawLog(bool isTx, const QByteArray &data);
    void addTransferRecord(const FileTransfer::TransferRecord &record);
    void setConnectionStatus(const QString &text, const QString &color);
    void showTransferProgress(const QString &fileName, qint64 current, qint64 total);
    void clearTransferProgress();

    std::unique_ptr<Ui::FileTransferDialog> ui;
    FileTransfer::FileTransferController *m_controller;

    // 远端目录状态
    QString m_currentRemotePath = QStringLiteral("/");
    QTreeWidgetItem *m_rootItem = nullptr;

    // 当前选中文件
    QString m_selectedRemotePath;
    QString m_selectedFileName;
    bool m_selectedIsDir = false;
    qint64 m_selectedSize = 0;

    // 传输进度追踪
    QElapsedTimer m_speedTimer;
    qint64 m_lastSpeedBytes = 0;
    double m_currentSpeed = 0.0;
};
