#pragma once
#include "metadatatypes.h"
#include <QVector>

struct AccountRequest {
    enum Kind { Initialize, Login, ChangePassword, AddUser, DeleteUser, List, Authorize, Check, Logout, Cancel } kind = Check;
    UserInfo actor;
    QString username, password, newPassword, role, action, target;
    int targetId = 0;
    bool readOnly = false;
};
struct AccountResult {
    UserInfo user;
    QVector<UserInfo> users;
    QVector<SecurityAuditEntry> audit;
    QString error;
};
// Each call owns its connection and transaction. Passwords never enter audit details.
class AccountRepository {
public:
    static AccountResult run(const QString &path, const AccountRequest &request);
};
