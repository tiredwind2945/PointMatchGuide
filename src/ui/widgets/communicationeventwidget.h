#pragma once

#include <QDateTime>
#include <QListWidget>

/// 通用通信事件控件。
///
/// 104/61850 页面共用时间戳格式、容量裁剪、多选复制和清空交互；业务 Controller
/// 只追加事件文本，不再关心 QListWidget 的维护细节。
class CommunicationEventWidget final : public QListWidget
{
    Q_OBJECT
public:
    static constexpr int MaxRows = 1000;
    static constexpr int TrimmedRows = 900;

    explicit CommunicationEventWidget(QWidget *parent = nullptr);

    void appendEvent(const QString &event, const QDateTime &observedAt = {});

private:
    void showContextMenu(const QPoint &pos);
};
