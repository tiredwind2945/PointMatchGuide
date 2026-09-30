#include "accountrepository.h"
#include "configstore.h"
#include "passwordsecurity.h"
#include <QDir>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

namespace {
bool admin(const UserInfo &u) { return u.role == QStringLiteral("管理员"); }
bool operates(const UserInfo &u) { return admin(u) || u.role == QStringLiteral("操作员"); }
AccountResult execute(QSqlDatabase &db, const AccountRequest &r)
{
    AccountResult out;
    ConfigStore store; store.setDatabase(db);
    if (r.kind == AccountRequest::Initialize) {
        store.createTables();
        store.seedInitialAdministrator();
        if (store.getAllUsers().isEmpty()) out.error = QStringLiteral("账号库初始化失败，无法登录。");
        // Verify the append-only audit contract before accepting any session.
        QSqlQuery q(db);
        if (!q.exec("SELECT COUNT(*) FROM sqlite_master WHERE type='trigger' AND name IN ('security_audit_no_update','security_audit_no_delete')") || !q.next() || q.value(0).toInt()!=2)
            out.error = QStringLiteral("安全审计表不完整，无法登录。");
        return out;
    }
    const auto users = store.getAllUsers();
    UserInfo actor;
    for (const auto &u : users) if (u.id == r.actor.id && u.username == r.actor.username) actor = u;
    SecurityAuditEntry entry;
    entry.userId = actor.id;
    entry.username = actor.id ? actor.username : r.kind==AccountRequest::Login ? r.username.trimmed() : QStringLiteral("未登录");
    entry.action = r.action; entry.target = r.target;
    entry.result = QStringLiteral("SUCCESS");
    if (r.kind==AccountRequest::ChangePassword) entry.action="CHANGE_PASSWORD";
    else if (r.kind==AccountRequest::AddUser) {entry.action="ADD_USER";entry.target=r.username.trimmed();}
    else if (r.kind==AccountRequest::DeleteUser) {entry.action="DELETE_USER";entry.target=QString::number(r.targetId);}
    else if (r.kind==AccountRequest::Logout) entry.action="LOGOUT";

    auto denied = [&](const QString &error, const QString &result) { out.error=error; entry.result=result; };
    if (r.kind == AccountRequest::Login) {
        entry.action="LOGIN";
        if (!store.login(r.username.trimmed(), r.password, &out.user))
            denied(QStringLiteral("用户名或密码不正确，或账号已停用。"), "DENIED");
        else { entry.userId=out.user.id; entry.username=out.user.username; }
    } else {
        const bool active = actor.id>0 && actor.enabled;
        const bool ready = active && !actor.mustChangePassword;
        const bool manage = r.kind==AccountRequest::AddUser || r.kind==AccountRequest::DeleteUser || r.kind==AccountRequest::List;
        const bool allowed = r.kind==AccountRequest::ChangePassword || r.kind==AccountRequest::Logout ? active
            : ready && (manage ? admin(actor) : r.readOnly || operates(actor));
        if (!allowed) denied(QStringLiteral("当前账号无权执行此操作，请登录有权限的账号。"), "DENIED_ROLE");
        else if (r.kind==AccountRequest::Check) { out.user=actor; return out; }
        else if (r.kind==AccountRequest::List) { out.user=actor; out.users=users; out.audit=store.getSecurityAudit(); return out; }
        else if (r.kind==AccountRequest::Cancel) entry.result="CANCELLED";
        else if (r.kind==AccountRequest::Logout) entry.action="LOGOUT";
        else if (r.kind==AccountRequest::Authorize || r.kind==AccountRequest::ChangePassword) {
            if (r.kind==AccountRequest::ChangePassword) entry.action="CHANGE_PASSWORD";
            if (!store.verifyUserPassword(actor.id, r.password)) denied(QStringLiteral("密码验证失败。"), "DENIED_PASSWORD");
            else if (r.kind==AccountRequest::ChangePassword) {
                QString error;
                if (!PasswordSecurity::validateNewPassword(r.newPassword, &error)) denied(error,"FAILED");
                else if (r.newPassword==r.password) denied(QStringLiteral("新密码不能与原密码相同。"),"FAILED");
                else if (!store.changePassword(actor.id,r.newPassword)) denied(QStringLiteral("密码修改失败。"),"FAILED");
                else actor.mustChangePassword=false;
            } else entry.result="AUTHORIZED";
        } else if (r.kind==AccountRequest::AddUser) {
            entry.action="ADD_USER";entry.target=r.username.trimmed();
            QString error;
            if (!PasswordSecurity::validateNewPassword(r.newPassword,&error)) denied(error,"FAILED");
            else if (!store.addUser(r.username.trimmed(),r.newPassword,r.role)) denied(QStringLiteral("创建失败，请检查用户名是否重复、角色及账号库状态。"),"FAILED");
        } else if (r.kind==AccountRequest::DeleteUser) {
            entry.action="DELETE_USER";
            UserInfo target; int enabledAdmins=0;
            for (const auto &u:users) { if(u.id==r.targetId)target=u; if(admin(u)&&u.enabled)++enabledAdmins; }
            entry.target=target.username;
            if (!target.id || target.id==actor.id || (target.enabled&&admin(target)&&enabledAdmins<=1))
                denied(QStringLiteral("不能删除当前账号、最后一个启用的管理员或不存在的账号。"),"DENIED");
            else if (!store.deleteUser(target.id)) denied(QStringLiteral("删除账号失败。"),"FAILED");
        }
        out.user=actor;
    }
    if (entry.action.isEmpty()) entry.action="CHECK_PERMISSION";
    if (!store.appendSecurityAudit(entry)) out.error=QStringLiteral("安全审计写入失败，操作未获授权。");
    return out;
}
}
AccountResult AccountRepository::run(const QString &path, const AccountRequest &request)
{
    AccountResult out;
    if (request.kind==AccountRequest::Initialize) {
        if(!QDir().mkpath(QFileInfo(path).absolutePath())) {out.error=QStringLiteral("无法创建账号库目录。");return out;}
    } else if (!QFileInfo::exists(path)) {out.error=QStringLiteral("账号库不存在，拒绝操作。");return out;}
    const auto connection="qml-account-"+QUuid::createUuid().toString();
    {
        auto db=QSqlDatabase::addDatabase("QSQLITE",connection);
        db.setDatabaseName(path);
        db.setConnectOptions(request.kind==AccountRequest::Check ? "QSQLITE_BUSY_TIMEOUT=0" : "QSQLITE_BUSY_TIMEOUT=5000");
        if(!db.open()||!db.transaction()) out.error=db.lastError().text();
        else {
            out=execute(db,request);
            // Failed account mutations must not survive an audit failure. Denials are retained.
            if(!out.error.isEmpty() && (request.kind==AccountRequest::Initialize || out.error.startsWith(QStringLiteral("安全审计")))) db.rollback();
            else if(!db.commit()) {out.error=db.lastError().text();db.rollback();}
        }
    }
    QSqlDatabase::removeDatabase(connection);
    return out;
}
