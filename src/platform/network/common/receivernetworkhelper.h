#pragma once
#include <QString>
// Run only in an independent QCoreApplication helper process.
int runReceiverNetworkHelper(const QString &requestPath);
