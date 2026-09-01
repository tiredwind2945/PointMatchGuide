#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QListWidget>
#include <QStringList>
#include <memory>

class FramePreviewBuffer;

/// 通用协议报文预览控件。
///
/// 封装有界批量显示、功能分类筛选、复制、导出当前可见报文和清空行为；协议页面只负责
/// 提供原始帧及分类名称，不重复实现列表交互。
class FramePreviewWidget final : public QListWidget
{
    Q_OBJECT
public:
    explicit FramePreviewWidget(QWidget *parent = nullptr);
    ~FramePreviewWidget() override;

    /// 设置当前协议支持的分类与导出文件名前缀，例如“IEC104报文”。
    void configure(const QStringList &functionFilters, const QString &fileNamePrefix);
    void enqueueFrame(const QByteArray &raw, bool sent, int originalBytes = 0,
                      const QDateTime &observedAt = {}, const QString &function = {});
    void discardPending();

private:
    void showContextMenu(const QPoint &pos);
    void exportVisibleFrames();

    std::unique_ptr<FramePreviewBuffer> m_buffer;
    QStringList m_functionFilters;
    QString m_fileNamePrefix = QStringLiteral("协议报文");
};
