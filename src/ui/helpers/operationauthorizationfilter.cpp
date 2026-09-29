#include "ui/helpers/operationauthorizationfilter.h"

#include "store/facade/dbmanager.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QEvent>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QWidget>

OperationAuthorizationFilter::OperationAuthorizationFilter(QWidget *dialogParent)
    : QObject(dialogParent)
    , m_dialogParent(dialogParent)
{
}

void OperationAuthorizationFilter::protect(QObject *target, const QString &action,
                                             const QString &description)
{
#if !POINTMATCH_ENABLE_TEST_SECURITY
    Q_UNUSED(target);
    Q_UNUSED(action);
    Q_UNUSED(description);
    return;
#else
    if (!target)
        return;
    m_actions.insert(target, {action, description});
    target->installEventFilter(this);
    if (auto *widget = qobject_cast<QWidget *>(target)) {
        widget->setToolTip(widget->toolTip()
            + (widget->toolTip().isEmpty() ? QString() : QStringLiteral("\n"))
            + QStringLiteral("执行前需要当前用户口令复核，操作将写入安全审计。"));
    }
#endif
}

bool OperationAuthorizationFilter::eventFilter(QObject *watched, QEvent *event)
{
    const auto found = m_actions.constFind(watched);
    if (found == m_actions.cend() || m_promptActive)
        return QObject::eventFilter(watched, event);

    bool triggersAction = false;
    if (qobject_cast<QAbstractButton *>(watched)) {
        triggersAction = event->type() == QEvent::MouseButtonRelease;
        if (event->type() == QEvent::KeyRelease) {
            const auto *key = static_cast<QKeyEvent *>(event);
            triggersAction = !key->isAutoRepeat()
                && (key->key() == Qt::Key_Space || key->key() == Qt::Key_Return
                    || key->key() == Qt::Key_Enter);
        }
    } else {
        triggersAction = event->type() == QEvent::MouseButtonDblClick;
    }
    if (!triggersAction)
        return QObject::eventFilter(watched, event);

    m_promptActive = true;
    const bool accepted = authorize(found.value(), watched);
    m_promptActive = false;
    if (!accepted) {
        if (auto *button = qobject_cast<QAbstractButton *>(watched))
            button->setDown(false);
    }
    return !accepted;
}

bool OperationAuthorizationFilter::authorize(const ActionInfo &info, QObject *target)
{
    auto &database = DBManager::instance();
    const QString auditTarget = target->objectName().isEmpty()
        ? info.description : target->objectName();
    if (!database.canCurrentUser(DBManager::UserPermission::Operate)) {
        database.recordSecurityAudit(info.action, auditTarget, info.description,
                                     QStringLiteral("DENIED_ROLE"));
        QMessageBox::warning(m_dialogParent, QStringLiteral("权限不足"),
                             QStringLiteral("当前账号为只读角色，不能执行“%1”。")
                                 .arg(info.description));
        return false;
    }

    bool ok = false;
    const QString password = QInputDialog::getText(
        m_dialogParent, QStringLiteral("控制操作身份复核"),
        QStringLiteral("操作：%1\n用户：%2\n请输入当前用户密码：")
            .arg(info.description, database.currentUsername()),
        QLineEdit::Password, QString(), &ok);
    if (!ok) {
        database.recordSecurityAudit(info.action, auditTarget, info.description,
                                     QStringLiteral("CANCELLED"));
        return false;
    }
    if (!database.reauthenticateCurrentUser(password)) {
        database.recordSecurityAudit(info.action, auditTarget, info.description,
                                     QStringLiteral("DENIED_PASSWORD"));
        QMessageBox::warning(m_dialogParent, QStringLiteral("身份复核失败"),
                             QStringLiteral("密码错误，操作已阻止。"));
        return false;
    }
    database.recordSecurityAudit(info.action, auditTarget, info.description,
                                 QStringLiteral("AUTHORIZED"));
    return true;
}
