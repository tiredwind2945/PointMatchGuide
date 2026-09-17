#pragma once

#include <QObject>
#include <QHash>

class QWidget;

/// 对会改变现场/模拟状态的 UI 动作执行角色校验、口令复核和审计。
class OperationAuthorizationFilter : public QObject
{
    Q_OBJECT
public:
    explicit OperationAuthorizationFilter(QWidget *dialogParent);

    void protect(QObject *target, const QString &action, const QString &description);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    struct ActionInfo
    {
        QString action;
        QString description;
    };

    bool authorize(const ActionInfo &info, QObject *target);

    QWidget *m_dialogParent = nullptr;
    QHash<QObject *, ActionInfo> m_actions;
    bool m_promptActive = false;
};
