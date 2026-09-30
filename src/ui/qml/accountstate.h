#pragma once
#include "store/metadata/accountrepository.h"
#include <QFutureWatcher>
#include <QPointer>
#include <QVariantList>
#include <functional>

class AccountState final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled CONSTANT)
    Q_PROPERTY(bool initialized READ initialized NOTIFY changed)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(bool authenticated READ authenticated NOTIFY changed)
    Q_PROPERTY(bool mustChangePassword READ mustChangePassword NOTIFY changed)
    Q_PROPERTY(bool canOperate READ canOperate NOTIFY changed)
    Q_PROPERTY(bool canManageUsers READ canManageUsers NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool pending READ pending NOTIFY changed)
    Q_PROPERTY(QString username READ username NOTIFY changed)
    Q_PROPERTY(QString role READ role NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString operation READ operation NOTIFY changed)
    Q_PROPERTY(QVariantList users READ users NOTIFY changed)
    Q_PROPERTY(QVariantList audit READ audit NOTIFY changed)
public:
    explicit AccountState(QObject *parent=nullptr, const QString &path={});
    ~AccountState() override;
    bool enabled() const;
    bool initialized() const { return !enabled() || m_initialized; }
    bool ready() const { return !enabled() || (authenticated() && !mustChangePassword()); }
    bool authenticated() const { return !enabled() || m_user.id>0; }
    bool mustChangePassword() const { return enabled() && m_user.mustChangePassword; }
    bool canOperate() const;
    bool canManageUsers() const;
    bool busy() const { return m_busy; }
    bool pending() const { return bool(m_callback); }
    bool locked() const { return enabled() && (busy() || pending()); }
    QString username() const { return enabled()?m_user.username:QStringLiteral("本地操作员"); }
    QString role() const { return enabled()?m_user.role:QStringLiteral("操作员"); }
    QString message() const { return m_message; }
    QString operation() const { return m_target; }
    QVariantList users() const;
    QVariantList audit() const;
    UserInfo identity() const { return m_user; }
    QString configPath() const { return m_path; }
    void setLogoutGuard(std::function<bool()> guard) { m_logoutGuard=std::move(guard); }
    bool check(bool readOnly=false);
    // A grant can only be consumed by the original owner/action during its callback.
    bool authorize(QObject *owner, const QString &action, const QString &target, std::function<void()> retry);
    void invalidate(QObject *owner);
    Q_INVOKABLE void initialize();
    Q_INVOKABLE void login(const QString &username,const QString &password);
    Q_INVOKABLE void changePassword(const QString &oldPassword,const QString &newPassword);
    Q_INVOKABLE void addUser(const QString &username,const QString &password,const QString &role);
    Q_INVOKABLE void deleteUser(int id);
    Q_INVOKABLE void refreshUsers();
    Q_INVOKABLE void confirmOperation(const QString &password);
    Q_INVOKABLE void cancelOperation();
    Q_INVOKABLE void logout();
signals:
    void changed();
private:
    void submit(AccountRequest request,std::function<void(const AccountResult&)> completed={});
    void clearPending();
    QString m_path,m_message,m_action,m_target,m_grantAction;
    UserInfo m_user;
    QVector<UserInfo> m_users;
    QVector<SecurityAuditEntry> m_audit;
    QFutureWatcher<AccountResult> m_worker;
    std::function<void(const AccountResult&)> m_completed;
    std::function<void()> m_callback;
    std::function<bool()> m_logoutGuard;
    QPointer<QObject> m_owner,m_grantOwner;
    quint64 m_generation=0;
    bool m_busy=false,m_initialized=false;
};
