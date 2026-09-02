#pragma once

#include <QObject>
#include <QPointer>

#include <memory>

class Iec104ClientDialog;
class QWidget;

/// 编排主站模拟预验收模式的独立 IEC 104 工作台生命周期。
class MasterStationSimulationController final : public QObject
{
    Q_OBJECT

public:
    explicit MasterStationSimulationController(QWidget *host,
                                               QObject *parent = nullptr);
    ~MasterStationSimulationController() override;

    void showWorkspace();
    void closeWorkspace();
    bool isWorkspaceActive() const;

private:
    QPointer<QWidget> m_host;
    std::unique_ptr<Iec104ClientDialog> m_dialog;
};
