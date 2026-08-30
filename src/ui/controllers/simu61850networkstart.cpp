#include "simu61850controller.h"
#include <QScopedValueRollback>
#include "app/privilegedsockettransfer.h"

void Simu61850Controller::setProjectStartHandler(std::function<void()> handler)
{
    m_projectStartHandler = std::move(handler);
}

void Simu61850Controller::startServerAfterNetworkApply()
{
    const QScopedValueRollback<bool> authorization(m_projectNetworkAuthorized, true);
    onStart();
    if (!isServerActive() && m_externalListenSocket >= 0) {
        PrivilegedSocketTransfer::closeReceiver(m_externalListenSocket, {});
        m_externalListenSocket = -1;
    }
}
