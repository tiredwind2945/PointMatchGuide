#include "accountstate.h"
#include <QDir>
#include <QStandardPaths>
#include <QTimer>
#include <QtConcurrentRun>

AccountState::AccountState(QObject *parent,const QString &path):QObject(parent),m_path(path.isEmpty()?QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)).filePath("config.db"):path)
{
    connect(&m_worker,&QFutureWatcher<AccountResult>::finished,this,[this]{
        const auto result=m_worker.result();m_busy=false;m_message=result.error;
        auto completed=std::move(m_completed);m_completed={};
        if(completed)completed(result);
        emit changed();
    });
    if(enabled())QTimer::singleShot(0,this,&AccountState::initialize);
}
AccountState::~AccountState(){m_callback={};m_worker.waitForFinished();}
bool AccountState::enabled() const {
#if POINTMATCH_ENABLE_TEST_SECURITY
    return true;
#else
    return false;
#endif
}
bool AccountState::canOperate() const { return ready() && (role()==QStringLiteral("管理员")||role()==QStringLiteral("操作员")); }
bool AccountState::canManageUsers() const { return enabled() && ready() && role()==QStringLiteral("管理员"); }
void AccountState::submit(AccountRequest request,std::function<void(const AccountResult&)> completed)
{
    if(!enabled()||m_busy)return;
    request.actor=m_user;m_busy=true;m_message.clear();m_completed=std::move(completed);
    const auto path=m_path;
    m_worker.setFuture(QtConcurrent::run([path,request]{return AccountRepository::run(path,request);}));emit changed();
}
void AccountState::initialize(){
    if(!enabled()||m_busy||m_initialized)return;
    AccountRequest r;r.kind=AccountRequest::Initialize;
    submit(r,[this](const AccountResult &out){m_initialized=out.error.isEmpty();});
}
void AccountState::login(const QString &username,const QString &password){
    if(!enabled()||m_busy||authenticated()||!m_initialized)return;
    AccountRequest r;r.kind=AccountRequest::Login;r.username=username;r.password=password;
    submit(r,[this](const AccountResult &out){if(out.error.isEmpty())m_user=out.user;});
}
void AccountState::changePassword(const QString &oldPassword,const QString &newPassword){
    if(!authenticated()||locked())return;
    AccountRequest r;r.kind=AccountRequest::ChangePassword;r.password=oldPassword;r.newPassword=newPassword;
    submit(r,[this](const AccountResult &out){if(out.error.isEmpty()){m_user=out.user;m_message=QStringLiteral("密码已修改。");}});
}
void AccountState::addUser(const QString &username,const QString &password,const QString &role){
    if(locked())return;
    AccountRequest r;r.kind=AccountRequest::AddUser;r.username=username;r.newPassword=password;r.role=role;
    submit(r,[this](const AccountResult &out){if(out.error.isEmpty())refreshUsers();});
}
void AccountState::deleteUser(int id){
    if(locked())return;
    AccountRequest r;r.kind=AccountRequest::DeleteUser;r.targetId=id;
    submit(r,[this](const AccountResult &out){if(out.error.isEmpty())refreshUsers();});
}
void AccountState::refreshUsers(){
    if(locked())return;
    AccountRequest r;r.kind=AccountRequest::List;
    submit(r,[this](const AccountResult &out){m_users=out.users;m_audit=out.audit;});
}
QVariantList AccountState::users() const {
    QVariantList out;for(const auto &u:m_users)out.append(QVariantMap{{"id",u.id},{"username",u.username},{"role",u.role},{"enabled",u.enabled},{"current",u.id==m_user.id}});return out;
}
QVariantList AccountState::audit() const {
    QVariantList out;for(const auto &a:m_audit)out.append(QVariantMap{{"time",a.createdAt},{"username",a.username},{"action",a.action},{"target",a.target},{"result",a.result}});return out;
}
bool AccountState::check(bool readOnly){
    if(!enabled())return true;
    if(!ready()||locked()){m_message=QStringLiteral("请先完成登录、修改初始密码或当前授权。");emit changed();return false;}
    AccountRequest r;r.kind=AccountRequest::Check;r.actor=m_user;r.readOnly=readOnly;
    const auto out=AccountRepository::run(m_path,r);
    if(!out.error.isEmpty()){m_message=out.error;emit changed();return false;}
    m_user=out.user;return true;
}
bool AccountState::authorize(QObject *owner,const QString &action,const QString &target,std::function<void()> retry){
    if(!enabled())return true;
    if(m_grantOwner==owner && m_grantAction==action){m_grantOwner.clear();m_grantAction.clear();return true;}
    if(!check())return false;
    m_owner=owner;m_action=action;m_target=target;m_callback=std::move(retry);++m_generation;
    m_message.clear();emit changed();return false;
}
void AccountState::clearPending(){m_callback={};m_owner.clear();m_action.clear();m_target.clear();++m_generation;}
void AccountState::invalidate(QObject *owner){if(m_owner==owner){clearPending();m_message=QStringLiteral("操作上下文已变化，请重新发起操作。");emit changed();}}
void AccountState::confirmOperation(const QString &password){
    if(!pending()||m_busy)return;
    AccountRequest r;r.kind=AccountRequest::Authorize;r.action=m_action;r.target=m_target;r.password=password;
    const auto generation=m_generation;
    submit(r,[this,generation](const AccountResult &out){
        if(generation!=m_generation)return;
        if(!out.error.isEmpty())return;
        auto callback=std::move(m_callback);const auto owner=m_owner;const auto action=m_action;
        clearPending();m_user=out.user;
        if(owner&&callback){m_grantOwner=owner;m_grantAction=action;callback();m_grantOwner.clear();m_grantAction.clear();}
    });
}
void AccountState::cancelOperation(){
    if(!pending()||m_busy)return;
    AccountRequest r;r.kind=AccountRequest::Cancel;r.action=m_action;r.target=m_target;
    clearPending();submit(r);
}
void AccountState::logout(){
    if(!enabled()||locked()||!authenticated())return;
    if(m_logoutGuard&&!m_logoutGuard()){m_message=QStringLiteral("请先停止通信、结束任务并关闭工程，再退出账号。");emit changed();return;}
    AccountRequest r;r.kind=AccountRequest::Logout;
    submit(r,[this](const AccountResult &out){if(out.error.isEmpty()){m_user={};m_users.clear();m_audit.clear();clearPending();}});
}
